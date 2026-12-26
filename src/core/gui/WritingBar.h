/*
 * Ambitus
 *
 * The bar of the tools, over the page. It lies at the bottom or at the top, or stands at the left or at the right: its
 * grip moves it, and the settings of Ambitus keep where it is. It has, in order: the grip, the favourite pens, the
 * tools, the options of the tool in use (colours and thickness, sizes of the eraser, ways to select), undo, redo and
 * "All tools". When they do not fit the window they go on in another row (or column).
 *
 * Simple, it has the tools that the user pinned; complete, all of them. "All tools" (or the right button anywhere on
 * the bar) opens the panel with every tool, each with its pin, where this is chosen. Every button is bound to an
 * action of Xournal++ (select-tool, tool-color), so GTK marks the active one by itself. Touching the active tool again,
 * or the thickness, opens the options of the tool in a popover, wired to the settings and actions Xournal++ has.
 *
 * The pen and the marker have their own colours, chosen in their options; the right button on a colour takes it off.
 * The lists live only in the settings of Ambitus (never in the .xopp).
 *
 * The panel has a second tab, "Radial menu": the eight positions of the ring that opens on the right button. Each takes
 * a tool or an action; the choice lives in the settings of Ambitus too and the ring reads it every time it opens.
 *
 * With only the page on screen (the Focus) the bar is hidden: it comes back when the pointer reaches its edge, stays
 * while the pointer is there or on it, and goes away 1.5 s after the pointer leaves (FocusReveal.h has the times).
 *
 * The favourite pens (up to four) keep a tool (pen or marker), a colour and a thickness; they are saved from the
 * options of the pen and of the marker, and taken off with the right button. The keys 1-4 call them.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <gtk/gtk.h>

#include "control/ToolEnums.h"

class Control;

namespace ambitus {

/// Where the bar is
enum class BarSide { BOTTOM, TOP, LEFT, RIGHT };
/// As the settings keep it; anything else is the bottom
const char* barSideId(BarSide side);
BarSide barSideFrom(const std::string& id);
/// The side for a bar let go at (x, y), as fractions of the page area; `now` stays when no other is clearly closer
BarSide nearestSide(double x, double y, BarSide now);

/// A piece of the bar: how long it is, and the group it belongs to (there is a line between two groups)
struct BarPiece {
    int length;
    int group;
};
constexpr int BAR_GAP = 2;         ///< Between two pieces
constexpr int BAR_SEPARATOR = 11;  ///< The line between two groups, with its margins
/// The first piece of each row of the bar, when a row has `room` px
std::vector<size_t> barLines(const std::vector<BarPiece>& pieces, int room);

/// The most colours the pen (or the marker) has in the bar
constexpr size_t PALETTE_MAX_COLORS = 10;

/// The tools the bar starts with (and goes back to): pen, marker, eraser, lasso and shapes
std::vector<std::string> defaultPaletteTools();
/// The colours the bar starts with (and goes back to), as 0xRRGGBB: of the pen and of the marker
std::vector<uint32_t> defaultPaletteColors();
std::vector<uint32_t> defaultMarkerColors();

/// The saved list of tools: ids separated by commas. Unknown and repeated ids are dropped; if nothing is left (or the
/// text is empty), the default tools
std::vector<std::string> parsePaletteTools(const std::string& text);
std::string serializePaletteTools(const std::vector<std::string>& tools);

/// The saved list of colours: RRGGBB (a leading # is accepted) separated by commas. Invalid and repeated ones are
/// dropped, at most PALETTE_MAX_COLORS are kept; if nothing is left (or the text is empty), the default colours
std::vector<uint32_t> parsePaletteColors(const std::string& text,
                                         const std::vector<uint32_t>& defaults = defaultPaletteColors());
std::string serializePaletteColors(const std::vector<uint32_t>& colors);

/// The colour as "#RRGGBB" in capitals: the tip of a colour that has no name
std::string paletteColorHex(uint32_t rgb);
/// The name of a colour of the Summa (translated), else its hex: what the tip of a colour shows
std::string paletteColorName(uint32_t rgb);

/// The most favourites the palette holds
constexpr size_t PALETTE_MAX_FAVORITES = 4;

/// A pen or a marker with a colour and a thickness
struct PaletteFavorite {
    std::string tool;    ///< "pencil" or "highlighter"
    uint32_t color = 0;  ///< 0xRRGGBB
    int size = 0;        ///< The index of a ToolSize: 0 (very fine) to 4 (very thick)

    bool operator==(const PaletteFavorite& o) const { return tool == o.tool && color == o.color && size == o.size; }
};

/// The saved favourites: "tool:RRGGBB:size" separated by semicolons. Anything invalid (unknown tool, bad colour, size
/// out of range, wrong number of fields) and any repeated favourite is dropped; at most PALETTE_MAX_FAVORITES are kept.
/// There is no default: nothing left (or an empty text) means no favourites
std::vector<PaletteFavorite> parsePaletteFavorites(const std::string& text);
std::string serializePaletteFavorites(const std::vector<PaletteFavorite>& favorites);

/// Whether a colour is light enough for the icon on it to be dark (else it is white)
bool paletteColorIsLight(uint32_t rgb);

/// With at least one favourite saved, calls the favourite at `index` (0 to 3) and returns true, even when nothing sits at
/// that position (the key then does nothing). Without favourites, returns false and does nothing: the caller goes on
/// with what the key did before
bool callPaletteFavorite(Control* control, size_t index);

/// Takes the colour at `index` in the bar, for the pen or for the marker; false when there is none
bool callPaletteColor(Control* control, size_t index);

/// The positions of the radial menu
constexpr size_t RADIAL_SLOTS = 8;

enum class RadialKind {
    TOOL,    ///< Selects a tool
    SHAPES,  ///< The pen with the shape recognizer on
    ACTION,  ///< Calls an action of the window
};

/// What a position of the radial menu can hold. The ids are what the settings save: never change one
struct RadialOption {
    const char* id;
    RadialKind kind;
    ToolType tool;       ///< TOOL: the tool to select
    const char* action;  ///< ACTION: the action of the window, without "win."
    const char* icon;
    const char* name;  ///< In English: translate with _()
};

/// Every option, in the order the panel shows them
const std::vector<RadialOption>& radialOptions();
/// The option with this id, or null
const RadialOption* findRadialOption(const std::string& id);

/// The eight positions the ring starts with (and goes back to): pen, marker, eraser, lasso, undo, convert to text, send
/// to Summa and hand
std::vector<std::string> defaultRadialSlots();

/// The saved positions: eight ids separated by commas. An id that is not known gives its position the default one; text
/// that is empty, or does not have exactly eight positions, gives the default for all of them. The same option may
/// appear in more than one position
std::vector<std::string> parseRadialSlots(const std::string& text);
std::string serializeRadialSlots(const std::vector<std::string>& slots);

struct PaletteState;

class WritingBar {
public:
    /// `area` is the widget with the pages: the bar fits it, and the Focus watches its edge
    WritingBar(Control* control, GtkOverlay* overlay, GtkWidget* area);

    /// Always there, or hidden. Both end any reveal in course
    void setVisible(bool visible);
    /// The Focus: hidden until the pointer reaches the edge of the bar (see FocusReveal.h)
    void setRevealOnHover();
    /// Opens the panel with every tool, when the bar is on screen
    void openPanel();

    BarSide side() const;
    /// How far from its edge the bar goes into the page, in px
    int thickness() const;
    /// How wide it is
    int width() const;
    void setSide(BarSide side);
    void setComplete(bool complete);
    /// Called when the bar has gone to another side
    void setOnPlaced(std::function<void()> placed);
    /// The bar sits between `start` and `end` px in from the sides of its overlay (0, 0: all of it), so that it is over
    /// the pages on the left while a notebook is beside them
    void setSpan(int start, int end);

private:
    GtkWidget* root = nullptr;
    PaletteState* state = nullptr;  ///< Owned by `root`
};

}  // namespace ambitus
