/*
 * Ambitus
 *
 * @license GNU GPLv2 or later
 */

#include "PageMarks.h"

#include <memory>
#include <mutex>
#include <utility>

#include "control/Control.h"
#include "model/Document.h"
#include "model/XojPage.h"
#include "undo/UndoAction.h"
#include "undo/UndoRedoHandler.h"
#include "util/Util.h"
#include "util/i18n.h"
#include "util/raii/CairoWrappers.h"

namespace ambitus::marks {

namespace {
struct Info {
    Mark mark;
    std::string_view word;  ///< In the notebook: never change one
    const char* name;
    Color color;
};
constexpr Info INFOS[] = {
        {QUESTION, "question", N_("Question"), Color(0xd9, 0x93, 0x2b)},
        {EXAM, "exam", N_("In the exam"), Color(0x3e, 0x78, 0xc2)},
};

const Info& infoOf(Mark mark) { return mark == QUESTION ? INFOS[0] : INFOS[1]; }

class MarksUndoAction: public UndoAction {
public:
    MarksUndoAction(const PageRef& page, unsigned marks): UndoAction("MarksUndoAction"), marks(marks) {
        this->page = page;
    }

    bool undo(Control* control) override { return swap(control); }
    bool redo(Control* control) override { return swap(control); }
    std::string getText() override { return _("Mark on the page"); }

    bool swap(Control* control) {
        Document* doc = control->getDocument();
        doc->lock();
        const size_t at = doc->indexOf(this->page);
        if (at != npos) {
            const unsigned now = this->page->getMarks();
            this->page->setMarks(std::exchange(this->marks, now));
        }
        doc->unlock();
        if (at != npos) {
            control->firePageChanged(at);
        }
        return at != npos;
    }

private:
    unsigned marks;
};
}  // namespace

const char* name(Mark mark) { return _(infoOf(mark).name); }

Color color(Mark mark) { return infoOf(mark).color; }

std::string serialize(unsigned marks) {
    std::string out;
    for (auto const& info: INFOS) {
        if (marks & info.mark) {
            out += (out.empty() ? "" : " ") + std::string(info.word);
        }
    }
    return out;
}

unsigned parse(std::string_view text) {
    unsigned marks = 0;
    while (!text.empty()) {
        const size_t end = std::min(text.find(' '), text.size());
        for (auto const& info: INFOS) {
            if (text.substr(0, end) == info.word) {
                marks |= info.mark;
            }
        }
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return marks;
}

void toggle(Control* control, unsigned mark) {
    PageRef page = control->getCurrentPage();
    if (!page || (mark != QUESTION && mark != EXAM)) {
        return;
    }
    auto action = std::make_unique<MarksUndoAction>(page, page->getMarks() ^ mark);
    if (action->swap(control)) {
        control->getUndoRedoHandler()->addUndoAction(std::move(action));
    }
}

void draw(cairo_t* cr, unsigned marks, double right, double top) {
    xoj::util::CairoSaveGuard guard(cr);
    double x = right;
    for (size_t i = ALL.size(); i-- > 0;) {
        if (!(marks & ALL[i])) {
            continue;
        }
        x -= RIBBON_WIDTH;
        cairo_move_to(cr, x, top);
        cairo_line_to(cr, x + RIBBON_WIDTH, top);
        cairo_line_to(cr, x + RIBBON_WIDTH, top + RIBBON_HEIGHT);
        cairo_line_to(cr, x + RIBBON_WIDTH / 2, top + RIBBON_HEIGHT - 5);
        cairo_line_to(cr, x, top + RIBBON_HEIGHT);
        cairo_close_path(cr);
        Util::cairo_set_source_rgbi(cr, color(ALL[i]));
        cairo_fill(cr);
        x -= 3;
    }
}

}  // namespace ambitus::marks
