// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

// The baseline JPEG reader: small pictures of each sampling it takes, one
// with restart markers and one greyscale, decoded to pinned bytes; and the
// files it must refuse, among them every cut-short prefix of each picture.

#include "oa/formats/jpeg.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace jpeg = oa::formats::jpeg;
using oa::base::bytes::DecodeCode;

namespace {

using Bytes = std::vector<uint8_t>;

#include "samples.inc"

void require(bool condition, std::string_view message) {
    if (!condition)
        throw std::runtime_error(std::string(message));
}

uint64_t hash_of(const Bytes& bytes) {
    uint64_t hash = 14695981039346656037ULL;
    for (const auto byte : bytes) {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }
    return hash;
}

DecodeCode code_of(const Bytes& file) {
    const auto decoded = jpeg::decode(file);
    return decoded.ok() ? DecodeCode::none : decoded.error.code;
}

/// Finds a marker's code byte.
///
/// @param file a JPEG file
/// @param marker the byte after 0xFF
/// @return the offset of that byte
std::size_t marker_at(const Bytes& file, uint8_t marker) {
    for (std::size_t i = 0; i + 1 < file.size(); ++i)
        if (file[i] == 0xFF && file[i + 1] == marker)
            return i + 1;
    throw std::runtime_error("marker not found");
}

const Bytes& sample(std::string_view name) {
    for (const Sample& each : kSamples)
        if (name == each.name)
            return each.file;
    throw std::runtime_error("no such sample");
}

void decodes_each_sample() {
    for (const Sample& each : kSamples) {
        const std::string name = each.name;
        require(jpeg::has_signature(each.file), name + ": signature");
        const auto decoded = jpeg::decode(each.file);
        require(decoded.ok(), name + ": decodes");
        const jpeg::Picture& picture = *decoded.value;
        require(picture.width == each.width && picture.height == each.height, name + ": size");
        require(
            picture.rgb.size() == static_cast<std::size_t>(each.width) * each.height * 3,
            name + ": three bytes a pixel"
        );
        for (std::size_t i = 0; i < 3; ++i) {
            require(picture.rgb[i] == each.first[i], name + ": first pixel");
            require(picture.rgb[picture.rgb.size() - 3 + i] == each.last[i], name + ": last pixel");
        }
        require(hash_of(picture.rgb) == each.hash, name + ": pixels");
    }
    // A greyscale picture has equal red, green and blue throughout.
    const auto grey = jpeg::decode(sample("grey"));
    for (std::size_t i = 0; i < grey.value->rgb.size(); i += 3)
        require(
            grey.value->rgb[i] == grey.value->rgb[i + 1] &&
                grey.value->rgb[i] == grey.value->rgb[i + 2],
            "grey: equal channels"
        );
}

void refuses_cut_short_files() {
    for (const Sample& each : kSamples)
        for (std::size_t size = 0; size < each.file.size(); ++size) {
            const Bytes prefix(
                each.file.begin(), each.file.begin() + static_cast<std::ptrdiff_t>(size)
            );
            const DecodeCode code = code_of(prefix);
            require(
                code == DecodeCode::truncated || code == DecodeCode::malformed ||
                    code == DecodeCode::bad_signature,
                std::string(each.name) + ": prefix refused"
            );
        }
}

void refuses_what_it_does_not_read() {
    const Bytes& good = sample("quarter_chroma");
    require(code_of({}) == DecodeCode::bad_signature, "empty file");
    require(code_of({0x89, 0x50, 0x4E, 0x47}) == DecodeCode::bad_signature, "another format");
    require(!jpeg::has_signature(Bytes{0xFF}), "one byte is not a signature");

    const std::size_t frame = marker_at(good, 0xC0);
    // Frame body: length (2), precision, height (2), width (2), components.
    constexpr std::size_t precision = 3, height = 4, width = 6, count = 8, sampling = 10;
    for (const uint8_t kind : {0xC2, 0xC3, 0xC9, 0xCA}) {
        Bytes other = good;
        other[frame] = kind;
        require(code_of(other) == DecodeCode::unsupported_version, "progressive or lossless frame");
    }
    Bytes deep = good;
    deep[frame + precision] = 12;
    require(code_of(deep) == DecodeCode::unsupported_version, "12-bit samples");
    Bytes flat = good;
    flat[frame + height] = flat[frame + height + 1] = 0;
    require(code_of(flat) == DecodeCode::malformed, "no height");
    Bytes huge = good;
    huge[frame + width] = 0xFF;
    huge[frame + width + 1] = 0xFF;
    require(code_of(huge) == DecodeCode::limit_exceeded, "width past the limit");
    Bytes two = good;
    two[frame + count] = 2;
    require(code_of(two) == DecodeCode::malformed, "two components");
    Bytes thirds = good;
    thirds[frame + sampling] = 0x31;
    require(code_of(thirds) == DecodeCode::malformed, "sampling factor of three");

    // A scan that names a Huffman table the file never defines.
    const std::size_t scan = marker_at(good, 0xDA);
    Bytes missing = good;
    missing[scan + 5] = 0x33;
    require(code_of(missing) == DecodeCode::malformed, "missing Huffman table");
    Bytes partial = good;
    partial[scan + 3] = 1;
    require(code_of(partial) == DecodeCode::malformed, "scan of one component of three");

    // More codes of length one than one bit can hold.
    const std::size_t tables = marker_at(good, 0xC4);
    Bytes overflow = good;
    overflow[tables + 4] = 3;
    require(code_of(overflow) == DecodeCode::malformed, "Huffman codes overflow");

    // A second scan after the first.
    const std::size_t end = marker_at(good, 0xD9);
    Bytes twice(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(end - 1));
    twice.insert(twice.end(), good.begin() + static_cast<std::ptrdiff_t>(scan - 1), good.end());
    require(code_of(twice) == DecodeCode::malformed, "two scans");

    // A restart marker out of turn.
    const Bytes& restarts = sample("restarts");
    Bytes skipped = restarts;
    skipped[marker_at(restarts, 0xD0)] = 0xD3;
    require(code_of(skipped) == DecodeCode::malformed, "restart marker out of turn");
}

void steps_over_other_segments() {
    // A comment before the frame, and fill bytes before a marker.
    const Bytes& good = sample("full_chroma");
    const std::size_t frame = marker_at(good, 0xC0) - 1;
    Bytes padded(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(frame));
    for (const uint8_t byte : {0xFF, 0xFE, 0x00, 0x05, 0x6F, 0x61, 0x21, 0xFF, 0xFF})
        padded.push_back(byte);
    padded.insert(padded.end(), good.begin() + static_cast<std::ptrdiff_t>(frame), good.end());
    const auto decoded = jpeg::decode(padded);
    require(decoded.ok(), "comment and fill bytes stepped over");
    require(hash_of(decoded.value->rgb) == hash_of(jpeg::decode(good).value->rgb), "same pixels");
}

} // namespace

int main() {
    try {
        decodes_each_sample();
        refuses_cut_short_files();
        refuses_what_it_does_not_read();
        steps_over_other_segments();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "jpeg format: ok\n";
    return 0;
}
