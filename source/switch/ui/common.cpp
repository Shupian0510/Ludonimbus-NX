#include "ui/common.hpp"

#include <ctime>
#ifdef __SWITCH__
#include <switch.h>
#endif

using namespace brls::literals;

std::string tr(const std::string& key) {
    // Raw: a text with `{}` in it is filled by the caller.
    return brls::internal::getRawStr("app/" + key);
}

void add_colors() {
    auto& light = brls::Theme::getLightTheme();
    auto& dark = brls::Theme::getDarkTheme();
    light.addColor("app/ok", nvgRGB(0, 150, 80));
    dark.addColor("app/ok", nvgRGB(80, 220, 140));
    light.addColor("app/newer", nvgRGB(200, 110, 0));
    dark.addColor("app/newer", nvgRGB(255, 190, 70));
    light.addColor("app/bad", nvgRGB(210, 40, 40));
    dark.addColor("app/bad", nvgRGB(255, 100, 100));
    light.addColor("app/info", nvgRGB(49, 79, 235));
    dark.addColor("app/info", nvgRGB(0, 255, 204));
    light.addColor("app/dim", nvgRGB(130, 130, 130));
    dark.addColor("app/dim", nvgRGB(160, 160, 160));
}

NVGcolor color(const std::string& name) {
    return brls::Application::getTheme().getColor(name);
}

/// Days since 1970-01-01 of a date (proleptic Gregorian).
static long long days_from_civil(long long y, unsigned m, unsigned d) {
    y -= m <= 2;
    long long era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}

std::string when(const std::string& iso) {
    if (iso.size() < 19) return iso;
    int y, mo, d, h, mi, s;
    if (sscanf(iso.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s) != 6) return iso;
    long long utc = days_from_civil(y, (unsigned)mo, (unsigned)d) * 86400 + h * 3600 + mi * 60 + s;
    char buf[32];
#ifdef __SWITCH__
    // The time zone set on this console.
    TimeCalendarTime cal{};
    TimeCalendarAdditionalInfo info{};
    if (R_SUCCEEDED(timeToCalendarTimeWithMyRule((u64)utc, &cal, &info))) {
        snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d", cal.year, cal.month, cal.day, cal.hour, cal.minute);
        return buf;
    }
#else
    time_t t = (time_t)utc;
    struct tm local;
    if (localtime_r(&t, &local)) {
        strftime(buf, sizeof buf, "%Y-%m-%d %H:%M", &local);
        return buf;
    }
#endif
    snprintf(buf, sizeof buf, "%s UTC", iso.substr(0, 16).c_str());
    buf[10] = ' ';
    return buf;
}

std::string size_text(long long bytes) {
    char buf[32];
    if (bytes < 1024) snprintf(buf, sizeof buf, "%lld B", bytes);
    else if (bytes < 1024 * 1024) snprintf(buf, sizeof buf, "%.0f KB", bytes / 1024.0);
    else snprintf(buf, sizeof buf, "%.1f MB", bytes / (1024.0 * 1024.0));
    return buf;
}

std::string game_name(const Row& r) {
    if (!r.game.name.empty() && r.game.name != title_hex(r.game.title)) return r.game.name;
    if (!r.game.display.empty()) return r.game.display;
    return title_hex(r.game.title);
}

std::string status_text(const Row& r, NVGcolor& c) {
    const GameStatus& g = r.remote;
    const std::string& s = g.status;
    c = color("app/newer");
    if (!r.readable) return c = color("app/bad"), tr("status/cant_read");
    if (s == "checking") return c = color("app/dim"), tr("status/checking");
    if (s == "unknown") return c = color("app/bad"), tr("status/cant_check");
    if (s == "upload") return c = color("app/info"), tr("status/not_backed_up");
    if (s == "localNewer") return tr("status/switch_newer");
    if (s == "conflict") return c = color("app/bad"), tr("status/both_changed");
    if (s == "cloudNewer") return trf("status/newer_on", g.head.device_name.empty() ? tr("status/cloud") : g.head.device_name);
    if (s == "synced" && g.pending) return c = color("app/info"), tr("status/uploading");
    if (s == "synced" && g.in_inbox) return c = color("app/ok"), tr("status/in_inbox");
    if (s == "synced" && g.has_newer) return trf("status/newer_on", g.newer.label.empty() ? std::string("PC") : g.newer.label);
    if (s == "synced") return c = color("app/ok"), tr("status/backed_up");
    return c = color("app/bad"), tr("status/error");
}

std::string status_long(const Row& r) {
    const GameStatus& g = r.remote;
    const std::string& s = g.status;
    if (!r.readable) return r.note;
    if (s == "upload") return tr("long/not_backed_up");
    if (s == "localNewer") return tr("long/switch_newer");
    if (s == "conflict") return tr("long/both_changed");
    if (s == "cloudNewer" && g.from == "switch") return trf("long/other_switch_newer", g.head.device_name);
    if (s == "cloudNewer") return tr("long/cloud_newer");
    if (s == "synced" && g.in_inbox) return tr("long/in_inbox");
    if (s == "synced" && g.pending) return tr("long/uploading");
    if (s == "synced" && g.has_newer) {
        std::string what = g.newer.label + (g.newer.device_name.empty() ? "" : " · " + g.newer.device_name);
        return trf("long/pc_newer", what);
    }
    if (s == "synced") return tr("long/backed_up");
    if (s == "checking") return tr("long/checking");
    return tr("long/cant_check");
}

// ---------------------------------------------------------------------------

namespace {

brls::Dialog* busy_dialog = nullptr;
brls::Label* busy_label = nullptr;

}  // namespace

void busy(const std::string& text) {
    if (busy_dialog) {
        busy_text(text);
        return;
    }
    auto* box = new brls::Box(brls::Axis::COLUMN);
    box->setAlignItems(brls::AlignItems::CENTER);
    box->setJustifyContent(brls::JustifyContent::CENTER);
    box->setPadding(40, 40, 40, 40);
    box->setFocusable(true);
    box->setHideHighlight(true);
    // Nothing to go back to while it works: B does nothing, and isn't offered.
    box->registerAction("", brls::BUTTON_B, [](brls::View*) { return true; }, true);
    box->registerAction("", brls::BUTTON_A, [](brls::View*) { return true; }, true);
    auto* spinner = new brls::ProgressSpinner(brls::ProgressSpinnerSize::LARGE);
    spinner->setDimensions(64, 64);
    spinner->setMarginBottom(24);
    box->addView(spinner);
    busy_label = new brls::Label();
    busy_label->setText(text);
    busy_label->setHorizontalAlign(brls::HorizontalAlign::CENTER);
    busy_label->setSingleLine(false);
    box->addView(busy_label);
    busy_dialog = new brls::Dialog(box);
    busy_dialog->setCancelable(false);
    busy_dialog->open();
}

void busy_text(const std::string& text) {
    if (busy_label) busy_label->setText(text);
}

void busy_done(std::function<void()> then) {
    if (!busy_dialog) {
        if (then) then();
        return;
    }
    brls::Dialog* d = busy_dialog;
    busy_dialog = nullptr;
    busy_label = nullptr;
    d->close([then] {
        if (then) then();
    });
}

void message(const std::string& text, std::function<void()> then) {
    auto* d = new brls::Dialog(text);
    d->addButton("hints/ok"_i18n, [then] {
        if (then) then();
    });
    d->open();
}

void confirm(const std::string& text, const std::string& yes, std::function<void()> on_yes) {
    auto* d = new brls::Dialog(text);
    d->addButton("hints/cancel"_i18n, [] {});
    d->addButton(yes, [on_yes] { on_yes(); });
    d->open();
}
