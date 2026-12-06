#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <functional>
#include <memory>

namespace wavecrate
{
class EditSession final
{
public:
    enum class State { empty, loading, ready, busy, error };
    enum class FadeDirection { in, out };
    enum class FadeShape { linear, equalPower };

    struct Snapshot
    {
        State state = State::empty;
        juce::File source;
        juce::File auditionFile;
        std::shared_ptr<const juce::File> auditionLease;
        juce::String message;
        juce::int64 totalFrames = 0;
        double sampleRate = 0.0;
        unsigned int channels = 0;
        unsigned int bitDepth = 0;
        bool floatingPoint = false;
        bool canUndo = false;
        bool canRedo = false;
        bool hasEdits = false;
        bool needsExport = false;
        juce::File lastExport;
    };

    EditSession();
    ~EditSession();

    void loadFile(const juce::File& file, std::shared_ptr<const juce::File> lease = {});
    // Empty ranges target the whole sample. Gain is applied to all channels,
    // with hard clipping at full scale. Failed/cancelled edits leave history intact.
    void applyGain(juce::Range<juce::int64> frames, double decibels);
    // Linked-channel peak normalisation of the current edited audio.
    // Targets -60 to 0 dBFS; silent audio is unchanged.
    void normalisePeak(juce::Range<juce::int64> frames, double targetDecibels);
    void applyReverse(juce::Range<juce::int64> frames);
    // Span the selection (or whole sample) with linked-channel 0/1 endpoints.
    // A one-frame range is unchanged.
    void applyFade(juce::Range<juce::int64> frames, FadeDirection direction, FadeShape shape);
    // Keep only the non-empty selection, rebasing the retained audio to frame zero.
    void cropToSelection(juce::Range<juce::int64> frames);
    // Whole-sample trim; padding is retained on both ends. All-silent audio is unchanged.
    void trimSilence(double thresholdDecibels, double paddingMilliseconds);
    void removeDcOffset(juce::Range<juce::int64> frames = {});
    void invertPolarity(juce::Range<juce::int64> frames = {});
    void undo();
    void redo();
    void discard();
    // Preserve source rate, channels, bit depth and PCM/float encoding.
    // Never replace an existing destination, including the original.
    void exportTo(const juce::File& destination, juce::Range<juce::int64> frames = {});
    void cancel();
    Snapshot getSnapshot() const;

    std::function<void()> onStateChanged;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EditSession)
};
}
