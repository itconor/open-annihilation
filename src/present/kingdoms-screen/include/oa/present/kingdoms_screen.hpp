// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

// A TA: Kingdoms screen as pixels: each widget of a layout drawn with the
// picture of the state it rests in, parents under children, in the order
// the layout gives them, and its caption in the widget's font over it.
#pragma once

#include "oa/base/bytes.hpp"
#include "oa/formats/kingdoms_gui.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string_view>
#include <utility>
#include <vector>

namespace oa::present::kingdoms_screen {

namespace limit {
/// Widest and tallest surface.
inline constexpr int32_t side = 8192;
} // namespace limit

// A picture a widget shows, in the colours it is drawn with. The origin an
// animation frame carries is not used: a picture of kind 9 has its top left
// corner on the widget's, and one of kind 18, which the game animates
// through frames of several sizes, has its bottom right corner on the
// widget's (art_kind). Both were found by laying the main menu's pictures
// over its background.
struct Picture {
    int32_t width = 0;
    int32_t height = 0;
    // width*height*4 bytes: red, green, blue, alpha, row-major. A pixel is
    // drawn when its alpha is not zero; nothing is blended.
    std::vector<uint8_t> rgba;
};

// One character of a font. Its origin is the point of the picture that lies
// on the pen: so far right of the pen's place its left edge is drawn the
// negative of origin_x, and origin_y rows of it stand above the baseline.
struct Glyph {
    int32_t width = 0;
    int32_t height = 0;
    int32_t origin_x = 0;
    int32_t origin_y = 0;
    // width*height*4 bytes: red, green, blue, alpha, row-major. A pixel is
    // drawn when its alpha is not zero.
    std::vector<uint8_t> rgba;
};

// A font: a picture for each byte a caption may hold, and the spacing its
// kerning table gives.
struct Font {
    // By byte value; a byte past the end draws nothing and moves the pen
    // nowhere.
    std::vector<Glyph> glyphs;
    // Added after every character, and after every digit besides.
    int32_t tracking = 0;
    int32_t numeral_tracking = 0;
    // Added between a pair of characters, by the first and the second.
    std::map<std::pair<uint8_t, uint8_t>, int32_t> kerning;
    // Set for a font that has no colours of its own: each drawn pixel takes
    // the widget's colour.
    bool tinted = false;
};

struct Surface {
    int32_t width = 0;
    int32_t height = 0;
    // width*height*3 bytes: red, green, blue, row-major. Black where no
    // widget drew.
    std::vector<uint8_t> rgb;
    // Widgets whose resting state names a picture, and those of them whose
    // picture was not supplied.
    uint32_t pictured_widgets = 0;
    uint32_t missing_pictures = 0;
    // Widgets whose resting state has a caption and that name a font, and
    // those of them whose font was not supplied.
    uint32_t captioned_widgets = 0;
    uint32_t missing_fonts = 0;
};

// The kinds of picture a layout names (formats::kingdoms_gui::Art::kind).
namespace art_kind {
inline constexpr int32_t top_left = 9;
inline constexpr int32_t bottom_right = 18;
} // namespace art_kind

/// Supplies the picture a layout names.
///
/// @param art the file, entry and frame, as the layout writes them
/// @return the picture, which must stay alive until render() returns; or
///         null when there is none
using Pictures = std::function<const Picture*(const formats::kingdoms_gui::Art& art)>;

/// Supplies the font a layout names.
///
/// @param file the font's file name, as the layout writes it
/// @return the font, which must stay alive until render() returns; or null
///         when there is none
using Fonts = std::function<const Font*(std::string_view file)>;

/// Measures a line of text.
///
/// Each character moves the pen by its picture's width, the font's
/// tracking, the numeral tracking after a digit, and the kerning of the
/// character with the one after it.
///
/// @param font the font
/// @param text the text, a byte a character
/// @return how far the pen moves over the whole text
[[nodiscard]] int32_t text_width(const Font& font, std::string_view text) noexcept;

/// Picks the state a widget shows when nothing is happening to it.
///
/// A widget of three states (a button, a radio button, a scrollbar's button)
/// rests in its third: disabled, pressed, released. A checkbox of five rests
/// in its fourth, off and released. Any other widget rests in its last
/// state, which for the two states of a screen, a frame or a label is the
/// second: the game's screens name their background there.
///
/// @param widget the widget
/// @return the state's index; or -1 for a widget with no states
[[nodiscard]] int32_t resting_state(const formats::kingdoms_gui::Widget& widget) noexcept;

/// Draws a layout.
///
/// The surface is `width` by `height` with its top left at the screen's
/// origin. A widget's rectangle is in screen coordinates whatever it lies
/// inside; a widget whose first flag is zero is not drawn, and neither are
/// its children. Pictures are clipped to the surface.
///
/// A widget's caption is that of its resting state, drawn on one line over
/// its picture: at the rectangle's left for alignment 1, its right for 2,
/// and centred otherwise, with the font's capital height centred in the
/// rectangle's height. A tinted font is drawn in the widget's colour, taken
/// as alpha, red, green, blue.
///
/// @param layout the outermost widget of a layout file
/// @param pictures the layout's pictures
/// @param fonts the layout's fonts; null draws no captions
/// @param width surface width, 1 to limit::side
/// @param height surface height, 1 to limit::side
/// @return the surface; or out_of_range for a size outside the limits
[[nodiscard]] base::bytes::Decoded<Surface> render(
    const formats::kingdoms_gui::Widget& layout,
    const Pictures& pictures,
    const Fonts& fonts,
    int32_t width,
    int32_t height
);

} // namespace oa::present::kingdoms_screen
