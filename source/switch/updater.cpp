#include "updater.hpp"

#include "app.hpp"
#include "core/strings.hpp"

#include <borealis.hpp>
#include <sys/stat.h>
#ifdef __SWITCH__
#include <switch.h>
#endif

Updater& Updater::get() {
    static Updater u;
    return u;
}

void Updater::init(const std::string& version, const std::string& program) {
    version_ = version;
    // `sdmc:/switch/ludonimbus.nro`, wherever the user put it. Started in a
    // way that doesn't say (or from elsewhere), it can't replace itself.
    std::string p = program.rfind("/", 0) == 0 ? "sdmc:" + program : program;
    struct stat st;
    bool nro = p.size() > 4 && p.compare(p.size() - 4, 4, ".nro") == 0;
    if (p.rfind("sdmc:/", 0) != 0 || !nro || stat(p.c_str(), &st) != 0) return;
    program_ = p;
    failed_before_ = tidy_update(program_);
}

UpdateState Updater::state() {
    std::lock_guard<std::mutex> g(lock_);
    return state_;
}

bool Updater::start(std::function<void(Http&)> work) {
    if (busy_.exchange(true)) return false;
    if (thread_.joinable()) thread_.join();
    thread_ = std::thread([this, work] {
        auto http = make_http(App::CA_PATH, "Ludonimbus-NX/" + version_);
        http->progress = [this](size_t, size_t) { return !stopping_; };
        work(*http);
        busy_ = false;
    });
    return true;
}

void Updater::check(std::function<void()> done) {
    bool started = start([this, done](Http& http) {
        Release r;
        std::string error;
        bool ok = latest_release(http, r, error);
        {
            std::lock_guard<std::mutex> g(lock_);
            state_ = UpdateState();
            if (!ok) {
                state_.kind = UpdateState::Failed;
                state_.error = error;
            } else if (newer_version(r.version, version_)) {
                state_.kind = UpdateState::Found;
                state_.version = r.version;
                release_ = r;
            } else {
                state_.kind = UpdateState::Latest;
            }
        }
        if (!stopping_ && done) brls::sync(done);
    });
    if (!started) return;
    std::lock_guard<std::mutex> g(lock_);
    if (state_.kind == UpdateState::Unknown) state_.kind = UpdateState::Checking;
}

void Updater::download(std::function<void(int)> progress, std::function<void(std::string)> done) {
    Release r;
    {
        std::lock_guard<std::mutex> g(lock_);
        r = release_;
    }
    if (program_.empty()) {
        done(text::update_by_hand(r.version));
        return;
    }
    bool started = start([this, r, progress, done](Http& http) {
        int last = -1;
        http.progress = [this, &last, r, progress](size_t got, size_t) {
            // Of the release's size: before a redirect ends, what comes isn't the file.
            int percent = (int)(got * 100 / r.size);
            if (percent > last && percent <= 100) {
                last = percent;
                brls::sync([progress, percent] { progress(percent); });
            }
            return !stopping_;
        };
        Bytes b;
        std::string error;
        if (download_release(http, r, b, error) && stage_update(program_, b, r, error)) ready_ = true;
        if (!stopping_) brls::sync([done, error] { done(error); });
    });
    if (!started) done(text::UPDATE_TRY_AGAIN());
}

void Updater::stop() {
    stopping_ = true;
    if (thread_.joinable()) thread_.join();
}

void Updater::apply() {
    if (!ready_) return;
#ifdef __SWITCH__
    // The program's file is open while its resources (romfs) are.
    romfsExit();
    if (!apply_update(program_)) return;
    if (envHasNextLoad()) envSetNextLoad(program_.c_str(), ("\"" + program_ + "\"").c_str());
#endif
}
