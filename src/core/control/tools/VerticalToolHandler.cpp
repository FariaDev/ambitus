#include "VerticalToolHandler.h"

#include <algorithm>  // for max, min, minmax
#include <memory>     // for __shared_ptr_access

#include <gdk/gdk.h>  // for GDK_KEY_Control_L

#include "ambitus/OpenSpace.h"
#include "control/Control.h"                       // for Control
#include "control/tools/SnapToGridInputHandler.h"  // for SnapToGridInputHan...
#include "gui/LegacyRedrawable.h"                  // for Redrawable
#include "gui/MainWindow.h"                        // for MainWindow
#include "gui/XournalView.h"                       // for XournalView
#include "gui/inputdevices/InputEvents.h"          // for KeyEvent
#include "model/Document.h"                        // for Document
#include "model/Element.h"                         // for Element
#include "model/Layer.h"                           // for Layer
#include "model/XojPage.h"                         // for XojPage
#include "undo/InsertDeletePageUndoAction.h"       // for InsertDeletePageUndoAction
#include "undo/MoveUndoAction.h"                   // for MoveUndoAction
#include "util/DispatchPool.h"
#include "util/i18n.h"
#include "view/overlays/VerticalToolView.h"

VerticalToolHandler::VerticalToolHandler(const PageRef& page, Control* control, double y, bool initiallyReverse):
        page(page),
        layer(this->page->getSelectedLayer()),
        control(control),
        spacingSide(initiallyReverse ? Side::Above : Side::Below),
        snappingHandler(control->getSettings()),
        viewPool(std::make_shared<xoj::util::DispatchPool<xoj::view::VerticalToolView>>()) {
    snappingHandler.setPageRef(page);
    double ySnapped = snappingHandler.snapVertically(y, false);
    this->startY = ySnapped;
    this->endY = ySnapped;

    this->adoptElements(this->spacingSide);
}

VerticalToolHandler::~VerticalToolHandler() = default;

void VerticalToolHandler::adoptElements(const Side side) {
    this->spacingSide = side;

    auto* doc = this->control->getDocument();
    doc->lock();
    // Return current elements back to page
    for (auto&& e: this->elements) {
        this->layer->addElement(std::move(e));
    }
    this->elements.clear();

    // Add new elements based on position
    for (const Element* e: this->layer->getElementsView().clone()) {
        const auto& box = e->getBoundingBox();
        if ((side == Side::Below && box.y >= this->startY) ||
            (side == Side::Above && box.y + box.height <= this->startY)) {
            this->elements.push_back(this->layer->removeElement(e).e);
        }
    }
    doc->unlock();

    Range rg = this->ownedElementsOriginalBoundingBox;
    this->ownedElementsOriginalBoundingBox = this->computeElementsBoundingBox();
    rg = rg.unite(this->ownedElementsOriginalBoundingBox);
    if (!rg.empty()) {
        this->page->fireRangeChanged(rg);
    }
}

void VerticalToolHandler::currentPos(double x, double y) {
    double ySnapped = snappingHandler.snapVertically(y, false);
    if (this->endY == ySnapped) {
        return;
    }
    this->endY = ySnapped;
    this->viewPool->dispatch(xoj::view::VerticalToolView::SET_VERTICAL_SHIFT_REQUEST, ySnapped);
}

bool VerticalToolHandler::onKeyPressEvent(const KeyEvent& event) {
    if ((event.keyval == GDK_KEY_Control_L || event.keyval == GDK_KEY_Control_R) && this->spacingSide == Side::Below) {
        this->adoptElements(Side::Above);
        this->viewPool->dispatch(xoj::view::VerticalToolView::SWITCH_DIRECTION_REQUEST);
        return true;
    }
    return false;
}

bool VerticalToolHandler::onKeyReleaseEvent(const KeyEvent& event) {
    if ((event.keyval == GDK_KEY_Control_L || event.keyval == GDK_KEY_Control_R) && this->spacingSide == Side::Above) {
        this->adoptElements(Side::Below);
        this->viewPool->dispatch(xoj::view::VerticalToolView::SWITCH_DIRECTION_REQUEST);
        return true;
    }
    return false;
}

auto VerticalToolHandler::refElements() const -> std::vector<Element*> {
    auto result = std::vector<Element*>(this->elements.size());
    std::transform(this->elements.begin(), this->elements.end(), result.begin(), [](auto const& e) { return e.get(); });
    return result;
}

void VerticalToolHandler::forEachElement(std::function<void(const Element*)> f) const {
    for (auto const& e: this->elements) {
        f(e.get());
    }
}

auto VerticalToolHandler::computeElementsBoundingBox() const -> Range {
    Range rg;
    for (auto const& e: this->elements) {
        rg = rg.unite(Range(e->getBoundingBox()));
    }
    return rg;
}

namespace {
/// Ambitus: the steps of one change, undone from the last to the first
class Steps: public UndoAction {
public:
    explicit Steps(std::vector<std::unique_ptr<UndoAction>> steps): UndoAction("OpenSpace"), steps(std::move(steps)) {}

    bool undo(Control* control) override {
        return std::all_of(steps.rbegin(), steps.rend(), [&](auto& s) { return s->undo(control); });
    }
    bool redo(Control* control) override {
        return std::all_of(steps.begin(), steps.end(), [&](auto& s) { return s->redo(control); });
    }
    std::vector<PageRef> getPages() override {
        std::vector<PageRef> pages;
        for (auto& s: steps) {
            for (PageRef const& p: s->getPages()) {
                if (p && std::find(pages.begin(), pages.end(), p) == pages.end()) {
                    pages.push_back(p);
                }
            }
        }
        return pages;
    }
    std::string getText() override { return _("Open space"); }

private:
    std::vector<std::unique_ptr<UndoAction>> steps;
};
}  // namespace

auto VerticalToolHandler::moveToNewPage(std::vector<ElementPtr> rest, double dY) -> std::unique_ptr<UndoAction> {
    auto* doc = this->control->getDocument();
    double top = this->page->getHeight();
    for (auto const& e: rest) {
        top = std::min(top, e->getBoundingBox().y + dY);
    }
    const double dy = dY - ambitus::openspace::shiftUp(top);

    auto next = std::make_shared<XojPage>(this->page->getWidth(), this->page->getHeight());
    if (MainWindow* win = this->control->getWindow()) {
        win->giveNewPagePaper(next, this->page);
    }
    std::vector<Element*> refs;
    doc->lock();
    Layer* target = next->getSelectedLayer();
    for (auto&& e: rest) {
        e->move(0, dy);
        refs.push_back(e.get());
        target->addElement(std::move(e));
    }
    const size_t position = doc->indexOf(this->page) + 1;
    doc->insertPage(next, position);
    doc->unlock();
    this->control->firePageInserted(position);
    this->control->updatePageActions();
    if (MainWindow* win = this->control->getWindow()) {
        win->getXournal()->forceUpdatePagenumbers();
        win->showToast(_("What did not fit went to a new page"));
    }

    std::vector<std::unique_ptr<UndoAction>> steps;
    steps.push_back(std::make_unique<InsertDeletePageUndoAction>(next, position, true));
    steps.push_back(std::make_unique<MoveUndoAction>(this->layer, this->page, std::move(refs), 0, dy, target, next));
    return std::make_unique<Steps>(std::move(steps));
}

auto VerticalToolHandler::finalize() -> std::unique_ptr<UndoAction> {

    // Erase the blue area indicating the shift
    this->viewPool->dispatchAndClear(xoj::view::VerticalToolView::FINALIZATION_REQUEST);

    if (this->elements.empty()) {
        return nullptr;
    }

    const double dY = this->endY - this->startY;

    std::vector<ElementPtr> rest;
    if (dY > 0) {
        std::vector<ambitus::openspace::Span> spans;
        for (auto const& e: this->elements) {
            const auto& box = e->getBoundingBox();
            spans.push_back({box.y + dY, box.y + box.height + dY});
        }
        const auto past = ambitus::openspace::pastTheEnd(spans, this->page->getHeight());
        for (size_t i: past) {
            rest.push_back(std::move(this->elements[i]));
        }
        this->elements.erase(std::remove(this->elements.begin(), this->elements.end(), nullptr), this->elements.end());
    }

    std::unique_ptr<UndoAction> undo;
    if (!this->elements.empty()) {
        undo = std::make_unique<MoveUndoAction>(this->layer, this->page, this->refElements(), 0, dY, this->layer,
                                                this->page);
    }

    auto* doc = this->control->getDocument();
    doc->lock();
    for (auto&& e: this->elements) {
        e->move(0, dY);
        this->layer->addElement(std::move(e));
    }
    doc->unlock();
    this->elements.clear();

    Range changed = this->ownedElementsOriginalBoundingBox;
    changed.translate(0, dY);
    page->fireRangeChanged(changed);

    if (!rest.empty()) {
        page->fireRangeChanged(this->ownedElementsOriginalBoundingBox);
        std::vector<std::unique_ptr<UndoAction>> steps;
        if (undo) {
            steps.push_back(std::move(undo));
        }
        steps.push_back(moveToNewPage(std::move(rest), dY));
        undo = std::make_unique<Steps>(std::move(steps));
    }
    return undo;
}

double VerticalToolHandler::getPageWidth() const { return page->getWidth(); }

auto VerticalToolHandler::createView(xoj::view::Repaintable* parent, ZoomControl* zoomControl,
                                     const Settings* settings) const -> std::unique_ptr<xoj::view::OverlayView> {
    return std::make_unique<xoj::view::VerticalToolView>(this, parent, zoomControl, settings);
}
