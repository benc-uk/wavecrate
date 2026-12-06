#pragma once

#include "AudioPreview.h"
#include "DesktopLayout.h"
#include "WaveformData.h"

#include <cstdint>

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
    void requestClose(std::function<void()> close);

private:
    void timerCallback() override;
    void updatePreview();
    void updateWaveform();
    void selectSource(const SampleSource& source);
    void playSelection();
    void stopPlayback();
    void clearSelectionAndStopPlayback();
    void togglePlayback();
    void updateEditing();
    void changeEdit(std::function<void()> operation);
    void discardEdits();
    void showExportChooser();

    ZipPreviewCache zipCache;
    juce::ThreadPool zipWorker { 1 };
    std::stop_source cancelZip;
    std::optional<ZipEntry> selectedEntry;
    juce::String zipError;
    bool preparing = false, pendingPlay = false;
    AudioPreview audioPreview;
    WaveformData waveformData;
    EditSession editSession;
    DesktopLayout desktop;
    juce::File auditionFile;
    juce::Range<juce::int64> editRegion;
    bool refreshingEdit = false, restorePreviewRegion = false, confirmingDiscard = false;
    bool pendingEditPlay = false;
    std::uint64_t sourceRevision = 0;
    std::unique_ptr<juce::FileChooser> exportChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
}
