// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

// Draws a TA: Kingdoms layout to a PNG, reading the layout, its pictures,
// their palettes and its fonts out of the game's own archives.
#include "oa/formats/gaf.hpp"
#include "oa/formats/hpi.hpp"
#include "oa/formats/kingdoms_gui.hpp"
#include "oa/formats/png.hpp"
#include "oa/formats/tdf.hpp"
#include "oa/present/kingdoms_screen.hpp"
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
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace {

namespace gaf = oa::formats::gaf;
namespace gui = oa::formats::kingdoms_gui;
namespace hpi = oa::formats::hpi;
namespace png = oa::formats::png;
namespace screen = oa::present::kingdoms_screen;

constexpr char kUsage[] =
    "usage: oa-render-kingdoms-screen LAYOUT OUTPUT.png ARCHIVE...\n"
    "  LAYOUT   a .gui file on disk, or its path inside an archive (guis/NAME.gui)\n"
    "  ARCHIVE  .hpi files; of the copies of a file the newest record's is read\n";

constexpr int32_t kScreenWidth = 640;
constexpr int32_t kScreenHeight = 480;

std::vector<uint8_t> read_file(const std::string& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
        throw std::runtime_error("cannot read " + path);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

/// Reads a file out of the archive whose record of it is dated latest, the
/// first given of those that tie: the game's rule.
std::optional<std::vector<uint8_t>>
read_archived(const std::vector<oa::HpiArchive>& archives, const std::string& path) {
    const oa::HpiArchive* best = nullptr;
    uint32_t best_node = 0;
    uint32_t best_date = 0;
    for (const auto& archive : archives) {
        const auto node = archive.lookup(path);
        if (!node || archive.nodes()[*node].directory())
            continue;
        const uint32_t date = archive.nodes()[*node].date;
        if (best == nullptr || date > best_date) {
            best = &archive;
            best_node = *node;
            best_date = date;
        }
    }
    if (best == nullptr)
        return std::nullopt;
    auto bytes = best->read_node(best_node);
    if (!bytes.ok())
        throw std::runtime_error(path + ": " + bytes.error.message);
    return std::move(*bytes.value);
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (auto& letter : out)
        if (letter >= 'A' && letter <= 'Z')
            letter = static_cast<char>(letter - 'A' + 'a');
    return out;
}

// An animation file and the colours its pictures are drawn with.
struct Sprites {
    gaf::Archive archive;
    // 256 colours of red, green and blue.
    std::vector<uint8_t> palette;
};

/// Loads the pictures a layout names from the archives, and remembers what
/// could not be loaded.
class Loader {
  public:

    /// Reads from `archives`, which must outlive the loader.
    explicit Loader(const std::vector<oa::HpiArchive>& archives) : archives_(archives) {}

    /// Returns the picture `art` names, or null.
    const screen::Picture* picture(const gui::Art& art) {
        const auto key = std::make_tuple(lower(art.file), lower(art.entry), art.frame);
        const auto found = pictures_.find(key);
        if (found != pictures_.end())
            return found->second.get();
        auto made = make(art);
        return pictures_.emplace(key, std::move(made)).first->second.get();
    }

    /// Returns the font of a file name, or null.
    const screen::Font* font(std::string_view name) {
        const std::string file = lower(name);
        const auto found = fonts_.find(file);
        if (found != fonts_.end())
            return found->second.get();
        return fonts_.emplace(file, make_font(file)).first->second.get();
    }

    /// Returns one line for each thing that could not be loaded.
    [[nodiscard]] const std::vector<std::string>& problems() const noexcept { return problems_; }

  private:

    const Sprites* sprites(const std::string& file) {
        const auto found = sprites_.find(file);
        if (found != sprites_.end())
            return found->second.get();
        std::unique_ptr<Sprites> loaded;
        const std::string path = "anims/" + file;
        // The colours are the palette of the PCX of the same name.
        const std::string stem = path.substr(0, path.rfind('.'));
        const auto bytes = read_archived(archives_, path);
        const auto palette = read_archived(archives_, stem + ".pcx");
        if (!bytes) {
            problems_.push_back(path + ": not in the archives");
        } else if (!palette) {
            problems_.push_back(stem + ".pcx: no palette for " + file);
        } else {
            auto parsed = gaf::parse(*bytes);
            oa::present::MemoryReader memory{*palette};
            auto stream = oa::present::memory_reader_stream(memory);
            oa::present::PcxImage image;
            const auto status = oa::present::load_pcx_image(stream, image);
            if (!parsed.ok()) {
                problems_.push_back(path + ": " + parsed.error->message);
            } else if (status != oa::present::PcxStatus::ok) {
                problems_.push_back(stem + ".pcx: " + oa::present::pcx_status_text(status));
            } else {
                loaded = std::make_unique<Sprites>();
                loaded->archive = std::move(*parsed.archive);
                loaded->palette.assign(std::begin(image.color_map), std::end(image.color_map));
            }
        }
        return sprites_.emplace(file, std::move(loaded)).first->second.get();
    }

    std::unique_ptr<screen::Picture> make(const gui::Art& art) {
        const std::string file = lower(art.file);
        if (!file.ends_with(".gaf")) {
            problems_.push_back(art.file + ": not a kind of picture this tool reads");
            return nullptr;
        }
        const Sprites* from = sprites(file);
        if (from == nullptr)
            return nullptr;
        const std::string entry = lower(art.entry);
        const gaf::Sequence* sequence = nullptr;
        for (const auto& candidate : from->archive.sequences)
            if (lower(candidate.name) == entry)
                sequence = &candidate;
        const gaf::Frame* frame = gaf::frame_at(sequence, art.frame);
        if (frame == nullptr) {
            problems_.push_back(
                art.file + ": no frame " + std::to_string(art.frame) + " of " + art.entry
            );
            return nullptr;
        }
        const auto rendered = gaf::render_normal(*frame);
        if (!rendered.ok()) {
            problems_.push_back(art.file + ": " + art.entry + ": " + rendered.error->message);
            return nullptr;
        }
        const gaf::RenderedFrame& image = *rendered.frame;
        auto picture = std::make_unique<screen::Picture>();
        picture->width = image.width;
        picture->height = image.height;
        picture->rgba.resize(image.pixels.size() * 4);
        for (std::size_t at = 0; at < image.pixels.size(); ++at) {
            const uint8_t index = image.pixels[at];
            const bool drawn = image.coverage[at] != 0 && index != image.transparency_index;
            const uint8_t* colour = from->palette.data() + std::size_t{index} * 3;
            uint8_t* pixel = picture->rgba.data() + at * 4;
            pixel[0] = colour[0];
            pixel[1] = colour[1];
            pixel[2] = colour[2];
            pixel[3] = drawn ? 255 : 0;
        }
        return picture;
    }

    /// Reads a font: a picture a character in the one sequence of its
    /// animation file, its colours in the PCX of its name when there is
    /// one, and its spacing in the TDF of its name when there is one.
    std::unique_ptr<screen::Font> make_font(const std::string& file) {
        std::string path = "fonts/" + file;
        auto bytes = read_archived(archives_, path);
        if (!bytes) {
            path = "anims/" + file;
            bytes = read_archived(archives_, path);
        }
        if (!bytes) {
            problems_.push_back("fonts/" + file + ": not in the archives");
            return nullptr;
        }
        const auto parsed = gaf::parse(*bytes);
        if (!parsed.ok() || parsed.archive->sequences.empty()) {
            problems_.push_back(
                path + ": " + (parsed.ok() ? "no characters" : parsed.error->message)
            );
            return nullptr;
        }
        const std::string stem = path.substr(0, path.rfind('.'));
        std::vector<uint8_t> palette;
        if (const auto pcx = read_archived(archives_, stem + ".pcx")) {
            oa::present::MemoryReader memory{*pcx};
            auto stream = oa::present::memory_reader_stream(memory);
            oa::present::PcxImage image;
            if (oa::present::load_pcx_image(stream, image) == oa::present::PcxStatus::ok)
                palette.assign(std::begin(image.color_map), std::end(image.color_map));
        }
        auto font = std::make_unique<screen::Font>();
        font->tinted = palette.empty();
        for (const auto& frame : parsed.archive->sequences.front().frames) {
            screen::Glyph glyph;
            const auto rendered = gaf::render_normal(frame);
            if (rendered.ok()) {
                const gaf::RenderedFrame& image = *rendered.frame;
                glyph.width = image.width;
                glyph.height = image.height;
                glyph.origin_x = image.origin_x;
                glyph.origin_y = image.origin_y;
                glyph.rgba.resize(image.pixels.size() * 4);
                for (std::size_t at = 0; at < image.pixels.size(); ++at) {
                    const uint8_t index = image.pixels[at];
                    uint8_t* pixel = glyph.rgba.data() + at * 4;
                    if (!palette.empty())
                        std::copy_n(palette.data() + std::size_t{index} * 3, 3, pixel);
                    pixel[3] =
                        image.coverage[at] != 0 && index != image.transparency_index ? 255 : 0;
                }
            }
            font->glyphs.push_back(std::move(glyph));
        }
        if (const auto table = read_archived(archives_, stem + ".tdf"))
            read_kerning(*table, *font);
        return font;
    }

    /// Takes a font's spacing from its kerning table: the tracking, and
    /// from every block inside it each field whose key is two characters.
    static void read_kerning(const std::vector<uint8_t>& text, screen::Font& font) {
        namespace tdf = oa::formats::tdf;
        tdf::OwnedDocument document;
        if (!document.parse({reinterpret_cast<const char*>(text.data()), text.size()}))
            return;
        const tdf::Block* table = tdf::find_child(document.root(), "Kerning Table");
        font.tracking = tdf::get_int(table, "Tracking", 0);
        font.numeral_tracking = tdf::get_int(table, "NumeralTracking", 0);
        for (uint32_t child = 0; child < tdf::child_count(table); ++child) {
            const tdf::Block* pairs = tdf::child_at(table, child);
            for (uint32_t at = 0; at < pairs->property_count; ++at) {
                const std::string_view key = pairs->properties[at].key;
                if (key.size() == 2)
                    font.kerning[{static_cast<uint8_t>(key[0]), static_cast<uint8_t>(key[1])}] =
                        tdf::parse_int(pairs->properties[at].value);
            }
        }
    }

    const std::vector<oa::HpiArchive>& archives_;
    std::map<std::string, std::unique_ptr<screen::Font>> fonts_;
    std::map<std::string, std::unique_ptr<Sprites>> sprites_;
    std::map<std::tuple<std::string, std::string, int32_t>, std::unique_ptr<screen::Picture>>
        pictures_;
    std::vector<std::string> problems_;
};

void write_png(const screen::Surface& surface, const std::string& path) {
    png::Image image;
    image.header.width = static_cast<uint32_t>(surface.width);
    image.header.height = static_cast<uint32_t>(surface.height);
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

int run(const std::string& layout_path, const std::string& output, int count, char** paths) {
    std::vector<oa::HpiArchive> archives;
    for (int at = 0; at < count; ++at) {
        auto archive = oa::open_hpi_file(paths[at], hpi::ArchiveVersions::any);
        if (!archive.ok())
            throw std::runtime_error(std::string(paths[at]) + ": " + archive.error.message);
        archives.push_back(std::move(*archive.value));
    }
    std::vector<uint8_t> bytes;
    if (std::error_code error; std::filesystem::is_regular_file(layout_path, error))
        bytes = read_file(layout_path);
    else if (auto archived = read_archived(archives, layout_path))
        bytes = std::move(*archived);
    else
        throw std::runtime_error(layout_path + ": no such file on disk or in the archives");
    const auto layout = gui::parse(bytes);
    if (!layout.ok())
        throw std::runtime_error(
            layout_path + ": " + layout.error.message + " at byte " +
            std::to_string(layout.error.offset)
        );

    Loader loader(archives);
    const auto rendered = screen::render(
        *layout.value,
        [&](const gui::Art& art) { return loader.picture(art); },
        [&](std::string_view file) { return loader.font(file); },
        kScreenWidth,
        kScreenHeight
    );
    if (!rendered.ok())
        throw std::runtime_error(rendered.error.message);
    write_png(*rendered.value, output);
    for (const auto& problem : loader.problems())
        std::cerr << problem << '\n';
    std::cout << layout_path << '\t' << gui::widget_count(*layout.value) << " widgets\t"
              << rendered.value->pictured_widgets << " pictured\t"
              << rendered.value->missing_pictures << " missing\t"
              << rendered.value->captioned_widgets << " captioned\t"
              << rendered.value->missing_fonts << " without a font\n";
    return rendered.value->missing_pictures == 0 && rendered.value->missing_fonts == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 4) {
            std::cerr << kUsage;
            return 2;
        }
        return run(argv[1], argv[2], argc - 3, argv + 3);
    } catch (const std::exception& error) {
        std::cerr << "oa-render-kingdoms-screen: " << error.what() << '\n';
        return 1;
    }
}
