// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

// The terrain of a TA: Kingdoms map as pixels. The map holds none of its
// own: each 32-pixel square names a picture and the 32-pixel square of that
// picture it shows. This puts the squares together into packed RGB.
#pragma once

#include "oa/base/bytes.hpp"
#include "oa/formats/jpeg.hpp"
#include "oa/formats/tnt_kingdoms.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace oa::present::kingdoms_terrain {

namespace limit {
/// Most pixels of a surface.
inline constexpr std::size_t pixels = 256U * 1024U * 1024U;
} // namespace limit

// A rectangle of the terrain, in pixels from its top left corner.
struct Viewport {
    uint32_t x = 0;
    uint32_t y = 0;
    uint32_t width = 0;
    uint32_t height = 0;
};

struct Surface {
    uint32_t width = 0;
    uint32_t height = 0;
    // width*height*3 bytes: red, green, blue, row-major.
    std::vector<uint8_t> rgb;
    // Terrain squares inside the viewport left black: their picture was not
    // supplied, or it does not reach the square they name.
    uint32_t missing_squares = 0;
};

/// Supplies a decoded terrain picture by the name a map gives it.
///
/// @param name a value of formats::tnt::kingdoms::Map::textures
/// @return the picture, which must stay alive until render() returns; or
///         null when there is none
using Pictures = std::function<const formats::jpeg::Picture*(uint32_t name)>;

/// Returns the width of a map's terrain.
///
/// @param map parsed map
/// @return its terrain squares across, times 32 pixels
[[nodiscard]] uint32_t pixel_width(const formats::tnt::kingdoms::Map& map) noexcept;

/// Returns the height of a map's terrain.
///
/// @param map parsed map
/// @return its terrain squares down, times 32 pixels
[[nodiscard]] uint32_t pixel_height(const formats::tnt::kingdoms::Map& map) noexcept;

/// Lists the pictures a map's terrain is made of.
///
/// @param map parsed map
/// @return each distinct value of Map::textures, ascending
[[nodiscard]] std::vector<uint32_t> picture_names(const formats::tnt::kingdoms::Map& map);

/// Draws a rectangle of a map's terrain.
///
/// Each pixel is copied from the picture its terrain square names, at the
/// square of the picture the map gives. Nothing is filtered or lit.
///
/// @param map parsed map
/// @param pictures the map's terrain pictures; asked once for each distinct
///        name inside the viewport
/// @param viewport the rectangle to draw
/// @return the surface; or out_of_range for an empty viewport or one that
///         does not lie inside the terrain, or limit_exceeded for one over
///         limit::pixels
[[nodiscard]] base::bytes::Decoded<Surface>
render(const formats::tnt::kingdoms::Map& map, const Pictures& pictures, Viewport viewport);

} // namespace oa::present::kingdoms_terrain
