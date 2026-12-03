// The texts the shared core shows (notes after an action, errors). English
// here; the app looks each one up in the user's language by its key first
// (resources/i18n/<language>/app.json, under "core").
#pragma once

#include <initializer_list>
#include <string>

namespace text {

/// Set by the app: the text for `key` in the user's language, or "" when
/// there is none (the English one is used).
inline std::string (*lookup)(const std::string& key) = nullptr;

inline std::string tr(const char* key, const char* en) {
    if (lookup) {
        std::string s = lookup(key);
        if (!s.empty()) return s;
    }
    return en;
}

/// `s` with each `{}` replaced by the next argument.
inline std::string fill(std::string s, std::initializer_list<std::string> args) {
    for (const auto& a : args) {
        size_t at = s.find("{}");
        if (at == std::string::npos) break;
        s.replace(at, 2, a);
    }
    return s;
}

// Backing up.
inline std::string BACKED_UP_NOTE() { return tr("backed_up", "Backed up: the PC uploads it to the cloud"); }
inline std::string BACKED_UP_INBOX() { return tr("backed_up_inbox", "Backed up to the cloud: the PC files it into the history when it's on"); }
inline std::string BACKED_UP_BESIDE() { return tr("backed_up_beside", "Backed up. Another device also has new progress: both are kept"); }
inline std::string ALREADY_BACKED_UP() { return tr("already_backed_up", "Already backed up"); }
inline std::string NOTHING_NEW() { return tr("nothing_new", "Nothing new here to back up; the cloud has a newer save"); }
inline std::string STILL_CHECKING() { return tr("still_checking", "Still checking with the cloud, try again in a moment"); }
inline std::string WAITING_FOR_PC() { return tr("waiting_for_pc", "The PC is checking this game with the cloud…"); }
inline std::string PC_CANT_REACH() { return tr("pc_cant_reach", "The PC can't reach the cloud: "); }
inline std::string UNKNOWN_STATUS() { return tr("unknown_status", "Its status isn't known yet: refresh"); }
inline std::string NO_SAVE_FILES() { return tr("no_save_files", "This game has no save files"); }
inline std::string refused(const std::string& why) { return fill(tr("refused", "The PC refused a backup: {}"), {why}); }

// Taking a save.
inline std::string KEEPING() { return tr("keeping", "Keeping this Switch's saves in the cloud"); }
inline std::string WRITING() { return tr("writing", "Writing the save"); }
inline std::string getting(int seconds) { return fill(tr("getting", "Getting the save from the cloud ({} s)"), {std::to_string(seconds)}); }
inline std::string replaced(const std::string& game, const std::string& from) {
    return fill(tr("replaced", "Replaced {} with {}'s save"), {game, from});
}
inline std::string KEEP_FAILED() { return tr("keep_failed", "Couldn't keep a copy first, nothing was changed: "); }
inline std::string STOPPED_WAITING() { return tr("stopped_waiting", "Stopped waiting; try again to take it"); }
inline std::string TOO_LONG() { return tr("too_long", "The cloud took too long; try again later"); }
inline std::string PC_COULDNT_GET() { return tr("pc_couldnt_get", "The PC couldn't get it from the cloud: "); }
inline std::string EMPTY_VERSION() { return tr("empty_version", "This version has no saves for this game"); }
inline std::string ONLY_WITH_PC() { return tr("only_with_pc", "This version can only be taken while the PC is on"); }

// Undoing.
inline std::string UNDONE() { return tr("undone", "Undone: the saves from before are back"); }
inline std::string CANT_UNDO() { return tr("cant_undo", "Can't undo: the saves changed since"); }

// Reaching the cloud directly.
inline std::string cloud_status(int status) { return fill(tr("cloud_status", "The cloud answered {}"), {std::to_string(status)}); }
inline std::string CLOUD_LOGIN() { return tr("cloud_login", "The cloud refused the sign-in: change it on the PC, then connect the Switch to the PC once"); }
inline std::string CLOUD_DENIED() { return tr("cloud_denied", "The cloud refused: the account can't read or write this folder"); }
inline std::string CLOUD_BUSY() { return tr("cloud_busy", "The cloud is busy; try again in a moment"); }
inline std::string CLOUD_FULL() { return tr("cloud_full", "The cloud is full"); }
inline std::string CLOUD_CLOCK() { return tr("cloud_clock", "The cloud refused the Switch's time: set the clock (System Settings > System > Date and Time)"); }
inline std::string GOOGLE_REVOKED() {
    return tr("google_revoked", "The Google sign-in made for this Switch was revoked: turn direct access off and on again on the PC");
}
inline std::string NO_ANSWER() { return tr("no_answer", "No answer: "); }

// Connecting.
inline std::string UNPAIRED() {
    return tr("unpaired", "The PC doesn't know this Switch any more (it was unpaired there): pair again in Settings");
}
inline std::string NO_CLOUD_YET() {
    return tr("no_cloud_yet",
              "This Switch can't reach the cloud by itself yet: turn on direct cloud access for it on the PC (Settings > Switch), "
              "then connect through the PC once");
}

// Updating the app itself.
inline std::string update_no_answer(const std::string& why) { return fill(tr("update_no_answer", "GitHub didn't answer ({})"), {why}); }
inline std::string UPDATE_BAD_ANSWER() { return tr("update_bad_answer", "GitHub has no version this app can install by itself"); }
inline std::string UPDATE_DAMAGED() { return tr("update_damaged", "The download isn't the whole file; try again"); }
inline std::string UPDATE_CANT_WRITE() { return tr("update_cant_write", "It couldn't be written to the SD card (is there room?)"); }
inline std::string UPDATE_TRY_AGAIN() { return tr("update_try_again", "Try again in a moment"); }
inline std::string update_by_hand(const std::string& version) {
    return fill(tr("update_by_hand", "The app can't tell where it is on the SD card: download {} from GitHub"), {version});
}

}  // namespace text
