// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

// A reader of the screen layout files of TA: Kingdoms (guis/*.gui). They
// share a name and a purpose with Total Annihilation's, and nothing else: a
// Kingdoms file is one widget and the widgets inside it, written as decimal
// numbers and counted strings with white space between them.
//
// What each widget type is for, and what the numbers a type writes ahead of
// the part every widget shares mean, is known only in part; see the README.
// The reader keeps those numbers as they are written.
#pragma once

#include "oa/base/bytes.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace oa::formats::kingdoms_gui {

namespace limit {
/// Most bytes of a file that is read.
inline constexpr std::size_t input_bytes = 16U * 1024U * 1024U;
/// Most widgets of a file.
inline constexpr std::size_t widgets = 65536;
/// Deepest a widget lies inside others.
inline constexpr std::size_t depth = 64;
/// Most states of a widget.
inline constexpr std::size_t states = 256;
/// Most bytes of a string.
inline constexpr std::size_t string_bytes = 4096;
} // namespace limit

// The widget types the game's files use, by the number that opens a widget.
// The names are what the files' own widget names and the game's screens
// suggest; none is the game's.
namespace type {
inline constexpr int32_t dialogue = 1;
inline constexpr int32_t screen = 2;
inline constexpr int32_t button = 4;
inline constexpr int32_t checkbox = 5;
inline constexpr int32_t text_entry = 7;
inline constexpr int32_t frame = 9;
inline constexpr int32_t scrollbar = 12;
inline constexpr int32_t scrollbar_button = 14;
inline constexpr int32_t list = 15;
inline constexpr int32_t gauge = 16;
inline constexpr int32_t radio_button = 17;
inline constexpr int32_t cycle_button = 18;
inline constexpr int32_t label = 19;
inline constexpr int32_t text_view = 21;
} // namespace type

// A picture of a widget: a frame of an entry of an animation file.
struct Art {
    // Empty for no picture.
    std::string file;
    std::string entry;
    int32_t frame = 0;
    // 9 or 18 beside every picture the game's files name, 0 beside none.
    int32_t kind = 0;
};

struct Text {
    // 0, 1 or 2 in nearly every file; 0 beside every empty text.
    int32_t alignment = 0;
    std::string text;
};

// One of the states a widget shows: its picture, its caption and the sound
// played with it. A button's three are disabled, pressed and released.
struct State {
    Art art;
    Text caption;
    std::string sound;
};

struct Widget {
    int32_t type = 0;
    // The numbers the type writes ahead of the shared part: a version, then
    // the type's own settings. Empty for a dialogue and a screen.
    std::vector<int32_t> type_fields;
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;
    // The four numbers that follow the rectangle; each is 0 or 1 in the
    // game's files, the first nearly always 1.
    std::array<int32_t, 4> flags{};
    // Four numbers of 0 to 255. Opaque white is 255 255 255 255, so one end
    // is alpha; which is not established.
    std::array<int32_t, 4> colour{};
    Art cursor;
    std::string font;
    std::string name;
    // 0 to 3 in the game's files.
    int32_t behaviour = 0;
    std::vector<State> states;
    Text help;
    std::vector<Widget> children;
};

/// Returns how many numbers a widget type writes ahead of the shared part.
///
/// @param widget_type the number that opens a widget
/// @return the count, zero included; or -1 for a type the reader does not know
[[nodiscard]] int type_field_count(int32_t widget_type) noexcept;

/// Counts a widget and every widget inside it.
///
/// @param widget the widget
/// @return one more than the count of its children's
[[nodiscard]] std::size_t widget_count(const Widget& widget) noexcept;

/// Decodes a layout file.
///
/// The file is one widget: a number for its type, the numbers that type
/// writes, then the part every widget shares, ending with a count of
/// children that follow in the same form. A string is its length in bytes, a
/// single space and that many bytes, or a length of zero alone. Each part
/// opens with a fixed number that the reader checks.
///
/// @param bytes the whole file
/// @return the widget; or, at its file offset, limit_exceeded for a file,
///         string, state count, widget count or depth over limit's,
///         truncated for a file that ends inside a widget,
///         unsupported_version for a widget type the reader does not know,
///         or malformed for a number that is not one, a part that does not
///         open with its number, a string that runs past the file, state
///         lists of different lengths, or bytes after the widget
[[nodiscard]] base::bytes::Decoded<Widget> parse(std::span<const uint8_t> bytes);

} // namespace oa::formats::kingdoms_gui
