// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

// The TA: Kingdoms TNT map, version 0x4000: every part of a map built here a
// byte at a time, the parts in the two orders the game's maps keep them, and
// the headers that must be refused.

#include "oa/formats/tnt.hpp"
#include "oa/formats/tnt_kingdoms.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace tnt = oa::formats::tnt;
namespace kingdoms = oa::formats::tnt::kingdoms;

namespace {

using Bytes = std::vector<uint8_t>;

void require(bool condition, std::string_view message) {
    if (!condition)
        throw std::runtime_error(std::string(message));
}

void put16(Bytes& bytes, std::size_t at, uint16_t value) {
    bytes[at] = static_cast<uint8_t>(value);
    bytes[at + 1] = static_cast<uint8_t>(value >> 8U);
}

uint32_t get32(const Bytes& bytes, std::size_t at) {
    return static_cast<uint32_t>(bytes[at]) | static_cast<uint32_t>(bytes[at + 1]) << 8U |
           static_cast<uint32_t>(bytes[at + 2]) << 16U |
           static_cast<uint32_t>(bytes[at + 3]) << 24U;
}

void put32(Bytes& bytes, std::size_t at, uint32_t value) {
    put16(bytes, at, static_cast<uint16_t>(value));
    put16(bytes, at + 2, static_cast<uint16_t>(value >> 16U));
}

// A map of 6 by 4 cells, so 3 by 2 terrain squares, with two features.
constexpr uint32_t kWidth = 6;
constexpr uint32_t kHeight = 4;
constexpr std::size_t kCells = kWidth * kHeight;
constexpr std::size_t kSquares = (kWidth / 2) * (kHeight / 2);
constexpr std::size_t kFeatures = 2;
constexpr std::size_t kMinimapPixels = 3 * 2;
constexpr std::size_t kOverviewPixels = 5 * 4;

/// Appends `count` zero bytes and returns where they start.
std::size_t grow(Bytes& bytes, std::size_t count) {
    const std::size_t at = bytes.size();
    bytes.resize(at + count);
    return at;
}

/// Builds the map.
///
/// @param names_last true to put the feature names after the texture
///        coordinates, as most of the game's maps do, instead of before
///        the texture names
/// @return the file
Bytes fixture(bool names_last = false) {
    Bytes bytes(kingdoms::layout::header_bytes);
    put32(bytes, 0x00, kingdoms::version);
    put32(bytes, 0x04, kWidth);
    put32(bytes, 0x08, kHeight);
    put32(bytes, 0x0c, 58);

    const std::size_t heights = grow(bytes, kCells);
    for (std::size_t i = 0; i < kCells; ++i)
        bytes[heights + i] = static_cast<uint8_t>(10 + i);
    const std::size_t feature_map = grow(bytes, kCells * 2);
    for (std::size_t i = 0; i < kCells; ++i)
        put16(bytes, feature_map + i * 2, 0xffffU);
    put16(bytes, feature_map + 2 * 2, 1);            // cell (2, 0)
    put16(bytes, feature_map + (kWidth + 5) * 2, 0); // cell (5, 1)
    put16(bytes, feature_map + (kWidth * 3) * 2, 2); // past the table
    put16(bytes, feature_map + (kWidth * 3 + 1) * 2, 0xfffbU);

    const auto write_names = [&bytes] {
        const std::size_t at = grow(bytes, kFeatures * tnt::layout::feature_record_bytes);
        const std::string_view names[kFeatures] = {"Tree01", "MysticStone"};
        for (std::size_t i = 0; i < kFeatures; ++i) {
            const std::size_t record = at + i * tnt::layout::feature_record_bytes;
            put32(bytes, record, static_cast<uint32_t>(i + 7));
            for (std::size_t c = 0; c < names[i].size(); ++c)
                bytes[record + tnt::layout::feature_name_offset + c] =
                    static_cast<uint8_t>(names[i][c]);
        }
        return at;
    };
    std::size_t features = names_last ? 0 : write_names();
    const std::size_t textures = grow(bytes, kSquares * 4);
    for (std::size_t i = 0; i < kSquares; ++i)
        put32(bytes, textures + i * 4, 0xff2fc700U + static_cast<uint32_t>(i));
    const std::size_t u = grow(bytes, kSquares);
    const std::size_t v = grow(bytes, kSquares);
    for (std::size_t i = 0; i < kSquares; ++i) {
        bytes[u + i] = static_cast<uint8_t>(i);
        bytes[v + i] = static_cast<uint8_t>(31 - i);
    }
    if (names_last)
        features = write_names();
    const std::size_t minimap = grow(bytes, tnt::layout::minimap_header_bytes + kMinimapPixels);
    put32(bytes, minimap, 3);
    put32(bytes, minimap + 4, 2);
    for (std::size_t i = 0; i < kMinimapPixels; ++i)
        bytes[minimap + 8 + i] = static_cast<uint8_t>(0x60 + i);
    const std::size_t overview = grow(bytes, tnt::layout::minimap_header_bytes + kOverviewPixels);
    put32(bytes, overview, 5);
    put32(bytes, overview + 4, 4);
    for (std::size_t i = 0; i < kOverviewPixels; ++i)
        bytes[overview + 8 + i] = static_cast<uint8_t>(0x80 + i);

    put32(bytes, 0x10, static_cast<uint32_t>(heights));
    put32(bytes, 0x14, static_cast<uint32_t>(feature_map));
    put32(bytes, 0x18, static_cast<uint32_t>(features));
    put32(bytes, 0x1c, kFeatures);
    put32(bytes, 0x20, static_cast<uint32_t>(textures));
    put32(bytes, 0x24, static_cast<uint32_t>(u));
    put32(bytes, 0x28, static_cast<uint32_t>(v));
    put32(bytes, 0x2c, static_cast<uint32_t>(minimap));
    put32(bytes, 0x30, static_cast<uint32_t>(overview));
    return bytes;
}

void reads_every_part(bool names_last) {
    const Bytes bytes = fixture(names_last);
    require(kingdoms::is_kingdoms(bytes), "version word recognised");
    const auto result = kingdoms::parse(bytes);
    require(result.ok(), "fixture parses");
    const kingdoms::Map& map = *result.map;
    require(map.width == kWidth && map.height == kHeight, "size in cells");
    require(map.square_width == 3 && map.square_height == 2, "size in squares");
    require(map.sea_level == 58, "sea level");
    require(map.heights.size() == kCells, "one height per cell");
    require(map.heights.front() == 10 && map.heights.back() == 10 + kCells - 1, "heights");
    require(map.feature_map.size() == kCells, "one feature word per cell");
    require(map.feature_map[2] == 1 && map.feature_map[0] == 0xffffU, "feature words");
    require(map.features.size() == kFeatures, "feature table");
    require(map.features[0].name == "Tree01" && map.features[0].stored_index == 7, "record 0");
    require(map.features[1].name == "MysticStone" && map.features[1].stored_index == 8, "record 1");
    require(map.textures.size() == kSquares, "one texture per square");
    require(map.textures[0] == 0xff2fc700U && map.textures[5] == 0xff2fc705U, "texture names");
    require(map.texture_u.size() == kSquares && map.texture_v.size() == kSquares, "coordinates");
    require(map.texture_u[4] == 4 && map.texture_v[4] == 27, "u and v");
    require(map.minimap.has_value(), "minimap present");
    require(map.minimap->width == 3 && map.minimap->height == 2, "minimap size");
    require(
        map.minimap->palette_indices.size() == kMinimapPixels &&
            map.minimap->palette_indices[5] == 0x65,
        "minimap pixels"
    );
    require(map.overview.has_value(), "overview present");
    require(map.overview->width == 5 && map.overview->height == 4, "overview size");
    require(
        map.overview->palette_indices.size() == kOverviewPixels &&
            map.overview->palette_indices[19] == 0x93,
        "overview pixels"
    );

    // Values at or past the feature count place nothing.
    const auto placed = kingdoms::feature_placements(map);
    require(placed.size() == 2, "two placements");
    require(
        placed[0].attribute_x == 2 && placed[0].attribute_y == 0 && placed[0].feature == 1,
        "first placement"
    );
    require(
        placed[1].attribute_x == 5 && placed[1].attribute_y == 1 && placed[1].feature == 0,
        "second placement"
    );
}

void names_textures() {
    require(kingdoms::texture_path(0xff2fc707U) == "terrain/ff2fc707.jpg", "eight hex digits");
    require(kingdoms::texture_path(0x2c5a76U) == "terrain/002c5a76.jpg", "leading zeros kept");
    require(kingdoms::texture_path(0) == "terrain/00000000.jpg", "zero");
}

void versions_stay_apart() {
    const Bytes bytes = fixture();
    const auto as_ta = tnt::parse(bytes);
    require(
        !as_ta.ok() && as_ta.error->code == tnt::ErrorCode::unsupported_version,
        "the Total Annihilation reader refuses a Kingdoms map"
    );
    Bytes ta = bytes;
    put32(ta, 0, static_cast<uint32_t>(tnt::Version::total_annihilation));
    require(!kingdoms::is_kingdoms(ta), "another version word is not Kingdoms");
    const auto as_kingdoms = kingdoms::parse(ta);
    require(
        !as_kingdoms.ok() && as_kingdoms.error->code == tnt::ErrorCode::unsupported_version,
        "the Kingdoms reader refuses another version"
    );
    require(!kingdoms::is_kingdoms(Bytes{0x00, 0x40}), "two bytes are not a version word");
}

tnt::ErrorCode error_of(const Bytes& bytes) {
    const auto result = kingdoms::parse(bytes);
    return result.ok() ? tnt::ErrorCode::none : result.error->code;
}

void refuses() {
    const Bytes good = fixture();
    Bytes cut = good;
    cut.resize(kingdoms::layout::header_bytes - 1);
    require(error_of(cut) == tnt::ErrorCode::truncated, "short header");

    Bytes wide = good;
    put32(wide, 0x04, tnt::limit::attribute_dimension + 1);
    require(error_of(wide) == tnt::ErrorCode::dimension_limit, "width past the limit");
    Bytes many = good;
    put32(many, 0x04, tnt::limit::attribute_dimension);
    put32(many, 0x08, tnt::limit::attribute_dimension);
    require(error_of(many) == tnt::ErrorCode::offset_out_of_range, "cells the file cannot hold");

    // Each part moved to where it runs off the end of the file.
    for (const std::size_t field : {0x10, 0x14, 0x18, 0x20, 0x24, 0x28, 0x2c, 0x30}) {
        Bytes moved = good;
        put32(moved, field, static_cast<uint32_t>(good.size() - 1));
        const auto result = kingdoms::parse(moved);
        require(
            !result.ok() && result.error->code == tnt::ErrorCode::offset_out_of_range,
            "part outside the file"
        );
        require(result.error->offset == field, "error names the header field");
    }
    Bytes features = good;
    put32(features, 0x1c, static_cast<uint32_t>(tnt::limit::features + 1));
    require(error_of(features) == tnt::ErrorCode::count_limit, "feature count past the limit");

    // A picture too large, and one whose pixels run off the end.
    const uint32_t overview_at =
        static_cast<uint32_t>(good.size() - tnt::layout::minimap_header_bytes - kOverviewPixels);
    Bytes large = good;
    put32(large, overview_at, tnt::limit::minimap_dimension + 1);
    require(error_of(large) == tnt::ErrorCode::count_limit, "picture past the limit");
    Bytes tall = good;
    put32(tall, overview_at + 4, 5);
    require(error_of(tall) == tnt::ErrorCode::offset_out_of_range, "picture pixels past the end");

    // A zero offset is a map with no picture.
    Bytes bare = good;
    put32(bare, 0x2c, 0);
    put32(bare, 0x30, 0);
    const auto result = kingdoms::parse(bare);
    require(result.ok() && !result.map->minimap && !result.map->overview, "no pictures");

    // No features: the table's offset is not looked at.
    Bytes empty = good;
    put32(empty, 0x1c, 0);
    put32(empty, 0x18, 0);
    const auto none = kingdoms::parse(empty);
    require(none.ok() && none.map->features.empty(), "empty feature table");
    require(kingdoms::feature_placements(*none.map).empty(), "nothing placed");
}

void odd_sizes() {
    Bytes bytes = fixture();
    // 5 by 3 cells of the same file: 2 by 1 squares.
    put32(bytes, 0x04, 5);
    put32(bytes, 0x08, 3);
    const auto result = kingdoms::parse(bytes);
    require(result.ok(), "odd size parses");
    require(result.map->square_width == 2 && result.map->square_height == 1, "squares round down");
    require(result.map->heights.size() == 15 && result.map->textures.size() == 2, "part sizes");
}

tnt::MapFileReader reader_of(Bytes& bytes) {
    return {&bytes, [](void* context, uint32_t offset, void* out, uint32_t size) {
                const auto& file = *static_cast<Bytes*>(context);
                if (offset > file.size() || size > file.size() - offset)
                    return false;
                std::copy_n(file.begin() + offset, size, static_cast<uint8_t*>(out));
                return true;
            }};
}

/// The picture a map summary shows: the larger one, else the minimap, read
/// through the reader every map goes through.
void radar_pictures() {
    Bytes bytes = fixture();
    tnt::RadarPicture picture;
    int32_t width = 0;
    int32_t height = 0;
    require(
        tnt::load_radar_picture(reader_of(bytes), picture, &width, &height),
        "the map reader takes a Kingdoms map"
    );
    require(width == static_cast<int32_t>(kWidth), "width in cells");
    require(height == static_cast<int32_t>(kHeight), "height in cells");
    require(picture.width == 5 && picture.height == 4, "the larger picture is taken");
    require(picture.pixels.size() == kOverviewPixels, "its pixels");
    require(picture.pixels.front() == 0x80 && picture.pixels.back() == 0x80 + 19, "its bytes");

    // Without the larger picture the minimap is shown.
    Bytes small = fixture();
    put32(small, 0x30, 0);
    require(
        kingdoms::load_radar_picture(reader_of(small), picture, nullptr, nullptr),
        "the minimap loads"
    );
    require(picture.width == 3 && picture.height == 2, "minimap size");
    require(picture.pixels.front() == 0x60 && picture.pixels.back() == 0x65, "minimap bytes");

    // A larger picture that cannot be read falls back too.
    Bytes torn = fixture();
    put32(torn, 0x30, static_cast<uint32_t>(torn.size() - 4));
    require(
        tnt::load_radar_picture(reader_of(torn), picture, nullptr, nullptr) && picture.width == 3,
        "a torn larger picture falls back to the minimap"
    );

    // Neither picture: nothing loads, and the size is still given.
    Bytes bare = fixture();
    put32(bare, 0x2c, 0);
    put32(bare, 0x30, 0);
    width = 0;
    require(
        !tnt::load_radar_picture(reader_of(bare), picture, &width, &height) &&
            picture.pixels.empty() && width == static_cast<int32_t>(kWidth),
        "no picture loads nothing"
    );

    // A picture over the limit, and one whose pixels the file does not hold.
    Bytes huge = fixture();
    put32(huge, 0x30, 0);
    put32(huge, get32(huge, 0x2c), tnt::limit::minimap_dimension + 1);
    require(
        !tnt::load_radar_picture(reader_of(huge), picture, nullptr, nullptr) &&
            picture.pixels.empty(),
        "a picture over the limit is refused"
    );
    Bytes cut = fixture();
    put32(cut, 0x30, 0);
    put32(cut, get32(cut, 0x2c) + 4, 200);
    require(
        !tnt::load_radar_picture(reader_of(cut), picture, nullptr, nullptr) &&
            picture.pixels.empty(),
        "short pixels load nothing"
    );

    // A file cut inside its header, and a Total Annihilation header.
    Bytes stub(bytes.begin(), bytes.begin() + 20);
    require(!tnt::load_radar_picture(reader_of(stub), picture, nullptr, nullptr), "a cut header");
    Bytes other = fixture();
    put32(other, 0, 0x2000);
    require(
        !kingdoms::load_radar_picture(reader_of(other), picture, nullptr, nullptr),
        "another version is not read as Kingdoms"
    );
    require(
        !kingdoms::load_radar_picture({}, picture, nullptr, nullptr), "no reader loads nothing"
    );

    require(kingdoms::palette_path("taros") == "palettes/taros.pcx", "palette path");
    require(kingdoms::palette_path("Aramon") == "palettes/aramon.pcx", "palette path lower case");
}

} // namespace

int main() {
    try {
        reads_every_part(false);
        reads_every_part(true);
        names_textures();
        versions_stay_apart();
        refuses();
        odd_sizes();
        radar_pictures();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "kingdoms map format: ok\n";
    return 0;
}
