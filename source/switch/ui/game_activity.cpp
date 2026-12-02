#include "ui/screens.hpp"

using namespace brls::literals;

namespace {

GameActivity* game_activity = nullptr;

const Row* find_row(const Shown& s, const std::string& key) {
    for (const auto& r : s.rows)
        if (row_key(r) == key) return &r;
    return nullptr;
}

brls::DetailCell* action_cell(const std::string& title, const std::string& detail) {
    auto* c = new brls::DetailCell();
    c->setText(title);
    c->setDetailText(detail);
    c->addGestureRecognizer(new brls::TapGestureRecognizer(c));
    return c;
}

/// After an action: the new state on every screen, the outcome said.
void after(bool ok, const std::string& msg) {
    busy_done([ok, msg] {
        MainActivity::reload();
        GameActivity::reload();
        if (ok) {
            if (!msg.empty()) brls::Application::notify(msg);
        } else {
            message(msg);
        }
    });
}

}  // namespace

GameActivity::GameActivity(std::string key) : key_(std::move(key)) {
    game_activity = this;
}

brls::View* GameActivity::createContentView() {
    Shown s = App::get().shown();
    const Row* r = find_row(s, key_);
    auto* scroll = new brls::ScrollingFrame();
    body_ = new brls::Box(brls::Axis::COLUMN);
    body_->setPadding(30, 50, 30, 50);
    scroll->setContentView(body_);
    auto* frame = new brls::AppletFrame(scroll);
    frame->setTitle(r ? game_name(*r) : "");
    fill();
    return frame;
}

GameActivity::~GameActivity() {
    if (game_activity == this) game_activity = nullptr;
}

void GameActivity::fill() {
    Shown s = App::get().shown();
    const Row* r = find_row(s, key_);
    // Keep the focus on the same action after the page is filled again.
    int focused = -1, i = 0;
    for (auto* v : body_->getChildren()) {
        if (brls::Application::getCurrentFocus() == v) focused = i;
        i++;
    }
    body_->clearViews();
    if (!r) return;
    std::string key = key_;

    // The game: icon, name, whose saves, what its status means.
    auto* top = new brls::Box(brls::Axis::ROW);
    top->setAlignItems(brls::AlignItems::CENTER);
    top->setMarginBottom(30);
    auto* icon = new brls::Image();
    icon->setDimensions(144, 144);
    if (auto data = App::get().icon(r->game.title)) icon->setImageFromMem(data->data(), (int)data->size());
    top->addView(icon);
    auto* text = new brls::Box(brls::Axis::COLUMN);
    text->setMarginLeft(30);
    text->setGrow(1);
    auto* name = new brls::Label();
    name->setText(game_name(*r));
    name->setFontSize(28);
    name->setSingleLine(false);
    text->addView(name);
    auto* who = new brls::Label();
    who->setText(trf("game/whose", r->nickname) + (r->game.version.empty() ? "" : "  ·  " + trf("game/version", r->game.version)));
    who->setFontSize(18);
    who->setTextColor(color("app/dim"));
    who->setMarginTop(8);
    text->addView(who);
    NVGcolor c;
    std::string short_status = status_text(*r, c);
    auto* status = new brls::Label();
    status->setText(status_long(*r));
    status->setSingleLine(false);
    status->setTextColor(c);
    status->setMarginTop(14);
    text->addView(status);
    top->addView(text);
    body_->addView(top);

    // A: back up. What it would do.
    const std::string& st = r->remote.status;
    std::string would = !r->readable                                ? short_status
                        : st == "upload"                            ? tr("status/not_backed_up")
                        : r->changed                                ? tr("game/has_new")
                        : st == "synced"                            ? tr("status/backed_up")
                                                                    : tr("game/nothing_new");
    auto* backup = action_cell(tr("game/back_up"), would);
    if (r->changed || st == "upload") backup->setDetailTextColor(color("app/newer"));
    backup->registerClickAction([key](brls::View*) {
        busy(tr("busy/backing_up"));
        App::get().backup(key, after);
        return true;
    });
    body_->addView(backup);

    // X: take a save from the cloud.
    std::string newest = r->remote.head.id.empty() ? tr("game/no_cloud_save")
                                                   : r->remote.head.device_name + " · " + when(r->remote.head.created_at);
    auto* take = action_cell(tr("game/take"), newest);
    std::string game = game_name(*r);
    take->registerClickAction([key, game](brls::View*) {
        busy(tr("busy/asking"));
        App::get().sources(key, [key, game](bool ok, Sources list, std::string err) {
            busy_done([ok, list, err, key, game] {
                if (!ok) {
                    message(err);
                } else if (list.items.empty()) {
                    // Without the PC, only what it readied can be taken: say
                    // where the rest is.
                    message(App::get().shown().link == Link::Direct ? tr("take/none_direct") : tr("take/none"));
                } else {
                    brls::Application::pushActivity(new TakeActivity(key, game, list));
                }
            });
        });
        return true;
    });
    body_->addView(take);

    // L: put back what was here before the last take.
    auto u = s.undoable.find(key);
    if (u != s.undoable.end() && u->second) {
        auto* undo = action_cell(tr("game/undo"), "");
        undo->registerClickAction([key](brls::View*) {
            confirm(tr("game/undo_confirm"), tr("game/undo_yes"), [key] {
                busy(tr("busy/undoing"));
                App::get().undo(key, after);
            });
            return true;
        });
        body_->addView(undo);
    }

    // What happened last.
    if (!r->note.empty()) {
        auto* note = new brls::Label();
        note->setText(r->note);
        note->setSingleLine(false);
        note->setFontSize(18);
        note->setTextColor(color("app/dim"));
        note->setMargins(24, 20, 0, 20);
        body_->addView(note);
    }
    if (s.link == Link::Direct) {
        auto* note = new brls::Label();
        note->setText(tr("game/direct_note"));
        note->setSingleLine(false);
        note->setFontSize(16);
        note->setTextColor(color("app/dim"));
        note->setMargins(24, 20, 0, 20);
        body_->addView(note);
    }

    auto& children = body_->getChildren();
    if (focused >= 0 && focused < (int)children.size() && children[focused]->isFocusable()) brls::Application::giveFocus(children[focused]);
}

void GameActivity::reload() {
    if (game_activity && game_activity->body_) game_activity->fill();
}

// ---------------------------------------------------------------------------

TakeActivity::TakeActivity(std::string key, std::string game, Sources list) : key_(std::move(key)), game_(std::move(game)), list_(std::move(list)) {}

brls::View* TakeActivity::createContentView() {
    auto* scroll = new brls::ScrollingFrame();
    auto* box = new brls::Box(brls::Axis::COLUMN);
    box->setPadding(30, 50, 30, 50);
    scroll->setContentView(box);
    auto* frame = new brls::AppletFrame(scroll);
    frame->setTitle(trf("take/title", game_));

    auto* hint = new brls::Label();
    hint->setText(tr("take/hint"));
    hint->setSingleLine(false);
    hint->setFontSize(18);
    hint->setTextColor(color("app/dim"));
    hint->setMarginBottom(20);
    box->addView(hint);

    // This Switch's newest, the kept ones, other Switches', other versions,
    // then the older ones.
    const std::vector<std::pair<std::string, std::string>> groups = {
        {"this", tr("take/group_this")}, {"kept", tr("take/group_kept")}, {"switch", tr("take/group_switch")},
        {"platform", tr("take/group_platform")}, {"auto", tr("take/group_auto")},
    };
    std::string key = key_, game = game_;
    Sources list = list_;
    for (const auto& [group, label] : groups) {
        bool any = false;
        for (const auto& item : list_.items) {
            if (item.group != group) continue;
            if (!any) {
                auto* h = new brls::Header();
                h->setTitle(label);
                box->addView(h);
                any = true;
            }
            std::string what = item.label.empty() ? item.device_name : item.label;
            if (group == "platform" && !item.device_name.empty() && item.device_name != what) what += " · " + item.device_name;
            if (group == "this") what = item.device_name.empty() ? tr("take/this_switch") : item.device_name;
            std::string detail = when(item.created_at);
            if (item.head) detail += "  " + tr("take/newest");
            if (item.convert) detail += "  " + tr("take/needs_conversion");
            auto* c = new brls::DetailCell();
            c->setText(what);
            c->setDetailText(detail);
            c->addGestureRecognizer(new brls::TapGestureRecognizer(c));
            Source chosen = item;
            c->registerClickAction([key, game, list, chosen, what](brls::View*) {
                std::string text = trf("take/confirm", what, when(chosen.created_at));
                if (chosen.convert) text += "\n\n" + trf("take/converted", what);
                confirm(text, tr("take/overwrite"), [key, list, chosen] {
                    busy(tr("busy/keeping"));
                    App::get().on_progress = [](const std::string& what) { busy_text(what); };
                    App::get().take(key, list, chosen, [](bool ok, std::string msg) {
                        App::get().on_progress = nullptr;
                        busy_done([ok, msg] {
                            if (ok) {
                                // Back to the game's page, which shows the new state.
                                brls::Application::popActivity(brls::TransitionAnimation::FADE, [msg] {
                                    MainActivity::reload();
                                    GameActivity::reload();
                                    brls::Application::notify(msg);
                                });
                            } else {
                                MainActivity::reload();
                                GameActivity::reload();
                                message(msg);
                            }
                        });
                    });
                });
                return true;
            });
            box->addView(c);
        }
    }
    return frame;
}
