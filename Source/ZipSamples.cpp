#include "ZipSamples.h"

#include <zip.h>

#include <algorithm>
#include <array>
#include <set>

namespace wavecrate
{
namespace
{
using Archive = std::unique_ptr<zip_t, decltype(&zip_discard)>;
constexpr zip_int64_t maxEntries = 65536;

Archive openArchive(const juce::File& file, juce::String& error)
{
    int code = 0;
    Archive archive(zip_open(file.getFullPathName().toRawUTF8(), ZIP_RDONLY, &code), zip_discard);
    if (!archive)
    {
        zip_error_t reason;
        zip_error_init_with_code(&reason, code);
        error = "Cannot open ZIP: " + juce::String::fromUTF8(zip_error_strerror(&reason));
        zip_error_fini(&reason);
    }
    return archive;
}

struct CachePath
{
    juce::File path;
    FileLease parent;
    ~CachePath()
    {
        if (!path.deleteFile())
            juce::Logger::writeToLog("Cannot remove temporary ZIP preview path: " + path.getFullPathName());
    }
};

FileLease ownedPath(juce::File file, FileLease parent = {})
{
    auto owner = std::make_shared<CachePath>(std::move(file), std::move(parent));
    return FileLease(owner, &owner->path);
}

bool version(const juce::File& file, std::filesystem::file_time_type& modified,
             std::uintmax_t& bytes, juce::String& error)
{
    std::error_code ec;
    const std::filesystem::path path(file.getFullPathName().toWideCharPointer());
    modified = std::filesystem::last_write_time(path, ec);
    if (!ec)
        bytes = std::filesystem::file_size(path, ec);
    if (!ec)
        return true;
    error = "Cannot read ZIP: " + juce::String(ec.message());
    return false;
}

bool current(const ZipEntry& entry, juce::String& error)
{
    std::filesystem::file_time_type modified;
    std::uintmax_t bytes = 0;
    if (!version(entry.archive, modified, bytes, error))
        return false;
    if (modified == entry.modified && bytes == entry.archiveBytes)
        return true;
    error = "The ZIP changed. Use Open to reopen the library folder.";
    return false;
}
}

ZipFolder readZipFolder(const juce::File& file, const juce::String& prefix, std::stop_token stop)
{
    ZipFolder result;
    std::filesystem::file_time_type modified;
    std::uintmax_t bytes = 0;
    if (!version(file, modified, bytes, result.error))
        return result;
    auto archive = openArchive(file, result.error);
    if (!archive)
        return result;
    const auto count = zip_get_num_entries(archive.get(), 0);
    if (count < 0 || count > maxEntries)
    {
        result.error = "Cannot browse ZIP: invalid directory or more than 65,536 entries.";
        return result;
    }
    std::set<juce::String> folders;
    for (zip_int64_t i = 0; i < count && !stop.stop_requested(); ++i)
    {
        zip_stat_t info;
        if (zip_stat_index(archive.get(), static_cast<zip_uint64_t>(i), 0, &info) != 0
            || !(info.valid & ZIP_STAT_NAME))
        {
            result.error = "Cannot read the ZIP directory.";
            return result;
        }
        const auto path = juce::String::fromUTF8(info.name).replaceCharacter('\\', '/');
        if (!path.startsWith(prefix) || path.startsWithChar('/') || path.containsChar(':')
            || path.contains("//") || ("/" + path + "/").contains("/../")
            || ("/" + path + "/").contains("/./"))
            continue;
        const auto name = path.substring(prefix.length());
        if (name.containsChar('/'))
            folders.insert(name.upToFirstOccurrenceOf("/", false, false));
        else if (name.endsWithIgnoreCase(".wav"))
        {
            constexpr auto required = ZIP_STAT_SIZE | ZIP_STAT_CRC | ZIP_STAT_ENCRYPTION_METHOD;
            if ((info.valid & required) != required)
            {
                result.error = "Incomplete ZIP directory entry.";
                return result;
            }
            result.samples.push_back({ file, modified, bytes, static_cast<std::uint64_t>(i), path,
                                       info.size, info.crc, info.encryption_method != ZIP_EM_NONE });
        }
    }
    for (const auto& folder : folders)
        result.folders.add(folder);
    result.folders.sort(true);
    std::stable_sort(result.samples.begin(), result.samples.end(), [](const auto& a, const auto& b)
    {
        const auto folded = a.path.compareIgnoreCase(b.path);
        return folded != 0 ? folded < 0 : a.path < b.path;
    });
    return result;
}

ZipPreviewCache::ZipPreviewCache(std::uint64_t cacheBudget, std::uint64_t maxEntry)
    : directory(ownedPath(juce::File::getSpecialLocation(juce::File::tempDirectory)
                    .getChildFile("WaveCrate-" + juce::Uuid().toString()))),
      budget(cacheBudget), entryLimit(maxEntry)
{
}

FileLease ZipPreviewCache::resolve(const ZipEntry& entry, std::stop_token stop, juce::String& error)
{
    error.clear();
    if (stop.stop_requested() || !current(entry, error))
        return {};
    if (entry.encrypted || entry.bytes > entryLimit || entry.bytes > budget)
    {
        error = entry.encrypted ? "Password-protected ZIP entries cannot be previewed."
                                : "This WAV exceeds the ZIP preview size limit.";
        return {};
    }
    auto archive = openArchive(entry.archive, error);
    if (!archive)
        return {};
    zip_stat_t info;
    if (zip_stat_index(archive.get(), entry.index, 0, &info) != 0
        || entry.path != juce::String::fromUTF8(info.name).replaceCharacter('\\', '/')
        || info.size != entry.bytes || info.crc != entry.crc)
    {
        error = "The ZIP entry changed. Use Open to reopen the library folder.";
        return {};
    }
    std::uint64_t used = 0;
    for (auto i = records.begin(); i != records.end(); ++i)
    {
        if (i->entry == entry && i->file->existsAsFile())
        {
            records.splice(records.begin(), records, i);
            return records.front().file;
        }
        used += i->entry.bytes;
    }
    while (used > budget - entry.bytes || records.size() >= 128)
    {
        auto i = std::find_if(records.rbegin(), records.rend(), [](const auto& record)
        {
            return record.file.use_count() == 1;
        });
        if (i == records.rend() || !i->file->deleteFile())
        {
            error = "The ZIP preview cache is full and its files cannot be released.";
            return {};
        }
        used -= i->entry.bytes;
        records.erase(std::next(i).base());
    }
    std::unique_ptr<zip_file_t, decltype(&zip_fclose)> input(
        zip_fopen_index(archive.get(), entry.index, 0), zip_fclose);
    if (!input)
    {
        error = "Cannot read ZIP entry: " + juce::String::fromUTF8(zip_strerror(archive.get()));
        return {};
    }
    const auto made = directory->createDirectory();
    if (made.failed())
    {
        error = "Cannot create ZIP preview cache: " + made.getErrorMessage();
        return {};
    }
    auto file = ownedPath(directory->getChildFile(juce::Uuid().toString() + ".wav"), directory);
    juce::TemporaryFile partial(*file);
    auto output = partial.getFile().createOutputStream();
    if (!output)
    {
        error = "Cannot create temporary WAV.";
        return {};
    }
    std::array<char, 65536> buffer;
    std::uint64_t written = 0;
    while (!stop.stop_requested())
    {
        const auto n = zip_fread(input.get(), buffer.data(), buffer.size());
        if (n < 0 || (n == 0 && written != entry.bytes))
        {
            error = "ZIP entry is damaged or incomplete.";
            return {};
        }
        if (n == 0)
            break;
        if (static_cast<std::uint64_t>(n) > entry.bytes - written)
        {
            error = "ZIP entry exceeds its declared size.";
            return {};
        }
        if (!output->write(buffer.data(), static_cast<std::size_t>(n)))
        {
            error = "Cannot write the temporary WAV. Check free disk space.";
            return {};
        }
        written += static_cast<std::uint64_t>(n);
    }
    if (stop.stop_requested() || !current(entry, error))
        return {};
    if (zip_fclose(input.release()) != 0)
    {
        error = "The ZIP entry failed its integrity check.";
        return {};
    }
    output->flush();
    const auto status = output->getStatus();
    output.reset();
    if (status.failed() || !partial.overwriteTargetFileWithTemporary())
    {
        error = "Cannot finish writing the temporary WAV. Check free disk space.";
        return {};
    }
    records.push_front({ entry, file });
    return file;
}
}
