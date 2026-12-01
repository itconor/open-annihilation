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
constexpr int32_t kAlignLeft = 1;
constexpr int32_t kAlignRight = 2;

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

[[nodiscard]] const Glyph* glyph_of(const Font& font, uint8_t character) noexcept {
    return character < font.glyphs.size() ? &font.glyphs[character] : nullptr;
}

/// Returns how far the pen moves after `character` when `next` follows it;
/// `next` is negative at the end of the text.
[[nodiscard]] int32_t advance(const Font& font, uint8_t character, int next) noexcept {
    const Glyph* glyph = glyph_of(font, character);
    if (glyph == nullptr)
        return 0;
    int32_t step = glyph->width + font.tracking;
    if (character >= '0' && character <= '9')
        step += font.numeral_tracking;
    if (next >= 0) {
        const auto pair = font.kerning.find({character, static_cast<uint8_t>(next)});
        if (pair != font.kerning.end())
            step += pair->second;
    }
    return step;
}

/// Returns the rows a capital letter stands above the baseline: the most of
/// the font's capitals, or of every character in a font with no capitals.
[[nodiscard]] int32_t capital_height(const Font& font) noexcept {
    int32_t height = 0;
    for (uint8_t character = 'A'; character <= 'Z'; ++character)
        if (const Glyph* glyph = glyph_of(font, character))
            height = std::max(height, glyph->origin_y);
    if (height == 0)
        for (const auto& glyph : font.glyphs)
            height = std::max(height, glyph.origin_y);
    return height;
}

/// Copies the drawn pixels of a glyph onto the surface with its top left at
/// (x, y), clipped: in `tint` when given, else in the glyph's own colours.
void draw_glyph(Surface& surface, const Glyph& glyph, int64_t x, int64_t y, const uint8_t* tint) {
    if (glyph.width <= 0 || glyph.height <= 0 ||
        glyph.rgba.size() !=
            static_cast<std::size_t>(glyph.width) * static_cast<std::size_t>(glyph.height) * 4)
        return;
    const int64_t first_x = std::max<int64_t>(x, 0);
    const int64_t first_y = std::max<int64_t>(y, 0);
    const int64_t last_x = std::min<int64_t>(x + glyph.width, surface.width);
    const int64_t last_y = std::min<int64_t>(y + glyph.height, surface.height);
    for (int64_t row = first_y; row < last_y; ++row)
        for (int64_t column = first_x; column < last_x; ++column) {
            const uint8_t* from = glyph.rgba.data() + (static_cast<std::size_t>(row - y) *
                                                           static_cast<std::size_t>(glyph.width) +
                                                       static_cast<std::size_t>(column - x)) *
                                                          4;
            if (from[3] == 0)
                continue;
            const uint8_t* colour = tint != nullptr ? tint : from;
            uint8_t* to = surface.rgb.data() +
                          (static_cast<std::size_t>(row) * static_cast<std::size_t>(surface.width) +
                           static_cast<std::size_t>(column)) *
                              3;
            to[0] = colour[0];
            to[1] = colour[1];
            to[2] = colour[2];
        }
}

void draw_caption(
    Surface& surface, const gui::Widget& widget, const gui::Text& caption, const Font& font
) {
    const std::string_view text = caption.text;
    const int64_t width = text_width(font, text);
    int64_t pen = int64_t{widget.x} + (int64_t{widget.width} - width) / 2;
    if (caption.alignment == kAlignLeft)
        pen = widget.x;
    else if (caption.alignment == kAlignRight)
        pen = int64_t{widget.x} + widget.width - width;
    const int32_t capital = capital_height(font);
    const int64_t baseline = int64_t{widget.y} + (int64_t{widget.height} + capital) / 2;
    const uint8_t tint[3] = {
        static_cast<uint8_t>(std::clamp(widget.colour[1], 0, 255)),
        static_cast<uint8_t>(std::clamp(widget.colour[2], 0, 255)),
        static_cast<uint8_t>(std::clamp(widget.colour[3], 0, 255)),
    };
    for (std::size_t at = 0; at < text.size(); ++at) {
        const auto character = static_cast<uint8_t>(text[at]);
        const Glyph* glyph = glyph_of(font, character);
        if (glyph == nullptr)
            continue;
        draw_glyph(
            surface,
            *glyph,
            pen - glyph->origin_x,
            baseline - glyph->origin_y,
            font.tinted ? tint : nullptr
        );
        pen += advance(
            font, character, at + 1 < text.size() ? static_cast<uint8_t>(text[at + 1]) : -1
        );
    }
}

void draw_widget(
    Surface& surface, const gui::Widget& widget, const Pictures& pictures, const Fonts& fonts
) {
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
        const gui::Text& caption = widget.states[static_cast<std::size_t>(state)].caption;
        if (!caption.text.empty() && !widget.font.empty() && fonts) {
            ++surface.captioned_widgets;
            if (const Font* font = fonts(widget.font))
                draw_caption(surface, widget, caption, *font);
            else
                ++surface.missing_fonts;
        }
    }
    for (const auto& child : widget.children)
        draw_widget(surface, child, pictures, fonts);
}

} // namespace

int32_t text_width(const Font& font, std::string_view text) noexcept {
    int64_t width = 0;
    for (std::size_t at = 0; at < text.size(); ++at)
        width += advance(
            font,
            static_cast<uint8_t>(text[at]),
            at + 1 < text.size() ? static_cast<uint8_t>(text[at + 1]) : -1
        );
    return static_cast<int32_t>(std::clamp<int64_t>(width, INT32_MIN, INT32_MAX));
}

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

base::bytes::Decoded<Surface> render(
    const gui::Widget& layout,
    const Pictures& pictures,
    const Fonts& fonts,
    int32_t width,
    int32_t height
) {
    if (width < 1 || height < 1 || width > limit::side || height > limit::side)
        return DecodeError{
            DecodeCode::out_of_range, 0, "screen surface size is outside the limits"
        };
    Surface surface;
    surface.width = width;
    surface.height = height;
    surface.rgb.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3, 0);
    draw_widget(surface, layout, pictures, fonts);
    return surface;
}

} // namespace oa::present::kingdoms_screen
