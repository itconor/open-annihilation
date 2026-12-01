// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

// Decodes JPEG files for comparison with another decoder: one line a file
// with its size and a hash of its pixels, or one file written out as PNG.
#include "oa/formats/jpeg.hpp"
#include "oa/formats/png.hpp"

#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace {

std::vector<uint8_t> read_file(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

int write_png(const char* in, const char* out) {
    const auto decoded = oa::formats::jpeg::decode(read_file(in));
    if (!decoded.ok()) {
        std::cerr << in << '\t' << decoded.error.offset << '\t' << decoded.error.message << '\n';
        return 1;
    }
    oa::formats::png::Image image;
    image.header.width = decoded.value->width;
    image.header.height = decoded.value->height;
    image.header.bit_depth = 8;
    image.header.color_type = oa::formats::png::ColorType::rgb;
    image.rows = decoded.value->rgb;
    std::vector<uint8_t> file;
    if (!oa::formats::png::write_stored(image, &file))
        return 1;
    std::ofstream stream(out, std::ios::binary | std::ios::trunc);
    stream.write(
        reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size())
    );
    return stream ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 4 && std::string(argv[1]) == "--png")
        return write_png(argv[2], argv[3]);
    if (argc < 2) {
        std::cerr << "usage: oa-jpeg-inspect FILE... | --png FILE OUT.png\n";
        return 2;
    }
    bool failed = false;
    for (int argument = 1; argument < argc; ++argument) {
        const auto decoded = oa::formats::jpeg::decode(read_file(argv[argument]));
        if (!decoded.ok()) {
            std::cerr << argv[argument] << '\t' << decoded.error.offset << '\t'
                      << decoded.error.message << '\n';
            failed = true;
            continue;
        }
        uint64_t hash = 14695981039346656037ULL;
        for (const auto byte : decoded.value->rgb) {
            hash ^= byte;
            hash *= 1099511628211ULL;
        }
        std::cout << argv[argument] << '\t' << decoded.value->width << '\t' << decoded.value->height
                  << '\t' << std::hex << std::setw(16) << std::setfill('0') << hash << std::dec
                  << std::setfill(' ') << '\n';
    }
    return failed ? 1 : 0;
}
