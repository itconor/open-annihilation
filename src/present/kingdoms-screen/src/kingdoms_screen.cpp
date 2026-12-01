// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

#include "oa/present/kingdoms_screen.hpp"

#include <algorithm>

namespace oa::present::kingdoms_screen {
namespace {

namespace gui = formats::kingdoms_gui;
using base::bytes::DecodeCode;
using base::bytes::DecodeError;

constexpr std::size_t kThreeStates = 3;
constexpr std::size_t kCheckboxStates = 5;
constexpr int32_t kCheckboxResting = 3;

/// Copies the opaque pixels of a picture onto the surface with its top left
/// at (x, y), clipped to the surface.
void draw(Surface& surface, const Picture& picture, int64_t x, int64_t y) {
    if (picture.width <= 0 || picture.height <= 0 ||
        picture.rgba.size() !=
            static_cast<std::size_t>(picture.width) * static_cast<std::size_t>(picture.height) * 4)
        return;
    const int64_t left = x;
    const int64_t top = y;
    const int64_t first_x = std::max<int64_t>(left, 0);
    const int64_t first_y = std::max<int64_t>(top, 0);
    const int64_t last_x = std::min<int64_t>(left + picture.width, surface.width);
    const int64_t last_y = std::min<int64_t>(top + picture.height, surface.height);
    for (int64_t row = first_y; row < last_y; ++row)
        for (int64_t column = first_x; column < last_x; ++column) {
            const uint8_t* from =
                picture.rgba.data() +
                (static_cast<std::size_t>(row - top) * static_cast<std::size_t>(picture.width) +
                 static_cast<std::size_t>(column - left)) *
                    4;
            if (from[3] == 0)
                continue;
            uint8_t* to = surface.rgb.data() +
                          (static_cast<std::size_t>(row) * static_cast<std::size_t>(surface.width) +
                           static_cast<std::size_t>(column)) *
                              3;
            to[0] = from[0];
            to[1] = from[1];
            to[2] = from[2];
        }
}

void draw_widget(Surface& surface, const gui::Widget& widget, const Pictures& pictures) {
    if (widget.flags[0] == 0)
        return;
    const int32_t state = resting_state(widget);
    if (state >= 0) {
        const gui::Art& art = widget.states[static_cast<std::size_t>(state)].art;
        if (!art.file.empty()) {
            ++surface.pictured_widgets;
            const Picture* picture = pictures ? pictures(art) : nullptr;
            if (picture == nullptr)
                ++surface.missing_pictures;
            else if (art.kind == art_kind::bottom_right)
                draw(
                    surface,
                    *picture,
                    int64_t{widget.x} + widget.width - picture->width,
                    int64_t{widget.y} + widget.height - picture->height
                );
            else
                draw(surface, *picture, widget.x, widget.y);
        }
    }
    for (const auto& child : widget.children)
        draw_widget(surface, child, pictures);
}

} // namespace

int32_t resting_state(const gui::Widget& widget) noexcept {
    const std::size_t states = widget.states.size();
    if (states == 0)
        return -1;
    if (widget.type == gui::type::checkbox && states == kCheckboxStates)
        return kCheckboxResting;
    if (states == kThreeStates)
        return static_cast<int32_t>(kThreeStates - 1);
    return static_cast<int32_t>(states - 1);
}

base::bytes::Decoded<Surface>
render(const gui::Widget& layout, const Pictures& pictures, int32_t width, int32_t height) {
    if (width < 1 || height < 1 || width > limit::side || height > limit::side)
        return DecodeError{
            DecodeCode::out_of_range, 0, "screen surface size is outside the limits"
        };
    Surface surface;
    surface.width = width;
    surface.height = height;
    surface.rgb.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3, 0);
    draw_widget(surface, layout, pictures);
    return surface;
}

} // namespace oa::present::kingdoms_screen
