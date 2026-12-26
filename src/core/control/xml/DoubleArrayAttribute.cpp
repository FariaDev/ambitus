#include "DoubleArrayAttribute.h"

#include <algorithm>  // for for_each
#include <array>      // for array
#include <iterator>   // for begin, end
#include <string>     // for allocator, string
#include <utility>    // for move

#include <glib.h>  // for g_ascii_formatd, G_ASCII_DTOSTR_B...

#include "control/xml/Attribute.h"  // for XMLAttribute
#include "util/OutputStream.h"      // for OutputStream
#include "util/Util.h"              // for formatNumber

DoubleArrayAttribute::DoubleArrayAttribute(const char8_t* name, std::vector<double>&& values):
        XMLAttribute(name), values(std::move(values)) {}

DoubleArrayAttribute::~DoubleArrayAttribute() = default;

void DoubleArrayAttribute::writeOut(OutputStream* out) {
    if (!this->values.empty()) {
        std::array<char, G_ASCII_DTOSTR_BUF_SIZE> buffer;
        out->write(Util::formatNumber(this->values[0], buffer));

        std::for_each(std::begin(this->values) + 1, std::end(this->values), [&](auto& x) {
            out->write(" ");
            out->write(Util::formatNumber(x, buffer));
        });
    }
}
