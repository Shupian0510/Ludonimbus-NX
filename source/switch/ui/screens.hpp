// The screens, laid out and worked like the Switch's own menus: a sidebar
// of tabs (one per user whose saves sync, then Settings and About), each
// game a row with its icon; a game's page with what can be done; the saves
// that can be taken; pairing with a PC.
#pragma once

#include "ui/common.hpp"

/// The main screen. Rebuilt when the users that sync change.
class MainActivity : public brls::Activity {
public:
    MainActivity();
    ~MainActivity() override;
    brls::View* createContentView() override;
    void onContentAvailable() override;
    /// Rebuild the tabs and lists from the app's state.
    static void reload();
    /// Open the Settings tab.
    static void show_settings();
    /// Open the About tab.
    static void show_about();
    /// Where updating the app stands has changed (About says it).
    static void update_changed();

private:
    brls::TabFrame* tabs_ = nullptr;
    /// The users the tabs were built for ("-": not built yet).
    std::string users_ = "-";
    void build_tabs(const Shown& s);
};

/// One game's page (`key`: title@user).
class GameActivity : public brls::Activity {
public:
    explicit GameActivity(std::string key);
    ~GameActivity() override;
    brls::View* createContentView() override;
    static void reload();

private:
    std::string key_;
    brls::Box* body_ = nullptr;
    void fill();
};

/// The saves a game can take, by where they come from.
class TakeActivity : public brls::Activity {
public:
    TakeActivity(std::string key, std::string game, Sources list);
    brls::View* createContentView() override;

private:
    std::string key_, game_;
    Sources list_;
};

/// Pairing with a PC on the network. `first`: nothing paired yet.
class PairActivity : public brls::Activity {
public:
    explicit PairActivity(bool first);
    brls::View* createContentView() override;
    void onContentAvailable() override;

private:
    bool first_;
    brls::Box* list_ = nullptr;
    brls::Label* note_ = nullptr;
    void search();
    void show(const std::vector<FoundPc>& pcs);
    void chosen(FoundPc pc);
};

/// Back to the main screen after pairing: connect and show.
void restart_main();
/// Connect (the PC, else the cloud) and refresh every screen.
void connect_all();
/// The app's version, for About.
void set_version_text(const std::string& v);
