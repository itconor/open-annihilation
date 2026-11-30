// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

#include "oa/formats/tnt.hpp"
#include "oa/formats/tnt_kingdoms.hpp"
#include "oa/formats/ota.hpp"
#include "oa/platform/files.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace {
void hash_byte(uint64_t& hash, uint8_t value) {
    hash ^= value;
    hash *= 1099511628211ULL;
}

void hash_word(uint64_t& hash, uint16_t value) {
    hash_byte(hash, static_cast<uint8_t>(value));
    hash_byte(hash, static_cast<uint8_t>(value >> 8U));
}

/// Prints one line for a TA: Kingdoms map: its size in cells, its feature
/// count, the sizes of its two pictures and a hash of everything decoded.
///
/// @param path the map's path, as printed
/// @param bytes the whole file
/// @return false when the map does not parse
bool list_kingdoms(const std::string& path, const std::vector<uint8_t>& bytes) {
    const auto result = oa::formats::tnt::kingdoms::parse(bytes);
    if (!result.ok()) {
        std::cerr << path << '\t' << static_cast<int>(result.error->code) << '\t'
                  << result.error->offset << '\t' << result.error->message << '\n';
        return false;
    }
    const auto& map = *result.map;
    uint64_t hash = 14695981039346656037ULL;
    for (const auto height : map.heights)
        hash_byte(hash, height);
    for (const auto feature : map.feature_map)
        hash_word(hash, feature);
    for (const auto& feature : map.features)
        for (const char c : feature.name)
            hash_byte(hash, static_cast<uint8_t>(c));
    for (const auto texture : map.textures) {
        hash_word(hash, static_cast<uint16_t>(texture));
        hash_word(hash, static_cast<uint16_t>(texture >> 16U));
    }
    for (const auto u : map.texture_u)
        hash_byte(hash, u);
    for (const auto v : map.texture_v)
        hash_byte(hash, v);
    for (const auto* picture : {&map.minimap, &map.overview})
        if (*picture)
            for (const auto pixel : (*picture)->palette_indices)
                hash_byte(hash, pixel);
    const auto pixels = [](const std::optional<oa::formats::tnt::kingdoms::Picture>& picture) {
        return picture ? picture->palette_indices.size() : std::size_t{0};
    };
    std::cout << path << "\tkingdoms\t" << map.width << '\t' << map.height << '\t'
              << map.features.size() << '\t' << pixels(map.minimap) << '\t' << pixels(map.overview)
              << '\t' << std::hex << std::setw(16) << std::setfill('0') << hash << std::dec
              << std::setfill(' ') << '\n';
    return true;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2)
        return 2;
    bool failed = false;
    for (int argument = 1; argument < argc; ++argument) {
        const std::filesystem::path path(argv[argument]);
        std::ifstream stream(path, std::ios::binary);
        const std::vector<uint8_t> bytes{
            std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()
        };
        auto extension = oa::platform::path_to_utf8(path.extension());
        std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        if (extension == ".ota") {
            const std::string text(bytes.begin(), bytes.end());
            const auto result = oa::formats::ota::parse(text);
            if (!result.ok()) {
                std::cerr << oa::platform::path_to_utf8(path) << '\t'
                          << static_cast<int>(result.error->code) << '\t' << result.error->offset
                          << '\t' << result.error->message << '\n';
                failed = true;
                continue;
            }
            std::size_t starts = 0;
            for (const auto& schema : result.metadata->schemas)
                starts += schema.start_positions.size();
            std::cout << oa::platform::path_to_utf8(path) << '\t' << result.metadata->schemas.size()
                      << '\t' << starts << '\t' << result.metadata->mission_name << '\n';
            continue;
        }
        if (oa::formats::tnt::kingdoms::is_kingdoms(bytes)) {
            failed = !list_kingdoms(oa::platform::path_to_utf8(path), bytes) || failed;
            continue;
        }
        const auto result = oa::formats::tnt::parse(bytes);
        if (!result.ok()) {
            std::cerr << oa::platform::path_to_utf8(path) << '\t'
                      << static_cast<int>(result.error->code) << '\t' << result.error->offset
                      << '\t' << result.error->message << '\n';
            failed = true;
            continue;
        }
        uint64_t hash = 14695981039346656037ULL;
        for (const auto tile : result.map->tile_indices)
            hash_word(hash, tile);
        for (const auto& attribute : result.map->attributes) {
            hash_byte(hash, attribute.height);
            hash_word(hash, attribute.feature);
            hash_byte(hash, attribute.padding);
        }
        for (const auto pixel : result.map->tile_palette_indices)
            hash_byte(hash, pixel);
        std::cout << oa::platform::path_to_utf8(path) << '\t' << result.map->attribute_width << '\t'
                  << result.map->attribute_height << '\t' << result.map->tile_count << '\t'
                  << result.map->features.size() << '\t'
                  << (result.map->minimap ? result.map->minimap->palette_indices.size() : 0U)
                  << '\t' << std::hex << std::setw(16) << std::setfill('0') << hash << std::dec
                  << '\n';
    }
    return failed ? 1 : 0;
}
