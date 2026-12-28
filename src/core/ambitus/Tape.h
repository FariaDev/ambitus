/*
 * Ambitus
 *
 * The study tapes: strips laid over an answer, that a tap reveals and covers again. A tape is a stroke
 * (Stroke::isTape), so it is moved, coloured, deleted and undone as the others are. Whether it is revealed is never
 * saved.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <vector>

#include "control/ToolEnums.h"
#include "model/Point.h"
#include "util/Color.h"

class Control;
class Document;
class Layer;
class Stroke;
class XojPage;

namespace ambitus::tape {

constexpr Color DEFAULT_COLOR(0xf0, 0xc9, 0x7a);
/// The colours of the bar while the tape is in use, 0xRRGGBB: light enough for the page, and none hides less than
/// another
constexpr uint32_t COLORS[] = {0xf0c97a, 0xa9cbb7, 0xe8b0a6, 0xb4c3de};

/// A drag shorter than this (in points of the page) is a tap
constexpr double TAP_DISTANCE = 5;

/// The tape at this place of the page, the one drawn on top when there are many, or null
Stroke* at(XojPage& page, double x, double y, Layer** layer = nullptr);

/// Every tape of the visible layers of the page
std::vector<Stroke*> all(XojPage& page);

/// What pressing a tool on a covering tape does
enum class Press {
    NOTHING,  ///< The tool works as if there were no tape (selecting, for example)
    REVEAL,   ///< The tool would write over what cannot be seen: the tape is revealed instead
    REMOVE,   ///< The eraser takes the tape away, and nothing of what is under it
    TAP,      ///< Revealed if the finger or the pen leaves without moving
};
Press onCovering(ToolType tool);
/// Over a revealed one the tools write as usual: only a tap of these covers it again
bool tapCovers(ToolType tool);

/// The end of a tape dragged from `start` to `end`: nearly level (or upright) ones become exactly so
Point straightened(const Point& start, const Point& end);

/// Whether some page of the notebook has a covering tape, or any tape at all
struct Count {
    size_t covering = 0;
    size_t revealed = 0;
};
Count count(Document* doc);

/// Reveals every tape of the notebook, or covers them all when none is covering
void toggleAll(Control* control);

}  // namespace ambitus::tape
