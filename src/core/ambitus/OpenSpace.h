/*
 * Ambitus
 *
 * What the tool "Open space" does with the writing that it pushes past the end of the page: those lines go to a new
 * page, whole (a letter that hangs from a line does not stay behind) and still on the ruling of the paper.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <cstddef>
#include <vector>

namespace ambitus::openspace {

/// From where to where an element goes, down the page
struct Span {
    double top;
    double bottom;
};

/// The indexes of the elements that go to the new page, when they are at `spans` after the space was opened. Empty when
/// everything fits
std::vector<size_t> pastTheEnd(const std::vector<Span>& spans, double pageHeight);

/// How far up they move on the new page, for the first of them, at `top`, to be under the margin at the top. A whole
/// number of lines of the ruled paper
double shiftUp(double top);

}  // namespace ambitus::openspace
