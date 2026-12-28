#include "Flight.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "AmbitusMotion.h"

namespace ambitus {

namespace {
constexpr gint64 OPEN_US = motion::SLOW_US;
constexpr gint64 SEND_US = motion::SLOW_US + motion::BASE_US;
constexpr double LIFT = .28;         ///< the part of the sending in which the piece comes off the page
constexpr double LIFT_SCALE = 1.03;  ///< how much bigger it looks when it is off
constexpr double SHADOW = 10;
constexpr gint64 POINT_US = 2200 * 1000;
constexpr double POINT_IN = .1;    ///< the part of the pointing in which it comes
constexpr double POINT_OUT = .25;  ///< and the one in which it goes
constexpr double POINT_DIM = .24;
constexpr double POINT_MARGIN = 6;
constexpr double POINT_RADIUS = 8;

double mix(double a, double b, double t) { return a + (b - a) * t; }

FlightRect mix(const FlightRect& a, const FlightRect& b, double t) {
    return {mix(a.x, b.x, t), mix(a.y, b.y, t), mix(a.width, b.width, t), mix(a.height, b.height, t)};
}

FlightRect scaled(const FlightRect& r, double s) {
    return {r.x - r.width * (s - 1) / 2, r.y - r.height * (s - 1) / 2, r.width * s, r.height * s};
}
}  // namespace

FlightFrame openingFrame(const FlightRect& cover, const FlightRect& page, double t) {
    t = std::clamp(t, 0., 1.);
    FlightFrame f;
    f.at = mix(cover, page, motion::easeOut(t));
    // the page, which fades in by itself, shows through once the cover is most of the way there
    f.opacity = 1 - std::clamp((t - .4) / .6, 0., 1.);
    return f;
}

FlightFrame sendingFrame(const FlightRect& piece, const FlightRect& button, double t) {
    t = std::clamp(t, 0., 1.);
    FlightFrame f;
    if (t < LIFT) {
        const double e = motion::easeOut(t / LIFT);
        f.at = scaled(piece, mix(1, LIFT_SCALE, e));
        f.shadow = e;
        return f;
    }
    // it speeds up on its way out
    const double u = (t - LIFT) / (1 - LIFT);
    const double e = u * u;
    // it keeps its shape, and ends as high as the button
    const double scale = piece.height > 0 ? std::min(1., button.height / piece.height) : 1;
    const double w = piece.width * scale;
    const FlightRect end{button.x + (button.width - w) / 2, button.y, w, piece.height * scale};
    f.at = mix(scaled(piece, LIFT_SCALE), end, e);
    f.shadow = 1 - u;
    f.opacity = 1 - std::clamp((u - .55) / .45, 0., 1.);
    return f;
}

double pointingStrength(double t) {
    t = std::clamp(t, 0., 1.);
    return std::min(motion::easeOut(std::min(t / POINT_IN, 1.)), std::min((1 - t) / POINT_OUT, 1.));
}

Flight::Flight(GtkOverlay* overlay): overlay(overlay) {
    layer = gtk_drawing_area_new();
    gtk_widget_set_no_show_all(layer, true);
    g_signal_connect(layer, "draw", G_CALLBACK(onDraw), this);
    gtk_overlay_add_overlay(overlay, layer);
    gtk_overlay_set_overlay_pass_through(overlay, layer, true);
    g_object_ref(layer);
}

Flight::~Flight() {
    stop();
    g_signal_handlers_disconnect_by_data(layer, this);
    g_object_unref(layer);
}

bool Flight::allowed() const { return !motion::reducedMotion(GTK_WIDGET(overlay)); }

std::optional<FlightRect> Flight::placeOf(GtkWidget* w) const {
    int x = 0;
    int y = 0;
    if (!w || !gtk_widget_get_mapped(w) || !gtk_widget_translate_coordinates(w, GTK_WIDGET(overlay), 0, 0, &x, &y)) {
        return std::nullopt;
    }
    return FlightRect{double(x), double(y), double(gtk_widget_get_allocated_width(w)),
                      double(gtk_widget_get_allocated_height(w))};
}

cairo_surface_t* Flight::pictureOf(GtkWidget* w) {
    const int scale = gtk_widget_get_scale_factor(w);
    cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, gtk_widget_get_allocated_width(w) * scale,
                                                    gtk_widget_get_allocated_height(w) * scale);
    cairo_surface_set_device_scale(s, scale, scale);
    cairo_t* cr = cairo_create(s);
    gtk_widget_draw(w, cr);
    cairo_destroy(cr);
    return s;
}

void Flight::openCover(cairo_surface_t* cover, FlightRect at, std::function<std::optional<FlightRect>()> askPage) {
    start(cover, at, OPEN_US);
    opening = true;
    page = std::move(askPage);
}

void Flight::send(cairo_surface_t* piece, FlightRect at, FlightRect button) {
    start(piece, at, SEND_US);
    opening = false;
    to = button;
}

void Flight::point(std::function<std::optional<FlightRect>()> piece) {
    stop();
    pointing = true;
    length = POINT_US;
    page = std::move(piece);
    gtk_widget_show(layer);
    tick = gtk_widget_add_tick_callback(layer, onTick, this, nullptr);
}

void Flight::start(cairo_surface_t* newPicture, FlightRect at, gint64 lengthUs) {
    stop();
    picture = newPicture;
    from = at;
    to = at;
    length = lengthUs;
    if (!allowed()) {
        stop();
        return;
    }
    gtk_widget_show(layer);
    tick = gtk_widget_add_tick_callback(layer, onTick, this, nullptr);
}

void Flight::stop() {
    if (tick) {
        gtk_widget_remove_tick_callback(layer, tick);
        tick = 0;
    }
    if (picture) {
        cairo_surface_destroy(picture);
        picture = nullptr;
    }
    page = nullptr;
    pointing = false;
    startedAt = -1;
    t = 0;
    gtk_widget_hide(layer);
}

gboolean Flight::onTick(GtkWidget* w, GdkFrameClock* clock, gpointer data) {
    auto* self = static_cast<Flight*>(data);
    const gint64 now = gdk_frame_clock_get_frame_time(clock);
    if (self->startedAt < 0) {
        self->startedAt = now;
    }
    if ((self->opening || self->pointing) && self->page) {
        // asked at each frame: the pages may still be moving to their place
        const auto at = self->page();
        if (!at) {
            self->tick = 0;
            self->stop();
            return G_SOURCE_REMOVE;
        }
        self->to = *at;
    }
    self->t = static_cast<double>(now - self->startedAt) / static_cast<double>(self->length);
    if (self->t >= 1) {
        self->tick = 0;
        self->stop();
        return G_SOURCE_REMOVE;
    }
    gtk_widget_queue_draw(w);
    return G_SOURCE_CONTINUE;
}

FlightFrame Flight::frame() const { return opening ? openingFrame(from, to, t) : sendingFrame(from, to, t); }

void Flight::drawPointing(GtkWidget* w, cairo_t* cr) const {
    const double strength = allowed() ? pointingStrength(t) : 1;
    const FlightRect r{to.x - POINT_MARGIN, to.y - POINT_MARGIN, to.width + 2 * POINT_MARGIN,
                       to.height + 2 * POINT_MARGIN};
    const double radius = std::min({POINT_RADIUS, r.width / 2, r.height / 2});
    const auto outline = [&] {
        cairo_new_sub_path(cr);
        cairo_arc(cr, r.x + r.width - radius, r.y + radius, radius, -G_PI_2, 0);
        cairo_arc(cr, r.x + r.width - radius, r.y + r.height - radius, radius, 0, G_PI_2);
        cairo_arc(cr, r.x + radius, r.y + r.height - radius, radius, G_PI_2, G_PI);
        cairo_arc(cr, r.x + radius, r.y + radius, radius, G_PI, 3 * G_PI_2);
        cairo_close_path(cr);
    };
    cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
    cairo_rectangle(cr, 0, 0, gtk_widget_get_allocated_width(w), gtk_widget_get_allocated_height(w));
    outline();
    cairo_set_source_rgba(cr, 0, 0, 0, POINT_DIM * strength);
    cairo_fill(cr);
    outline();
    cairo_set_line_width(cr, 2);
    cairo_set_source_rgba(cr, .19, .19, .19, strength);  // the ink of the interface: the paper under it is light
    cairo_stroke(cr);
}

gboolean Flight::onDraw(GtkWidget* w, cairo_t* cr, Flight* self) {
    if (self->startedAt < 0) {
        return true;
    }
    if (self->pointing) {
        self->drawPointing(w, cr);
        return true;
    }
    if (!self->picture) {
        return true;
    }
    const FlightFrame f = self->frame();
    if (f.shadow > 0) {
        // a few wide and light frames look soft, and cost less than a blur at each frame
        for (int i = 1; i <= 4; i++) {
            const double grow = SHADOW * i / 4;
            cairo_set_source_rgba(cr, 0, 0, 0, .05 * f.shadow * f.opacity);
            cairo_rectangle(cr, f.at.x - grow / 2, f.at.y - grow / 4, f.at.width + grow, f.at.height + grow);
            cairo_fill(cr);
        }
    }
    double sx = 1;
    double sy = 1;
    cairo_surface_get_device_scale(self->picture, &sx, &sy);
    const double width = cairo_image_surface_get_width(self->picture) / sx;
    const double height = cairo_image_surface_get_height(self->picture) / sy;
    if (width > 0 && height > 0 && f.at.width > 0 && f.at.height > 0) {
        cairo_translate(cr, f.at.x, f.at.y);
        cairo_scale(cr, f.at.width / width, f.at.height / height);
        cairo_set_source_surface(cr, self->picture, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
        cairo_paint_with_alpha(cr, f.opacity);
    }
    return true;
}

}  // namespace ambitus
