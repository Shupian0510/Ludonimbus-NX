// Updating the app itself: asks GitHub for the latest release when the app
// opens (unless turned off in About), downloads it when the user says so,
// and puts it in the place of the running program once the app has closed.
// Its network work runs on a thread of its own, so a GitHub that doesn't
// answer never holds up a backup.
#pragma once

#include "core/update.hpp"

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

/// A copy of where updating stands, for the UI.
struct UpdateState {
    enum Kind { Unknown, Checking, Latest, Found, Failed };
    Kind kind = Unknown;
    /// The newer version (Found).
    std::string version;
    /// Why the check failed (Failed).
    std::string error;
};

class Updater {
public:
    static Updater& get();

    /// `program`: how the app was started (`argv[0]`).
    void init(const std::string& version, const std::string& program);
    UpdateState state();
    /// Ask GitHub now. `done` runs on the UI thread, with the state changed.
    void check(std::function<void()> done);
    /// Download the version found and check it. `progress` (percent) and
    /// `done` (an empty error: ready, close the app) run on the UI thread.
    void download(std::function<void(int)> progress, std::function<void(std::string)> done);
    /// Stop what runs and wait for it. Call once the app's loop has ended.
    void stop();
    /// After that: put a downloaded version in place and have it opened next.
    void apply();
    /// An earlier update didn't make it (found at start).
    bool failed_before() const { return failed_before_; }

private:
    std::mutex lock_;
    UpdateState state_;
    Release release_;
    std::string version_, program_;
    bool failed_before_ = false;
    std::thread thread_;
    std::atomic<bool> busy_{false}, stopping_{false}, ready_{false};

    bool start(std::function<void(Http&)> work);
};
