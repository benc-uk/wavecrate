#include "EditSession.h"
#include "ValidatedWavReader.h"

#include <juce_events/juce_events.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace wavecrate
{
namespace
{
constexpr int blockFrames = 4096;
constexpr std::size_t maximumOperations = 32;
constexpr std::uint64_t maximumWorkingBytes = 512ull * 1024 * 1024;
constexpr std::uint64_t maximumLeasedBytes = 2 * maximumWorkingBytes;

struct SourceRevision
{
    std::uintmax_t bytes = 0;
    std::filesystem::file_time_type modified;
    bool operator==(const SourceRevision&) const = default;
};

std::optional<SourceRevision> readRevision(const juce::File& file, juce::String& error)
{
    const std::filesystem::path path(file.getFullPathName().toWideCharPointer());
    std::error_code status;

    if (!std::filesystem::is_regular_file(path, status) || status)
    {
        error = "Cannot read the source WAV. Check that the file and drive are available.";
        return {};
    }

    const auto bytes = std::filesystem::file_size(path, status);

    if (status)
    {
        error = "Cannot read the source WAV size.";
        return {};
    }

    const auto modified = std::filesystem::last_write_time(path, status);

    if (status)
    {
        error = "Cannot read the source WAV modification time.";
        return {};
    }

    return SourceRevision { bytes, modified };
}

bool sameRevision(const juce::File& file, const SourceRevision& expected, juce::String& error)
{
    const auto actual = readRevision(file, error);

    if (!actual)
        return false;

    if (*actual != expected)
    {
        error = "The source WAV changed outside WaveCrate. Select it again before editing or exporting.";
        return false;
    }

    return true;
}

bool resolveRange(juce::Range<juce::int64> requested, juce::int64 total,
                  juce::Range<juce::int64>& result, juce::String& error)
{
    if (requested == juce::Range<juce::int64>())
        requested = { 0, total };

    if (requested.getStart() < 0 || requested.getEnd() > total
        || requested.getEnd() <= requested.getStart())
    {
        error = "Choose a non-empty frame range inside the sample.";
        return false;
    }

    result = requested;
    return true;
}

void logCleanupFailure(const juce::File& file)
{
    juce::Logger::writeToLog("WaveCrate could not remove its generated editing cache path: "
                            + file.getFullPathName());
}

// Readers may retain an old audition after the session advances. Bound those
// leases too, rather than turning undo history into an unbounded disk cache.
struct WorkingFiles
{
    WorkingFiles()
        : directory(juce::File::getSpecialLocation(juce::File::tempDirectory)
                        .getChildFile("WaveCrate").getChildFile("edit-" + juce::Uuid().toString()))
    {
    }

    ~WorkingFiles()
    {
        if (directoryCreated && !directory.deleteFile())
            logCleanupFailure(directory);
    }

    juce::File directory;
    std::mutex mutex;
    std::uint64_t bytes = 0;
    unsigned int files = 0;
    bool directoryCreated = false;
    bool cleanupFailed = false;
};

struct WorkingFileRecord
{
    ~WorkingFileRecord()
    {
        if (!reserved)
            return;

        const auto removed = !created->exchange(false) || file.deleteFile();

        if (!removed)
            logCleanupFailure(file);

        const std::lock_guard lock(store->mutex);

        if (!removed)
        {
            store->cleanupFailed = true;
            return;
        }

        store->bytes -= bytes;
        --store->files;
    }

    juce::File file;
    std::shared_ptr<WorkingFiles> store;
    std::shared_ptr<std::atomic<bool>> created;
    std::uint64_t bytes = 0;
    bool reserved = false;
};

std::shared_ptr<const juce::File> reserveWorkingFile(
    const std::shared_ptr<WorkingFiles>& store, std::uint64_t bytes,
    const std::shared_ptr<std::atomic<bool>>& created, juce::String& error)
{
    auto record = std::make_shared<WorkingFileRecord>();
    record->store = store;
    record->created = created;
    record->bytes = bytes;
    const std::lock_guard lock(store->mutex);

    if (store->cleanupFailed)
    {
        error = "The editing cache could not remove a generated WAV. Close its readers and restart WaveCrate before editing again.";
        return {};
    }

    if (bytes > maximumWorkingBytes)
    {
        error = "Edited audition exceeds the 512 MiB working WAV limit. Original WAV export is still available.";
        return {};
    }

    if (store->files >= 4 || bytes > maximumLeasedBytes - store->bytes)
    {
        error = "The editing cache is full. Stop old auditions and release their readers before editing again.";
        return {};
    }

    if (store->directory.createDirectory().failed())
    {
        error = "Cannot create the WaveCrate editing cache.";
        return {};
    }

    store->directoryCreated = true;
    record->file = store->directory.getChildFile(juce::Uuid().toString() + ".wav");
    store->bytes += bytes;
    ++store->files;
    record->reserved = true;
    return std::shared_ptr<const juce::File>(record, &record->file);
}

struct GeneratedFile
{
    ~GeneratedFile()
    {
        if (owned && created && created->exchange(false) && !file.deleteFile())
            logCleanupFailure(file);
    }

    juce::File file;
    std::shared_ptr<std::atomic<bool>> created;
    bool owned = false;
};

// Known frame counts allow a small RIFF header without a seek-back finaliser.
// Use the native handle so creation, writes, flush and close failures are explicit.
class WavOutput final
{
public:
    ~WavOutput()
    {
        if (handle != INVALID_HANDLE_VALUE)
            CloseHandle(handle);
    }

    static std::optional<std::uint64_t> sizeFor(juce::int64 frames, unsigned int channels,
                                               unsigned int bits, bool floating,
                                               juce::String& error)
    {
        const auto header = floating ? 56ull : 44ull;
        const auto frameBytes = static_cast<std::uint64_t>(channels) * (bits / 8);

        if (frames <= 0 || frameBytes == 0
            || static_cast<std::uint64_t>(frames)
                > (std::numeric_limits<std::uint32_t>::max() - header) / frameBytes)
        {
            error = "Output exceeds the safe RIFF WAV size limit. RF64 export is not supported.";
            return {};
        }

        const auto data = static_cast<std::uint64_t>(frames) * frameBytes;
        return header + data + (data & 1u);
    }

    bool open(const juce::File& file, const EditSession::Snapshot& metadata,
              juce::int64 frames, unsigned int bits, bool floating,
              std::atomic<bool>& created, juce::String& error)
    {
        const auto size = sizeFor(frames, metadata.channels, bits, floating, error);

        if (!size)
            return false;

        channels = metadata.channels;
        bitDepth = bits;
        const auto frameBytes = channels * (bits / 8);
        const auto dataBytes = static_cast<std::uint32_t>(frames * frameBytes);
        needsPadding = (dataBytes & 1u) != 0;
        std::vector<std::uint8_t> header;
        const auto text = [&](const char* value)
        {
            header.insert(header.end(), value, value + 4);
        };
        const auto number = [&](std::uint32_t value, int count)
        {
            for (int i = 0; i < count; ++i)
                header.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
        };
        text("RIFF");
        number(static_cast<std::uint32_t>(*size - 8), 4);
        text("WAVE");
        text("fmt ");
        number(16, 4);
        number(floating ? 3 : 1, 2);
        number(channels, 2);
        number(static_cast<std::uint32_t>(metadata.sampleRate), 4);
        number(static_cast<std::uint32_t>(metadata.sampleRate) * frameBytes, 4);
        number(frameBytes, 2);
        number(bits, 2);

        if (floating)
        {
            text("fact");
            number(4, 4);
            number(static_cast<std::uint32_t>(frames), 4);
        }

        text("data");
        number(dataBytes, 4);
        encoded.resize(static_cast<std::size_t>(blockFrames) * frameBytes);
        handle = CreateFileW(file.getFullPathName().toWideCharPointer(), GENERIC_WRITE, 0, nullptr,
                             CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);

        if (handle == INVALID_HANDLE_VALUE)
        {
            error = "Cannot create the generated WAV. Check folder access and free disk space.";
            return false;
        }

        created.store(true);
        return write(header.data(), header.size(), error);
    }

    bool writeAudio(const juce::AudioBuffer<float>& buffer, int count, juce::String& error)
    {
        std::size_t position = 0;

        for (int frame = 0; frame < count; ++frame)
        {
            for (unsigned int channel = 0; channel < channels; ++channel)
            {
                const auto value = std::bit_cast<std::uint32_t>(
                    buffer.getSample(static_cast<int>(channel), frame));

                for (unsigned int byte = 0; byte < bitDepth / 8; ++byte)
                    encoded[position++] = static_cast<std::uint8_t>(value >> (8 * byte));
            }
        }

        return write(encoded.data(), position, error);
    }

    bool writePcm(const std::array<std::array<int, blockFrames>, 2>& samples,
                  int count, juce::String& error)
    {
        std::size_t position = 0;

        for (int frame = 0; frame < count; ++frame)
        {
            for (unsigned int channel = 0; channel < channels; ++channel)
            {
                auto value = static_cast<std::uint32_t>(samples[channel][static_cast<std::size_t>(frame)])
                    >> (32 - bitDepth);

                if (bitDepth == 8)
                    value = (value + 128) & 255;

                for (unsigned int byte = 0; byte < bitDepth / 8; ++byte)
                    encoded[position++] = static_cast<std::uint8_t>(value >> (8 * byte));
            }
        }

        return write(encoded.data(), position, error);
    }

    bool finish(juce::String& error)
    {
        const std::uint8_t padding = 0;

        if (needsPadding && !write(&padding, 1, error))
            return false;

        const auto flushed = FlushFileBuffers(handle) != FALSE;
        const auto closed = CloseHandle(handle) != FALSE;
        handle = INVALID_HANDLE_VALUE;

        if (!flushed || !closed)
        {
            error = "The WAV could not be finalised or flushed to disk. Nothing was exported.";
            return false;
        }

        return true;
    }

private:
    bool write(const void* data, std::size_t size, juce::String& error)
    {
        DWORD written = 0;

        if (!WriteFile(handle, data, static_cast<DWORD>(size), &written, nullptr) || written != size)
        {
            error = "The WAV write failed. Check disk space and folder access.";
            return false;
        }

        return true;
    }

    HANDLE handle = INVALID_HANDLE_VALUE;
    unsigned int channels = 0;
    unsigned int bitDepth = 0;
    bool needsPadding = false;
    std::vector<std::uint8_t> encoded;
};
}

struct EditSession::Impl final : juce::AsyncUpdater
{
    explicit Impl(EditSession& session) : owner(session)
    {
        try
        {
            worker = std::thread([this] { run(); });
        }
        catch (const std::exception&)
        {
            workerAvailable = false;
            snapshot.state = State::error;
            snapshot.message = "The editing worker could not start. Restart WaveCrate.";
        }
    }

    ~Impl() override
    {
        {
            const std::lock_guard lock(mutex);
            shuttingDown = true;
            ++generation;
            pending.reset();
        }

        changed.notify_one();

        if (worker.joinable())
            worker.join();

        cancelPendingUpdate();
    }

    struct Operation
    {
        juce::Range<juce::int64> frames;
        double gain = 1.0;
        std::uint64_t revision = 0;
        bool reverse = false;
        std::optional<FadeDirection> fadeDirection;
        FadeShape fadeShape = FadeShape::linear;
        bool crop = false;
        bool polarity = false;
        bool dcRemoval = false;
        std::array<double, 2> dcOffsets {};

        double gainAt(juce::int64 frame) const
        {
            if (!fadeDirection)
                return gain;

            const auto offset = frame - frames.getStart();
            const auto last = frames.getLength() - 1;

            if (offset == 0)
                return *fadeDirection == FadeDirection::in ? 0.0 : 1.0;

            if (offset == last)
                return *fadeDirection == FadeDirection::in ? 1.0 : 0.0;

            const auto t = static_cast<double>(offset) / static_cast<double>(last);
            const auto ramp = *fadeDirection == FadeDirection::in ? t : 1.0 - t;
            return fadeShape == FadeShape::linear
                ? ramp : std::sin(juce::MathConstants<double>::halfPi * ramp);
        }
    };

    enum class Kind { load, render, normalise, exportFile, removeDc, trimSilence };

    struct Request
    {
        Kind kind = Kind::load;
        std::uint64_t generation = 0;
        Snapshot base;
        std::shared_ptr<const juce::File> sourceLease;
        SourceRevision sourceRevision;
        juce::int64 originalFrames = 0;
        std::vector<Operation> history;
        std::size_t cursor = 0;
        std::uint64_t savedRevision = 0;
        juce::File destination;
        juce::Range<juce::int64> exportFrames;
        bool wholeExport = false;
        Operation proposed;
        double targetPeak = 0.0;
        double silenceThreshold = 0.0;
        juce::int64 paddingFrames = 0;
    };

    bool cancelled(const Request& request) const
    {
        return generation.load() != request.generation;
    }

    bool usable() const
    {
        return snapshot.auditionFile != juce::File() && revision.has_value();
    }

    bool commandAllowed()
    {
        if (snapshot.state == State::loading || snapshot.state == State::busy)
            return false;

        if (!workerAvailable)
        {
            fail("The editing worker could not start. Restart WaveCrate.");
            return false;
        }

        return usable();
    }

    void fail(const juce::String& message)
    {
        snapshot.state = State::error;
        snapshot.message = message;
        triggerAsyncUpdate();
    }

    void flags()
    {
        snapshot.canUndo = cursor > 0;
        snapshot.canRedo = cursor < history.size();
        snapshot.hasEdits = cursor > 0;
        snapshot.needsExport = snapshot.hasEdits && currentRevision(history, cursor) != savedRevision;
    }

    static std::uint64_t currentRevision(const std::vector<Operation>& operations, std::size_t count)
    {
        return count == 0 ? 0 : operations[count - 1].revision;
    }

    Request requestFor(Kind kind) const
    {
        Request result;
        result.kind = kind;
        result.base = snapshot;
        result.sourceLease = sourceLease;
        result.sourceRevision = *revision;
        result.originalFrames = originalFrames;
        result.history = history;
        result.cursor = cursor;
        result.savedRevision = savedRevision;
        return result;
    }

    void enqueue(Request request, const juce::String& message)
    {
        request.generation = ++generation;
        pending = std::move(request);
        snapshot.state = State::busy;
        snapshot.message = message;
        changed.notify_one();
        triggerAsyncUpdate();
    }

    void loadFile(const juce::File& file, std::shared_ptr<const juce::File> lease)
    {
        std::shared_ptr<const juce::File> retiredAudition;
        std::shared_ptr<const juce::File> retiredSource;

        {
            const std::lock_guard lock(mutex);
            retiredAudition = std::move(snapshot.auditionLease);
            retiredSource = std::move(sourceLease);
            resetAndLoad(file, std::move(lease), {});
        }
    }

    void resetAndLoad(juce::File file, std::shared_ptr<const juce::File> lease, juce::File lastExport)
    {
        ++generation;
        pending.reset();
        history.clear();
        cursor = 0;
        savedRevision = 0;
        revision.reset();
        originalFrames = 0;
        sourceLease = std::move(lease);
        snapshot = {};
        snapshot.source = file;
        snapshot.lastExport = std::move(lastExport);

        if (file == juce::File())
        {
            sourceLease.reset();
        }
        else if (!workerAvailable)
        {
            fail("The editing worker could not start. Restart WaveCrate.");
        }
        else
        {
            Request request;
            request.generation = generation.load();
            request.base = snapshot;
            request.sourceLease = sourceLease;
            pending = std::move(request);
            snapshot.state = State::loading;
            snapshot.message = "Loading edit session...";
        }

        changed.notify_one();
        triggerAsyncUpdate();
    }

    void applyGain(juce::Range<juce::int64> frames, double decibels)
    {
        const std::lock_guard lock(mutex);

        if (!commandAllowed())
            return;

        juce::String error;
        juce::Range<juce::int64> range;

        if (!std::isfinite(decibels) || decibels < -60.0 || decibels > 24.0)
        {
            fail("Gain must be a finite value from -60 to +24 dB.");
            return;
        }

        if (!resolveRange(frames.isEmpty() ? juce::Range<juce::int64>() : frames,
                          snapshot.totalFrames, range, error))
        {
            fail(error);
            return;
        }

        if (decibels == 0.0)
        {
            snapshot.state = State::ready;
            snapshot.message = "0 dB leaves the sample unchanged.";
            triggerAsyncUpdate();
            return;
        }

        if (cursor >= maximumOperations)
        {
            fail("The edit session has reached its 32-operation limit. Export or discard before starting a new session.");
            return;
        }

        auto request = requestFor(Kind::render);
        request.history.resize(cursor);
        request.history.push_back({ range, std::pow(10.0, decibels / 20.0), ++nextRevision });
        request.cursor = request.history.size();
        enqueue(std::move(request), "Applying gain...");
    }

    void moveHistory(int direction)
    {
        const std::lock_guard lock(mutex);

        if (!commandAllowed() || (direction < 0 ? cursor == 0 : cursor == history.size()))
            return;

        auto request = requestFor(Kind::render);
        request.cursor = direction < 0 ? cursor - 1 : cursor + 1;
        enqueue(std::move(request), direction < 0 ? "Undoing edit..." : "Redoing edit...");
    }

    void normalisePeak(juce::Range<juce::int64> frames, double targetDecibels)
    {
        const std::lock_guard lock(mutex);

        if (!commandAllowed())
            return;

        juce::String error;
        juce::Range<juce::int64> range;

        if (!std::isfinite(targetDecibels) || targetDecibels < -60.0 || targetDecibels > 0.0)
        {
            fail("Peak normalisation target must be a finite value from -60 to 0 dBFS.");
            return;
        }

        if (!resolveRange(frames.isEmpty() ? juce::Range<juce::int64>() : frames,
                          snapshot.totalFrames, range, error))
        {
            fail(error);
            return;
        }

        auto request = requestFor(Kind::normalise);
        request.proposed = { range, 1.0, ++nextRevision };
        request.targetPeak = std::pow(10.0, targetDecibels / 20.0);
        enqueue(std::move(request), "Measuring edited peak...");
    }

    void applyReverse(juce::Range<juce::int64> frames)
    {
        const std::lock_guard lock(mutex);

        if (!commandAllowed())
            return;

        juce::String error;
        juce::Range<juce::int64> range;

        if (!resolveRange(frames.isEmpty() ? juce::Range<juce::int64>() : frames,
                          snapshot.totalFrames, range, error))
        {
            fail(error);
            return;
        }

        if (range.getLength() == 1)
        {
            snapshot.state = State::ready;
            snapshot.message = "A one-frame range is unchanged by reverse.";
            triggerAsyncUpdate();
            return;
        }

        if (cursor >= maximumOperations)
        {
            fail("The edit session has reached its 32-operation limit. Export or discard before starting a new session.");
            return;
        }

        auto request = requestFor(Kind::render);
        request.history.resize(cursor);
        request.history.push_back({ range, 1.0, ++nextRevision, true });
        request.cursor = request.history.size();
        enqueue(std::move(request), "Reversing audio...");
    }

    void applyFade(juce::Range<juce::int64> frames, FadeDirection direction, FadeShape shape)
    {
        const std::lock_guard lock(mutex);

        if (!commandAllowed())
            return;

        if (direction != FadeDirection::in && direction != FadeDirection::out)
        {
            fail("Choose fade in or fade out.");
            return;
        }

        if (shape != FadeShape::linear && shape != FadeShape::equalPower)
        {
            fail("Choose a Linear or Equal-power fade shape.");
            return;
        }

        juce::String error;
        juce::Range<juce::int64> range;

        if (!resolveRange(frames, snapshot.totalFrames, range, error))
        {
            fail(error);
            return;
        }

        if (range.getLength() == 1)
        {
            snapshot.state = State::ready;
            snapshot.message = "A one-frame range is unchanged by fade.";
            triggerAsyncUpdate();
            return;
        }

        if (cursor >= maximumOperations)
        {
            fail("The edit session has reached its 32-operation limit. Export or discard before starting a new session.");
            return;
        }

        auto request = requestFor(Kind::render);
        request.history.resize(cursor);
        request.history.push_back({ range, 1.0, ++nextRevision, false, direction, shape });
        request.cursor = request.history.size();
        enqueue(std::move(request), direction == FadeDirection::in ? "Fading in..." : "Fading out...");
    }

    void cropToSelection(juce::Range<juce::int64> frames)
    {
        const std::lock_guard lock(mutex);
        if (!commandAllowed())
            return;

        if (frames.isEmpty())
        {
            fail("Select a non-empty region before cropping.");
            return;
        }

        juce::String error;
        juce::Range<juce::int64> range;
        if (!resolveRange(frames, snapshot.totalFrames, range, error))
        {
            fail(error);
            return;
        }
        if (range.getLength() == snapshot.totalFrames)
        {
            snapshot.state = State::ready;
            snapshot.message = "The selection already covers the whole sample; audio is unchanged.";
            triggerAsyncUpdate();
            return;
        }
        if (cursor >= maximumOperations)
        {
            fail("The edit session has reached its 32-operation limit. Export or discard before starting a new session.");
            return;
        }

        auto request = requestFor(Kind::render);
        request.history.resize(cursor);
        Operation operation { range, 1.0, ++nextRevision };
        operation.crop = true;
        request.history.push_back(operation);
        request.cursor = request.history.size();
        enqueue(std::move(request), "Cropping to selection...");
    }

    void trimSilence(double thresholdDecibels, double paddingMilliseconds)
    {
        const std::lock_guard lock(mutex);
        if (!commandAllowed())
            return;
        if (!std::isfinite(thresholdDecibels) || thresholdDecibels < -120.0 || thresholdDecibels > 0.0)
        {
            fail("Silence threshold must be a finite value from -120 to 0 dBFS.");
            return;
        }
        if (!std::isfinite(paddingMilliseconds) || paddingMilliseconds < 0.0 || paddingMilliseconds > 1000.0)
        {
            fail("Trim padding must be a finite value from 0 to 1000 ms.");
            return;
        }
        auto request = requestFor(Kind::trimSilence);
        request.proposed = { { 0, snapshot.totalFrames }, 1.0, ++nextRevision };
        request.proposed.crop = true;
        request.silenceThreshold = std::pow(10.0, thresholdDecibels / 20.0);
        request.paddingFrames = static_cast<juce::int64>(
            std::llround(snapshot.sampleRate * paddingMilliseconds / 1000.0));
        enqueue(std::move(request), "Finding leading and trailing silence...");
    }

    void removeDcOffset(juce::Range<juce::int64> frames)
    {
        const std::lock_guard lock(mutex);
        if (!commandAllowed())
            return;
        juce::String error;
        juce::Range<juce::int64> range;
        if (!resolveRange(frames, snapshot.totalFrames, range, error))
        {
            fail(error);
            return;
        }
        auto request = requestFor(Kind::removeDc);
        request.proposed = { range, 1.0, ++nextRevision };
        request.proposed.dcRemoval = true;
        enqueue(std::move(request), "Measuring DC offset...");
    }

    void invertPolarity(juce::Range<juce::int64> frames)
    {
        const std::lock_guard lock(mutex);
        if (!commandAllowed())
            return;
        juce::String error;
        juce::Range<juce::int64> range;
        if (!resolveRange(frames, snapshot.totalFrames, range, error))
        {
            fail(error);
            return;
        }
        if (cursor >= maximumOperations)
        {
            fail("The edit session has reached its 32-operation limit. Export or discard before starting a new session.");
            return;
        }
        auto request = requestFor(Kind::render);
        request.history.resize(cursor);
        Operation operation { range, 1.0, ++nextRevision };
        operation.polarity = true;
        request.history.push_back(operation);
        request.cursor = request.history.size();
        enqueue(std::move(request), "Inverting polarity...");
    }

    void discard()
    {
        std::shared_ptr<const juce::File> retiredAudition;

        {
            const std::lock_guard lock(mutex);

            if (!commandAllowed())
                return;

            // Discard is unconditional once requested. A missing or changed original
            // must not trap the user in a dirty session that cannot be abandoned.
            retiredAudition = std::move(snapshot.auditionLease);
            resetAndLoad(snapshot.source, sourceLease, snapshot.lastExport);
        }
    }

    void exportTo(const juce::File& destination, juce::Range<juce::int64> frames)
    {
        const std::lock_guard lock(mutex);

        if (!commandAllowed())
            return;

        juce::String error;
        juce::Range<juce::int64> range;

        if (!destination.hasFileExtension(".wav"))
        {
            fail("Export requires a new .wav destination.");
            return;
        }

        if (destination == snapshot.source)
        {
            fail("The destination already exists. Choose a new WAV filename; originals are never replaced.");
            return;
        }

        if (!resolveRange(frames, snapshot.totalFrames, range, error))
        {
            fail(error);
            return;
        }

        auto request = requestFor(Kind::exportFile);
        request.destination = destination;
        request.exportFrames = range;
        request.wholeExport = frames == juce::Range<juce::int64>();
        enqueue(std::move(request), "Exporting WAV...");
    }

    void cancel()
    {
        std::shared_ptr<const juce::File> retiredSource;
        const std::lock_guard lock(mutex);

        if (snapshot.state != State::loading && snapshot.state != State::busy)
            return;

        ++generation;
        pending.reset();

        if (usable())
        {
            snapshot.state = State::ready;
            snapshot.message = "Cancelled. Previous edits and audition are unchanged.";
        }
        else
        {
            const auto lastExport = snapshot.lastExport;
            snapshot = {};
            snapshot.lastExport = lastExport;
            retiredSource = std::move(sourceLease);
            snapshot.message = "Loading cancelled.";
        }

        changed.notify_one();
        triggerAsyncUpdate();
    }

    Snapshot getSnapshot() const
    {
        const std::lock_guard lock(mutex);
        return snapshot;
    }

    std::unique_ptr<juce::AudioFormatReader> openSource(const Request& request,
                                                       std::atomic<bool>& readFailed,
                                                       juce::String& error)
    {
        if (cancelled(request)
            || (request.kind != Kind::load
                && !sameRevision(request.base.source, request.sourceRevision, error)))
            return {};

        auto reader = createValidatedWavReader(request.base.source, generation,
                                               request.generation, readFailed, error);

        if (reader && request.kind != Kind::load
            && (reader->sampleRate != request.base.sampleRate
                || reader->lengthInSamples != request.originalFrames
                || reader->numChannels != request.base.channels
                || reader->bitsPerSample != request.base.bitDepth
                || reader->usesFloatingPointData != request.base.floatingPoint))
        {
            error = "The source WAV format changed. Select it again.";
            return {};
        }

        return reader;
    }

    struct ProcessedBlock
    {
        ProcessedBlock(int channels, std::size_t operations)
            : scratch(channels, blockFrames), gains(operations)
        {
        }

        juce::AudioBuffer<float> scratch;
        std::array<std::array<int, blockFrames>, 2> readIntegral;
        std::array<std::array<int, blockFrames>, 2> integral;
        std::array<std::array<double, blockFrames>, 2> values;
        std::array<juce::int64, blockFrames> sourceFrames;
        std::array<std::uint32_t, blockFrames> changeMasks;
        // Heap storage is bounded by 32 operations and one read block, shared by channels.
        std::vector<std::array<double, blockFrames>> gains;
    };

    bool readProcessed(const Request& request, juce::AudioFormatReader& reader,
                       std::atomic<bool>& readFailed, ProcessedBlock& block,
                       juce::int64 position, int count, juce::String& error)
    {
        if (cancelled(request))
            return false;

        // Resolve coefficients in each edit's timeline before earlier crops and
        // reverses map those positions back to original frames.
        for (int frame = 0; frame < count; ++frame)
        {
            auto mapped = position + frame;
            std::uint32_t mask = 0;

            for (auto index = request.cursor; index > 0; --index)
            {
                const auto& operation = request.history[index - 1];

                if (operation.crop)
                {
                    mapped += operation.frames.getStart();
                    continue;
                }
                if (!operation.frames.contains(mapped))
                    continue;

                if (operation.reverse)
                    mapped = operation.frames.getStart() + (operation.frames.getEnd() - 1 - mapped);
                else
                {
                    mask |= std::uint32_t { 1 } << (index - 1);
                    block.gains[index - 1][static_cast<std::size_t>(frame)] = operation.gainAt(mapped);
                }
            }

            block.sourceFrames[static_cast<std::size_t>(frame)] = mapped;
            block.changeMasks[static_cast<std::size_t>(frame)] = mask;
        }

        std::array<int*, 2> pointers { block.readIntegral[0].data(), block.readIntegral[1].data() };

        // Interval reversals create piecewise contiguous +1/-1 runs. Read each
        // run once, then reorder in memory, rather than seeking for every frame.
        for (int start = 0; start < count;)
        {
            if (cancelled(request))
                return false;

            int end = start + 1;
            juce::int64 direction = 1;

            if (end < count)
            {
                const auto difference = block.sourceFrames[static_cast<std::size_t>(end)]
                    - block.sourceFrames[static_cast<std::size_t>(start)];

                if (difference == 1 || difference == -1)
                {
                    direction = difference;
                    ++end;

                    while (end < count
                           && block.sourceFrames[static_cast<std::size_t>(end)]
                                - block.sourceFrames[static_cast<std::size_t>(end - 1)] == direction)
                        ++end;
                }
            }

            const auto sourceStart = block.sourceFrames[static_cast<std::size_t>(
                direction > 0 ? start : end - 1)];
            const auto length = end - start;
            const auto read = reader.usesFloatingPointData
                ? reader.read(block.scratch.getArrayOfWritePointers(), block.scratch.getNumChannels(),
                              sourceStart, length)
                : reader.read(pointers.data(), block.scratch.getNumChannels(), sourceStart, length, false);

            if (!read || readFailed.load())
            {
                error = "The source WAV became unreadable or was truncated. Nothing was committed.";
                return false;
            }

            for (unsigned int channel = 0; channel < reader.numChannels; ++channel)
            {
                for (int frame = start; frame < end; ++frame)
                {
                    const auto input = static_cast<std::size_t>(
                        direction > 0 ? frame - start : end - 1 - frame);
                    const auto output = static_cast<std::size_t>(frame);
                    double value = 0.0;

                    if (reader.usesFloatingPointData)
                    {
                        value = block.scratch.getSample(static_cast<int>(channel), static_cast<int>(input));
                    }
                    else
                    {
                        const auto raw = block.readIntegral[channel][input];
                        block.integral[channel][output] = raw;
                        value = static_cast<double>(raw) / 2147483648.0;
                    }

                    if (!std::isfinite(value))
                    {
                        error = "The source contains non-finite audio samples. Editing and export require finite audio.";
                        return false;
                    }

                    for (std::size_t index = 0; index < request.cursor; ++index)
                    {
                        if ((block.changeMasks[output] & (std::uint32_t { 1 } << index)) != 0)
                        {
                            const auto& operation = request.history[index];
                            if (operation.polarity)
                                value = -value;
                            else if (operation.dcRemoval)
                            {
                                if (operation.dcOffsets[channel] != 0.0)
                                    value = std::clamp(value - operation.dcOffsets[channel], -1.0, 1.0);
                            }
                            else
                            {
                                const auto gain = block.gains[index][output];
                                value = gain == 0.0 ? 0.0 : std::clamp(value * gain, -1.0, 1.0);
                            }
                        }
                    }

                    block.values[channel][output] = value;
                }
            }

            start = end;
        }

        return !cancelled(request);
    }

    bool measurePeak(const Request& request, juce::AudioFormatReader& reader,
                     std::atomic<bool>& readFailed, double& peak, juce::String& error)
    {
        ProcessedBlock block(static_cast<int>(reader.numChannels), request.cursor);
        peak = 0.0;

        for (auto position = request.proposed.frames.getStart();
             position < request.proposed.frames.getEnd();)
        {
            const auto count = static_cast<int>(
                std::min<juce::int64>(blockFrames, request.proposed.frames.getEnd() - position));

            if (!readProcessed(request, reader, readFailed, block, position, count, error))
                return false;

            for (unsigned int channel = 0; channel < reader.numChannels; ++channel)
                for (int frame = 0; frame < count; ++frame)
                    peak = std::max(peak, std::abs(block.values[channel][static_cast<std::size_t>(frame)]));

            position += count;
        }

        return !cancelled(request);
    }

    bool analyseCleaning(Request& request, juce::AudioFormatReader& reader,
                         std::atomic<bool>& readFailed, bool& unchanged, juce::String& message,
                         juce::String& error)
    {
        ProcessedBlock block(static_cast<int>(reader.numChannels), request.cursor);
        const auto range = request.proposed.frames;
        std::array<double, 2> sums {}, corrections {};
        auto first = range.getEnd();
        juce::int64 last = range.getStart();
        for (auto position = range.getStart(); position < range.getEnd();)
        {
            const auto count = static_cast<int>(std::min<juce::int64>(blockFrames, range.getEnd() - position));
            if (!readProcessed(request, reader, readFailed, block, position, count, error))
                return false;
            for (unsigned int channel = 0; channel < reader.numChannels; ++channel)
            {
                for (int frame = 0; frame < count; ++frame)
                {
                    const auto value = block.values[channel][static_cast<std::size_t>(frame)];
                    if (request.kind == Kind::removeDc)
                    {
                        const auto corrected = value - corrections[channel];
                        const auto next = sums[channel] + corrected;
                        corrections[channel] = (next - sums[channel]) - corrected;
                        sums[channel] = next;
                    }
                    else if (std::abs(value) > request.silenceThreshold)
                    {
                        first = std::min(first, position + frame);
                        last = std::max(last, position + frame + 1);
                    }
                }
            }
            position += count;
        }
        if (request.kind == Kind::removeDc)
        {
            unchanged = true;
            for (unsigned int channel = 0; channel < reader.numChannels; ++channel)
            {
                const auto offset = sums[channel] / static_cast<double>(range.getLength());
                if (!std::isfinite(offset))
                {
                    error = "The DC offset could not be measured safely.";
                    return false;
                }
                request.proposed.dcOffsets[channel] = offset;
                unchanged = unchanged && offset == 0.0;
            }
            if (unchanged)
                message = "The selected audio has no DC offset; audio is unchanged.";
        }
        else if (first >= last)
        {
            unchanged = true;
            message = "No audio exceeds the silence threshold; the sample is unchanged.";
        }
        else
        {
            request.proposed.frames = {
                std::max<juce::int64>(0, first - request.paddingFrames),
                last + std::min(request.paddingFrames, range.getEnd() - last)
            };
            unchanged = request.proposed.frames == range;
            if (unchanged)
                message = "No leading or trailing silence can be removed with this padding; audio is unchanged.";
        }
        return !cancelled(request);
    }

    bool writeProcessed(const Request& request, juce::AudioFormatReader& reader,
                        std::atomic<bool>& readFailed, WavOutput& output,
                        juce::Range<juce::int64> frames, juce::String& error)
    {
        ProcessedBlock block(static_cast<int>(reader.numChannels), request.cursor);
        juce::AudioBuffer<float> buffer(static_cast<int>(reader.numChannels), blockFrames);
        const auto pcmExport = request.kind == Kind::exportFile && !request.base.floatingPoint;

        for (auto position = frames.getStart(); position < frames.getEnd();)
        {
            const auto count = static_cast<int>(
                std::min<juce::int64>(blockFrames, frames.getEnd() - position));

            if (!readProcessed(request, reader, readFailed, block, position, count, error))
                return false;

            for (unsigned int channel = 0; channel < reader.numChannels; ++channel)
            {
                for (int frame = 0; frame < count; ++frame)
                {
                    const auto index = static_cast<std::size_t>(frame);
                    const auto value = block.values[channel][index];

                    if (pcmExport)
                    {
                        // Preserve exact PCM bits for permutations and unity fade
                        // endpoints. Only changed scalar samples are quantised.
                        if (block.changeMasks[index] != 0
                            && value != static_cast<double>(block.integral[channel][index]) / 2147483648.0)
                        {
                            const auto bits = request.base.bitDepth;
                            const auto scale = std::int64_t { 1 } << (bits - 1);
                            const auto quantised = std::clamp<std::int64_t>(
                                std::llround(value * scale), -scale, scale - 1);
                            const auto aligned = static_cast<std::uint32_t>(quantised) << (32 - bits);
                            block.integral[channel][index] = std::bit_cast<std::int32_t>(aligned);
                        }
                    }
                    else
                    {
                        buffer.setSample(static_cast<int>(channel), frame, static_cast<float>(value));
                    }
                }
            }

            if (cancelled(request)
                || !(pcmExport ? output.writePcm(block.integral, count, error)
                               : output.writeAudio(buffer, count, error)))
                return false;

            position += count;
        }

        return !cancelled(request) && output.finish(error);
    }

    void process(const Request& incoming)
    {
        auto request = incoming;
        juce::String error;
        std::atomic<bool> readFailed { false };
        const auto collision = request.kind == Kind::exportFile && request.destination.exists();

        if (collision)
            error = "The destination already exists. Choose a new WAV filename; originals are never replaced.";

        auto captured = collision ? std::optional<SourceRevision>()
            : request.kind == Kind::load ? readRevision(request.base.source, error)
                                         : std::optional(request.sourceRevision);
        auto reader = captured ? openSource(request, readFailed, error) : nullptr;
        auto result = request.base;
        std::shared_ptr<const juce::File> workingLease;
        const auto generatedCreated = std::make_shared<std::atomic<bool>>(false);
        GeneratedFile temporary;
        temporary.created = generatedCreated;
        bool succeeded = reader != nullptr && !cancelled(request);
        if (succeeded)
        {
            result.totalFrames = reader->lengthInSamples;
            for (std::size_t index = 0; index < request.cursor; ++index)
                if (request.history[index].crop)
                    result.totalFrames = request.history[index].frames.getLength();
        }
        bool unchanged = false;
        juce::String successMessage = request.kind == Kind::exportFile
            ? "Exported WAV: " + request.destination.getFullPathName()
            : request.kind == Kind::load ? juce::String() : "Edit session ready.";

        if (succeeded && (request.kind == Kind::normalise || request.kind == Kind::removeDc))
        {
            // Reject an impossible working output before scanning a long source.
            const auto bytes = WavOutput::sizeFor(result.totalFrames, result.channels, 32, true, error);
            succeeded = bytes.has_value();

            if (succeeded && *bytes > maximumWorkingBytes)
            {
                error = "Edited audition exceeds the 512 MiB working WAV limit. Original WAV export is still available.";
                succeeded = false;
            }
        }

        if (succeeded && request.kind == Kind::normalise)
        {
            double peak = 0.0;

            if (succeeded)
                succeeded = measurePeak(request, *reader, readFailed, peak, error);

            if (succeeded)
            {
                unchanged = peak == 0.0;

                if (unchanged)
                {
                    successMessage = "Silent audio is unchanged by peak normalisation.";
                }
                else
                {
                    request.proposed.gain = request.targetPeak / peak;
                    unchanged = std::abs(request.proposed.gain - 1.0) < 1.0e-12;

                    if (unchanged)
                        successMessage = "The edited peak is already at the target; audio is unchanged.";
                }

                if (!unchanged && (!std::isfinite(request.proposed.gain) || request.proposed.gain <= 0.0))
                {
                    error = "The peak normalisation gain could not be resolved safely.";
                    succeeded = false;
                }
            }
        }

        if (succeeded && (request.kind == Kind::removeDc || request.kind == Kind::trimSilence))
            succeeded = analyseCleaning(request, *reader, readFailed, unchanged, successMessage, error);

        if (succeeded && !unchanged && (request.kind == Kind::normalise
            || request.kind == Kind::removeDc || request.kind == Kind::trimSilence))
        {
            if (request.cursor >= maximumOperations)
            {
                error = "The edit session has reached its 32-operation limit. Export or discard before starting a new session.";
                succeeded = false;
            }
            else
            {
                request.history.resize(request.cursor);
                request.history.push_back(request.proposed);
                request.cursor = request.history.size();
                if (request.kind == Kind::trimSilence)
                    result.totalFrames = request.proposed.frames.getLength();
            }
        }

        if (succeeded && request.kind == Kind::load)
        {
            result.totalFrames = reader->lengthInSamples;
            result.sampleRate = reader->sampleRate;
            result.channels = reader->numChannels;
            result.bitDepth = reader->bitsPerSample;
            result.floatingPoint = reader->usesFloatingPointData;
            result.auditionFile = result.source;
            result.auditionLease = request.sourceLease;
        }
        else if (succeeded && request.kind == Kind::render && request.cursor == 0)
        {
            result.auditionFile = result.source;
            result.auditionLease = request.sourceLease;
        }
        else if (succeeded && !unchanged)
        {
            const auto exporting = request.kind == Kind::exportFile;
            const auto frames = exporting ? request.exportFrames
                                          : juce::Range<juce::int64>(0, result.totalFrames);
            const auto bits = exporting ? result.bitDepth : 32u;
            const auto floating = exporting ? result.floatingPoint : true;
            const auto bytes = WavOutput::sizeFor(frames.getLength(), result.channels, bits, floating, error);
            succeeded = bytes.has_value();

            if (succeeded && exporting)
            {
                temporary.file = request.destination.getSiblingFile(
                    ".wavecrate-export-" + juce::Uuid().toString() + ".wav");
            }
            else if (succeeded)
            {
                workingLease = reserveWorkingFile(workingFiles, *bytes, generatedCreated, error);
                succeeded = workingLease != nullptr;

                if (succeeded)
                    temporary.file = *workingLease;
            }

            if (succeeded)
            {
                WavOutput output;
                temporary.owned = exporting;
                succeeded = output.open(temporary.file, result, frames.getLength(), bits, floating,
                                        *generatedCreated, error);

                if (succeeded)
                    succeeded = writeProcessed(request, *reader, readFailed, output, frames, error);
            }

            if (succeeded && !exporting)
            {
                result.auditionFile = *workingLease;
                result.auditionLease = workingLease;
            }
        }

        reader.reset();
        if (succeeded && !cancelled(request))
            succeeded = sameRevision(request.base.source, *captured, error);

        // Cancellation and no-overwrite publication share this lock. If cancel
        // wins, no destination appears; if commit wins, cancel reports no cancellation.
        {
            const std::lock_guard lock(mutex);

            if (cancelled(request))
                return;

            if (succeeded && request.kind == Kind::exportFile)
            {
                if (!MoveFileExW(temporary.file.getFullPathName().toWideCharPointer(),
                                 request.destination.getFullPathName().toWideCharPointer(), 0))
                {
                    succeeded = false;
                    error = "Cannot commit the WAV export. The destination may already exist or the folder is unavailable.";
                }
                else
                {
                    temporary.owned = false;
                    result.lastExport = request.destination;
                }
            }

            if (!succeeded)
            {
                fail(error.isNotEmpty() ? error : "The edit operation failed. Previous audition and history are unchanged.");
                return;
            }

            snapshot = std::move(result);
            snapshot.state = State::ready;
            revision = captured;
            if (request.kind == Kind::load)
                originalFrames = snapshot.totalFrames;
            sourceLease = request.sourceLease;
            history = std::move(request.history);
            cursor = request.cursor;
            savedRevision = request.savedRevision;

            if (request.kind == Kind::exportFile)
            {
                if (request.wholeExport)
                    savedRevision = currentRevision(history, cursor);
            }

            snapshot.message = std::move(successMessage);
            flags();
        }

        triggerAsyncUpdate();
    }

    void run()
    {
        for (;;)
        {
            Request request;

            {
                std::unique_lock lock(mutex);
                changed.wait(lock, [this] { return shuttingDown || pending.has_value(); });

                if (shuttingDown)
                    return;

                request = std::move(*pending);
                pending.reset();
            }

            try
            {
                process(request);
            }
            catch (const std::exception&)
            {
                const std::lock_guard lock(mutex);

                if (!cancelled(request))
                    fail("The edit operation could not complete safely. Previous audition and history are unchanged.");
            }
        }
    }

    void handleAsyncUpdate() override
    {
        const auto callback = owner.onStateChanged;

        if (callback)
            callback();
    }

    EditSession& owner;
    mutable std::mutex mutex;
    std::condition_variable changed;
    std::atomic<std::uint64_t> generation { 0 };
    Snapshot snapshot;
    std::shared_ptr<const juce::File> sourceLease;
    std::optional<SourceRevision> revision;
    juce::int64 originalFrames = 0;
    std::vector<Operation> history;
    std::size_t cursor = 0;
    std::uint64_t savedRevision = 0;
    std::uint64_t nextRevision = 0;
    std::optional<Request> pending;
    std::shared_ptr<WorkingFiles> workingFiles = std::make_shared<WorkingFiles>();
    bool workerAvailable = true;
    bool shuttingDown = false;
    std::thread worker;
};

EditSession::EditSession() : impl(std::make_unique<Impl>(*this)) {}
EditSession::~EditSession() = default;
void EditSession::loadFile(const juce::File& file, std::shared_ptr<const juce::File> lease)
{
    impl->loadFile(file, std::move(lease));
}
void EditSession::applyGain(juce::Range<juce::int64> frames, double decibels)
{
    impl->applyGain(frames, decibels);
}
void EditSession::normalisePeak(juce::Range<juce::int64> frames, double targetDecibels)
{
    impl->normalisePeak(frames, targetDecibels);
}
void EditSession::applyReverse(juce::Range<juce::int64> frames)
{
    impl->applyReverse(frames);
}
void EditSession::applyFade(juce::Range<juce::int64> frames, FadeDirection direction, FadeShape shape)
{
    impl->applyFade(frames, direction, shape);
}
void EditSession::cropToSelection(juce::Range<juce::int64> frames)
{
    impl->cropToSelection(frames);
}
void EditSession::trimSilence(double thresholdDecibels, double paddingMilliseconds)
{
    impl->trimSilence(thresholdDecibels, paddingMilliseconds);
}
void EditSession::removeDcOffset(juce::Range<juce::int64> frames) { impl->removeDcOffset(frames); }
void EditSession::invertPolarity(juce::Range<juce::int64> frames) { impl->invertPolarity(frames); }
void EditSession::undo() { impl->moveHistory(-1); }
void EditSession::redo() { impl->moveHistory(1); }
void EditSession::discard() { impl->discard(); }
void EditSession::exportTo(const juce::File& destination, juce::Range<juce::int64> frames)
{
    impl->exportTo(destination, frames);
}
void EditSession::cancel() { impl->cancel(); }
EditSession::Snapshot EditSession::getSnapshot() const { return impl->getSnapshot(); }
}
