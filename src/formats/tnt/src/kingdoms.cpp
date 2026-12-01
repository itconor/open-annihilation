// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

#include "oa/formats/tnt_kingdoms.hpp"

#include "oa/base/bytes.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

namespace oa::formats::tnt::kingdoms {
namespace {

using base::bytes::load_le16;
using base::bytes::load_le32;

constexpr std::size_t kTextureNameDigits = 8;

[[nodiscard]] bool fits(std::size_t at, std::size_t count, std::size_t size) noexcept {
    return at <= size && count <= size - at;
}

[[nodiscard]] ParseResult failure(ErrorCode code, std::size_t at, std::string message) {
    return {std::nullopt, Error{code, at, std::move(message)}};
}

/// Decodes the 52-byte file header; the caller has checked that it fits.
[[nodiscard]] Header read_header(std::span<const uint8_t> bytes) noexcept {
    const auto word = [&](std::size_t at) { return load_le32(bytes.data() + at); };
    Header header;
    header.id_version = word(offsetof(Header, id_version));
    header.width = word(offsetof(Header, width));
    header.height = word(offsetof(Header, height));
    header.sea_level = word(offsetof(Header, sea_level));
    header.height_offset = word(offsetof(Header, height_offset));
    header.feature_map_offset = word(offsetof(Header, feature_map_offset));
    header.feature_offset = word(offsetof(Header, feature_offset));
    header.feature_count = word(offsetof(Header, feature_count));
    header.texture_offset = word(offsetof(Header, texture_offset));
    header.texture_u_offset = word(offsetof(Header, texture_u_offset));
    header.texture_v_offset = word(offsetof(Header, texture_v_offset));
    header.minimap_offset = word(offsetof(Header, minimap_offset));
    header.overview_offset = word(offsetof(Header, overview_offset));
    return header;
}

/// Reads a picture: a tnt::MinimapHeader and its palette indices.
///
/// @param bytes the whole file
/// @param at file offset of the picture; zero for none
/// @param field header offset of `at`, for errors
/// @param[out] picture receives the picture; left empty when `at` is zero
/// @return nullopt, or count_limit for a picture over
///         tnt::limit::minimap_dimension on a side, or offset_out_of_range
///         for one that does not lie inside the file
[[nodiscard]] std::optional<Error> read_picture(
    std::span<const uint8_t> bytes,
    std::size_t at,
    std::size_t field,
    std::optional<Picture>& picture
) {
    if (at == 0)
        return std::nullopt;
    if (!fits(at, tnt::layout::minimap_header_bytes, bytes.size()))
        return Error{ErrorCode::offset_out_of_range, field, "TNT picture lies outside the file"};
    Picture read;
    read.width = load_le32(bytes.data() + at + offsetof(MinimapHeader, width));
    read.height = load_le32(bytes.data() + at + offsetof(MinimapHeader, height));
    if (read.width > limit::minimap_dimension || read.height > limit::minimap_dimension)
        return Error{ErrorCode::count_limit, at, "TNT picture dimensions exceed limit"};
    const std::size_t count = static_cast<std::size_t>(read.width) * read.height;
    const std::size_t pixels = at + tnt::layout::minimap_header_bytes;
    if (!fits(pixels, count, bytes.size()))
        return Error{ErrorCode::offset_out_of_range, at, "TNT picture lies outside the file"};
    read.palette_indices.assign(
        bytes.begin() + static_cast<std::ptrdiff_t>(pixels),
        bytes.begin() + static_cast<std::ptrdiff_t>(pixels + count)
    );
    picture = std::move(read);
    return std::nullopt;
}

/// Reads a picture through a file reader.
///
/// @param file reader over the open map file
/// @param at file offset of the picture; zero for none
/// @param[out] picture receives the picture; left empty when none loads
/// @return true when a picture loaded
bool read_radar(const tnt::MapFileReader& file, uint32_t at, tnt::RadarPicture& picture) {
    uint8_t extent[tnt::layout::minimap_header_bytes];
    if (at == 0 || !file.read(file.context, at, extent, sizeof extent))
        return false;
    const uint32_t width = load_le32(extent + offsetof(MinimapHeader, width));
    const uint32_t height = load_le32(extent + offsetof(MinimapHeader, height));
    const uint64_t count = uint64_t{width} * height;
    if (width > limit::minimap_dimension || height > limit::minimap_dimension ||
        uint64_t{at} + sizeof extent + count > UINT32_MAX)
        return false;
    picture.pixels.resize(static_cast<std::size_t>(count));
    if (!picture.pixels.empty() && !file.read(
                                       file.context,
                                       at + static_cast<uint32_t>(sizeof extent),
                                       picture.pixels.data(),
                                       static_cast<uint32_t>(picture.pixels.size())
                                   )) {
        picture = {};
        return false;
    }
    picture.width = static_cast<int32_t>(width);
    picture.height = static_cast<int32_t>(height);
    return true;
}

} // namespace

bool load_radar_picture(
    const tnt::MapFileReader& file,
    tnt::RadarPicture& picture,
    int32_t* map_width,
    int32_t* map_height
) {
    picture = {};
    uint8_t bytes[layout::header_bytes];
    if (file.read == nullptr || !file.read(file.context, 0, bytes, sizeof bytes))
        return false;
    const Header header = read_header(bytes);
    if (header.id_version != version)
        return false;
    if (map_width != nullptr && map_height != nullptr) {
        *map_width = static_cast<int32_t>(header.width);
        *map_height = static_cast<int32_t>(header.height);
    }
    return read_radar(file, header.overview_offset, picture) ||
           read_radar(file, header.minimap_offset, picture);
}

std::string palette_path(std::string_view kingdom) {
    std::string path = "palettes/";
    for (const char letter : kingdom)
        path.push_back(
            letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter
        );
    path += ".pcx";
    return path;
}

bool is_kingdoms(std::span<const uint8_t> bytes) noexcept {
    return bytes.size() >= sizeof(uint32_t) && load_le32(bytes.data()) == version;
}

ParseResult parse(std::span<const uint8_t> bytes) {
    if (bytes.size() > limit::input_bytes)
        return failure(ErrorCode::input_limit, 0, "TNT input exceeds 256 MiB limit");
    if (!fits(0, layout::header_bytes, bytes.size()))
        return failure(ErrorCode::truncated, 0, "truncated TNT header");

    Map map;
    map.header = read_header(bytes);
    if (map.header.id_version != version)
        return failure(ErrorCode::unsupported_version, 0, "unsupported TNT version");
    map.width = map.header.width;
    map.height = map.header.height;
    map.sea_level = map.header.sea_level;
    if (map.width > limit::attribute_dimension || map.height > limit::attribute_dimension)
        return failure(
            ErrorCode::dimension_limit,
            offsetof(Header, width),
            "TNT attribute dimensions exceed limit"
        );
    // Both sides are at most 4096, so the products below cannot overflow.
    const std::size_t cells = static_cast<std::size_t>(map.width) * map.height;
    if (cells > limit::attribute_cells)
        return failure(
            ErrorCode::dimension_limit, offsetof(Header, width), "TNT attribute cells exceed limit"
        );
    map.square_width = map.width / layout::cells_per_square_edge;
    map.square_height = map.height / layout::cells_per_square_edge;
    const std::size_t squares = static_cast<std::size_t>(map.square_width) * map.square_height;

    if (!fits(map.header.height_offset, cells, bytes.size()))
        return failure(
            ErrorCode::offset_out_of_range,
            offsetof(Header, height_offset),
            "TNT height map lies outside the file"
        );
    map.heights.assign(
        bytes.begin() + map.header.height_offset, bytes.begin() + map.header.height_offset + cells
    );

    if (!fits(map.header.feature_map_offset, cells * sizeof(uint16_t), bytes.size()))
        return failure(
            ErrorCode::offset_out_of_range,
            offsetof(Header, feature_map_offset),
            "TNT feature map lies outside the file"
        );
    map.feature_map.resize(cells);
    for (std::size_t i = 0; i < cells; ++i)
        map.feature_map[i] =
            load_le16(bytes.data() + map.header.feature_map_offset + i * sizeof(uint16_t));

    if (map.header.feature_count > limit::features)
        return failure(
            ErrorCode::count_limit,
            offsetof(Header, feature_count),
            "TNT feature count exceeds limit"
        );
    if (!fits(
            map.header.feature_offset,
            map.header.feature_count * tnt::layout::feature_record_bytes,
            bytes.size()
        ))
        return failure(
            ErrorCode::offset_out_of_range,
            offsetof(Header, feature_offset),
            "TNT feature table lies outside the file"
        );
    map.features.resize(map.header.feature_count);
    for (std::size_t i = 0; i < map.features.size(); ++i) {
        const uint8_t* record =
            bytes.data() + map.header.feature_offset + i * tnt::layout::feature_record_bytes;
        const uint8_t* name = record + tnt::layout::feature_name_offset;
        map.features[i].stored_index = load_le32(record);
        map.features[i].name.assign(
            name, std::find(name, name + tnt::layout::feature_name_bytes, uint8_t{0})
        );
    }

    if (!fits(map.header.texture_offset, squares * sizeof(uint32_t), bytes.size()))
        return failure(
            ErrorCode::offset_out_of_range,
            offsetof(Header, texture_offset),
            "TNT texture names lie outside the file"
        );
    map.textures.resize(squares);
    for (std::size_t i = 0; i < squares; ++i)
        map.textures[i] =
            load_le32(bytes.data() + map.header.texture_offset + i * sizeof(uint32_t));
    const std::array<std::pair<uint32_t, std::size_t>, 2> coordinates{{
        {map.header.texture_u_offset, offsetof(Header, texture_u_offset)},
        {map.header.texture_v_offset, offsetof(Header, texture_v_offset)},
    }};
    for (const auto& [at, field] : coordinates)
        if (!fits(at, squares, bytes.size()))
            return failure(
                ErrorCode::offset_out_of_range,
                field,
                "TNT texture coordinates lie outside the file"
            );
    map.texture_u.assign(
        bytes.begin() + map.header.texture_u_offset,
        bytes.begin() + map.header.texture_u_offset + squares
    );
    map.texture_v.assign(
        bytes.begin() + map.header.texture_v_offset,
        bytes.begin() + map.header.texture_v_offset + squares
    );

    if (auto error = read_picture(
            bytes, map.header.minimap_offset, offsetof(Header, minimap_offset), map.minimap
        ))
        return {std::nullopt, std::move(error)};
    if (auto error = read_picture(
            bytes, map.header.overview_offset, offsetof(Header, overview_offset), map.overview
        ))
        return {std::nullopt, std::move(error)};
    return {std::move(map), std::nullopt};
}

std::string texture_path(uint32_t name) {
    constexpr char digits[] = "0123456789abcdef";
    std::string path = "terrain/";
    for (std::size_t i = 0; i < kTextureNameDigits; ++i)
        path.push_back(digits[(name >> (4U * (kTextureNameDigits - 1 - i))) & 0xfU]);
    path += ".jpg";
    return path;
}

std::vector<tnt::FeaturePlacement> feature_placements(const Map& map) {
    std::vector<tnt::FeaturePlacement> placements;
    for (uint32_t y = 0; y < map.height; ++y)
        for (uint32_t x = 0; x < map.width; ++x) {
            const uint16_t feature = map.feature_map[static_cast<std::size_t>(y) * map.width + x];
            if (feature < map.features.size())
                placements.push_back({x, y, feature});
        }
    return placements;
}

} // namespace oa::formats::tnt::kingdoms
