#include "ui/screens.hpp"
#include "updater.hpp"

#include <algorithm>

using namespace brls::literals;

namespace {

MainActivity* main_activity = nullptr;
bool rechecking = false;

/// Ask again every two seconds while the PC is still checking or uploading.
void schedule_recheck() {
    if (rechecking || !App::get().shown().checking) return;
    rechecking = true;
    brls::delay(2000, [] {
        App::get().recheck([] {
            rechecking = false;
            MainActivity::reload();
            GameActivity::reload();
            schedule_recheck();
        });
    });
}

std::string link_text(const Shown& s) {
    std::string out;
    switch (s.link) {
        case Link::None:
            out = tr("link/connecting");
            break;
        case Link::Pc:
            out = trf("link/pc", s.pc_name.empty() ? s.pc_host : s.pc_name);
            if (!s.pc_error.empty()) out += "\n" + trf("link/pc_cloud_error", s.pc_error);
            else if (s.checking) out += " · " + tr("link/checking");
            break;
        case Link::Direct:
            out = trf("link/direct", s.cloud);
            break;
        case Link::Offline:
            // The PC forgot this Switch: the error says so, and what to do.
            if (s.unpaired) {
                out = s.link_error;
                break;
            }
            // Set to use only the cloud: what stops it is the cloud's.
            if (s.link_mode == "cloud") {
                out = trf("link/offline_cloud", s.link_error);
                break;
            }
            out = trf("link/offline", s.link_error);
            if (s.cloud.empty()) out += "\n" + tr("link/offline_no_cloud");
            break;
    }
    if (!s.status.empty() && s.link != Link::Offline) out += "\n" + s.status;
    return out;
}

/// One game in the list: its icon, name and status.
class GameCell : public brls::Box {
public:
    GameCell(const Row& r, bool several) : brls::Box(brls::Axis::ROW), key(row_key(r)), several_(several) {
        setFocusable(true);
        setHeight(104);
        setPadding(10, 24, 10, 14);
        setAlignItems(brls::AlignItems::CENTER);
        setLineBottom(1);
        setLineColor(color("brls/sidebar/separator"));
        icon_ = new brls::Image();
        icon_->setDimensions(84, 84);
        icon_->setScalingType(brls::ImageScalingType::FIT);
        if (auto icon = App::get().icon(r.game.title)) icon_->setImageFromMem(icon->data(), (int)icon->size());
        addView(icon_);
        auto* text = new brls::Box(brls::Axis::COLUMN);
        text->setGrow(1);
        text->setMarginLeft(22);
        text->setJustifyContent(brls::JustifyContent::CENTER);
        name_ = new brls::Label();
        name_->setFontSize(22);
        name_->setSingleLine(true);
        text->addView(name_);
        status_ = new brls::Label();
        status_->setFontSize(18);
        status_->setMarginTop(8);
        status_->setSingleLine(true);
        text->addView(status_);
        addView(text);
        update(r);
        std::string k = key;
        registerClickAction([k](brls::View*) {
            brls::Application::pushActivity(new GameActivity(k));
            return true;
        });
        addGestureRecognizer(new brls::TapGestureRecognizer(this));
    }

    void update(const Row& r) {
        name_->setText(game_name(r));
        NVGcolor c;
        std::string s = status_text(r, c);
        if (several_) s = r.nickname + " · " + s;
        status_->setText(s);
        status_->setTextColor(c);
    }

    std::string key;

private:
    bool several_;
    brls::Image* icon_;
    brls::Label *name_, *status_;
};

class GamesTab;
GamesTab* games_tab = nullptr;

void back_up_all();

/// The games of one user (or of everyone), as the Switch lists save data.
class GamesTab : public brls::Box {
public:
    explicit GamesTab(std::string uid) : brls::Box(brls::Axis::COLUMN), uid_(std::move(uid)) {
        games_tab = this;
        setPadding(24, 40, 0, 40);
        header_ = new brls::Label();
        header_->setFontSize(18);
        header_->setSingleLine(false);
        header_->setMarginBottom(14);
        addView(header_);
        auto* scroll = new brls::ScrollingFrame();
        scroll->setGrow(1);
        list_ = new brls::Box(brls::Axis::COLUMN);
        list_->setPaddingBottom(30);
        scroll->setContentView(list_);
        addView(scroll);
        registerAction(tr("action/back_up_all"), brls::BUTTON_Y, [](brls::View*) {
            back_up_all();
            return true;
        });
        registerAction(tr("action/refresh"), brls::BUTTON_X, [](brls::View*) {
            busy(tr("busy/refreshing"));
            App::get().refresh([] { busy_done([] { MainActivity::reload(); }); });
            return true;
        });
        fill();
    }
    ~GamesTab() override {
        if (games_tab == this) games_tab = nullptr;
    }

    void fill() {
        Shown s = App::get().shown();
        header_->setText(link_text(s));
        header_->setTextColor(s.link == Link::Offline || !s.status.empty() ? color("app/bad") : color("app/dim"));
        std::vector<const Row*> rows;
        for (const auto& r : s.rows)
            if (uid_.empty() || r.user == uid_) rows.push_back(&r);
        bool several = s.several && uid_.empty();
        // The same games: only their statuses change.
        if (rows.size() == cells_.size() && !cells_.empty() &&
            std::equal(rows.begin(), rows.end(), cells_.begin(), [](const Row* r, GameCell* c) { return row_key(*r) == c->key; })) {
            for (size_t i = 0; i < rows.size(); i++) cells_[i]->update(*rows[i]);
            return;
        }
        std::string focused;
        for (auto* c : cells_)
            if (brls::Application::getCurrentFocus() == c) focused = c->key;
        list_->clearViews();
        cells_.clear();
        for (const Row* r : rows) {
            auto* cell = new GameCell(*r, several);
            cells_.push_back(cell);
            list_->addView(cell);
        }
        if (rows.empty()) {
            auto* empty = new brls::Label();
            empty->setText(s.link == Link::None ? tr("list/reading") : s.link == Link::Offline ? tr("list/offline") : tr("list/empty"));
            empty->setHorizontalAlign(brls::HorizontalAlign::CENTER);
            empty->setSingleLine(false);
            empty->setMarginTop(80);
            empty->setTextColor(color("app/dim"));
            list_->addView(empty);
        }
        for (auto* c : cells_)
            if (c->key == focused) brls::Application::giveFocus(c);
    }

private:
    std::string uid_;
    brls::Label* header_;
    brls::Box* list_;
    std::vector<GameCell*> cells_;
};

void back_up_all() {
    busy(tr("busy/backing_up_all"));
    App::get().backup_all([](int done, int failed) {
        busy_done([done, failed] {
            MainActivity::reload();
            brls::Application::notify(failed ? trf("note/backed_up_some", done, failed) : trf("note/backed_up_all", done));
            schedule_recheck();
        });
    });
}

brls::DetailCell* cell(const std::string& title, const std::string& detail) {
    auto* c = new brls::DetailCell();
    c->setText(title);
    c->setDetailText(detail);
    return c;
}

brls::Header* header(const std::string& title) {
    auto* h = new brls::Header();
    h->setTitle(title);
    return h;
}

brls::Label* note(const std::string& text) {
    auto* l = new brls::Label();
    l->setText(text);
    l->setFontSize(18);
    l->setSingleLine(false);
    l->setTextColor(color("app/dim"));
    l->setMargins(4, 20, 20, 20);
    return l;
}

std::string direct_text(const Shown& s) {
    switch (s.direct) {
        case DirectState::On:
            return trf("settings/direct_on", s.cloud);
        case DirectState::Off:
            return tr("settings/direct_off");
        case DirectState::Unsupported:
            return tr("settings/direct_unsupported");
        case DirectState::TooOld:
            return tr("settings/direct_pc_too_old");
        case DirectState::Unknown:
            break;
    }
    return s.cloud.empty() ? tr("settings/direct_unknown") : trf("settings/direct_on", s.cloud);
}

/// Settings: this Switch, its PC, reaching the cloud itself.
brls::View* settings_tab() {
    Shown s = App::get().shown();
    auto* scroll = new brls::ScrollingFrame();
    auto* box = new brls::Box(brls::Axis::COLUMN);
    box->setPadding(30, 40, 30, 40);
    box->addView(header(tr("settings/this_switch")));
    box->addView(cell(tr("settings/name"), s.name));
    box->addView(cell(tr("settings/device_id"), App::get().cfg.device_id));
    box->addView(note(tr("settings/set_on_pc")));
    box->addView(header(tr("settings/connection")));
    // How to sync: the PC when it answers (else the cloud), only the PC, or
    // only the cloud.
    static const std::vector<std::string> MODES = {"auto", "pc", "cloud"};
    int chosen = (int)(std::find(MODES.begin(), MODES.end(), s.link_mode) - MODES.begin());
    auto* how = new brls::SelectorCell();
    // The dropdown calls its callback before it closes (closing the top
    // screen then, which a dialog opened in it would be): act only once it
    // is gone, in the dismiss callback.
    how->init(
        tr("settings/link"), {tr("settings/link_auto"), tr("settings/link_pc"), tr("settings/link_cloud")}, chosen < 3 ? chosen : 0, [](int) {},
        [](int i) {
            if (i < 0 || i >= (int)MODES.size()) return;
            std::string mode = MODES[i];
            if (mode == App::get().shown().link_mode) return;
            busy(tr("busy/connecting"));
            App::get().set_link(mode, [] {
                busy_done([] {
                    MainActivity::reload();
                    GameActivity::reload();
                    // Still in Settings (the tabs may have been rebuilt), then why not, if not.
                    MainActivity::show_settings();
                    Shown now = App::get().shown();
                    if (now.link == Link::Offline) message(now.link_error.empty() ? tr("list/offline") : now.link_error);
                });
            });
        });
    box->addView(how);
    box->addView(note(tr("settings/link_explained")));
    // What it does now, in words: through which PC, which cloud, or why not.
    std::string now = s.link == Link::Pc       ? trf("settings/now_pc_at", s.pc_name.empty() ? s.pc_host : s.pc_name)
                      : s.link == Link::Direct ? trf("settings/now_direct_at", s.cloud)
                      : s.unpaired             ? tr("settings/now_unpaired")
                                               : tr("settings/now_none");
    box->addView(cell(tr("settings/now"), now));
    std::string pc = s.pc_name.empty() ? s.pc_host : s.pc_name + "  (" + s.pc_host + ")";
    box->addView(cell(tr("settings/pc"), s.unpaired ? pc + "  · " + tr("settings/pc_unpaired") : pc));
    auto* direct = cell(tr("settings/direct"), direct_text(s));
    box->addView(direct);
    std::string why = s.direct == DirectState::Unsupported && !s.direct_note.empty() ? s.direct_note : tr("settings/direct_explained");
    box->addView(note(why));
    auto* again = cell(tr("settings/reconnect"), "");
    again->registerClickAction([](brls::View*) {
        connect_all();
        return true;
    });
    box->addView(again);
    auto* pair = cell(s.unpaired ? tr("settings/pair_again") : tr("settings/pair_another"), "");
    pair->registerClickAction([](brls::View*) {
        brls::Application::pushActivity(new PairActivity(false));
        return true;
    });
    box->addView(pair);
    scroll->setContentView(box);
    return scroll;
}

/// Download the version found, then close: it opens by itself.
void install_update() {
    std::string version = Updater::get().state().version;
    busy(trf("update/downloading", version, 0));
    Updater::get().download([version](int percent) { busy_text(trf("update/downloading", version, percent)); },
                            [](std::string error) {
                                if (!error.empty()) {
                                    busy_done([error] { message(trf("update/not_updated", error)); });
                                    return;
                                }
                                busy_text(tr("update/restarting"));
                                // The text shows for a moment before the screen closes.
                                brls::delay(800, [] { brls::Application::quit(); });
                            });
}

/// Where updating the app stands; A checks, or updates to the version found.
class UpdateCell : public brls::DetailCell {
public:
    UpdateCell() {
        setText(tr("update/title"));
        registerClickAction([this](brls::View*) {
            UpdateState u = Updater::get().state();
            if (u.kind == UpdateState::Found) {
                install_update();
            } else if (u.kind != UpdateState::Checking) {
                setDetailText(tr("update/checking"));
                // The cell may be gone by the time GitHub answers.
                Updater::get().check([] {
                    UpdateState now = Updater::get().state();
                    if (now.kind == UpdateState::Failed) brls::Application::notify(now.error);
                    MainActivity::update_changed();
                });
            }
            return true;
        });
        shown = this;
        fill();
    }
    ~UpdateCell() override {
        if (shown == this) shown = nullptr;
    }
    void fill() {
        UpdateState u = Updater::get().state();
        switch (u.kind) {
            case UpdateState::Unknown:
                setDetailText(tr("update/check"));
                break;
            case UpdateState::Checking:
                setDetailText(tr("update/checking"));
                break;
            case UpdateState::Latest:
                setDetailText(tr("update/latest"));
                break;
            case UpdateState::Found:
                setDetailText(trf("update/found", u.version));
                break;
            case UpdateState::Failed:
                setDetailText(tr("update/failed"));
                break;
        }
    }
    static UpdateCell* shown;
};
UpdateCell* UpdateCell::shown = nullptr;

brls::View* about_tab(const std::string& version) {
    auto* scroll = new brls::ScrollingFrame();
    auto* box = new brls::Box(brls::Axis::COLUMN);
    box->setPadding(30, 60, 30, 60);
    box->setAlignItems(brls::AlignItems::CENTER);
    auto* logo = new brls::Image();
    logo->setImageFromFile(BRLS_ASSET("img/logo.png"));
    logo->setDimensions(112, 112);
    logo->setMarginBottom(16);
    box->addView(logo);
    auto* title = new brls::Label();
    title->setText("Ludonimbus " + version);
    title->setFontSize(30);
    title->setMarginBottom(14);
    box->addView(title);
    auto* about = new brls::Label();
    about->setText(tr("about/text"));
    about->setSingleLine(false);
    about->setHorizontalAlign(brls::HorizontalAlign::CENTER);
    about->setMarginBottom(24);
    box->addView(about);
    auto* update = new UpdateCell();
    update->setWidthPercentage(100);
    box->addView(update);
    auto* ask = new brls::BooleanCell();
    ask->init(tr("update/auto"), App::get().shown().updates, [](bool on) { App::get().set_updates(on); });
    ask->setWidthPercentage(100);
    ask->setMarginBottom(24);
    box->addView(ask);
    auto* links = new brls::Label();
    links->setText("github.com/Shupian0510/Ludonimbus-NX\n" + tr("about/licence"));
    links->setSingleLine(false);
    links->setHorizontalAlign(brls::HorizontalAlign::CENTER);
    links->setFontSize(18);
    links->setTextColor(color("app/dim"));
    box->addView(links);
    scroll->setContentView(box);
    return scroll;
}

std::string version_text;

}  // namespace

void set_version_text(const std::string& v) {
    version_text = v;
}

MainActivity::MainActivity() {
    main_activity = this;
    // Whatever asked the PC last, keep asking while it is still checking.
    App::get().after_task = [] { schedule_recheck(); };
}

MainActivity::~MainActivity() {
    if (main_activity == this) main_activity = nullptr;
}

brls::View* MainActivity::createContentView() {
    tabs_ = new brls::TabFrame();
    auto* frame = new brls::AppletFrame(tabs_);
    frame->setTitle("Ludonimbus");
    frame->setIcon(BRLS_ASSET("img/logo.png"));
    build_tabs(App::get().shown());
    return frame;
}

void MainActivity::onContentAvailable() {
    registerExitAction();
}

void MainActivity::build_tabs(const Shown& s) {
    // One tab per user whose saves sync; a single one for one user.
    std::vector<std::pair<std::string, std::string>> users;
    for (const auto& r : s.rows) {
        bool seen = false;
        for (const auto& u : users) seen |= u.first == r.user;
        if (!seen) users.emplace_back(r.user, r.nickname);
    }
    std::string signature;
    for (const auto& u : users) signature += u.first + ",";
    if (signature == users_) return;
    users_ = signature;
    tabs_->clearTabs();
    if (users.size() <= 1) {
        tabs_->addTab(users.empty() ? tr("tabs/saves") : users[0].second, [] { return new GamesTab(""); });
    } else {
        for (const auto& u : users) {
            std::string uid = u.first;
            tabs_->addTab(u.second, [uid] { return new GamesTab(uid); });
        }
    }
    tabs_->addSeparator();
    tabs_->addTab(tr("tabs/settings"), [] { return settings_tab(); });
    tabs_->addTab(tr("tabs/about"), [] { return about_tab(version_text); });
}

void MainActivity::reload() {
    if (!main_activity) return;
    Shown s = App::get().shown();
    std::string before = main_activity->users_;
    main_activity->build_tabs(s);
    if (main_activity->users_ != before) {
        main_activity->tabs_->focusTab(0);
        return;
    }
    if (games_tab) games_tab->fill();
}

void MainActivity::show_settings() {
    if (!main_activity || !main_activity->tabs_) return;
    // The users' tabs (at least one), the separator, then Settings.
    size_t users = std::count(main_activity->users_.begin(), main_activity->users_.end(), ',');
    main_activity->tabs_->focusTab((int)std::max<size_t>(users, 1) + 1);
}

void MainActivity::show_about() {
    if (!main_activity || !main_activity->tabs_) return;
    size_t users = std::count(main_activity->users_.begin(), main_activity->users_.end(), ',');
    main_activity->tabs_->focusTab((int)std::max<size_t>(users, 1) + 2);
}

void MainActivity::update_changed() {
    if (UpdateCell::shown) UpdateCell::shown->fill();
}

void connect_all() {
    busy(tr("busy/connecting"));
    App::get().connect([] {
        busy_done([] {
            MainActivity::reload();
            GameActivity::reload();
            schedule_recheck();
        });
    });
}

void restart_main() {
    // Pairing sits on top of the main screen (always the first one): back to it.
    brls::Application::popActivity(brls::TransitionAnimation::FADE, [] {
        MainActivity::reload();
        connect_all();
    });
}
