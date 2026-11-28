// Every text the app shows, in one place for translating later. English
// only for now: the console font has no other scripts.
#pragma once

#include <string>

namespace text {

// Statuses in the list (short: they share a line with the game's name).
inline const char* const BACKED_UP = "backed up";
inline const char* const NOT_BACKED_UP = "not backed up";
inline const char* const SWITCH_NEWER = "Switch newer";
inline const char* const CLOUD_NEWER = "cloud newer";
inline const char* const BOTH_CHANGED = "both changed";
inline const char* const UPLOADING = "uploading...";
inline const char* const CHECKING = "checking...";
inline const char* const CANT_CHECK = "can't check";
inline const char* const CANT_READ = "can't read";
inline const char* const STATUS_ERROR = "error";
inline std::string newer_on(const std::string& where) { return "newer: " + where; }

// The line under the list, for the selected game.
inline std::string other_switch_newer(const std::string& name) { return name + " (another Switch) has newer progress. X to take it."; }
inline std::string pc_newer(const std::string& what) { return "The " + what + " version has newer progress. X to take it."; }
inline const char* const CLOUD_NEWER_LONG = "The cloud has a newer save of this game. X to take it.";
inline const char* const BOTH_CHANGED_LONG = "Both this Switch and the cloud have new saves. A backs up this one, X takes another.";

// Keys.
inline const char* const KEYS = "A back up  X take...  Y back up all  R refresh  - settings  + exit";
inline const char* const KEY_UNDO = "L undo";
inline const char* const ALBUM =
    "Album mode: memory is limited. For big saves, open Ludonimbus by holding R\n  while starting a game.";

// Backing up.
inline const char* const BACKED_UP_NOTE = "Backed up: the PC uploads it to the cloud";
inline const char* const BACKED_UP_BESIDE = "Backed up. Another device also has new progress: X shows both";
inline const char* const ALREADY_BACKED_UP = "Already backed up";
inline const char* const NOTHING_NEW = "Nothing new here to back up; X takes the newer save";
inline const char* const STILL_CHECKING = "Still checking with the cloud, try again in a moment";
inline const char* const PC_CANT_REACH = "The PC can't reach the cloud: ";
inline const char* const PC_CHECKING = "The PC is checking with the cloud / uploading...";
inline std::string backed_up_all(int done, int failed) {
    return std::to_string(done) + " backed up" + (failed ? ", " + std::to_string(failed) + " failed (see each game)" : "");
}
inline std::string backing_up(const std::string& game) { return "Backing up " + game; }

// Taking a save.
inline std::string take_title(const std::string& game) { return game + ": take a save"; }
inline const char* const TAKE_HINT = "The saves on this Switch are kept in the cloud first.";
inline const char* const GROUP_THIS = "This Switch";
inline const char* const GROUP_KEPT = "Kept";
inline const char* const GROUP_SWITCH = "Other Switches";
inline const char* const GROUP_PLATFORM = "Other versions";
inline std::string group_auto(size_t n) { return "Older versions (" + std::to_string(n) + ")..."; }
inline const char* const NEWEST = "(newest)";
inline const char* const NEEDS_CONVERSION = "needs conversion";
inline const char* const NO_SAVES = "The cloud has no saves of this game for this user yet.";
inline const char* const CONFIRM_OVERWRITE = "Overwrite the saves on this Switch? The current ones are kept in the cloud first.";
inline std::string converted_by_rule(const std::string& from) { return "The save of " + from + " is converted for the Switch by the game's rule."; }
inline const char* const CONFIRM_KEYS = "A overwrite   B cancel";
inline const char* const KEEPING = "Keeping this Switch's saves in the cloud";
inline const char* const WRITING = "Writing the save";
inline std::string getting(int seconds) { return "Getting the save from the cloud (" + std::to_string(seconds) + " s)"; }
inline const char* const STOP_WAITING = "B stop waiting (the PC carries on)";
inline std::string replaced(const std::string& game, const std::string& from) { return "Replaced " + game + " with " + from + "'s save"; }
inline const char* const NOT_TAKEN = "Not taken";
inline const char* const KEEP_FAILED = "couldn't keep a copy first, nothing was changed: ";
inline const char* const STOPPED_WAITING = "Stopped waiting; try again to take it";
inline const char* const TOO_LONG = "the cloud took too long; try again later";
inline const char* const PC_COULDNT_GET = "the PC couldn't get it from the cloud: ";
inline const char* const EMPTY_VERSION = "this version has no saves for this game";

// Undoing.
inline const char* const UNDONE = "Undone: the saves from before are back";
inline const char* const CANT_UNDO = "Can't undo: the saves changed since";
inline const char* const UNDOING = "Putting the saves from before back";

// Pairing and settings.
inline const char* const LOOKING = "Looking for Ludonimbus on your network";
inline const char* const PAIR_TITLE = "Pair with a PC";
inline const char* const PAIR_HINT = "On the PC: Ludonimbus > Settings > Switch > turn on, then 'Pair a new Switch'.";
inline const char* const ENTER_ADDRESS = "Enter the PC's address...";
inline const char* const ADDRESS_GUIDE = "The address Ludonimbus shows on the PC, e.g. 192.168.1.20";
inline const char* const CODE_GUIDE = "The 6-digit pairing code shown on the PC";
inline const char* const CANT_REACH = "Can't reach the PC";
inline const char* const VERSIONS_DIFFER = "Versions don't match";
inline const char* const PC_TOO_OLD = "Ludonimbus on the PC is too old for this app: update it.";
inline const char* const APP_TOO_OLD = "This app is too old for Ludonimbus on the PC: update it.";
inline const char* const CERT_MISMATCH = "Certificate mismatch";
inline const char* const CERT_MISMATCH_TEXT = "The PC answered with another certificate than it announced. Not paired.";
inline const char* const CHECK_FINGERPRINT =
    "Check that these 16 characters match the certificate fingerprint\n  Ludonimbus shows on the PC (Settings > Switch).";
inline const char* const NOT_PAIRING = "The PC isn't pairing: press 'Pair a new Switch' there first.";
inline const char* const PAIR_KEYS = "A they match, enter the pairing code   B cancel";
inline const char* const PAIRING = "Pairing";
inline const char* const NOT_PAIRED = "Not paired";
inline const char* const PAIRED = "Paired";
inline std::string paired_with(const std::string& pc) {
    return "This Switch now backs up through " + pc + ". Its name and which users sync are set on the PC (Settings > Switch).";
}
inline std::string connecting(const std::string& host) { return "Connecting to " + host; }
inline const char* const READING = "Reading saves and asking the PC";
inline const char* const NO_SAVES_HERE = "No saves found for the users the PC syncs.";
inline const char* const SETTINGS = "Settings";
inline const char* const PAIR_ANOTHER = "Pair with another PC";
inline const char* const BACK = "Back";
inline std::string settings_hint(const std::string& id) { return "Name and users are set on the PC (Settings > Switch). Device id: " + id; }
inline const char* const PRESS_A = "Press A to continue.";
inline const char* const SELECT_KEYS = "A select   B back";

}  // namespace text
