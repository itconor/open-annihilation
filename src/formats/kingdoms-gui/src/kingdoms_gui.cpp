// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

#include "oa/formats/kingdoms_gui.hpp"

#include <optional>
#include <utility>

namespace oa::formats::kingdoms_gui {
namespace {

using base::bytes::DecodeCode;
using base::bytes::DecodeError;

// The number each part of a widget opens with.
constexpr int32_t kSharedTag = 1;
constexpr int32_t kRectangleTag = 2;
constexpr int32_t kColourTag = 3;
constexpr int32_t kArtTag = 1;
constexpr int32_t kNameTag = 1;
constexpr int32_t kTextTag = 2;

struct TypeFields {
    int32_t type{};
    int count{};
};

// How many numbers each type writes ahead of the shared part.
constexpr TypeFields kTypeFields[] = {
    {type::dialogue, 0},
    {type::screen, 0},
    {type::button, 1},
    {type::checkbox, 2},
    {type::text_entry, 6},
    {type::frame, 1},
    {type::scrollbar, 6},
    {type::scrollbar_button, 3},
    {type::list, 10},
    {type::gauge, 5},
    {type::radio_button, 1},
    {type::cycle_button, 3},
    {type::label, 1},
    {type::text_view, 24},
};

[[nodiscard]] bool blank(uint8_t byte) noexcept {
    return byte == ' ' || byte == '\t' || byte == '\r' || byte == '\n';
}

/// Reads numbers and counted strings off a file, keeping the first error.
class Reader {
  public:

    /// Starts at the first byte.
    explicit Reader(std::span<const uint8_t> bytes) noexcept : bytes_(bytes) {}

    /// Returns whether no read has failed.
    [[nodiscard]] bool ok() const noexcept { return error_.code == DecodeCode::none; }

    /// Returns the first failure.
    [[nodiscard]] const DecodeError& error() const noexcept { return error_; }

    /// Returns the offset of the next byte.
    [[nodiscard]] std::size_t offset() const noexcept { return at_; }

    /// Records a failure, unless one is already recorded.
    void fail(DecodeCode code, std::size_t offset, const char* message) noexcept {
        if (ok())
            error_ = DecodeError{code, offset, message};
    }

    /// Steps over white space and tells whether the file has ended.
    [[nodiscard]] bool at_end() noexcept {
        while (at_ < bytes_.size() && blank(bytes_[at_]))
            ++at_;
        return at_ == bytes_.size();
    }

    /// Reads a decimal number, with a minus sign or without.
    ///
    /// @return the number; zero once a read has failed
    [[nodiscard]] int32_t number() noexcept {
        if (!ok())
            return 0;
        if (at_end()) {
            fail(DecodeCode::truncated, at_, "layout file ends inside a widget");
            return 0;
        }
        const std::size_t start = at_;
        const bool negative = bytes_[at_] == '-';
        if (negative)
            ++at_;
        int64_t value = 0;
        std::size_t digits = 0;
        while (at_ < bytes_.size() && bytes_[at_] >= '0' && bytes_[at_] <= '9') {
            value = value * 10 + (bytes_[at_] - '0');
            ++at_;
            if (++digits > 10) {
                fail(DecodeCode::malformed, start, "layout number is too long");
                return 0;
            }
        }
        if (digits == 0 || (at_ < bytes_.size() && !blank(bytes_[at_])) || value > INT32_MAX) {
            fail(DecodeCode::malformed, start, "layout file holds text where a number belongs");
            return 0;
        }
        return static_cast<int32_t>(negative ? -value : value);
    }

    /// Reads a number that must be `tag`.
    void expect(int32_t tag, const char* message) noexcept {
        const std::size_t start = at_;
        if (number() != tag)
            fail(DecodeCode::malformed, start, message);
    }

    /// Reads a count of at most `most`.
    [[nodiscard]] std::size_t count(std::size_t most, const char* message) noexcept {
        const std::size_t start = at_;
        const int32_t value = number();
        if (!ok())
            return 0;
        if (value < 0) {
            fail(DecodeCode::malformed, start, "layout count is negative");
            return 0;
        }
        if (static_cast<std::size_t>(value) > most) {
            fail(DecodeCode::limit_exceeded, start, message);
            return 0;
        }
        return static_cast<std::size_t>(value);
    }

    /// Reads a string: its length, one space and that many bytes.
    [[nodiscard]] std::string string() noexcept {
        const std::size_t length = count(limit::string_bytes, "layout string exceeds limit");
        if (!ok() || length == 0)
            return {};
        // The length's number ended at white space or the end of the file.
        if (at_ == bytes_.size() || bytes_[at_] != ' ') {
            fail(DecodeCode::malformed, at_, "layout string does not follow its length");
            return {};
        }
        ++at_;
        if (length > bytes_.size() - at_) {
            fail(DecodeCode::malformed, at_, "layout string runs past the file");
            return {};
        }
        std::string text(reinterpret_cast<const char*>(bytes_.data() + at_), length);
        at_ += length;
        // What follows must not run on from the string: a wrong length is
        // caught here and not as a later number that makes no sense.
        if (at_ < bytes_.size() && !blank(bytes_[at_])) {
            fail(DecodeCode::malformed, at_, "layout string is longer than its length");
            return {};
        }
        return text;
    }

  private:

    std::span<const uint8_t> bytes_;
    std::size_t at_ = 0;
    DecodeError error_{};
};

[[nodiscard]] Art read_art(Reader& reader, bool framed) noexcept {
    Art art;
    reader.expect(kArtTag, "layout picture does not open with 1");
    art.file = reader.string();
    art.entry = reader.string();
    if (framed) {
        art.frame = reader.number();
        art.kind = reader.number();
    }
    return art;
}

[[nodiscard]] Text read_text(Reader& reader) noexcept {
    Text text;
    reader.expect(kTextTag, "layout text does not open with 2");
    text.alignment = reader.number();
    text.text = reader.string();
    return text;
}

/// Reads a widget and the widgets inside it.
///
/// @param reader the file, at the widget's type
/// @param depth how many widgets this one lies inside
/// @param[in,out] total widgets read so far
/// @return the widget; meaningless once the reader has failed
[[nodiscard]] Widget read_widget(Reader& reader, std::size_t depth, std::size_t& total) {
    Widget widget;
    if (depth > limit::depth) {
        reader.fail(DecodeCode::limit_exceeded, reader.offset(), "layout widgets nest too deep");
        return widget;
    }
    if (++total > limit::widgets) {
        reader.fail(
            DecodeCode::limit_exceeded, reader.offset(), "layout widget count exceeds limit"
        );
        return widget;
    }
    const std::size_t start = reader.offset();
    widget.type = reader.number();
    if (!reader.ok())
        return widget;
    const int fields = type_field_count(widget.type);
    if (fields < 0) {
        reader.fail(DecodeCode::unsupported_version, start, "layout widget type is not known");
        return widget;
    }
    widget.type_fields.resize(static_cast<std::size_t>(fields));
    for (auto& field : widget.type_fields)
        field = reader.number();

    reader.expect(kSharedTag, "layout widget's shared part does not open with 1");
    reader.expect(kRectangleTag, "layout rectangle does not open with 2");
    widget.x = reader.number();
    widget.y = reader.number();
    widget.width = reader.number();
    widget.height = reader.number();
    for (auto& flag : widget.flags)
        flag = reader.number();
    reader.expect(kColourTag, "layout colour does not open with 3");
    for (auto& part : widget.colour)
        part = reader.number();
    widget.cursor = read_art(reader, false);
    reader.expect(kNameTag, "layout font does not open with 1");
    widget.font = reader.string();
    widget.name = reader.string();
    widget.behaviour = reader.number();

    // The state count comes four times: alone, then ahead of the pictures,
    // the captions and the sounds.
    const std::size_t states = reader.count(limit::states, "layout state count exceeds limit");
    const auto same_count = [&] {
        const std::size_t at = reader.offset();
        if (reader.count(limit::states, "layout state count exceeds limit") != states)
            reader.fail(DecodeCode::malformed, at, "layout state lists differ in length");
        return reader.ok();
    };
    if (!reader.ok())
        return widget;
    widget.states.resize(states);
    if (!same_count())
        return widget;
    for (auto& state : widget.states)
        state.art = read_art(reader, true);
    if (!same_count())
        return widget;
    for (auto& state : widget.states)
        state.caption = read_text(reader);
    if (!same_count())
        return widget;
    for (auto& state : widget.states) {
        reader.expect(kNameTag, "layout sound does not open with 1");
        state.sound = reader.string();
    }
    widget.help = read_text(reader);

    const std::size_t children = reader.count(limit::widgets, "layout widget count exceeds limit");
    for (std::size_t child = 0; child < children && reader.ok(); ++child)
        widget.children.push_back(read_widget(reader, depth + 1, total));
    return widget;
}

} // namespace

int type_field_count(int32_t widget_type) noexcept {
    for (const auto& entry : kTypeFields)
        if (entry.type == widget_type)
            return entry.count;
    return -1;
}

std::size_t widget_count(const Widget& widget) noexcept {
    std::size_t count = 1;
    for (const auto& child : widget.children)
        count += widget_count(child);
    return count;
}

base::bytes::Decoded<Widget> parse(std::span<const uint8_t> bytes) {
    if (bytes.size() > limit::input_bytes)
        return DecodeError{DecodeCode::limit_exceeded, 0, "layout file exceeds 16 MiB limit"};
    Reader reader(bytes);
    std::size_t total = 0;
    Widget widget = read_widget(reader, 0, total);
    if (reader.ok() && !reader.at_end())
        reader.fail(
            DecodeCode::malformed, reader.offset(), "layout file holds bytes after its widget"
        );
    if (!reader.ok())
        return reader.error();
    return widget;
}

} // namespace oa::formats::kingdoms_gui
