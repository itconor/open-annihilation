// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

// Reads TA: Kingdoms layout files: one line a file with its widgets, states
// and a hash of everything read, or one file as an indented tree.
#include "oa/formats/kingdoms_gui.hpp"

#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace {

namespace gui = oa::formats::kingdoms_gui;

std::vector<uint8_t> read_file(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

struct Totals {
    uint64_t hash = 14695981039346656037ULL;
    std::size_t states = 0;
};

void mix(Totals& totals, int64_t value) {
    for (int shift = 0; shift < 64; shift += 8) {
        totals.hash ^= static_cast<uint8_t>(static_cast<uint64_t>(value) >> shift);
        totals.hash *= 1099511628211ULL;
    }
}

void mix(Totals& totals, const std::string& text) {
    mix(totals, static_cast<int64_t>(text.size()));
    for (const char letter : text) {
        totals.hash ^= static_cast<uint8_t>(letter);
        totals.hash *= 1099511628211ULL;
    }
}

/// Folds every value of a widget and its children into the totals, in the
/// order the file writes them.
void fold(Totals& totals, const gui::Widget& widget) {
    mix(totals, widget.type);
    for (const auto field : widget.type_fields)
        mix(totals, field);
    for (const auto value : {widget.x, widget.y, widget.width, widget.height})
        mix(totals, value);
    for (const auto flag : widget.flags)
        mix(totals, flag);
    for (const auto part : widget.colour)
        mix(totals, part);
    mix(totals, widget.cursor.file);
    mix(totals, widget.cursor.entry);
    mix(totals, widget.font);
    mix(totals, widget.name);
    mix(totals, widget.behaviour);
    mix(totals, static_cast<int64_t>(widget.states.size()));
    for (const auto& state : widget.states) {
        mix(totals, state.art.file);
        mix(totals, state.art.entry);
        mix(totals, state.art.frame);
        mix(totals, state.art.kind);
    }
    for (const auto& state : widget.states) {
        mix(totals, state.caption.alignment);
        mix(totals, state.caption.text);
    }
    for (const auto& state : widget.states)
        mix(totals, state.sound);
    mix(totals, widget.help.alignment);
    mix(totals, widget.help.text);
    mix(totals, static_cast<int64_t>(widget.children.size()));
    totals.states += widget.states.size();
    for (const auto& child : widget.children)
        fold(totals, child);
}

void print_tree(const gui::Widget& widget, int depth) {
    std::cout << std::string(static_cast<std::size_t>(depth) * 2, ' ') << widget.type << ' '
              << (widget.name.empty() ? "-" : widget.name) << "  " << widget.x << ',' << widget.y
              << ' ' << widget.width << 'x' << widget.height;
    if (!widget.states.empty() && !widget.states.front().art.file.empty())
        std::cout << "  " << widget.states.front().art.file << ':'
                  << widget.states.front().art.entry;
    if (!widget.font.empty())
        std::cout << "  font " << widget.font;
    for (const auto& state : widget.states)
        if (!state.caption.text.empty()) {
            std::cout << "  \"" << state.caption.text << '"';
            break;
        }
    std::cout << '\n';
    for (const auto& child : widget.children)
        print_tree(child, depth + 1);
}

} // namespace

int main(int argc, char** argv) {
    const bool tree = argc == 3 && std::string(argv[1]) == "--tree";
    if (argc < 2 || (std::string(argv[1]) == "--tree" && !tree)) {
        std::cerr << "usage: oa-kingdoms-gui-inspect FILE... | --tree FILE\n";
        return 2;
    }
    bool failed = false;
    for (int argument = tree ? 2 : 1; argument < argc; ++argument) {
        const auto bytes = read_file(argv[argument]);
        const auto parsed = gui::parse(bytes);
        if (!parsed.ok()) {
            std::cerr << argv[argument] << '\t' << parsed.error.offset << '\t'
                      << parsed.error.message << '\n';
            failed = true;
            continue;
        }
        if (tree) {
            print_tree(*parsed.value, 0);
            continue;
        }
        Totals totals;
        fold(totals, *parsed.value);
        std::cout << argv[argument] << '\t' << gui::widget_count(*parsed.value) << '\t'
                  << totals.states << '\t' << std::hex << std::setw(16) << std::setfill('0')
                  << totals.hash << std::dec << std::setfill(' ') << '\n';
    }
    return failed ? 1 : 0;
}
