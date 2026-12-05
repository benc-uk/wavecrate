#pragma once

#include "AudioPreview.h"
#include "DesktopLayout.h"
#include "WaveformData.h"

namespace wavecrate
{
class MainComponent final : public juce::Component,
                            private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint(juce::Graphics& graphics) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    void timerCallback() override;
    void updatePreview();
    void updateWaveform();
    void selectSource(const SampleSource& source);
    void playSelection();
    void stopPlayback();
    void togglePlayback();

    ZipPreviewCache zipCache;
    juce::ThreadPool zipWorker { 1 };
    std::stop_source cancelZip;
    std::optional<ZipEntry> selectedEntry;
    juce::String zipError;
    bool preparing = false, pendingPlay = false;
    AudioPreview audioPreview;
    WaveformData waveformData;
    DesktopLayout desktop;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
}
