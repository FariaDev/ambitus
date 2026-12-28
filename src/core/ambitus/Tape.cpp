/*
 * Ambitus
 *
 * @license GNU GPLv2 or later
 */

#include "Tape.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <shared_mutex>

#include "control/Control.h"
#include "gui/MainWindow.h"
#include "gui/PageView.h"
#include "gui/XournalView.h"
#include "model/Document.h"
#include "model/Layer.h"
#include "model/Stroke.h"
#include "model/XojPage.h"

namespace ambitus::tape {

namespace {
/// Within this angle of level or upright, that is what was meant
constexpr double STRAIGHTEN = 0.18;  // about 10 degrees

/// How far the place is from the line in the middle of the strip, or a distance outside of it past its ends
bool covers(const Stroke& s, double x, double y) {
    if (s.getPointCount() < 2) {
        return false;
    }
    const Point a = s.getPointVector().front();
    const Point b = s.getPointVector().back();
    const double length = std::hypot(b.x - a.x, b.y - a.y);
    if (length == 0) {
        return false;
    }
    const double along = ((x - a.x) * (b.x - a.x) + (y - a.y) * (b.y - a.y)) / length;
    const double across = ((x - a.x) * (b.y - a.y) - (y - a.y) * (b.x - a.x)) / length;
    return along >= 0 && along <= length && std::abs(across) <= s.getWidth() / 2;
}

template <typename F>
void forEach(XojPage& page, F f) {
    for (Layer* l: page.getLayers()) {
        if (!l->isVisible()) {
            continue;
        }
        for (auto const& e: l->getElements()) {
            if (e->getType() == ELEMENT_STROKE) {
                if (auto* s = static_cast<Stroke*>(e.get()); s->isTape()) {
                    f(l, s);
                }
            }
        }
    }
}
}  // namespace

Stroke* at(XojPage& page, double x, double y, Layer** layer) {
    Stroke* found = nullptr;
    forEach(page, [&](Layer* l, Stroke* s) {
        if (covers(*s, x, y)) {
            found = s;
            if (layer) {
                *layer = l;
            }
        }
    });
    return found;
}

std::vector<Stroke*> all(XojPage& page) {
    std::vector<Stroke*> tapes;
    forEach(page, [&](Layer*, Stroke* s) { tapes.push_back(s); });
    return tapes;
}

Press onCovering(ToolType tool) {
    switch (tool) {
        case TOOL_PEN:
        case TOOL_HIGHLIGHTER:
        case TOOL_TEXT:
        case TOOL_LATEX:
        case TOOL_IMAGE:
            return Press::REVEAL;
        case TOOL_ERASER:
            return Press::REMOVE;
        case TOOL_HAND:
        case TOOL_TAPE:
            return Press::TAP;
        default:
            return Press::NOTHING;
    }
}

bool tapCovers(ToolType tool) { return tool == TOOL_HAND || tool == TOOL_TAPE; }

Point straightened(const Point& start, const Point& end) {
    const double dx = end.x - start.x;
    const double dy = end.y - start.y;
    Point out(end.x, end.y);
    if (std::abs(dy) <= STRAIGHTEN * std::abs(dx)) {
        out.y = start.y;
    } else if (std::abs(dx) <= STRAIGHTEN * std::abs(dy)) {
        out.x = start.x;
    }
    return out;
}

Count count(Document* doc) {
    Count c;
    std::shared_lock lock(*doc);
    for (size_t i = 0; i < doc->getPageCount(); i++) {
        for (const Stroke* s: all(*doc->getPage(i))) {
            (s->isRevealed() ? c.revealed : c.covering)++;
        }
    }
    return c;
}

void toggleAll(Control* control) {
    Document* doc = control->getDocument();
    const bool reveal = count(doc).covering > 0;
    std::vector<size_t> pages;
    {
        std::lock_guard lock(*doc);
        for (size_t i = 0; i < doc->getPageCount(); i++) {
            auto tapes = all(*doc->getPage(i));
            for (Stroke* s: tapes) {
                s->setRevealed(reveal);
            }
            if (!tapes.empty()) {
                pages.push_back(i);
            }
        }
    }
    // not firePageChanged: nothing to save has changed
    for (size_t page: pages) {
        control->getWindow()->getXournal()->getViewFor(page)->rerenderPage();
    }
}

}  // namespace ambitus::tape
