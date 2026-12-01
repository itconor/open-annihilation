// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

// The terrain of a TA: Kingdoms map put together from pictures made here:
// every pixel of a whole map and of a crop that cuts through squares, the
// squares left black, and the viewports refused.

#include "oa/present/kingdoms_terrain.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace terrain = oa::present::kingdoms_terrain;
namespace kingdoms = oa::formats::tnt::kingdoms;
using oa::base::bytes::DecodeCode;
using oa::formats::jpeg::Picture;

namespace {

void require(bool condition, std::string_view message) {
    if (!condition)
        throw std::runtime_error(std::string(message));
}

constexpr uint32_t kSquare = 32;

/// The colour a picture made by picture() holds at a pixel.
uint32_t colour(uint32_t name, uint32_t x, uint32_t y) {
    return ((name * 37U + x) & 0xffU) << 16U | ((name * 11U + y) & 0xffU) << 8U |
           ((x * 3U + y * 5U) & 0xffU);
}

/// Makes a picture whose every pixel tells its name and place.
Picture picture(uint32_t name, uint32_t width, uint32_t height) {
    Picture made;
    made.width = width;
    made.height = height;
    for (uint32_t y = 0; y < height; ++y)
        for (uint32_t x = 0; x < width; ++x) {
            const uint32_t rgb = colour(name, x, y);
            made.rgb.push_back(static_cast<uint8_t>(rgb >> 16U));
            made.rgb.push_back(static_cast<uint8_t>(rgb >> 8U));
            made.rgb.push_back(static_cast<uint8_t>(rgb));
        }
    return made;
}

struct Square {
    uint32_t name{};
    uint8_t u{};
    uint8_t v{};
};

// Three squares across and two down. Picture 7 is 96 by 64, picture 9 is
// 64 by 32; picture 5 is never supplied, and the last square names a column
// picture 9 does not reach.
constexpr Square kSquares[] = {
    {7, 2, 1},
    {9, 1, 0},
    {7, 0, 0},
    {5, 0, 0},
    {7, 1, 1},
    {9, 2, 0},
};
constexpr uint32_t kColumns = 3;
constexpr uint32_t kRows = 2;

kingdoms::Map make_map() {
    kingdoms::Map map;
    map.width = kColumns * 2;
    map.height = kRows * 2;
    map.square_width = kColumns;
    map.square_height = kRows;
    for (const auto& square : kSquares) {
        map.textures.push_back(square.name);
        map.texture_u.push_back(square.u);
        map.texture_v.push_back(square.v);
    }
    return map;
}

uint32_t pixel(const terrain::Surface& surface, uint32_t x, uint32_t y) {
    const std::size_t at = (static_cast<std::size_t>(y) * surface.width + x) * 3;
    return static_cast<uint32_t>(surface.rgb[at]) << 16U |
           static_cast<uint32_t>(surface.rgb[at + 1]) << 8U | surface.rgb[at + 2];
}

/// What a terrain pixel must be: the named picture's pixel, or black for a
/// square that has none.
uint32_t expected(uint32_t x, uint32_t y) {
    const std::size_t index = static_cast<std::size_t>(y / kSquare) * kColumns + x / kSquare;
    if (index == 3 || index == 5)
        return 0;
    const Square& square = kSquares[index];
    return colour(square.name, square.u * kSquare + x % kSquare, square.v * kSquare + y % kSquare);
}

void run() {
    const kingdoms::Map map = make_map();
    const Picture seven = picture(7, 96, 64);
    const Picture nine = picture(9, 64, 32);
    std::vector<uint32_t> asked;
    const terrain::Pictures pictures = [&](uint32_t name) -> const Picture* {
        asked.push_back(name);
        if (name == 7)
            return &seven;
        if (name == 9)
            return &nine;
        return nullptr;
    };

    require(terrain::pixel_width(map) == 96 && terrain::pixel_height(map) == 64, "terrain size");
    require(terrain::picture_names(map) == std::vector<uint32_t>({5, 7, 9}), "picture names");

    const auto whole = terrain::render(map, pictures, {0, 0, 96, 64});
    require(whole.ok(), "whole map renders");
    require(whole.value->width == 96 && whole.value->height == 64, "whole map size");
    require(whole.value->rgb.size() == 96U * 64U * 3U, "whole map bytes");
    require(whole.value->missing_squares == 2, "two squares have no picture");
    require(asked.size() == 3, "each picture is asked for once");
    for (uint32_t y = 0; y < 64; ++y)
        for (uint32_t x = 0; x < 96; ++x)
            require(pixel(*whole.value, x, y) == expected(x, y), "whole map pixel");

    // A crop whose every edge cuts through a square.
    const terrain::Viewport crop{17, 9, 61, 40};
    const auto part = terrain::render(map, pictures, crop);
    require(part.ok(), "crop renders");
    require(part.value->width == crop.width && part.value->height == crop.height, "crop size");
    require(part.value->missing_squares == 2, "the crop touches both squares with no picture");
    for (uint32_t y = 0; y < crop.height; ++y)
        for (uint32_t x = 0; x < crop.width; ++x)
            require(pixel(*part.value, x, y) == expected(crop.x + x, crop.y + y), "crop pixel");

    // One pixel, the last of the terrain.
    const auto corner = terrain::render(map, pictures, {95, 63, 1, 1});
    require(corner.ok() && corner.value->rgb.size() == 3, "corner renders");
    require(corner.value->missing_squares == 1, "corner square has no picture");

    // No source of pictures leaves every square black.
    const auto bare = terrain::render(map, {}, {0, 0, 96, 64});
    require(bare.ok() && bare.value->missing_squares == 6, "no pictures");
    for (const auto byte : bare.value->rgb)
        require(byte == 0, "no pictures is black");

    // A picture whose pixels do not match its size is not read.
    Picture lying = seven;
    lying.rgb.resize(10);
    const auto cut =
        terrain::render(map, [&](uint32_t) -> const Picture* { return &lying; }, {0, 0, 96, 64});
    require(cut.ok() && cut.value->missing_squares == 6, "a short picture is not read");

    const auto refused = [&](terrain::Viewport viewport, DecodeCode code, std::string_view what) {
        const auto result = terrain::render(map, pictures, viewport);
        require(!result.ok() && result.error.code == code, what);
    };
    refused({0, 0, 0, 10}, DecodeCode::out_of_range, "empty width");
    refused({0, 0, 10, 0}, DecodeCode::out_of_range, "empty height");
    refused({96, 0, 1, 1}, DecodeCode::out_of_range, "past the right edge");
    refused({0, 64, 1, 1}, DecodeCode::out_of_range, "past the bottom edge");
    refused({90, 0, 7, 1}, DecodeCode::out_of_range, "over the right edge");
    refused({0, 60, 1, 5}, DecodeCode::out_of_range, "over the bottom edge");
    refused({1, 1, 0xffffffffU, 0xffffffffU}, DecodeCode::out_of_range, "wrapping size");

    kingdoms::Map torn = map;
    torn.texture_v.pop_back();
    require(
        terrain::render(torn, pictures, {0, 0, 96, 64}).error.code == DecodeCode::malformed,
        "tables shorter than the map"
    );

    // A map too large to draw whole is refused before it is allocated.
    kingdoms::Map large;
    large.square_width = 2048;
    large.square_height = 2048;
    large.textures.assign(2048U * 2048U, 0);
    large.texture_u.assign(2048U * 2048U, 0);
    large.texture_v.assign(2048U * 2048U, 0);
    const auto over = terrain::render(large, {}, {0, 0, 65536, 65536});
    require(!over.ok() && over.error.code == DecodeCode::limit_exceeded, "pixel limit");
}

} // namespace

int main() {
    try {
        run();
    } catch (const std::exception& error) {
        std::cerr << "kingdoms-terrain: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
