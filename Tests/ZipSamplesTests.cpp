#include "AudioPreview.h"
#include "WaveformData.h"
#include "ZipSamples.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace wavecrate
{
namespace
{
class ZipSamplesTests final : public juce::UnitTest
{
public:
    ZipSamplesTests() : juce::UnitTest("ZIP sample previews", "WaveCrate") {}

    void runTest() override
    {
        juce::TemporaryFile pack(".zip");
        juce::MemoryOutputStream wav;
        wav.write("RIFF", 4);
        wav.writeInt(36 + 64);
        wav.write("WAVEfmt ", 8);
        wav.writeInt(16);
        wav.writeShort(1);
        wav.writeShort(1);
        wav.writeInt(44100);
        wav.writeInt(88200);
        wav.writeShort(2);
        wav.writeShort(16);
        wav.write("data", 4);
        wav.writeInt(64);
        wav.writeRepeatedByte(0, 64);

        juce::ZipFile::Builder builder;
        builder.addEntry(std::make_unique<juce::MemoryInputStream>(wav.getData(), wav.getDataSize(), false),
                         6, "kit/Kick.wav", {});
        const juce::String other("different");
        builder.addEntry(std::make_unique<juce::MemoryInputStream>(other.toRawUTF8(), 9, false),
                         0, "kit/Kick.wav", {});
        auto output = pack.getFile().createOutputStream();
        beginTest("Stored and deflated entries with duplicate names remain distinct");
        expect(output && builder.writeToStream(*output, nullptr));
        output.reset();
        auto folder = readZipFolder(pack.getFile(), "kit/", {});
        expect(folder.error.isEmpty(), folder.error);
        expectEquals(static_cast<int>(folder.samples.size()), 2);
        if (folder.samples.size() != 2)
            return;
        const auto& kick = folder.samples[0];
        const auto& duplicate = folder.samples[1];
        expect(kick.index != duplicate.index);
        juce::String error;
        FileLease surviving;
        juce::File cached;
        {
            ZipPreviewCache cache(kick.bytes, kick.bytes);
            auto lease = cache.resolve(kick, {}, error);
            expect(lease != nullptr, error);
            if (!lease)
                return;
            cached = *lease;
            expect(cached.getFileName() != "Kick.wav");
            expect(cache.resolve(kick, {}, error) == lease);

            beginTest("Both existing WAV consumers can read the same leased file");
            {
                AudioPreview audio;
                WaveformData peaks;
                audio.loadFile(cached, lease);
                peaks.loadFile(cached, lease);
                const auto until = juce::Time::getMillisecondCounterHiRes() + 5000;
                while ((audio.getSnapshot().state == AudioPreview::State::loading
                        || peaks.getSnapshot().state == WaveformData::State::loading)
                       && juce::Time::getMillisecondCounterHiRes() < until)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
                expectEquals(audio.getSnapshot().totalFrames, juce::int64(32));
                auto summary = peaks.getSnapshot().summary;
                expect(summary && summary->totalFrames == 32);
                lease.reset();
                expect(!cache.resolve(duplicate, {}, error));
                expect(error.contains("full"));
                expect(cached.existsAsFile());
            }
            beginTest("Eviction skips readers; unpinned entries make room; leases outlive the cache");
            surviving = cache.resolve(duplicate, {}, error);
            expect(surviving != nullptr, error);
            expect(!cached.existsAsFile());
            if (!surviving)
                return;
            cached = *surviving;
            expectEquals(cached.loadFileAsString(), other);
        }
        expect(cached.existsAsFile());
        surviving.reset();
        expect(!cached.existsAsFile() && !cached.getParentDirectory().exists());

        beginTest("Reject over-budget entries, cancelled work and stale archive revisions");
        ZipPreviewCache limited(64, 32);
        expect(!limited.resolve(kick, {}, error) && error.contains("limit"));
        std::stop_source cancelled;
        cancelled.request_stop();
        expect(!limited.resolve(duplicate, cancelled.get_token(), error));
        expect(pack.getFile().replaceWithText("replacement"));
        expect(!limited.resolve(duplicate, {}, error) && error.contains("changed"));
        expect(readZipFolder(pack.getFile(), {}, {}).error.isNotEmpty());
    }
};
ZipSamplesTests zipSamplesTests;
}
}
