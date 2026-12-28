/*
 * Ambitus
 *
 * The bookmarks of the pages: "question", for what is still to be understood, and "in the exam", for what will be asked
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <array>
#include <string>
#include <string_view>

#include <cairo.h>

#include "util/Color.h"

class Control;

namespace ambitus::marks {

/// A page can have both. The numbers are the targets of the mark-page action in ui/mainmenubar.xml and ui/sidebar.ui
enum Mark : unsigned { QUESTION = 1, EXAM = 2 };
constexpr std::array<Mark, 2> ALL = {QUESTION, EXAM};

const char* name(Mark mark);
Color color(Mark mark);

/// What the notebook keeps, as words separated by spaces. Unknown words are left out
std::string serialize(unsigned marks);
unsigned parse(std::string_view text);

/// Puts the mark on the page on screen, or takes it from there. It can be undone
void toggle(Control* control, unsigned mark);

constexpr double RIBBON_WIDTH = 10;
constexpr double RIBBON_HEIGHT = 20;
/// The ribbons of the marks, hanging from `top`, the last one ending at `right`
void draw(cairo_t* cr, unsigned marks, double right, double top);

}  // namespace ambitus::marks
