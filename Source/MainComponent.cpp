#include "MainComponent.h"
#include "BrowserSettings.h"
#include "PreviewCommands.h"

#include <utility>

namespace wavecrate
{
MainComponent::MainComponent() : desktop(BrowserSettings::defaultFile())
{
    setName("WaveCrate sample browser");
    setOpaque(true);
    addAndMakeVisible(desktop);
    auto& browser = desktop.getSamples();
    browser.onSelectionChanged = [this](const SampleSource& source) { selectSource(source); };
    browser.onPlayRequested = [this] { playSelection(); };
    browser.onTogglePlaybackRequested = [this] { togglePlayback(); };
    browser.onStopRequested = [this] { clearSelectionAndStopPlayback(); };

    desktop.onPlayRequested = [this] { playSelection(); };
    desktop.onStopRequested = [this] { stopPlayback(); };
    desktop.onSeekRequested = [this](juce::int64 frame)
    {
        audioPreview.seekToFrame(frame);
        updatePreview();
    };
    desktop.onSelectionChanged = [this](juce::Range<juce::int64> frames)
    {
        editRegion = frames;
        audioPreview.setRegion(frames);
        updatePreview();
    };
    desktop.onGainRequested = [this](double decibels)
    {
        changeEdit([this, decibels] { editSession.applyGain(editRegion, decibels); });
    };
    desktop.onNormaliseRequested = [this](double targetDecibels)
    {
        changeEdit([this, targetDecibels] { editSession.normalisePeak(editRegion, targetDecibels); });
    };
    desktop.onReverseRequested = [this] { changeEdit([this] { editSession.applyReverse(editRegion); }); };
    desktop.onCropRequested = [this] { changeEdit([this] { editSession.cropToSelection(editRegion); }); };
    desktop.onTrimSilenceRequested = [this](double threshold, double padding)
    {
        changeEdit([this, threshold, padding] { editSession.trimSilence(threshold, padding); });
    };
    desktop.onRemoveDcOffsetRequested = [this] { changeEdit([this] { editSession.removeDcOffset(editRegion); }); };
    desktop.onInvertPolarityRequested = [this] { changeEdit([this] { editSession.invertPolarity(editRegion); }); };
    desktop.onFadeRequested = [this](EditSession::FadeDirection direction, EditSession::FadeShape shape)
    {
        changeEdit([this, direction, shape] { editSession.applyFade(editRegion, direction, shape); });
    };
    desktop.onUndoRequested = [this] { changeEdit([this] { editSession.undo(); }); };
    desktop.onRedoRequested = [this] { changeEdit([this] { editSession.redo(); }); };
    desktop.onDiscardRequested = [this] { discardEdits(); };
    desktop.onExportRequested = [this] { showExportChooser(); };
    desktop.onCancelEditRequested = [this] { editSession.cancel(); updateEditing(); };
    editSession.onStateChanged = [this] { updateEditing(); };
    desktop.onLoopToggled = [this](bool shouldLoop)
    {
        audioPreview.setLoopEnabled(shouldLoop);
        updatePreview();
        desktop.getSamples().focusList();
    };
    audioPreview.onStateChanged = [this] { updatePreview(); };
    waveformData.onStateChanged = [this]
    {
        updateWaveform();
    };
    desktop.updateWaveform(waveformData.getSnapshot());
    audioPreview.initialiseAudio();
    updatePreview();
    updateEditing();
    setSize(1280, 800);
}

MainComponent::~MainComponent()
{
    stopTimer();
    cancelZip.request_stop();
    zipWorker.removeAllJobs(true, -1);
    auto& browser = desktop.getSamples();
    browser.onSelectionChanged = {};
    browser.onPlayRequested = {};
    browser.onTogglePlaybackRequested = {};
    browser.onStopRequested = {};
    audioPreview.onStateChanged = {};
    waveformData.onStateChanged = {};
    editSession.onStateChanged = {};
    desktop.onPlayRequested = {};
    desktop.onStopRequested = {};
    desktop.onSeekRequested = {};
    desktop.onSelectionChanged = {};
    desktop.onLoopToggled = {};
    desktop.onGainRequested = {};
    desktop.onNormaliseRequested = {};
    desktop.onReverseRequested = {};
    desktop.onCropRequested = {};
    desktop.onTrimSilenceRequested = {};
    desktop.onRemoveDcOffsetRequested = {};
    desktop.onInvertPolarityRequested = {};
    desktop.onFadeRequested = {};
    desktop.onUndoRequested = {};
    desktop.onRedoRequested = {};
    desktop.onDiscardRequested = {};
    desktop.onExportRequested = {};
    desktop.onCancelEditRequested = {};
    editSession.cancel();
    audioPreview.stop();
}

void MainComponent::paint(juce::Graphics& graphics)
{
    graphics.fillAll(desktop.findColour(juce::ResizableWindow::backgroundColourId));
}

void MainComponent::resized()
{
    desktop.setBounds(getLocalBounds());
}

bool MainComponent::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::F10Key
        || (key.getModifiers().isAltDown() && (key.isKeyCode('S') || key.isKeyCode('s'))))
    {
        desktop.showSampleMenu();
        return true;
    }
    if (key.getModifiers().isAltDown() && (key.isKeyCode('V') || key.isKeyCode('v')))
    {
        desktop.showViewMenu();
        return true;
    }
    if (dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr)
        return false;
    if (key.getModifiers().isCtrlDown() && (key.isKeyCode('O') || key.isKeyCode('o')))
    {
        desktop.showFolderChooser();
        return true;
    }
    if (key.getModifiers().isCtrlDown() && (key.isKeyCode('Z') || key.isKeyCode('z')))
    {
        if (key.getModifiers().isShiftDown())
            changeEdit([this] { editSession.redo(); });
        else
            changeEdit([this] { editSession.undo(); });
        return true;
    }
    if (key.getModifiers().isCtrlDown() && (key.isKeyCode('Y') || key.isKeyCode('y')))
    {
        changeEdit([this] { editSession.redo(); });
        return true;
    }
    if (key.getModifiers().isCtrlDown() && (key.isKeyCode('E') || key.isKeyCode('e')))
    {
        showExportChooser();
        return true;
    }
    if (key == juce::KeyPress::escapeKey)
    {
        clearSelectionAndStopPlayback();
        return true;
    }
    if (desktop.folderBrowserHasFocus())
        return false;
    if (key == juce::KeyPress::spaceKey)
    {
        togglePlayback();
        return true;
    }
    if (key == juce::KeyPress::returnKey)
    {
        playSelection();
        return true;
    }
    if (!key.getModifiers().isAnyModifierKeyDown() && (key.isKeyCode('Z') || key.isKeyCode('z')))
        return desktop.zoomToSelection();
    if (!key.getModifiers().isAnyModifierKeyDown() && (key.isKeyCode('L') || key.isKeyCode('l')))
    {
        audioPreview.setLoopEnabled(!audioPreview.getSnapshot().loopEnabled);
        updatePreview();
        return true;
    }
    return false;
}

void MainComponent::timerCallback()
{
    updatePreview();
}

void MainComponent::updatePreview()
{
    auto snapshot = audioPreview.getSnapshot();
    if (restorePreviewRegion && snapshot.state == AudioPreview::State::error)
    {
        restorePreviewRegion = false;
        pendingEditPlay = false;
    }
    if (restorePreviewRegion && snapshot.totalFrames > 0)
    {
        restorePreviewRegion = false;
        audioPreview.setRegion(editRegion);
        if (pendingEditPlay)
        {
            pendingEditPlay = false;
            audioPreview.play();
        }
        snapshot = audioPreview.getSnapshot();
    }
    else if (restorePreviewRegion)
    {
        snapshot.region = editRegion;
        snapshot.playRequested = pendingEditPlay;
    }
    if (preparing || zipError.isNotEmpty())
    {
        snapshot.state = preparing ? AudioPreview::State::loading : AudioPreview::State::error;
        snapshot.message = preparing ? "Preparing " + selectedEntry->path + "..." : zipError;
        snapshot.playRequested = pendingPlay;
    }
    else if (selectedEntry && snapshot.sampleRate > 0 && snapshot.file == auditionFile
             && !editSession.getSnapshot().hasEdits)
        desktop.getSamples().setArchiveMetadata(*selectedEntry, snapshot.durationSeconds, snapshot.sampleRate,
                                               snapshot.channels, snapshot.bitDepth);
    desktop.updatePreview(snapshot);
    const auto refreshRate = snapshot.state == AudioPreview::State::playing ? 60 : 10;
    if (getTimerInterval() != 1000 / refreshRate)
        startTimerHz(refreshRate);
}

void MainComponent::updateWaveform()
{
    auto snapshot = waveformData.getSnapshot();
    if (preparing || zipError.isNotEmpty())
    {
        snapshot.state = preparing ? WaveformData::State::loading : WaveformData::State::error;
        snapshot.message = preparing ? "Preparing " + selectedEntry->path + "..." : zipError;
    }
    desktop.updateWaveform(snapshot, refreshingEdit);
    if (snapshot.state != WaveformData::State::loading)
        refreshingEdit = false;
}

void MainComponent::selectSource(const SampleSource& source)
{
    ++sourceRevision;
    cancelZip.request_stop();
    zipWorker.removeAllJobs(false, 0);
    selectedEntry = source.entry;
    preparing = selectedEntry.has_value();
    pendingPlay = false;
    zipError.clear();
    editRegion = {};
    refreshingEdit = false;
    restorePreviewRegion = false;
    pendingEditPlay = false;
    auditionFile = source.local;
    editSession.loadFile(source.local);
    audioPreview.loadFile(source.local);
    waveformData.loadFile(source.local);
    updateWaveform();
    updateEditing();
    if (!preparing)
        return;
    cancelZip = {};
    const auto token = cancelZip.get_token();
    zipWorker.addJob([this, entry = *selectedEntry, token]
    {
        juce::String error;
        auto file = zipCache.resolve(entry, token, error);
        if (token.stop_requested())
            return;
        juce::MessageManager::callAsync([this, token, file, error]
        {
            if (token.stop_requested() || !desktop.getSamples().isSelected(*selectedEntry))
                return;
            preparing = false;
            zipError = error;
            if (file)
            {
                auditionFile = *file;
                editSession.loadFile(*file, file);
                audioPreview.loadFile(*file, file);
                waveformData.loadFile(*file, file);
                if (pendingPlay)
                    audioPreview.play();
            }
            pendingPlay = false;
            updateWaveform();
            updateEditing();
        });
    });
}

void MainComponent::playSelection()
{
    if (editSession.getSnapshot().state == EditSession::State::busy)
        return;
    if (restorePreviewRegion)
        pendingEditPlay = true;
    else if (preparing)
        pendingPlay = true;
    else
        audioPreview.play();
    updatePreview();
    desktop.getSamples().focusList();
}

void MainComponent::stopPlayback()
{
    pendingPlay = false;
    pendingEditPlay = false;
    audioPreview.stop();
    updatePreview();
    desktop.getSamples().focusList();
}

void MainComponent::clearSelectionAndStopPlayback()
{
    desktop.clearSelection();
    stopPlayback();
}

void MainComponent::togglePlayback()
{
    if (editSession.getSnapshot().state == EditSession::State::busy)
        return;
    if (restorePreviewRegion)
        pendingEditPlay = !pendingEditPlay;
    else if (preparing)
        pendingPlay = !pendingPlay;
    else
        togglePreview(audioPreview);
    updatePreview();
    desktop.getSamples().focusList();
}

void MainComponent::updateEditing()
{
    const auto snapshot = editSession.getSnapshot();
    if (selectedEntry && snapshot.sampleRate > 0.0)
        desktop.getSamples().setArchiveMetadata(*selectedEntry,
            static_cast<double>(snapshot.totalFrames) / snapshot.sampleRate, snapshot.sampleRate,
            snapshot.channels, snapshot.bitDepth);
    if (snapshot.state == EditSession::State::error && snapshot.auditionFile == juce::File()
        && auditionFile != snapshot.source)
    {
        auditionFile = {};
        restorePreviewRegion = false;
        pendingEditPlay = false;
        refreshingEdit = false;
        audioPreview.loadFile({});
        waveformData.loadFile({});
        updateWaveform();
    }
    if (snapshot.state == EditSession::State::ready && snapshot.auditionFile != juce::File()
        && snapshot.auditionFile != auditionFile)
    {
        auditionFile = snapshot.auditionFile;
        refreshingEdit = true;
        restorePreviewRegion = true;
        pendingEditPlay = false;
        audioPreview.loadFile(auditionFile, snapshot.auditionLease);
        waveformData.loadFile(auditionFile, snapshot.auditionLease);
        updateWaveform();
    }
    desktop.updateEditing(snapshot);
    updatePreview();
}

void MainComponent::changeEdit(std::function<void()> operation)
{
    const auto snapshot = editSession.getSnapshot();
    if ((snapshot.state != EditSession::State::ready
         && !(snapshot.state == EditSession::State::error && snapshot.auditionFile != juce::File()))
        || exportChooser != nullptr)
        return;
    stopPlayback();
    operation();
    updateEditing();
}

void MainComponent::discardEdits()
{
    if (confirmingDiscard || !editSession.getSnapshot().hasEdits)
        return;
    confirmingDiscard = true;
    const juce::Component::SafePointer<MainComponent> safe(this);
    juce::AlertWindow::showAsync(juce::MessageBoxOptions()
        .withIconType(juce::MessageBoxIconType::WarningIcon)
        .withTitle("Discard sample edits?")
        .withMessage("Restore the original audio and clear undo/redo? Exported WAVs are kept.")
        .withButton(juce::MessageBoxButtonOptions("Discard", 1).withRole(juce::MessageBoxButtonRole::destroy))
        .withButton(juce::MessageBoxButtonOptions("Cancel", 0).withRole(juce::MessageBoxButtonRole::cancel)
                        .withPreferredAction())
        .withAssociatedComponent(this),
        [safe](int result)
        {
            if (safe == nullptr)
                return;
            safe->confirmingDiscard = false;
            if (result == 1)
                safe->changeEdit([safe] { if (safe != nullptr) safe->editSession.discard(); });
        });
}

void MainComponent::showExportChooser()
{
    const auto snapshot = editSession.getSnapshot();
    if (exportChooser != nullptr || (snapshot.state != EditSession::State::ready
        && !(snapshot.state == EditSession::State::error && snapshot.auditionFile != juce::File())))
        return;
    const auto region = editRegion;
    const auto revision = sourceRevision;
    const auto name = selectedEntry ? selectedEntry->path.fromLastOccurrenceOf("/", false, false).dropLastCharacters(4)
                                    : snapshot.source.getFileNameWithoutExtension();
    const auto folder = selectedEntry ? selectedEntry->archive.getParentDirectory()
                                      : snapshot.source.getParentDirectory();
    const auto destination = folder.getChildFile(name + (region.isEmpty() ? "-edited.wav" : "-selection.wav"));
    exportChooser = std::make_unique<juce::FileChooser>(
        region.isEmpty() ? "Export whole sample to a new WAV" : "Export selection to a new WAV",
        destination, "*.wav", true, false, this);
    const juce::Component::SafePointer<MainComponent> safe(this);
    exportChooser->launchAsync(juce::FileBrowserComponent::saveMode
                              | juce::FileBrowserComponent::canSelectFiles,
        [safe, region, revision](const juce::FileChooser& chooser)
        {
            if (safe == nullptr)
                return;
            const auto file = chooser.getResult();
            if (file != juce::File() && revision == safe->sourceRevision)
            {
                safe->editSession.exportTo(file, region);
                safe->updateEditing();
            }
            else if (file != juce::File())
                juce::Logger::writeToLog("Export cancelled because the selected sample changed.");
            juce::MessageManager::callAsync([safe]
            {
                if (safe != nullptr)
                    safe->exportChooser.reset();
            });
        });
}

void MainComponent::requestClose(std::function<void()> close)
{
    const auto snapshot = editSession.getSnapshot();
    if (!snapshot.needsExport && snapshot.state != EditSession::State::busy)
    {
        close();
        return;
    }
    if (confirmingDiscard)
        return;
    confirmingDiscard = true;
    const juce::Component::SafePointer<MainComponent> safe(this);
    juce::AlertWindow::showAsync(juce::MessageBoxOptions()
        .withIconType(juce::MessageBoxIconType::WarningIcon)
        .withTitle("Quit without exporting?")
        .withMessage("Unexported edits will be discarded and running processing will be cancelled. Original files are unchanged.")
        .withButton(juce::MessageBoxButtonOptions("Discard and quit", 1).withRole(juce::MessageBoxButtonRole::destroy))
        .withButton(juce::MessageBoxButtonOptions("Cancel", 0).withRole(juce::MessageBoxButtonRole::cancel)
                        .withPreferredAction())
        .withAssociatedComponent(this),
        [safe, close = std::move(close)](int result)
        {
            if (safe == nullptr)
                return;
            safe->confirmingDiscard = false;
            if (result == 1)
            {
                safe->editSession.cancel();
                close();
            }
        });
}
}
