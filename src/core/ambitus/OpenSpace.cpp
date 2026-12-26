#include "OpenSpace.h"

#include <algorithm>
#include <cmath>

namespace ambitus::openspace {

namespace {
constexpr double MARGIN = 80;  ///< The first line of the ruled paper, in points
constexpr double LINE = 24;    ///< From one line to the next
}  // namespace

std::vector<size_t> pastTheEnd(const std::vector<Span>& spans, double pageHeight) {
    double cut = pageHeight;
    for (Span const& s: spans) {
        if (s.bottom > pageHeight) {
            cut = std::min(cut, s.top);
        }
    }
    std::vector<size_t> out;
    for (size_t i = 0; i < spans.size(); i++) {
        // on the same line as something that does not fit: most of it is below the top of that
        if (spans[i].bottom > pageHeight || (cut < pageHeight && (spans[i].top + spans[i].bottom) / 2 > cut)) {
            out.push_back(i);
        }
    }
    return out;
}

double shiftUp(double top) { return std::max(0.0, std::floor((top - MARGIN + LINE) / LINE) * LINE); }

}  // namespace ambitus::openspace
