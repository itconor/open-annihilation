// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

#include "oa/formats/jpeg.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <new>
#include <utility>

namespace oa::formats::jpeg {
namespace {

using base::bytes::DecodeCode;
using base::bytes::Decoded;
using base::bytes::DecodeError;

// Markers, the byte after 0xFF.
constexpr uint8_t kStartOfImage = 0xD8;
constexpr uint8_t kEndOfImage = 0xD9;
constexpr uint8_t kStartOfScan = 0xDA;
constexpr uint8_t kQuantTables = 0xDB;
constexpr uint8_t kRestartInterval = 0xDD;
constexpr uint8_t kHuffmanTables = 0xC4;
constexpr uint8_t kBaselineFrame = 0xC0;
constexpr uint8_t kExtendedFrame = 0xC1;
constexpr uint8_t kFirstFrame = 0xC0;
constexpr uint8_t kLastFrame = 0xCF;
constexpr uint8_t kArithmeticConditioning = 0xCC;
constexpr uint8_t kFirstRestart = 0xD0;
constexpr uint8_t kLastRestart = 0xD7;
constexpr uint8_t kTemporary = 0x01;

constexpr std::size_t kBlockEdge = 8;
constexpr std::size_t kBlockSize = kBlockEdge * kBlockEdge;
constexpr std::size_t kTableSlots = 4;
constexpr std::size_t kMaxComponents = 3;
constexpr std::size_t kCodeLengths = 16;
constexpr std::size_t kMaxSymbols = 256;
constexpr int kSamplePrecision = 8;
constexpr int kMaxDcCategory = 11;
constexpr int kMaxAcCategory = 10;

// The order coefficients are stored in: zigzag position to block position.
constexpr std::array<uint8_t, kBlockSize> kZigzag = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
    41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
    30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

// kBasis[u][x] = round(8192 * C(u)/2 * cos((2x+1) * u * pi / 16)), with
// C(0) = 1/sqrt(2) and C(u) = 1 otherwise: the inverse transform's weight of
// frequency u at sample x, in 13-bit fixed point.
constexpr int kBasisBits = 13;
constexpr int32_t kBasis[kBlockEdge][kBlockEdge] = {
    {2896, 2896, 2896, 2896, 2896, 2896, 2896, 2896},
    {4017, 3406, 2276, 799, -799, -2276, -3406, -4017},
    {3784, 1567, -1567, -3784, -3784, -1567, 1567, 3784},
    {3406, -799, -4017, -2276, 2276, 4017, 799, -3406},
    {2896, -2896, -2896, 2896, 2896, -2896, -2896, 2896},
    {2276, -4017, 799, 3406, -3406, -799, 4017, -2276},
    {1567, -3784, 3784, -1567, -1567, 3784, -3784, 1567},
    {799, -2276, 3406, -4017, 4017, -3406, 2276, -799},
};
// The first pass keeps three fraction bits; the second removes them.
constexpr int kFirstPassBits = kBasisBits - 3;
constexpr int kSecondPassBits = kBasisBits + 3;
constexpr int32_t kCoefficientLimit = 32767;
constexpr int32_t kSampleCentre = 128;

// YCbCr to RGB, in 16-bit fixed point: 1.402, 0.344136, 0.714136, 1.772.
constexpr int kColourBits = 16;
constexpr int32_t kRedFromCr = 91881;
constexpr int32_t kGreenFromCb = 22553;
constexpr int32_t kGreenFromCr = 46802;
constexpr int32_t kBlueFromCb = 116130;

[[nodiscard]] DecodeError fault(DecodeCode code, std::size_t at, const char* message) noexcept {
    return DecodeError{code, at, message};
}

[[nodiscard]] uint8_t clamp_sample(int32_t value) noexcept {
    return static_cast<uint8_t>(std::clamp(value, 0, 255));
}

// One Huffman table, as lookups by code length.
struct HuffmanTable {
    bool defined = false;
    // The largest code of each length, or -1 when the length has none; the
    // first code of each length and where its symbols start.
    std::array<int32_t, kCodeLengths + 1> largest{};
    std::array<int32_t, kCodeLengths + 1> first{};
    std::array<int32_t, kCodeLengths + 1> symbol_at{};
    std::array<uint8_t, kMaxSymbols> symbols{};
};

struct Component {
    uint8_t id = 0;
    uint32_t horizontal = 1;
    uint32_t vertical = 1;
    uint8_t quant = 0;
    uint8_t dc_table = 0;
    uint8_t ac_table = 0;
    // The plane holds whole blocks: blocks_wide*8 by blocks_high*8 samples.
    uint32_t blocks_wide = 0;
    uint32_t blocks_high = 0;
    std::vector<uint8_t> plane;
    int32_t prediction = 0;
};

// Reads the entropy-coded data of a scan a bit at a time, removing the zero
// byte stuffed after each 0xFF.
class BitReader {
  public:

    BitReader(std::span<const uint8_t> bytes, std::size_t at) noexcept : bytes_(bytes), at_(at) {}

    /// Reads one bit.
    ///
    /// @return 0 or 1, or -1 when the data has ended: at the end of the
    ///         file or at a marker
    [[nodiscard]] int bit() noexcept {
        if (count_ == 0) {
            if (at_ >= bytes_.size())
                return -1;
            const uint8_t byte = bytes_[at_];
            if (byte == 0xFF) {
                if (at_ + 1 >= bytes_.size() || bytes_[at_ + 1] != 0)
                    return -1;
                at_ += 2;
            } else {
                ++at_;
            }
            current_ = byte;
            count_ = 8;
        }
        --count_;
        return (current_ >> count_) & 1;
    }

    /// Reads `count` bits, most significant first.
    ///
    /// @param count 0 to 16
    /// @return the bits, or -1 when the data ended first
    [[nodiscard]] int32_t bits(int count) noexcept {
        int32_t value = 0;
        for (int i = 0; i < count; ++i) {
            const int next = bit();
            if (next < 0)
                return -1;
            value = (value << 1) | next;
        }
        return value;
    }

    /// Drops the bits left of the current byte.
    void align() noexcept { count_ = 0; }

    /// Returns the offset of the next unread byte.
    [[nodiscard]] std::size_t position() const noexcept { return at_; }

    /// Steps over `count` bytes, for a marker read in place.
    void skip(std::size_t count) noexcept { at_ += count; }

  private:

    std::span<const uint8_t> bytes_;
    std::size_t at_;
    uint32_t current_ = 0;
    int count_ = 0;
};

/// Reads one Huffman-coded symbol.
///
/// @return the symbol, -1 when the data ended, or -2 for a code the table
///         does not hold
[[nodiscard]] int read_symbol(BitReader& reader, const HuffmanTable& table) noexcept {
    int32_t code = 0;
    for (std::size_t length = 1; length <= kCodeLengths; ++length) {
        const int next = reader.bit();
        if (next < 0)
            return -1;
        code = (code << 1) | next;
        if (table.largest[length] >= 0 && code <= table.largest[length])
            return table.symbols[static_cast<std::size_t>(
                table.symbol_at[length] + code - table.first[length]
            )];
    }
    return -2;
}

/// Turns `count` received bits into the signed value of that category.
[[nodiscard]] int32_t extend(int32_t value, int count) noexcept {
    return value < (1 << (count - 1)) ? value - (1 << count) + 1 : value;
}

/// Runs the inverse transform over one block of dequantised coefficients
/// and writes its 64 samples.
///
/// @param coefficients the block, row-major by vertical then horizontal frequency
/// @param[out] out the first sample of the block's place in its plane
/// @param stride samples in one row of the plane
void inverse_transform(
    const std::array<int32_t, kBlockSize>& coefficients, uint8_t* out, std::size_t stride
) noexcept {
    // Down the columns first, then along the rows.
    std::array<int32_t, kBlockSize> columns{};
    for (std::size_t u = 0; u < kBlockEdge; ++u)
        for (std::size_t y = 0; y < kBlockEdge; ++y) {
            int32_t sum = 0;
            for (std::size_t v = 0; v < kBlockEdge; ++v)
                sum += kBasis[v][y] * coefficients[v * kBlockEdge + u];
            columns[y * kBlockEdge + u] = (sum + (1 << (kFirstPassBits - 1))) >> kFirstPassBits;
        }
    for (std::size_t y = 0; y < kBlockEdge; ++y)
        for (std::size_t x = 0; x < kBlockEdge; ++x) {
            int64_t sum = 0;
            for (std::size_t u = 0; u < kBlockEdge; ++u)
                sum += static_cast<int64_t>(kBasis[u][x]) * columns[y * kBlockEdge + u];
            const auto sample = static_cast<int32_t>(
                (sum + (int64_t{1} << (kSecondPassBits - 1))) >> kSecondPassBits
            );
            out[y * stride + x] = clamp_sample(sample + kSampleCentre);
        }
}

struct Decoder {
    std::span<const uint8_t> bytes;
    std::array<std::array<uint16_t, kBlockSize>, kTableSlots> quant{};
    std::array<bool, kTableSlots> quant_defined{};
    std::array<HuffmanTable, kTableSlots> dc{};
    std::array<HuffmanTable, kTableSlots> ac{};
    std::array<Component, kMaxComponents> components{};
    std::size_t component_count = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t max_horizontal = 1;
    uint32_t max_vertical = 1;
    uint32_t restart_interval = 0;
    bool frame_seen = false;
    bool scan_seen = false;

    [[nodiscard]] uint16_t be16(std::size_t at) const noexcept {
        return static_cast<uint16_t>((bytes[at] << 8U) | bytes[at + 1]);
    }

    [[nodiscard]] DecodeError read_quant_tables(std::size_t at, std::size_t end) {
        while (at < end) {
            const uint8_t info = bytes[at++];
            const std::size_t slot = info & 0x0FU;
            const bool wide = (info >> 4U) != 0;
            if (slot >= kTableSlots || (info >> 4U) > 1)
                return fault(DecodeCode::malformed, at - 1, "invalid JPEG quantisation table");
            const std::size_t size = wide ? 2 * kBlockSize : kBlockSize;
            if (end - at < size)
                return fault(DecodeCode::malformed, at, "short JPEG quantisation table");
            for (std::size_t i = 0; i < kBlockSize; ++i)
                quant[slot][kZigzag[i]] = wide ? be16(at + 2 * i) : bytes[at + i];
            quant_defined[slot] = true;
            at += size;
        }
        return {};
    }

    [[nodiscard]] DecodeError read_huffman_tables(std::size_t at, std::size_t end) {
        while (at < end) {
            const uint8_t info = bytes[at];
            const std::size_t slot = info & 0x0FU;
            if (slot >= kTableSlots || (info >> 4U) > 1)
                return fault(DecodeCode::malformed, at, "invalid JPEG Huffman table");
            if (end - at < 1 + kCodeLengths)
                return fault(DecodeCode::malformed, at, "short JPEG Huffman table");
            HuffmanTable& table = (info >> 4U) == 0 ? dc[slot] : ac[slot];
            table = HuffmanTable{};
            const std::size_t counts = at + 1;
            int32_t code = 0;
            int32_t symbol = 0;
            for (std::size_t length = 1; length <= kCodeLengths; ++length) {
                const int32_t count = bytes[counts + length - 1];
                table.first[length] = code;
                table.symbol_at[length] = symbol;
                table.largest[length] = count == 0 ? -1 : code + count - 1;
                // Codes of a length must fit in that many bits.
                if (count != 0 && code + count > (1 << length))
                    return fault(DecodeCode::malformed, at, "JPEG Huffman codes overflow");
                code = (code + count) << 1;
                symbol += count;
            }
            const auto total = static_cast<std::size_t>(symbol);
            at = counts + kCodeLengths;
            if (total > kMaxSymbols || end - at < total)
                return fault(DecodeCode::malformed, at, "short JPEG Huffman table");
            std::copy_n(
                bytes.begin() + static_cast<std::ptrdiff_t>(at), total, table.symbols.begin()
            );
            table.defined = true;
            at += total;
        }
        return {};
    }

    [[nodiscard]] DecodeError read_frame(std::size_t at, std::size_t end) {
        constexpr std::size_t fixed = 6;
        constexpr std::size_t per_component = 3;
        if (frame_seen)
            return fault(DecodeCode::malformed, at, "second JPEG frame");
        if (end - at < fixed)
            return fault(DecodeCode::malformed, at, "short JPEG frame header");
        if (bytes[at] != kSamplePrecision)
            return fault(DecodeCode::unsupported_version, at, "JPEG sample precision is not 8");
        height = be16(at + 1);
        width = be16(at + 3);
        component_count = bytes[at + 5];
        if (width == 0 || height == 0)
            return fault(DecodeCode::malformed, at + 1, "JPEG picture has no size");
        if (width > limit::dimension || height > limit::dimension ||
            static_cast<std::size_t>(width) * height > limit::pixels)
            return fault(DecodeCode::limit_exceeded, at + 1, "JPEG picture exceeds the size limit");
        if (component_count != 1 && component_count != kMaxComponents)
            return fault(DecodeCode::malformed, at + 5, "JPEG picture has 2 or over 3 components");
        if (end - at != fixed + component_count * per_component)
            return fault(DecodeCode::malformed, at, "JPEG frame header has the wrong length");
        for (std::size_t i = 0; i < component_count; ++i) {
            const std::size_t record = at + fixed + i * per_component;
            Component& component = components[i];
            component.id = bytes[record];
            component.horizontal = bytes[record + 1] >> 4U;
            component.vertical = bytes[record + 1] & 0x0FU;
            component.quant = bytes[record + 2];
            if (component.horizontal < 1 || component.horizontal > 2 || component.vertical < 1 ||
                component.vertical > 2)
                return fault(
                    DecodeCode::malformed, record + 1, "JPEG sampling factor is not 1 or 2"
                );
            if (component.quant >= kTableSlots)
                return fault(DecodeCode::malformed, record + 2, "invalid JPEG quantisation table");
            for (std::size_t other = 0; other < i; ++other)
                if (components[other].id == component.id)
                    return fault(DecodeCode::malformed, record, "JPEG component named twice");
            max_horizontal = std::max(max_horizontal, component.horizontal);
            max_vertical = std::max(max_vertical, component.vertical);
        }
        // A picture of one component is stored a block at a time.
        if (component_count == 1) {
            components[0].horizontal = components[0].vertical = 1;
            max_horizontal = max_vertical = 1;
        }
        const uint32_t unit_wide = max_horizontal * kBlockEdge;
        const uint32_t unit_high = max_vertical * kBlockEdge;
        const uint32_t units_wide = (width + unit_wide - 1) / unit_wide;
        const uint32_t units_high = (height + unit_high - 1) / unit_high;
        for (std::size_t i = 0; i < component_count; ++i) {
            Component& component = components[i];
            component.blocks_wide = units_wide * component.horizontal;
            component.blocks_high = units_high * component.vertical;
            component.plane.assign(
                static_cast<std::size_t>(component.blocks_wide) * component.blocks_high *
                    kBlockSize,
                0
            );
        }
        frame_seen = true;
        return {};
    }

    /// Reads a scan header and decodes the scan's blocks into the planes.
    ///
    /// @param at offset of the header's first byte, after its length
    /// @param end offset just past the header
    /// @param[out] next offset of the marker that follows the image data
    [[nodiscard]] DecodeError read_scan(std::size_t at, std::size_t end, std::size_t& next) {
        if (!frame_seen)
            return fault(DecodeCode::malformed, at, "JPEG scan before its frame");
        if (scan_seen)
            return fault(DecodeCode::malformed, at, "JPEG picture has more than one scan");
        if (end - at != 1 + component_count * 2 + 3 || bytes[at] != component_count)
            return fault(
                DecodeCode::malformed, at, "JPEG scan does not hold every component of the frame"
            );
        for (std::size_t i = 0; i < component_count; ++i) {
            const std::size_t record = at + 1 + i * 2;
            Component& component = components[i];
            if (bytes[record] != component.id)
                return fault(DecodeCode::malformed, record, "JPEG scan components out of order");
            component.dc_table = bytes[record + 1] >> 4U;
            component.ac_table = bytes[record + 1] & 0x0FU;
            if (component.dc_table >= kTableSlots || component.ac_table >= kTableSlots ||
                !dc[component.dc_table].defined || !ac[component.ac_table].defined)
                return fault(DecodeCode::malformed, record + 1, "JPEG scan names a missing table");
            if (!quant_defined[component.quant])
                return fault(DecodeCode::malformed, record, "JPEG scan names a missing table");
            component.prediction = 0;
        }
        // Spectral selection 0 to 63 with no successive approximation.
        const std::size_t tail = at + 1 + component_count * 2;
        if (bytes[tail] != 0 || bytes[tail + 1] != kBlockSize - 1 || bytes[tail + 2] != 0)
            return fault(DecodeCode::malformed, tail, "JPEG scan is not a whole sequential scan");
        scan_seen = true;

        BitReader reader(bytes, end);
        const uint32_t units_wide = components[0].blocks_wide / components[0].horizontal;
        const uint32_t units_high = components[0].blocks_high / components[0].vertical;
        uint32_t until_restart = restart_interval;
        uint8_t expected_restart = kFirstRestart;
        for (uint32_t unit_y = 0; unit_y < units_high; ++unit_y)
            for (uint32_t unit_x = 0; unit_x < units_wide; ++unit_x) {
                if (restart_interval != 0 && until_restart == 0) {
                    reader.align();
                    const std::size_t marker = reader.position();
                    if (bytes.size() - marker < 2)
                        return fault(DecodeCode::truncated, marker, "truncated JPEG image data");
                    if (bytes[marker] != 0xFF || bytes[marker + 1] != expected_restart)
                        return fault(DecodeCode::malformed, marker, "missing JPEG restart marker");
                    reader.skip(2);
                    expected_restart =
                        expected_restart == kLastRestart ? kFirstRestart : expected_restart + 1;
                    until_restart = restart_interval;
                    for (std::size_t i = 0; i < component_count; ++i)
                        components[i].prediction = 0;
                }
                if (restart_interval != 0)
                    --until_restart;
                for (std::size_t i = 0; i < component_count; ++i) {
                    Component& component = components[i];
                    for (uint32_t block_y = 0; block_y < component.vertical; ++block_y)
                        for (uint32_t block_x = 0; block_x < component.horizontal; ++block_x) {
                            const std::size_t column = unit_x * component.horizontal + block_x;
                            const std::size_t row = unit_y * component.vertical + block_y;
                            const std::size_t stride = component.blocks_wide * kBlockEdge;
                            if (const auto error = read_block(
                                    reader,
                                    component,
                                    component.plane.data() + row * kBlockEdge * stride +
                                        column * kBlockEdge,
                                    stride
                                );
                                error.code != DecodeCode::none)
                                return error;
                        }
                }
            }
        reader.align();
        next = reader.position();
        return {};
    }

    [[nodiscard]] DecodeError
    read_block(BitReader& reader, Component& component, uint8_t* out, std::size_t stride) const {
        const auto ended = [&](int value) {
            return value == -1
                       ? fault(
                             DecodeCode::truncated, reader.position(), "truncated JPEG image data"
                         )
                       : fault(
                             DecodeCode::malformed, reader.position(), "invalid JPEG Huffman code"
                         );
        };
        const std::array<uint16_t, kBlockSize>& table = quant[component.quant];
        std::array<int32_t, kBlockSize> coefficients{};
        const int category = read_symbol(reader, dc[component.dc_table]);
        if (category < 0)
            return ended(category);
        if (category > kMaxDcCategory)
            return fault(DecodeCode::malformed, reader.position(), "invalid JPEG DC category");
        if (category != 0) {
            const int32_t received = reader.bits(category);
            if (received < 0)
                return ended(-1);
            // Held to the range a coefficient may take, so a damaged file
            // cannot run it past what an int holds.
            component.prediction = std::clamp(
                component.prediction + extend(received, category),
                -kCoefficientLimit,
                kCoefficientLimit
            );
        }
        coefficients[0] =
            std::clamp(component.prediction * table[0], -kCoefficientLimit, kCoefficientLimit);
        for (std::size_t k = 1; k < kBlockSize;) {
            const int symbol = read_symbol(reader, ac[component.ac_table]);
            if (symbol < 0)
                return ended(symbol);
            const std::size_t run = static_cast<std::size_t>(symbol) >> 4U;
            const int size = symbol & 0x0F;
            if (size == 0) {
                // Sixteen zeros, or the end of the block.
                if (run != 15)
                    break;
                k += 16;
                continue;
            }
            k += run;
            if (k >= kBlockSize || size > kMaxAcCategory)
                return fault(DecodeCode::malformed, reader.position(), "invalid JPEG AC code");
            const int32_t received = reader.bits(size);
            if (received < 0)
                return ended(-1);
            coefficients[kZigzag[k]] = std::clamp(
                extend(received, size) * table[kZigzag[k]], -kCoefficientLimit, kCoefficientLimit
            );
            ++k;
        }
        inverse_transform(coefficients, out, stride);
        return {};
    }

    /// Returns one component's samples at the picture's full size, each
    /// scaled by the returned factor.
    ///
    /// A component held at half size along an axis is doubled with a
    /// triangle filter: each sample is three parts its nearest stored sample
    /// and one part the next nearest, the edge repeating.
    ///
    /// @param component the component
    /// @param[out] scale what every returned value is multiplied by: 1, 4 or 16
    /// @return width*height values, row-major
    [[nodiscard]] std::vector<int32_t> full_size(const Component& component, int32_t& scale) const {
        const std::size_t stride = component.blocks_wide * kBlockEdge;
        const bool wide = component.horizontal == max_horizontal;
        const bool tall = component.vertical == max_vertical;
        // The stored samples that cover the picture.
        const std::size_t stored_wide = wide ? width : (width + 1) / 2;
        const std::size_t stored_high = tall ? height : (height + 1) / 2;
        std::vector<int32_t> rows(static_cast<std::size_t>(width) * stored_high);
        for (std::size_t y = 0; y < stored_high; ++y) {
            const uint8_t* in = component.plane.data() + y * stride;
            int32_t* out = rows.data() + y * width;
            if (wide) {
                for (std::size_t x = 0; x < width; ++x)
                    out[x] = in[x];
                continue;
            }
            for (std::size_t x = 0; x < width; ++x) {
                const std::size_t near = x / 2;
                const std::size_t far =
                    x % 2 == 0 ? (near == 0 ? 0 : near - 1) : std::min(near + 1, stored_wide - 1);
                out[x] = 3 * in[near] + in[far];
            }
        }
        scale = wide ? 1 : 4;
        if (tall)
            return rows;
        std::vector<int32_t> full(static_cast<std::size_t>(width) * height);
        for (std::size_t y = 0; y < height; ++y) {
            const std::size_t near = y / 2;
            const std::size_t far =
                y % 2 == 0 ? (near == 0 ? 0 : near - 1) : std::min(near + 1, stored_high - 1);
            const int32_t* a = rows.data() + near * width;
            const int32_t* b = rows.data() + far * width;
            int32_t* out = full.data() + y * width;
            for (std::size_t x = 0; x < width; ++x)
                out[x] = 3 * a[x] + b[x];
        }
        scale *= 4;
        return full;
    }

    [[nodiscard]] Picture picture() const {
        Picture result;
        result.width = width;
        result.height = height;
        const std::size_t count = static_cast<std::size_t>(width) * height;
        result.rgb.resize(count * 3);
        const auto sample = [](int32_t value, int32_t scale) {
            return (value + scale / 2) / scale;
        };
        int32_t luma_scale = 1;
        const std::vector<int32_t> luma = full_size(components[0], luma_scale);
        if (component_count == 1) {
            for (std::size_t i = 0; i < count; ++i) {
                const uint8_t grey = clamp_sample(sample(luma[i], luma_scale));
                result.rgb[i * 3] = result.rgb[i * 3 + 1] = result.rgb[i * 3 + 2] = grey;
            }
            return result;
        }
        int32_t cb_scale = 1;
        int32_t cr_scale = 1;
        const std::vector<int32_t> blue = full_size(components[1], cb_scale);
        const std::vector<int32_t> red = full_size(components[2], cr_scale);
        constexpr int32_t half = 1 << (kColourBits - 1);
        for (std::size_t i = 0; i < count; ++i) {
            const int32_t y = sample(luma[i], luma_scale);
            const int32_t cb = sample(blue[i], cb_scale) - kSampleCentre;
            const int32_t cr = sample(red[i], cr_scale) - kSampleCentre;
            result.rgb[i * 3] = clamp_sample(y + ((kRedFromCr * cr + half) >> kColourBits));
            result.rgb[i * 3 + 1] =
                clamp_sample(y - ((kGreenFromCb * cb + kGreenFromCr * cr + half) >> kColourBits));
            result.rgb[i * 3 + 2] = clamp_sample(y + ((kBlueFromCb * cb + half) >> kColourBits));
        }
        return result;
    }

    [[nodiscard]] Decoded<Picture> run() {
        if (bytes.size() > limit::input_bytes)
            return fault(DecodeCode::limit_exceeded, 0, "JPEG input exceeds 256 MiB limit");
        if (!has_signature(bytes))
            return fault(DecodeCode::bad_signature, 0, "not a JPEG file");
        std::size_t at = 2;
        for (;;) {
            // A marker is 0xFF, any further 0xFF fill bytes, then its code.
            if (at >= bytes.size())
                return fault(DecodeCode::truncated, at, "JPEG file ends before its end marker");
            if (bytes[at] != 0xFF)
                return fault(DecodeCode::malformed, at, "expected a JPEG marker");
            while (at < bytes.size() && bytes[at] == 0xFF)
                ++at;
            if (at >= bytes.size())
                return fault(DecodeCode::truncated, at, "JPEG file ends before its end marker");
            const uint8_t marker = bytes[at++];
            if (marker == kEndOfImage)
                break;
            if (marker == kStartOfImage || marker == kTemporary ||
                (marker >= kFirstRestart && marker <= kLastRestart) || marker == 0)
                return fault(DecodeCode::malformed, at - 1, "unexpected JPEG marker");
            if (bytes.size() - at < 2)
                return fault(DecodeCode::truncated, at, "truncated JPEG segment");
            const std::size_t length = be16(at);
            if (length < 2)
                return fault(DecodeCode::malformed, at, "invalid JPEG segment length");
            if (bytes.size() - at < length)
                return fault(DecodeCode::truncated, at, "truncated JPEG segment");
            const std::size_t body = at + 2;
            const std::size_t end = at + length;
            DecodeError error{};
            if (marker == kQuantTables) {
                error = read_quant_tables(body, end);
            } else if (marker == kHuffmanTables) {
                error = read_huffman_tables(body, end);
            } else if (marker == kBaselineFrame || marker == kExtendedFrame) {
                error = read_frame(body, end);
            } else if (
                marker == kArithmeticConditioning || (marker >= kFirstFrame && marker <= kLastFrame)
            ) {
                return fault(
                    DecodeCode::unsupported_version,
                    at - 1,
                    "JPEG picture is not sequential and Huffman coded"
                );
            } else if (marker == kRestartInterval) {
                if (length != 4)
                    return fault(DecodeCode::malformed, at, "invalid JPEG restart interval");
                restart_interval = be16(body);
            } else if (marker == kStartOfScan) {
                std::size_t next = end;
                error = read_scan(body, end, next);
                if (error.code == DecodeCode::none) {
                    at = next;
                    continue;
                }
            }
            // Any other segment (application data, a comment) is stepped over.
            if (error.code != DecodeCode::none)
                return error;
            at = end;
        }
        if (!scan_seen)
            return fault(DecodeCode::malformed, at, "JPEG file holds no picture");
        return picture();
    }
};

} // namespace

bool has_signature(std::span<const uint8_t> bytes) noexcept {
    return bytes.size() >= 2 && bytes[0] == 0xFF && bytes[1] == kStartOfImage;
}

Decoded<Picture> decode(std::span<const uint8_t> bytes) {
    try {
        Decoder decoder;
        decoder.bytes = bytes;
        return decoder.run();
    } catch (const std::bad_alloc&) {
        return fault(DecodeCode::limit_exceeded, 0, "JPEG picture is larger than memory allows");
    }
}

} // namespace oa::formats::jpeg
