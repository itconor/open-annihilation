// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "oa/formats/tnt.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The TNT map of TA: Kingdoms, version 0x4000. It keeps Total Annihilation's
// 16-pixel cells and its feature name records, but holds no tile pixels: each
// 32-pixel square of terrain names a picture file outside the map and the
// 32-pixel square of it to draw. tnt::parse() does not read this version.
namespace oa::formats::tnt::kingdoms {

inline constexpr uint32_t version = 0x00004000U;

// The 52-byte on-disk header: thirteen little-endian words. Every offset is
// from the start of the file. Width and height count 16-pixel cells.
struct Header {
    uint32_t id_version = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t sea_level = 0;
    // width*height height bytes, one per cell.
    uint32_t height_offset = 0;
    // width*height little-endian words, one per cell: the cell's feature.
    uint32_t feature_map_offset = 0;
    // feature_count records of tnt::FeatureDiskRecord.
    uint32_t feature_offset = 0;
    uint32_t feature_count = 0;
    // (width/2)*(height/2) words, one per 32-pixel square: the picture's name.
    uint32_t texture_offset = 0;
    // (width/2)*(height/2) bytes each: the column, then the row, of the
    // 32-pixel square of the picture that the terrain square shows.
    uint32_t texture_u_offset = 0;
    uint32_t texture_v_offset = 0;
    // A tnt::MinimapHeader and its width*height palette indices.
    uint32_t minimap_offset = 0;
    // The same again for a larger picture of the map.
    uint32_t overview_offset = 0;
};

static_assert(sizeof(Header) == 52);
static_assert(offsetof(Header, sea_level) == 0x0c);
static_assert(offsetof(Header, height_offset) == 0x10);
static_assert(offsetof(Header, feature_map_offset) == 0x14);
static_assert(offsetof(Header, feature_offset) == 0x18);
static_assert(offsetof(Header, feature_count) == 0x1c);
static_assert(offsetof(Header, texture_offset) == 0x20);
static_assert(offsetof(Header, texture_u_offset) == 0x24);
static_assert(offsetof(Header, texture_v_offset) == 0x28);
static_assert(offsetof(Header, minimap_offset) == 0x2c);
static_assert(offsetof(Header, overview_offset) == 0x30);

namespace layout {
inline constexpr std::size_t header_bytes = sizeof(Header);
inline constexpr std::size_t cell_pixels = tnt::layout::attribute_cell_pixels;
inline constexpr std::size_t square_pixels = tnt::layout::tile_edge_pixels;
inline constexpr uint32_t cells_per_square_edge = tnt::layout::attribute_cells_per_tile_edge;
} // namespace layout

struct Feature {
    // The record's leading word. It is the record's place in the table in
    // every map the game ships; nothing here gives it a meaning.
    uint32_t stored_index = 0;
    std::string name;
};

struct Picture {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> palette_indices;
};

struct Map {
    Header header{};
    // The map's size in 16-pixel cells, and in 32-pixel terrain squares.
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t square_width = 0;
    uint32_t square_height = 0;
    uint32_t sea_level = 0;
    // width*height, row-major.
    std::vector<uint8_t> heights;
    // width*height, row-major: an index into features, or a value at or past
    // features.size() for a cell that holds none.
    std::vector<uint16_t> feature_map;
    std::vector<Feature> features;
    // square_width*square_height each, row-major.
    std::vector<uint32_t> textures;
    std::vector<uint8_t> texture_u;
    std::vector<uint8_t> texture_v;
    // Absent when the header's offset is zero.
    std::optional<Picture> minimap;
    std::optional<Picture> overview;
};

struct ParseResult {
    std::optional<Map> map;
    std::optional<tnt::Error> error;

    /// Returns whether a map was parsed.
    [[nodiscard]] bool ok() const noexcept { return map.has_value(); }
};

/// Tells whether a file opens with the TA: Kingdoms version word.
///
/// @param bytes the file, or its start
/// @return true when it holds four bytes and they are version
[[nodiscard]] bool is_kingdoms(std::span<const uint8_t> bytes) noexcept;

/// Decodes a TA: Kingdoms TNT map file.
///
/// Each part is read at its header offset with bounds and limit checks; the
/// limits are tnt::limit's. An odd width or height leaves its last cell
/// outside the terrain squares.
///
/// @param bytes the whole file
/// @return the map; or the first error and its offset: input_limit,
///         truncated for a file shorter than its header, unsupported_version
///         for any other version word, dimension_limit, count_limit for too
///         many features or a picture too large, or offset_out_of_range for
///         a part that does not lie inside the file
[[nodiscard]] ParseResult parse(std::span<const uint8_t> bytes);

/// Returns the archive path of a terrain picture.
///
/// @param name a value of Map::textures
/// @return "terrain/" and the name as eight lower-case hex digits, then ".jpg"
[[nodiscard]] std::string texture_path(uint32_t name);

/// Lists the cells whose feature value names an entry in Map::features.
///
/// @param map parsed map
/// @return placements in row-major cell order; cells whose value is at or
///         past the feature count are omitted
[[nodiscard]] std::vector<tnt::FeaturePlacement> feature_placements(const Map& map);

/// Reads the picture of a TA: Kingdoms map a map summary shows.
///
/// The larger picture is taken when the map holds one that reads, and the
/// 126-pixel one otherwise. Its pixels index the palette of the map's
/// kingdom (palette_path()), not the game's main palette. A picture larger
/// than tnt::limit::minimap_dimension on a side is refused, and so is one
/// whose pixels would end past the 32-bit offsets a map file is read at.
///
/// @param file reader over the open map file
/// @param[out] picture the picture's size and pixels; empty when none loaded
/// @param[out] map_width header width in cells, written whenever the header
///        reads and both size pointers are given
/// @param[out] map_height header height in cells, written under the same condition
/// @return true when a picture loaded
bool load_radar_picture(
    const tnt::MapFileReader& file,
    tnt::RadarPicture& picture,
    int32_t* map_width,
    int32_t* map_height
);

/// Returns the archive path of the palette a kingdom's map pictures index.
///
/// A map's description file names its kingdom ("kingdom=taros;" in the
/// GlobalHeader block). The palette is the 256 colours that close the PCX
/// file of that name.
///
/// @param kingdom the kingdom's name as the map gives it
/// @return "palettes/", the name in lower case, then ".pcx"
[[nodiscard]] std::string palette_path(std::string_view kingdom);

} // namespace oa::formats::tnt::kingdoms
