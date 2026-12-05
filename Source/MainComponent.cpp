#include "MainComponent.h"
#include "BrowserSettings.h"
#include "PreviewCommands.h"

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
    browser.onStopRequested = [this] { stopPlayback(); };

    desktop.onPlayRequested = [this] { playSelection(); };
    desktop.onStopRequested = [this] { stopPlayback(); };
    desktop.onSeekRequested = [this](juce::int64 frame)
    {
        audioPreview.seekToFrame(frame);
        updatePreview();
    };
    desktop.onSelectionChanged = [this](juce::Range<juce::int64> frames)
    {
        audioPreview.setRegion(frames);
        updatePreview();
    };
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
    startTimerHz(10);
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
    desktop.onPlayRequested = {};
    desktop.onStopRequested = {};
    desktop.onSeekRequested = {};
    desktop.onSelectionChanged = {};
    desktop.onLoopToggled = {};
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
    if (key.getModifiers().isCtrlDown() && (key.isKeyCode('O') || key.isKeyCode('o')))
    {
        desktop.showFolderChooser();
        return true;
    }
    if (key == juce::KeyPress::escapeKey)
    {
        stopPlayback();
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
    if (preparing || zipError.isNotEmpty())
    {
        snapshot.state = preparing ? AudioPreview::State::loading : AudioPreview::State::error;
        snapshot.message = preparing ? "Preparing " + selectedEntry->path + "..." : zipError;
        snapshot.playRequested = pendingPlay;
    }
    else if (selectedEntry && snapshot.sampleRate > 0)
        desktop.getSamples().setArchiveMetadata(*selectedEntry, snapshot.durationSeconds, snapshot.sampleRate,
                                               snapshot.channels, snapshot.bitDepth);
    desktop.updatePreview(snapshot);
}

void MainComponent::updateWaveform()
{
    auto snapshot = waveformData.getSnapshot();
    if (preparing || zipError.isNotEmpty())
    {
        snapshot.state = preparing ? WaveformData::State::loading : WaveformData::State::error;
        snapshot.message = preparing ? "Preparing " + selectedEntry->path + "..." : zipError;
    }
    desktop.updateWaveform(snapshot);
}

void MainComponent::selectSource(const SampleSource& source)
{
    cancelZip.request_stop();
    zipWorker.removeAllJobs(false, 0);
    selectedEntry = source.entry;
    preparing = selectedEntry.has_value();
    pendingPlay = false;
    zipError.clear();
    audioPreview.loadFile(source.local);
    waveformData.loadFile(source.local);
    updateWaveform();
    updatePreview();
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
                audioPreview.loadFile(*file, file);
                waveformData.loadFile(*file, file);
                if (pendingPlay)
                    audioPreview.play();
            }
            pendingPlay = false;
            updateWaveform();
            updatePreview();
        });
    });
}

void MainComponent::playSelection()
{
    if (preparing)
        pendingPlay = true;
    else
        audioPreview.play();
    updatePreview();
    desktop.getSamples().focusList();
}

void MainComponent::stopPlayback()
{
    pendingPlay = false;
    audioPreview.stop();
    updatePreview();
    desktop.getSamples().focusList();
}

void MainComponent::togglePlayback()
{
    if (preparing)
        pendingPlay = !pendingPlay;
    else
        togglePreview(audioPreview);
    updatePreview();
    desktop.getSamples().focusList();
}
}
