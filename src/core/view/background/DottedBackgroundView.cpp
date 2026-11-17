#include "DottedBackgroundView.h"

#include <algorithm>  // for max
#include <cmath>      // for abs, floor, ceil, lround, sqrt
#include <memory>     // for allocator

#include "model/BackgroundConfig.h"                  // for BackgroundConfig
#include "view/background/BackgroundView.h"          // for view
#include "view/background/OneColorBackgroundView.h"  // for OneColorBackgrou...
#include "view/background/PlainBackgroundView.h"     // for PlainBackgroundView

using namespace background_config_strings;
using namespace xoj::view;

namespace {
/**
 * Ambitus: a tile of one grid square at the device resolution of cr, holding one dot at its centre. The pattern is
 * shifted by half a tile, so the dots at the multiples of squareSize fall on the tile centres. A dot lies wholly
 * inside its tile, so repeating the tile gives the same dots as one stroke per dot, without seams.
 */
cairo_pattern_t* createDotTile(cairo_t* cr, double squareSize, double lineWidth, Color color) {
    cairo_matrix_t ctm;
    cairo_get_matrix(cr, &ctm);
    const double deviceScale = std::sqrt(std::abs(ctm.xx * ctm.yy - ctm.xy * ctm.yx));
    const int px = std::max(1, static_cast<int>(std::lround(squareSize * deviceScale)));
    const double tileScale = px / squareSize;  // tile pixels per unit of page space

    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px, px);
    cairo_t* tileCr = cairo_create(surface);
    cairo_scale(tileCr, tileScale, tileScale);
    Util::cairo_set_source_rgbi(tileCr, color);
    cairo_set_line_width(tileCr, lineWidth);
    cairo_set_line_cap(tileCr, CAIRO_LINE_CAP_ROUND);
    cairo_move_to(tileCr, 0.5 * squareSize, 0.5 * squareSize);
    cairo_line_to(tileCr, 0.5 * squareSize, 0.5 * squareSize);
    cairo_stroke(tileCr);
    cairo_destroy(tileCr);

    cairo_pattern_t* pattern = cairo_pattern_create_for_surface(surface);
    cairo_surface_destroy(surface);
    cairo_pattern_set_extend(pattern, CAIRO_EXTEND_REPEAT);
    cairo_matrix_t pageToTile;
    cairo_matrix_init(&pageToTile, tileScale, 0, 0, tileScale, 0.5 * px, 0.5 * px);
    cairo_pattern_set_matrix(pattern, &pageToTile);
    return pattern;
}
}  // namespace

DottedBackgroundView::DottedBackgroundView(double pageWidth, double pageHeight, Color backgroundColor,
                                           const BackgroundConfig& config):
        OneColorBackgroundView(pageWidth, pageHeight, backgroundColor, config, DEFAULT_LINE_WIDTH, DEFAULT_LINE_COLOR,
                               ALT_DEFAULT_LINE_COLOR) {

    config.loadValue(CFG_RASTER, squareSize);
}

void DottedBackgroundView::draw(cairo_t* cr) const {
    // Paint the background color
    PlainBackgroundView::draw(cr);

    // Get the bounds of the mask, in page coordinates
    double minX;
    double maxX;
    double minY;
    double maxY;
    cairo_clip_extents(cr, &minX, &minY, &maxX, &maxY);

    const double halfLineWidth = 0.5 * lineWidth;
    /*  1- Add a halfLineWidth padding in case the line is just outside the mask but its thickness still makes it
     *     (partially) visible
     *  2- Set clearance so no dot is half-drawn on the edge of the sheet
     */
    auto [indexMinX, indexMaxX] =
            getIndexBounds(minX - halfLineWidth, maxX + halfLineWidth, squareSize, halfLineWidth, pageWidth);
    auto [indexMinY, indexMaxY] =
            getIndexBounds(minY - halfLineWidth, maxY + halfLineWidth, squareSize, halfLineWidth, pageHeight);

    // Ambitus: the grid is one repeated tile filled over the dots' area, not one stroke per dot. Stroking every dot
    // cost ~30 ms per render of a board; the tile costs one fill of that area. The clip is rounded outwards to whole
    // units: a clip edge through a dot's disc would antialias that disc.
    const double dotsMinX = std::floor(indexMinX * squareSize - halfLineWidth);
    const double dotsMaxX = std::ceil(indexMaxX * squareSize + halfLineWidth);
    const double dotsMinY = std::floor(indexMinY * squareSize - halfLineWidth);
    const double dotsMaxY = std::ceil(indexMaxY * squareSize + halfLineWidth);

    cairo_save(cr);
    cairo_rectangle(cr, dotsMinX, dotsMinY, dotsMaxX - dotsMinX, dotsMaxY - dotsMinY);
    cairo_clip(cr);
    cairo_pattern_t* tile = createDotTile(cr, squareSize, lineWidth, foregroundColor);
    cairo_set_source(cr, tile);
    cairo_paint(cr);
    cairo_pattern_destroy(tile);
    cairo_restore(cr);
}
