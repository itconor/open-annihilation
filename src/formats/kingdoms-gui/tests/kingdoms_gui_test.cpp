// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

// The TA: Kingdoms layout file: a screen written here with a label, a
// button and a frame that holds a list and a cycle button, every value of
// which is read back; strings with spaces in them;
// and the files that must be refused.

#include "oa/formats/kingdoms_gui.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace gui = oa::formats::kingdoms_gui;
using oa::base::bytes::DecodeCode;

namespace {

void require(bool condition, std::string_view message) {
    if (!condition)
        throw std::runtime_error(std::string(message));
}

/// Parses a file given as text.
auto parse(std::string_view text) {
    return gui::parse(
        std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(text.data()), text.size())
    );
}

DecodeCode error_of(std::string_view text) {
    const auto parsed = parse(text);
    return parsed.ok() ? DecodeCode::none : parsed.error.code;
}

// A screen as the game writes one: lines ending CR LF, a space after every
// value, a blank line between widgets.
constexpr std::string_view kScreen =
    "2 1 \r\n"
    "2 0 0 640 480 1 1 0 0 \r\n"
    "3 255 48 48 48 \r\n"
    "1 11 cursors.gaf 12 cursornormal \r\n"
    "1 0 \r\n"
    "8 MainMenu 1 2 \r\n"
    "2 \r\n"
    "1 14 MainScreen.gaf 6 MainBG 0 9 \r\n"
    "1 14 MainScreen.gaf 6 MainBG 1 9 \r\n"
    "2 \r\n"
    "2 0 0 2 0 0 2 \r\n"
    "1 0 \r\n"
    "1 0 \r\n"
    "2 0 24 #Enter#Play#Esc#Previous \r\n"
    "3 \r\n"
    "\r\n"
    // A label whose font name holds spaces and brackets.
    "19 1 \r\n"
    "1 \r\n"
    "2 174 408 295 14 1 0 0 0 \r\n"
    "3 255 255 255 255 \r\n"
    "1 0 0 \r\n"
    "1 26 times new roman (100b).gaf \r\n"
    "7 Version 1 2 \r\n"
    "2 \r\n"
    "1 0 0 0 0 \r\n"
    "1 0 0 0 0 \r\n"
    "2 \r\n"
    "2 1 7 Version 2 2 11 Version two 2 \r\n"
    "1 0 \r\n"
    "1 0 \r\n"
    "2 0 0 \r\n"
    "0 \r\n"
    "\r\n"
    // A button: three states, each with a picture, a caption and a sound.
    "4 1 \r\n"
    "1 \r\n"
    "2 441 209 39 52 1 1 1 0 \r\n"
    "3 0 0 0 0 \r\n"
    "1 0 0 \r\n"
    "1 0 \r\n"
    "2 Ok 2 3 \r\n"
    "3 \r\n"
    "1 19 genericdialogue.gaf 9 OkButtons 0 9 \r\n"
    "1 19 genericdialogue.gaf 9 OkButtons 1 9 \r\n"
    "1 19 genericdialogue.gaf 9 OkButtons 5 18 \r\n"
    "3 \r\n"
    "2 0 0 2 0 4 Exit 2 0 1   3 \r\n"
    "1 7 Default \r\n"
    "1 6 ok.wav \r\n"
    "1 0 \r\n"
    "2 0 16 Play the Machine \r\n"
    "0 \r\n"
    "\r\n"
    // A frame holding a list and a cycle button: types that write numbers
    // of their own ahead of the shared part, over several lines.
    "9 1 \r\n"
    "1 \r\n"
    "2 10 20 30 40 0 0 0 0 \r\n"
    "3 255 255 255 255 \r\n"
    "1 0 0 \r\n"
    "1 0 \r\n"
    "0 0 0 \r\n"
    "0 \r\n"
    "0 \r\n"
    "\r\n"
    "0 \r\n"
    "2 0 0 \r\n"
    "2 \r\n"
    "\r\n"
    "15 2 3 255 0 0 255 \r\n"
    "\r\n"
    "0 98 0 0 \r\n"
    "1 \r\n"
    "2 65 274 516 88 1 0 0 0 \r\n"
    "3 0 0 0 0 \r\n"
    "1 0 0 \r\n"
    "1 0 \r\n"
    "8 UserChat 1 0 \r\n"
    "0 \r\n"
    "0 \r\n"
    "0 \r\n"
    "2 0 0 \r\n"
    "0 \r\n"
    "\r\n"
    "18 1 2 -1 \r\n"
    "1 \r\n"
    "2 -5 61 50 20 1 0 0 0 \r\n"
    "3 0 0 0 0 \r\n"
    "1 0 0 \r\n"
    "1 0 \r\n"
    "10 PlayerTeam 2 1 \r\n"
    "1 \r\n"
    "1 0 0 0 0 \r\n"
    "1 \r\n"
    "2 0 6 Team 1 1 \r\n"
    "1 0 \r\n"
    "2 0 21 Click to create teams \r\n"
    "0";

void reads_every_value() {
    const auto parsed = parse(kScreen);
    require(parsed.ok(), "the screen parses");
    const gui::Widget& screen = *parsed.value;
    require(gui::widget_count(screen) == 6, "six widgets");
    require(screen.type == gui::type::screen && screen.type_fields.empty(), "screen type");
    require(screen.x == 0 && screen.y == 0, "screen place");
    require(screen.width == 640 && screen.height == 480, "screen size");
    require(screen.flags == std::array<int32_t, 4>({1, 1, 0, 0}), "screen flags");
    require(screen.colour == std::array<int32_t, 4>({255, 48, 48, 48}), "screen colour");
    require(screen.cursor.file == "cursors.gaf", "cursor file");
    require(screen.cursor.entry == "cursornormal", "cursor entry");
    require(screen.font.empty() && screen.name == "MainMenu", "screen font and name");
    require(screen.behaviour == 1 && screen.states.size() == 2, "screen states");
    require(screen.states[1].art.file == "MainScreen.gaf", "art file");
    require(screen.states[1].art.entry == "MainBG", "art entry");
    require(screen.states[1].art.frame == 1 && screen.states[1].art.kind == 9, "art frame");
    require(screen.states[0].caption.text.empty() && screen.states[0].sound.empty(), "no caption");
    require(screen.help.text == "#Enter#Play#Esc#Previous", "screen keys");
    require(screen.children.size() == 3, "three children");

    const gui::Widget& label = screen.children[0];
    require(label.type == gui::type::label, "label type");
    require(label.type_fields == std::vector<int32_t>({1}), "label fields");
    require(label.font == "times new roman (100b).gaf", "a font name with spaces");
    require(label.cursor.file.empty() && label.cursor.entry.empty(), "no cursor");
    require(label.states[0].art.file.empty() && label.states[0].art.kind == 0, "no picture");
    require(label.states[0].caption.alignment == 1, "caption alignment");
    require(label.states[0].caption.text == "Version", "caption");
    require(label.states[1].caption.alignment == 2, "second alignment");
    require(label.states[1].caption.text == "Version two", "a caption with a space");
    require(label.children.empty(), "label has no children");

    const gui::Widget& button = screen.children[1];
    require(button.type == gui::type::button && button.name == "Ok", "button");
    require(button.flags == std::array<int32_t, 4>({1, 1, 1, 0}), "button flags");
    require(button.behaviour == 2 && button.states.size() == 3, "button states");
    require(button.states[2].art.frame == 5 && button.states[2].art.kind == 18, "third picture");
    require(button.states[0].caption.text.empty(), "first caption empty");
    require(button.states[1].caption.text == "Exit", "second caption");
    require(button.states[2].caption.text == " ", "a caption that is one space");
    require(button.states[0].sound == "Default" && button.states[1].sound == "ok.wav", "sounds");
    require(button.states[2].sound.empty(), "no third sound");
    require(button.help.text == "Play the Machine", "help text");

    const gui::Widget& frame = screen.children[2];
    require(frame.type == gui::type::frame && frame.name.empty(), "a frame with no name");
    require(frame.states.empty() && frame.flags[0] == 0, "a frame with no states");
    require(frame.children.size() == 2, "frame children");
    const gui::Widget& list = frame.children[0];
    require(list.type == gui::type::list, "list type");
    require(
        list.type_fields == std::vector<int32_t>({2, 3, 255, 0, 0, 255, 0, 98, 0, 0}),
        "list fields over three lines"
    );
    require(list.name == "UserChat" && list.width == 516, "list");
    const gui::Widget& cycle = frame.children[1];
    require(cycle.type_fields == std::vector<int32_t>({1, 2, -1}), "a negative field");
    require(cycle.x == -5, "a negative place");
    require(cycle.states[0].caption.text == "Team 1", "cycle caption");
    require(cycle.help.text == "Click to create teams", "cycle help");

    // The same file with plain line feeds and tabs reads the same.
    std::string plain;
    for (const char letter : kScreen)
        if (letter != '\r')
            plain.push_back(letter);
    const auto again = parse(plain);
    require(again.ok() && gui::widget_count(*again.value) == 6, "line feeds alone");
}

void counts_fields() {
    require(gui::type_field_count(gui::type::dialogue) == 0, "dialogue fields");
    require(gui::type_field_count(gui::type::list) == 10, "list fields");
    require(gui::type_field_count(gui::type::text_view) == 24, "text view fields");
    require(gui::type_field_count(3) == -1 && gui::type_field_count(-1) == -1, "unknown types");
}

// The smallest widget: a dialogue with no states and no children.
constexpr std::string_view kSmall =
    "1 1 2 0 0 10 10 1 0 0 0 3 0 0 0 0 1 0 0 1 0 0 0 0 0 0 0 2 0 0 0";

/// Returns kSmall with one piece replaced.
std::string changed(std::string_view from, std::string_view to) {
    std::string text(kSmall);
    const auto at = text.find(from);
    require(at != std::string::npos, "the piece to change is there");
    text.replace(at, from.size(), to);
    return text;
}

void refuses() {
    require(error_of(kSmall) == DecodeCode::none, "the small widget parses");
    require(error_of("") == DecodeCode::truncated, "an empty file");
    require(error_of("  \r\n ") == DecodeCode::truncated, "white space alone");
    // Every cut-short prefix is refused, as truncated or as malformed where
    // the cut falls inside a part.
    for (std::size_t size = 0; size < kSmall.size() - 1; ++size)
        require(error_of(kSmall.substr(0, size)) != DecodeCode::none, "a cut-short file");

    require(error_of(changed("1 1 2", "3 1 2")) == DecodeCode::unsupported_version, "type 3");
    require(error_of(changed("1 1 2", "1 2 2")) == DecodeCode::malformed, "shared part tag");
    require(error_of(changed("1 2 0 0 10", "1 4 0 0 10")) == DecodeCode::malformed, "rectangle");
    require(error_of(changed(" 3 0 0 0 0", " 5 0 0 0 0")) == DecodeCode::malformed, "colour tag");
    require(error_of(changed("10 10", "10 ten")) == DecodeCode::malformed, "text for a number");
    require(error_of(changed("10 10", "10 1x")) == DecodeCode::malformed, "a number that runs on");
    require(error_of(changed("10 10", "10 99999999999")) == DecodeCode::malformed, "a long number");
    require(error_of(changed("10 10", "10 4294967296")) == DecodeCode::malformed, "past 32 bits");
    require(error_of(std::string(kSmall) + " 7") == DecodeCode::malformed, "bytes after");
    require(error_of(std::string(kSmall) + " \r\n\r\n") == DecodeCode::none, "blank lines after");

    // Strings: a length the text is longer or shorter than, one past the
    // file, a negative one and one over the limit.
    const std::string named = changed("1 0 0 0 0 0 0 0 2", "1 0 4 Name 0 0 0 0 0 2");
    require(error_of(named) == DecodeCode::none, "a named widget parses");
    require(
        error_of(changed("1 0 0 0 0 0 0 0 2", "1 0 3 Name 0 0 0 0 0 2")) == DecodeCode::malformed,
        "a string longer than its length"
    );
    require(
        error_of(changed("1 0 0 0 0 0 0 0 2", "1 0 4  Name 0 0 0 0 0 2")) == DecodeCode::malformed,
        "two spaces before a string"
    );
    require(
        error_of(changed("1 0 0 0 0 0 0 0 2", "1 0 4\tName 0 0 0 0 0 2")) == DecodeCode::malformed,
        "a tab before a string"
    );
    require(
        error_of("1 1 2 0 0 10 10 1 0 0 0 3 0 0 0 0 1 900 abc") == DecodeCode::malformed, "past"
    );
    require(
        error_of(changed("1 0 0 0 0 0 0 0 2", "1 0 -1 0 0 0 0 0 2")) == DecodeCode::malformed, "-1"
    );
    require(
        error_of(changed("1 0 0 0 0 0 0 0 2", "1 0 4097 x 0 0 0 0 0 2")) ==
            DecodeCode::limit_exceeded,
        "a string over the limit"
    );

    // State lists of different lengths, and too many states.
    require(
        error_of(changed("1 0 0 0 0 0 0 0 2 0 0 0", "1 0 0 0 1 0 0 0 2 0 0 0")) ==
            DecodeCode::malformed,
        "one state but no pictures"
    );
    require(
        error_of(changed("1 0 0 0 0 0 0 0 2 0 0 0", "1 0 0 0 257 0 0 0 2 0 0 0")) ==
            DecodeCode::limit_exceeded,
        "too many states"
    );

    // More children than the file holds, and widgets nested past the limit.
    require(error_of(changed("2 0 0 0", "2 0 0 2")) == DecodeCode::truncated, "missing children");
    std::string deep;
    const std::string parent(kSmall.substr(0, kSmall.size() - 1));
    for (std::size_t level = 0; level <= gui::limit::depth + 1; ++level)
        deep += parent + "1 ";
    require(error_of(deep) == DecodeCode::limit_exceeded, "nesting past the limit");
}

} // namespace

int main() {
    try {
        reads_every_value();
        counts_fields();
        refuses();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "kingdoms gui format: ok\n";
    return 0;
}
