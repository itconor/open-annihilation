// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

// A reader of baseline JPEG pictures, the kind TA: Kingdoms keeps its
// terrain in: sequential DCT, Huffman coded, eight bits a sample, one scan
// that holds every component. It reads a greyscale picture or a YCbCr one
// whose components are sampled once or twice along each axis, and returns
// packed RGB.
//
// The arithmetic is integer throughout, so a picture decodes to the same
// bytes on every platform. Samples a component holds at half size are
// brought to full size with a triangle filter. The results are close to
// another decoder's, not the same bytes.
#pragma once

#include "oa/base/bytes.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace oa::formats::jpeg {

namespace limit {
/// Most bytes of a file that is read.
inline constexpr std::size_t input_bytes = 256U * 1024U * 1024U;
/// Largest width or height.
inline constexpr uint32_t dimension = 16384;
/// Most pixels of a picture.
inline constexpr std::size_t pixels = 64U * 1024U * 1024U;
} // namespace limit

struct Picture {
    uint32_t width = 0;
    uint32_t height = 0;
    // width*height*3 bytes: red, green, blue, row-major.
    std::vector<uint8_t> rgb;
};

/// Tells whether a file opens with the JPEG start-of-image marker.
///
/// @param bytes the file, or its start
/// @return true when it holds the two marker bytes
[[nodiscard]] bool has_signature(std::span<const uint8_t> bytes) noexcept;

/// Decodes a baseline JPEG picture to RGB.
///
/// @param bytes the whole file
/// @return the picture; or, at its file offset, bad_signature for a file
///         that does not open with the start-of-image marker,
///         unsupported_version for a progressive, lossless, arithmetic-coded
///         or 12-bit picture, limit_exceeded for one over the limits,
///         truncated for a file that ends inside a segment or its image
///         data, or malformed for a segment, table, sampling or scan that
///         breaks the format's rules or lies outside what this reader takes
[[nodiscard]] base::bytes::Decoded<Picture> decode(std::span<const uint8_t> bytes);

} // namespace oa::formats::jpeg
