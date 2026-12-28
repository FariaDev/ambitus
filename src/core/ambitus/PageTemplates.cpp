/*
 * Ambitus
 *
 * @license GNU GPLv2 or later
 */

#include "PageTemplates.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <memory>
#include <numbers>
#include <utility>
#include <vector>

#include "control/Control.h"
#include "control/layer/LayerController.h"
#include "model/Font.h"
#include "model/Layer.h"
#include "model/LineStyle.h"
#include "model/Stroke.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "util/Color.h"
#include "util/Matrix.h"
#include "util/i18n.h"

#include "Board.h"

namespace ambitus::templates {

namespace {
constexpr Color FRAME(0xa9, 0xb0, 0xba);  ///< What divides the page
constexpr Color RULE(0xdd, 0xe1, 0xe6);   ///< The lines to write on
constexpr Color LABEL(0x7a, 0x82, 0x8d);
constexpr double LINE_SPACING = 24;  ///< As the ruled paper
constexpr double MARGIN = 36;
constexpr double A4_WIDTH = 595.28;
constexpr double A4_HEIGHT = 841.89;

/// Draws on the layer of the template
struct Pen {
    Layer* layer;

    void path(std::initializer_list<Point> points, Color color, double width, bool dashed = false) {
        auto s = std::make_unique<Stroke>();
        s->setToolType(StrokeTool::PEN);
        s->setColor(color);
        s->setWidth(width);
        if (dashed) {
            LineStyle dashes;
            dashes.setDashes({4, 4});
            s->setLineStyle(dashes);
        }
        s->setPointVector(std::vector<Point>(points));
        layer->addElement(std::move(s));
    }
    void line(double x1, double y1, double x2, double y2, Color color, double width, bool dashed = false) {
        path({Point(x1, y1), Point(x2, y2)}, color, width, dashed);
    }
    void rect(double x, double y, double w, double h) {
        path({Point(x, y), Point(x + w, y), Point(x + w, y + h), Point(x, y + h), Point(x, y)}, FRAME, 0.8);
    }
    void circle(double cx, double cy, double r) {
        constexpr int STEPS = 40;
        std::vector<Point> points;
        for (int i = 0; i <= STEPS; i++) {
            const double a = 2 * std::numbers::pi * i / STEPS;
            points.emplace_back(cx + r * std::cos(a), cy + r * std::sin(a));
        }
        auto s = std::make_unique<Stroke>();
        s->setToolType(StrokeTool::PEN);
        s->setColor(FRAME);
        s->setWidth(0.8);
        s->setPointVector(std::move(points));
        layer->addElement(std::move(s));
    }
    void label(double x, double y, const char* text) {
        auto t = std::make_unique<Text>();
        t->setColor(LABEL);
        t->setFont(XojFont("Wix Madefor Text", 9));
        t->setText(text);
        t->setTransformation(xoj::util::Matrix::TRANSLATION(x, y));
        layer->addElement(std::move(t));
    }
    /// Lines to write on, from below `top` to `bottom`
    void ruling(double left, double right, double top, double bottom) {
        for (double y = top + LINE_SPACING; y < bottom - LINE_SPACING / 3; y += LINE_SPACING) {
            line(left, y, right, y, RULE, 0.6);
        }
    }
};

/// Topic on top, questions on the left, notes on the right, the summary at the end (the method of Cornell)
void drawSummary(Pen pen, double w, double h) {
    const double left = MARGIN, right = w - MARGIN;
    const double head = MARGIN + 2 * LINE_SPACING;
    const double foot = h - MARGIN - 5 * LINE_SPACING;
    const double column = left + (right - left) * 0.28;

    pen.label(left, MARGIN - 10, _("Topic"));
    pen.label(right - 110, MARGIN - 10, _("Date"));
    pen.line(left, head, right, head, FRAME, 1);

    pen.label(left, head + 6, _("Questions and key words"));
    pen.label(column + 12, head + 6, _("Notes"));
    pen.line(column, head, column, foot, FRAME, 1);
    pen.ruling(column + 12, right, head + LINE_SPACING, foot);

    pen.line(left, foot, right, foot, FRAME, 1);
    pen.label(left, foot + 6, _("Summary in my own words"));
    pen.ruling(left, right, foot + LINE_SPACING, h - MARGIN + LINE_SPACING / 2);
}

/// Blocks with the statement, room to solve and a box for the answer, as high as the study tape
void drawExercises(Pen pen, double w, double h) {
    constexpr double BLOCK = 230;  ///< About three in an A4 page
    constexpr double ANSWER_WIDTH = 190;
    constexpr double ANSWER_HEIGHT = 26;
    const double left = MARGIN, right = w - MARGIN;
    const double head = MARGIN + LINE_SPACING;

    pen.label(left, MARGIN - 10, _("List"));
    pen.label(right - 110, MARGIN - 10, _("Date"));
    pen.line(left, head, right, head, FRAME, 1);

    const double room = h - MARGIN - head;
    const int blocks = std::max(1, static_cast<int>(std::lround(room / BLOCK)));
    const double height = room / blocks;
    for (int i = 0; i < blocks; i++) {
        const double top = head + i * height;
        const double bottom = top + height;
        pen.circle(left + 11, top + 23, 11);  // the number
        pen.label(left + 32, top + 8, _("Statement"));
        pen.line(left + 32, top + 3 * LINE_SPACING, right, top + 3 * LINE_SPACING, RULE, 0.8, true);
        pen.label(left + 32, top + 3 * LINE_SPACING + 6, _("Solution"));

        const double answerTop = bottom - ANSWER_HEIGHT - 12;
        const double answerLeft = std::max(left + 32, right - ANSWER_WIDTH);
        pen.label(answerLeft, answerTop - 14, _("Answer"));
        pen.rect(answerLeft, answerTop, right - answerLeft, ANSWER_HEIGHT);
        if (i + 1 < blocks) {
            pen.line(left, bottom, right, bottom, FRAME, 1);
        }
    }
}
}  // namespace

const char* name(Template t) { return t == Template::SUMMARY ? _("Summary") : _("List of exercises"); }

PageRef make(Template t, double width, double height) {
    auto page = std::make_shared<XojPage>(width, height);
    page->setBackgroundType(PageType(PageTypeFormat::Plain));
    Layer* drawing = page->getLayers().front();
    drawing->setName(_("Page template"));
    if (t == Template::SUMMARY) {
        drawSummary(Pen{drawing}, width, height);
    } else {
        drawExercises(Pen{drawing}, width, height);
    }
    page->addWritingLayer();
    return page;
}

void insertAfterCurrent(Control* control, uint64_t which) {
    PageRef current = control->getCurrentPage();
    if (!current || which >= ALL.size()) {
        return;
    }
    double width = current->getWidth();
    double height = current->getHeight();
    if (std::max(width, height) > 2 * A4_HEIGHT) {  // a board is not the size of a page
        width = A4_WIDTH;
        height = A4_HEIGHT;
    }
    control->insertPage(make(static_cast<Template>(which), width, height), control->getCurrentPageNo() + 1);
}

}  // namespace ambitus::templates
