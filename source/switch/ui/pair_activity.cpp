#include "ui/screens.hpp"

#include <cstdio>

using namespace brls::literals;

namespace {

/// `1a2b3c4d5e6f…` as `1A2B 3C4D 5E6F 7A8B` (the first 16 characters, as
/// the PC shows them).
std::string short_fingerprint(const std::string& fp) {
    std::string out;
    for (size_t i = 0; i < 16 && i < fp.size(); i++) {
        if (i && i % 4 == 0) out += ' ';
        out += (char)toupper((unsigned char)fp[i]);
    }
    return out;
}

}  // namespace

PairActivity::PairActivity(bool first) : first_(first) {}

brls::View* PairActivity::createContentView() {
    auto* scroll = new brls::ScrollingFrame();
    auto* box = new brls::Box(brls::Axis::COLUMN);
    box->setPadding(30, 50, 30, 50);
    scroll->setContentView(box);
    auto* frame = new brls::AppletFrame(scroll);
    frame->setTitle(tr("pair/title"));
    frame->setIcon(BRLS_ASSET("img/logo.png"));

    auto* how = new brls::Label();
    how->setText(tr("pair/how"));
    how->setSingleLine(false);
    how->setMarginBottom(24);
    box->addView(how);
    note_ = new brls::Label();
    note_->setFontSize(18);
    note_->setTextColor(color("app/dim"));
    note_->setMarginBottom(12);
    box->addView(note_);
    list_ = new brls::Box(brls::Axis::COLUMN);
    box->addView(list_);

    frame->registerAction(tr("pair/search_again"), brls::BUTTON_X, [this](brls::View*) {
        search();
        return true;
    });
    if (first_) {
        // Nothing to go back to: B leaves, as on the first screen of any app.
        frame->registerAction(
            "hints/exit"_i18n, brls::BUTTON_B,
            [](brls::View*) {
                brls::Application::quit();
                return true;
            },
            false, false, brls::SOUND_BACK);
    }
    return frame;
}

void PairActivity::onContentAvailable() {
    search();
}

void PairActivity::search() {
    note_->setText(tr("pair/looking"));
    show({});
    App::get().discover([this](std::vector<FoundPc> pcs) {
        note_->setText(pcs.empty() ? tr("pair/none_found") : tr("pair/found"));
        show(pcs);
    });
}

void PairActivity::show(const std::vector<FoundPc>& pcs) {
    list_->clearViews();
    for (const auto& pc : pcs) {
        auto* c = new brls::DetailCell();
        c->setText(pc.name.empty() ? pc.host : pc.name);
        c->setDetailText(pc.host);
        c->addGestureRecognizer(new brls::TapGestureRecognizer(c));
        FoundPc chosen = pc;
        c->registerClickAction([this, chosen](brls::View*) {
            this->chosen(chosen);
            return true;
        });
        list_->addView(c);
    }
    auto* manual = new brls::DetailCell();
    manual->setText(tr("pair/enter_address"));
    manual->addGestureRecognizer(new brls::TapGestureRecognizer(manual));
    manual->registerClickAction([this](brls::View*) {
        brls::Application::getImeManager()->openForText(
            [this](std::string address) {
                if (address.empty()) return;
                FoundPc pc;
                pc.host = address;
                pc.port = 47716;
                this->chosen(pc);
            },
            tr("pair/address_title"), tr("pair/address_hint"), 39, "", brls::KEYBOARD_DISABLE_NONE);
        return true;
    });
    list_->addView(manual);
    brls::Application::giveFocus(list_->getChildren().front());
}

void PairActivity::chosen(FoundPc pc) {
    busy(trf("pair/connecting", pc.host));
    App::get().hello(pc, [pc](App::Hello h) {
        busy_done([pc, h] {
            if (!h.ok) {
                message(trf("pair/cant_reach", h.error));
                return;
            }
            if (h.protocol < PROTOCOL_MIN || h.protocol > PROTOCOL) {
                message(h.protocol < PROTOCOL_MIN ? tr("pair/pc_too_old") : tr("pair/app_too_old"));
                return;
            }
            std::string text = trf("pair/check", h.name.empty() ? pc.host : h.name, pc.host, short_fingerprint(h.fingerprint));
            if (!h.pairing) text += "\n\n" + tr("pair/not_pairing");
            confirm(text, tr("pair/they_match"), [pc, h] {
                brls::Application::getImeManager()->openForNumber(
                    [pc, h](long code) {
                        char digits[8];
                        snprintf(digits, sizeof digits, "%06ld", code);
                        busy(tr("pair/pairing"));
                        App::get().pair(pc, h.fingerprint, digits, [](bool ok, std::string msg) {
                            busy_done([ok, msg] {
                                if (!ok) {
                                    message(trf("pair/not_paired", msg));
                                    return;
                                }
                                message(trf("pair/paired", msg), [] { restart_main(); });
                            });
                        });
                    },
                    tr("pair/code_title"), tr("pair/code_hint"), 6);
            });
        });
    });
}
