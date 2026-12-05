#pragma once

#include <juce_core/juce_core.h>

#include <cstdint>
#include <filesystem>
#include <list>
#include <memory>
#include <optional>
#include <stop_token>
#include <vector>

namespace wavecrate
{
struct ZipEntry
{
    juce::File archive;
    std::filesystem::file_time_type modified;
    std::uintmax_t archiveBytes;
    std::uint64_t index;
    juce::String path;
    std::uint64_t bytes;
    std::uint32_t crc;
    bool encrypted;
    bool operator==(const ZipEntry&) const = default;
};

struct ZipFolder
{
    juce::StringArray folders;
    std::vector<ZipEntry> samples;
    juce::String error;
};

ZipFolder readZipFolder(const juce::File& archive, const juce::String& prefix, std::stop_token stop);

struct SampleSource
{
    juce::File local;
    std::optional<ZipEntry> entry;
};

using FileLease = std::shared_ptr<const juce::File>;

// Accessed by one preparation worker. Readers retain leases, never archive handles.
class ZipPreviewCache final
{
public:
    explicit ZipPreviewCache(std::uint64_t budget = 512ull << 20, std::uint64_t entryLimit = 256ull << 20);
    ZipPreviewCache(const ZipPreviewCache&) = delete;
    ZipPreviewCache& operator=(const ZipPreviewCache&) = delete;
    FileLease resolve(const ZipEntry& entry, std::stop_token stop, juce::String& error);

private:
    struct Record { ZipEntry entry; FileLease file; };
    const FileLease directory;
    const std::uint64_t budget, entryLimit;
    std::list<Record> records;
};
}
