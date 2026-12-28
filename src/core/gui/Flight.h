/*
 * Ambitus
 *
 * A picture that goes from one place of the window to another, over everything and out of the way: the layer takes no
 * events, so writing goes on under it. Two pieces use it: the cover that grows into the page when a notebook opens,
 * and the part sent to Summa, which comes off the page and goes to the button "Check".
 *
 * Nothing flies while the system asks for less movement (gtk-enable-animations).
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <functional>
#include <optional>

#include <gtk/gtk.h>

namespace ambitus {

/// Where something is, in the coordinates of the window overlay
struct FlightRect {
    double x = 0, y = 0, width = 0, height = 0;
};

/// How the picture looks at one moment
struct FlightFrame {
    FlightRect at;
    double opacity = 1;
    double shadow = 0;  ///< under the piece that came off
};

/// `t` from 0 to 1
FlightFrame openingFrame(const FlightRect& cover, const FlightRect& page, double t);
FlightFrame sendingFrame(const FlightRect& piece, const FlightRect& button, double t);
/// How much of the pointing is there: it comes fast, stays and goes
double pointingStrength(double t);

class Flight {
public:
    explicit Flight(GtkOverlay* overlay);
    ~Flight();
    Flight(const Flight&) = delete;
    Flight& operator=(const Flight&) = delete;

    /// Whether the system lets things move
    bool allowed() const;
    /// Where the widget is, in the coordinates of the overlay; nothing when it is not in the window
    std::optional<FlightRect> placeOf(GtkWidget* w) const;
    /// The widget as it is drawn now, with the pixels of the screen; the caller owns the surface
    static cairo_surface_t* pictureOf(GtkWidget* w);

    /// The cover (its picture, taken over) grows into the page. `page` is asked for once the page is laid out
    void openCover(cairo_surface_t* picture, FlightRect cover, std::function<std::optional<FlightRect>()> page);
    /// The piece (its picture, taken over) comes off the page and goes to the button
    void send(cairo_surface_t* picture, FlightRect piece, FlightRect button);

    /// The rest of the window goes a little darker for a moment, around the piece. `piece` is asked for at each frame,
    /// so it follows the page. Without movement it comes and goes at once.
    void point(std::function<std::optional<FlightRect>()> piece);

private:
    void start(cairo_surface_t* picture, FlightRect from, gint64 length);
    void stop();
    FlightFrame frame() const;

    void drawPointing(GtkWidget* w, cairo_t* cr) const;
    static gboolean onDraw(GtkWidget* w, cairo_t* cr, Flight* self);
    static gboolean onTick(GtkWidget* w, GdkFrameClock* clock, gpointer data);

    GtkOverlay* overlay;
    GtkWidget* layer = nullptr;
    cairo_surface_t* picture = nullptr;
    guint tick = 0;
    gint64 startedAt = -1;
    gint64 length = 0;
    double t = 0;
    bool opening = false;
    bool pointing = false;
    FlightRect from;
    FlightRect to;
    std::function<std::optional<FlightRect>()> page;
};

}  // namespace ambitus
