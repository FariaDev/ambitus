/*
 * Xournal++
 *
 * This file is part of the Xournal UnitTests
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

// Ambitus: DottedBackgroundView draws the grid from a repeated tile. These tests compare the tile with the per-dot
// stroke it replaced (the code of HEAD), on the same clip, at several scales.

#include <algorithm>  // for max
#include <cmath>      // for abs, ceil, floor, lround
#include <cstddef>    // for size_t
#include <cstdint>    // for uint8_t
#include <iostream>   // for cout
#include <locale>     // for locale
#include <utility>    // for pair
#include <vector>     // for vector

#include <cairo.h>
#include <gtest/gtest.h>

#include "model/BackgroundConfig.h"                // for BackgroundConfig
#include "util/Color.h"                            // for Color
#include "view/background/DottedBackgroundView.h"  // for DottedBackgroundView

using namespace xoj::view;

namespace {

constexpr double PAGE_WIDTH = 240.;
constexpr double PAGE_HEIGHT = 160.;
constexpr char CONFIG[] = "r1=18";  // raster of 18 pt, as on an Ambitus board
constexpr double RASTER = 18.;
constexpr double LINE_WIDTH = 1.5;      // DottedBackgroundView::DEFAULT_LINE_WIDTH (protected)
constexpr double SILVER = 189. / 255.;  // Colors::xopp_silver, the default dot color on a light background

// Tolerances, in 8-bit channel units and as a fraction of the reference ink. The tile currently matches the strokes
// exactly; the slack only absorbs rounding differences between cairo builds. Before the clip fix the tile was off by
// 13 levels and 8-12% of the ink, so these bounds catch that.
constexpr int MAX_CHANNEL_DIFF = 2;
constexpr double MAX_INK_DIFF_RATIO = 0.005;

enum class Method { StrokePerDot, Tile };

struct Image {
    int stride = 0;
    std::vector<uint8_t> bytes;
};

std::pair<int, int> indexBounds(double min, double max, double step, double margin, double length) {
    return {static_cast<int>(std::ceil(std::max(min, margin) / step)),
            static_cast<int>(std::floor(std::min(max, length - margin) / step))};
}

// The per-dot stroke that DottedBackgroundView::draw used before, with the same bounds and line settings.
void strokeGridReference(cairo_t* cr) {
    double minX = 0;
    double maxX = 0;
    double minY = 0;
    double maxY = 0;
    cairo_clip_extents(cr, &minX, &minY, &maxX, &maxY);

    const double halfLineWidth = 0.5 * LINE_WIDTH;
    auto [indexMinX, indexMaxX] =
            indexBounds(minX - halfLineWidth, maxX + halfLineWidth, RASTER, halfLineWidth, PAGE_WIDTH);
    auto [indexMinY, indexMaxY] =
            indexBounds(minY - halfLineWidth, maxY + halfLineWidth, RASTER, halfLineWidth, PAGE_HEIGHT);

    for (int i = indexMinX; i <= indexMaxX; ++i) {
        for (int j = indexMinY; j <= indexMaxY; ++j) {
            cairo_move_to(cr, i * RASTER, j * RASTER);
            cairo_line_to(cr, i * RASTER, j * RASTER);
        }
    }

    cairo_save(cr);
    cairo_set_source_rgb(cr, SILVER, SILVER, SILVER);
    cairo_set_line_width(cr, LINE_WIDTH);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_stroke(cr);
    cairo_restore(cr);
}

// Renders the page at the given scale (device pixels per page unit), clipped to the window in page coordinates.
Image render(Method method, double scale, double winX, double winY, double winW, double winH) {
    const int width = static_cast<int>(std::lround(PAGE_WIDTH * scale));
    const int height = static_cast<int>(std::lround(PAGE_HEIGHT * scale));
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    cairo_t* cr = cairo_create(surface);
    cairo_scale(cr, scale, scale);
    cairo_rectangle(cr, winX, winY, winW, winH);
    cairo_clip(cr);

    if (method == Method::Tile) {
        DottedBackgroundView view(PAGE_WIDTH, PAGE_HEIGHT, Color(0xffffffU), BackgroundConfig(CONFIG));
        view.draw(cr);
    } else {
        cairo_set_source_rgb(cr, 1., 1., 1.);
        cairo_paint(cr);
        strokeGridReference(cr);
    }

    cairo_destroy(cr);
    cairo_surface_flush(surface);
    Image image;
    image.stride = cairo_image_surface_get_stride(surface);
    const uint8_t* data = cairo_image_surface_get_data(surface);
    image.bytes.assign(data, data + static_cast<size_t>(image.stride) * static_cast<size_t>(height));
    cairo_surface_destroy(surface);
    return image;
}

// Ink: for pixels inside the window (alpha 255), the sum of how far each color byte is from white.
double ink(const Image& image) {
    double sum = 0;
    for (size_t k = 0; k + 3 < image.bytes.size(); k += 4) {
        if (image.bytes[k + 3] != 255) {
            continue;
        }
        for (size_t c = 0; c < 3; ++c) {
            sum += 255 - image.bytes[k + c];
        }
    }
    return sum;
}

void expectSameGrid(double scale, double winX, double winY, double winW, double winH) {
    const Image reference = render(Method::StrokePerDot, scale, winX, winY, winW, winH);
    const Image tile = render(Method::Tile, scale, winX, winY, winW, winH);
    ASSERT_EQ(reference.stride, tile.stride);
    ASSERT_EQ(reference.bytes.size(), tile.bytes.size());

    int maxDiff = 0;
    for (size_t k = 0; k < reference.bytes.size(); ++k) {
        maxDiff = std::max(maxDiff, std::abs(int(reference.bytes[k]) - int(tile.bytes[k])));
    }
    const double inkReference = ink(reference);
    const double inkTile = ink(tile);
    const double inkRatio = std::abs(inkReference - inkTile) / inkReference;

    std::cout.imbue(std::locale::classic());  // the test binary runs under a localised locale
    std::cout << "[ tile-vs-stroke ] scale=" << scale << " window=" << winX << "," << winY << "," << winW << "x" << winH
              << " maxChannelDiff=" << maxDiff << " inkStroke=" << inkReference << " inkTile=" << inkTile
              << " inkRatio=" << inkRatio << std::endl;

    ASSERT_GT(inkReference, 0.) << "the reference draws no dots, the comparison would be empty";
    EXPECT_LE(maxDiff, MAX_CHANNEL_DIFF);
    EXPECT_LE(inkRatio, MAX_INK_DIFF_RATIO);
}

}  // namespace

TEST(DottedBackgroundViewTest, TileMatchesStrokesAtScale1) { expectSameGrid(1., 0., 0., PAGE_WIDTH, PAGE_HEIGHT); }

TEST(DottedBackgroundViewTest, TileMatchesStrokesAtScale2) { expectSameGrid(2., 0., 0., PAGE_WIDTH, PAGE_HEIGHT); }

TEST(DottedBackgroundViewTest, TileMatchesStrokesInsideAWindowAtScale1) { expectSameGrid(1., 37.3, 21.7, 113.9, 77.2); }

TEST(DottedBackgroundViewTest, TileMatchesStrokesInsideAWindowAtScale2) { expectSameGrid(2., 37.3, 21.7, 113.9, 77.2); }
