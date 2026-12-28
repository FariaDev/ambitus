/*
 * Ambitus
 *
 * Lays a study tape: a straight strip from where the pen went down to where it is
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <utility>
#include <vector>

#include "BaseShapeHandler.h"

class TapeHandler: public BaseShapeHandler {
public:
    TapeHandler(Control* control, const PageRef& page);
    ~TapeHandler() override;

    void onButtonReleaseEvent(const PositionInputData& pos, double zoom) override;

private:
    auto createShape(bool isAltDown, bool isShiftDown,
                     bool isControlDown) -> std::pair<std::vector<Point>, Range> override;
};
