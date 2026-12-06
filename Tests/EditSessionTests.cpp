#include "AudioPreview.h"
#include "EditSession.h"
#include "ValidatedWavReader.h"
#include "WaveformData.h"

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
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <vector>

namespace wavecrate
{
namespace
{
constexpr double doubleGainDb = 6.020599913279624;

class EditTestFiles final
{
public:
    EditTestFiles()
        : directory(juce::File::getCurrentWorkingDirectory().getChildFile("out")
                        .getChildFile("edit-tests-" + juce::Uuid().toString()))
    {
        created = directory.createDirectory().wasOk();
    }

    ~EditTestFiles()
    {
        directory.deleteRecursively();
    }

    juce::File file(const juce::String& name) const { return directory.getChildFile(name); }

    int exportTemporaryCount() const
    {
        return directory.findChildFiles(juce::File::findFiles, false, ".wavecrate-export-*.wav").size();
    }

    bool write(const juce::File& destination, int channels, int frames, unsigned int bits,
               bool floating, const std::function<float(int, int)>& sample, int rate = 48000) const
    {
        auto stream = destination.createOutputStream();

        if (stream == nullptr || !stream->setPosition(0) || stream->truncate().failed())
            return false;

        const auto frameBytes = channels * static_cast<int>(bits / 8);
        const auto dataBytes = frames * frameBytes;
        const auto padding = dataBytes & 1;

        if (!stream->write("RIFF", 4) || !stream->writeInt(36 + dataBytes + padding)
            || !stream->write("WAVEfmt ", 8) || !stream->writeInt(16)
            || !stream->writeShort(static_cast<short>(floating ? 3 : 1))
            || !stream->writeShort(static_cast<short>(channels))
            || !stream->writeInt(rate) || !stream->writeInt(rate * frameBytes)
            || !stream->writeShort(static_cast<short>(frameBytes))
            || !stream->writeShort(static_cast<short>(bits))
            || !stream->write("data", 4) || !stream->writeInt(dataBytes))
            return false;

        std::vector<std::uint8_t> block(static_cast<std::size_t>(4096 * frameBytes));

        for (int start = 0; start < frames; start += 4096)
        {
            const auto count = std::min(4096, frames - start);
            std::size_t position = 0;

            for (int frame = 0; frame < count; ++frame)
            {
                for (int channel = 0; channel < channels; ++channel)
                {
                    const auto value = sample(channel, start + frame);
                    std::uint32_t encoded = 0;

                    if (floating)
                    {
                        encoded = std::bit_cast<std::uint32_t>(value);
                    }
                    else
                    {
                        const auto scale = std::int64_t { 1 } << (bits - 1);
                        const auto integer = std::clamp<std::int64_t>(
                            std::llround(static_cast<double>(value) * scale), -scale, scale - 1);
                        encoded = static_cast<std::uint32_t>(bits == 8 ? integer + 128 : integer);
                    }

                    for (unsigned int byte = 0; byte < bits / 8; ++byte)
                        block[position++] = static_cast<std::uint8_t>(encoded >> (8 * byte));
                }
            }

            if (!stream->write(block.data(), position))
                return false;
        }

        if (padding != 0 && !stream->writeByte(0))
            return false;

        stream->flush();
        return stream->getStatus().wasOk();
    }

    bool created = false;

private:
    juce::File directory;
};

class DeleteBlockedEditFile final
{
public:
    explicit DeleteBlockedEditFile(const juce::File& file)
        : handle(CreateFileW(file.getFullPathName().toWideCharPointer(), GENERIC_READ,
                             FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                             FILE_ATTRIBUTE_NORMAL, nullptr))
    {
    }

    ~DeleteBlockedEditFile() { close(); }

    void close()
    {
        if (handle != INVALID_HANDLE_VALUE)
        {
            CloseHandle(handle);
            handle = INVALID_HANDLE_VALUE;
        }
    }

    HANDLE handle = INVALID_HANDLE_VALUE;
};

bool waitForEdit(const std::function<bool()>& predicate)
{
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 10000.0;

    while (!predicate() && juce::Time::getMillisecondCounterHiRes() < deadline)
    {
        if (!juce::MessageManager::getInstance()->runDispatchLoopUntil(5))
            break;
    }

    return predicate();
}

class EditSessionTests final : public juce::UnitTest
{
public:
    EditSessionTests() : UnitTest("Sample edit session", "WaveCrate") {}

    void runTest() override
    {
        EditTestFiles files;
        beginTest("Selected stereo gain, audition and exports preserve frame boundaries and original bytes");
        expect(files.created, "Could not create edit fixtures under out");

        if (!files.created)
            return;

        const auto stereo = files.file("stereo.wav");
        const auto stereoValue = [](int channel, int frame)
        {
            if (frame == 0)
                return channel == 0 ? 1.25f : -1.25f;

            return channel == 0 ? (frame % 3 == 0 ? 0.75f : 0.125f)
                                : (frame % 3 == 0 ? -0.625f : -0.25f);
        };
        const auto wroteStereo = files.write(stereo, 2, 9003, 32, true, stereoValue, 44100);
        expect(wroteStereo);

        if (!wroteStereo)
            return;

        juce::MemoryBlock originalStereo;
        expect(stereo.loadFileAsData(originalStereo));
        {
            EditSession session;
            int notifications = 0;
            bool messageThreadOnly = true;
            session.onStateChanged = [&]
            {
                ++notifications;
                messageThreadOnly = messageThreadOnly
                    && juce::MessageManager::getInstance()->isThisTheMessageThread();
            };
            if (!load(session, stereo))
                return;

            session.applyGain({ 4090, 8201 }, doubleGainDb);
            if (!ready(session))
                return;

            const auto selectedValue = [&](int channel, int frame)
            {
                const auto value = stereoValue(channel, frame);
                return frame >= 4090 && frame < 8201 ? std::clamp(value * 2.0f, -1.0f, 1.0f) : value;
            };
            auto snapshot = session.getSnapshot();
            expect(snapshot.hasEdits && snapshot.needsExport && snapshot.canUndo && !snapshot.canRedo);
            expect(snapshot.auditionLease != nullptr && snapshot.auditionFile != stereo);
            audio(snapshot.auditionFile, 2, 9003, 32, true, selectedValue, 44100);

            const auto region = files.file("selected.wav");
            session.exportTo(region, { 4088, 8204 });
            if (!ready(session))
                return;

            snapshot = session.getSnapshot();
            expect(snapshot.needsExport, "A region export must not save the whole edit revision");
            expect(snapshot.lastExport == region && snapshot.message.contains(region.getFullPathName()));
            audio(region, 2, 4116, 32, true, [&](int channel, int frame)
            {
                return selectedValue(channel, frame + 4088);
            }, 44100);

            session.exportTo(files.file("full-selection.wav"), { 0, 9003 });
            if (!ready(session))
                return;

            expect(session.getSnapshot().needsExport,
                   "An explicit selection export must not save the session, even when it spans every frame");
            const auto whole = files.file("whole.wav");
            session.exportTo(whole);
            if (!ready(session))
                return;

            expect(session.getSnapshot().hasEdits && !session.getSnapshot().needsExport);
            audio(whole, 2, 9003, 32, true, selectedValue, 44100);
            session.exportTo(whole);
            expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
            expect(session.getSnapshot().state == EditSession::State::error
                   && session.getSnapshot().lastExport == whole && !session.getSnapshot().needsExport,
                   "A failed export must retain the last successful export and saved revision");
            session.undo();
            if (!ready(session))
                return;

            snapshot = session.getSnapshot();
            expect(snapshot.auditionFile == stereo && !snapshot.hasEdits && !snapshot.needsExport,
                   "Undo to the original leaves no user edits to export or lose");
            session.redo();
            if (!ready(session))
                return;

            expect(!session.getSnapshot().needsExport, "Redo to the saved revision is clean");
            expect(waitForEdit([&] { return notifications > 0; }));
            expect(messageThreadOnly, "Edit notifications must run only on the message thread");
        }
        unchanged(stereo, originalStereo);

        beginTest("Crop retains selected stereo frames across blocks, with undo, redo and shortened audition");
        {
            EditSession session;
            if (!load(session, stereo))
                return;
            session.cropToSelection({ 4088, 8204 });
            if (!ready(session))
                return;
            const auto cropped = session.getSnapshot();
            expectEquals(cropped.totalFrames, static_cast<juce::int64>(4116));
            expect(cropped.hasEdits && cropped.canUndo && !cropped.canRedo && cropped.needsExport);
            audio(cropped.auditionFile, 2, 4116, 32, true, [&](int channel, int frame)
            {
                return stereoValue(channel, frame + 4088);
            }, 44100);
            const auto exported = files.file("crop-stereo.wav");
            session.exportTo(exported);
            if (!ready(session))
                return;
            audio(exported, 2, 4116, 32, true, [&](int channel, int frame)
            {
                return stereoValue(channel, frame + 4088);
            }, 44100);
            expect(!session.getSnapshot().needsExport);

            AudioPreview preview;
            WaveformData waveform;
            preview.setLoopEnabled(true);
            preview.loadFile(cropped.auditionFile, cropped.auditionLease);
            waveform.loadFile(cropped.auditionFile, cropped.auditionLease);
            expect(waitForEdit([&]
            {
                return preview.getSnapshot().state != AudioPreview::State::loading
                    && waveform.getSnapshot().state != WaveformData::State::loading;
            }));
            expect(preview.getSnapshot().state == AudioPreview::State::ready);
            expectEquals(preview.getSnapshot().totalFrames, static_cast<juce::int64>(4116));
            expectWithinAbsoluteError(preview.getSnapshot().durationSeconds, 4116.0 / 44100.0, 0.0000001);
            expectEquals(preview.getSnapshot().positionSeconds, 0.0);
            expect(preview.getSnapshot().loopEnabled);
            expect(waveform.getSnapshot().summary != nullptr);
            if (waveform.getSnapshot().summary)
                expectEquals(waveform.getSnapshot().summary->totalFrames, static_cast<juce::int64>(4116));

            session.undo();
            if (!ready(session))
                return;
            expectEquals(session.getSnapshot().totalFrames, static_cast<juce::int64>(9003));
            expect(session.getSnapshot().auditionFile == stereo && session.getSnapshot().canRedo);
            session.cropToSelection({ 0, 9003 });
            expect(session.getSnapshot().canRedo && !session.getSnapshot().hasEdits,
                   "Cropping the whole sample must retain redo history");
            session.redo();
            if (!ready(session))
                return;
            expectEquals(session.getSnapshot().totalFrames, static_cast<juce::int64>(4116));
            expect(!session.getSnapshot().needsExport, "Redo must retain the previously exported crop revision");
            session.discard();
            if (!ready(session))
                return;
            expectEquals(session.getSnapshot().totalFrames, static_cast<juce::int64>(9003));
            expect(!session.getSnapshot().hasEdits && !session.getSnapshot().canRedo);
            unchanged(stereo, originalStereo);
        }

        beginTest("Crop supports a single retained PCM frame and preserves the source format");
        {
            const auto source = files.file("crop-pcm8-source.wav");
            expect(files.write(source, 1, 9, 8, false, [](int, int frame) { return static_cast<float>(frame) / 16.0f; }));
            EditSession session;
            if (!load(session, source))
                return;
            session.cropToSelection({ 8, 9 });
            if (!ready(session))
                return;
            expectEquals(session.getSnapshot().totalFrames, static_cast<juce::int64>(1));
            expectEquals(session.getSnapshot().bitDepth, 8u);
            const auto destination = files.file("crop-pcm8-one-frame.wav");
            session.exportTo(destination);
            if (!ready(session))
                return;
            audio(destination, 1, 1, 8, false, [](int, int) { return 0.5f; });
        }

        beginTest("Nested crops use edited coordinates when mixed with gain, reverse, fades and normalisation");
        {
            const auto source = files.file("crop-mixed-source.wav");
            expect(files.write(source, 1, 24, 32, true, [](int, int frame)
            {
                return static_cast<float>(frame + 1) / 32.0f;
            }));
            std::vector<float> expected(24);
            for (int frame = 0; frame < 24; ++frame)
                expected[static_cast<std::size_t>(frame)] = static_cast<float>(frame + 1) / 32.0f;
            EditSession session;
            if (!load(session, source))
                return;
            session.applyGain({ 4, 20 }, -doubleGainDb);
            if (!ready(session))
                return;
            for (std::size_t frame = 4; frame < 20; ++frame)
                expected[frame] *= 0.5f;
            session.applyReverse({ 2, 22 });
            if (!ready(session))
                return;
            std::reverse(expected.begin() + 2, expected.begin() + 22);
            session.cropToSelection({ 3, 19 });
            if (!ready(session))
                return;
            expected = std::vector<float>(expected.begin() + 3, expected.begin() + 19);
            session.applyFade({ 1, 15 }, EditSession::FadeDirection::out, EditSession::FadeShape::equalPower);
            if (!ready(session))
                return;
            for (std::size_t frame = 1; frame < 15; ++frame)
                expected[frame] *= static_cast<float>(std::sin(juce::MathConstants<double>::halfPi
                    * (1.0 - static_cast<double>(frame - 1) / 13.0)));
            session.cropToSelection({ 2, 14 });
            if (!ready(session))
                return;
            expected = std::vector<float>(expected.begin() + 2, expected.begin() + 14);
            const auto beforeNormalise = expected;
            session.normalisePeak({ 2, 10 }, -doubleGainDb);
            if (!ready(session))
                return;
            const auto peak = *std::max_element(expected.begin() + 2, expected.begin() + 10);
            for (std::size_t frame = 2; frame < 10; ++frame)
                expected[frame] *= 0.5f / peak;
            session.applyReverse({});
            if (!ready(session))
                return;
            std::reverse(expected.begin(), expected.end());
            expectEquals(session.getSnapshot().totalFrames, static_cast<juce::int64>(12));
            audio(session.getSnapshot().auditionFile, 1, 12, 32, true,
                  [&](int, int frame) { return expected[static_cast<std::size_t>(frame)]; });
            const auto destination = files.file("crop-mixed-selection.wav");
            session.exportTo(destination, { 1, 11 });
            if (!ready(session))
                return;
            audio(destination, 1, 10, 32, true,
                  [&](int, int frame) { return expected[static_cast<std::size_t>(frame + 1)]; });
            session.undo();
            if (!ready(session))
                return;
            session.undo();
            if (!ready(session))
                return;
            audio(session.getSnapshot().auditionFile, 1, 12, 32, true,
                  [&](int, int frame) { return beforeNormalise[static_cast<std::size_t>(frame)]; });
        }

        beginTest("DC removal measures each edited channel and composes with reverse, crop and selected polarity");
        {
            const auto source = files.file("dc-stereo.wav");
            const auto value = [](int channel, int frame)
            {
                const auto sign = frame % 2 == 0 ? 1.0f : -1.0f;
                return channel == 0 ? 0.25f + sign * 0.125f : -0.375f + sign * 0.25f;
            };
            expect(files.write(source, 2, 8204, 32, true, value));
            EditSession session;
            if (!load(session, source))
                return;
            session.applyReverse({ 4000, 8204 });
            if (!ready(session))
                return;
            session.removeDcOffset({ 4088, 8200 });
            if (!ready(session))
                return;
            const auto cleaned = [&](int channel, int frame)
            {
                const auto mapped = frame >= 4000 ? 12203 - frame : frame;
                const auto bias = channel == 0 ? 0.25f : -0.375f;
                return value(channel, mapped) - (frame >= 4088 && frame < 8200 ? bias : 0.0f);
            };
            audio(session.getSnapshot().auditionFile, 2, 8204, 32, true, cleaned);
            session.cropToSelection({ 4000, 8204 });
            if (!ready(session))
                return;
            session.invertPolarity({ 1, 4203 });
            if (!ready(session))
                return;
            const auto destination = files.file("dc-crop-polarity.wav");
            session.exportTo(destination);
            if (!ready(session))
                return;
            audio(destination, 2, 4204, 32, true, [&](int channel, int frame)
            {
                return cleaned(channel, frame + 4000) * (frame >= 1 && frame < 4203 ? -1.0f : 1.0f);
            });
            session.undo();
            if (!ready(session))
                return;
            session.undo();
            if (!ready(session))
                return;
            audio(session.getSnapshot().auditionFile, 2, 8204, 32, true, cleaned);
        }

        beginTest("Silence trim retains both channels, padding and exact bounds across blocks");
        {
            const auto source = files.file("trim-stereo.wav");
            const auto value = [](int channel, int frame)
            {
                if (channel == 0 && frame >= 4091 && frame < 4103)
                    return 0.5f;
                if (channel == 1 && frame >= 8194 && frame < 8196)
                    return -0.25f;
                return 0.0005f;
            };
            expect(files.write(source, 2, 9004, 32, true, value));
            juce::MemoryBlock original;
            expect(source.loadFileAsData(original));
            EditSession session;
            if (!load(session, source))
                return;
            session.trimSilence(-60.0, 1.0);
            if (!ready(session))
                return;
            const auto trimmed = session.getSnapshot();
            expectEquals(trimmed.totalFrames, static_cast<juce::int64>(4201));
            audio(trimmed.auditionFile, 2, 4201, 32, true,
                  [&](int channel, int frame) { return value(channel, frame + 4043); });
            const auto destination = files.file("trim-padded.wav");
            session.exportTo(destination);
            if (!ready(session))
                return;
            audio(destination, 2, 4201, 32, true,
                  [&](int channel, int frame) { return value(channel, frame + 4043); });
            session.trimSilence(-60.0, 1.0);
            if (!ready(session))
                return;
            expect(session.getSnapshot().auditionFile == trimmed.auditionFile && !session.getSnapshot().needsExport,
                   "A repeat trim with the same padding must be a no-op");
            session.undo();
            if (!ready(session))
                return;
            session.trimSilence(0.0, 0.0);
            if (!ready(session))
                return;
            expect(session.getSnapshot().canRedo && session.getSnapshot().auditionFile == source,
                   "No audio above the threshold must preserve the whole sample and redo");
            session.trimSilence(-60.0, 0.0);
            if (!ready(session))
                return;
            expectEquals(session.getSnapshot().totalFrames, static_cast<juce::int64>(4105));
            expect(!session.getSnapshot().canRedo && session.getSnapshot().needsExport);
            audio(session.getSnapshot().auditionFile, 2, 4105, 32, true,
                  [&](int channel, int frame) { return value(channel, frame + 4091); });
            unchanged(source, original);
        }

        beginTest("Cleaning no-ops preserve history and trim analyses use current edited audio");
        {
            const auto source = files.file("cleaning-biased.wav");
            const auto value = [](int, int frame)
            {
                return 0.25f + (frame >= 8 && frame < 16 ? (frame % 2 == 0 ? 0.125f : -0.125f) : 0.0f);
            };
            expect(files.write(source, 1, 24, 32, true, value));
            EditSession session;
            if (!load(session, source))
                return;
            session.removeDcOffset();
            if (!ready(session))
                return;
            session.invertPolarity();
            if (!ready(session))
                return;
            session.trimSilence(-60.0, 0.0);
            if (!ready(session))
                return;
            expectEquals(session.getSnapshot().totalFrames, static_cast<juce::int64>(8));
            const auto destination = files.file("cleaned-trim.wav");
            session.exportTo(destination);
            if (!ready(session))
                return;
            audio(destination, 1, 8, 32, true, [&](int channel, int frame) { return -(value(channel, frame + 8) - 0.25f); });
            session.undo();
            if (!ready(session))
                return;
            session.removeDcOffset();
            if (!ready(session))
                return;
            expect(session.getSnapshot().canRedo, "Zero DC must not discard the trim redo branch");
            const auto silent = files.file("cleaning-silent.wav");
            expect(files.write(silent, 1, 16, 16, false, [](int, int) { return 0.0f; }));
            if (!load(session, silent))
                return;
            session.trimSilence(-60.0, 0.0);
            if (!ready(session))
                return;
            session.removeDcOffset();
            if (!ready(session))
                return;
            expect(session.getSnapshot().auditionFile == silent && !session.getSnapshot().hasEdits
                   && session.getSnapshot().totalFrames == 16 && session.getSnapshot().message.isNotEmpty());
            const auto overScale = files.file("polarity-float-headroom.wav");
            expect(files.write(overScale, 1, 2, 32, true, [](int, int frame) { return frame == 0 ? 1.25f : -1.5f; }));
            if (!load(session, overScale))
                return;
            session.invertPolarity();
            if (!ready(session))
                return;
            audio(session.getSnapshot().auditionFile, 1, 2, 32, true,
                  [](int, int frame) { return frame == 0 ? -1.25f : 1.5f; });
        }

        beginTest("Each operation clips before the next, saved revisions survive undo and branches do not alias");
        const auto mono = files.file("mono.wav");
        const auto monoValue = [](int, int frame) { return frame % 2 == 0 ? 0.75f : -0.75f; };
        expect(files.write(mono, 1, 17, 32, true, monoValue));
        {
            EditSession session;
            if (!load(session, mono))
                return;

            session.applyGain({}, 0.0);
            expect(!session.getSnapshot().canUndo && session.getSnapshot().auditionFile == mono);
            session.applyGain({ 4, 4 }, doubleGainDb);
            if (!ready(session))
                return;

            audio(session.getSnapshot().auditionFile, 1, 17, 32, true,
                  [](int, int frame) { return frame % 2 == 0 ? 1.0f : -1.0f; });
            session.applyGain({}, -doubleGainDb);
            if (!ready(session))
                return;

            const auto clippedThenReduced = [](int, int frame) { return frame % 2 == 0 ? 0.5f : -0.5f; };
            audio(session.getSnapshot().auditionFile, 1, 17, 32, true, clippedThenReduced);
            const auto saved = files.file("saved-revision.wav");
            session.exportTo(saved);
            if (!ready(session))
                return;

            session.undo();
            if (!ready(session))
                return;

            expect(session.getSnapshot().canRedo && session.getSnapshot().needsExport);
            session.redo();
            if (!ready(session))
                return;

            expect(!session.getSnapshot().needsExport);
            session.undo();
            if (!ready(session))
                return;

            session.applyGain({}, -doubleGainDb);
            if (!ready(session))
                return;

            expect(!session.getSnapshot().canRedo && session.getSnapshot().needsExport,
                   "A new branch must have a distinct revision even when its audio is identical");
            audio(session.getSnapshot().auditionFile, 1, 17, 32, true, clippedThenReduced);
            session.discard();
            if (!ready(session))
                return;

            auto snapshot = session.getSnapshot();
            expect(snapshot.auditionFile == mono && !snapshot.hasEdits && !snapshot.needsExport
                   && !snapshot.canUndo && !snapshot.canRedo);
            expect(snapshot.lastExport == saved, "Discard must not invent or erase an export success");

            for (int index = 0; index < 32; ++index)
            {
                session.applyGain({}, -0.1);
                if (!ready(session))
                    return;
            }

            snapshot = session.getSnapshot();
            session.applyGain({}, -0.1);
            expect(session.getSnapshot().state == EditSession::State::error
                   && session.getSnapshot().message.contains("32"));
            expect(session.getSnapshot().auditionFile == snapshot.auditionFile,
                   "The history limit must preserve the committed audition");
            session.invertPolarity();
            expect(session.getSnapshot().state == EditSession::State::error
                   && session.getSnapshot().message.contains("32"));
            session.removeDcOffset();
            expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
            expect(session.getSnapshot().message.contains("32"));
            session.removeDcOffset({ 0, 16 });
            if (!ready(session))
                return;
            expect(session.getSnapshot().auditionFile == snapshot.auditionFile,
                   "Zero DC must stay a no-op at the history limit");
            session.trimSilence(-60.0, 0.0);
            if (!ready(session))
                return;
            expect(session.getSnapshot().auditionFile == snapshot.auditionFile,
                   "A no-op trim must succeed at the history limit");
            session.cropToSelection({ 1, 16 });
            expect(session.getSnapshot().state == EditSession::State::error
                   && session.getSnapshot().message.contains("32")
                   && session.getSnapshot().auditionFile == snapshot.auditionFile);
            session.cropToSelection({ 0, 17 });
            expect(session.getSnapshot().state == EditSession::State::ready
                   && session.getSnapshot().auditionFile == snapshot.auditionFile
                   && session.getSnapshot().message.contains("whole sample"),
                   "A whole-sample crop must be a no-op even at the history limit");
            session.applyReverse({});
            expect(session.getSnapshot().state == EditSession::State::error
                   && session.getSnapshot().message.contains("32")
                   && session.getSnapshot().auditionFile == snapshot.auditionFile);
            session.normalisePeak({}, 0.0);
            expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
            expect(session.getSnapshot().message.contains("32")
                   && session.getSnapshot().auditionFile == snapshot.auditionFile,
                   "All edit kinds must share the 32-operation history limit");
            session.applyFade({ 4, 5 }, EditSession::FadeDirection::in, EditSession::FadeShape::linear);
            expect(session.getSnapshot().state == EditSession::State::ready
                   && session.getSnapshot().auditionFile == snapshot.auditionFile
                   && session.getSnapshot().canUndo && !session.getSnapshot().canRedo
                   && session.getSnapshot().message.contains("one-frame"),
                   "A one-frame fade must be a visible no-op even at the history limit");
            session.applyFade({}, EditSession::FadeDirection::out, EditSession::FadeShape::equalPower);
            expect(session.getSnapshot().state == EditSession::State::error
                   && session.getSnapshot().message.contains("32")
                   && session.getSnapshot().auditionFile == snapshot.auditionFile);
        }

        beginTest("Whole and selected reverse preserve odd-length stereo frames across read blocks");
        const auto reversible = files.file("reverse-stereo.wav");
        const auto reverseValue = [](int channel, int frame)
        {
            return channel == 0 ? static_cast<float>(frame + 1) / 32768.0f
                                : -static_cast<float>(frame + 10001) / 65536.0f;
        };
        expect(files.write(reversible, 2, 9003, 32, true, reverseValue, 44100));
        juce::MemoryBlock originalReverse;
        expect(reversible.loadFileAsData(originalReverse));
        {
            EditSession session;
            if (!load(session, reversible))
                return;

            session.applyReverse({});
            if (!ready(session))
                return;

            audio(session.getSnapshot().auditionFile, 2, 9003, 32, true, [&](int channel, int frame)
            {
                return reverseValue(channel, 9002 - frame);
            }, 44100);
            const auto saved = files.file("reverse-saved.wav");
            session.exportTo(saved);
            if (!ready(session))
                return;

            expect(!session.getSnapshot().needsExport);
            session.undo();
            if (!ready(session))
                return;

            const auto beforeNoOp = session.getSnapshot();
            session.applyReverse({ 4300, 4301 });
            if (!ready(session))
                return;

            expect(session.getSnapshot().canRedo && !session.getSnapshot().canUndo
                   && session.getSnapshot().auditionFile == beforeNoOp.auditionFile
                   && session.getSnapshot().message.contains("one-frame"),
                   "One-frame reverse must be a visible no-op that retains redo");
            session.redo();
            if (!ready(session))
                return;

            expect(!session.getSnapshot().needsExport, "Redo to the saved reverse revision must be clean");
            session.undo();
            if (!ready(session))
                return;

            session.applyReverse({ 4090, 8201 });
            if (!ready(session))
                return;

            const auto selectedReverse = [&](int channel, int frame)
            {
                return reverseValue(channel, frame >= 4090 && frame < 8201 ? 12290 - frame : frame);
            };
            expect(!session.getSnapshot().canRedo && session.getSnapshot().needsExport,
                   "A new reverse branch must not inherit the saved revision");
            audio(session.getSnapshot().auditionFile, 2, 9003, 32, true, selectedReverse, 44100);
            const auto selected = files.file("reverse-region.wav");
            session.exportTo(selected, { 4088, 8204 });
            if (!ready(session))
                return;

            expect(session.getSnapshot().needsExport);
            audio(selected, 2, 4116, 32, true, [&](int channel, int frame)
            {
                return selectedReverse(channel, frame + 4088);
            }, 44100);
            session.discard();
            if (!ready(session))
                return;

            expect(!session.getSnapshot().hasEdits && !session.getSnapshot().canRedo
                   && session.getSnapshot().auditionFile == reversible);
            session.applyReverse({ 4, 4 });
            if (!ready(session))
                return;

            audio(session.getSnapshot().auditionFile, 2, 9003, 32, true, [&](int channel, int frame)
            {
                return reverseValue(channel, 9002 - frame);
            }, 44100);
        }
        unchanged(reversible, originalReverse);

        const auto oneFrame = files.file("one-frame.wav");
        expect(files.write(oneFrame, 1, 1, 16, false, [](int, int) { return -0.25f; }));
        {
            EditSession session;
            if (!load(session, oneFrame))
                return;

            session.applyReverse({});
            expect(session.getSnapshot().state == EditSession::State::ready
                   && !session.getSnapshot().hasEdits && session.getSnapshot().auditionFile == oneFrame
                   && session.getSnapshot().message.contains("one-frame"));
            session.applyFade({}, EditSession::FadeDirection::out, EditSession::FadeShape::equalPower);
            expect(session.getSnapshot().state == EditSession::State::ready
                   && !session.getSnapshot().hasEdits && session.getSnapshot().auditionFile == oneFrame
                   && session.getSnapshot().message.contains("one-frame"));
        }

        beginTest("Whole and selected mono/stereo fades keep exact endpoints and linked shapes across read blocks");
        const auto fadeValue = [](int channel, int frame)
        {
            const auto left = frame == 0 || frame == 5 || frame == 8197 || frame == 8202 ? 1.5f : 0.5f;
            return channel == 0 ? left : -left * 0.5f;
        };
        for (const auto configuration : { 0, 1, 2, 3 })
        {
            const auto channels = configuration % 2 + 1;
            const auto selected = configuration >= 2;
            const auto source = files.file("fade-" + juce::String(configuration) + ".wav");
            expect(files.write(source, channels, 8203, 32, true, fadeValue, 44100));
            juce::MemoryBlock original;
            expect(source.loadFileAsData(original));

            for (const auto direction : { EditSession::FadeDirection::in, EditSession::FadeDirection::out })
            {
                for (const auto shape : { EditSession::FadeShape::linear, EditSession::FadeShape::equalPower })
                {
                    EditSession session;
                    if (!load(session, source))
                        return;

                    const auto start = selected ? 5 : 0;
                    const auto end = selected ? 8198 : 8203;
                    session.applyFade(selected ? juce::Range<juce::int64>(start, end)
                                               : juce::Range<juce::int64>(), direction, shape);
                    if (!ready(session))
                        return;

                    const auto snapshot = session.getSnapshot();
                    expect(snapshot.hasEdits && snapshot.canUndo && !snapshot.canRedo && snapshot.needsExport);
                    expectEquals(snapshot.totalFrames, static_cast<juce::int64>(8203));
                    expectEquals(snapshot.sampleRate, 44100.0);
                    expectEquals(static_cast<int>(snapshot.channels), channels);
                    audio(snapshot.auditionFile, channels, 8203, 32, true, [&](int channel, int frame)
                    {
                        const auto originalValue = static_cast<double>(fadeValue(channel, frame));

                        if (frame < start || frame >= end)
                            return static_cast<float>(originalValue);

                        const auto t = static_cast<double>(frame - start) / (end - start - 1);
                        const auto ramp = direction == EditSession::FadeDirection::in ? t : 1.0 - t;
                        const auto gain = shape == EditSession::FadeShape::linear ? ramp
                            : std::sin(juce::MathConstants<double>::halfPi * ramp);
                        return static_cast<float>(std::clamp(originalValue * gain, -1.0, 1.0));
                    }, 44100);
                    const auto muted = direction == EditSession::FadeDirection::in ? start : end - 1;
                    const auto unity = direction == EditSession::FadeDirection::in ? end - 1 : start;
                    expectEquals(measuredPeak(snapshot.auditionFile, { muted, muted + 1 }), 0.0);
                    expectEquals(measuredPeak(snapshot.auditionFile, { unity, unity + 1 }), 1.0);
                    const auto midpoint = (start + end - 1) / 2;
                    const auto midpointValue = shape == EditSession::FadeShape::linear ? 0.25 : std::sqrt(0.125);
                    expectWithinAbsoluteError(
                        measuredPeak(snapshot.auditionFile, { midpoint, midpoint + 1 }), midpointValue, 0.000001);
                }
            }
            unchanged(source, original);
        }

        beginTest("Two-frame fades reach zero and unity; one-frame no-ops preserve redo and saved revisions");
        {
            EditSession session;
            if (!load(session, mono))
                return;

            session.applyFade({ 4, 6 }, EditSession::FadeDirection::in, EditSession::FadeShape::equalPower);
            if (!ready(session))
                return;

            audio(session.getSnapshot().auditionFile, 1, 17, 32, true, [&](int channel, int frame)
            {
                return frame == 4 ? 0.0f : monoValue(channel, frame);
            });
            const auto saved = files.file("two-frame-fade.wav");
            session.exportTo(saved);
            if (!ready(session))
                return;

            session.undo();
            if (!ready(session))
                return;

            const auto before = session.getSnapshot();
            session.applyFade({ 4, 5 }, EditSession::FadeDirection::in, EditSession::FadeShape::linear);
            const auto unchangedFade = session.getSnapshot();
            expect(unchangedFade.state == EditSession::State::ready
                   && unchangedFade.auditionFile == before.auditionFile && !unchangedFade.hasEdits
                   && !unchangedFade.canUndo && unchangedFade.canRedo
                   && unchangedFade.needsExport == before.needsExport && unchangedFade.lastExport == saved
                   && unchangedFade.message.contains("one-frame"));
            session.redo();
            if (!ready(session))
                return;

            expect(!session.getSnapshot().needsExport, "No-op fade must retain the saved redo revision");
            session.undo();
            if (!ready(session))
                return;

            session.applyFade({ 4, 6 }, EditSession::FadeDirection::out, EditSession::FadeShape::linear);
            if (!ready(session))
                return;

            expect(!session.getSnapshot().canRedo && session.getSnapshot().needsExport);
            audio(session.getSnapshot().auditionFile, 1, 17, 32, true, [&](int channel, int frame)
            {
                return frame == 5 ? 0.0f : monoValue(channel, frame);
            });
        }

        beginTest("Peak normalisation uses absolute edited peaks and one shared stereo gain");
        const auto peakSource = files.file("peak-stereo.wav");
        const auto peakValue = [](int channel, int frame)
        {
            const auto left = frame % 7 == 0 ? -0.5f : 0.125f;
            return channel == 0 ? left : left * 0.5f;
        };
        expect(files.write(peakSource, 2, 8203, 32, true, peakValue));
        {
            EditSession session;
            if (!load(session, peakSource))
                return;

            session.applyGain({}, -doubleGainDb);
            if (!ready(session))
                return;

            session.normalisePeak({}, -1.0);
            if (!ready(session))
                return;

            const auto target = std::pow(10.0, -1.0 / 20.0);
            audio(session.getSnapshot().auditionFile, 2, 8203, 32, true, [&](int channel, int frame)
            {
                return static_cast<float>(peakValue(channel, frame) * target / 0.5);
            });
            expectWithinAbsoluteError(measuredPeak(session.getSnapshot().auditionFile), target, 0.000001);
            expect(measuredPeak(session.getSnapshot().auditionFile) <= 1.0);
            session.normalisePeak({}, 0.0);
            if (!ready(session))
                return;

            audio(session.getSnapshot().auditionFile, 2, 8203, 32, true, [&](int channel, int frame)
            {
                return peakValue(channel, frame) * 2.0f;
            });
            const auto saved = files.file("peak-saved.wav");
            session.exportTo(saved);
            if (!ready(session))
                return;

            session.applyReverse({});
            if (!ready(session))
                return;

            session.undo();
            if (!ready(session))
                return;

            const auto beforeNoOp = session.getSnapshot();
            session.normalisePeak({}, 0.0);
            if (!ready(session))
                return;

            const auto afterNoOp = session.getSnapshot();
            expect(afterNoOp.auditionFile == beforeNoOp.auditionFile && afterNoOp.canUndo
                   && afterNoOp.canRedo && !afterNoOp.needsExport && afterNoOp.lastExport == saved
                   && afterNoOp.message.contains("already"),
                   "Already-target analysis must retain the saved revision and redo branch");
            session.redo();
            if (!ready(session))
                return;

            expect(session.getSnapshot().needsExport);
        }

        const auto selectedPeak = files.file("peak-selected.wav");
        const auto selectedPeakValue = [](int channel, int frame)
        {
            const auto left = frame == 0 ? -0.875f : frame == 5000 ? -0.25f : 0.0625f;
            return channel == 0 ? left : left * 0.5f;
        };
        expect(files.write(selectedPeak, 2, 9003, 32, true, selectedPeakValue));
        {
            EditSession session;
            if (!load(session, selectedPeak))
                return;

            session.normalisePeak({ 4090, 8201 }, -doubleGainDb);
            if (!ready(session))
                return;

            audio(session.getSnapshot().auditionFile, 2, 9003, 32, true, [&](int channel, int frame)
            {
                return selectedPeakValue(channel, frame) * (frame >= 4090 && frame < 8201 ? 2.0f : 1.0f);
            });
            expectWithinAbsoluteError(measuredPeak(session.getSnapshot().auditionFile, { 4090, 8201 }),
                                      0.5, 0.000001);
        }

        beginTest("Silent and already-target normalisation retain redo; very quiet float gain is unbounded");
        const auto silent = files.file("silent.wav");
        expect(files.write(silent, 2, 8203, 32, true, [](int, int) { return 0.0f; }));
        {
            EditSession session;
            if (!load(session, silent))
                return;

            session.applyReverse({});
            if (!ready(session))
                return;

            session.undo();
            if (!ready(session))
                return;

            session.normalisePeak({ 4, 4 }, -1.0);
            if (!ready(session))
                return;

            expect(session.getSnapshot().auditionFile == silent && !session.getSnapshot().hasEdits
                   && !session.getSnapshot().canUndo && session.getSnapshot().canRedo
                   && session.getSnapshot().message.contains("Silent"),
                   "Silence must be a visible asynchronous no-op without dropping redo");
            session.redo();
            if (!ready(session))
                return;

            expect(session.getSnapshot().hasEdits);
        }
        const auto quiet = files.file("quiet.wav");
        expect(files.write(quiet, 2, 17, 32, true, [](int channel, int frame)
        {
            const auto value = frame % 2 == 0 ? -1.0e-20f : 0.25e-20f;
            return channel == 0 ? value : value * 0.5f;
        }));
        {
            EditSession session;
            if (!load(session, quiet))
                return;

            session.normalisePeak({}, 0.0);
            if (!ready(session))
                return;

            audio(session.getSnapshot().auditionFile, 2, 17, 32, true, [](int channel, int frame)
            {
                const auto value = frame % 2 == 0 ? -1.0f : 0.25f;
                return channel == 0 ? value : value * 0.5f;
            });
            expectWithinAbsoluteError(measuredPeak(session.getSnapshot().auditionFile), 1.0, 0.000001);
            session.discard();
            if (!ready(session))
                return;

            session.normalisePeak({}, -60.0);
            if (!ready(session))
                return;

            expectWithinAbsoluteError(measuredPeak(session.getSnapshot().auditionFile), 0.001, 0.00000001);
        }
        const auto subnormal = files.file("subnormal.wav");
        expect(files.write(subnormal, 1, 3, 32, true, [](int, int frame)
        {
            return frame == 1 ? -std::numeric_limits<float>::denorm_min() : 0.0f;
        }));
        {
            EditSession session;
            if (!load(session, subnormal))
                return;

            session.normalisePeak({}, -1.0);
            if (!ready(session))
                return;

            const auto target = static_cast<float>(std::pow(10.0, -1.0 / 20.0));
            audio(session.getSnapshot().auditionFile, 1, 3, 32, true, [target](int, int frame)
            {
                return frame == 1 ? -target : 0.0f;
            });
            expect(session.getSnapshot().hasEdits,
                   "Finite subnormal float audio must not be treated as silence or bounded by manual gain");
        }

        beginTest("Overlapping fades, reverse, clipping gain and peak edits replay in chronological order");
        const auto mixed = files.file("mixed.wav");
        using ReferenceAudio = std::array<std::vector<double>, 2>;
        ReferenceAudio reference;

        for (auto& channel : reference)
            channel.resize(33);

        for (int channel = 0; channel < 2; ++channel)
            for (int frame = 0; frame < 33; ++frame)
                reference[static_cast<std::size_t>(channel)][static_cast<std::size_t>(frame)]
                    = static_cast<double>((frame * 5 + channel * 11) % 17 - 8) / 16.0;

        expect(files.write(mixed, 2, 33, 24, false, [&](int channel, int frame)
        {
            return static_cast<float>(reference[static_cast<std::size_t>(channel)][static_cast<std::size_t>(frame)]);
        }, 32000));
        const auto reverseReference = [&](int start, int end)
        {
            for (auto& channel : reference)
                std::reverse(channel.begin() + start, channel.begin() + end);
        };
        const auto gainReference = [&](int start, int end, double gain)
        {
            for (auto& channel : reference)
                for (int frame = start; frame < end; ++frame)
                    channel[static_cast<std::size_t>(frame)]
                        = std::clamp(channel[static_cast<std::size_t>(frame)] * gain, -1.0, 1.0);
        };
        const auto normaliseReference = [&](int start, int end, double target)
        {
            double peak = 0.0;

            for (const auto& channel : reference)
                for (int frame = start; frame < end; ++frame)
                    peak = std::max(peak, std::abs(channel[static_cast<std::size_t>(frame)]));

            gainReference(start, end, std::pow(10.0, target / 20.0) / peak);
        };
        const auto fadeReference = [&](int start, int end, bool fadeIn, bool equalPower)
        {
            for (int frame = start; frame < end; ++frame)
            {
                const auto t = static_cast<double>(frame - start) / (end - start - 1);
                const auto ramp = fadeIn ? t : 1.0 - t;
                const auto gain = equalPower ? std::sin(juce::MathConstants<double>::halfPi * ramp) : ramp;

                for (auto& channel : reference)
                    channel[static_cast<std::size_t>(frame)]
                        = std::clamp(channel[static_cast<std::size_t>(frame)] * gain, -1.0, 1.0);
            }
        };
        {
            EditSession session;
            if (!load(session, mixed))
                return;

            session.applyReverse({ 2, 29 });
            if (!ready(session))
                return;
            reverseReference(2, 29);
            session.applyFade({ 1, 31 }, EditSession::FadeDirection::in, EditSession::FadeShape::linear);
            if (!ready(session))
                return;
            fadeReference(1, 31, true, false);
            session.applyGain({ 5, 26 }, 2.0 * doubleGainDb);
            if (!ready(session))
                return;
            gainReference(5, 26, 4.0);
            session.applyReverse({ 8, 33 });
            if (!ready(session))
                return;
            reverseReference(8, 33);
            session.applyFade({ 4, 30 }, EditSession::FadeDirection::out, EditSession::FadeShape::equalPower);
            if (!ready(session))
                return;
            fadeReference(4, 30, false, true);
            session.normalisePeak({ 3, 22 }, -9.0);
            if (!ready(session))
                return;
            normaliseReference(3, 22, -9.0);
            session.applyGain({ 0, 18 }, -doubleGainDb);
            if (!ready(session))
                return;
            gainReference(0, 18, 0.5);
            const auto beforeLastReverse = reference;
            session.applyReverse({});
            if (!ready(session))
                return;
            reverseReference(0, 33);
            const auto finalReference = reference;
            const auto value = [&](int channel, int frame)
            {
                return static_cast<float>(reference[static_cast<std::size_t>(channel)][static_cast<std::size_t>(frame)]);
            };
            audio(session.getSnapshot().auditionFile, 2, 33, 32, true, value, 32000);
            const auto whole = files.file("mixed-whole.wav");
            session.exportTo(whole);
            if (!ready(session))
                return;
            audio(whole, 2, 33, 24, false, value, 32000);
            expect(!session.getSnapshot().needsExport);
            const auto selected = files.file("mixed-selected.wav");
            session.exportTo(selected, { 7, 29 });
            if (!ready(session))
                return;
            audio(selected, 2, 22, 24, false, [&](int channel, int frame)
            {
                return value(channel, frame + 7);
            }, 32000);
            session.undo();
            if (!ready(session))
                return;
            reference = beforeLastReverse;
            audio(session.getSnapshot().auditionFile, 2, 33, 32, true, value, 32000);
            expect(session.getSnapshot().canRedo && session.getSnapshot().needsExport);
            session.redo();
            if (!ready(session))
                return;
            reference = finalReference;
            audio(session.getSnapshot().auditionFile, 2, 33, 32, true, value, 32000);
            expect(!session.getSnapshot().needsExport);
            session.undo();
            if (!ready(session))
                return;
            reference = beforeLastReverse;
            session.applyReverse({});
            if (!ready(session))
                return;
            reverseReference(0, 33);
            audio(session.getSnapshot().auditionFile, 2, 33, 32, true, value, 32000);
            expect(!session.getSnapshot().canRedo && session.getSnapshot().needsExport,
                   "Identical audio on a new mixed-edit branch still needs whole export");
            session.discard();
            if (!ready(session))
                return;
            expect(!session.getSnapshot().canUndo && !session.getSnapshot().canRedo
                   && !session.getSnapshot().hasEdits && session.getSnapshot().lastExport == selected
                   && session.getSnapshot().auditionFile == mixed);
        }

        beginTest("Whole and selected exports preserve source PCM or float format and exact frame counts");
        for (const auto bits : { 8u, 16u, 24u, 32u, 0u })
        {
            const auto floating = bits == 0;
            const auto depth = floating ? 32u : bits;
            const auto source = files.file("format-" + juce::String(bits) + ".wav");
            const auto destination = files.file("format-export-" + juce::String(bits) + ".wav");
            const auto selected = files.file("format-region-" + juce::String(bits) + ".wav");
            const auto values = [](int, int frame)
            {
                return frame % 3 == 0 ? -0.5f : frame % 3 == 1 ? 0.25f : 0.75f;
            };
            expect(files.write(source, 1, 8203, depth, floating, values));
            juce::MemoryBlock original;
            expect(source.loadFileAsData(original));
            EditSession session;
            if (!load(session, source))
                return;

            session.applyGain({}, -doubleGainDb);
            if (!ready(session))
                return;

            expectEquals(static_cast<int>(session.getSnapshot().bitDepth), static_cast<int>(depth));
            expect(session.getSnapshot().floatingPoint == floating);
            session.exportTo(destination);
            if (!ready(session))
                return;

            audio(destination, 1, 8203, depth, floating, [&](int channel, int frame)
            {
                return values(channel, frame) * 0.5f;
            });
            session.exportTo(selected, { 4090, 8202 });
            if (!ready(session))
                return;

            audio(selected, 1, 4112, depth, floating, [&](int channel, int frame)
            {
                return values(channel, frame + 4090) * 0.5f;
            });
            unchanged(source, original);
        }

        const auto precise = files.file("precise-pcm32.wav");
        const std::array<int, 8> preciseValues
            { 1073741825, -1073741827, 536870914, -536870918, 2147483602, -2147483604, 123456789, -123456791 };
        expect(files.write(precise, 1, 8, 32, false, [](int, int) { return 0.0f; }));
        {
            auto stream = precise.createOutputStream();
            expect(stream != nullptr);

            if (!stream || !stream->setPosition(44))
                return;

            for (const auto value : preciseValues)
                expect(stream->writeInt(value));

            stream->flush();
            expect(stream->getStatus().wasOk());
        }
        {
            juce::MemoryBlock original;
            expect(precise.loadFileAsData(original));
            EditSession session;
            if (!load(session, precise))
                return;

            const auto unedited = files.file("precise-unedited.wav");
            session.exportTo(unedited);
            if (!ready(session))
                return;

            pcm32(unedited, std::vector<int>(preciseValues.begin(), preciseValues.end()));
            session.applyGain({ 2, 6 }, -doubleGainDb);
            if (!ready(session))
                return;

            auto expected = std::vector<int>(preciseValues.begin(), preciseValues.end());

            for (std::size_t index = 2; index < 6; ++index)
                expected[index] = static_cast<int>(std::llround(expected[index] * 0.5));

            const auto edited = files.file("precise-edited.wav");
            session.exportTo(edited);
            if (!ready(session))
                return;

            pcm32(edited, expected);
            const auto selected = files.file("precise-selected.wav");
            session.exportTo(selected, { 1, 7 });
            if (!ready(session))
                return;

            pcm32(selected, std::vector<int>(expected.begin() + 1, expected.begin() + 7));
            unchanged(precise, original);
        }

        beginTest("Polarity export preserves PCM32 low bits and handles the minimum integer without overflow");
        {
            const auto source = files.file("polarity-pcm32.wav");
            const std::vector<int> values { std::numeric_limits<int>::min(), std::numeric_limits<int>::max(),
                                           1073741825, -536870919, 1, -1, 0, 123456789 };
            expect(files.write(source, 1, 8, 32, false, [](int, int) { return 0.0f; }));
            {
                auto stream = source.createOutputStream();
                expect(stream != nullptr);
                if (stream == nullptr)
                    return;
                expect(stream->setPosition(44));
                for (const auto value : values)
                    expect(stream->writeInt(value));
                stream->flush();
                expect(stream->getStatus().wasOk());
            }
            EditSession session;
            if (!load(session, source))
                return;
            session.invertPolarity();
            if (!ready(session))
                return;
            auto inverted = values;
            for (auto& value : inverted)
                value = value == std::numeric_limits<int>::min() ? std::numeric_limits<int>::max() : -value;
            const auto destination = files.file("polarity-pcm32-inverted.wav");
            session.exportTo(destination);
            if (!ready(session))
                return;
            pcm32(destination, inverted);
            session.invertPolarity();
            if (!ready(session))
                return;
            const auto restored = files.file("polarity-pcm32-restored.wav");
            session.exportTo(restored);
            if (!ready(session))
                return;
            pcm32(restored, values);
        }

        beginTest("Repeated crops and reverses preserve exact PCM32 values and undo restores earlier lengths");
        {
            juce::MemoryBlock original;
            expect(precise.loadFileAsData(original));
            EditSession session;
            if (!load(session, precise))
                return;
            auto expected = std::vector<int>(preciseValues.begin(), preciseValues.end());
            session.applyReverse({});
            if (!ready(session))
                return;
            std::reverse(expected.begin(), expected.end());
            session.cropToSelection({ 2, 7 });
            if (!ready(session))
                return;
            expected = std::vector<int>(expected.begin() + 2, expected.begin() + 7);
            session.applyReverse({ 1, 5 });
            if (!ready(session))
                return;
            std::reverse(expected.begin() + 1, expected.end());
            const auto beforeSecondCrop = expected;
            session.cropToSelection({ 1, 4 });
            if (!ready(session))
                return;
            expected = std::vector<int>(expected.begin() + 1, expected.begin() + 4);
            const auto destination = files.file("crop-precise-pcm32.wav");
            session.exportTo(destination);
            if (!ready(session))
                return;
            pcm32(destination, expected);
            session.undo();
            if (!ready(session))
                return;
            expectEquals(session.getSnapshot().totalFrames, static_cast<juce::int64>(5));
            session.cropToSelection({ 0, 5 });
            expect(session.getSnapshot().canRedo, "A no-op crop must not discard a redo branch");
            const auto restored = files.file("crop-precise-restored.wav");
            session.exportTo(restored);
            if (!ready(session))
                return;
            pcm32(restored, beforeSecondCrop);
            session.cropToSelection({ 0, 2 });
            if (!ready(session))
                return;
            expect(!session.getSnapshot().canRedo && session.getSnapshot().needsExport,
                   "A new crop must replace the redo branch with a new export revision");
            unchanged(precise, original);
        }

        beginTest("Reverse export preserves PCM32 low bits, including after selected gains move frames");
        {
            EditSession session;
            if (!load(session, precise))
                return;

            auto expected = std::vector<int>(preciseValues.begin(), preciseValues.end());
            session.applyReverse({});
            if (!ready(session))
                return;

            std::reverse(expected.begin(), expected.end());
            const auto whole = files.file("precise-reverse.wav");
            session.exportTo(whole);
            if (!ready(session))
                return;

            pcm32(whole, expected);
            session.applyReverse({ 2, 7 });
            if (!ready(session))
                return;

            std::reverse(expected.begin() + 2, expected.begin() + 7);
            const auto selected = files.file("precise-reverse-region.wav");
            session.exportTo(selected, { 1, 8 });
            if (!ready(session))
                return;

            pcm32(selected, std::vector<int>(expected.begin() + 1, expected.end()));
            session.applyGain({ 3, 6 }, -doubleGainDb);
            if (!ready(session))
                return;

            for (std::size_t index = 3; index < 6; ++index)
                expected[index] = static_cast<int>(std::llround(expected[index] * 0.5));

            session.applyReverse({ 1, 8 });
            if (!ready(session))
                return;

            std::reverse(expected.begin() + 1, expected.end());
            const auto moved = files.file("precise-moved-gain.wav");
            session.exportTo(moved);
            if (!ready(session))
                return;

            pcm32(moved, expected);
        }
        {
            EditSession session;
            if (!load(session, precise))
                return;

            session.normalisePeak({ 0, 1 }, -doubleGainDb);
            if (!ready(session))
                return;

            expect(session.getSnapshot().hasEdits,
                   "A PCM32 peak just above target must not be mistaken for a float-rounded no-op");
            auto expected = std::vector<int>(preciseValues.begin(), preciseValues.end());
            expected.front() = 1073741824;
            const auto normalised = files.file("precise-normalised.wav");
            session.exportTo(normalised);
            if (!ready(session))
                return;

            pcm32(normalised, expected);
            session.normalisePeak({ 0, 1 }, -doubleGainDb);
            if (!ready(session))
                return;

            expect(!session.getSnapshot().needsExport && session.getSnapshot().message.contains("already"),
                   "Already-target tolerance must use canonical double PCM values");
        }

        beginTest("Fade PCM32 exports preserve untouched and unity bits, original subset coordinates and moved endpoints");
        for (const auto direction : { EditSession::FadeDirection::in, EditSession::FadeDirection::out })
        {
            for (const auto shape : { EditSession::FadeShape::linear, EditSession::FadeShape::equalPower })
            {
                EditSession session;
                if (!load(session, precise))
                    return;

                juce::MemoryBlock original;
                expect(precise.loadFileAsData(original));
                session.applyFade({ 1, 6 }, direction, shape);
                if (!ready(session))
                    return;

                auto expected = std::vector<int>(preciseValues.begin(), preciseValues.end());
                for (int frame = 1; frame < 6; ++frame)
                {
                    const auto t = static_cast<double>(frame - 1) / 4.0;
                    const auto ramp = direction == EditSession::FadeDirection::in ? t : 1.0 - t;
                    const auto gain = ramp == 0.0 || ramp == 1.0 ? ramp
                        : shape == EditSession::FadeShape::linear ? ramp
                            : std::sin(juce::MathConstants<double>::halfPi * ramp);
                    expected[static_cast<std::size_t>(frame)] = static_cast<int>(
                        std::llround(static_cast<double>(preciseValues[static_cast<std::size_t>(frame)]) * gain));
                }

                const auto suffix = juce::String(static_cast<int>(direction)) + "-"
                    + juce::String(static_cast<int>(shape)) + ".wav";
                const auto whole = files.file("precise-fade-" + suffix);
                session.exportTo(whole);
                if (!ready(session))
                    return;

                pcm32(whole, expected);
                expect(!session.getSnapshot().needsExport);
                const auto subset = files.file("precise-fade-subset-" + suffix);
                session.exportTo(subset, { 2, 5 });
                if (!ready(session))
                    return;

                pcm32(subset, std::vector<int>(expected.begin() + 2, expected.begin() + 5));
                session.applyReverse({});
                if (!ready(session))
                    return;

                std::reverse(expected.begin(), expected.end());
                const auto moved = files.file("precise-fade-reverse-" + suffix);
                session.exportTo(moved);
                if (!ready(session))
                    return;

                pcm32(moved, expected);
                unchanged(precise, original);
            }
        }

        beginTest("Invalid commands, collisions, malformed audio and changed sources fail without replacing files");
        {
            EditSession session;
            if (!load(session, stereo))
                return;

            session.applyGain({ 0, 4 }, -doubleGainDb);
            if (!ready(session))
                return;

            const auto audition = session.getSnapshot().auditionFile;
            const auto rejected = [&](const std::function<void()>& command)
            {
                command();
                expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
                expect(session.getSnapshot().state == EditSession::State::error);
                expect(session.getSnapshot().message.isNotEmpty());
                expect(session.getSnapshot().auditionFile == audition && session.getSnapshot().hasEdits,
                       "A failed command must retain the previous audition and history");
            };
            rejected([&] { session.applyGain({}, std::numeric_limits<double>::quiet_NaN()); });
            rejected([&] { session.applyGain({}, 24.01); });
            rejected([&] { session.applyGain({ -1, 3 }, 1.0); });
            rejected([&] { session.applyGain({ 0, 9004 }, 1.0); });
            rejected([&] { session.normalisePeak({}, 0.001); });
            rejected([&] { session.normalisePeak({}, -60.001); });
            rejected([&] { session.normalisePeak({}, std::numeric_limits<double>::quiet_NaN()); });
            rejected([&] { session.normalisePeak({}, std::numeric_limits<double>::infinity()); });
            rejected([&] { session.normalisePeak({ -1, 3 }, -1.0); });
            rejected([&] { session.normalisePeak({ 0, 9004 }, -1.0); });
            rejected([&] { session.applyReverse({ -1, 3 }); });
            rejected([&] { session.applyReverse({ 0, 9004 }); });
            rejected([&] { session.cropToSelection({}); });
            rejected([&] { session.cropToSelection({ 3, 3 }); });
            rejected([&] { session.cropToSelection({ -1, 3 }); });
            rejected([&] { session.cropToSelection({ 0, 9004 }); });
            rejected([&] { session.removeDcOffset({ -1, 3 }); });
            rejected([&] { session.invertPolarity({ 0, 9004 }); });
            rejected([&] { session.trimSilence(std::numeric_limits<double>::quiet_NaN(), 0.0); });
            rejected([&] { session.trimSilence(-120.1, 0.0); });
            rejected([&] { session.trimSilence(-60.0, -1.0); });
            rejected([&] { session.trimSilence(-60.0, 1000.1); });
            rejected([&] { session.trimSilence(-60.0, std::numeric_limits<double>::infinity()); });
            rejected([&]
            {
                session.applyFade({}, static_cast<EditSession::FadeDirection>(-1), EditSession::FadeShape::linear);
            });
            rejected([&]
            {
                session.applyFade({}, EditSession::FadeDirection::in, static_cast<EditSession::FadeShape>(77));
            });
            rejected([&]
            {
                session.applyFade({ -1, 3 }, EditSession::FadeDirection::in, EditSession::FadeShape::linear);
            });
            rejected([&]
            {
                session.applyFade({ 0, 9004 }, EditSession::FadeDirection::out, EditSession::FadeShape::equalPower);
            });
            rejected([&]
            {
                session.applyFade({ 4, 4 }, EditSession::FadeDirection::in, EditSession::FadeShape::linear);
            });
            rejected([&]
            {
                session.applyFade({ 9004, 9004 }, EditSession::FadeDirection::in, EditSession::FadeShape::linear);
            });
            rejected([&] { session.exportTo(files.file("not-a-wav.flac")); });
            rejected([&] { session.exportTo(files.file("empty.wav"), { 3, 3 }); });
            rejected([&] { session.exportTo(files.file("outside.wav"), { 0, 9004 }); });
            rejected([&] { session.exportTo(stereo); });

            const auto collision = files.file("collision.wav");
            expect(collision.replaceWithText("do not replace me"));
            rejected([&] { session.exportTo(collision); });
            expectEquals(collision.loadFileAsString(), juce::String("do not replace me"));
            const auto hardLink = files.file("source-hardlink.wav");
            const auto linked = CreateHardLinkW(hardLink.getFullPathName().toWideCharPointer(),
                                                stereo.getFullPathName().toWideCharPointer(), nullptr) != FALSE;
            expect(linked, "Could not create the source hardlink fixture");

            if (linked)
                rejected([&] { session.exportTo(hardLink); });

            const auto unavailable = files.file("missing-parent").getChildFile("export.wav");
            session.exportTo(unavailable);
            expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
            expect(session.getSnapshot().auditionFile == audition && !unavailable.exists());
            expect(session.getSnapshot().lastExport == juce::File());
            unchanged(stereo, originalStereo);

            const auto changed = files.file("changed.wav");
            expect(files.write(changed, 1, 17, 32, true, monoValue));
            if (!load(session, changed))
                return;

            const auto oldTime = changed.getLastModificationTime();
            expect(files.write(changed, 1, 18, 32, true, monoValue));
            expect(changed.setLastModificationTime(oldTime + juce::RelativeTime::seconds(2)));
            session.applyGain({}, 3.0);
            expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
            expect(session.getSnapshot().message.contains("changed"));
            expect(session.getSnapshot().auditionFile == changed && !session.getSnapshot().hasEdits);
            session.normalisePeak({}, -1.0);
            expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
            expect(session.getSnapshot().message.contains("changed") && !session.getSnapshot().hasEdits
                   && session.getSnapshot().auditionFile == changed);
            session.applyReverse({});
            expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
            expect(session.getSnapshot().message.contains("changed") && !session.getSnapshot().hasEdits
                   && session.getSnapshot().auditionFile == changed);
            const auto changedExport = files.file("changed-export.wav");
            session.exportTo(changedExport);
            expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
            expect(!changedExport.exists());

            for (const auto deleted : { false, true })
            {
                const auto source = files.file(deleted ? "discard-deleted.wav" : "discard-changed.wav");
                const auto saved = files.file(deleted ? "discard-deleted-saved.wav" : "discard-changed-saved.wav");
                const auto failedExport = files.file(deleted ? "discard-deleted-failed.wav" : "discard-changed-failed.wav");
                expect(files.write(source, 1, 17, 32, true, monoValue));
                if (!load(session, source))
                    return;

                session.applyGain({}, -doubleGainDb);
                if (!ready(session))
                    return;

                session.exportTo(saved);
                if (!ready(session))
                    return;

                session.applyGain({}, 1.0);
                if (!ready(session))
                    return;

                auto beforeDiscard = session.getSnapshot();
                const auto oldWorking = beforeDiscard.auditionFile;
                auto readerLease = beforeDiscard.auditionLease;
                beforeDiscard = {};

                if (deleted)
                {
                    expect(source.deleteFile());
                }
                else
                {
                    const auto modified = source.getLastModificationTime();
                    expect(files.write(source, 1, 18, 32, true, monoValue));
                    expect(source.setLastModificationTime(modified + juce::RelativeTime::seconds(2)));
                }

                auto beforeFailure = session.getSnapshot();
                session.normalisePeak({}, -1.0);
                expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
                expect(session.getSnapshot().auditionFile == beforeFailure.auditionFile
                       && session.getSnapshot().hasEdits && session.getSnapshot().needsExport
                       && session.getSnapshot().canUndo == beforeFailure.canUndo
                       && session.getSnapshot().canRedo == beforeFailure.canRedo,
                       "Peak analysis must retain the last valid edit when its original is missing or changed");
                session.applyReverse({});
                expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
                expect(session.getSnapshot().auditionFile == beforeFailure.auditionFile
                       && session.getSnapshot().hasEdits && session.getSnapshot().needsExport,
                       "Reverse must retain the last valid edit when its original is missing or changed");
                session.applyFade({}, EditSession::FadeDirection::in, EditSession::FadeShape::linear);
                expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
                expect(session.getSnapshot().auditionFile == beforeFailure.auditionFile
                       && session.getSnapshot().hasEdits && session.getSnapshot().needsExport
                       && session.getSnapshot().canUndo == beforeFailure.canUndo
                       && session.getSnapshot().canRedo == beforeFailure.canRedo
                       && session.getSnapshot().lastExport == saved,
                       "A failed fade must retain history and the saved revision after source loss or change");
                session.exportTo(failedExport);
                expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
                expect(session.getSnapshot().hasEdits && session.getSnapshot().needsExport
                       && !failedExport.exists(), "A changed or missing original must reject export");
                beforeFailure = {};
                session.discard();
                expect(!session.getSnapshot().hasEdits && !session.getSnapshot().needsExport
                       && !session.getSnapshot().canUndo && !session.getSnapshot().canRedo,
                       "Discard must release browsing immediately, even if source reload fails");
                expect(waitForEdit([&]
                {
                    const auto state = session.getSnapshot().state;
                    return state != EditSession::State::loading && state != EditSession::State::busy;
                }));
                const auto discarded = session.getSnapshot();
                expect(discarded.lastExport == saved && !discarded.hasEdits && !discarded.needsExport);

                if (deleted)
                {
                    expect(discarded.state == EditSession::State::error && discarded.message.isNotEmpty()
                           && discarded.auditionFile == juce::File());
                }
                else
                {
                    expect(discarded.state == EditSession::State::ready && discarded.auditionFile == source);
                    expectEquals(discarded.totalFrames, static_cast<juce::int64>(18));
                }

                expect(oldWorking.existsAsFile(), "An independent reader must retain the discarded audition");
                readerLease.reset();
                expect(!oldWorking.exists(), "Discarded audition must be removed after its final reader releases it");
            }

            const auto nonfinite = files.file("nonfinite.wav");
            expect(files.write(nonfinite, 1, 5000, 32, true, [](int, int frame)
            {
                return frame == 4096 ? std::numeric_limits<float>::infinity() : 0.25f;
            }));
            if (!load(session, nonfinite))
                return;

            session.applyGain({ 0, 10 }, 3.0);
            expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
            expect(session.getSnapshot().message.contains("non-finite")
                   && !session.getSnapshot().hasEdits && session.getSnapshot().auditionFile == nonfinite);
            session.applyFade({ 0, 10 }, EditSession::FadeDirection::out, EditSession::FadeShape::equalPower);
            expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
            expect(session.getSnapshot().message.contains("non-finite")
                   && !session.getSnapshot().hasEdits && session.getSnapshot().auditionFile == nonfinite);
            session.normalisePeak({}, -1.0);
            expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
            expect(session.getSnapshot().message.contains("non-finite")
                   && !session.getSnapshot().hasEdits && session.getSnapshot().auditionFile == nonfinite);
            session.normalisePeak({ 0, 10 }, -1.0);
            expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
            expect(session.getSnapshot().message.contains("non-finite")
                   && !session.getSnapshot().hasEdits && session.getSnapshot().auditionFile == nonfinite,
                   "A finite selected peak must not commit when rendering finds invalid audio outside it");
            session.applyReverse({ 0, 10 });
            expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
            expect(session.getSnapshot().message.contains("non-finite")
                   && !session.getSnapshot().hasEdits && session.getSnapshot().auditionFile == nonfinite);
            const auto nonfiniteExport = files.file("nonfinite-export.wav");
            session.exportTo(nonfiniteExport);
            expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
            expect(!nonfiniteExport.exists());

            const auto malformed = files.file("malformed.wav");
            expect(malformed.replaceWithText("RIFFbrokenWAVE"));
            session.loadFile(malformed);
            expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
            expect(session.getSnapshot().auditionFile == juce::File());
            session.loadFile(files.file("missing.wav"));
            expect(waitForEdit([&] { return session.getSnapshot().state == EditSession::State::error; }));
        }
        expectEquals(files.exportTemporaryCount(), 0, "Failed exports must remove only their generated files");
        unchanged(stereo, originalStereo);

        {
            EditSession cleanup;
            if (!load(cleanup, mono))
                return;

            cleanup.applyGain({}, -doubleGainDb);
            if (!ready(cleanup))
                return;

            const auto blockedFile = cleanup.getSnapshot().auditionFile;
            DeleteBlockedEditFile blocked(blockedFile);
            expect(blocked.handle != INVALID_HANDLE_VALUE, "Could not hold the generated WAV without delete sharing");

            if (blocked.handle == INVALID_HANDLE_VALUE)
                return;

            cleanup.discard();
            if (!ready(cleanup))
                return;

            expect(blockedFile.existsAsFile(), "Blocked cleanup must leave the generated file accounted for");
            cleanup.applyGain({}, 1.0);
            expect(waitForEdit([&] { return cleanup.getSnapshot().state == EditSession::State::error; }));
            expect(cleanup.getSnapshot().message.contains("cache")
                   && !cleanup.getSnapshot().hasEdits && !cleanup.getSnapshot().needsExport,
                   "A cleanup failure must visibly reject further working-file reservations");
            const auto sourceExport = files.file("cleanup-original-export.wav");
            cleanup.exportTo(sourceExport);
            if (!ready(cleanup))
                return;

            audio(sourceExport, 1, 17, 32, true, monoValue);
            blocked.close();
            expect(blockedFile.deleteFile(), "Could not remove the test-owned orphan after releasing its handle");
        }

        beginTest("Cancellation, stale loads and shutdown keep committed edits and reader leases valid");
        const auto large = files.file("large.wav");
        expect(files.write(large, 2, 2000003, 32, true, [](int channel, int)
        {
            return channel == 0 ? 0.25f : -0.5f;
        }));
        const auto cancelledExport = files.file("cancelled-export.wav");
        {
            EditSession session;
            if (!load(session, large))
                return;

            session.applyGain({}, -doubleGainDb);
            if (!ready(session))
                return;

            session.applyFade({ 4090, 8201 }, EditSession::FadeDirection::in, EditSession::FadeShape::linear);
            if (!ready(session))
                return;

            const auto before = session.getSnapshot();
            session.exportTo(cancelledExport);
            session.undo();
            session.discard();
            session.applyGain({}, 3.0);
            session.applyFade({}, EditSession::FadeDirection::out, EditSession::FadeShape::equalPower);
            expect(session.getSnapshot().state == EditSession::State::busy,
                   "Export must lock other edit commands");
            session.cancel();
            expect(session.getSnapshot().state == EditSession::State::ready);
            expect(session.getSnapshot().auditionFile == before.auditionFile
                   && session.getSnapshot().hasEdits && session.getSnapshot().needsExport);
            session.applyGain({}, 3.0);
            session.cancel();
            expect(session.getSnapshot().auditionFile == before.auditionFile);
            for (const auto operation : { 0, 1, 2, 3, 4, 5, 6 })
            {
                if (operation == 0)
                    session.normalisePeak({}, -1.0);
                else if (operation == 1)
                    session.applyReverse({});
                else if (operation == 2)
                    session.applyFade({}, EditSession::FadeDirection::out, EditSession::FadeShape::equalPower);
                else if (operation == 3)
                    session.cropToSelection({ 4090, 1999990 });
                else if (operation == 4)
                    session.removeDcOffset();
                else if (operation == 5)
                    session.trimSilence(-60.0, 0.0);
                else
                    session.invertPolarity();

                session.cancel();
                const auto cancelled = session.getSnapshot();
                expect(cancelled.state == EditSession::State::ready
                       && cancelled.auditionFile == before.auditionFile
                       && cancelled.canUndo == before.canUndo && cancelled.canRedo == before.canRedo
                       && cancelled.totalFrames == before.totalFrames
                       && cancelled.needsExport == before.needsExport && cancelled.lastExport == before.lastExport,
                       "Cancelling an audio edit or cleaning analysis must retain the committed audition, length and history");
            }
            session.applyReverse({});
            if (!ready(session))
                return;

            session.undo();
            if (!ready(session))
                return;

            const auto withRedo = session.getSnapshot();
            session.normalisePeak({}, -1.0);
            session.cancel();
            expect(session.getSnapshot().canRedo
                   && session.getSnapshot().auditionFile == withRedo.auditionFile,
                   "Cancelling asynchronous normalisation must not drop a redo branch");
            session.applyReverse({});
            session.cancel();
            expect(session.getSnapshot().canRedo
                   && session.getSnapshot().auditionFile == withRedo.auditionFile,
                   "Cancelling reverse must not drop a redo branch");
            session.applyFade({}, EditSession::FadeDirection::in, EditSession::FadeShape::linear);
            session.cancel();
            const auto cancelledFade = session.getSnapshot();
            expect(cancelledFade.canRedo && cancelledFade.auditionFile == withRedo.auditionFile
                   && cancelledFade.canUndo == withRedo.canUndo
                   && cancelledFade.needsExport == withRedo.needsExport
                   && cancelledFade.lastExport == withRedo.lastExport,
                   "Cancelling a fade must not drop a redo branch or change the export revision");
            for (const auto operation : { 0, 1, 2, 3, 4, 5, 6 })
            {
                if (!load(session, large))
                    return;

                if (operation == 0)
                    session.normalisePeak({}, -1.0);
                else if (operation == 1)
                    session.applyReverse({});
                else if (operation == 2)
                    session.applyFade({}, EditSession::FadeDirection::out, EditSession::FadeShape::equalPower);
                else if (operation == 3)
                    session.cropToSelection({ 1, 1999990 });
                else if (operation == 4)
                    session.removeDcOffset();
                else if (operation == 5)
                    session.trimSilence(-60.0, 0.0);
                else
                    session.invertPolarity();

                session.loadFile(mono);
                if (!ready(session))
                    return;

                const auto replaced = session.getSnapshot();
                expect(replaced.source == mono && replaced.auditionFile == mono
                       && replaced.totalFrames == 17 && !replaced.hasEdits
                       && !replaced.canUndo && !replaced.canRedo && !replaced.needsExport,
                       "Stale edit or cleaning completions must never publish after changing samples");
            }
            if (!load(session, large))
                return;

            session.applyGain({}, 3.0);
            session.loadFile(large);
            session.loadFile(mono);
            expect(!session.getSnapshot().hasEdits && !session.getSnapshot().needsExport
                   && !session.getSnapshot().canUndo && !session.getSnapshot().canRedo,
                   "Changing samples must immediately drop edits and cancel their pending render");
            if (!ready(session))
                return;

            expect(session.getSnapshot().source == mono && session.getSnapshot().totalFrames == 17);
            expect(session.getSnapshot().lastExport == juce::File());
            session.loadFile(large);
            session.cancel();
            const auto cancelledLoad = session.getSnapshot();
            expect(cancelledLoad.state == EditSession::State::empty
                   || cancelledLoad.state == EditSession::State::ready,
                   "Cancellation may lose to a completed metadata load, but must not leave it pending");

            if (cancelledLoad.state == EditSession::State::empty)
            {
                juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
                expect(session.getSnapshot().state == EditSession::State::empty,
                       "A stale completion must not publish after loading was cancelled");
            }

            session.loadFile(large);
            session.applyGain({}, 3.0);
        }
        expect(!cancelledExport.exists(), "Cancel and shutdown must not leave a destination");
        expectEquals(files.exportTemporaryCount(), 0);

        const auto leasedSource = files.file("leased-source.wav");
        expect(files.write(leasedSource, 1, 17, 32, true, monoValue));
        auto released = std::make_shared<std::atomic<int>>(0);
        std::shared_ptr<const juce::File> sourceLease(new juce::File(leasedSource),
            [released](const juce::File* file)
            {
                file->deleteFile();
                delete file;
                ++*released;
            });
        auto preview = std::make_unique<AudioPreview>();
        auto waveform = std::make_unique<WaveformData>();
        auto session = std::make_unique<EditSession>();
        session->loadFile(leasedSource, sourceLease);
        if (!ready(*session))
            return;

        auto originalSnapshot = session->getSnapshot();
        sourceLease.reset();
        session->applyGain({}, -doubleGainDb);
        if (!ready(*session))
            return;

        auto editedSnapshot = session->getSnapshot();
        const auto working = editedSnapshot.auditionFile;
        auto readerLease = editedSnapshot.auditionLease;
        preview->loadFile(working, editedSnapshot.auditionLease);
        waveform->loadFile(working, editedSnapshot.auditionLease);
        expect(waitForEdit([&]
        {
            return preview->getSnapshot().state != AudioPreview::State::loading
                && waveform->getSnapshot().state != WaveformData::State::loading;
        }));
        const auto previewSnapshot = preview->getSnapshot();
        const auto waveformSnapshot = waveform->getSnapshot();
        expect(previewSnapshot.state == AudioPreview::State::ready, previewSnapshot.message);
        expect(!previewSnapshot.audioAvailable, "Pipeline checks must not open an audio device");
        expectEquals(previewSnapshot.totalFrames, static_cast<juce::int64>(17));
        expectWithinAbsoluteError(previewSnapshot.durationSeconds, 17.0 / 48000.0, 0.0000001);
        expect(waveformSnapshot.state == WaveformData::State::ready && waveformSnapshot.summary != nullptr,
               waveformSnapshot.message);

        if (waveformSnapshot.summary && !waveformSnapshot.summary->channels.empty()
            && waveformSnapshot.summary->channels.front().size() >= 2)
        {
            expectEquals(waveformSnapshot.summary->totalFrames, static_cast<juce::int64>(17));
            expectWithinAbsoluteError(waveformSnapshot.summary->channels.front()[0].maximum, 0.375f, 0.000001f);
            expectWithinAbsoluteError(waveformSnapshot.summary->channels.front()[1].minimum, -0.375f, 0.000001f);
        }

        editedSnapshot = {};
        session.reset();
        expectEquals(released->load(), 0, "An original-source reader lease must retain the ZIP entry");
        expect(working.existsAsFile(), "The edited reader lease must retain its generated WAV");
        audio(working, 1, 17, 32, true, [](int, int frame)
        {
            return frame % 2 == 0 ? 0.375f : -0.375f;
        });
        originalSnapshot = {};
        expectEquals(released->load(), 1);
        expect(!leasedSource.exists());
        preview.reset();
        waveform.reset();
        expect(working.existsAsFile(), "The independent reader lease must still retain the audition");
        readerLease.reset();
        expect(!working.exists(), "The last edited reader lease must remove its one generated WAV");

        // Destruction during an active render must join without message dispatch.
        const auto shutdownStart = juce::Time::getMillisecondCounterHiRes();
        {
            EditSession shuttingDown;
            if (!load(shuttingDown, large))
                return;

            shuttingDown.applyGain({}, 3.0);
        }
        expect(juce::Time::getMillisecondCounterHiRes() - shutdownStart < 5000.0,
               "Shutdown must cancel bounded reads without waiting for the GUI");
    }

private:
    bool load(EditSession& session, const juce::File& file)
    {
        session.loadFile(file);
        return ready(session);
    }

    bool ready(EditSession& session)
    {
        const auto finished = waitForEdit([&]
        {
            const auto state = session.getSnapshot().state;
            return state != EditSession::State::loading && state != EditSession::State::busy;
        });
        expect(finished, "Edit worker did not finish");
        const auto snapshot = session.getSnapshot();
        expect(snapshot.state == EditSession::State::ready, snapshot.message);
        return finished && snapshot.state == EditSession::State::ready;
    }

    void unchanged(const juce::File& file, const juce::MemoryBlock& expected)
    {
        juce::MemoryBlock actual;
        expect(file.loadFileAsData(actual) && actual == expected, "Original WAV bytes changed");
    }

    void pcm32(const juce::File& file, const std::vector<int>& expected)
    {
        std::atomic<std::uint64_t> generation { 1 };
        std::atomic<bool> failed { false };
        juce::String error;
        auto reader = createValidatedWavReader(file, generation, 1, failed, error);
        expect(reader != nullptr, error);

        if (!reader)
            return;

        expectEquals(reader->lengthInSamples, static_cast<juce::int64>(expected.size()));
        expectEquals(static_cast<int>(reader->bitsPerSample), 32);
        expect(!reader->usesFloatingPointData);
        std::vector<int> actual(expected.size());
        int* channel = actual.data();
        expect(reader->read(&channel, 1, 0, static_cast<int>(actual.size()), false) && !failed.load());
        expect(actual == expected, "PCM32 low bits changed in untouched or unedited exported audio");
    }

    double measuredPeak(const juce::File& file, juce::Range<juce::int64> frames = {})
    {
        std::atomic<std::uint64_t> generation { 1 };
        std::atomic<bool> failed { false };
        juce::String error;
        auto reader = createValidatedWavReader(file, generation, 1, failed, error);
        expect(reader != nullptr, error);

        if (!reader)
            return std::numeric_limits<double>::quiet_NaN();

        if (frames.isEmpty())
            frames = { 0, reader->lengthInSamples };

        juce::AudioBuffer<float> buffer(static_cast<int>(reader->numChannels), 4096);
        double peak = 0.0;

        for (auto position = frames.getStart(); position < frames.getEnd();)
        {
            const auto count = static_cast<int>(std::min<juce::int64>(4096, frames.getEnd() - position));
            const auto read = reader->read(buffer.getArrayOfWritePointers(), buffer.getNumChannels(), position, count);

            if (!read || failed.load())
            {
                expect(false, "Could not measure edited audio");
                return std::numeric_limits<double>::quiet_NaN();
            }

            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                for (int frame = 0; frame < count; ++frame)
                    peak = std::max(peak, std::abs(static_cast<double>(buffer.getSample(channel, frame))));

            position += count;
        }

        return peak;
    }

    void audio(const juce::File& file, int channels, int frames, unsigned int bits, bool floating,
               const std::function<float(int, int)>& expected, int rate = 48000)
    {
        std::atomic<std::uint64_t> generation { 1 };
        std::atomic<bool> failed { false };
        juce::String error;
        auto reader = createValidatedWavReader(file, generation, 1, failed, error);
        expect(reader != nullptr, error);

        if (!reader)
            return;

        expectEquals(static_cast<int>(reader->numChannels), channels);
        expectEquals(reader->lengthInSamples, static_cast<juce::int64>(frames));
        expectEquals(reader->sampleRate, static_cast<double>(rate));
        expectEquals(static_cast<int>(reader->bitsPerSample), static_cast<int>(bits));
        expect(reader->usesFloatingPointData == floating);
        juce::AudioBuffer<float> buffer(channels, 4096);
        const auto tolerance = floating ? 0.000001f
            : static_cast<float>(1.1 / static_cast<double>(std::uint64_t { 1 } << (bits - 1)));
        bool valuesMatch = true;

        for (int position = 0; position < frames; position += 4096)
        {
            const auto count = std::min(4096, frames - position);
            const auto read = reader->read(buffer.getArrayOfWritePointers(), channels, position, count);
            expect(read && !failed.load(), "Could not read exported audio");

            if (!read || failed.load())
                return;

            for (int channel = 0; channel < channels; ++channel)
            {
                for (int frame = 0; frame < count; ++frame)
                {
                    const auto value = buffer.getSample(channel, frame);
                    valuesMatch = valuesMatch && std::isfinite(value)
                        && std::abs(value - expected(channel, position + frame)) <= tolerance;
                }
            }
        }

        expect(valuesMatch, "Audio values or selected-region boundaries changed");
    }
};

EditSessionTests editSessionTests;
}
}
