/*
 * Ambitus
 *
 * The study tapes, the marks of the pages and the page templates: how they work and what the notebook keeps of them
 *
 * @license GNU GPLv2 or later
 */

#include <memory>
#include <string>

#include <cairo.h>
#include <gtest/gtest.h>

#include "ambitus/PageMarks.h"
#include "ambitus/PageTemplates.h"
#include "ambitus/Tape.h"
#include "control/xojfile/LoadHandler.h"
#include "control/xojfile/SaveHandler.h"
#include "model/Document.h"
#include "model/DocumentHandler.h"
#include "model/Layer.h"
#include "model/Stroke.h"
#include "model/XojPage.h"
#include "util/PathUtil.h"
#include "view/DocumentView.h"

#include "filesystem.h"

using namespace ambitus;

namespace {
Stroke* addStrip(XojPage& page, double x1, double y1, double x2, double y2, double width, bool tape = true) {
    auto s = std::make_unique<Stroke>();
    s->setToolType(tape ? StrokeTool::HIGHLIGHTER : StrokeTool::PEN);
    s->setTape(tape);
    s->setColor(tape ? tape::DEFAULT_COLOR : Color(0, 0, 0));
    s->setWidth(width);
    s->setPointVector({Point(x1, y1), Point(x2, y2)});
    Stroke* out = s.get();
    page.getSelectedLayer()->addElement(std::move(s));
    return out;
}

/// The colour of the page at a place, 0xRRGGBB
uint32_t pixelAt(const PageRef& page, int x, int y, bool seeThrough = false) {
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 200, 200);
    cairo_t* cr = cairo_create(surface);
    DocumentView view;
    view.setSeeThroughTapes(seeThrough);
    view.drawPage(page, cr, true);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    const auto* row = cairo_image_surface_get_data(surface) + y * cairo_image_surface_get_stride(surface);
    const uint32_t rgb = reinterpret_cast<const uint32_t*>(row)[x] & 0xffffff;
    cairo_surface_destroy(surface);
    return rgb;
}

PageRef blankPage() {
    auto page = std::make_shared<XojPage>(200, 200);
    page->setBackgroundType(PageType(PageTypeFormat::Plain));
    return page;
}
}  // namespace

TEST(Tape, isFoundWhereItIsAndNowhereElse) {
    auto page = blankPage();
    Stroke* s = addStrip(*page, 50, 100, 150, 100, 20);
    addStrip(*page, 0, 20, 200, 20, 20, false);  // a thick pen is not a tape
    EXPECT_EQ(tape::at(*page, 100, 100), s);
    EXPECT_EQ(tape::at(*page, 100, 109), s);
    EXPECT_EQ(tape::at(*page, 100, 111), nullptr);
    EXPECT_EQ(tape::at(*page, 49, 100), nullptr);
    EXPECT_EQ(tape::at(*page, 100, 20), nullptr);
    Stroke* above = addStrip(*page, 90, 80, 90, 120, 10);
    EXPECT_EQ(tape::at(*page, 90, 100), above);
    page->getSelectedLayer()->setVisible(false);
    EXPECT_EQ(tape::at(*page, 100, 100), nullptr);
}

TEST(Tape, coversTheInkUntilItIsRevealed) {
    auto page = blankPage();
    Stroke* s = addStrip(*page, 50, 100, 150, 100, 40);
    addStrip(*page, 0, 100, 200, 100, 10, false);  // written after the tape, and under it all the same
    EXPECT_EQ(pixelAt(page, 20, 100), 0x000000u);
    EXPECT_EQ(pixelAt(page, 100, 100), 0xf0c97au);
    // who has to read the whole page sees the ink, darker than the tape would ever be
    EXPECT_LT((pixelAt(page, 100, 100, true) >> 16) & 0xff, 0x40u);
    s->setRevealed(true);
    EXPECT_LT((pixelAt(page, 100, 100) >> 16) & 0xff, 0x40u);
}

TEST(Tape, theToolsRespectWhatIsCovered) {
    EXPECT_EQ(tape::onCovering(TOOL_PEN), tape::Press::REVEAL);
    EXPECT_EQ(tape::onCovering(TOOL_ERASER), tape::Press::REMOVE);
    EXPECT_EQ(tape::onCovering(TOOL_HAND), tape::Press::TAP);
    EXPECT_EQ(tape::onCovering(TOOL_SELECT_REGION), tape::Press::NOTHING);
    EXPECT_FALSE(tape::tapCovers(TOOL_PEN));
    EXPECT_TRUE(tape::tapCovers(TOOL_TAPE));
}

TEST(Tape, almostLevelIsLevel) {
    EXPECT_DOUBLE_EQ(tape::straightened(Point(0, 0), Point(100, 9)).y, 0);
    EXPECT_DOUBLE_EQ(tape::straightened(Point(0, 0), Point(-100, -9)).x, -100);
    EXPECT_DOUBLE_EQ(tape::straightened(Point(0, 0), Point(9, 100)).x, 0);
    EXPECT_DOUBLE_EQ(tape::straightened(Point(0, 0), Point(100, 60)).y, 60);
}

TEST(PageMarks, areKeptAsWords) {
    EXPECT_EQ(marks::serialize(0), "");
    EXPECT_EQ(marks::serialize(marks::QUESTION | marks::EXAM), "question exam");
    EXPECT_EQ(marks::parse("question exam"), unsigned(marks::QUESTION | marks::EXAM));
    EXPECT_EQ(marks::parse("something  exam"), unsigned(marks::EXAM));
    EXPECT_EQ(marks::parse(""), 0u);
}

TEST(PageTemplates, areDrawnBelowTheLayerThatIsWrittenOn) {
    for (auto t: templates::ALL) {
        for (auto [w, h]: {std::pair{595.0, 842.0}, std::pair{842.0, 595.0}, std::pair{300.0, 300.0}}) {
            auto page = templates::make(t, w, h);
            ASSERT_EQ(page->getLayerCount(), 2u);
            EXPECT_EQ(page->getSelectedLayerId(), 2u);
            EXPECT_FALSE(page->getSelectedLayer()->isAnnotated());
            EXPECT_TRUE(page->getLayers().front()->isAnnotated());
            for (const Element* e: page->getLayers().front()->getElementsView()) {
                const auto box = e->getBoundingBox();
                EXPECT_GE(box.x, 0);
                EXPECT_GE(box.y, 0);
                EXPECT_LE(box.y + box.height, h);
            }
        }
    }
}

TEST(Study, theNotebookKeepsTapesMarksAndTemplates) {
    const fs::path file = Util::getTmpDirSubfolder() / "study.xopp";
    {
        DocumentHandler handler;
        Document doc(&handler);
        auto page = blankPage();
        addStrip(*page, 50, 100, 150, 100, 20)->setRevealed(true);
        addStrip(*page, 50, 150, 150, 150, 20, false);
        page->setMarks(marks::EXAM);
        doc.addPage(page);
        doc.addPage(templates::make(templates::Template::SUMMARY, 595, 842));
        SaveHandler saver;
        saver.prepareSave(&doc, file);
        saver.saveTo(file);
        ASSERT_TRUE(saver.getErrorMessage().empty());
    }
    LoadHandler loader;
    auto doc = loader.loadDocument(file);
    fs::remove(file);
    ASSERT_TRUE(doc);
    ASSERT_EQ(doc->getPageCount(), 2u);
    EXPECT_EQ(doc->getPage(0)->getMarks(), unsigned(marks::EXAM));
    EXPECT_EQ(doc->getPage(1)->getMarks(), 0u);
    auto tapes = tape::all(*doc->getPage(0));
    ASSERT_EQ(tapes.size(), 1u);
    EXPECT_FALSE(tapes[0]->isRevealed());  // it opens covering
    EXPECT_EQ(doc->getPage(1)->getLayerCount(), 2u);
    EXPECT_FALSE(doc->getPage(1)->getSelectedLayer()->isAnnotated());
    EXPECT_TRUE(XojPage(*doc->getPage(0)).getMarks());  // a copy of the page, as the duplicate, has them too
}
