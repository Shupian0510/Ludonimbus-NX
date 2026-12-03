// Ludonimbus for the Switch (Atmosphère homebrew): backs up this Switch's
// saves through Ludonimbus on a PC on the network, or straight to the cloud
// while the PC is away, and takes saves back when the user picks one
// (docs/nx-protocol.md in the main repository). The screens are built with
// borealis, which looks and works like the Switch's own menus, in the
// system's language (English and Chinese so far).
#include "app.hpp"
#include "core/strings.hpp"
#include "ui/screens.hpp"
#include "updater.hpp"

#include <borealis.hpp>
#include <cstdlib>
#ifdef __SWITCH__
#include <switch.h>
#endif

#ifndef APP_VERSION
#define APP_VERSION "0.4.0"
#endif

#ifdef LN_PREVIEW
/// The preview (a computer, made-up data): open the screen LN_SCREEN names.
static void open_preview_screen() {
    const char* screen = getenv("LN_SCREEN");
    std::string s = screen ? screen : "list";
    brls::delay(1200, [s] {
        Shown shown = App::get().shown();
        size_t row = getenv("LN_ROW") ? (size_t)atoi(getenv("LN_ROW")) : 1;
        std::string key = row < shown.rows.size() ? row_key(shown.rows[row]) : "";
        if (s == "game" && !key.empty()) brls::Application::pushActivity(new GameActivity(key));
        if (s == "take" && !key.empty()) {
            App::get().sources(key, [key](bool, Sources list, std::string) { brls::Application::pushActivity(new TakeActivity(key, "任天堂明星大乱斗 特别版", list)); });
        }
        if (s == "busy") busy(tr("busy/keeping"));
        if (s == "confirm") confirm(trf("take/confirm", "卧室的 Switch", when("2026-12-01T11:45:00Z")), tr("take/overwrite"), [] {});
        if (s == "pair") brls::Application::pushActivity(new PairActivity(false));
        if (s == "settings") MainActivity::show_settings();
        if (s == "about") MainActivity::show_about();
    });
}
#endif

int main(int argc, char* argv[]) {
    brls::Platform::APP_LOCALE_DEFAULT = brls::LOCALE_AUTO;
#ifdef LN_PREVIEW
    if (const char* locale = getenv("LN_LOCALE")) brls::Platform::APP_LOCALE_DEFAULT = locale;
#endif
    if (!brls::Application::init()) return EXIT_FAILURE;
    brls::Application::createWindow("Ludonimbus");
    brls::Application::setGlobalQuit(false);
    add_colors();

#ifdef __SWITCH__
    // Every user of this console, and the games' names and icons.
    if (R_FAILED(accountInitialize(AccountServiceType_Administrator))) accountInitialize(AccountServiceType_Application);
    nsInitialize();
    timeInitialize();
#endif

    // The core's notes and errors in the user's language.
    text::lookup = [](const std::string& key) -> std::string {
        std::string full = "app/core/" + key;
        std::string s = brls::internal::getRawStr(full);
        return s == full ? "" : s;
    };

    App::get().init(APP_VERSION);
    Updater::get().init(APP_VERSION, argc > 0 ? argv[0] : "");
    set_version_text(APP_VERSION);
    brls::Application::pushActivity(new MainActivity());
    if (App::get().paired()) {
        connect_all();
    } else {
        brls::Application::pushActivity(new PairActivity(true));
    }
#ifdef __SWITCH__
    if (appletGetAppletType() != AppletType_Application && appletGetAppletType() != AppletType_SystemApplication) {
        brls::Application::notify(brls::getStr("app/applet_mode"));
    }
#endif
    if (Updater::get().failed_before()) {
        brls::Application::notify(tr("update/failed_before"));
    } else if (App::get().updated()) {
        brls::Application::notify(trf("update/updated", APP_VERSION));
    }
    if (App::get().cfg.updates) {
        Updater::get().check([] {
            UpdateState u = Updater::get().state();
            if (u.kind == UpdateState::Found) brls::Application::notify(trf("update/notify", u.version));
            MainActivity::update_changed();
        });
    }
#ifdef LN_PREVIEW
    open_preview_screen();
#endif

    while (brls::Application::mainLoop()) {
    }
    // The worker has ended with the loop; so must this, before its program is replaced.
    Updater::get().stop();

#ifdef __SWITCH__
    nsExit();
    accountExit();
#endif
    Updater::get().apply();
    return EXIT_SUCCESS;
}
