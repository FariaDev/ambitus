/*
 * Ambitus
 *
 * Lays a study tape: a straight strip from where the pen went down to where it is
 *
 * @license GNU GPLv2 or later
 */

#include "TapeHandler.h"

#include "ambitus/Tape.h"
#include "gui/inputdevices/PositionInputData.h"

TapeHandler::TapeHandler(Control* control, const PageRef& page): BaseShapeHandler(control, page) {}

TapeHandler::~TapeHandler() = default;

void TapeHandler::onButtonReleaseEvent(const PositionInputData& pos, double zoom) {
    if (this->startPoint.lineLengthTo(this->currPoint) < ambitus::tape::TAP_DISTANCE) {
        this->onSequenceCancelEvent();  // a tap: the page reveals or covers the tape under it, if any
        return;
    }
    BaseShapeHandler::onButtonReleaseEvent(pos, zoom);
}

auto TapeHandler::createShape(bool isAltDown, bool isShiftDown,
                              bool isControlDown) -> std::pair<std::vector<Point>, Range> {
    // Alt keeps the angle, as it does without snapping for the other shapes
    const Point end = isAltDown ? this->currPoint : ambitus::tape::straightened(this->startPoint, this->currPoint);
    Range rg(this->startPoint.x, this->startPoint.y);
    rg.addPoint(end.x, end.y);
    return {{Point(this->startPoint.x, this->startPoint.y), Point(end.x, end.y)}, rg};
}
