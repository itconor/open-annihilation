// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

// Draws the terrain of a TA: Kingdoms map to a PNG, reading the map and its
// pictures out of the game's own archives; or, with --overview, the picture
// of the map the file itself holds, in the colours of the map's kingdom.
#include "oa/formats/hpi.hpp"
#include "oa/formats/jpeg.hpp"
#include "oa/formats/png.hpp"
#include "oa/formats/tdf.hpp"
#include "oa/formats/tnt.hpp"
#include "oa/formats/tnt_kingdoms.hpp"
#include "oa/present/kingdoms_terrain.hpp"
#include "oa/present/pcx.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace hpi = oa::formats::hpi;
namespace jpeg = oa::formats::jpeg;
namespace kingdoms = oa::formats::tnt::kingdoms;
namespace png = oa::formats::png;
namespace terrain = oa::present::kingdoms_terrain;

constexpr char kUsage[] =
    "usage: oa-render-kingdoms-terrain [--crop X Y WIDTH HEIGHT] [--shrink N]\n"
    "           MAP OUTPUT.png ARCHIVE...\n"
    "       oa-render-kingdoms-terrain --overview MAP OUTPUT.png ARCHIVE...\n"
    "  MAP      a .tnt file on disk, or its path inside an archive (kmap/NAME.tnt)\n"
    "  ARCHIVE  .hpi or .kmp files; a later one hides an earlier one's files\n";

struct Options {
    std::optional<terrain::Viewport> crop;
    uint32_t shrink = 1;
    bool overview = false;
    std::string map;
    std::string output;
    std::vector<std::string> archives;
};

uint32_t number(std::string_view text) {
    std::size_t used = 0;
    const unsigned long value = std::stoul(std::string(text), &used);
    if (used != text.size() || value > 0xffffffffUL)
        throw std::runtime_error("not a number: " + std::string(text));
    return static_cast<uint32_t>(value);
}

std::optional<Options> parse_arguments(int argc, char** argv) {
    Options options;
    std::vector<std::string> plain;
    for (int at = 1; at < argc; ++at) {
        const std::string_view argument = argv[at];
        if (argument == "--crop" && at + 4 < argc) {
            options.crop = terrain::Viewport{
                number(argv[at + 1]),
                number(argv[at + 2]),
                number(argv[at + 3]),
                number(argv[at + 4])
            };
            at += 4;
        } else if (argument == "--shrink" && at + 1 < argc) {
            options.shrink = number(argv[++at]);
        } else if (argument == "--overview") {
            options.overview = true;
        } else if (argument.starts_with("--")) {
            return std::nullopt;
        } else {
            plain.emplace_back(argument);
        }
    }
    if (plain.size() < 3 || options.shrink == 0)
        return std::nullopt;
    options.map = plain[0];
    options.output = plain[1];
    options.archives.assign(plain.begin() + 2, plain.end());
    return options;
}

std::vector<uint8_t> read_file(const std::string& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
        throw std::runtime_error("cannot read " + path);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

/// Reads a file out of the last archive that holds it.
std::optional<std::vector<uint8_t>>
read_archived(const std::vector<oa::HpiArchive>& archives, const std::string& path) {
    for (auto archive = archives.rbegin(); archive != archives.rend(); ++archive) {
        if (!archive->lookup(path))
            continue;
        auto bytes = archive->read(path);
        if (!bytes.ok())
            throw std::runtime_error(path + ": " + bytes.error.message);
        return std::move(*bytes.value);
    }
    return std::nullopt;
}

/// Averages each `factor` by `factor` block of a surface into one pixel;
/// the blocks at the right and bottom edges may be smaller.
terrain::Surface shrink(const terrain::Surface& from, uint32_t factor) {
    terrain::Surface to;
    to.width = (from.width + factor - 1) / factor;
    to.height = (from.height + factor - 1) / factor;
    to.missing_squares = from.missing_squares;
    to.rgb.resize(static_cast<std::size_t>(to.width) * to.height * 3);
    for (uint32_t y = 0; y < to.height; ++y)
        for (uint32_t x = 0; x < to.width; ++x) {
            uint64_t sum[3] = {0, 0, 0};
            uint64_t count = 0;
            for (uint32_t sy = y * factor; sy < from.height && sy < (y + 1) * factor; ++sy)
                for (uint32_t sx = x * factor; sx < from.width && sx < (x + 1) * factor; ++sx) {
                    const uint8_t* pixel =
                        from.rgb.data() + (static_cast<std::size_t>(sy) * from.width + sx) * 3;
                    for (int channel = 0; channel < 3; ++channel)
                        sum[channel] += pixel[channel];
                    ++count;
                }
            uint8_t* pixel = to.rgb.data() + (static_cast<std::size_t>(y) * to.width + x) * 3;
            for (int channel = 0; channel < 3; ++channel)
                pixel[channel] = static_cast<uint8_t>((sum[channel] + count / 2) / count);
        }
    return to;
}

void write_png(const terrain::Surface& surface, const std::string& path) {
    png::Image image;
    image.header.width = surface.width;
    image.header.height = surface.height;
    image.header.bit_depth = 8;
    image.header.color_type = png::ColorType::rgb;
    image.rows = surface.rgb;
    std::vector<uint8_t> file;
    if (!png::write_stored(image, &file))
        throw std::runtime_error("cannot encode the PNG");
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(
        reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size())
    );
    if (!stream)
        throw std::runtime_error("cannot write " + path);
}

/// Writes the picture a map file holds of itself, coloured with the palette
/// of the kingdom its description file names.
int run_overview(
    const Options& options,
    const std::vector<oa::HpiArchive>& archives,
    std::vector<uint8_t>& map_bytes
) {
    namespace tnt = oa::formats::tnt;
    namespace tdf = oa::formats::tdf;
    const tnt::MapFileReader reader{
        &map_bytes, [](void* context, uint32_t offset, void* out, uint32_t size) {
            const auto& file = *static_cast<const std::vector<uint8_t>*>(context);
            if (offset > file.size() || size > file.size() - offset)
                return false;
            std::copy_n(file.begin() + offset, size, static_cast<uint8_t*>(out));
            return true;
        }
    };
    tnt::RadarPicture picture;
    if (!tnt::load_radar_picture(reader, picture, nullptr, nullptr) || picture.pixels.empty())
        throw std::runtime_error(options.map + ": the map holds no picture of itself");

    // The description file lies beside the map, under the map's name.
    std::string description = options.map;
    if (const auto dot = description.rfind('.'); dot != std::string::npos)
        description.resize(dot);
    description += ".ota";
    std::vector<uint8_t> text;
    if (std::error_code error; std::filesystem::is_regular_file(description, error))
        text = read_file(description);
    else if (auto archived = read_archived(archives, description))
        text = std::move(*archived);
    else
        throw std::runtime_error(description + ": no such file on disk or in the archives");
    tdf::OwnedDocument document;
    if (!document.parse({reinterpret_cast<const char*>(text.data()), text.size()}))
        throw std::runtime_error(description + ": cannot be parsed");
    const char* kingdom =
        tdf::find_value(tdf::find_child(document.root(), "GlobalHeader"), "kingdom");
    if (kingdom == nullptr || *kingdom == 0)
        throw std::runtime_error(description + ": names no kingdom");

    const std::string palette_path = kingdoms::palette_path(kingdom);
    const auto palette_bytes = read_archived(archives, palette_path);
    if (!palette_bytes)
        throw std::runtime_error(palette_path + ": not in the archives");
    oa::present::MemoryReader memory{*palette_bytes};
    auto stream = oa::present::memory_reader_stream(memory);
    oa::present::PcxImage palette;
    if (const auto status = oa::present::load_pcx_image(stream, palette);
        status != oa::present::PcxStatus::ok)
        throw std::runtime_error(palette_path + ": " + oa::present::pcx_status_text(status));

    terrain::Surface surface;
    surface.width = static_cast<uint32_t>(picture.width);
    surface.height = static_cast<uint32_t>(picture.height);
    surface.rgb.reserve(picture.pixels.size() * 3);
    for (const uint8_t index : picture.pixels)
        surface.rgb.insert(
            surface.rgb.end(), palette.color_map + index * 3, palette.color_map + index * 3 + 3
        );
    write_png(surface, options.output);
    std::cout << options.map << '\t' << kingdom << '\t' << surface.width << 'x' << surface.height
              << " written\n";
    return 0;
}

int run(const Options& options) {
    std::vector<oa::HpiArchive> archives;
    for (const auto& path : options.archives) {
        auto archive = oa::open_hpi_file(path, hpi::ArchiveVersions::any);
        if (!archive.ok())
            throw std::runtime_error(path + ": " + archive.error.message);
        archives.push_back(std::move(*archive.value));
    }

    std::vector<uint8_t> map_bytes;
    if (std::error_code error; std::filesystem::is_regular_file(options.map, error)) {
        map_bytes = read_file(options.map);
    } else if (auto archived = read_archived(archives, options.map)) {
        map_bytes = std::move(*archived);
    } else {
        throw std::runtime_error(options.map + ": no such file on disk or in the archives");
    }
    if (options.overview)
        return run_overview(options, archives, map_bytes);
    const auto parsed = kingdoms::parse(map_bytes);
    if (!parsed.ok())
        throw std::runtime_error(options.map + ": " + parsed.error->message);
    const kingdoms::Map& map = *parsed.map;

    // Pictures are decoded when first asked for and kept until the end.
    std::map<uint32_t, std::optional<jpeg::Picture>> decoded;
    uint32_t absent = 0;
    uint32_t unreadable = 0;
    const terrain::Pictures pictures = [&](uint32_t name) -> const jpeg::Picture* {
        auto found = decoded.find(name);
        if (found == decoded.end()) {
            std::optional<jpeg::Picture> picture;
            const std::string path = kingdoms::texture_path(name);
            if (const auto bytes = read_archived(archives, path)) {
                auto result = jpeg::decode(*bytes);
                if (result.ok()) {
                    picture = std::move(*result.value);
                } else {
                    ++unreadable;
                    std::cerr << path << ": " << result.error.message << '\n';
                }
            } else {
                ++absent;
                std::cerr << path << ": not in the archives\n";
            }
            found = decoded.emplace(name, std::move(picture)).first;
        }
        return found->second ? &*found->second : nullptr;
    };

    const terrain::Viewport viewport = options.crop.value_or(
        terrain::Viewport{0, 0, terrain::pixel_width(map), terrain::pixel_height(map)}
    );
    auto rendered = terrain::render(map, pictures, viewport);
    if (!rendered.ok())
        throw std::runtime_error(rendered.error.message);
    const terrain::Surface surface =
        options.shrink > 1 ? shrink(*rendered.value, options.shrink) : std::move(*rendered.value);
    write_png(surface, options.output);

    std::cout << options.map << '\t' << terrain::pixel_width(map) << 'x'
              << terrain::pixel_height(map) << " terrain\t" << decoded.size() << " pictures\t"
              << surface.width << 'x' << surface.height << " written\t" << surface.missing_squares
              << " squares missing\n";
    return absent == 0 && unreadable == 0 && surface.missing_squares == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const auto options = parse_arguments(argc, argv);
        if (!options) {
            std::cerr << kUsage;
            return 2;
        }
        return run(*options);
    } catch (const std::exception& error) {
        std::cerr << "oa-render-kingdoms-terrain: " << error.what() << '\n';
        return 1;
    }
}
