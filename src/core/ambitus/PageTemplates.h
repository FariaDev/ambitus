/*
 * Ambitus
 *
 * Pages that come with a structure drawn: a summary, a list of exercises. The drawing is a layer of its own below the
 * one that is written on, so the eraser and the lasso do not touch it, and Xournal++ opens it as any other page.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <array>
#include <cstdint>

#include "model/PageRef.h"

class Control;

namespace ambitus::templates {

/// The numbers are the targets of the new-page-from-template action in ui/mainmenubar.xml and ui/sidebar.ui
enum class Template : uint64_t { SUMMARY = 0, EXERCISES = 1 };
constexpr std::array<Template, 2> ALL = {Template::SUMMARY, Template::EXERCISES};

const char* name(Template t);

PageRef make(Template t, double width, double height);

/// A page with the size of the one on screen, after it
void insertAfterCurrent(Control* control, uint64_t which);

}  // namespace ambitus::templates
