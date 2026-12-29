#include "RadialMenu.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "control/Control.h"
#include "control/ToolEnums.h"
#include "control/ToolHandler.h"
#include "control/settings/ButtonConfig.h"
#include "control/settings/Settings.h"
#include "gui/AmbitusMotion.h"
#include "gui/PageMenu.h"
#include "gui/XournalView.h"
#include "gui/inputdevices/InputContext.h"
#include "util/GVariantTemplate.h"
#include "util/i18n.h"

namespace ambitus {

namespace {
GdkRGBA lookup(GtkWidget* w, const char* name, const char* fallback) {
    GdkRGBA c;
    if (!gtk_style_context_lookup_color(gtk_widget_get_style_context(w), name, &c)) {
        gdk_rgba_parse(&c, fallback);
    }
    return c;
}

void circle(cairo_t* cr, double x, double y, double r) {
    cairo_new_sub_path(cr);
    cairo_arc(cr, x, y, r, 0, 2 * M_PI);
}

/// Draws the icon as a mask in the current source colour, so it follows light, dark and the accent
void drawIcon(cairo_t* cr, GtkWidget* w, const char* name, double x, double y, int size) {
    int scale = gtk_widget_get_scale_factor(w);
    GtkIconInfo* info = gtk_icon_theme_lookup_icon_for_scale(gtk_icon_theme_get_default(), name, size, scale,
                                                             GTK_ICON_LOOKUP_FORCE_SIZE);
    if (!info) {
        return;
    }
    GdkPixbuf* pb = gtk_icon_info_load_icon(info, nullptr);
    g_object_unref(info);
    if (!pb) {
        return;
    }
    cairo_surface_t* s = gdk_cairo_surface_create_from_pixbuf(pb, scale, nullptr);
    cairo_mask_surface(cr, s, x - size / 2.0, y - size / 2.0);
    cairo_surface_destroy(s);
    g_object_unref(pb);
}

constexpr double COLOR_STEP = 17 * M_PI / 180;  ///< from one colour of the arc to the next

/// A slice of a ring centred at (x, y)
void slice(cairo_t* cr, double x, double y, double inner, double outer, double from, double to) {
    cairo_new_sub_path(cr);
    cairo_arc(cr, x, y, outer, from, to);
    cairo_arc_negative(cr, x, y, inner, to, from);
    cairo_close_path(cr);
}
}  // namespace

int RadialMenu::itemAt(double dx, double dy, size_t count) {
    double d = std::hypot(dx, dy);
    if (count == 0 || d < HOLE / 2 || d > SIZE / 2) {
        return -1;
    }
    // item 0 is at the top, the others follow clockwise
    double a = std::atan2(dy, dx) + M_PI / 2;
    double step = 2 * M_PI / static_cast<double>(count);
    int i = static_cast<int>(std::floor(a / step + 0.5));
    return ((i % static_cast<int>(count)) + static_cast<int>(count)) % static_cast<int>(count);
}

int RadialMenu::colorAt(double dx, double dy, int item, size_t count, size_t colors) {
    const double d = std::hypot(dx, dy);
    if (item < 0 || count == 0 || colors == 0 || d <= SIZE / 2 || d > ARC + ARC_WIDTH / 2 + 6) {
        return -1;
    }
    double a = std::atan2(dy, dx) + M_PI / 2 - item * 2 * M_PI / static_cast<double>(count);
    a = std::remainder(a, 2 * M_PI);  // from the middle of the arc
    const int i = static_cast<int>(std::floor(a / COLOR_STEP + static_cast<double>(colors) / 2));
    return i >= 0 && i < static_cast<int>(colors) ? i : -1;
}

RadialMenu::RadialMenu(Control* control, XournalView* xournal, GtkOverlay* overlay):
        control(control), xournal(xournal), overlay(overlay) {
    layer = gtk_drawing_area_new();
    gtk_widget_add_events(
            layer, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK | GDK_KEY_PRESS_MASK);
    gtk_widget_set_can_focus(layer, true);
    g_signal_connect(layer, "draw", G_CALLBACK(onDraw), this);
    g_signal_connect(layer, "button-press-event", G_CALLBACK(onButton), this);
    g_signal_connect(layer, "button-release-event", G_CALLBACK(onButton), this);
    g_signal_connect(layer, "motion-notify-event", G_CALLBACK(onMotion), this);
    g_signal_connect(layer, "key-press-event", G_CALLBACK(onKey), this);
    gtk_widget_set_no_show_all(layer, true);
    gtk_overlay_add_overlay(overlay, layer);

    InputContext::ambitusPreHandler = [this](const InputEvent& e) { return onPagesEvent(e); };
}

RadialMenu::~RadialMenu() {
    stopWatching();
    stopAnimation();
    InputContext::ambitusPreHandler = nullptr;
}

bool RadialMenu::onPagesEvent(const InputEvent& e) {
    // overlay coordinates of the event (InputEvent::absolute is in the coordinates of the pages widget)
    auto toOverlay = [this](const InputEvent& e, double& x, double& y) {
        int ox = 0, oy = 0;
        gtk_widget_translate_coordinates(xournal->getWidget(), GTK_WIDGET(overlay), 0, 0, &ox, &oy);
        x = e.absolute.x + ox;
        y = e.absolute.y + oy;
    };

    if (held) {
        double x, y;
        toOverlay(e, x, y);
        if (e.type == MOTION_EVENT) {
            hover(x, y);
            if (std::hypot(x - cx, y - cy) > HOLE / 2) {
                moved = true;
            }
        } else if (e.type == BUTTON_RELEASE_EVENT) {
            held = false;
            hover(x, y);
            if (hovered >= 0) {
                activate(hovered);  // press, move, release
            } else if (moved) {
                close();  // released in the hole after moving around, or outside: nothing chosen
            }
            // a click without moving leaves the ring open for a second click
        }
        return true;
    }

    if (e.type != BUTTON_PRESS_EVENT || e.button != 3) {
        return false;
    }
    Button b;
    if (e.deviceClass == INPUT_DEVICE_MOUSE) {
        b = BUTTON_MOUSE_RIGHT;
    } else if (e.deviceClass == INPUT_DEVICE_PEN) {
        b = BUTTON_STYLUS_TWO;
    } else {
        return false;
    }
    ButtonConfig* cfg = control->getSettings()->getButtonConfig(b);
    if (!cfg || cfg->getAction() != TOOL_NONE) {
        return false;  // the button has a tool of its own
    }
    openedBy = e;
    double x, y;
    toOverlay(e, x, y);
    openAt(x, y);
    held = true;
    moved = false;
    return true;
}

void RadialMenu::openAt(double x, double y) {
    // keep the ring inside the window
    double w = gtk_widget_get_allocated_width(GTK_WIDGET(overlay));
    double h = gtk_widget_get_allocated_height(GTK_WIDGET(overlay));
    double r = ARC + ARC_WIDTH / 2 + 4;
    cx = std::clamp(x, r, std::max(r, w - r));
    cy = std::clamp(y, r, std::max(r, h - r));
    loadItems();
    open = true;
    hovered = -1;
    hoveredColor = -1;
    arc.clear();
    gtk_widget_show(layer);
    gtk_widget_grab_focus(layer);
    watchOutside();
    // an entrance that comes while the ring is still fading out starts from the opacity it has then
    animateTo(1, motion::BASE_US, true);
    gtk_widget_queue_draw(layer);
}

void RadialMenu::close() {
    stopWatching();
    bool wasOpen = open;
    open = false;
    held = false;
    // the focus goes back at once; only the drawing of the ring waits for the fade
    gtk_widget_grab_focus(xournal->getWidget());
    if (!gtk_widget_get_visible(layer)) {
        return;
    }
    if (wasOpen && !motion::reducedMotion(layer)) {
        animateTo(0, motion::FAST_US, false);
    } else if (wasOpen) {
        hideLayer();
    }
}

void RadialMenu::watchOutside() {
    if (outsideHook) {
        return;
    }
    // the ring only gets the clicks over the pages: one on the title bar or on the pages column closes it too, and
    // still does what it was meant to do
    outsideHook = g_signal_add_emission_hook(
            g_signal_lookup("button-press-event", GTK_TYPE_WIDGET), 0,
            +[](GSignalInvocationHint*, guint, const GValue* params, gpointer d) -> gboolean {
                auto* self = static_cast<RadialMenu*>(d);
                auto* e = static_cast<GdkEvent*>(g_value_get_boxed(params + 1));
                GtkWidget* target = e ? gtk_get_event_widget(e) : nullptr;
                if (!target || target == self->layer || target == self->xournal->getWidget()) {
                    return true;
                }
                self->outsideHook = 0;  // goes away with the return
                if (self->open) {
                    self->close();
                }
                return false;
            },
            this, nullptr);
}

void RadialMenu::stopWatching() {
    if (outsideHook) {
        g_signal_remove_emission_hook(g_signal_lookup("button-press-event", GTK_TYPE_WIDGET), outsideHook);
        outsideHook = 0;
    }
}

void RadialMenu::hideLayer() {
    stopAnimation();
    opacity = 0;
    hovered = -1;
    gtk_widget_hide(layer);
}

void RadialMenu::stopAnimation() {
    if (tick) {
        gtk_widget_remove_tick_callback(layer, tick);
        tick = 0;
    }
}

void RadialMenu::animateTo(double to, gint64 lenUs, bool grow) {
    stopAnimation();
    if (motion::reducedMotion(layer)) {
        opacity = to;
        zoom = 1;
        return;
    }
    animFrom = opacity;
    animTo = to;
    animLen = lenUs;
    animGrow = grow;
    animStart = -1;
    zoom = grow ? motion::ZOOM_IN : 1;
    tick = gtk_widget_add_tick_callback(
            layer,
            +[](GtkWidget* w, GdkFrameClock* clock, gpointer data) -> gboolean {
                auto* self = static_cast<RadialMenu*>(data);
                gint64 now = gdk_frame_clock_get_frame_time(clock);
                if (self->animStart < 0) {
                    self->animStart = now;
                }
                double t = std::clamp(static_cast<double>(now - self->animStart) / static_cast<double>(self->animLen),
                                      0., 1.);
                double e = motion::easeOut(t);
                self->opacity = self->animFrom + (self->animTo - self->animFrom) * e;
                self->zoom = self->animGrow ? motion::ZOOM_IN + (1 - motion::ZOOM_IN) * e : 1;
                gtk_widget_queue_draw(w);
                if (t < 1) {
                    return G_SOURCE_CONTINUE;
                }
                self->tick = 0;
                if (self->animTo == 0) {
                    self->hideLayer();
                }
                return G_SOURCE_REMOVE;
            },
            this, nullptr);
}

bool RadialMenu::relayToPage(GdkEvent* e) {
    // The ring that is fading out takes no events. Its window cannot be left out of the pointer's way while it is on
    // screen (GDK keeps the pointer in it), so what reaches it goes on to the pages, as if the ring were not there.
    GdkWindow* win = gtk_widget_get_window(xournal->getWidget());
    if (!win || !gtk_widget_get_visible(layer)) {
        return false;
    }
    gdouble rootX = 0, rootY = 0;
    int ox = 0, oy = 0;
    if (!gdk_event_get_root_coords(e, &rootX, &rootY)) {
        return false;
    }
    gdk_window_get_origin(win, &ox, &oy);
    GdkEvent* copy = gdk_event_copy(e);
    g_object_unref(copy->any.window);
    copy->any.window = GDK_WINDOW(g_object_ref(win));
    if (copy->type == GDK_MOTION_NOTIFY) {
        copy->motion.x = rootX - ox;
        copy->motion.y = rootY - oy;
    } else {
        copy->button.x = rootX - ox;
        copy->button.y = rootY - oy;
    }
    gtk_widget_event(xournal->getWidget(), copy);
    gdk_event_free(copy);
    return true;
}

std::vector<uint32_t> RadialMenu::colorsOf(int index) const {
    if (index < 0 || static_cast<size_t>(index) >= items.size()) {
        return {};
    }
    const RadialOption* o = items[static_cast<size_t>(index)].option;
    Settings* settings = control->getSettings();
    std::vector<uint32_t> colors;
    if (o->kind == RadialKind::SHAPES || (o->kind == RadialKind::TOOL && o->tool == TOOL_PEN)) {
        colors = parsePaletteColors(settings->getAmbitusPaletteColors());
    } else if (o->kind == RadialKind::TOOL && o->tool == TOOL_HIGHLIGHTER) {
        colors = parsePaletteColors(settings->getAmbitusMarkerColors(), defaultMarkerColors());
    }
    colors.resize(std::min(colors.size(), MAX_COLORS));
    return colors;
}

void RadialMenu::hover(double x, double y) {
    const int c = colorAt(x - cx, y - cy, hovered, items.size(), arc.size());
    const int i = c >= 0 ? hovered : itemAt(x - cx, y - cy, items.size());
    if (i != hovered || c != hoveredColor) {
        if (i != hovered) {
            arc = colorsOf(i);
        }
        hovered = i;
        hoveredColor = c;
        gtk_widget_queue_draw(layer);
    }
}

void RadialMenu::openPageMenu() {
    close();
    if (pageMenu) {
        pageMenu->open(openedBy);
    }
}

void RadialMenu::loadItems() {
    items.clear();
    for (auto const& id: parseRadialSlots(control->getSettings()->getAmbitusRadialSlots())) {
        if (const RadialOption* o = findRadialOption(id)) {
            items.push_back({o, _(o->name)});
        }
    }
}

bool RadialMenu::isActive(size_t index) const {
    ToolHandler* th = control->getToolHandler();
    ToolType type = th->getToolType();
    bool shapes = type == TOOL_PEN && th->getDrawingType() == DRAWING_TYPE_SHAPE_RECOGNIZER;
    const RadialOption* o = items[index].option;
    switch (o->kind) {
        case RadialKind::TOOL:
            return o->tool == type && !shapes;
        case RadialKind::SHAPES:
            return shapes;
        default:
            return false;
    }
}

bool RadialMenu::isEnabled(size_t index) const {
    const RadialOption* o = items[index].option;
    if (o->kind != RadialKind::ACTION) {
        return true;
    }
    auto* win = G_ACTION_GROUP(gtk_widget_get_toplevel(GTK_WIDGET(overlay)));
    return g_action_group_has_action(win, o->action) && g_action_group_get_action_enabled(win, o->action);
}

void RadialMenu::activate(int index) {
    if (index < 0 || static_cast<size_t>(index) >= items.size() || !isEnabled(static_cast<size_t>(index))) {
        return;  // a disabled action does nothing, and the ring stays open
    }
    const bool colored = hoveredColor >= 0 && static_cast<size_t>(hoveredColor) < arc.size();
    const uint32_t rgb = colored ? arc[static_cast<size_t>(hoveredColor)] : 0;
    close();
    auto* win = G_ACTION_GROUP(gtk_widget_get_toplevel(GTK_WIDGET(overlay)));
    auto tool = [win](ToolType t) { g_action_group_activate_action(win, "select-tool", makeGVariant(t)); };
    bool shapes = control->getToolHandler()->getDrawingType() == DRAWING_TYPE_SHAPE_RECOGNIZER;
    const RadialOption* o = items[static_cast<size_t>(index)].option;
    switch (o->kind) {
        case RadialKind::TOOL:
            tool(o->tool);
            if (o->tool == TOOL_PEN && shapes) {
                g_action_group_change_action_state(win, "tool-draw-shape-recognizer", g_variant_new_boolean(false));
            }
            break;
        case RadialKind::SHAPES:
            tool(TOOL_PEN);
            g_action_group_change_action_state(win, "tool-draw-shape-recognizer", g_variant_new_boolean(true));
            break;
        case RadialKind::ACTION:
            g_action_group_activate_action(win, o->action, nullptr);
            break;
    }
    if (colored) {
        g_action_group_activate_action(win, "tool-color",
                                       makeGVariant(Color(static_cast<uint8_t>(rgb >> 16),
                                                          static_cast<uint8_t>(rgb >> 8), static_cast<uint8_t>(rgb))));
    }
}

gboolean RadialMenu::onDraw(GtkWidget* w, cairo_t* cr, RadialMenu* self) {
    if (!self->open && self->opacity <= 0) {
        return false;
    }
    bool dark = gtk_style_context_has_class(gtk_widget_get_style_context(gtk_widget_get_toplevel(w)), "darkMode");
    GdkRGBA bg = lookup(w, dark ? "amb_dk_raised" : "amb_bg", "#ffffff");
    GdkRGBA layer = lookup(w, dark ? "amb_dk_layer" : "amb_layer", "#f4f4f4");
    GdkRGBA selected = lookup(w, dark ? "amb_dk_active" : "amb_selected", "#dfdfdf");
    GdkRGBA border = lookup(w, dark ? "amb_dk_border_strong" : "amb_border_strong", "#808080");
    GdkRGBA text = lookup(w, dark ? "amb_dk_text" : "amb_text", "#161616");
    GdkRGBA text2 = lookup(w, dark ? "amb_dk_text2" : "amb_text2", "#525252");
    GdkRGBA accent = lookup(w, dark ? "amb_dk_accent" : "amb_accent", "#303030");
    GdkRGBA onAccent = lookup(w, dark ? "amb_dk_on_accent" : "amb_on_accent", "#ffffff");

    double cx = self->cx, cy = self->cy;
    double R = SIZE / 2;

    // the whole ring goes to a group: it is painted with the opacity of the animation, and grown around its centre
    bool animated = self->opacity < 1 || self->zoom != 1;
    if (animated) {
        cairo_push_group(cr);
        cairo_save(cr);
        cairo_translate(cr, cx, cy);
        cairo_scale(cr, self->zoom, self->zoom);
        cairo_translate(cr, -cx, -cy);
    }

    // soft shadow, then the ring with a hairline
    for (int i = 6; i >= 1; i--) {
        cairo_set_source_rgba(cr, 0, 0, 0, 0.025);
        circle(cr, cx, cy + 3, R + i);
        cairo_fill(cr);
    }
    gdk_cairo_set_source_rgba(cr, &bg);
    circle(cr, cx, cy, R);
    cairo_fill_preserve(cr);
    gdk_cairo_set_source_rgba(cr, &border);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);

    // the hole: the name of the item under the pointer, small and centred, or else the icon of the tool in use
    gdk_cairo_set_source_rgba(cr, &layer);
    circle(cr, cx, cy, HOLE / 2);
    cairo_fill_preserve(cr);
    gdk_cairo_set_source_rgba(cr, &border);
    cairo_stroke(cr);
    if (self->hovered >= 0 && static_cast<size_t>(self->hovered) < self->items.size()) {
        PangoLayout* l =
                gtk_widget_create_pango_layout(w, self->items[static_cast<size_t>(self->hovered)].label.c_str());
        PangoFontDescription* fd = pango_font_description_new();
        pango_font_description_set_size(fd, static_cast<gint>(8.5 * PANGO_SCALE));
        pango_layout_set_font_description(l, fd);
        pango_font_description_free(fd);
        pango_layout_set_width(l, static_cast<int>(HOLE - 14) * PANGO_SCALE);
        pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
        pango_layout_set_alignment(l, PANGO_ALIGN_CENTER);
        int lw, lh;
        pango_layout_get_pixel_size(l, &lw, &lh);
        gdk_cairo_set_source_rgba(cr, &text);
        cairo_move_to(cr, cx - (HOLE - 14) / 2.0, cy - lh / 2.0);
        pango_cairo_show_layout(cr, l);
        g_object_unref(l);
    } else {
        // with no item under the pointer, the hole shows the tool in use; it opens the menu of the page
        for (size_t i = 0; i < self->items.size(); i++) {
            if (self->isActive(i)) {
                gdk_cairo_set_source_rgba(cr, &text2);
                drawIcon(cr, w, self->items[i].option->icon, cx, cy, 20);
                break;
            }
        }
    }

    size_t n = self->items.size();
    for (size_t i = 0; i < n; i++) {
        double a = -M_PI / 2 + static_cast<double>(i) * 2 * M_PI / static_cast<double>(n);
        double x = cx + std::cos(a) * RADIUS, y = cy + std::sin(a) * RADIUS;
        bool enabled = self->isEnabled(i);
        bool on = self->isActive(i);
        bool hov = static_cast<int>(i) == self->hovered && enabled;
        if (on || hov) {
            // the slice of the position, with a gap of 3 px around it
            const double half = M_PI / static_cast<double>(n);
            gdk_cairo_set_source_rgba(cr, hov ? &accent : &selected);
            slice(cr, cx, cy, HOLE / 2 + 3, R - 3, a - half + .025, a + half - .025);
            cairo_fill(cr);
        }
        GdkRGBA ink = hov ? onAccent : (on ? text : text2);
        if (!enabled) {
            ink.alpha *= 0.35;  // an action that cannot be called now
        }
        gdk_cairo_set_source_rgba(cr, &ink);
        drawIcon(cr, w, self->items[i].option->icon, x, y, 20);
    }

    // the colours of the pen or of the marker, outside the ring
    if (self->hovered >= 0 && !self->arc.empty()) {
        const double colors = static_cast<double>(self->arc.size());
        const double middle = -M_PI / 2 + self->hovered * 2 * M_PI / static_cast<double>(n);
        const double half = (colors * COLOR_STEP) / 2;
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        // a thick arc with round ends: first the outline, then the inside
        for (auto const& [color, width]: {std::pair{&border, ARC_WIDTH}, std::pair{&bg, ARC_WIDTH - 2}}) {
            gdk_cairo_set_source_rgba(cr, color);
            cairo_set_line_width(cr, width);
            cairo_new_sub_path(cr);
            cairo_arc(cr, cx, cy, ARC, middle - half + COLOR_STEP / 2, middle + half - COLOR_STEP / 2);
            cairo_stroke(cr);
        }
        for (size_t c = 0; c < self->arc.size(); c++) {
            const double a = middle - half + (static_cast<double>(c) + .5) * COLOR_STEP;
            const double x = cx + std::cos(a) * ARC;
            const double y = cy + std::sin(a) * ARC;
            const uint32_t rgb = self->arc[c];
            cairo_set_source_rgb(cr, ((rgb >> 16) & 0xff) / 255., ((rgb >> 8) & 0xff) / 255., (rgb & 0xff) / 255.);
            circle(cr, x, y, 10);
            cairo_fill(cr);
            cairo_set_line_width(cr, static_cast<int>(c) == self->hoveredColor ? 2 : 1);
            GdkRGBA line = static_cast<int>(c) == self->hoveredColor ? text : border;
            gdk_cairo_set_source_rgba(cr, &line);
            circle(cr, x, y, static_cast<int>(c) == self->hoveredColor ? 14 : 10);
            cairo_stroke(cr);
        }
    }
    if (animated) {
        cairo_restore(cr);
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, std::clamp(self->opacity, 0., 1.));
    }
    return true;
}

gboolean RadialMenu::onButton(GtkWidget*, GdkEventButton* e, RadialMenu* self) {
    if (!self->open) {
        // only a press that began during the fade goes on, with its release: the release of the click that closed
        // the ring is not for the page
        if (e->type != GDK_BUTTON_RELEASE) {
            self->relaying = true;
        } else if (!std::exchange(self->relaying, false)) {
            return true;
        }
        return self->relayToPage(reinterpret_cast<GdkEvent*>(e));
    }
    self->hover(e->x, e->y);
    if (e->type == GDK_BUTTON_PRESS) {
        if (self->hovered < 0 && std::hypot(e->x - self->cx, e->y - self->cy) > SIZE / 2) {
            self->close();  // a click outside
        }
        return true;
    }
    if (e->type == GDK_BUTTON_RELEASE && self->hovered >= 0) {
        self->activate(self->hovered);
    } else if (e->type == GDK_BUTTON_RELEASE && std::hypot(e->x - self->cx, e->y - self->cy) < HOLE / 2) {
        self->openPageMenu();
    }
    return true;
}

gboolean RadialMenu::onMotion(GtkWidget*, GdkEventMotion* e, RadialMenu* self) {
    if (!self->open) {
        return self->relayToPage(reinterpret_cast<GdkEvent*>(e));
    }
    self->hover(e->x, e->y);
    return true;
}

gboolean RadialMenu::onKey(GtkWidget*, GdkEventKey* e, RadialMenu* self) {
    if (e->keyval == GDK_KEY_Escape) {
        self->close();
        return true;
    }
    return false;
}

}  // namespace ambitus
