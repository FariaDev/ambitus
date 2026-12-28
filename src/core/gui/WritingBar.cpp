#include "WritingBar.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ambitus/ScreenReader.h"  // for name
#include "ambitus/Tape.h"
#include "ambitus/ToolKeys.h"
#include "control/Control.h"
#include "control/ToolEnums.h"
#include "control/settings/Settings.h"
#include "control/tools/StrokeStabilizerEnum.h"
#include "model/Font.h"
#include "util/Color.h"
#include "util/GVariantTemplate.h"
#include "util/GtkUtil.h"
#include "util/i18n.h"

#include "AmbitusMotion.h"
#include "AmbitusTip.h"
#include "FocusReveal.h"
#include "MainWindow.h"
#include "RadialMenu.h"

namespace ambitus {

namespace {

constexpr int BAR_EDGE = 18;    ///< The bar's distance from the edge it is at
constexpr int REVEAL_DROP = 6;  ///< How far towards the edge it starts, when it comes back in the Focus
constexpr guint REVEAL_POLL_MS = 50;  ///< How often the Focus mode looks at the pointer

// ---------------------------------------------------------------------------------------------------------------------
// Every tool of the panel. The ids are what the settings save: never change one.
// ---------------------------------------------------------------------------------------------------------------------

enum class Kind {
    TOOL,    ///< A tool of the select-tool action
    MODE,    ///< A drawing type of the pen (a boolean action of the window)
    TOGGLE,  ///< Something laid on the page (a boolean action of the window): it goes with any tool
};

struct Item {
    const char* id;
    Kind kind;
    ToolType tool;       ///< TOOL: the tool to select
    const char* action;  ///< MODE and TOGGLE: the action of the window, without "win."
    const char* icon;
    const char* name;
    int group;
    bool inComplete = true;  ///< Whether the complete bar has it (else only the panel, to be pinned)
};

constexpr const char* GROUPS[] = {N_("Write"), N_("Select"), N_("Shapes"), N_("Insert"), N_("Page tools")};

constexpr Item ITEMS[] = {
        {"pencil", Kind::TOOL, TOOL_PEN, nullptr, "xopp-tool-pencil", N_("Pen"), 0},
        {"highlighter", Kind::TOOL, TOOL_HIGHLIGHTER, nullptr, "xopp-tool-highlighter", N_("Marker"), 0},
        {"eraser", Kind::TOOL, TOOL_ERASER, nullptr, "xopp-tool-eraser", N_("Eraser"), 0},
        {"tape", Kind::TOOL, TOOL_TAPE, nullptr, "xopp-tape", N_("Study tape"), 0},
        {"laser", Kind::TOOL, TOOL_LASER_POINTER_PEN, nullptr, "xopp-laser-pointer", N_("Laser pointer"), 0},

        // the options of the lasso have the rectangle and the object too
        {"lasso", Kind::TOOL, TOOL_SELECT_REGION, nullptr, "xopp-select-lasso", N_("Lasso"), 1},
        {"rectsel", Kind::TOOL, TOOL_SELECT_RECT, nullptr, "xopp-select-rect", N_("Rectangle"), 1, false},
        {"objsel", Kind::TOOL, TOOL_SELECT_OBJECT, nullptr, "xopp-object-select", N_("Object"), 1},
        {"pdftext", Kind::TOOL, TOOL_SELECT_PDF_TEXT_LINEAR, nullptr, "xopp-select-pdf-text-ht", N_("Text of the PDF"),
         1},

        {"shapes", Kind::MODE, TOOL_NONE, "tool-draw-shape-recognizer", "xopp-shape-recognizer", N_("Shapes"), 2},
        {"line", Kind::MODE, TOOL_NONE, "tool-draw-line", "xopp-draw-line", N_("Line"), 2},
        {"arrow", Kind::MODE, TOOL_NONE, "tool-draw-arrow", "xopp-draw-arrow", N_("Arrow"), 2},
        {"rect", Kind::MODE, TOOL_NONE, "tool-draw-rectangle", "xopp-draw-rect", N_("Rectangle"), 2},
        {"ellipse", Kind::MODE, TOOL_NONE, "tool-draw-ellipse", "xopp-draw-ellipse", N_("Ellipse"), 2},
        {"spline", Kind::MODE, TOOL_NONE, "tool-draw-spline", "xopp-draw-spline", N_("Curve"), 2},
        {"axes", Kind::MODE, TOOL_NONE, "tool-draw-coordinate-system", "xopp-draw-coordinate-system", N_("Axes"), 2},

        {"text", Kind::TOOL, TOOL_TEXT, nullptr, "xopp-tool-text", N_("Text"), 3},
        {"latex", Kind::TOOL, TOOL_LATEX, nullptr, "xopp-tool-math-tex", N_("Formula"), 3},
        {"image", Kind::TOOL, TOOL_IMAGE, nullptr, "xopp-tool-image", N_("Image"), 3},
        {"link", Kind::TOOL, TOOL_LINK, nullptr, "xopp-tool-link", N_("Link"), 3},

        {"hand", Kind::TOOL, TOOL_HAND, nullptr, "xopp-hand", N_("Move the page"), 4},
        {"vspace", Kind::TOOL, TOOL_VERTICAL_SPACE, nullptr, "xopp-vertical-space", N_("Open space"), 4},
        {"setsquare", Kind::TOGGLE, TOOL_NONE, "setsquare", "xopp-setsquare", N_("Setsquare"), 4},
        {"compass", Kind::TOGGLE, TOOL_NONE, "compass", "xopp-compass", N_("Compass"), 4},
};

const Item* findItem(const std::string& id) {
    for (auto const& it: ITEMS) {
        if (id == it.id) {
            return &it;
        }
    }
    return nullptr;
}

void addClass(GtkWidget* w, const char* c) { gtk_style_context_add_class(gtk_widget_get_style_context(w), c); }

GtkWidget* actionButton(const char* action, GVariant* target, const char* tooltip) {
    GtkWidget* b = gtk_toggle_button_new();
    gtk_actionable_set_action_name(GTK_ACTIONABLE(b), action);
    gtk_actionable_set_action_target_value(GTK_ACTIONABLE(b), target);
    gtk_widget_set_tooltip_text(b, tooltip);
    gtk_widget_set_can_focus(b, false);
    gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    xoj::util::gtk::setToggleButtonUnreleasable(GTK_TOGGLE_BUTTON(b));
    return b;
}

/// Between two groups of the bar; `lying` when the bar is at the top or at the bottom
GtkWidget* separator(bool lying) {
    GtkWidget* s = gtk_separator_new(lying ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL);
    addClass(s, lying ? "amb-pal-sep" : "amb-pal-sep-v");
    return s;
}

/// A dot drawn in the button: a colour swatch, or a size sample in the text colour
struct Dot {
    double r, g, b;
    double diameter;
    bool swatch;
};

gboolean drawDot(GtkWidget* w, cairo_t* cr, Dot* dot) {
    double cx = gtk_widget_get_allocated_width(w) / 2.0;
    double cy = gtk_widget_get_allocated_height(w) / 2.0;
    GtkWidget* button = gtk_widget_get_parent(w);
    bool on = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(button));
    if (dot->swatch) {
        if (on) {  // ring around the chosen colour
            GdkRGBA fg;
            gtk_style_context_get_color(gtk_widget_get_style_context(button), gtk_widget_get_state_flags(button), &fg);
            gdk_cairo_set_source_rgba(cr, &fg);
            cairo_set_line_width(cr, 1.5);
            cairo_arc(cr, cx, cy, dot->diameter / 2 + 3, 0, 2 * M_PI);
            cairo_stroke(cr);
        }
        cairo_set_source_rgb(cr, dot->r, dot->g, dot->b);
        // the dark ink would vanish on the dark theme: a thin light ring keeps it visible
        GdkRGBA text;
        gtk_style_context_get_color(gtk_widget_get_style_context(button), gtk_widget_get_state_flags(button), &text);
        if (text.green > 0.5 && dot->g < 0.2) {
            cairo_arc(cr, cx, cy, dot->diameter / 2, 0, 2 * M_PI);
            cairo_fill_preserve(cr);
            cairo_set_source_rgb(cr, 0xf4 / 255.0, 0xf4 / 255.0, 0xf4 / 255.0);
            cairo_set_line_width(cr, 1);
            cairo_stroke(cr);
            return true;
        }
    } else {
        GdkRGBA fg;
        gtk_style_context_get_color(gtk_widget_get_style_context(button), gtk_widget_get_state_flags(button), &fg);
        gdk_cairo_set_source_rgba(cr, &fg);
    }
    cairo_arc(cr, cx, cy, dot->diameter / 2, 0, 2 * M_PI);
    cairo_fill(cr);
    return true;
}

GtkWidget* dotButton(const char* action, GVariant* target, const char* tooltip, Dot dot, const char* cls) {
    GtkWidget* b = actionButton(action, target, tooltip);
    addClass(b, cls);
    GtkWidget* area = gtk_drawing_area_new();
    gtk_widget_set_size_request(area, 22, 22);
    auto* d = new Dot(dot);
    g_signal_connect_data(
            area, "draw", G_CALLBACK(drawDot), d, +[](gpointer p, GClosure*) { delete static_cast<Dot*>(p); },
            GConnectFlags(0));
    // redraw the ring when the state changes
    g_signal_connect_swapped(b, "toggled", G_CALLBACK(gtk_widget_queue_draw), area);
    gtk_container_add(GTK_CONTAINER(b), area);
    return b;
}

// ---------------------------------------------------------------------------------------------------------------------
// Tooltips: the name and, dimmed, the shortest shortcut the app has for it
// ---------------------------------------------------------------------------------------------------------------------

struct TipInfo {
    std::string name;
    ToolType keyTool;  ///< The tool whose single key is shown (TOOL_NONE: none)
};

/// The shortcut of a button: the single key of its tool (ToolKeys), else the first accelerator the application
/// registered for the button's action, else nothing
std::string shortcutOf(GtkWidget* w, TipInfo const& info) {
    if (info.keyTool != TOOL_NONE) {
        for (unsigned int k = 'a'; k <= 'z'; k++) {
            if (auto t = ambitus::toolForKey(k); t && *t == info.keyTool) {
                return std::string(1, static_cast<char>(g_ascii_toupper(static_cast<gchar>(k))));
            }
        }
    }
    GtkWidget* top = gtk_widget_get_toplevel(w);
    const char* action = gtk_actionable_get_action_name(GTK_ACTIONABLE(w));
    if (!GTK_IS_WINDOW(top) || !action) {
        return "";
    }
    GtkApplication* app = gtk_window_get_application(GTK_WINDOW(top));
    if (!app) {
        return "";
    }
    GVariant* target = gtk_actionable_get_action_target_value(GTK_ACTIONABLE(w));
    gchar* detailed = g_action_print_detailed_name(action, target);
    gchar** accels = gtk_application_get_accels_for_action(app, detailed);
    std::string out;
    if (accels && accels[0]) {
        guint key = 0;
        GdkModifierType mods = GdkModifierType(0);
        gtk_accelerator_parse(accels[0], &key, &mods);
        if (key != 0) {
            gchar* label = gtk_accelerator_get_label(key, mods);
            out = label;
            g_free(label);
        }
    }
    g_strfreev(accels);
    g_free(detailed);
    return out;
}

std::string escapeMarkup(const std::string& text) {
    gchar* e = g_markup_escape_text(text.c_str(), -1);
    std::string out = e;
    g_free(e);
    return out;
}

std::string tipMarkup(GtkWidget* w, TipInfo const& info) {
    gchar* name = g_markup_escape_text(info.name.c_str(), -1);
    std::string markup = name;
    g_free(name);
    if (std::string key = shortcutOf(w, info); !key.empty()) {
        gchar* k = g_markup_escape_text(key.c_str(), -1);
        markup += "  <span alpha=\"70%\">";
        markup += k;
        markup += "</span>";
        g_free(k);
    }
    return markup;
}

/// The buttons of the palette lie over the page, where the tooltips of GTK do not show: see AmbitusTip.h
void setTip(GtkWidget* w, const char* name, ToolType keyTool) {
    setOverlayTip(w, [w, info = TipInfo{name, keyTool}]() { return tipMarkup(w, info); });
}

// ---------------------------------------------------------------------------------------------------------------------
// The popover of a tool: its options, each one wired to a setting or an action Xournal++ already has
// ---------------------------------------------------------------------------------------------------------------------

GtkWidget* sectionLabel(const char* text, bool first) {
    gchar* up = g_utf8_strup(text, -1);
    GtkWidget* l = gtk_label_new(up);
    g_free(up);
    gtk_widget_set_halign(l, GTK_ALIGN_START);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    addClass(l, "amb-opt-label");
    gtk_widget_set_margin_top(l, first ? 0 : 10);
    gtk_widget_set_margin_bottom(l, 6);
    return l;
}

struct SegItem {
    const char* label;
    const char* action;
    GVariant* target;
};

/// Linked buttons, one bound to each value of a stateful action
GtkWidget* segmented(std::initializer_list<SegItem> items) {
    GtkWidget* seg = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    addClass(seg, "amb-seg");
    gtk_widget_set_halign(seg, GTK_ALIGN_START);
    for (auto const& it: items) {
        GtkWidget* b = actionButton(it.action, it.target, nullptr);
        gtk_button_set_label(GTK_BUTTON(b), it.label);
        gtk_box_pack_start(GTK_BOX(seg), b, false, false, 0);
    }
    return seg;
}

/// The action group of the window ("win."), seen from any widget inside it
GActionGroup* winActions(GtkWidget* w) { return gtk_widget_get_action_group(w, "win"); }

struct SizeScale {
    const char* action;  ///< Without "win.": tool-pen-size, tool-highlighter-size
    bool syncing = false;
};

/// The five thicknesses Xournal++ has for a tool, from very fine to very thick, on a scale
GtkWidget* sizeScale(const char* action) {
    GtkWidget* s = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, TOOL_SIZE_VERY_FINE, TOOL_SIZE_VERY_THICK, 1);
    screenreader::name(s, _("Thickness"));
    gtk_scale_set_draw_value(GTK_SCALE(s), false);
    gtk_scale_set_digits(GTK_SCALE(s), 0);
    gtk_range_set_round_digits(GTK_RANGE(s), 0);
    for (int i = TOOL_SIZE_VERY_FINE; i <= TOOL_SIZE_VERY_THICK; i++) {
        gtk_scale_add_mark(GTK_SCALE(s), i, GTK_POS_BOTTOM, nullptr);
    }
    gtk_widget_set_can_focus(s, false);
    auto* data = new SizeScale{action};
    g_signal_connect_data(s, "map", G_CALLBACK(+[](GtkWidget* w, SizeScale* d) {
                              GActionGroup* g = winActions(w);
                              if (!g) {
                                  return;
                              }
                              GVariant* st = g_action_group_get_action_state(g, d->action);
                              if (st) {
                                  d->syncing = true;
                                  gtk_range_set_value(GTK_RANGE(w),
                                                      static_cast<double>(getGVariantValue<ToolSize>(st)));
                                  d->syncing = false;
                                  g_variant_unref(st);
                              }
                          }),
                          data, nullptr, GConnectFlags(0));
    g_signal_connect_data(
            s, "value-changed", G_CALLBACK(+[](GtkRange* r, SizeScale* d) {
                if (d->syncing) {
                    return;
                }
                if (GActionGroup* g = winActions(GTK_WIDGET(r))) {
                    auto size = static_cast<ToolSize>(static_cast<int>(std::lround(gtk_range_get_value(r))));
                    g_action_group_activate_action(g, d->action, makeGVariant(size));
                }
            }),
            data, +[](gpointer p, GClosure*) { delete static_cast<SizeScale*>(p); }, GConnectFlags(0));
    return s;
}

/// A label on the left, a switch on the right
GtkWidget* switchRow(const char* text, GtkWidget* sw) {
    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    addClass(row, "amb-opt-row");
    GtkWidget* l = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_box_pack_start(GTK_BOX(row), l, true, true, 0);
    gtk_widget_set_valign(sw, GTK_ALIGN_CENTER);
    gtk_box_pack_end(GTK_BOX(row), sw, false, false, 0);
    gtk_widget_set_margin_top(row, 8);
    return row;
}

/// A switch kept in step with a setting: read when the popover opens, written when it is flipped
GtkWidget* settingSwitch(Control* control, bool (*get)(Settings*), void (*set)(Settings*, bool)) {
    struct Data {
        Control* control;
        bool (*get)(Settings*);
        void (*set)(Settings*, bool);
        bool syncing = false;
    };
    GtkWidget* sw = gtk_switch_new();
    auto* d = new Data{control, get, set};
    g_signal_connect_data(sw, "map", G_CALLBACK(+[](GtkWidget* w, Data* d) {
                              d->syncing = true;
                              gtk_switch_set_active(GTK_SWITCH(w), d->get(d->control->getSettings()));
                              d->syncing = false;
                          }),
                          d, nullptr, GConnectFlags(0));
    g_signal_connect_data(
            sw, "notify::active", G_CALLBACK(+[](GObject* w, GParamSpec*, Data* d) {
                if (!d->syncing) {
                    d->set(d->control->getSettings(), gtk_switch_get_active(GTK_SWITCH(w)));
                }
            }),
            d, +[](gpointer p, GClosure*) { delete static_cast<Data*>(p); }, GConnectFlags(0));
    return sw;
}

bool strokeIsSmoothed(Settings* s) {
    return s->getStabilizerAveragingMethod() != StrokeStabilizer::AveragingMethod::NONE ||
           s->getStabilizerPreprocessor() != StrokeStabilizer::Preprocessor::NONE;
}
void smoothStroke(Settings* s, bool on) {
    if (on) {
        if (!strokeIsSmoothed(s)) {
            s->setStabilizerAveragingMethod(StrokeStabilizer::AveragingMethod::ARITHMETIC);
        }
    } else {
        s->setStabilizerAveragingMethod(StrokeStabilizer::AveragingMethod::NONE);
        s->setStabilizerPreprocessor(StrokeStabilizer::Preprocessor::NONE);
    }
}

GtkWidget* fontButton(Control* control) {
    GtkWidget* fb = gtk_font_button_new();
    gtk_font_button_set_show_size(GTK_FONT_BUTTON(fb), true);
    gtk_widget_set_halign(fb, GTK_ALIGN_FILL);
    g_signal_connect_data(fb, "map", G_CALLBACK(+[](GtkWidget* w, Control* c) {
                              gtk_font_chooser_set_font(GTK_FONT_CHOOSER(w),
                                                        c->getSettings()->getFont().asString().c_str());
                          }),
                          control, nullptr, GConnectFlags(0));
    g_signal_connect(fb, "font-set", G_CALLBACK(+[](GtkFontButton* w, gpointer) {
                         if (GActionGroup* g = winActions(GTK_WIDGET(w))) {
                             const gchar* font = gtk_font_chooser_get_font(GTK_FONT_CHOOSER(w));
                             g_action_group_activate_action(g, "font", g_variant_new_string(font ? font : ""));
                         }
                     }),
                     nullptr);
    // the chooser is a window of its own: do not leave the popover grabbing the pointer behind it
    g_signal_connect(fb, "clicked", G_CALLBACK(+[](GtkButton* w, gpointer) {
                         if (GtkWidget* p = gtk_widget_get_ancestor(GTK_WIDGET(w), GTK_TYPE_POPOVER)) {
                             gtk_popover_popdown(GTK_POPOVER(p));
                         }
                     }),
                     nullptr);
    return fb;
}

// what the options need from the bar, defined with it below
void saveFavorite(PaletteState* st, ToolType type);
bool favoritesFull(PaletteState* st);
void registerSaveButton(PaletteState* st, GtkWidget* button);
void askColor(PaletteState* st);

GtkWidget* panelImage(const char* icon, int pixels) {
    GtkWidget* img = gtk_image_new_from_icon_name(icon, GTK_ICON_SIZE_MENU);
    gtk_image_set_pixel_size(GTK_IMAGE(img), pixels);
    return img;
}

/// A quiet button with an icon and a text, at the end of the options
GtkWidget* linkButton(const char* icon, const char* text) {
    GtkWidget* b = gtk_button_new();
    gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
    gtk_widget_set_can_focus(b, false);
    gtk_widget_set_halign(b, GTK_ALIGN_START);
    addClass(b, "amb-lnk");
    GtkWidget* label = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_pack_start(GTK_BOX(label), panelImage(icon, 14), false, false, 0);
    gtk_box_pack_start(GTK_BOX(label), gtk_label_new(text), false, false, 0);
    gtk_container_add(GTK_CONTAINER(b), label);
    return b;
}

struct SaveFavorite {
    PaletteState* st;
    ToolType type;
};

/// The end of the options of the pen and of the marker: "Save as favorite" (tool, colour and thickness in use) and
/// "Another color"
GtkWidget* favoriteFoot(PaletteState* st, ToolType type) {
    GtkWidget* foot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    addClass(foot, "amb-fav-foot");
    // a disabled button gets no pointer events: its tip hangs from a box around it, which takes the events over
    // (above_child) only while the button is disabled
    GtkWidget* around = gtk_event_box_new();
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(around), false);
    gtk_container_add(GTK_CONTAINER(around), foot);
    GtkWidget* b = linkButton("xopp-star", _("Save as favorite"));
    addClass(b, "amb-fav-save");
    GtkWidget* color = linkButton("xopp-plus", _("Another color"));
    g_signal_connect(color, "clicked", G_CALLBACK(+[](GtkButton*, PaletteState* st) { askColor(st); }), st);
    gtk_box_pack_end(GTK_BOX(foot), color, false, false, 0);
    gtk_box_pack_start(GTK_BOX(foot), b, false, false, 0);
    g_signal_connect_data(
            b, "clicked", G_CALLBACK(+[](GtkButton*, SaveFavorite* d) { saveFavorite(d->st, d->type); }),
            new SaveFavorite{st, type}, +[](gpointer p, GClosure*) { delete static_cast<SaveFavorite*>(p); },
            GConnectFlags(0));
    g_object_set_data(G_OBJECT(b), "amb-around", around);
    // a disabled button says why (the tip of the palette: it also shows over a popover)
    setOverlayTip(around, [st]() -> std::string {
        return favoritesFull(st) ?
                       escapeMarkup(_("Only 4 favorites fit. Remove one with the right button to save another.")) :
                       "";
    });
    registerSaveButton(st, b);
    return around;
}

/// The content of the popover of a tool, or null for a tool without options
GtkWidget* optionsOf(Control* control, PaletteState* st, ToolType type) {
    GtkWidget* body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_size_request(body, 264, -1);
    auto add = [&](GtkWidget* w) { gtk_box_pack_start(GTK_BOX(body), w, false, false, 0); };
    switch (type) {
        case TOOL_PEN:
            add(sectionLabel(_("Thickness"), true));
            add(sizeScale("tool-pen-size"));
            add(sectionLabel(_("Stroke"), false));
            add(segmented({{_("Solid"), "win.tool-pen-line-style", g_variant_new_string("plain")},
                           {_("Dashed"), "win.tool-pen-line-style", g_variant_new_string("dash")},
                           {_("Dotted"), "win.tool-pen-line-style", g_variant_new_string("dot")}}));
            add(switchRow(_("Pressure changes the thickness"),
                          settingSwitch(
                                  control, +[](Settings* s) { return s->isPressureSensitivity(); },
                                  +[](Settings* s, bool on) { s->setPressureSensitivity(on); })));
            add(switchRow(_("Smooth the stroke"), settingSwitch(control, strokeIsSmoothed, smoothStroke)));
            add(favoriteFoot(st, type));
            break;
        case TOOL_HIGHLIGHTER:
            // Xournal++ has no colours of its own for the highlighter: it uses the ones of the palette
            add(sectionLabel(_("Thickness"), true));
            add(sizeScale("tool-highlighter-size"));
            add(favoriteFoot(st, type));
            break;
        case TOOL_ERASER:
            add(sectionLabel(_("Erases"), true));
            add(segmented({{_("The whole stroke"), "win.tool-eraser-type", makeGVariant(ERASER_TYPE_DELETE_STROKE)},
                           {_("Only where it passes"), "win.tool-eraser-type", makeGVariant(ERASER_TYPE_DEFAULT)}}));
            add(sectionLabel(_("Size"), false));
            add(segmented({{C_("eraser size", "Fine"), "win.tool-eraser-size", makeGVariant(TOOL_SIZE_FINE)},
                           {C_("eraser size", "Medium"), "win.tool-eraser-size", makeGVariant(TOOL_SIZE_MEDIUM)},
                           {C_("eraser size", "Thick"), "win.tool-eraser-size", makeGVariant(TOOL_SIZE_THICK)}}));
            break;
        case TOOL_SELECT_REGION:
            add(sectionLabel(_("Select by"), true));
            add(segmented({{_("Lasso"), "win.select-tool", makeGVariant(TOOL_SELECT_REGION)},
                           {_("Rectangle"), "win.select-tool", makeGVariant(TOOL_SELECT_RECT)},
                           {_("Object"), "win.select-tool", makeGVariant(TOOL_SELECT_OBJECT)}}));
            break;
        case TOOL_TEXT:
            add(sectionLabel(_("Font"), true));
            add(fontButton(control));
            break;
        default:
            gtk_widget_destroy(body);
            return nullptr;
    }
    gtk_widget_show_all(body);
    return body;
}

bool boolState(GActionGroup* g, const char* action) {
    GVariant* st = g_action_group_get_action_state(g, action);
    bool on = st && g_variant_is_of_type(st, G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(st);
    if (st) {
        g_variant_unref(st);
    }
    return on;
}

ToolType toolInUse(GActionGroup* g) {
    ToolType type = TOOL_NONE;
    if (GVariant* st = g ? g_action_group_get_action_state(g, "select-tool") : nullptr) {
        type = getGVariantValue<ToolType>(st);
        g_variant_unref(st);
    }
    return type;
}

/// The shape the pen draws now (line, arrow...), or null when it writes
const Item* modeInUse(GActionGroup* g) {
    for (auto const& it: ITEMS) {
        if (it.kind == Kind::MODE && boolState(g, it.action)) {
            return &it;
        }
    }
    return nullptr;
}

bool isSelection(ToolType t) { return t == TOOL_SELECT_REGION || t == TOOL_SELECT_RECT || t == TOOL_SELECT_OBJECT; }

const char* selectionIcon(ToolType t) {
    switch (t) {
        case TOOL_SELECT_RECT:
            return "xopp-select-rect";
        case TOOL_SELECT_OBJECT:
            return "xopp-object-select";
        default:
            return "xopp-select-lasso";
    }
}

/// The button of the selection tools shows (and selects) the one chosen last: lasso, rectangle or object
void followSelectionTool(GtkWidget* button) {
    if (g_object_get_data(G_OBJECT(button), "amb-follows")) {
        return;
    }
    GActionGroup* g = winActions(button);
    if (!g) {
        return;
    }
    g_object_set_data(G_OBJECT(button), "amb-follows", GINT_TO_POINTER(1));
    auto update = +[](GActionGroup*, const gchar*, GVariant* value, GtkWidget* btn) {
        ToolType t = getGVariantValue<ToolType>(value);
        if (!isSelection(t)) {
            return;
        }
        gtk_actionable_set_action_target_value(GTK_ACTIONABLE(btn), makeGVariant(t));
        gtk_image_set_from_icon_name(GTK_IMAGE(gtk_button_get_image(GTK_BUTTON(btn))), selectionIcon(t),
                                     GTK_ICON_SIZE_LARGE_TOOLBAR);
    };
    g_signal_connect_object(g, "action-state-changed::select-tool", G_CALLBACK(update), button, GConnectFlags(0));
    GVariant* st = g_action_group_get_action_state(g, "select-tool");
    if (st) {
        update(g, "select-tool", st, button);
        g_variant_unref(st);
    }
}

/// What the middle of the bar offers for the tool in use
enum class Options { NONE, INK, MARKER, TEXT, ERASER, SELECTION, TAPE };

Options optionsKind(ToolType t) {
    switch (t) {
        case TOOL_PEN:
            return Options::INK;
        case TOOL_HIGHLIGHTER:
            return Options::MARKER;
        case TOOL_TEXT:
            return Options::TEXT;
        case TOOL_ERASER:
            return Options::ERASER;
        case TOOL_TAPE:
            return Options::TAPE;
        default:
            return isSelection(t) ? Options::SELECTION : Options::NONE;
    }
}

/// The line of the thickness goes from the colour and the width it had to the ones of the pen that was just taken
struct InkLine {
    GdkRGBA color{0, 0, 0, 1};
    double width = 0;  ///< 0: not drawn yet

    bool operator==(const InkLine& o) const { return width == o.width && gdk_rgba_equal(&color, &o.color); }
};

InkLine between(const InkLine& a, const InkLine& b, double t) {
    auto mix = [t](double x, double y) { return x + (y - x) * t; };
    return {{mix(a.color.red, b.color.red), mix(a.color.green, b.color.green), mix(a.color.blue, b.color.blue), 1},
            mix(a.width, b.width)};
}

struct InkChange {
    InkLine from, to, now;
    gint64 startedAt = 0;
    guint tick = 0;
};

/// What to draw now; a new target starts the change from what is on screen
InkLine changedInk(GtkWidget* w, InkChange& c, const InkLine& target) {
    if (c.to == target) {
        return c.now;
    }
    const bool still = c.now.width == 0 || motion::reducedMotion(w);
    c.from = c.now;
    c.to = target;
    if (still) {
        return c.now = target;
    }
    c.startedAt = 0;
    if (!c.tick) {
        c.tick = gtk_widget_add_tick_callback(
                w,
                +[](GtkWidget* w, GdkFrameClock* clock, gpointer data) -> gboolean {
                    auto* c = static_cast<InkChange*>(data);
                    const gint64 now = gdk_frame_clock_get_frame_time(clock);
                    if (c->startedAt == 0) {
                        c->startedAt = now;
                    }
                    const double t = static_cast<double>(now - c->startedAt) / static_cast<double>(motion::BASE_US);
                    c->now = t < 1 ? between(c->from, c->to, motion::easeOut(t)) : c->to;
                    gtk_widget_queue_draw(w);
                    if (t < 1) {
                        return G_SOURCE_CONTINUE;
                    }
                    c->tick = 0;
                    return G_SOURCE_REMOVE;
                },
                &c, nullptr);
    }
    return c.now;
}

/// A widget of the bar and where it belongs: see barLines
struct Atom {
    GtkWidget* widget;
    BarPiece piece;
};
}  // namespace

/// Everything the bar knows, owned by its root widget (so the buttons never outlive it)
struct PaletteState {
    Control* control = nullptr;
    BarSide side = BarSide::BOTTOM;
    bool complete = false;      ///< Every tool, instead of the pinned ones
    GtkWidget* box = nullptr;   ///< The bar itself: a column of rows when it lies, a row of columns when it stands
    std::vector<Atom> atoms;    ///< What is in the bar, in order; each one holds a reference
    std::vector<size_t> lines;  ///< The first atom of each row (or column)
    guint layoutId = 0;         ///< A new layout waiting for its turn
    bool moving = false;        ///< The buttons are out of the window for a moment: what they report is not the user

    // the pieces that stay while the tools change
    GtkWidget* grip = nullptr;
    GtkWidget* favsBox = nullptr;  ///< The favourite pens
    GtkWidget* options = nullptr;  ///< The colours and the thickness, or what the tool in use has instead
    GtkWidget* undo = nullptr;
    GtkWidget* redo = nullptr;
    GtkWidget* more = nullptr;  ///< Opens the panel
    Options shown = Options::NONE;
    ToolType shownFor = TOOL_NONE;
    InkLine ink;  ///< The line of the thickness as it was last drawn, for when the options are made again
    guint optionsId = 0;

    // moving the bar
    GtkWidget* ghost = nullptr;  ///< Where the bar goes if it is let go now
    bool dragging = false;
    BarSide target = BarSide::BOTTOM;
    int spanStart = 0;
    int spanEnd = 0;
    std::function<void()> onPlaced;

    GtkWidget* panel = nullptr;  ///< The popover with every tool
    GtkWidget* count = nullptr;  ///< "N in the bar", in the panel
    std::vector<std::string> tools;
    std::vector<uint32_t> colors;        ///< 0xRRGGBB, of the pen
    std::vector<uint32_t> markerColors;  ///< 0xRRGGBB, of the marker
    std::vector<PaletteFavorite> favorites;
    std::vector<GtkWidget*> favButtons;            ///< One for each favourite
    bool syncingFavorites = false;                 ///< set_active of a toggle button also emits "clicked"
    std::vector<GtkWidget*> saveButtons;           ///< "Save as favorite", in the options of the pen and of the marker
    std::map<ToolType, GtkWidget*> popovers;       ///< The options of each tool, made when they are first asked for
    std::map<ToolType, GtkWidget*> toolButtons;    ///< The buttons of the tools now in the bar
    std::vector<std::pair<std::string, GtkWidget*>> pins;  ///< The pin of each row of the panel
    std::vector<GtkWidget*> kits;                          ///< "Simple" and "Complete"
    bool syncingKits = false;

    // the "Radial menu" tab of the panel
    GtkWidget* stack = nullptr;  ///< "tools" and "radial"
    GtkWidget* tabTools = nullptr;
    GtkWidget* tabRadial = nullptr;
    bool syncingTabs = false;  ///< set_active of a toggle button also emits "clicked"
    GtkWidget* ring = nullptr;
    GtkWidget* radialTitle = nullptr;
    std::vector<std::string> radialSlots;                   ///< The option of each position, as saved
    int radialSel = 0;                                      ///< The position being edited
    int radialHover = -1;                                   ///< The position under the pointer in the ring
    std::vector<std::pair<std::string, GtkWidget*>> chips;  ///< One for each option

    // the Focus: the bar comes back when the pointer reaches its edge of the page
    GtkWidget* root = nullptr;  ///< The event box that goes on the overlay
    GtkWidget* area = nullptr;  ///< The pages: the strip is on its edge
    bool reveal = false;        ///< In the Focus
    bool pressed = false;       ///< A button of the pointer was down at the last look
    FocusReveal focus;
    guint pollId = 0;  ///< Looks at the pointer while hidden or waiting to go away
    guint tickId = 0;  ///< Follows the frames while it comes back or fades

    bool lying() const { return side == BarSide::BOTTOM || side == BarSide::TOP; }
};

namespace {

void destroyChild(GtkWidget* w, gpointer) { gtk_widget_destroy(w); }

bool has(PaletteState* st, const std::string& id) {
    return std::find(st->tools.begin(), st->tools.end(), id) != st->tools.end();
}

void saveTools(PaletteState* st) {
    st->control->getSettings()->setAmbitusPaletteTools(serializePaletteTools(st->tools));
}
void saveColors(PaletteState* st) {
    st->control->getSettings()->setAmbitusPaletteColors(serializePaletteColors(st->colors));
    st->control->getSettings()->setAmbitusMarkerColors(serializePaletteColors(st->markerColors));
}
void saveFavorites(PaletteState* st) {
    st->control->getSettings()->setAmbitusPaletteFavorites(serializePaletteFavorites(st->favorites));
}
void saveRadial(PaletteState* st) {
    st->control->getSettings()->setAmbitusRadialSlots(serializeRadialSlots(st->radialSlots));
}

/// The key of a tool, in capital, as the panel shows it
std::string keyLetterOf(ToolType type) {
    for (unsigned int k = 'a'; k <= 'z'; k++) {
        if (auto t = ambitus::toolForKey(k); t && *t == type) {
            return std::string(1, static_cast<char>(g_ascii_toupper(static_cast<gchar>(k))));
        }
    }
    return "";
}

// ---------------------------------------------------------------------------------------------------------------------
// Choosing an item, from the panel or from its button on the palette
// ---------------------------------------------------------------------------------------------------------------------

/// A tool is selected. A drawing type belongs to the pen (and the marker): if the tool in use cannot draw shapes, the
/// pen is taken first. `toggle`: a second touch turns the drawing type off (the button of the palette) instead of
/// keeping it
void activateItem(GtkWidget* from, Item const& it, bool toggle) {
    GActionGroup* g = winActions(from);
    if (!g) {
        return;
    }
    switch (it.kind) {
        case Kind::TOOL:
            g_action_group_activate_action(g, "select-tool", makeGVariant(it.tool));
            break;
        case Kind::MODE:
            if (!g_action_group_get_action_enabled(g, it.action)) {
                g_action_group_activate_action(g, "select-tool", makeGVariant(TOOL_PEN));
            }
            if (toggle || !boolState(g, it.action)) {
                g_action_group_activate_action(g, it.action, nullptr);
            }
            break;
        case Kind::TOGGLE:
            g_action_group_activate_action(g, it.action, nullptr);
            break;
    }
}

Item const* itemOf(GtkWidget* w) { return static_cast<Item const*>(g_object_get_data(G_OBJECT(w), "amb-item")); }

void syncMode(GtkWidget* button) {
    Item const* it = itemOf(button);
    GActionGroup* g = winActions(button);
    if (it && g) {
        // set_active also emits "clicked": the handler must not take it for a touch and apply the action again
        g_object_set_data(G_OBJECT(button), "amb-syncing", GINT_TO_POINTER(1));
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(button), boolState(g, it->action));
        g_object_set_data(G_OBJECT(button), "amb-syncing", nullptr);
    }
}

/// The button of a drawing type or of the set square is on while its action is
GtkWidget* modeButton(Item const& it) {
    GtkWidget* b = gtk_toggle_button_new();
    gtk_widget_set_can_focus(b, false);
    gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    g_object_set_data(G_OBJECT(b), "amb-item", const_cast<Item*>(&it));
    g_signal_connect(b, "clicked", G_CALLBACK(+[](GtkButton* w, gpointer) {
                         if (g_object_get_data(G_OBJECT(w), "amb-syncing")) {
                             return;
                         }
                         activateItem(GTK_WIDGET(w), *itemOf(GTK_WIDGET(w)), true);
                         syncMode(GTK_WIDGET(w));
                     }),
                     nullptr);
    g_signal_connect(b, "hierarchy-changed", G_CALLBACK(+[](GtkWidget* w, GtkWidget*, gpointer) {
                         GActionGroup* g = winActions(w);
                         if (!g || g_object_get_data(G_OBJECT(w), "amb-mirrors")) {
                             return;
                         }
                         g_object_set_data(G_OBJECT(w), "amb-mirrors", GINT_TO_POINTER(1));
                         std::string signal = std::string("action-state-changed::") + itemOf(w)->action;
                         g_signal_connect_object(g, signal.c_str(),
                                                 G_CALLBACK(+[](GActionGroup*, const gchar*, GVariant*,
                                                                GtkWidget* btn) { syncMode(btn); }),
                                                 w, GConnectFlags(0));
                         syncMode(w);
                     }),
                     nullptr);
    return b;
}

// ---------------------------------------------------------------------------------------------------------------------
// The bar: its pieces, in rows (or in columns when it stands)
// ---------------------------------------------------------------------------------------------------------------------

constexpr int BUTTON = 44;         ///< The side of a button, wide enough for the pen and the finger
constexpr int COMPACT_BUTTON = 36;  ///< Along the complete bar, that has many
constexpr int ACTION_LENGTH = 40;   ///< Undo, redo and "All tools"
constexpr int FAV_LENGTH = 36;
constexpr int DOT_LENGTH = 32;  ///< A colour
constexpr int GRIP_LENGTH = 24;
constexpr int BAR_PADDING = 6;
constexpr int LINE_SPACING = 4;  ///< Between two rows of the bar
constexpr size_t MIN_DOTS = 3;

constexpr int GROUP_FAVORITES = 1;
constexpr int GROUP_TOOLS = 10;  ///< The complete bar goes on from here, one for each group of tools
constexpr int GROUP_OPTIONS = 20;
constexpr int GROUP_HISTORY = 21;
constexpr int GROUP_MORE = 22;

std::string colorName(uint32_t rgb);
void syncFavorites(PaletteState* st);
void removeColor(PaletteState* st, uint32_t rgb);

/// Popovers open away from the edge the bar is at
GtkPositionType awayFromEdge(BarSide side) {
    switch (side) {
        case BarSide::TOP:
            return GTK_POS_BOTTOM;
        case BarSide::LEFT:
            return GTK_POS_RIGHT;
        case BarSide::RIGHT:
            return GTK_POS_LEFT;
        default:
            return GTK_POS_TOP;
    }
}

void closeOptions(PaletteState* st) {
    for (auto const& [tool, pop]: st->popovers) {
        gtk_popover_popdown(GTK_POPOVER(pop));
    }
}

/// Opens the options of a tool from a button of the bar, or closes them when they are open
void openOptions(PaletteState* st, ToolType tool, GtkWidget* anchor) {
    if (isSelection(tool)) {
        tool = TOOL_SELECT_REGION;  // the three share them
    }
    auto at = st->popovers.find(tool);
    if (at == st->popovers.end()) {
        GtkWidget* content = optionsOf(st->control, st, tool);
        if (!content) {
            return;
        }
        GtkWidget* pop = gtk_popover_new(anchor);
        addClass(pop, "amb-optpop");
        gtk_container_add(GTK_CONTAINER(pop), content);
        at = st->popovers.emplace(tool, pop).first;
    }
    GtkWidget* pop = at->second;
    if (gtk_widget_get_visible(pop)) {
        gtk_popover_popdown(GTK_POPOVER(pop));
        return;
    }
    closeOptions(st);
    gtk_popover_set_relative_to(GTK_POPOVER(pop), anchor);
    gtk_popover_set_position(GTK_POPOVER(pop), awayFromEdge(st->side));
    gtk_popover_popup(GTK_POPOVER(pop));
}

void onToolToggled(GtkToggleButton* b, PaletteState* st) {
    if (st->moving) {
        return;  // out of the window it loses its action, and with it the mark
    }
    if (gtk_toggle_button_get_active(b)) {
        closeOptions(st);  // another tool was chosen: its options are not the ones on display
        return;
    }
    // Released: either the user touched the tool that is already active, or another tool took its place
    GActionGroup* g = winActions(GTK_WIDGET(b));
    GVariant* state = g ? g_action_group_get_action_state(g, "select-tool") : nullptr;
    GVariant* target = gtk_actionable_get_action_target_value(GTK_ACTIONABLE(b));
    bool stillActive = state && target && g_variant_equal(state, target);
    if (state) {
        g_variant_unref(state);
    }
    if (!stillActive) {
        return;
    }
    gtk_toggle_button_set_active(b, true);  // the active tool stays on
    if (const Item* mode = modeInUse(g)) {
        g_action_group_activate_action(g, mode->action, nullptr);  // from drawing shapes back to writing
        return;
    }
    openOptions(st, toolInUse(g), GTK_WIDGET(b));
}

GtkWidget* toolButton(PaletteState* st, Item const& it, bool followSelection) {
    GtkWidget* b =
            it.kind == Kind::TOOL ? actionButton("win.select-tool", makeGVariant(it.tool), nullptr) : modeButton(it);
    setTip(b, _(it.name), it.kind == Kind::TOOL ? it.tool : TOOL_NONE);
    gtk_button_set_image(GTK_BUTTON(b), gtk_image_new_from_icon_name(it.icon, GTK_ICON_SIZE_LARGE_TOOLBAR));
    addClass(b, "amb-pal-tool");
    if (it.kind == Kind::TOOL) {
        g_signal_connect(b, "toggled", G_CALLBACK(onToolToggled), st);
        st->toolButtons[it.tool] = b;
        if (it.tool == TOOL_SELECT_REGION && followSelection) {
            g_signal_connect(b, "hierarchy-changed",
                             G_CALLBACK(+[](GtkWidget* w, GtkWidget*, gpointer) { followSelectionTool(w); }), nullptr);
        }
    }
    return b;
}

/// While the pen draws shapes, the button of the shape is the one that is on, not the one of the pen
void refreshModes(PaletteState* st) {
    GActionGroup* g = winActions(st->box);
    const bool drawing = g && modeInUse(g);
    for (ToolType t: {TOOL_PEN, TOOL_HIGHLIGHTER}) {
        if (auto at = st->toolButtons.find(t); at != st->toolButtons.end()) {
            GtkStyleContext* ctx = gtk_widget_get_style_context(at->second);
            if (drawing) {
                gtk_style_context_add_class(ctx, "amb-drawing");
            } else {
                gtk_style_context_remove_class(ctx, "amb-drawing");
            }
        }
    }
}

// ---- the options of the tool in use, in the bar ----

int optionsLength(PaletteState* st) {
    const size_t dots = std::max({st->colors.size(), st->markerColors.size(), MIN_DOTS});
    return static_cast<int>(dots) * DOT_LENGTH + ACTION_LENGTH;
}

/// The thickness in use, as a line in the colour in use
gboolean drawThickness(GtkWidget* w, cairo_t* cr, PaletteState* st) {
    GActionGroup* g = winActions(st->box);
    if (!g) {
        return true;
    }
    GdkRGBA ink;
    gtk_style_context_get_color(gtk_widget_get_style_context(w), gtk_widget_get_state_flags(w), &ink);
    const bool dark = ink.green > 0.5;
    if (GVariant* v = g_action_group_get_action_state(g, "tool-color")) {
        const auto rgb = static_cast<uint32_t>(getGVariantValue<Color>(v)) & 0xffffffU;
        g_variant_unref(v);
        GdkRGBA c{((rgb >> 16) & 0xff) / 255.0, ((rgb >> 8) & 0xff) / 255.0, (rgb & 0xff) / 255.0, 1};
        if (!dark || c.red + c.green + c.blue > .6) {
            ink = c;  // the dark ink would vanish on the dark bar: it keeps the colour of the text
        }
    }
    int size = TOOL_SIZE_MEDIUM;
    if (GVariant* v = g_action_group_get_action_state(
                g, toolInUse(g) == TOOL_HIGHLIGHTER ? "tool-highlighter-size" : "tool-pen-size")) {
        size = static_cast<int>(getGVariantValue<ToolSize>(v));
        g_variant_unref(v);
    }
    constexpr double WIDTHS[] = {1.5, 2.5, 4, 6.5, 10};
    auto* change = static_cast<InkChange*>(g_object_get_data(G_OBJECT(w), "amb-ink"));
    const InkLine line = changedInk(w, *change, InkLine{ink, WIDTHS[std::clamp(size, 0, 4)]});
    st->ink = line;
    ink = line.color;
    const double width = line.width;
    const double cx = gtk_widget_get_allocated_width(w) / 2.0;
    const double cy = gtk_widget_get_allocated_height(w) / 2.0;
    gdk_cairo_set_source_rgba(cr, &ink);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_width(cr, width);
    const double half = 10 - width / 2;
    cairo_move_to(cr, cx - half, cy);
    cairo_line_to(cr, cx + half, cy);
    cairo_stroke(cr);
    return true;
}

void fillOptions(PaletteState* st) {
    gtk_container_foreach(GTK_CONTAINER(st->options), destroyChild, nullptr);
    const bool lying = st->lying();
    gtk_orientable_set_orientation(GTK_ORIENTABLE(st->options),
                                   lying ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL);
    GtkWidget* row = gtk_box_new(gtk_orientable_get_orientation(GTK_ORIENTABLE(st->options)), 0);
    gtk_box_set_center_widget(GTK_BOX(st->options), row);
    auto add = [&](GtkWidget* b, int length) {
        gtk_widget_set_size_request(b, lying ? length : BUTTON, lying ? BUTTON : length);
        gtk_box_pack_start(GTK_BOX(row), b, false, false, 0);
    };

    GActionGroup* g = winActions(st->box);
    const ToolType tool = toolInUse(g);
    st->shown = optionsKind(tool);
    st->shownFor = tool;
    switch (st->shown) {
        case Options::INK:
        case Options::MARKER:
        case Options::TEXT: {
            for (uint32_t c: st->shown == Options::MARKER ? st->markerColors : st->colors) {
                Dot dot{((c >> 16) & 0xff) / 255.0, ((c >> 8) & 0xff) / 255.0, (c & 0xff) / 255.0, 18, true};
                Color color(static_cast<uint8_t>(c >> 16), static_cast<uint8_t>(c >> 8), static_cast<uint8_t>(c));
                GtkWidget* b = dotButton("win.tool-color", makeGVariant(color), nullptr, dot, "amb-pal-dot");
                setTip(b, colorName(c).c_str(), TOOL_NONE);
                g_object_set_data(G_OBJECT(b), "amb-rgb", GUINT_TO_POINTER(c));
                // the right button takes the colour off the bar (the last one stays)
                g_signal_connect(b, "button-press-event",
                                 G_CALLBACK(+[](GtkWidget* w, GdkEventButton* ev, PaletteState* st) -> gboolean {
                                     if (ev->button != GDK_BUTTON_SECONDARY) {
                                         return FALSE;
                                     }
                                     removeColor(st, static_cast<uint32_t>(GPOINTER_TO_UINT(
                                                             g_object_get_data(G_OBJECT(w), "amb-rgb"))));
                                     return TRUE;
                                 }),
                                 st);
                add(b, DOT_LENGTH);
            }
            if (st->shown != Options::TEXT) {
                GtkWidget* b = gtk_button_new();
                gtk_widget_set_can_focus(b, false);
                addClass(b, "amb-pal-thickness");
                GtkWidget* line = gtk_drawing_area_new();
                gtk_widget_set_size_request(line, 24, 24);
                g_object_set_data_full(G_OBJECT(line), "amb-ink", new InkChange{st->ink, st->ink, st->ink, 0, 0},
                                       [](gpointer p) { delete static_cast<InkChange*>(p); });
                g_signal_connect(line, "draw", G_CALLBACK(drawThickness), st);
                gtk_container_add(GTK_CONTAINER(b), line);
                setOverlayTipText(b, _("Thickness and options"));
                g_signal_connect(b, "clicked", G_CALLBACK(+[](GtkWidget* w, PaletteState* st) {
                                     openOptions(st, toolInUse(winActions(w)), w);
                                 }),
                                 st);
                add(b, ACTION_LENGTH);
            }
            break;
        }
        case Options::ERASER: {
            struct Size {
                ToolSize size;
                double diameter;
                const char* name;
            };
            for (auto const& [size, diameter, name]:
                 {Size{TOOL_SIZE_FINE, 6, _("Small eraser")}, Size{TOOL_SIZE_MEDIUM, 11, _("Medium eraser")},
                  Size{TOOL_SIZE_THICK, 17, _("Large eraser")}}) {
                GtkWidget* b = dotButton("win.tool-eraser-size", makeGVariant(size), nullptr, Dot{0, 0, 0, diameter, false},
                                         "amb-pal-tool");
                setTip(b, name, TOOL_NONE);
                add(b, ACTION_LENGTH);
            }
            break;
        }
        case Options::TAPE: {
            for (uint32_t c: ambitus::tape::COLORS) {
                Dot dot{((c >> 16) & 0xff) / 255.0, ((c >> 8) & 0xff) / 255.0, (c & 0xff) / 255.0, 18, true};
                Color color(static_cast<uint8_t>(c >> 16), static_cast<uint8_t>(c >> 8), static_cast<uint8_t>(c));
                GtkWidget* b = dotButton("win.tool-color", makeGVariant(color), nullptr, dot, "amb-pal-dot");
                setTip(b, colorName(c).c_str(), TOOL_NONE);
                add(b, DOT_LENGTH);
            }
            struct Size {
                ToolSize size;
                double diameter;
                const char* name;
            };
            for (auto const& [size, diameter, name]:
                 {Size{TOOL_SIZE_FINE, 6, _("Low tape")}, Size{TOOL_SIZE_MEDIUM, 11, _("Tape of one line")},
                  Size{TOOL_SIZE_THICK, 17, _("Tape of two lines")}}) {
                GtkWidget* b = dotButton("win.tool-size", makeGVariant(size), nullptr, Dot{0, 0, 0, diameter, false},
                                         "amb-pal-tool");
                setTip(b, name, TOOL_NONE);
                add(b, ACTION_LENGTH);
            }
            GtkWidget* all = gtk_button_new_from_icon_name("xopp-eye", GTK_ICON_SIZE_LARGE_TOOLBAR);
            gtk_actionable_set_action_name(GTK_ACTIONABLE(all), "win.toggle-tapes");
            gtk_widget_set_can_focus(all, false);
            gtk_widget_set_valign(all, GTK_ALIGN_CENTER);
            addClass(all, "amb-pal-tool");
            setTip(all, _("Reveal or cover every tape"), TOOL_NONE);
            add(all, ACTION_LENGTH);
            break;
        }
        case Options::SELECTION:
            for (const char* id: {"lasso", "rectsel", "objsel"}) {
                const Item* it = findItem(id);
                GtkWidget* b = actionButton("win.select-tool", makeGVariant(it->tool), nullptr);
                gtk_button_set_image(GTK_BUTTON(b), gtk_image_new_from_icon_name(it->icon, GTK_ICON_SIZE_LARGE_TOOLBAR));
                addClass(b, "amb-pal-tool");
                setTip(b, _(it->name), TOOL_NONE);
                add(b, ACTION_LENGTH);
            }
            break;
        case Options::NONE:
            if (lying) {
                for (auto const& it: ITEMS) {
                    if (it.kind == Kind::TOOL && it.tool == tool) {
                        GtkWidget* name = gtk_label_new(_(it.name));
                        gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_END);
                        addClass(name, "amb-pal-name");
                        add(name, -1);
                    }
                }
            }
            break;
    }
    gtk_widget_show_all(st->options);
}

/// The tool, its colour, its thickness or the shape it draws has changed
void toolStateChanged(PaletteState* st) {
    syncFavorites(st);
    refreshModes(st);
    gtk_widget_queue_draw(st->options);
    const ToolType tool = toolInUse(winActions(st->box));
    const Options kind = optionsKind(tool);
    if ((kind != st->shown || (kind == Options::NONE && tool != st->shownFor)) && !st->optionsId) {
        // not from inside the event of a button that goes away
        st->optionsId = g_idle_add_full(
                G_PRIORITY_HIGH_IDLE,
                +[](gpointer p) -> gboolean {
                    auto* st = static_cast<PaletteState*>(p);
                    st->optionsId = 0;
                    fillOptions(st);
                    return G_SOURCE_REMOVE;
                },
                st, nullptr);
    }
}

// ---- rows and columns ----

/// The length that a row of the bar can have now
int barRoom(PaletteState* st) {
    const int size = st->lying() ? gtk_widget_get_allocated_width(st->area) : gtk_widget_get_allocated_height(st->area);
    return size <= 1 ? 100000 : size - 2 * (BAR_EDGE + BAR_PADDING + 1);
}

std::vector<BarPiece> piecesOf(PaletteState* st) {
    std::vector<BarPiece> pieces;
    for (Atom const& a: st->atoms) {
        pieces.push_back(a.piece);
    }
    return pieces;
}

void layoutBar(PaletteState* st) {
    st->moving = true;
    for (Atom const& a: st->atoms) {
        if (GtkWidget* parent = gtk_widget_get_parent(a.widget)) {
            gtk_container_remove(GTK_CONTAINER(parent), a.widget);
        }
    }
    gtk_container_foreach(GTK_CONTAINER(st->box), destroyChild, nullptr);
    const bool lying = st->lying();
    gtk_orientable_set_orientation(GTK_ORIENTABLE(st->box),
                                   lying ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL);
    st->lines = barLines(piecesOf(st), barRoom(st));
    GtkWidget* line = nullptr;
    for (size_t i = 0; i < st->atoms.size(); i++) {
        Atom const& a = st->atoms[i];
        if (std::find(st->lines.begin(), st->lines.end(), i) != st->lines.end()) {
            line = gtk_box_new(lying ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL, BAR_GAP);
            gtk_widget_set_halign(line, GTK_ALIGN_CENTER);
            gtk_widget_set_valign(line, GTK_ALIGN_CENTER);
            gtk_box_pack_start(GTK_BOX(st->box), line, false, false, 0);
        } else if (a.piece.group != st->atoms[i - 1].piece.group) {
            gtk_box_pack_start(GTK_BOX(line), separator(lying), false, false, 0);
        }
        gtk_box_pack_start(GTK_BOX(line), a.widget, false, false, 0);
    }
    gtk_widget_show_all(st->box);
    st->moving = false;
}

/// The place for the bar has another size: other rows, if they change
void fitBar(PaletteState* st) {
    if (st->layoutId || barLines(piecesOf(st), barRoom(st)) == st->lines) {
        return;
    }
    st->layoutId = g_idle_add_full(
            G_PRIORITY_HIGH_IDLE,
            +[](gpointer p) -> gboolean {
                auto* st = static_cast<PaletteState*>(p);
                st->layoutId = 0;
                layoutBar(st);
                if (st->onPlaced) {
                    st->onPlaced();
                }
                return G_SOURCE_REMOVE;
            },
            st, nullptr);
}

void dropAtoms(PaletteState* st) {
    for (Atom const& a: st->atoms) {
        if (GtkWidget* parent = gtk_widget_get_parent(a.widget)) {
            gtk_container_remove(GTK_CONTAINER(parent), a.widget);
        }
        g_object_unref(a.widget);
    }
    st->atoms.clear();
}

void rebuildBar(PaletteState* st) {
    st->moving = true;
    for (auto const& [tool, pop]: st->popovers) {  // they hang from buttons that are about to go
        gtk_popover_popdown(GTK_POPOVER(pop));
        gtk_popover_set_relative_to(GTK_POPOVER(pop), st->box);
    }
    st->toolButtons.clear();
    dropAtoms(st);

    const bool lying = st->lying();
    auto take = [st, lying](GtkWidget* w, int length, int group) {
        gtk_widget_set_size_request(w, lying ? length : BUTTON, lying ? BUTTON : length);
        g_object_ref_sink(w);
        st->atoms.push_back({w, {length, group}});
    };

    const bool favorites = !st->favButtons.empty();
    take(st->grip, GRIP_LENGTH, favorites ? GROUP_FAVORITES : GROUP_TOOLS);
    gtk_image_set_from_icon_name(GTK_IMAGE(gtk_bin_get_child(GTK_BIN(st->grip))),
                                 lying ? "xopp-grip-vertical" : "xopp-grip-horizontal", GTK_ICON_SIZE_MENU);
    if (favorites) {
        const int n = static_cast<int>(st->favButtons.size());
        gtk_orientable_set_orientation(GTK_ORIENTABLE(st->favsBox),
                                       lying ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL);
        take(st->favsBox, n * FAV_LENGTH + (n - 1) * BAR_GAP, GROUP_FAVORITES);
    }

    if (st->complete) {
        // standing, they go two by two: the bar would not fit the window otherwise
        GtkWidget* pair = nullptr;
        int pairGroup = -1;
        for (auto const& it: ITEMS) {
            if (!it.inComplete) {
                continue;
            }
            GtkWidget* b = toolButton(st, it, false);
            if (lying) {
                take(b, COMPACT_BUTTON, GROUP_TOOLS + it.group);
                continue;
            }
            gtk_widget_set_size_request(b, COMPACT_BUTTON, COMPACT_BUTTON);
            if (pair && pairGroup == it.group) {
                gtk_box_pack_start(GTK_BOX(pair), b, false, false, 0);
                pair = nullptr;
                continue;
            }
            pair = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, BAR_GAP);
            pairGroup = it.group;
            gtk_box_pack_start(GTK_BOX(pair), b, false, false, 0);
            take(pair, COMPACT_BUTTON, GROUP_TOOLS + it.group);
        }
    } else {
        // with the rectangle or the object pinned the lasso stays the lasso; alone it shows the selection tool used last
        const bool alone = !has(st, "rectsel") && !has(st, "objsel");
        for (auto const& id: st->tools) {
            if (Item const* it = findItem(id)) {
                take(toolButton(st, *it, alone), BUTTON, GROUP_TOOLS);
            }
        }
    }

    take(st->options, optionsLength(st), GROUP_OPTIONS);
    take(st->undo, ACTION_LENGTH, GROUP_HISTORY);
    take(st->redo, ACTION_LENGTH, GROUP_HISTORY);
    take(st->more, ACTION_LENGTH, GROUP_MORE);
    layoutBar(st);
    refreshModes(st);
}

// ---------------------------------------------------------------------------------------------------------------------
// The panel with every tool
// ---------------------------------------------------------------------------------------------------------------------

void updatePanel(PaletteState* st) {
    for (auto const& [id, pin]: st->pins) {
        bool on = std::find(st->tools.begin(), st->tools.end(), id) != st->tools.end();
        gtk_image_set_from_icon_name(GTK_IMAGE(gtk_bin_get_child(GTK_BIN(pin))), on ? "xopp-pin-filled" : "xopp-pin",
                                     GTK_ICON_SIZE_MENU);
        GtkStyleContext* ctx = gtk_widget_get_style_context(pin);
        if (on) {
            gtk_style_context_add_class(ctx, "on");
        } else {
            gtk_style_context_remove_class(ctx, "on");
        }
        gtk_widget_set_tooltip_text(pin, on ? _("Remove from the bar") : _("Pin to the bar"));
        gtk_widget_set_visible(pin, !st->complete);  // the complete bar has them all
    }
    gchar* text = g_strdup_printf(_("%d in the bar"), static_cast<int>(st->tools.size()));
    gtk_label_set_text(GTK_LABEL(st->count), st->complete ? _("Every tool is in the bar") : text);
    g_free(text);
    st->syncingKits = true;
    for (size_t i = 0; i < st->kits.size(); i++) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(st->kits[i]), (i == 1) == st->complete);
    }
    st->syncingKits = false;
}

void togglePin(PaletteState* st, const char* id) {
    auto at = std::find(st->tools.begin(), st->tools.end(), id);
    if (at != st->tools.end()) {
        if (st->tools.size() <= 1) {
            return;  // the bar never goes without a tool
        }
        st->tools.erase(at);
    } else {
        st->tools.emplace_back(id);
    }
    saveTools(st);
    rebuildBar(st);
    updatePanel(st);
}

struct RowData {
    PaletteState* st;
    Item const* it;
};

GtkWidget* panelRow(PaletteState* st, Item const& it) {
    auto* data = new RowData{st, &it};
    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    addClass(row, "amb-pick-row");
    g_object_set_data_full(G_OBJECT(row), "amb-row", data, +[](gpointer p) { delete static_cast<RowData*>(p); });

    GtkWidget* pick = gtk_button_new();
    gtk_button_set_relief(GTK_BUTTON(pick), GTK_RELIEF_NONE);
    gtk_widget_set_can_focus(pick, false);
    addClass(pick, "amb-pick");
    GtkWidget* inner = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(inner), panelImage(it.icon, 18), false, false, 0);
    GtkWidget* name = gtk_label_new(_(it.name));
    gtk_label_set_xalign(GTK_LABEL(name), 0);
    gtk_box_pack_start(GTK_BOX(inner), name, true, true, 0);
    if (it.kind == Kind::TOOL) {
        if (std::string key = keyLetterOf(it.tool); !key.empty()) {
            GtkWidget* k = gtk_label_new(key.c_str());
            addClass(k, "amb-pick-key");
            gtk_box_pack_end(GTK_BOX(inner), k, false, false, 0);
        }
    }
    gtk_container_add(GTK_CONTAINER(pick), inner);
    gtk_box_pack_start(GTK_BOX(row), pick, true, true, 0);
    g_signal_connect(pick, "clicked", G_CALLBACK(+[](GtkButton* w, RowData* d) {
                         activateItem(GTK_WIDGET(w), *d->it, false);
                         gtk_popover_popdown(GTK_POPOVER(d->st->panel));
                     }),
                     data);

    GtkWidget* pin = gtk_button_new();
    gtk_button_set_relief(GTK_BUTTON(pin), GTK_RELIEF_NONE);
    gtk_widget_set_can_focus(pin, false);
    gtk_widget_set_valign(pin, GTK_ALIGN_CENTER);
    addClass(pin, "amb-pin");
    gtk_container_add(GTK_CONTAINER(pin), panelImage("xopp-pin", 16));
    gtk_box_pack_end(GTK_BOX(row), pin, false, false, 0);
    g_signal_connect(pin, "clicked", G_CALLBACK(+[](GtkButton*, RowData* d) { togglePin(d->st, d->it->id); }), data);
    st->pins.emplace_back(it.id, pin);
    return row;
}

// ---------------------------------------------------------------------------------------------------------------------
// The "Radial menu" tab: a small ring to pick a position, and every option as a chip
// ---------------------------------------------------------------------------------------------------------------------

constexpr double RING_SIZE = 184;  ///< Side of the drawing area
constexpr double RING_R = 66;      ///< Distance from the centre to the positions
constexpr double RING_ITEM = 34;   ///< Diameter of a position
constexpr double RING_HOLE = 60;   ///< Diameter of the hole in the middle

GdkRGBA ringColor(GtkWidget* w, bool dark, const char* light, const char* darkName) {
    GdkRGBA c;
    if (!gtk_style_context_lookup_color(gtk_widget_get_style_context(w), dark ? darkName : light, &c)) {
        gdk_rgba_parse(&c, dark ? "#c6c6c6" : "#525252");
    }
    return c;
}

void ringCircle(cairo_t* cr, double x, double y, double r) {
    cairo_new_sub_path(cr);
    cairo_arc(cr, x, y, r, 0, 2 * M_PI);
}

gboolean drawRing(GtkWidget* w, cairo_t* cr, PaletteState* st) {
    bool dark = gtk_style_context_has_class(gtk_widget_get_style_context(gtk_widget_get_toplevel(w)), "darkMode");
    GdkRGBA fill = ringColor(w, dark, "amb_layer", "amb_dk_bg");
    GdkRGBA hole = ringColor(w, dark, "amb_bg", "amb_dk_layer");
    GdkRGBA border = ringColor(w, dark, "amb_border", "amb_dk_border");
    GdkRGBA hover = ringColor(w, dark, "amb_hover", "amb_dk_hover");
    GdkRGBA selected = ringColor(w, dark, "amb_selected", "amb_dk_selected");
    GdkRGBA text = ringColor(w, dark, "amb_text", "amb_dk_text");
    GdkRGBA text2 = ringColor(w, dark, "amb_text2", "amb_dk_text2");
    GdkRGBA accent = ringColor(w, dark, "amb_accent", "amb_dk_accent");

    double cx = gtk_widget_get_allocated_width(w) / 2.0, cy = gtk_widget_get_allocated_height(w) / 2.0;
    gdk_cairo_set_source_rgba(cr, &fill);
    ringCircle(cr, cx, cy, RING_SIZE / 2 - 1);
    cairo_fill_preserve(cr);
    gdk_cairo_set_source_rgba(cr, &border);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
    gdk_cairo_set_source_rgba(cr, &hole);
    ringCircle(cr, cx, cy, RING_HOLE / 2);
    cairo_fill_preserve(cr);
    gdk_cairo_set_source_rgba(cr, &border);
    cairo_stroke(cr);

    // the name of what sits in the chosen position
    if (const RadialOption* o = findRadialOption(st->radialSlots[static_cast<size_t>(st->radialSel)])) {
        PangoLayout* l = gtk_widget_create_pango_layout(w, _(o->name));
        PangoFontDescription* fd = pango_font_description_new();
        pango_font_description_set_size(fd, static_cast<gint>(8 * PANGO_SCALE));
        pango_layout_set_font_description(l, fd);
        pango_font_description_free(fd);
        pango_layout_set_width(l, static_cast<int>(RING_HOLE - 10) * PANGO_SCALE);
        pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
        pango_layout_set_alignment(l, PANGO_ALIGN_CENTER);
        int lw, lh;
        pango_layout_get_pixel_size(l, &lw, &lh);
        gdk_cairo_set_source_rgba(cr, &text);
        cairo_move_to(cr, cx - (RING_HOLE - 10) / 2.0, cy - lh / 2.0);
        pango_cairo_show_layout(cr, l);
        g_object_unref(l);
    }

    int scale = gtk_widget_get_scale_factor(w);
    GtkIconTheme* theme = gtk_icon_theme_get_for_screen(gtk_widget_get_screen(w));
    for (size_t i = 0; i < RADIAL_SLOTS; i++) {
        double a = -M_PI / 2 + static_cast<double>(i) * 2 * M_PI / RADIAL_SLOTS;
        double x = cx + std::cos(a) * RING_R, y = cy + std::sin(a) * RING_R;
        bool sel = static_cast<int>(i) == st->radialSel;
        if (sel || static_cast<int>(i) == st->radialHover) {
            gdk_cairo_set_source_rgba(cr, sel ? &selected : &hover);
            ringCircle(cr, x, y, RING_ITEM / 2);
            cairo_fill_preserve(cr);
            if (sel) {
                gdk_cairo_set_source_rgba(cr, &accent);
                cairo_set_line_width(cr, 1.5);
                cairo_stroke(cr);
            } else {
                cairo_new_path(cr);
            }
        }
        const RadialOption* o = findRadialOption(st->radialSlots[i]);
        if (!o) {
            continue;
        }
        if (cairo_surface_t* icon = gtk_icon_theme_load_surface(theme, o->icon, 16, scale, nullptr,
                                                                GTK_ICON_LOOKUP_FORCE_SIZE, nullptr)) {
            gdk_cairo_set_source_rgba(cr, sel ? &text : &text2);
            cairo_mask_surface(cr, icon, std::round(x - 8), std::round(y - 8));
            cairo_surface_destroy(icon);
        }
    }
    return true;
}

/// The position under (x, y) of the ring, -1 for none (RadialMenu::itemAt knows the big ring: bring the point to it)
int ringPositionAt(double x, double y) {
    double k = RadialMenu::RADIUS / RING_R;
    return RadialMenu::itemAt((x - RING_SIZE / 2) * k, (y - RING_SIZE / 2) * k, RADIAL_SLOTS);
}

void updateRadialPanel(PaletteState* st) {
    gtk_widget_queue_draw(st->ring);
    gchar* title = g_strdup_printf(_("Position %d: choose what goes in it"), st->radialSel + 1);
    gtk_label_set_text(GTK_LABEL(st->radialTitle), title);
    g_free(title);
    const std::string& here = st->radialSlots[static_cast<size_t>(st->radialSel)];
    for (auto const& [id, chip]: st->chips) {
        GtkStyleContext* ctx = gtk_widget_get_style_context(chip);
        if (id == here) {
            gtk_style_context_add_class(ctx, "on");
        } else {
            gtk_style_context_remove_class(ctx, "on");
        }
    }
}

struct ChipData {
    PaletteState* st;
    const char* id;
};

GtkWidget* radialChip(PaletteState* st, RadialOption const& o) {
    GtkWidget* b = gtk_button_new();
    gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
    gtk_widget_set_can_focus(b, false);
    addClass(b, "amb-chip");
    GtkWidget* inner = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_pack_start(GTK_BOX(inner), panelImage(o.icon, 16), false, false, 0);
    GtkWidget* name = gtk_label_new(_(o.name));
    gtk_label_set_xalign(GTK_LABEL(name), 0);
    gtk_box_pack_start(GTK_BOX(inner), name, true, true, 0);
    gtk_container_add(GTK_CONTAINER(b), inner);
    g_signal_connect_data(
            b, "clicked", G_CALLBACK(+[](GtkButton*, ChipData* d) {
                d->st->radialSlots[static_cast<size_t>(d->st->radialSel)] = d->id;
                saveRadial(d->st);
                updateRadialPanel(d->st);
            }),
            new ChipData{st, o.id}, +[](gpointer p, GClosure*) { delete static_cast<ChipData*>(p); }, GConnectFlags(0));
    st->chips.emplace_back(o.id, b);
    return b;
}

GtkWidget* buildRadialPage(PaletteState* st) {
    GtkWidget* page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    st->ring = gtk_drawing_area_new();
    gtk_widget_set_size_request(st->ring, static_cast<int>(RING_SIZE), static_cast<int>(RING_SIZE));
    gtk_widget_set_halign(st->ring, GTK_ALIGN_CENTER);
    gtk_widget_add_events(st->ring, GDK_BUTTON_PRESS_MASK | GDK_POINTER_MOTION_MASK | GDK_LEAVE_NOTIFY_MASK);
    g_signal_connect(st->ring, "draw", G_CALLBACK(drawRing), st);
    g_signal_connect(st->ring, "button-press-event",
                     G_CALLBACK(+[](GtkWidget*, GdkEventButton* ev, PaletteState* st) -> gboolean {
                         if (ev->button != GDK_BUTTON_PRIMARY) {
                             return FALSE;
                         }
                         if (int i = ringPositionAt(ev->x, ev->y); i >= 0) {
                             st->radialSel = i;
                             updateRadialPanel(st);
                         }
                         return TRUE;
                     }),
                     st);
    g_signal_connect(st->ring, "motion-notify-event",
                     G_CALLBACK(+[](GtkWidget* w, GdkEventMotion* ev, PaletteState* st) -> gboolean {
                         int i = ringPositionAt(ev->x, ev->y);
                         if (i != st->radialHover) {
                             st->radialHover = i;
                             gtk_widget_queue_draw(w);
                         }
                         return FALSE;
                     }),
                     st);
    g_signal_connect(st->ring, "leave-notify-event",
                     G_CALLBACK(+[](GtkWidget* w, GdkEventCrossing*, PaletteState* st) -> gboolean {
                         st->radialHover = -1;
                         gtk_widget_queue_draw(w);
                         return FALSE;
                     }),
                     st);
    gtk_box_pack_start(GTK_BOX(page), st->ring, false, false, 0);

    st->radialTitle = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(st->radialTitle), 0);
    addClass(st->radialTitle, "amb-radial-title");
    gtk_box_pack_start(GTK_BOX(page), st->radialTitle, false, false, 0);

    GtkWidget* flow = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow), GTK_SELECTION_NONE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(flow), true);
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(flow), 3);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flow), 4);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flow), 6);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flow), 6);
    for (auto const& o: radialOptions()) {
        gtk_container_add(GTK_CONTAINER(flow), radialChip(st, o));
    }
    gtk_box_pack_start(GTK_BOX(page), flow, false, false, 0);
    return page;
}

/// Shows a tab of the panel; the buttons follow it
void showTab(PaletteState* st, bool radial) {
    gtk_stack_set_visible_child_name(GTK_STACK(st->stack), radial ? "radial" : "tools");
    gtk_widget_set_visible(st->count, !radial);
    st->syncingTabs = true;  // set_active also emits "clicked"
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(st->tabTools), !radial);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(st->tabRadial), radial);
    st->syncingTabs = false;
}

struct TabData {
    PaletteState* st;
    bool radial;
};

GtkWidget* tabButton(PaletteState* st, const char* label, bool radial) {
    GtkWidget* b = gtk_toggle_button_new_with_label(label);
    gtk_widget_set_can_focus(b, false);
    g_signal_connect_data(
            b, "clicked", G_CALLBACK(+[](GtkButton*, TabData* d) {
                if (!d->st->syncingTabs) {
                    showTab(d->st, d->radial);  // touching the tab already on keeps it on
                }
            }),
            new TabData{st, radial}, +[](gpointer p, GClosure*) { delete static_cast<TabData*>(p); }, GConnectFlags(0));
    return b;
}

void restoreDefaults(PaletteState* st);
void setComplete(PaletteState* st, bool complete);

GtkWidget* buildPanel(PaletteState* st) {
    GtkWidget* pop = gtk_popover_new(st->box);
    gtk_popover_set_position(GTK_POPOVER(pop), GTK_POS_BOTTOM);
    addClass(pop, "amb-optpop");

    GtkWidget* body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    // two tabs: the tools of the bar, and the ring of the right button; beside them, how much the bar shows
    GtkWidget* head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 24);
    gtk_widget_set_margin_bottom(head, 12);
    GtkWidget* tabs = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    addClass(tabs, "amb-seg");
    gtk_widget_set_halign(tabs, GTK_ALIGN_START);
    st->tabTools = tabButton(st, _("Tools"), false);
    st->tabRadial = tabButton(st, _("Radial menu"), true);
    gtk_box_pack_start(GTK_BOX(tabs), st->tabTools, false, false, 0);
    gtk_box_pack_start(GTK_BOX(tabs), st->tabRadial, false, false, 0);
    gtk_box_pack_start(GTK_BOX(head), tabs, false, false, 0);
    GtkWidget* kits = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    addClass(kits, "amb-seg");
    for (bool complete: {false, true}) {
        GtkWidget* b = gtk_toggle_button_new_with_label(complete ? _("Complete") : _("Simple"));
        gtk_widget_set_tooltip_text(b, complete ? _("Every tool in the bar") : _("Only the pinned tools in the bar"));
        gtk_widget_set_can_focus(b, false);
        g_object_set_data(G_OBJECT(b), "amb-complete", GINT_TO_POINTER(complete));
        g_signal_connect(b, "clicked", G_CALLBACK(+[](GtkWidget* w, PaletteState* st) {
                             if (!st->syncingKits) {
                                 setComplete(st, g_object_get_data(G_OBJECT(w), "amb-complete") != nullptr);
                             }
                         }),
                         st);
        gtk_box_pack_start(GTK_BOX(kits), b, false, false, 0);
        st->kits.push_back(b);
    }
    gtk_box_pack_end(GTK_BOX(head), kits, false, false, 0);
    gtk_box_pack_start(GTK_BOX(body), head, false, false, 0);
    st->stack = gtk_stack_new();
    gtk_stack_set_hhomogeneous(GTK_STACK(st->stack), true);
    gtk_stack_set_vhomogeneous(GTK_STACK(st->stack), false);
    gtk_stack_set_interpolate_size(GTK_STACK(st->stack), false);
    gtk_box_pack_start(GTK_BOX(body), st->stack, false, false, 0);

    GtkWidget* grid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid), 18);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 10);
    gtk_grid_set_column_homogeneous(GTK_GRID(grid), true);
    for (int g = 0; g < static_cast<int>(std::size(GROUPS)); g++) {
        GtkWidget* col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        gtk_widget_set_valign(col, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(col), sectionLabel(_(GROUPS[g]), true), false, false, 0);
        for (auto const& it: ITEMS) {
            if (it.group == g) {
                gtk_box_pack_start(GTK_BOX(col), panelRow(st, it), false, false, 0);
            }
        }
        gtk_grid_attach(GTK_GRID(grid), col, g % 3, g / 3, 1, 1);
    }
    gtk_stack_add_named(GTK_STACK(st->stack), grid, "tools");
    gtk_stack_add_named(GTK_STACK(st->stack), buildRadialPage(st), "radial");

    GtkWidget* foot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    addClass(foot, "amb-pick-foot");
    st->count = gtk_label_new("");
    addClass(st->count, "amb-pick-count");
    gtk_box_pack_start(GTK_BOX(foot), st->count, false, false, 0);
    GtkWidget* restore = linkButton("xopp-undo-2", _("Restore the default"));
    gtk_box_pack_end(GTK_BOX(foot), restore, false, false, 0);
    g_signal_connect(restore, "clicked", G_CALLBACK(+[](GtkButton*, PaletteState* st) { restoreDefaults(st); }), st);
    gtk_box_pack_start(GTK_BOX(body), foot, false, false, 0);

    gtk_container_add(GTK_CONTAINER(pop), body);
    gtk_widget_show_all(body);
    showTab(st, false);
    updateRadialPanel(st);
    // the "..." button stays down while the panel is open
    g_signal_connect(pop, "notify::visible", G_CALLBACK(+[](GObject* o, GParamSpec*, PaletteState* st) {
                         gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(st->more),
                                                      gtk_widget_get_visible(GTK_WIDGET(o)));
                     }),
                     st);
    return pop;
}

// ---------------------------------------------------------------------------------------------------------------------
// The colours of the bar
// ---------------------------------------------------------------------------------------------------------------------

/// The colours of the Summa have a name; any other one is known by its hex
std::string colorName(uint32_t rgb) {
    switch (rgb) {
        case 0x161616:
            return C_("Color", "Black");
        case 0x8044ca:
            return C_("Color", "Violet");
        case 0x2548c7:
            return C_("Color", "Blue");
        case 0xc2410c:
            return C_("Color", "Orange");
        case 0x0f7b55:
            return C_("Color", "Green");
        case 0xfde047:
            return C_("Color", "Yellow");
        case 0x86efac:
            return C_("Color", "Light green");
        case 0xf0c97a:
            return C_("Color", "Sand");
        case 0xa9cbb7:
            return C_("Color", "Sage");
        case 0xe8b0a6:
            return C_("Color", "Rose");
        case 0xb4c3de:
            return C_("Color", "Light blue");
        case 0xf9a8d4:
            return C_("Color", "Pink");
        default:
            return paletteColorHex(rgb);
    }
}

std::vector<uint32_t>& colorsInUse(PaletteState* st) {
    return toolInUse(winActions(st->box)) == TOOL_HIGHLIGHTER ? st->markerColors : st->colors;
}

void rebuildColors(PaletteState* st) {
    fillOptions(st);
    rebuildBar(st);  // the options have another length
}

void removeColor(PaletteState* st, uint32_t rgb) {
    auto& colors = colorsInUse(st);
    if (colors.size() <= 1) {
        return;
    }
    colors.erase(std::remove(colors.begin(), colors.end(), rgb), colors.end());
    saveColors(st);
    // not from inside the event of the button that goes away
    g_idle_add(
            +[](gpointer p) -> gboolean {
                rebuildColors(static_cast<PaletteState*>(p));
                return G_SOURCE_REMOVE;
            },
            st);
}

void addColor(PaletteState* st, uint32_t rgb) {
    auto& colors = colorsInUse(st);
    if (std::find(colors.begin(), colors.end(), rgb) == colors.end()) {
        if (colors.size() >= PALETTE_MAX_COLORS) {
            colors.pop_back();  // the last one gives its place
        }
        colors.push_back(rgb);
        saveColors(st);
        rebuildColors(st);
    }
    if (GActionGroup* g = winActions(st->box)) {
        Color color(static_cast<uint8_t>(rgb >> 16), static_cast<uint8_t>(rgb >> 8), static_cast<uint8_t>(rgb));
        g_action_group_activate_action(g, "tool-color", makeGVariant(color));
    }
}

void askColor(PaletteState* st) {
    GtkWidget* top = gtk_widget_get_toplevel(st->box);
    GtkWidget* dialog =
            gtk_color_chooser_dialog_new(_("Another color"), GTK_IS_WINDOW(top) ? GTK_WINDOW(top) : nullptr);
    gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(dialog), false);
    g_signal_connect(dialog, "response", G_CALLBACK(+[](GtkDialog* d, int response, PaletteState* st) {
                         if (response == GTK_RESPONSE_OK) {
                             GdkRGBA c;
                             gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(d), &c);
                             auto byte = [](double v) { return static_cast<uint32_t>(std::lround(v * 255.0)) & 0xff; };
                             addColor(st, (byte(c.red) << 16) | (byte(c.green) << 8) | byte(c.blue));
                         }
                         gtk_widget_destroy(GTK_WIDGET(d));
                     }),
                     st);
    gtk_window_present(GTK_WINDOW(dialog));
}

// ---------------------------------------------------------------------------------------------------------------------
// The favourite pens: tool, colour and thickness together
// ---------------------------------------------------------------------------------------------------------------------

const char* favoriteSizeAction(const std::string& tool) {
    return tool == "highlighter" ? "tool-highlighter-size" : "tool-pen-size";
}

/// The thickness names Xournal++ already has, in lower case for the tip
std::string sizeName(int size) {
    const char* name = "";
    switch (size) {
        case TOOL_SIZE_VERY_FINE:
            name = _("Very thin");
            break;
        case TOOL_SIZE_FINE:
            name = _("Thin");
            break;
        case TOOL_SIZE_MEDIUM:
            name = _("Medium");
            break;
        case TOOL_SIZE_THICK:
            name = _("Thick");
            break;
        case TOOL_SIZE_VERY_THICK:
            name = _("Very thick");
            break;
        default:
            break;
    }
    gchar* low = g_utf8_strdown(name, -1);
    std::string out = low;
    g_free(low);
    return out;
}

/// Tool, colour and thickness at once, through the actions of the window
void applyFavorite(GActionGroup* g, PaletteFavorite const& f) {
    Item const* it = findItem(f.tool);
    if (!g || !it) {
        return;
    }
    g_action_group_activate_action(g, "select-tool", makeGVariant(it->tool));
    Color color(static_cast<uint8_t>(f.color >> 16), static_cast<uint8_t>(f.color >> 8), static_cast<uint8_t>(f.color));
    g_action_group_activate_action(g, "tool-color", makeGVariant(color));
    g_action_group_activate_action(g, favoriteSizeAction(f.tool), makeGVariant(static_cast<ToolSize>(f.size)));
}

/// The tool, colour and thickness in use now, as a favourite (an empty tool: the tool in use cannot be a favourite)
PaletteFavorite currentFavorite(GActionGroup* g) {
    PaletteFavorite f;
    GVariant* tool = g_action_group_get_action_state(g, "select-tool");
    if (!tool) {
        return f;
    }
    ToolType type = getGVariantValue<ToolType>(tool);
    g_variant_unref(tool);
    if (type != TOOL_PEN && type != TOOL_HIGHLIGHTER) {
        return f;
    }
    f.tool = type == TOOL_PEN ? "pencil" : "highlighter";
    if (GVariant* color = g_action_group_get_action_state(g, "tool-color")) {
        f.color = static_cast<uint32_t>(getGVariantValue<Color>(color)) & 0xffffffU;
        g_variant_unref(color);
    }
    if (GVariant* size = g_action_group_get_action_state(g, favoriteSizeAction(f.tool))) {
        f.size = static_cast<int>(getGVariantValue<ToolSize>(size));
        g_variant_unref(size);
    }
    return f;
}

/// A favourite is on while the tool, the colour and the thickness in use are its own
void syncFavorites(PaletteState* st) {
    GActionGroup* g = winActions(st->box);
    PaletteFavorite now = g ? currentFavorite(g) : PaletteFavorite{};
    st->syncingFavorites = true;
    for (size_t i = 0; i < st->favButtons.size() && i < st->favorites.size(); i++) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(st->favButtons[i]),
                                     !now.tool.empty() && now == st->favorites[i]);
    }
    st->syncingFavorites = false;
}

void followTool(GtkWidget* box) {
    if (g_object_get_data(G_OBJECT(box), "amb-follows")) {
        return;
    }
    GActionGroup* g = winActions(box);
    if (!g) {
        return;
    }
    g_object_set_data(G_OBJECT(box), "amb-follows", GINT_TO_POINTER(1));
    auto update = +[](GActionGroup*, const gchar*, GVariant*, GtkWidget* b) {
        if (auto* st = static_cast<PaletteState*>(g_object_get_data(G_OBJECT(b), "amb-state"))) {
            toolStateChanged(st);
        }
    };
    auto follow = [&](const char* action) {
        std::string signal = std::string("action-state-changed::") + action;
        g_signal_connect_object(g, signal.c_str(), G_CALLBACK(update), box, GConnectFlags(0));
    };
    for (const char* action: {"select-tool", "tool-color", "tool-pen-size", "tool-highlighter-size"}) {
        follow(action);
    }
    for (auto const& it: ITEMS) {
        if (it.kind == Kind::MODE) {
            follow(it.action);
        }
    }
}

/// The circle of a favourite: its colour, with the icon of the tool in white (dark, on a light colour)
struct FavoriteLook {
    uint32_t rgb;
    const char* icon;
};

gboolean drawFavorite(GtkWidget* w, cairo_t* cr, FavoriteLook* look) {
    constexpr int ICON = 13;
    double cx = gtk_widget_get_allocated_width(w) / 2.0;
    double cy = gtk_widget_get_allocated_height(w) / 2.0;
    double r = ((look->rgb >> 16) & 0xff) / 255.0, g = ((look->rgb >> 8) & 0xff) / 255.0,
           b = (look->rgb & 0xff) / 255.0;
    GtkWidget* button = gtk_widget_get_parent(w);
    cairo_set_source_rgb(cr, r, g, b);
    cairo_arc(cr, cx, cy, 12, 0, 2 * M_PI);
    GdkRGBA text;
    gtk_style_context_get_color(gtk_widget_get_style_context(button), gtk_widget_get_state_flags(button), &text);
    if (text.green > 0.5 && g < 0.2) {  // a dark colour would vanish on the dark theme: a thin light ring keeps it
        cairo_fill_preserve(cr);
        cairo_set_source_rgb(cr, 0xf4 / 255.0, 0xf4 / 255.0, 0xf4 / 255.0);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
    } else {
        cairo_fill(cr);
    }
    // the icons of the theme have their colour in the file: use them as a mask and paint it white or dark
    int scale = gtk_widget_get_scale_factor(w);
    GtkIconTheme* theme = gtk_icon_theme_get_for_screen(gtk_widget_get_screen(w));
    if (cairo_surface_t* icon = gtk_icon_theme_load_surface(theme, look->icon, ICON, scale, nullptr,
                                                            GTK_ICON_LOOKUP_FORCE_SIZE, nullptr)) {
        if (paletteColorIsLight(look->rgb)) {
            cairo_set_source_rgb(cr, 0x16 / 255.0, 0x16 / 255.0, 0x16 / 255.0);
        } else {
            cairo_set_source_rgb(cr, 1, 1, 1);
        }
        cairo_mask_surface(cr, icon, std::round(cx - ICON / 2.0), std::round(cy - ICON / 2.0));
        cairo_surface_destroy(icon);
    }
    return true;
}

void enableSaveButton(GtkWidget* button, bool on) {
    gtk_widget_set_sensitive(button, on);
    if (auto* around = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(button), "amb-around"))) {
        gtk_event_box_set_above_child(GTK_EVENT_BOX(around), !on);
    }
}

void rebuildFavorites(PaletteState* st) {
    gtk_container_foreach(GTK_CONTAINER(st->favsBox), destroyChild, nullptr);
    st->favButtons.clear();
    for (size_t i = 0; i < st->favorites.size(); i++) {
        PaletteFavorite const& fav = st->favorites[i];
        Item const* it = findItem(fav.tool);
        if (!it) {
            continue;
        }
        GtkWidget* b = gtk_toggle_button_new();
        gtk_widget_set_can_focus(b, false);
        gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
        addClass(b, "amb-pal-tool");  // marked like the tools
        addClass(b, "amb-pal-fav");
        gtk_widget_set_size_request(b, st->lying() ? FAV_LENGTH : BUTTON, st->lying() ? BUTTON : FAV_LENGTH);
        GtkWidget* area = gtk_drawing_area_new();
        gtk_widget_set_size_request(area, 24, 24);
        g_signal_connect_data(
                area, "draw", G_CALLBACK(drawFavorite), new FavoriteLook{fav.color, it->icon},
                +[](gpointer p, GClosure*) { delete static_cast<FavoriteLook*>(p); }, GConnectFlags(0));
        g_signal_connect_swapped(b, "toggled", G_CALLBACK(gtk_widget_queue_draw), area);
        gtk_container_add(GTK_CONTAINER(b), area);
        gtk_widget_show_all(b);

        // "Pen · Violet · thin", and the number key of its position
        setOverlayTip(b, [name = std::string(_(it->name)), color = colorName(fav.color), size = sizeName(fav.size),
                          key = std::to_string(i + 1)]() {
            return escapeMarkup(name + " · " + color + " · " + size) + "  <span alpha=\"70%\">" + key + "</span>";
        });

        g_object_set_data_full(
                G_OBJECT(b), "amb-fav", new PaletteFavorite(fav),
                +[](gpointer p) { delete static_cast<PaletteFavorite*>(p); });
        g_signal_connect(b, "clicked", G_CALLBACK(+[](GtkButton* w, PaletteState* st) {
                             if (st->syncingFavorites) {
                                 return;  // the button was only brought in step with the tool, not touched
                             }
                             auto* f = static_cast<PaletteFavorite*>(g_object_get_data(G_OBJECT(w), "amb-fav"));
                             applyFavorite(winActions(GTK_WIDGET(w)), *f);
                             syncFavorites(st);
                         }),
                         st);
        // the right button takes it off, with no question (and does not reach the palette, which opens the panel)
        g_signal_connect(b, "button-press-event",
                         G_CALLBACK(+[](GtkWidget* w, GdkEventButton* ev, PaletteState* st) -> gboolean {
                             if (ev->button != GDK_BUTTON_SECONDARY) {
                                 return FALSE;
                             }
                             auto* f = static_cast<PaletteFavorite*>(g_object_get_data(G_OBJECT(w), "amb-fav"));
                             st->favorites.erase(std::remove(st->favorites.begin(), st->favorites.end(), *f),
                                                 st->favorites.end());
                             saveFavorites(st);
                             // not from inside the event of the button that goes away
                             g_idle_add(
                                     +[](gpointer p) -> gboolean {
                                         rebuildFavorites(static_cast<PaletteState*>(p));
                                         return G_SOURCE_REMOVE;
                                     },
                                     st);
                             return TRUE;
                         }),
                         st);
        gtk_box_pack_start(GTK_BOX(st->favsBox), b, false, false, 0);
        st->favButtons.push_back(b);
    }
    for (GtkWidget* b: st->saveButtons) {
        enableSaveButton(b, !favoritesFull(st));
    }
    syncFavorites(st);
    rebuildBar(st);
}

bool favoritesFull(PaletteState* st) { return st->favorites.size() >= PALETTE_MAX_FAVORITES; }

void registerSaveButton(PaletteState* st, GtkWidget* button) {
    st->saveButtons.push_back(button);
    enableSaveButton(button, !favoritesFull(st));
}

void saveFavorite(PaletteState* st, ToolType type) {
    GActionGroup* g = winActions(st->box);
    if (!g || favoritesFull(st)) {
        return;
    }
    PaletteFavorite fav = currentFavorite(g);
    if (fav.tool.empty() || fav.tool != (type == TOOL_PEN ? "pencil" : "highlighter")) {
        return;
    }
    if (std::find(st->favorites.begin(), st->favorites.end(), fav) != st->favorites.end()) {
        return;  // the same one again does not repeat
    }
    st->favorites.push_back(fav);
    saveFavorites(st);
    rebuildFavorites(st);
}

void restoreDefaults(PaletteState* st) {
    st->tools = defaultPaletteTools();
    st->colors = defaultPaletteColors();
    st->markerColors = defaultMarkerColors();
    st->favorites.clear();
    st->radialSlots = defaultRadialSlots();
    saveTools(st);
    saveColors(st);
    saveFavorites(st);
    saveRadial(st);
    fillOptions(st);
    rebuildFavorites(st);
    updatePanel(st);
    updateRadialPanel(st);
}

void setComplete(PaletteState* st, bool complete) {
    if (st->complete != complete) {
        st->complete = complete;
        st->control->getSettings()->setAmbitusBarComplete(complete);
        rebuildBar(st);
        if (st->onPlaced) {
            st->onPlaced();
        }
    }
    updatePanel(st);
}

GtkWidget* barButton(const char* icon, const char* tip, const char* action) {
    GtkWidget* b = action ? gtk_button_new() : gtk_toggle_button_new();
    gtk_widget_set_can_focus(b, false);
    gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    gtk_button_set_image(GTK_BUTTON(b), gtk_image_new_from_icon_name(icon, GTK_ICON_SIZE_LARGE_TOOLBAR));
    if (action) {
        gtk_actionable_set_action_name(GTK_ACTIONABLE(b), action);
        setTip(b, tip, TOOL_NONE);
    } else {
        setOverlayTipText(b, tip);
    }
    return b;
}

// ---------------------------------------------------------------------------------------------------------------------
// Where the bar is, and moving it by its grip
// ---------------------------------------------------------------------------------------------------------------------

/// Puts a widget of the overlay at a side, `edge` px from it
void placeAt(PaletteState* st, GtkWidget* w, BarSide side, int edge) {
    const bool lying = side == BarSide::BOTTOM || side == BarSide::TOP;
    gtk_widget_set_halign(w, lying ? GTK_ALIGN_CENTER : (side == BarSide::LEFT ? GTK_ALIGN_START : GTK_ALIGN_END));
    gtk_widget_set_valign(w, !lying ? GTK_ALIGN_CENTER : (side == BarSide::TOP ? GTK_ALIGN_START : GTK_ALIGN_END));
    gtk_widget_set_margin_top(w, side == BarSide::TOP ? edge : 0);
    gtk_widget_set_margin_bottom(w, side == BarSide::BOTTOM ? edge : 0);
    gtk_widget_set_margin_start(w, st->spanStart + (side == BarSide::LEFT ? edge : 0));
    gtk_widget_set_margin_end(w, st->spanEnd + (side == BarSide::RIGHT ? edge : 0));
}

void moveBar(PaletteState* st, BarSide side) {
    if (side == st->side) {
        return;
    }
    st->side = side;
    st->control->getSettings()->setAmbitusBarSide(barSideId(side));
    gtk_popover_set_position(GTK_POPOVER(st->panel), awayFromEdge(side));
    fillOptions(st);
    rebuildFavorites(st);
    placeAt(st, st->root, side, BAR_EDGE);
    if (st->onPlaced) {
        st->onPlaced();
    }
}

/// The outline of the bar where it goes, and the bar itself faded meanwhile
void showGhost(PaletteState* st) {
    int along = 0;
    int across = 0;
    const bool lies = st->target == BarSide::BOTTOM || st->target == BarSide::TOP;
    along = gtk_widget_get_allocated_width(st->root);
    across = gtk_widget_get_allocated_height(st->root);
    if (!st->lying()) {
        std::swap(along, across);
    }
    GtkAllocation a;
    gtk_widget_get_allocation(st->area, &a);
    along = std::min(along, (lies ? a.width : a.height) - 2 * BAR_EDGE);
    gtk_widget_set_size_request(st->ghost, lies ? along : across, lies ? across : along);
    placeAt(st, st->ghost, st->target, BAR_EDGE);
    gtk_widget_set_visible(st->ghost, st->target != st->side);
}

void endDrag(PaletteState* st) {
    st->dragging = false;
    gtk_widget_hide(st->ghost);
    gtk_widget_set_opacity(st->root, 1);
}

GtkWidget* makeGrip(PaletteState* st) {
    GtkWidget* grip = gtk_event_box_new();
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(grip), false);
    addClass(grip, "amb-pal-grip");
    gtk_container_add(GTK_CONTAINER(grip), gtk_image_new_from_icon_name("xopp-grip-vertical", GTK_ICON_SIZE_MENU));
    gtk_widget_add_events(grip, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_BUTTON1_MOTION_MASK |
                                        GDK_ENTER_NOTIFY_MASK | GDK_LEAVE_NOTIFY_MASK);
    setOverlayTipText(grip, _("Drag to another side"));
    g_signal_connect(grip, "realize", G_CALLBACK(+[](GtkWidget* w, gpointer) {
                         // no window of its own is seen: the cursor goes on the one that takes the events
                         GdkCursor* c = gdk_cursor_new_from_name(gtk_widget_get_display(w), "grab");
                         for (GList* l = gdk_window_peek_children(gtk_widget_get_window(w)); c && l; l = l->next) {
                             gpointer owner = nullptr;
                             gdk_window_get_user_data(GDK_WINDOW(l->data), &owner);
                             if (owner == w) {
                                 gdk_window_set_cursor(GDK_WINDOW(l->data), c);
                             }
                         }
                         g_clear_object(&c);
                     }),
                     nullptr);
    g_signal_connect(grip, "button-press-event",
                     G_CALLBACK(+[](GtkWidget*, GdkEventButton* ev, PaletteState* st) -> gboolean {
                         if (ev->button != GDK_BUTTON_PRIMARY || ev->type != GDK_BUTTON_PRESS) {
                             return ev->button == GDK_BUTTON_PRIMARY;
                         }
                         closeOptions(st);
                         st->dragging = true;
                         st->target = st->side;
                         gtk_widget_set_opacity(st->root, .5);
                         return true;
                     }),
                     st);
    g_signal_connect(grip, "motion-notify-event",
                     G_CALLBACK(+[](GtkWidget*, GdkEventMotion* ev, PaletteState* st) -> gboolean {
                         GdkWindow* win = gtk_widget_get_window(st->area);
                         if (!st->dragging || !win) {
                             return false;
                         }
                         int ox = 0;
                         int oy = 0;
                         gdk_window_get_origin(win, &ox, &oy);
                         GtkAllocation a;
                         gtk_widget_get_allocation(st->area, &a);
                         if (!gtk_widget_get_has_window(st->area)) {
                             ox += a.x;
                             oy += a.y;
                         }
                         st->target = nearestSide((ev->x_root - ox) / std::max(1, a.width),
                                                  (ev->y_root - oy) / std::max(1, a.height), st->target);
                         showGhost(st);
                         return true;
                     }),
                     st);
    g_signal_connect(grip, "button-release-event",
                     G_CALLBACK(+[](GtkWidget*, GdkEventButton* ev, PaletteState* st) -> gboolean {
                         if (!st->dragging || ev->button != GDK_BUTTON_PRIMARY) {
                             return false;
                         }
                         endDrag(st);
                         // the grip changes place: after its own event
                         g_idle_add(
                                 +[](gpointer p) -> gboolean {
                                     auto* st = static_cast<PaletteState*>(p);
                                     moveBar(st, st->target);
                                     return G_SOURCE_REMOVE;
                                 },
                                 st);
                         return true;
                     }),
                     st);
    // the system took the pointer away (another window, a dialog): the bar stays where it was
    g_signal_connect(grip, "grab-broken-event",
                     G_CALLBACK(+[](GtkWidget*, GdkEvent*, PaletteState* st) -> gboolean {
                         if (st->dragging) {
                             endDrag(st);
                         }
                         return false;
                     }),
                     st);
    return grip;
}
}  // namespace

// ---------------------------------------------------------------------------------------------------------------------
// What the settings keep
// ---------------------------------------------------------------------------------------------------------------------

namespace {
std::vector<std::string> splitList(const std::string& text) {
    std::vector<std::string> out;
    size_t from = 0;
    while (from <= text.size()) {
        size_t to = text.find(',', from);
        if (to == std::string::npos) {
            to = text.size();
        }
        std::string item = text.substr(from, to - from);
        size_t a = item.find_first_not_of(" \t\r\n");
        size_t b = item.find_last_not_of(" \t\r\n");
        if (a != std::string::npos) {
            out.push_back(item.substr(a, b - a + 1));
        }
        from = to + 1;
    }
    return out;
}

std::string joinList(const std::vector<std::string>& items) {
    std::string out;
    for (auto const& i: items) {
        if (!out.empty()) {
            out += ',';
        }
        out += i;
    }
    return out;
}
}  // namespace

std::vector<std::string> defaultPaletteTools() { return {"pencil", "highlighter", "eraser", "lasso", "shapes"}; }

std::vector<uint32_t> defaultPaletteColors() { return {0x161616, 0x2548c7, 0xc2410c}; }

std::vector<uint32_t> defaultMarkerColors() { return {0xfde047, 0x86efac, 0xf9a8d4}; }

std::vector<std::string> parsePaletteTools(const std::string& text) {
    std::vector<std::string> tools;
    for (auto& id: splitList(text)) {
        if (findItem(id) && std::find(tools.begin(), tools.end(), id) == tools.end()) {
            tools.push_back(std::move(id));
        }
    }
    return tools.empty() ? defaultPaletteTools() : tools;
}

std::string serializePaletteTools(const std::vector<std::string>& tools) { return joinList(tools); }

std::vector<uint32_t> parsePaletteColors(const std::string& text, const std::vector<uint32_t>& defaults) {
    std::vector<uint32_t> colors;
    for (auto const& item: splitList(text)) {
        std::string hex = !item.empty() && item[0] == '#' ? item.substr(1) : item;
        if (hex.size() != 6 || !std::all_of(hex.begin(), hex.end(), [](unsigned char c) { return std::isxdigit(c); })) {
            continue;
        }
        auto rgb = static_cast<uint32_t>(std::stoul(hex, nullptr, 16));
        if (colors.size() < PALETTE_MAX_COLORS && std::find(colors.begin(), colors.end(), rgb) == colors.end()) {
            colors.push_back(rgb);
        }
    }
    return colors.empty() ? defaults : colors;
}

std::string serializePaletteColors(const std::vector<uint32_t>& colors) {
    std::vector<std::string> hex;
    for (uint32_t c: colors) {
        char buf[8];
        g_snprintf(buf, sizeof(buf), "%06x", c & 0xffffffU);
        hex.emplace_back(buf);
    }
    return joinList(hex);
}

namespace {
std::vector<std::string> splitFields(const std::string& text, char sep) {
    std::vector<std::string> out;
    size_t from = 0;
    while (from <= text.size()) {
        size_t to = text.find(sep, from);
        if (to == std::string::npos) {
            to = text.size();
        }
        std::string item = text.substr(from, to - from);
        size_t a = item.find_first_not_of(" \t\r\n");
        size_t b = item.find_last_not_of(" \t\r\n");
        out.push_back(a == std::string::npos ? "" : item.substr(a, b - a + 1));
        from = to + 1;
    }
    return out;
}
}  // namespace

std::vector<PaletteFavorite> parsePaletteFavorites(const std::string& text) {
    std::vector<PaletteFavorite> favorites;
    for (auto const& entry: splitFields(text, ';')) {
        auto fields = splitFields(entry, ':');
        if (fields.size() != 3 || (fields[0] != "pencil" && fields[0] != "highlighter")) {
            continue;
        }
        std::string hex = !fields[1].empty() && fields[1][0] == '#' ? fields[1].substr(1) : fields[1];
        if (hex.size() != 6 || !std::all_of(hex.begin(), hex.end(), [](unsigned char c) { return std::isxdigit(c); })) {
            continue;
        }
        if (fields[2].size() != 1 || fields[2][0] < '0' || fields[2][0] > '0' + TOOL_SIZE_VERY_THICK) {
            continue;
        }
        PaletteFavorite fav{fields[0], static_cast<uint32_t>(std::stoul(hex, nullptr, 16)), fields[2][0] - '0'};
        if (favorites.size() < PALETTE_MAX_FAVORITES &&
            std::find(favorites.begin(), favorites.end(), fav) == favorites.end()) {
            favorites.push_back(std::move(fav));
        }
    }
    return favorites;
}

std::string serializePaletteFavorites(const std::vector<PaletteFavorite>& favorites) {
    std::string out;
    for (auto const& f: favorites) {
        char buf[16];
        g_snprintf(buf, sizeof(buf), ":%06x:%d", f.color & 0xffffffU, f.size);
        if (!out.empty()) {
            out += ';';
        }
        out += f.tool + buf;
    }
    return out;
}

const std::vector<RadialOption>& radialOptions() {
    static const std::vector<RadialOption> options = {
            {"pencil", RadialKind::TOOL, TOOL_PEN, nullptr, "xopp-tool-pencil", N_("Pen")},
            {"highlighter", RadialKind::TOOL, TOOL_HIGHLIGHTER, nullptr, "xopp-tool-highlighter", N_("Marker")},
            {"eraser", RadialKind::TOOL, TOOL_ERASER, nullptr, "xopp-tool-eraser", N_("Eraser")},
            {"lasso", RadialKind::TOOL, TOOL_SELECT_REGION, nullptr, "xopp-select-lasso", N_("Lasso")},
            {"text", RadialKind::TOOL, TOOL_TEXT, nullptr, "xopp-tool-text", N_("Text")},
            {"latex", RadialKind::TOOL, TOOL_LATEX, nullptr, "xopp-tool-math-tex", N_("Formula")},
            {"hand", RadialKind::TOOL, TOOL_HAND, nullptr, "xopp-hand", N_("Move the page")},
            {"laser", RadialKind::TOOL, TOOL_LASER_POINTER_PEN, nullptr, "xopp-laser-pointer", N_("Laser pointer")},
            {"shapes", RadialKind::SHAPES, TOOL_PEN, nullptr, "xopp-shape-recognizer", N_("Shapes")},
            {"image", RadialKind::TOOL, TOOL_IMAGE, nullptr, "xopp-tool-image", N_("Image")},
            {"tape", RadialKind::TOOL, TOOL_TAPE, nullptr, "xopp-tape", N_("Study tape")},
            {"vspace", RadialKind::TOOL, TOOL_VERTICAL_SPACE, nullptr, "xopp-vertical-space", N_("Open space")},
            {"undo", RadialKind::ACTION, TOOL_NONE, "undo", "xopp-edit-undo", N_("Undo")},
            {"redo", RadialKind::ACTION, TOOL_NONE, "redo", "xopp-edit-redo", N_("Redo")},
            {"convert", RadialKind::ACTION, TOOL_NONE, "convert-to-text", "xopp-convert-text", N_("Convert to text")},
            {"send", RadialKind::ACTION, TOOL_NONE, "send-page-to-summa", "xopp-send", N_("Send to Summa")},
            {"copy", RadialKind::ACTION, TOOL_NONE, "copy-page-as-image", "xopp-edit-copy", N_("Copy the page")},
    };
    return options;
}

const RadialOption* findRadialOption(const std::string& id) {
    for (auto const& o: radialOptions()) {
        if (id == o.id) {
            return &o;
        }
    }
    return nullptr;
}

std::vector<std::string> defaultRadialSlots() {
    return {"pencil", "highlighter", "shapes", "redo", "send", "undo", "lasso", "eraser"};
}

std::vector<std::string> parseRadialSlots(const std::string& text) {
    std::vector<std::string> slots = splitFields(text, ',');
    std::vector<std::string> defaults = defaultRadialSlots();
    if (slots.size() != RADIAL_SLOTS) {
        return defaults;
    }
    for (size_t i = 0; i < slots.size(); i++) {
        if (!findRadialOption(slots[i])) {
            slots[i] = defaults[i];
        }
    }
    return slots;
}

std::string serializeRadialSlots(const std::vector<std::string>& slots) { return joinList(slots); }

bool paletteColorIsLight(uint32_t rgb) {
    double luminance = 0.299 * ((rgb >> 16) & 0xff) + 0.587 * ((rgb >> 8) & 0xff) + 0.114 * (rgb & 0xff);
    return luminance / 255.0 > 0.6;
}

bool callPaletteFavorite(Control* control, size_t index) {
    Settings* settings = control->getSettings();
    auto favorites = parsePaletteFavorites(settings->getAmbitusPaletteFavorites());
    if (favorites.empty()) {
        return false;
    }
    if (index < favorites.size()) {
        applyFavorite(gtk_widget_get_action_group(control->getWindow()->getWindow(), "win"), favorites[index]);
    }
    return true;
}

bool callPaletteColor(Control* control, size_t index) {
    GActionGroup* g = gtk_widget_get_action_group(control->getWindow()->getWindow(), "win");
    if (!g || !g_action_group_get_action_enabled(g, "tool-color")) {
        return false;
    }
    Settings* settings = control->getSettings();
    const auto colors = toolInUse(g) == TOOL_HIGHLIGHTER ?
                                parsePaletteColors(settings->getAmbitusMarkerColors(), defaultMarkerColors()) :
                                parsePaletteColors(settings->getAmbitusPaletteColors());
    if (index >= colors.size()) {
        return false;
    }
    const uint32_t c = colors[index];
    g_action_group_activate_action(g, "tool-color",
                                   makeGVariant(Color(static_cast<uint8_t>(c >> 16), static_cast<uint8_t>(c >> 8),
                                                      static_cast<uint8_t>(c))));
    return true;
}

std::string paletteColorHex(uint32_t rgb) {
    char buf[8];
    g_snprintf(buf, sizeof(buf), "#%06X", rgb & 0xffffffU);
    return buf;
}

std::string paletteColorName(uint32_t rgb) { return colorName(rgb); }

std::vector<size_t> barLines(const std::vector<BarPiece>& pieces, int room) {
    std::vector<size_t> lines;
    int used = 0;
    for (size_t i = 0; i < pieces.size(); i++) {
        int more = pieces[i].length;
        if (!lines.empty()) {
            more += BAR_GAP + (pieces[i].group != pieces[i - 1].group ? BAR_SEPARATOR + BAR_GAP : 0);
        }
        if (lines.empty() || used + more > room) {
            lines.push_back(i);
            used = pieces[i].length;
        } else {
            used += more;
        }
    }
    return lines;
}

BarSide nearestSide(double x, double y, BarSide now) {
    auto distance = [x, y](BarSide side) {
        switch (side) {
            case BarSide::LEFT:
                return x;
            case BarSide::RIGHT:
                return 1 - x;
            case BarSide::TOP:
                return y;
            default:
                return 1 - y;
        }
    };
    BarSide best = now;
    for (BarSide side: {BarSide::BOTTOM, BarSide::TOP, BarSide::LEFT, BarSide::RIGHT}) {
        if (distance(side) < distance(best) - .04) {  // clearly closer: near a corner it does not jump
            best = side;
        }
    }
    return best;
}

const char* barSideId(BarSide side) {
    switch (side) {
        case BarSide::TOP:
            return "top";
        case BarSide::LEFT:
            return "left";
        case BarSide::RIGHT:
            return "right";
        default:
            return "bottom";
    }
}

BarSide barSideFrom(const std::string& id) {
    for (BarSide side: {BarSide::TOP, BarSide::LEFT, BarSide::RIGHT}) {
        if (id == barSideId(side)) {
            return side;
        }
    }
    return BarSide::BOTTOM;
}

WritingBar::WritingBar(Control* control, GtkOverlay* overlay, GtkWidget* area) {
    Settings* settings = control->getSettings();
    state = new PaletteState;
    state->control = control;
    state->side = barSideFrom(settings->getAmbitusBarSide());
    state->complete = settings->getAmbitusBarComplete();
    state->tools = parsePaletteTools(settings->getAmbitusPaletteTools());
    state->colors = parsePaletteColors(settings->getAmbitusPaletteColors());
    state->markerColors = parsePaletteColors(settings->getAmbitusMarkerColors(), defaultMarkerColors());
    state->favorites = parsePaletteFavorites(settings->getAmbitusPaletteFavorites());
    state->radialSlots = parseRadialSlots(settings->getAmbitusRadialSlots());

    // the event box catches the right button over the gaps of the bar too
    root = gtk_event_box_new();
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(root), false);
    state->root = root;
    state->area = area;

    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, LINE_SPACING);
    addClass(box, "amb-palette");
    addClass(box, "amb-bar");
    gtk_container_add(GTK_CONTAINER(root), box);
    state->box = box;
    g_object_set_data(G_OBJECT(box), "amb-state", state);
    screenreader::name(box, _("Tools"));

    state->grip = makeGrip(state);
    state->favsBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, BAR_GAP);
    state->options = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    state->undo = barButton("xopp-edit-undo", _("Undo"), "win.undo");
    state->redo = barButton("xopp-edit-redo", _("Redo"), "win.redo");
    state->more = barButton("xopp-all-tools", _("All tools"), nullptr);
    addClass(state->more, "amb-pal-more");
    for (GtkWidget* w: {state->grip, state->favsBox, state->options, state->undo, state->redo, state->more}) {
        g_object_ref_sink(w);  // they go out of the bar and back at each new layout
    }
    g_object_set_data_full(
            G_OBJECT(root), "amb-palette", state, +[](gpointer p) {
                auto* st = static_cast<PaletteState*>(p);
                for (guint id: {st->pollId, st->layoutId, st->optionsId}) {
                    if (id) {
                        g_source_remove(id);
                    }
                }
                dropAtoms(st);
                for (GtkWidget* w: {st->grip, st->favsBox, st->options, st->undo, st->redo, st->more}) {
                    g_object_unref(w);
                }
                delete st;
            });
    g_signal_connect(box, "hierarchy-changed", G_CALLBACK(+[](GtkWidget* w, GtkWidget*, gpointer) {
                         followTool(w);
                         if (auto* st = static_cast<PaletteState*>(g_object_get_data(G_OBJECT(w), "amb-state"))) {
                             toolStateChanged(st);
                         }
                     }),
                     nullptr);

    state->panel = buildPanel(state);
    gtk_popover_set_position(GTK_POPOVER(state->panel), awayFromEdge(state->side));
    g_signal_connect(state->more, "toggled", G_CALLBACK(+[](GtkToggleButton* b, PaletteState* st) {
                         if (gtk_toggle_button_get_active(b)) {
                             gtk_popover_popup(GTK_POPOVER(st->panel));
                         } else {
                             gtk_popover_popdown(GTK_POPOVER(st->panel));
                         }
                     }),
                     state);
    gtk_widget_add_events(root, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(root, "button-press-event",
                     G_CALLBACK(+[](GtkWidget*, GdkEventButton* ev, PaletteState* st) -> gboolean {
                         if (ev->button != GDK_BUTTON_SECONDARY) {
                             return FALSE;
                         }
                         gtk_popover_popup(GTK_POPOVER(st->panel));
                         return TRUE;
                     }),
                     state);

    fillOptions(state);
    rebuildFavorites(state);
    updatePanel(state);
    placeAt(state, root, state->side, BAR_EDGE);

    gtk_widget_show_all(root);
    gtk_widget_set_no_show_all(root, true);
    gtk_widget_hide(root);

    state->ghost = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    addClass(state->ghost, "amb-bar-ghost");
    gtk_widget_set_no_show_all(state->ghost, true);
    gtk_overlay_add_overlay(overlay, state->ghost);
    gtk_overlay_set_overlay_pass_through(overlay, state->ghost, true);
    gtk_overlay_add_overlay(overlay, root);

    g_signal_connect_object(area, "size-allocate", G_CALLBACK(+[](GtkWidget*, GdkRectangle*, GtkWidget* box) {
                                fitBar(static_cast<PaletteState*>(g_object_get_data(G_OBJECT(box), "amb-state")));
                            }),
                            box, G_CONNECT_AFTER);
}

namespace {
/// How the bar sits while it comes back and fades: opaque and in its place, or not yet
void drawReveal(PaletteState* st, double level) {
    const double e = motion::easeOut(level);
    gtk_widget_set_opacity(st->root, e);
    placeAt(st, st->root, st->side, BAR_EDGE - static_cast<int>(std::lround(REVEAL_DROP * (1 - e))));
}

void drawResting(PaletteState* st) {
    gtk_widget_set_opacity(st->root, 1);
    placeAt(st, st->root, st->side, BAR_EDGE);
}

bool popoverOpen(PaletteState* st) {
    return gtk_widget_get_visible(st->panel) ||
           std::any_of(st->popovers.begin(), st->popovers.end(),
                       [](auto const& p) { return gtk_widget_get_visible(p.second); });
}

/// Where the pointer is, in the coordinates of `w`; false when it is not known
bool pointerIn(GtkWidget* w, int& x, int& y, bool& pressed) {
    GdkWindow* win = gtk_widget_get_window(w);
    GdkSeat* seat = gdk_display_get_default_seat(gtk_widget_get_display(w));
    if (!win || !seat) {
        return false;
    }
    GdkModifierType mask{};
    gdk_window_get_device_position(win, gdk_seat_get_pointer(seat), &x, &y, &mask);
    if (!gtk_widget_get_has_window(w)) {
        GtkAllocation a;
        gtk_widget_get_allocation(w, &a);
        x -= a.x;
        y -= a.y;
    }
    pressed = mask & (GDK_BUTTON1_MASK | GDK_BUTTON2_MASK | GDK_BUTTON3_MASK);
    return true;
}

/// The pointer is on the strip, on the bar, or something opened from the bar is on screen
bool revealHot(PaletteState* st) {
    bool pressed = false;
    int x = 0, y = 0;
    const bool known = pointerIn(st->area, x, y, pressed);
    st->pressed = pressed;
    if (st->dragging) {
        return true;
    }
    if (!known) {
        return false;
    }
    const int w = gtk_widget_get_allocated_width(st->area);
    const int h = gtk_widget_get_allocated_height(st->area);
    if (x >= 0 && x < w && y >= 0 && y < h) {
        const int fromEdge = st->side == BarSide::TOP    ? y :
                             st->side == BarSide::BOTTOM ? h - 1 - y :
                             st->side == BarSide::LEFT   ? x :
                                                           w - 1 - x;
        if (fromEdge < FocusReveal::ZONE) {
            return true;
        }
    }
    if (!gtk_widget_get_visible(st->root)) {
        return false;
    }
    if (popoverOpen(st)) {
        return true;
    }
    int rx = 0, ry = 0;
    if (!gtk_widget_translate_coordinates(st->root, st->area, 0, 0, &rx, &ry)) {
        return false;
    }
    return x >= rx && x < rx + gtk_widget_get_allocated_width(st->root) && y >= ry &&
           y < ry + gtk_widget_get_allocated_height(st->root);
}

void revealStep(PaletteState* st, gint64 now);

gboolean revealTick(GtkWidget*, GdkFrameClock* clock, gpointer data) {
    auto* st = static_cast<PaletteState*>(data);
    revealStep(st, gdk_frame_clock_get_frame_time(clock));
    if (st->reveal && st->focus.animating()) {
        return G_SOURCE_CONTINUE;
    }
    st->tickId = 0;
    return G_SOURCE_REMOVE;
}

/// Looks at the pointer and moves the bar: called by the timer and, while it moves, at every frame
void revealStep(PaletteState* st, gint64 now) {
    if (!st->reveal) {
        return;
    }
    const bool wasHidden = st->focus.hidden();
    const bool animate = !motion::reducedMotion(st->root);
    const bool hot = revealHot(st);  // also looks at the buttons: before reading `pressed`
    const double level = st->focus.update(now, hot, st->pressed, animate);
    if (st->focus.hidden()) {
        if (!wasHidden) {
            gtk_widget_hide(st->root);
        }
        return;
    }
    if (!st->dragging) {
        drawReveal(st, level);
    }
    if (wasHidden) {
        gtk_widget_show(st->root);
    }
    if (st->focus.animating() && !st->tickId) {
        st->tickId = gtk_widget_add_tick_callback(st->root, revealTick, st, nullptr);
    }
}

void stopReveal(PaletteState* st) {
    st->reveal = false;
    if (st->pollId) {
        g_source_remove(st->pollId);
        st->pollId = 0;
    }
    if (st->tickId) {
        gtk_widget_remove_tick_callback(st->root, st->tickId);
        st->tickId = 0;
    }
    st->focus.reset();
    drawResting(st);
}
}  // namespace

void WritingBar::setVisible(bool visible) {
    stopReveal(state);
    followTool(state->box);  // the actions may have come after the bar
    toolStateChanged(state);
    gtk_widget_set_visible(root, visible);
}

BarSide WritingBar::side() const { return state->side; }

int WritingBar::thickness() const {
    const int lines = static_cast<int>(state->box ? std::max<size_t>(state->lines.size(), 1) : 1);
    int across = 0;
    if (state->lying()) {
        across = lines * BUTTON + (lines - 1) * LINE_SPACING;
    } else {
        GtkRequisition size;
        gtk_widget_get_preferred_size(state->box, &size, nullptr);
        across = std::max(BUTTON, size.width - 2 * (BAR_PADDING + 1));
    }
    return BAR_EDGE + across + 2 * (BAR_PADDING + 1) + 10;
}

void WritingBar::setSide(BarSide side) { moveBar(state, side); }

void WritingBar::setComplete(bool complete) { ambitus::setComplete(state, complete); }

int WritingBar::width() const {
    int natural = 0;
    gtk_widget_get_preferred_width(root, nullptr, &natural);
    return natural;
}

void WritingBar::setOnPlaced(std::function<void()> placed) { state->onPlaced = std::move(placed); }

void WritingBar::setSpan(int start, int end) {
    if (state->spanStart == start && state->spanEnd == end) {
        return;
    }
    state->spanStart = start;
    state->spanEnd = end;
    placeAt(state, root, state->side, BAR_EDGE);
}

void WritingBar::openPanel() {
    if (gtk_widget_get_visible(root) && !gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(state->more))) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(state->more), true);
    }
}

void WritingBar::setRevealOnHover() {
    if (state->reveal) {
        return;  // already so: it is applied more than once, and it must not hide the bar again
    }
    stopReveal(state);
    state->reveal = true;
    gtk_widget_hide(root);
    state->pollId = g_timeout_add(
            REVEAL_POLL_MS,
            +[](gpointer data) -> gboolean {
                revealStep(static_cast<PaletteState*>(data), g_get_monotonic_time());
                return G_SOURCE_CONTINUE;
            },
            state);
}

}  // namespace ambitus
