// SPDX-FileCopyrightText: The Open Annihilation Authors; see COPYRIGHT
// SPDX-License-Identifier: GPL-3.0-only

// HPI version 2, the archive TA: Kingdoms writes: which versions open()
// takes, the directory and name blocks stored plain and as a scrambled SQSH
// chunk, stored and compressed files read whole and by range, and the
// records, blocks and chunks that must be refused.
// Archives are built here in memory, a byte at a time, from the layout.

#include "oa/formats/hpi.hpp"
#include "oa/formats/sqsh.hpp"

#include <zlib.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using Bytes = std::vector<uint8_t>;
using oa::base::bytes::DecodeCode;
using oa::formats::hpi::ArchiveVersions;

int failures = 0;

/// Records a failed check.
///
/// @param line source line of the check
/// @param what text of the failed condition
void report_failure(int line, const char* what) {
    std::fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, line, what);
    ++failures;
}

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            report_failure(__LINE__, #condition);                                                  \
        }                                                                                          \
    } while (false)

void put32(Bytes& bytes, std::size_t at, uint32_t value) {
    for (std::size_t i = 0; i < 4; ++i)
        bytes[at + i] = static_cast<uint8_t>(value >> (8U * i));
}

uint32_t get32(const Bytes& bytes, std::size_t at) {
    uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i)
        value |= static_cast<uint32_t>(bytes[at + i]) << (8U * i);
    return value;
}

Bytes text(std::string_view value) {
    return {value.begin(), value.end()};
}

/// Returns bytes that compress but do not repeat within a few kilobytes.
///
/// @param size count of bytes
/// @return the bytes
Bytes pattern_bytes(std::size_t size) {
    Bytes bytes(size);
    uint32_t state = 0x1234567U;
    for (std::size_t i = 0; i < size; ++i) {
        state = state * 1664525U + 1013904223U;
        bytes[i] = static_cast<uint8_t>((state >> 24U) & 0x1fU);
    }
    return bytes;
}

/// Wraps bytes as one zlib SQSH chunk.
///
/// @param plain the decoded bytes
/// @param scramble true to apply the index scramble to the payload
/// @return the 19-byte header and the payload
Bytes sqsh_chunk(const Bytes& plain, bool scramble) {
    uLongf packed_size = compressBound(static_cast<uLong>(plain.size()));
    Bytes payload(packed_size);
    if (compress2(
            payload.data(), &packed_size, plain.data(), static_cast<uLong>(plain.size()), 6
        ) != Z_OK)
        throw std::runtime_error("compress2 failed");
    payload.resize(packed_size);
    if (scramble)
        oa::formats::sqsh::encrypt_chunk(payload);
    Bytes chunk(oa::formats::hpi::SQSHHeaderSize);
    put32(chunk, 0, oa::formats::hpi::ChunkMarker);
    chunk[4] = 2;
    chunk[5] = static_cast<uint8_t>(oa::formats::hpi::CompressionZLib);
    chunk[6] = scramble ? 1 : 0;
    put32(chunk, 7, static_cast<uint32_t>(payload.size()));
    put32(chunk, 11, static_cast<uint32_t>(plain.size()));
    put32(chunk, 15, oa::formats::sqsh::chunk_checksum(payload));
    chunk.insert(chunk.end(), payload.begin(), payload.end());
    return chunk;
}

struct File {
    std::string name;
    Bytes bytes;
    bool compressed = false;
    // The record's date word.
    uint32_t date = 0;
};

struct Dir {
    std::string name;
    std::vector<File> files;
    std::vector<Dir> dirs;
};

/// A version 2 archive under construction.
struct Builder {
    Bytes data = Bytes(oa::formats::hpi::HeaderV2Size);
    Bytes directory = Bytes(oa::formats::hpi::DirectoryV2Size);
    Bytes names;

    uint32_t name(const std::string& value) {
        const auto at = static_cast<uint32_t>(names.size());
        names.insert(names.end(), value.begin(), value.end());
        names.push_back(0);
        return at;
    }

    /// Writes a directory's record at `record` and lays out its subtree.
    ///
    /// @param dir the directory
    /// @param record directory-block offset of its 20-byte record
    void lay_out(const Dir& dir, uint32_t record) {
        const auto files_at = static_cast<uint32_t>(directory.size());
        directory.resize(directory.size() + dir.files.size() * oa::formats::hpi::FileV2Size);
        const auto dirs_at = static_cast<uint32_t>(directory.size());
        directory.resize(directory.size() + dir.dirs.size() * oa::formats::hpi::DirectoryV2Size);
        put32(directory, record, name(dir.name));
        put32(directory, record + 4, dirs_at);
        put32(directory, record + 8, static_cast<uint32_t>(dir.dirs.size()));
        put32(directory, record + 12, files_at);
        put32(directory, record + 16, static_cast<uint32_t>(dir.files.size()));
        for (std::size_t i = 0; i < dir.files.size(); ++i) {
            const File& file = dir.files[i];
            const Bytes stored = file.compressed ? sqsh_chunk(file.bytes, false) : file.bytes;
            const std::size_t entry = files_at + i * oa::formats::hpi::FileV2Size;
            put32(directory, entry, name(file.name));
            put32(directory, entry + 4, static_cast<uint32_t>(data.size()));
            put32(directory, entry + 8, static_cast<uint32_t>(file.bytes.size()));
            put32(
                directory, entry + 12, file.compressed ? static_cast<uint32_t>(stored.size()) : 0
            );
            put32(directory, entry + 16, file.date);
            data.insert(data.end(), stored.begin(), stored.end());
        }
        for (std::size_t i = 0; i < dir.dirs.size(); ++i)
            lay_out(
                dir.dirs[i], static_cast<uint32_t>(dirs_at + i * oa::formats::hpi::DirectoryV2Size)
            );
    }

    /// Returns the archive's bytes.
    ///
    /// @param packed true to store the directory and name blocks as
    ///        scrambled SQSH chunks, as the retail archives do
    /// @return the archive
    [[nodiscard]] Bytes finish(bool packed) const {
        Bytes archive = data;
        const Bytes stored_directory = packed ? sqsh_chunk(directory, true) : directory;
        const Bytes stored_names = packed ? sqsh_chunk(names, true) : names;
        put32(archive, 0, oa::formats::hpi::HeaderMarker);
        put32(archive, 4, oa::formats::hpi::VersionV2);
        put32(archive, 8, static_cast<uint32_t>(archive.size()));
        put32(archive, 12, static_cast<uint32_t>(stored_directory.size()));
        archive.insert(archive.end(), stored_directory.begin(), stored_directory.end());
        put32(archive, 16, static_cast<uint32_t>(archive.size()));
        put32(archive, 20, static_cast<uint32_t>(stored_names.size()));
        archive.insert(archive.end(), stored_names.begin(), stored_names.end());
        put32(archive, 24, oa::formats::hpi::HeaderV2Size);
        return archive;
    }
};

const Bytes big = pattern_bytes(3 * oa::formats::hpi::BlockBytes + 777);

Dir sample_tree() {
    return Dir{
        "",
        {File{"Readme.TXT", text("stored as it is")}, File{"big.bin", big, true}},
        {Dir{
            "Units",
            {File{"knight.fbi", text("[UNITINFO]{name=Knight;}"), true}},
            {Dir{"deep", {File{"empty.txt", {}}, File{"x", text("x")}}, {}}}
        }}
    };
}

/// Builds the sample archive, after `change` has altered what was laid out.
///
/// @param packed true to store the blocks as scrambled SQSH chunks
/// @param change alters the builder before the archive is written
/// @return the archive
Bytes sample(bool packed, const std::function<void(Builder&)>& change = {}) {
    Builder builder;
    builder.lay_out(sample_tree(), 0);
    if (change)
        change(builder);
    return builder.finish(packed);
}

DecodeCode open_error(Bytes archive, ArchiveVersions accepted = ArchiveVersions::v2) {
    const auto opened = oa::HpiArchive::open(std::move(archive), accepted);
    return opened.ok() ? DecodeCode::none : opened.error.code;
}

void versions_taken() {
    CHECK(open_error(sample(true), ArchiveVersions::v1) == DecodeCode::unsupported_version);
    CHECK(oa::HpiArchive::open(sample(true)).error.code == DecodeCode::unsupported_version);
    CHECK(open_error(sample(true), ArchiveVersions::v2) == DecodeCode::none);
    CHECK(open_error(sample(true), ArchiveVersions::any) == DecodeCode::none);

    const std::vector<oa::HpiWriteFile> files{{"a.txt", text("version one"), 0}};
    const Bytes one = oa::write_hpi(files);
    CHECK(open_error(one, ArchiveVersions::v2) == DecodeCode::unsupported_version);
    const auto either = oa::HpiArchive::open(one, ArchiveVersions::any);
    CHECK(either.ok());
    if (either.ok())
        CHECK(either.value->version() == oa::formats::hpi::VersionV1);
}

void reads(bool packed) {
    auto opened = oa::HpiArchive::open(sample(packed), ArchiveVersions::v2);
    CHECK(opened.ok());
    if (!opened.ok())
        return;
    const oa::HpiArchive& archive = *opened.value;
    CHECK(archive.version() == oa::formats::hpi::VersionV2);

    // A directory's files come before its subdirectories.
    const auto entries = archive.entries();
    CHECK(entries.size() == 5);
    if (entries.size() == 5) {
        CHECK(entries[0].path == "Readme.TXT" && entries[0].size == 15);
        CHECK(entries[1].path == "big.bin" && entries[1].size == big.size());
        CHECK(entries[2].path == "Units/knight.fbi");
        CHECK(entries[3].path == "Units/deep/empty.txt" && entries[3].size == 0);
        CHECK(entries[4].path == "Units/deep/x");
    }

    const auto readme = archive.read("readme.txt");
    CHECK(readme.ok() && *readme.value == text("stored as it is"));
    const auto knight = archive.read("UNITS\\KNIGHT.FBI");
    CHECK(knight.ok() && *knight.value == text("[UNITINFO]{name=Knight;}"));
    const auto empty = archive.read("units/deep/empty.txt");
    CHECK(empty.ok() && empty.value->empty());
    const auto whole = archive.read("big.bin");
    CHECK(whole.ok() && *whole.value == big);
    CHECK(archive.read("units/missing").error.code == DecodeCode::not_found);
    CHECK(archive.read("units").error.code == DecodeCode::not_found);
    CHECK(archive.lookup_directory("units/deep/x").has_value());

    const auto stored = archive.lookup("readme.txt");
    const auto packed_file = archive.lookup("big.bin");
    CHECK(stored && packed_file);
    if (!stored || !packed_file)
        return;
    CHECK(archive.nodes()[*stored].stored_size == 0);
    CHECK(archive.nodes()[*stored].compression == oa::formats::hpi::CompressionNone);
    CHECK(archive.nodes()[*packed_file].stored_size != 0);
    CHECK(archive.nodes()[*packed_file].compression != oa::formats::hpi::CompressionNone);

    // Ranges of a stored file and of a compressed one, clamped to the file.
    Bytes part(6);
    const auto stored_part = archive.read_node_range(*stored, 7, part);
    CHECK(stored_part.ok() && *stored_part.value == 6 && part == text("as it "));
    Bytes window(1000);
    const uint32_t from = oa::formats::hpi::BlockBytes - 400;
    const auto ranged = archive.read_node_range(*packed_file, from, window);
    CHECK(ranged.ok() && *ranged.value == window.size());
    CHECK(std::memcmp(window.data(), big.data() + from, window.size()) == 0);
    const auto tail =
        archive.read_node_range(*packed_file, static_cast<uint32_t>(big.size() - 10), window);
    CHECK(tail.ok() && *tail.value == 10);
    CHECK(std::memcmp(window.data(), big.data() + big.size() - 10, 10) == 0);
    const auto past =
        archive.read_node_range(*packed_file, static_cast<uint32_t>(big.size()), window);
    CHECK(past.ok() && *past.value == 0);

    // A compressed file is one chunk; a stored one has no table.
    CHECK(archive.read_chunk_table(*stored).error.code == DecodeCode::out_of_range);
    const auto table = archive.read_chunk_table(*packed_file);
    CHECK(table.ok());
    if (table.ok()) {
        const oa::ArchiveNode& node = archive.nodes()[*packed_file];
        CHECK(table.value->offsets.size() == 2);
        CHECK(table.value->offsets.front() == node.data_offset);
        CHECK(table.value->offsets.back() == node.data_offset + node.stored_size);
        const auto through = archive.read_node_range(*packed_file, 5, window, *table.value);
        CHECK(through.ok() && *through.value == window.size());
        CHECK(std::memcmp(window.data(), big.data() + 5, window.size()) == 0);
        const auto knight_node = archive.lookup("units/knight.fbi");
        CHECK(knight_node.has_value());
        if (knight_node)
            CHECK(
                archive.read_node_range(*knight_node, 0, window, *table.value).error.code ==
                DecodeCode::out_of_range
            );
    }
}

// Offsets of the sample tree's records in its directory block: the root's
// record, its two files, then the record of Units.
constexpr std::size_t kRootRecord = 0;
constexpr std::size_t kRootFiles = oa::formats::hpi::DirectoryV2Size;
constexpr std::size_t kBigFile = kRootFiles + oa::formats::hpi::FileV2Size;
constexpr std::size_t kUnitsRecord = kRootFiles + 2 * oa::formats::hpi::FileV2Size;

void refused_directories() {
    for (const bool packed : {false, true}) {
        // Units lists the root as its subdirectory.
        CHECK(open_error(sample(packed, [](Builder& b) {
                  put32(b.directory, kUnitsRecord + 4, kRootRecord);
              })) == DecodeCode::cycle);
        CHECK(open_error(sample(packed, [](Builder& b) {
                  put32(b.directory, kRootRecord + 16, 0xffffffffU);
              })) == DecodeCode::malformed);
        CHECK(open_error(sample(packed, [](Builder& b) {
                  put32(b.directory, kRootRecord + 8, 0x80000000U);
              })) == DecodeCode::malformed);
        CHECK(open_error(sample(packed, [](Builder& b) {
                  put32(b.directory, kRootRecord + 16, 1000);
              })) == DecodeCode::out_of_range);
        CHECK(open_error(sample(packed, [](Builder& b) {
                  put32(b.directory, kRootRecord + 4, 0x7ffffff0U);
              })) == DecodeCode::out_of_range);
        CHECK(open_error(sample(packed, [](Builder& b) {
                  put32(b.directory, kRootFiles, static_cast<uint32_t>(b.names.size()));
              })) == DecodeCode::out_of_range);
        CHECK(open_error(sample(packed, [](Builder& b) {
                  b.names.back() = 'x';
              })) == DecodeCode::malformed);
        CHECK(open_error(sample(packed, [](Builder& b) {
                  b.directory.resize(10);
              })) == DecodeCode::out_of_range);
    }
}

void refused_blocks() {
    Bytes outside = sample(true);
    put32(outside, 8, static_cast<uint32_t>(outside.size() + 1));
    CHECK(open_error(outside) == DecodeCode::out_of_range);
    Bytes overlong = sample(true);
    put32(overlong, 20, static_cast<uint32_t>(overlong.size()));
    CHECK(open_error(overlong) == DecodeCode::out_of_range);
    Bytes in_header = sample(true);
    put32(in_header, 16, 4);
    CHECK(open_error(in_header) == DecodeCode::out_of_range);
    Bytes short_header = sample(true);
    short_header.resize(oa::formats::hpi::HeaderV2Size - 1);
    CHECK(open_error(short_header) == DecodeCode::truncated);

    // One payload byte of the directory chunk changed: its checksum fails.
    Bytes damaged = sample(true);
    damaged[get32(damaged, 8) + oa::formats::hpi::SQSHHeaderSize + 2] ^= 0x40U;
    const auto opened = oa::HpiArchive::open(damaged, ArchiveVersions::v2);
    CHECK(!opened.ok() && opened.error.code == DecodeCode::malformed);
    CHECK(
        !opened.ok() &&
        opened.error.detail == static_cast<uint16_t>(oa::formats::hpi::SquashStatus::bad_checksum)
    );
}

void refused_files() {
    // A chunk whose header gives another size than the file's record.
    {
        auto opened = oa::HpiArchive::open(
            sample(
                true,
                [](Builder& b) {
                    put32(b.directory, kBigFile + 8, static_cast<uint32_t>(big.size() + 1));
                }
            ),
            ArchiveVersions::v2
        );
        CHECK(opened.ok());
        if (opened.ok()) {
            const auto read = opened.value->read("big.bin");
            CHECK(!read.ok() && read.error.code == DecodeCode::malformed);
            Bytes window(16);
            const auto node = opened.value->lookup("big.bin");
            CHECK(node.has_value());
            if (node)
                CHECK(
                    opened.value->read_node_range(*node, 0, window).error.code ==
                    DecodeCode::malformed
                );
        }
    }
    // A payload byte changed.
    {
        Bytes archive = sample(true);
        archive[oa::formats::hpi::HeaderV2Size + 15 + oa::formats::hpi::SQSHHeaderSize + 9] ^= 1U;
        auto opened = oa::HpiArchive::open(std::move(archive), ArchiveVersions::v2);
        CHECK(opened.ok());
        if (opened.ok()) {
            const auto read = opened.value->read("big.bin");
            CHECK(!read.ok() && read.error.code == DecodeCode::malformed);
            CHECK(
                !read.ok() &&
                read.error.detail ==
                    static_cast<uint16_t>(oa::formats::hpi::SquashStatus::bad_checksum)
            );
        }
    }
    // Chunks and stored files the archive cannot hold.
    for (const std::size_t field : {std::size_t{4}, std::size_t{12}}) {
        auto opened = oa::HpiArchive::open(
            sample(
                true, [field](Builder& b) { put32(b.directory, kBigFile + field, 0x7fffff00U); }
            ),
            ArchiveVersions::v2
        );
        CHECK(opened.ok());
        if (opened.ok())
            CHECK(opened.value->read("big.bin").error.code == DecodeCode::truncated);
    }
    {
        auto opened = oa::HpiArchive::open(
            sample(true, [](Builder& b) { put32(b.directory, kRootFiles + 8, 0x00ffffffU); }),
            ArchiveVersions::v2
        );
        CHECK(opened.ok());
        if (opened.ok())
            CHECK(opened.value->read("readme.txt").error.code == DecodeCode::truncated);
    }
    // A chunk too short to hold its header.
    {
        auto opened = oa::HpiArchive::open(
            sample(true, [](Builder& b) { put32(b.directory, kBigFile + 12, 5); }),
            ArchiveVersions::v2
        );
        CHECK(opened.ok());
        if (opened.ok()) {
            Bytes window(16);
            const auto node = opened.value->lookup("big.bin");
            CHECK(node.has_value());
            if (node)
                CHECK(
                    opened.value->read_node_range(*node, 0, window).error.code ==
                    DecodeCode::truncated
                );
        }
    }
}

/// A folder of its own under the system's temporary folder, removed with
/// what it holds when the test is done.
class Scratch {
  public:

    /// Makes the folder.
    Scratch() {
        path_ = std::filesystem::temp_directory_path() /
                ("oa-hpi-v2-test-" + std::to_string(std::random_device{}()));
        std::filesystem::create_directories(path_);
    }

    /// Removes the folder.
    ~Scratch() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;

    /// Returns the folder.
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

  private:

    std::filesystem::path path_;
};

/// A store's discovery mounts a version 2 archive only when its plan takes
/// the version, and then serves its files as it serves any archive's.
void mounted_in_a_store() {
    const Scratch scratch;
    {
        const Bytes archive = sample(true);
        std::ofstream file(scratch.path() / "data.hpi", std::ios::binary);
        file.write(
            reinterpret_cast<const char*>(archive.data()),
            static_cast<std::streamsize>(archive.size())
        );
    }

    // Total Annihilation's plan reports the archive as failing to open.
    oa::AssetStore plain(scratch.path());
    const auto refused = plain.discover(oa::DiscoveryPlan{});
    CHECK(refused.size() == 1 && !refused[0].mounted && !refused[0].error.empty());
    CHECK(plain.mount_paths().empty());
    CHECK(!plain.try_mount(scratch.path() / "data.hpi"));

    oa::DiscoveryPlan plan;
    plan.archive_versions = ArchiveVersions::v2;
    oa::AssetStore store(scratch.path());
    const auto taken = store.discover(plan);
    CHECK(taken.size() == 1 && taken[0].mounted && taken[0].error.empty());
    CHECK(store.mount_paths().size() == 1);
    if (store.mount_paths().size() != 1)
        return;
    CHECK(store.mounted(0).version() == oa::formats::hpi::VersionV2);
    CHECK(store.file_size("big.bin") == big.size());
    CHECK(store.read("units/knight.fbi").bytes == text("[UNITINFO]{name=Knight;}"));
    CHECK(store.read("UNITS\\DEEP\\X").bytes == text("x"));
    CHECK(!store.read_if_present("units/absent.fbi"));

    // A file read through a handle, a piece at a time.
    oa::ResourceFile* handle = store.open("big.bin");
    CHECK(handle != nullptr);
    if (handle != nullptr) {
        CHECK(oa::AssetStore::archived(handle));
        CHECK(oa::AssetStore::length(handle) == big.size());
        Bytes read;
        Bytes piece(5000);
        for (;;) {
            const int32_t count = oa::AssetStore::read(handle, piece);
            if (count <= 0)
                break;
            read.insert(read.end(), piece.begin(), piece.begin() + count);
        }
        CHECK(read == big);
        oa::AssetStore::close(handle);
    }

    // A store mounts one by name when told the version.
    oa::AssetStore named(scratch.path());
    CHECK(named.try_mount(scratch.path() / "data.hpi", nullptr, ArchiveVersions::any));
    CHECK(named.read("readme.txt").bytes == text("stored as it is"));
}

/// Writes a version 2 archive of one tree to a file.
void write_archive(const std::filesystem::path& path, const Dir& tree) {
    Builder builder;
    builder.lay_out(tree, 0);
    const Bytes archive = builder.finish(true);
    std::ofstream file(path, std::ios::binary);
    file.write(
        reinterpret_cast<const char*>(archive.data()), static_cast<std::streamsize>(archive.size())
    );
}

/// Of the archives that hold a file, the first mounted serves it unless the
/// store is told the newest record wins; then the record's date decides and
/// a tie stays with the first mounted.
void newest_file_wins() {
    const Scratch scratch;
    const auto tree = [](std::string_view who, uint32_t unit, uint32_t tied, uint32_t only) {
        const std::string name(who);
        return Dir{
            "",
            {File{"tied.txt", text("tied " + name), false, tied}},
            {Dir{
                "units",
                {File{"knight.fbi", text("knight " + name), true, unit},
                 File{"only-" + name + ".fbi", text("only " + name), false, only}},
                {}
            }}
        };
    };
    // a.hpi mounts first: its copy of the unit is the older one.
    write_archive(scratch.path() / "a.hpi", tree("a", 100, 500, 900));
    write_archive(scratch.path() / "b.hpi", tree("b", 0x90000000U, 500, 1));
    write_archive(scratch.path() / "c.hpi", tree("c", 300, 499, 1));

    oa::DiscoveryPlan plan;
    plan.archive_versions = ArchiveVersions::v2;
    oa::AssetStore first(scratch.path());
    (void)first.discover(plan);
    CHECK(first.mount_paths().size() == 3);
    CHECK(first.archive_precedence() == oa::ArchivePrecedence::first_mounted);
    CHECK(first.read("units/knight.fbi").bytes == text("knight a"));
    CHECK(first.read("tied.txt").bytes == text("tied a"));

    plan.precedence = oa::ArchivePrecedence::newest_file;
    oa::AssetStore newest(scratch.path());
    (void)newest.discover(plan);
    CHECK(newest.archive_precedence() == oa::ArchivePrecedence::newest_file);
    // The dates compare unsigned: one past 2038 is the newest.
    CHECK(newest.read("units/knight.fbi").bytes == text("knight b"));
    CHECK(newest.read("units/knight.fbi").source.filename() == "b.hpi");
    CHECK(newest.provider("units/knight.fbi").path.filename() == "b.hpi");
    CHECK(newest.file_size("units/knight.fbi") == text("knight b").size());
    CHECK(newest.read("tied.txt").bytes == text("tied a"));
    CHECK(newest.read("units/only-c.fbi").bytes == text("only c"));
    oa::ResourceFile* handle = newest.open("UNITS\\KNIGHT.FBI");
    CHECK(handle != nullptr);
    if (handle != nullptr) {
        Bytes read(64);
        const int32_t count = oa::AssetStore::read(handle, read);
        read.resize(count > 0 ? static_cast<std::size_t>(count) : 0);
        CHECK(read == text("knight b"));
        oa::AssetStore::close(handle);
    }
    // A loose file still comes before every archive.
    std::filesystem::create_directories(scratch.path() / "units");
    std::ofstream(scratch.path() / "units" / "knight.fbi") << "knight loose";
    oa::AssetStore loose(scratch.path());
    (void)loose.discover(plan);
    CHECK(loose.read("units/knight.fbi").bytes == text("knight loose"));

    // The rule can be changed on a store already mounted.
    newest.set_archive_precedence(oa::ArchivePrecedence::first_mounted);
    CHECK(newest.read("units/knight.fbi").bytes == text("knight a"));
}

} // namespace

int main() {
    try {
        versions_taken();
        reads(false);
        reads(true);
        refused_directories();
        refused_blocks();
        refused_files();
        mounted_in_a_store();
        newest_file_wins();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "unexpected exception: %s\n", error.what());
        return 1;
    }
    if (failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("hpi v2: ok");
    return 0;
}
