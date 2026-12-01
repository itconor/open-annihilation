// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

// A TA: Kingdoms screen as pixels: each widget of a layout drawn with the
// picture of the state it rests in, parents under children, in the order
// the layout gives them. Captions and fonts are not drawn.
#pragma once

#include "oa/base/bytes.hpp"
#include "oa/formats/kingdoms_gui.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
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
/// @param layout the outermost widget of a layout file
/// @param pictures the layout's pictures
/// @param width surface width, 1 to limit::side
/// @param height surface height, 1 to limit::side
/// @return the surface; or out_of_range for a size outside the limits
[[nodiscard]] base::bytes::Decoded<Surface> render(
    const formats::kingdoms_gui::Widget& layout,
    const Pictures& pictures,
    int32_t width,
    int32_t height
);

} // namespace oa::present::kingdoms_screen
