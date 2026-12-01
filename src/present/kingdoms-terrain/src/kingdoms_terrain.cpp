// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

#include "oa/present/kingdoms_terrain.hpp"

#include <algorithm>
#include <cstring>
#include <map>

namespace oa::present::kingdoms_terrain {
namespace {

namespace kingdoms = formats::tnt::kingdoms;
using base::bytes::DecodeCode;
using base::bytes::DecodeError;

constexpr uint32_t kSquare = static_cast<uint32_t>(kingdoms::layout::square_pixels);
constexpr std::size_t kChannels = 3;

} // namespace

uint32_t pixel_width(const kingdoms::Map& map) noexcept {
    return map.square_width * kSquare;
}

uint32_t pixel_height(const kingdoms::Map& map) noexcept {
    return map.square_height * kSquare;
}

std::vector<uint32_t> picture_names(const kingdoms::Map& map) {
    std::vector<uint32_t> names = map.textures;
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    return names;
}

base::bytes::Decoded<Surface>
render(const kingdoms::Map& map, const Pictures& pictures, Viewport viewport) {
    // A parsed map is at most 2048 squares a side, so nothing here overflows.
    const uint64_t terrain_width = pixel_width(map);
    const uint64_t terrain_height = pixel_height(map);
    if (viewport.width == 0 || viewport.height == 0)
        return DecodeError{DecodeCode::out_of_range, 0, "terrain viewport is empty"};
    if (viewport.x >= terrain_width || viewport.width > terrain_width - viewport.x ||
        viewport.y >= terrain_height || viewport.height > terrain_height - viewport.y)
        return DecodeError{
            DecodeCode::out_of_range, 0, "terrain viewport lies outside the terrain"
        };
    const std::size_t squares = static_cast<std::size_t>(map.square_width) * map.square_height;
    if (map.textures.size() != squares || map.texture_u.size() != squares ||
        map.texture_v.size() != squares)
        return DecodeError{DecodeCode::malformed, 0, "terrain map tables do not match its size"};
    const uint64_t pixels = static_cast<uint64_t>(viewport.width) * viewport.height;
    if (pixels > limit::pixels)
        return DecodeError{DecodeCode::limit_exceeded, 0, "terrain viewport exceeds pixel limit"};

    Surface surface;
    surface.width = viewport.width;
    surface.height = viewport.height;
    surface.rgb.assign(static_cast<std::size_t>(pixels) * kChannels, uint8_t{0});

    std::map<uint32_t, const formats::jpeg::Picture*> asked;
    const uint32_t first_column = viewport.x / kSquare;
    const uint32_t first_row = viewport.y / kSquare;
    const uint32_t last_column = (viewport.x + viewport.width - 1) / kSquare;
    const uint32_t last_row = (viewport.y + viewport.height - 1) / kSquare;
    for (uint32_t row = first_row; row <= last_row; ++row)
        for (uint32_t column = first_column; column <= last_column; ++column) {
            const std::size_t square = static_cast<std::size_t>(row) * map.square_width + column;
            const uint32_t name = map.textures[square];
            auto found = asked.find(name);
            if (found == asked.end())
                found = asked.emplace(name, pictures ? pictures(name) : nullptr).first;
            const formats::jpeg::Picture* picture = found->second;
            const uint64_t source_x = uint64_t{map.texture_u[square]} * kSquare;
            const uint64_t source_y = uint64_t{map.texture_v[square]} * kSquare;
            if (picture == nullptr || source_x + kSquare > picture->width ||
                source_y + kSquare > picture->height ||
                picture->rgb.size() !=
                    static_cast<std::size_t>(picture->width) * picture->height * kChannels) {
                ++surface.missing_squares;
                continue;
            }
            // The part of the square that lies inside the viewport.
            const uint32_t left = std::max(column * kSquare, viewport.x);
            const uint32_t right = std::min((column + 1) * kSquare, viewport.x + viewport.width);
            const uint32_t top = std::max(row * kSquare, viewport.y);
            const uint32_t bottom = std::min((row + 1) * kSquare, viewport.y + viewport.height);
            for (uint32_t y = top; y < bottom; ++y) {
                const std::size_t from =
                    (static_cast<std::size_t>(source_y + (y - row * kSquare)) * picture->width +
                     static_cast<std::size_t>(source_x + (left - column * kSquare))) *
                    kChannels;
                const std::size_t to = (static_cast<std::size_t>(y - viewport.y) * viewport.width +
                                        (left - viewport.x)) *
                                       kChannels;
                std::memcpy(
                    surface.rgb.data() + to,
                    picture->rgb.data() + from,
                    static_cast<std::size_t>(right - left) * kChannels
                );
            }
        }
    return surface;
}

} // namespace oa::present::kingdoms_terrain
