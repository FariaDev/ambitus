/*
 * Ambitus
 *
 * @license GNU GPLv2 or later
 */

#include "SetupCard.h"

#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <system_error>

#include "ambitus/SettingsApply.h"
#include "ambitus/SettingsRows.h"
#include "control/Control.h"
#include "control/settings/Settings.h"
#include "gui/AmbitusMotion.h"
#include "library/SummaState.h"
#include "util/StringUtils.h"
#include "util/i18n.h"

namespace ambitus {

namespace {
constexpr int MARGIN = 32;          // the card is big, with the veil showing around it
constexpr double ART_SHARE = 0.38;  // .setup of the prototype: 38% for the symbol, the rest for the choices

void addClass(GtkWidget* w, const char* cls) { gtk_style_context_add_class(gtk_widget_get_style_context(w), cls); }

GtkWidget* label(const std::string& text, const char* cls) {
    GtkWidget* l = gtk_label_new(text.c_str());
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    addClass(l, cls);
    return l;
}

GtkWidget* wrapped(const std::string& text, const char* cls, int chars = 64) {
    GtkWidget* l = label(text, cls);
    gtk_label_set_line_wrap(GTK_LABEL(l), true);
    gtk_label_set_max_width_chars(GTK_LABEL(l), chars);
    return l;
}

void clickOf(GtkWidget* w, std::function<void()> f) {
    auto* fn = new std::function<void()>(std::move(f));
    g_signal_connect_data(
            w, "clicked", G_CALLBACK(+[](GtkWidget*, gpointer d) { (*static_cast<std::function<void()>*>(d))(); }), fn,
            [](gpointer d, GClosure*) { delete static_cast<std::function<void()>*>(d); }, GConnectFlags(0));
}

bool animationsOn(GtkWidget* w) { return !motion::reducedMotion(w); }
int fadeIn() { return static_cast<int>(motion::BASE_US / 1000); }
int fadeOut() { return static_cast<int>(motion::FAST_US / 1000); }

std::string shown(const fs::path& p) {
    const char* home = g_get_home_dir();
    return settingsrows::shownPath(std::string(char_cast(p.u8string())), home ? home : "");
}

fs::path pathOf(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

/// A segmented control: the buttons of `names`, `chosen` is on (-1: none); `picked` runs on a click
GtkWidget* segmented(const std::vector<std::string>& names, int chosen, std::function<void(int)> picked) {
    GtkWidget* seg = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    addClass(seg, "amb-seg");
    auto shared = std::make_shared<std::function<void(int)>>(std::move(picked));
    auto group = std::make_shared<std::vector<GtkWidget*>>();
    auto setting = std::make_shared<bool>(false);  // gtk_toggle_button_set_active also emits "clicked"
    for (size_t i = 0; i < names.size(); i++) {
        GtkWidget* b = gtk_toggle_button_new_with_label(names[i].c_str());
        gtk_widget_set_can_focus(b, true);
        gtk_widget_set_focus_on_click(b, false);
        group->push_back(b);
        gtk_container_add(GTK_CONTAINER(seg), b);
        clickOf(b, [shared, group, setting, i] {
            if (*setting) {
                return;
            }
            *setting = true;
            for (size_t k = 0; k < group->size(); k++) {
                gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON((*group)[k]), k == i);
            }
            *setting = false;
            (*shared)(static_cast<int>(i));
        });
    }
    *setting = true;
    for (size_t k = 0; k < group->size(); k++) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON((*group)[k]), static_cast<int>(k) == chosen);
    }
    *setting = false;
    return seg;
}

/// A choice with a name and a grey line under it; `on` is the chosen one
GtkWidget* option(const std::string& name, const std::string& sub, bool on, const std::string& tag,
                  std::function<void()> click) {
    GtkWidget* b = gtk_button_new();
    addClass(b, "amb-opt");
    if (on) {
        addClass(b, "on");
    }
    gtk_widget_set_focus_on_click(b, false);
    GtkWidget* col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget* head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(head), label(name, "amb-opt-name"), false, false, 0);
    if (!tag.empty()) {
        gtk_box_pack_start(GTK_BOX(head), label(tag, "amb-opt-tag"), false, false, 0);
    }
    gtk_box_pack_start(GTK_BOX(col), head, false, false, 0);
    GtkWidget* subLabel = label(sub, "amb-opt-sub");
    if (sub.size() > 40) {  // a long path gives way in the middle; a short line is shown whole
        gtk_label_set_ellipsize(GTK_LABEL(subLabel), PANGO_ELLIPSIZE_MIDDLE);
        gtk_label_set_max_width_chars(GTK_LABEL(subLabel), 60);
    }
    gtk_box_pack_start(GTK_BOX(col), subLabel, false, false, 0);
    gtk_container_add(GTK_CONTAINER(b), col);
    clickOf(b, std::move(click));
    return b;
}

}  // namespace

// There is one card at a time
static SetupCard* openCard = nullptr;

// ---------------------------------------------------------------------------------------------------------------------
// opening

namespace {
struct Pending {
    Control* ctrl;
    GtkOverlay* overlay;
    GtkWindow* window;  // weak: the window may be gone before the main loop gets here
};
}  // namespace

void SetupCard::openIfFirstTime(Control* ctrl, GtkOverlay* overlay, GtkWindow* window) {
    if (ctrl->getSettings()->getAmbitusSetupDone()) {
        return;
    }
    auto* p = new Pending{ctrl, overlay, window};
    g_object_add_weak_pointer(G_OBJECT(window), reinterpret_cast<gpointer*>(&p->window));
    g_idle_add(
            +[](gpointer d) -> gboolean {
                auto* p = static_cast<Pending*>(d);
                if (p->window) {
                    g_object_remove_weak_pointer(G_OBJECT(p->window), reinterpret_cast<gpointer*>(&p->window));
                    SetupCard::open(p->ctrl, p->overlay, p->window);
                }
                delete p;
                return G_SOURCE_REMOVE;
            },
            p);
}

void SetupCard::open(Control* ctrl, GtkOverlay* overlay, GtkWindow* window) {
    if (openCard) {
        return;
    }
    // owns itself: dismantle() deletes it after the fade out
    auto* card = new SetupCard(ctrl, overlay);
    card->show(window);
}

SetupCard::SetupCard(Control* ctrl, GtkOverlay* overlay): ctrl(ctrl) {
    openCard = this;
    Settings* s = ctrl->getSettings();

    // everything starts chosen: from what is saved, and from Summa (else the system) for the language
    const library::SummaState summa = library::loadSummaState();
    language = settingsapply::languageIndex(summa.language.empty() ? s->getPreferredLocale() : summa.language);
    initialLanguage = language;
    theme = initialTheme = settingsapply::themeIndex(ctrl);
    vault = settingsapply::summaVault();
    folder = vault.empty() ? Folder::OWN : Folder::SUMMA;

    build(overlay);
}

SetupCard::~SetupCard() {
    if (openCard == this) {
        openCard = nullptr;
    }
    if (dismantleSource) {
        g_source_remove(dismantleSource);
    }
    if (artSource) {
        g_source_remove(artSource);
    }
    if (chooser) {
        gtk_native_dialog_destroy(GTK_NATIVE_DIALOG(chooser));
        g_object_unref(chooser);
    }
    if (focusBack) {
        g_object_remove_weak_pointer(G_OBJECT(focusBack), reinterpret_cast<gpointer*>(&focusBack));
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// the widgets

void SetupCard::build(GtkOverlay* overlay) {
    // the veil covers the window and takes the clicks: a slip of the mouse does not close the card
    revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(revealer), GTK_REVEALER_TRANSITION_TYPE_CROSSFADE);
    GtkWidget* clicks = gtk_event_box_new();
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(clicks), false);
    g_signal_connect(clicks, "button-press-event",
                     G_CALLBACK(+[](GtkWidget*, GdkEventButton*, gpointer) -> gboolean { return TRUE; }), nullptr);
    GtkWidget* veil = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    addClass(veil, "amb-cmd-veil");
    gtk_container_add(GTK_CONTAINER(clicks), veil);
    gtk_container_add(GTK_CONTAINER(revealer), clicks);

    card = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    addClass(card, "amb-cmd");
    addClass(card, "amb-dlg");
    addClass(card, "amb-set");
    addClass(card, "amb-setup");
    gtk_widget_set_halign(card, GTK_ALIGN_FILL);
    gtk_widget_set_valign(card, GTK_ALIGN_FILL);
    gtk_widget_set_vexpand(card, true);
    gtk_widget_set_margin_top(card, MARGIN);
    gtk_widget_set_margin_bottom(card, MARGIN);
    gtk_widget_set_margin_start(card, MARGIN + 8);
    gtk_widget_set_margin_end(card, MARGIN + 8);
    gtk_widget_set_can_focus(card, true);
    gtk_container_add(GTK_CONTAINER(veil), card);

    // the symbol
    art = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    addClass(art, "amb-setup-art");
    gtk_widget_set_valign(art, GTK_ALIGN_FILL);
    GtkWidget* middle = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_widget_set_valign(middle, GTK_ALIGN_CENTER);
    GtkWidget* glyph = gtk_label_new("∂");
    addClass(glyph, "amb-setup-glyph");
    gtk_box_pack_start(GTK_BOX(middle), glyph, false, false, 0);
    gtk_box_pack_start(GTK_BOX(art), middle, true, true, 0);
    gtk_box_pack_start(GTK_BOX(card), art, false, false, 0);
    // 38% of the card; the width is asked for outside of the allocation, which does not lay out again by itself
    g_signal_connect(card, "size-allocate", G_CALLBACK(+[](GtkWidget*, GdkRectangle* a, SetupCard* self) {
                         self->wantedArt = static_cast<int>(a->width * ART_SHARE);
                         if (self->artSource) {
                             return;
                         }
                         self->artSource = g_idle_add(
                                 +[](gpointer d) -> gboolean {
                                     auto* self = static_cast<SetupCard*>(d);
                                     self->artSource = 0;
                                     int now = 0;
                                     gtk_widget_get_size_request(self->art, &now, nullptr);
                                     if (std::abs(now - self->wantedArt) > 1) {
                                         gtk_widget_set_size_request(self->art, self->wantedArt, -1);
                                     }
                                     return G_SOURCE_REMOVE;
                                 },
                                 self);
                     }),
                     this);

    // the title, the choices and the button
    GtkWidget* pane = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    addClass(pane, "amb-setup-pane");
    gtk_box_pack_start(GTK_BOX(card), pane, true, true, 0);

    GtkWidget* title = label(_("Welcome to Ambitus."), "amb-setup-title");
    gtk_label_set_line_wrap(GTK_LABEL(title), true);
    gtk_box_pack_start(GTK_BOX(pane), title, false, false, 0);

    GtkWidget* scroll = gtk_scrolled_window_new(nullptr, nullptr);
    addClass(scroll, "amb-set-scroll");
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    addClass(body, "amb-setup-body");
    gtk_container_add(GTK_CONTAINER(scroll), body);
    gtk_box_pack_start(GTK_BOX(pane), scroll, true, true, 0);

    GtkWidget* foot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    addClass(foot, "amb-dlg-foot");
    GtkWidget* later = wrapped(_("All of this can be changed later, in Settings."), "amb-setup-cap", 40);
    gtk_widget_set_valign(later, GTK_ALIGN_CENTER);
    gtk_box_pack_start(GTK_BOX(foot), later, true, true, 0);
    GtkWidget* open = gtk_button_new_with_label(C_("setup", "Open the library"));
    addClass(open, "amb-dlg-primary");
    gtk_widget_set_focus_on_click(open, false);
    gtk_widget_set_valign(open, GTK_ALIGN_CENTER);
    clickOf(open, [this] { finish(true); });
    gtk_box_pack_end(GTK_BOX(foot), open, false, false, 0);
    gtk_box_pack_end(GTK_BOX(pane), foot, false, false, 0);

    // Enter on the card itself accepts what is chosen; Esc keeps the defaults
    g_signal_connect(card, "key-press-event",
                     G_CALLBACK(+[](GtkWidget* w, GdkEventKey* e, SetupCard* self) -> gboolean {
                         if (e->keyval == GDK_KEY_Escape) {
                             self->finish(false);
                             return TRUE;
                         }
                         GtkWidget* top = gtk_widget_get_toplevel(w);
                         if ((e->keyval == GDK_KEY_Return || e->keyval == GDK_KEY_KP_Enter) && GTK_IS_WINDOW(top) &&
                             gtk_window_get_focus(GTK_WINDOW(top)) == w) {
                             self->finish(true);
                             return TRUE;
                         }
                         return FALSE;
                     }),
                     this);

    // once faded out, the card is taken away
    g_signal_connect_swapped(revealer, "notify::child-revealed", G_CALLBACK(+[](SetupCard* self) {
                                 auto* r = GTK_REVEALER(self->revealer);
                                 if (!gtk_revealer_get_child_revealed(r) && !gtk_revealer_get_reveal_child(r)) {
                                     self->scheduleDismantle();
                                 }
                             }),
                             this);
    g_signal_connect_swapped(revealer, "destroy", G_CALLBACK(+[](SetupCard* self) { self->onRevealerDestroyed(); }),
                             this);
    buildBody();
    gtk_widget_show_all(revealer);
    gtk_overlay_add_overlay(overlay, revealer);
}

void SetupCard::show(GtkWindow* window) {
    focusBack = gtk_window_get_focus(window);
    if (focusBack) {
        g_object_add_weak_pointer(G_OBJECT(focusBack), reinterpret_cast<gpointer*>(&focusBack));
    }
    gtk_revealer_set_transition_duration(GTK_REVEALER(revealer), animationsOn(revealer) ? fadeIn() : 0);
    gtk_revealer_set_reveal_child(GTK_REVEALER(revealer), true);
    gtk_widget_realize(card);
    gtk_widget_grab_focus(card);
}

void SetupCard::buildBody() {
    gtk_container_foreach(GTK_CONTAINER(body), +[](GtkWidget* c, gpointer) { gtk_widget_destroy(c); }, nullptr);
    buildFolders();
    buildLook();
    gtk_widget_show_all(body);
}

void SetupCard::buildLook() {
    auto labelled = [this](const char* name, GtkWidget* control) {
        gtk_box_pack_start(GTK_BOX(body), label(name, "amb-opt-label"), false, false, 0);
        gtk_widget_set_halign(control, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(body), control, false, false, 0);
    };
    labelled(_("Language"), segmented({"Português", "English"}, language, [this](int i) { language = i; }));
    // the theme is shown at once, so the card itself answers
    labelled(_("Theme"), segmented({_("System"), _("Light"), _("Dark")}, theme, [this](int i) {
                 theme = i;
                 settingsapply::applyTheme(ctrl, i);
             }));
}

fs::path SetupCard::ownFolder() const {
    const char* docs = g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS);
    fs::path base = docs ? fs::path(std::u8string(docs, docs + strlen(docs))) : pathOf(g_get_home_dir()) / "Documents";
    return base / pathOf(_("Notebooks"));
}

void SetupCard::buildFolders() {
    gtk_box_pack_start(GTK_BOX(body), label(_("Where do your notebooks live?"), "amb-opt-label"), false, false, 0);
    GtkWidget* list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    if (!vault.empty()) {
        gtk_box_pack_start(
                GTK_BOX(list),
                option(_("The same folder as Summa"),
                       shown(pathOf(vault)) + " · " + _("the subjects of Summa become the folders of the library"),
                       folder == Folder::SUMMA, _("recommended"),
                       [this] {
                           folder = Folder::SUMMA;
                           buildBody();
                       }),
                false, false, 0);
    }
    gtk_box_pack_start(GTK_BOX(list),
                       option(_("A folder only for Ambitus"), shown(ownFolder()), folder == Folder::OWN, "",
                              [this] {
                                  folder = Folder::OWN;
                                  buildBody();
                              }),
                       false, false, 0);
    gtk_box_pack_start(
            GTK_BOX(list),
            option(_("Choose another…"),
                   folder == Folder::PICKED ? shown(picked) : std::string(_("any folder, even a synced one")),
                   folder == Folder::PICKED, "", [this] { chooseFolder(); }),
            false, false, 0);
    gtk_box_pack_start(GTK_BOX(body), list, false, false, 0);
    gtk_box_pack_start(GTK_BOX(body),
                       wrapped(_("The notebooks are plain .xopp files: they open in Xournal++ too."), "amb-setup-cap"),
                       false, false, 0);
}

void SetupCard::chooseFolder() {
    if (chooser) {
        return;
    }
    GtkWindow* window = GTK_WINDOW(gtk_widget_get_toplevel(card));
    chooser = gtk_file_chooser_native_new(_("Folder of the notebooks"), window, GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER,
                                          _("Choose"), _("_Cancel"));
    g_signal_connect(chooser, "response", G_CALLBACK(+[](GtkNativeDialog* dlg, int response, gpointer d) {
                         auto* self = static_cast<SetupCard*>(d);
                         if (response == GTK_RESPONSE_ACCEPT) {
                             GFile* f = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(dlg));
                             if (f) {
                                 self->picked =
                                         Util::fromGFile(xoj::util::GObjectSPtr<GFile>(f, xoj::util::adopt).get());
                                 self->folder = Folder::PICKED;
                             }
                         }
                         self->chooser = nullptr;
                         gtk_native_dialog_destroy(dlg);
                         g_object_unref(dlg);
                         if (!self->closing && self->revealer) {
                             self->buildBody();
                         }
                     }),
                     this);
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(chooser));
}

// ---------------------------------------------------------------------------------------------------------------------
// finishing

void SetupCard::finish(bool apply) {
    if (closing) {
        return;
    }
    closing = true;
    Settings* s = ctrl->getSettings();
    if (apply) {
        // the same settings, written the same way, as the Settings screen
        if (language >= 0 && language != initialLanguage) {
            settingsapply::applyLanguage(ctrl, language);
        }
        switch (folder) {
            case Folder::SUMMA:
                if (!s->getAmbitusNotebooksFolder().empty()) {
                    s->setAmbitusNotebooksFolder("");
                }
                break;
            case Folder::OWN: {
                std::error_code ec;
                fs::create_directories(ownFolder(), ec);
                settingsapply::applyNotebooksFolder(ctrl, ownFolder());
                break;
            }
            case Folder::PICKED:
                settingsapply::applyNotebooksFolder(ctrl, picked);
                break;
        }
    } else if (theme != initialTheme) {
        settingsapply::applyTheme(ctrl, initialTheme);  // the theme was shown at once; Esc keeps the default
    }
    s->setAmbitusSetupDone(true);
    close();
}

void SetupCard::close() {
    gtk_revealer_set_transition_duration(GTK_REVEALER(revealer), animationsOn(revealer) ? fadeOut() : 0);
    gtk_revealer_set_reveal_child(GTK_REVEALER(revealer), false);
    // without a transition, child-revealed does not change after the revealer is off
    if (!animationsOn(revealer)) {
        gtk_widget_hide(revealer);
        scheduleDismantle();
    }
    if (focusBack && gtk_widget_get_mapped(focusBack)) {
        gtk_widget_grab_focus(focusBack);
    }
}

void SetupCard::scheduleDismantle() {
    if (dismantleSource) {
        return;
    }
    dismantleSource = g_idle_add(
            +[](gpointer d) -> gboolean {
                auto* self = static_cast<SetupCard*>(d);
                self->dismantleSource = 0;
                self->dismantle();
                return G_SOURCE_REMOVE;
            },
            this);
}

void SetupCard::dismantle() {
    dismantling = true;
    if (revealer) {
        gtk_widget_destroy(revealer);  // onRevealerDestroyed runs, without deleting
    }
    delete this;
}

void SetupCard::onRevealerDestroyed() {
    revealer = nullptr;
    if (openCard == this) {
        openCard = nullptr;
    }
    if (!dismantling) {
        delete this;  // the window itself is going away
    }
}

}  // namespace ambitus
