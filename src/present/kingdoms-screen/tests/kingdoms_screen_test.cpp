// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

// A TA: Kingdoms screen drawn from a layout and pictures made here: which
// state each widget rests in, where a picture of each kind lands, the order
// widgets are drawn in, pixels left undrawn, clipping, hidden widgets, the
// pictures counted as missing and the sizes refused; and captions: how a
// line is measured with tracking and kerning, where it lands for each
// alignment, a font's own colours and a tinted one, and a missing font.

#include "oa/present/kingdoms_screen.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace screen = oa::present::kingdoms_screen;
namespace gui = oa::formats::kingdoms_gui;
using oa::base::bytes::DecodeCode;

namespace {

void require(bool condition, std::string_view message) {
    if (!condition)
        throw std::runtime_error(std::string(message));
}

/// Makes a picture of one colour; a `hole` leaves its top left pixel undrawn.
screen::Picture picture(int32_t width, int32_t height, uint32_t rgb, bool hole = false) {
    screen::Picture made;
    made.width = width;
    made.height = height;
    for (int32_t at = 0; at < width * height; ++at) {
        made.rgba.push_back(static_cast<uint8_t>(rgb >> 16U));
        made.rgba.push_back(static_cast<uint8_t>(rgb >> 8U));
        made.rgba.push_back(static_cast<uint8_t>(rgb));
        made.rgba.push_back(hole && at == 0 ? 0 : 255);
    }
    return made;
}

/// Makes a widget of `states` states that name `file`, each its own frame.
gui::Widget widget(
    int32_t type,
    int32_t x,
    int32_t y,
    int32_t width,
    int32_t height,
    std::size_t states,
    const std::string& file,
    int32_t kind = screen::art_kind::top_left
) {
    gui::Widget made;
    made.type = type;
    made.x = x;
    made.y = y;
    made.width = width;
    made.height = height;
    made.flags = {1, 0, 0, 0};
    made.states.resize(states);
    for (std::size_t state = 0; state < states; ++state)
        if (!file.empty())
            made.states[state].art = {file, "entry", static_cast<int32_t>(state), kind};
    return made;
}

uint32_t pixel(const screen::Surface& surface, int32_t x, int32_t y) {
    const std::size_t at = (static_cast<std::size_t>(y) * static_cast<std::size_t>(surface.width) +
                            static_cast<std::size_t>(x)) *
                           3;
    return static_cast<uint32_t>(surface.rgb[at]) << 16U |
           static_cast<uint32_t>(surface.rgb[at + 1]) << 8U | surface.rgb[at + 2];
}

void rests() {
    require(screen::resting_state(widget(gui::type::frame, 0, 0, 1, 1, 0, "")) == -1, "no states");
    require(screen::resting_state(widget(gui::type::screen, 0, 0, 1, 1, 2, "")) == 1, "a screen");
    require(screen::resting_state(widget(gui::type::button, 0, 0, 1, 1, 3, "")) == 2, "a button");
    require(
        screen::resting_state(widget(gui::type::scrollbar, 0, 0, 1, 1, 3, "")) == 2, "a scrollbar"
    );
    require(
        screen::resting_state(widget(gui::type::checkbox, 0, 0, 1, 1, 5, "")) == 3, "a checkbox"
    );
    require(
        screen::resting_state(widget(gui::type::cycle_button, 0, 0, 1, 1, 7, "")) == 6,
        "a cycling button"
    );
    require(screen::resting_state(widget(gui::type::label, 0, 0, 1, 1, 1, "")) == 0, "one state");
}

void draws() {
    constexpr uint32_t back = 0x101010;
    constexpr uint32_t up = 0x00ff00;
    constexpr uint32_t pressed = 0xff0000;
    constexpr uint32_t tall = 0x0000ff;
    constexpr uint32_t over = 0xffff00;
    constexpr uint32_t edge = 0xff00ff;

    // A screen of 20 by 16 whose background is its second state's picture.
    gui::Widget layout = widget(gui::type::screen, 0, 0, 20, 16, 2, "back.gaf");
    // A button at (2, 3): its released picture has a hole at its corner.
    layout.children.push_back(widget(gui::type::button, 2, 3, 4, 4, 3, "button.gaf"));
    // A picture of kind 18, smaller than its widget: it sits at the
    // widget's bottom right.
    layout.children.push_back(
        widget(gui::type::button, 8, 2, 6, 10, 3, "tall.gaf", screen::art_kind::bottom_right)
    );
    // A frame with a child drawn over the button's corner, after it.
    gui::Widget frame = widget(gui::type::frame, 0, 0, 20, 16, 0, "");
    frame.children.push_back(widget(gui::type::label, 5, 6, 2, 2, 2, "over.gaf"));
    // A hidden widget, and its child, are not drawn or counted.
    gui::Widget hidden = widget(gui::type::frame, 0, 0, 20, 16, 2, "hidden.gaf");
    hidden.flags[0] = 0;
    hidden.children.push_back(widget(gui::type::label, 0, 0, 2, 2, 2, "hidden.gaf"));
    frame.children.push_back(hidden);
    // A widget whose picture is not supplied, and one that names none.
    frame.children.push_back(widget(gui::type::label, 0, 0, 2, 2, 2, "absent.gaf"));
    frame.children.push_back(widget(gui::type::label, 0, 0, 2, 2, 2, ""));
    layout.children.push_back(frame);
    // A picture that reaches past the right and bottom edges, and one past
    // the top left, are clipped.
    layout.children.push_back(widget(gui::type::label, 18, 14, 4, 4, 2, "edge.gaf"));
    layout.children.push_back(widget(gui::type::label, -2, -1, 4, 4, 2, "edge.gaf"));

    const std::map<std::pair<std::string, int32_t>, screen::Picture> made{
        {{"back.gaf", 0}, picture(20, 16, 0x777777)},
        {{"back.gaf", 1}, picture(20, 16, back)},
        {{"button.gaf", 1}, picture(4, 4, pressed)},
        {{"button.gaf", 2}, picture(4, 4, up, true)},
        {{"tall.gaf", 2}, picture(3, 4, tall)},
        {{"over.gaf", 1}, picture(2, 2, over)},
        {{"hidden.gaf", 1}, picture(20, 16, 0xffffff)},
        {{"edge.gaf", 1}, picture(4, 4, edge)},
    };
    std::vector<std::string> asked;
    const screen::Pictures pictures = [&](const gui::Art& art) -> const screen::Picture* {
        asked.push_back(art.file);
        const auto found = made.find({art.file, art.frame});
        return found == made.end() ? nullptr : &found->second;
    };

    const auto rendered = screen::render(layout, pictures, {}, 20, 16);
    require(rendered.ok(), "the screen renders");
    const screen::Surface& surface = *rendered.value;
    require(surface.width == 20 && surface.height == 16, "surface size");
    require(surface.rgb.size() == 20U * 16U * 3U, "surface bytes");

    require(pixel(surface, 10, 0) == back, "the background is the second state's picture");
    require(pixel(surface, 3, 3) == up, "the button rests in its third state");
    require(pixel(surface, 2, 3) == back, "an undrawn pixel leaves what is beneath");
    require(pixel(surface, 5, 6) == over, "a later widget draws over an earlier one");
    require(pixel(surface, 4, 5) == up, "the earlier widget shows beside it");
    // The widget is 6 by 10 at (8, 2); the picture, 3 by 4, lies at (11, 8).
    require(pixel(surface, 11, 8) == tall && pixel(surface, 13, 11) == tall, "bottom right");
    require(pixel(surface, 10, 8) == back && pixel(surface, 11, 7) == back, "and nowhere else");
    require(pixel(surface, 8, 2) == back, "not at the widget's top left");
    require(pixel(surface, 19, 15) == edge && pixel(surface, 18, 14) == edge, "clipped");
    require(pixel(surface, 0, 0) == edge && pixel(surface, 1, 2) == edge, "clipped at the left");
    require(pixel(surface, 2, 0) == back && pixel(surface, 0, 3) == back, "clipped to its size");

    require(surface.pictured_widgets == 7, "seven shown widgets name a picture");
    require(surface.missing_pictures == 1, "one picture is missing");
    for (const auto& file : asked)
        require(file != "hidden.gaf", "a hidden widget's picture is not asked for");

    // A smaller surface clips everything; no source of pictures draws black.
    const auto small = screen::render(layout, pictures, {}, 3, 4);
    require(small.ok() && small.value->rgb.size() == 3U * 4U * 3U, "a small surface");
    require(pixel(*small.value, 2, 3) == back, "the hole shows on the small surface");
    const auto bare = screen::render(layout, {}, {}, 20, 16);
    require(bare.ok() && bare.value->missing_pictures == 7, "no pictures");
    for (const auto byte : bare.value->rgb)
        require(byte == 0, "no pictures is black");

    // A picture whose pixels do not match its size is not drawn.
    screen::Picture lying = picture(20, 16, 0xffffff);
    lying.rgba.resize(8);
    const auto cut = screen::render(
        layout, [&](const gui::Art&) -> const screen::Picture* { return &lying; }, {}, 20, 16
    );
    require(cut.ok(), "a short picture renders");
    for (const auto byte : cut.value->rgb)
        require(byte == 0, "a short picture is not drawn");

    const auto refused = [&](int32_t width, int32_t height) {
        const auto result = screen::render(layout, pictures, {}, width, height);
        return !result.ok() && result.error.code == DecodeCode::out_of_range;
    };
    require(refused(0, 16) && refused(20, 0) && refused(-1, 16), "empty sizes");
    require(refused(screen::limit::side + 1, 16), "too wide");
    require(refused(20, screen::limit::side + 1), "too tall");
}

/// Makes a glyph that is a filled box of one colour.
screen::Glyph
glyph(int32_t width, int32_t height, int32_t origin_x, int32_t origin_y, uint32_t rgb) {
    screen::Glyph made;
    made.width = width;
    made.height = height;
    made.origin_x = origin_x;
    made.origin_y = origin_y;
    for (int32_t at = 0; at < width * height; ++at) {
        made.rgba.push_back(static_cast<uint8_t>(rgb >> 16U));
        made.rgba.push_back(static_cast<uint8_t>(rgb >> 8U));
        made.rgba.push_back(static_cast<uint8_t>(rgb));
        made.rgba.push_back(255);
    }
    return made;
}

void writes() {
    constexpr uint32_t ink = 0xaa5500;
    // A font of three characters: 'A' 3 wide standing 4 above the baseline,
    // 'g' 2 wide that hangs 1 below it, and '1' 2 wide drawn 1 to the right
    // of the pen.
    screen::Font font;
    font.glyphs.resize(128);
    font.glyphs['A'] = glyph(3, 4, 0, 4, ink);
    font.glyphs['g'] = glyph(2, 3, 0, 2, ink);
    font.glyphs['1'] = glyph(2, 4, -1, 4, ink);
    font.tracking = 1;
    font.numeral_tracking = 2;
    font.kerning[{'A', 'g'}] = -1;

    require(screen::text_width(font, "") == 0, "no text is no width");
    require(screen::text_width(font, "A") == 4, "a width and the tracking");
    require(screen::text_width(font, "AA") == 8, "two characters");
    require(screen::text_width(font, "Ag") == 6, "a kerned pair");
    require(screen::text_width(font, "gA") == 7, "the pair the other way is not kerned");
    require(screen::text_width(font, "1") == 5, "a digit takes the numeral tracking too");
    require(screen::text_width(font, "A\xff") == 4, "a character the font lacks");

    const auto label = [](int32_t alignment, std::string_view text) {
        gui::Widget made = widget(gui::type::label, 4, 2, 20, 10, 2, "");
        made.font = "font.gaf";
        made.colour = {255, 0x11, 0x22, 0x33};
        made.states[0].caption = {alignment, "not this one"};
        made.states[1].caption = {alignment, std::string(text)};
        return made;
    };
    const screen::Fonts fonts = [&](std::string_view file) -> const screen::Font* {
        return file == "font.gaf" ? &font : nullptr;
    };
    const auto drawn = [&](const gui::Widget& made) {
        const auto rendered = screen::render(made, {}, fonts, 30, 16);
        require(rendered.ok(), "a caption renders");
        return *rendered.value;
    };

    // The widget is 20 by 10 at (4, 2). Capitals stand 4 high, so the
    // baseline is row 2 + (10 + 4) / 2 = 9: 'A' fills rows 5 to 8.
    // "Ag" is 6 wide: centred, the pen starts at 4 + (20 - 6) / 2 = 11.
    const screen::Surface centred = drawn(label(0, "Ag"));
    require(centred.captioned_widgets == 1 && centred.missing_fonts == 0, "one caption");
    require(pixel(centred, 11, 5) == ink && pixel(centred, 13, 8) == ink, "A, centred");
    require(pixel(centred, 10, 5) == 0 && pixel(centred, 11, 4) == 0, "nothing before or above");
    require(pixel(centred, 11, 9) == 0, "A stops at the baseline");
    // 'g' follows 3 + 1 - 1 = 3 on, at column 14, rows 7 to 9.
    require(pixel(centred, 14, 7) == ink && pixel(centred, 15, 9) == ink, "g hangs below");
    require(pixel(centred, 14, 6) == 0 && pixel(centred, 16, 8) == 0, "g's box");

    const screen::Surface left = drawn(label(1, "A"));
    require(pixel(left, 4, 5) == ink && pixel(left, 6, 8) == ink && pixel(left, 7, 5) == 0, "left");
    // "A" is 4 wide with its tracking: at the right the pen starts at 20.
    const screen::Surface right = drawn(label(2, "A"));
    require(pixel(right, 20, 5) == ink && pixel(right, 22, 8) == ink, "right");
    require(pixel(right, 19, 5) == 0 && pixel(right, 23, 5) == 0, "right, and no wider");
    // A glyph whose origin is left of its picture is drawn right of the pen.
    const screen::Surface digit = drawn(label(1, "1"));
    require(pixel(digit, 5, 5) == ink && pixel(digit, 6, 8) == ink && pixel(digit, 4, 5) == 0, "1");

    // A tinted font takes the widget's colour.
    font.tinted = true;
    const screen::Surface tinted = drawn(label(1, "A"));
    require(pixel(tinted, 4, 5) == 0x112233, "a tinted font is drawn in the widget's colour");
    font.tinted = false;

    // A caption is drawn over the widget's picture, and clipped.
    gui::Widget over = label(1, "A");
    over.states[1].art = {"back.gaf", "entry", 1, screen::art_kind::top_left};
    const screen::Picture back = picture(20, 10, 0x404040);
    const auto both = screen::render(
        over, [&](const gui::Art&) -> const screen::Picture* { return &back; }, fonts, 30, 16
    );
    require(both.ok() && pixel(*both.value, 4, 5) == ink, "the caption is over the picture");
    require(pixel(*both.value, 8, 5) == 0x404040, "the picture shows beside it");
    gui::Widget low = label(1, "A");
    low.y = 9;
    const auto clipped = screen::render(low, {}, fonts, 30, 14);
    require(clipped.ok() && pixel(*clipped.value, 4, 13) == ink, "a caption clipped at the foot");

    // No caption, no font named, a font not supplied and no fonts at all.
    require(drawn(label(0, "")).captioned_widgets == 0, "an empty caption is not counted");
    gui::Widget unnamed = label(0, "A");
    unnamed.font.clear();
    require(drawn(unnamed).captioned_widgets == 0, "a widget that names no font");
    gui::Widget absent = label(0, "A");
    absent.font = "other.gaf";
    const screen::Surface missing = drawn(absent);
    require(missing.captioned_widgets == 1 && missing.missing_fonts == 1, "a missing font");
    const auto none = screen::render(label(0, "A"), {}, {}, 30, 16);
    require(none.ok() && none.value->captioned_widgets == 0, "no fonts draws no captions");
    for (const auto byte : none.value->rgb)
        require(byte == 0, "and leaves the surface black");
}

} // namespace

int main() {
    try {
        rests();
        draws();
        writes();
    } catch (const std::exception& error) {
        std::cerr << "kingdoms-screen: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
