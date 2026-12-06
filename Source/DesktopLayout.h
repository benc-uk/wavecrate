#pragma once

#include "AudioPreview.h"
#include "EditSession.h"
#include "SampleBrowser.h"
#include "WaveformData.h"

#include <functional>

namespace wavecrate
{
class DesktopLayout final : public juce::Component
{
public:
    explicit DesktopLayout(const juce::File& settingsFile = {});
    ~DesktopLayout() override;

    SampleBrowser& getSamples();
    void showFolderChooser();
    void showSampleMenu();
    void showViewMenu();
    bool folderBrowserHasFocus() const;
    bool zoomToSelection();
    void clearSelection();
    void updatePreview(const AudioPreview::Snapshot& snapshot);
    void updateWaveform(const WaveformData::Snapshot& snapshot, bool preserveNavigation = false);
    void updateEditing(const EditSession::Snapshot& snapshot);
    void paint(juce::Graphics& graphics) override;
    void resized() override;

    std::function<void()> onPlayRequested;
    std::function<void()> onStopRequested;
    std::function<void(juce::int64)> onSeekRequested;
    std::function<void(juce::Range<juce::int64>)> onSelectionChanged;
    std::function<void(bool)> onLoopToggled;
    std::function<void(double)> onGainRequested;
    std::function<void(double)> onNormaliseRequested;
    std::function<void()> onReverseRequested;
    std::function<void()> onCropRequested;
    std::function<void(double, double)> onTrimSilenceRequested;
    std::function<void()> onRemoveDcOffsetRequested;
    std::function<void()> onInvertPolarityRequested;
    std::function<void(EditSession::FadeDirection, EditSession::FadeShape)> onFadeRequested;
    std::function<void()> onUndoRequested;
    std::function<void()> onRedoRequested;
    std::function<void()> onDiscardRequested;
    std::function<void()> onExportRequested;
    std::function<void()> onCancelEditRequested;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
