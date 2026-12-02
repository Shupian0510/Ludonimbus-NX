// What every screen shares: texts in the user's language
// (resources/i18n/<language>/app.json), colours, times and sizes, the
// short and long status of a game, and the dialogs (busy, message,
// confirm) that work the way the Switch's own do.
#pragma once

#include "app.hpp"

#include <borealis.hpp>
#include <functional>
#include <string>

/// `app/<key>` in the user's language.
std::string tr(const std::string& key);
template <typename... Args>
std::string trf(const std::string& key, Args&&... args) {
    return brls::getStr("app/" + key, std::forward<Args>(args)...);
}

/// Colours that follow the system's light or dark theme.
NVGcolor color(const std::string& name);
void add_colors();

/// `2026-12-01T09:30:12Z` as this console's local time: `2026-12-01 18:30`.
std::string when(const std::string& iso);
std::string size_text(long long bytes);

/// The game's name in the system's language (its title id if it has none).
std::string game_name(const Row& r);
/// The short status of a game in the list, and its colour.
std::string status_text(const Row& r, NVGcolor& c);
/// What the status means, for the game's page.
std::string status_long(const Row& r);

/// A modal box with a spinner while the worker runs; the text can change.
void busy(const std::string& text);
void busy_text(const std::string& text);
void busy_done(std::function<void()> then = nullptr);
/// A message with one button.
void message(const std::string& text, std::function<void()> then = nullptr);
/// A question: `yes` runs `on_yes`, B or the other button cancels.
void confirm(const std::string& text, const std::string& yes, std::function<void()> on_yes);
