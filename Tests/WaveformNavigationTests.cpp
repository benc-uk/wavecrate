#include "DesktopLayout.h"
#include "WaveformView.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

namespace wavecrate
{
namespace
{
WaveformData::Snapshot navigationWaveform(juce::int64 frames = 1024,
                                         juce::int64 framesPerPeak = 16)
{
    auto summary = std::make_shared<WaveformData::Summary>();
    summary->sampleRate = 48000.0;
    summary->totalFrames = frames;
    summary->framesPerPeak = framesPerPeak;
    summary->channels.resize(2);
    for (auto& channel : summary->channels)
        channel.resize(static_cast<std::size_t>((frames - 1) / framesPerPeak + 1),
                       WaveformData::Peak { -0.5f, 0.75f });

    WaveformData::Snapshot snapshot;
    snapshot.state = WaveformData::State::ready;
    snapshot.summary = std::move(summary);
    return snapshot;
}

WaveformData::Snapshot opposingWaveform()
{
    auto snapshot = navigationWaveform(4, 1);
    auto summary = std::make_shared<WaveformData::Summary>(*snapshot.summary);
    std::fill(summary->channels[0].begin(), summary->channels[0].end(),
              WaveformData::Peak { 0.25f, 0.5f });
    std::fill(summary->channels[1].begin(), summary->channels[1].end(),
              WaveformData::Peak { -0.75f, -0.5f });
    snapshot.summary = std::move(summary);
    return snapshot;
}

void setWaveformTestColours(WaveformView& view)
{
    view.setColour(juce::ListBox::backgroundColourId, juce::Colours::white);
    view.setColour(juce::ListBox::outlineColourId, juce::Colours::white);
    view.setColour(juce::Label::textColourId, juce::Colours::black);
}

juce::Image renderWaveform(WaveformView& view)
{
    juce::Image image(juce::Image::RGB, view.getWidth(), view.getHeight(), true);
    juce::Graphics graphics(image);
    view.paint(graphics);
    return image;
}

bool hasWaveformAt(const juce::Image& image, int x, int y)
{
    return image.getPixelAt(x, y).getBrightness() < 0.5f;
}

bool samePixels(const juce::Image& first, const juce::Image& second)
{
    if (first.getBounds() != second.getBounds())
        return false;
    for (int y = 0; y < first.getHeight(); ++y)
        for (int x = 0; x < first.getWidth(); ++x)
            if (first.getPixelAt(x, y) != second.getPixelAt(x, y))
                return false;
    return true;
}

double colourContrast(juce::Colour first, juce::Colour second)
{
    const auto luminance = [](juce::Colour colour)
    {
        const auto linear = [](double value)
        {
            return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(colour.getFloatRed()) + 0.7152 * linear(colour.getFloatGreen())
            + 0.0722 * linear(colour.getFloatBlue());
    };
    const auto a = luminance(first);
    const auto b = luminance(second);
    return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}

template <typename ComponentType>
ComponentType* findComponent(juce::Component& root, const juce::String& name = {})
{
    if (auto* component = dynamic_cast<ComponentType*>(&root);
        component != nullptr && (name.isEmpty() || component->getName() == name))
        return component;
    for (auto* child : root.getChildren())
        if (auto* component = findComponent<ComponentType>(*child, name))
            return component;
    return nullptr;
}

juce::MouseEvent navigationMouse(juce::Component& component, juce::Point<float> position,
                                 int modifiers = juce::ModifierKeys::leftButtonModifier)
{
    return { juce::Desktop::getInstance().getMainMouseSource(), position,
             juce::ModifierKeys(modifiers), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
             &component, &component, juce::Time(), position, juce::Time(), 1, false };
}

juce::ScrollBar* navigationScrollBar(WaveformView& view)
{
    for (auto* child : view.getChildren())
        if (auto* scrollBar = dynamic_cast<juce::ScrollBar*>(child))
            return scrollBar;

    return nullptr;
}

void clickNavigation(WaveformView& view, const juce::MouseEvent& event)
{
    view.mouseDown(event);
    view.mouseUp(event);
}

// The 500 x 200 view plots full-range frames across x = 10 to 490.
float navigationX(juce::int64 frame, juce::int64 frames = 1024)
{
    return 10.0f + 480.0f * static_cast<float>(frame) / static_cast<float>(frames);
}

class WaveformNavigationTests final : public juce::UnitTest
{
public:
    WaveformNavigationTests() : UnitTest("Waveform navigation", "WaveCrate") {}

    void runTest() override
    {
        beginTest("Zoom bounds, fit and summary replacement preserve source-frame ranges");
        {
            WaveformView view;
            view.setSize(500, 200);
            const auto snapshot = navigationWaveform();
            view.setWaveform(snapshot);
            expectRange(view, 0, 1024);
            expect(view.canZoomIn() && !view.canZoomOut());
            view.zoomIn();
            expectRange(view, 256, 768);
            view.setWaveform(snapshot);
            view.setSize(700, 240);
            view.setPlaybackPosition(100.0);
            expectRange(view, 256, 768);
            for (int index = 0; index < 12; ++index)
                view.zoomIn();
            expectEquals(view.getVisibleFrameRange().getLength(), juce::int64(16));
            expect(!view.canZoomIn() && view.canZoomOut());
            for (int index = 0; index < 12; ++index)
                view.zoomOut();
            expectRange(view, 0, 1024);
            view.zoomIn();
            view.fitToWindow();
            expectRange(view, 0, 1024);
            view.zoomIn();
            view.setWaveform(navigationWaveform(7, 16));
            expectRange(view, 0, 7);
            expect(!view.canZoomIn() && !view.canZoomOut());
            constexpr juce::int64 largeFrames = (juce::int64(1) << 40) + 7;
            view.setWaveform(navigationWaveform(largeFrames, (largeFrames - 1) / 64 + 1));
            view.zoomIn();
            expectEquals(view.getVisibleFrameRange().getLength(), largeFrames / 2);
            view.fitToWindow();
            expectRange(view, 0, largeFrames);
            view.setWaveform({});
            expectRange(view, 0, 0);
            expect(!view.canZoomIn() && !view.canZoomOut());
        }

        beginTest("Edited waveform replacement keeps navigation only for compatible audio");
        {
            WaveformView view;
            view.setSize(500, 200);
            view.setWaveform(navigationWaveform());
            view.zoomIn();
            view.setSelection({ 300, 400 });
            int callbacks = 0;
            view.onSelectionChanged = [&](juce::Range<juce::int64>) { ++callbacks; };
            view.setWaveform(navigationWaveform(), true);
            expectRange(view, 256, 768);
            expectSelection(view, 300, 400);
            view.setWaveform(navigationWaveform(2048), true);
            expectRange(view, 0, 2048);
            expectSelection(view, 0, 0);
            expectEquals(callbacks, 0);

            DesktopLayout layout;
            auto* display = findComponent<WaveformView>(layout);
            expect(display != nullptr);
            if (display == nullptr)
                return;
            layout.updateWaveform(navigationWaveform());
            AudioPreview::Snapshot preview;
            preview.region = { 300, 400 };
            layout.updatePreview(preview);
            layout.updateWaveform(navigationWaveform());
            display->zoomIn();
            WaveformData::Snapshot loading;
            loading.state = WaveformData::State::loading;
            layout.updateWaveform(loading, true);
            expectSelection(*display, 300, 400);
            expect(!display->isEnabled());
            layout.updateWaveform(navigationWaveform(), true);
            expectRange(*display, 256, 768);
            expectSelection(*display, 300, 400);
            expect(display->isEnabled());
        }

        beginTest("Zoom to selection preserves regions and respects overview resolution");
        {
            WaveformView view;
            view.setSize(500, 200);
            int selectionCount = 0;
            int seekCount = 0;
            view.onSelectionChanged = [&](juce::Range<juce::int64>) { ++selectionCount; };
            view.onSeekRequested = [&](juce::int64) { ++seekCount; };
            expect(!view.canZoomToSelection());
            view.zoomToSelection();
            expectRange(view, 0, 0);
            view.setWaveform(navigationWaveform());
            view.zoomIn();
            expect(!view.canZoomToSelection());
            view.zoomToSelection();
            expectRange(view, 256, 768);
            view.setSelection({ 64, 192 });
            expect(view.canZoomToSelection());
            view.zoomToSelection();
            expectRange(view, 64, 192);
            expectSelection(view, 64, 192);
            view.zoomToSelection();
            expectRange(view, 64, 192);
            view.fitToWindow();
            expectRange(view, 0, 1024);
            expectSelection(view, 64, 192);

            view.setSelection({ 500, 501 });
            view.zoomToSelection();
            expectRange(view, 493, 509);
            expectSelection(view, 500, 501);
            expect(!view.canZoomIn());
            view.setSelection({ 0, 1 });
            view.zoomToSelection();
            expectRange(view, 0, 16);
            view.setSelection({ 1023, 1024 });
            view.zoomToSelection();
            expectRange(view, 1008, 1024);
            view.setSelection({ 0, 1024 });
            view.zoomToSelection();
            expectRange(view, 0, 1024);

            constexpr juce::int64 largeFrames = (juce::int64(1) << 40) + 7;
            const auto large = navigationWaveform(largeFrames, (largeFrames - 1) / 64 + 1);
            view.setWaveform(large);
            view.setSelection({ largeFrames - 1000, largeFrames });
            view.zoomToSelection();
            expectRange(view, largeFrames - large.summary->framesPerPeak, largeFrames);
            expectSelection(view, largeFrames - 1000, largeFrames);
            view.setWaveform({});
            expect(!view.canZoomToSelection());
            view.zoomToSelection();
            expectRange(view, 0, 0);
            expectEquals(selectionCount, 0);
            expectEquals(seekCount, 0);
        }

        beginTest("Right drag pans from the press position without seeking or changing selection");
        {
            WaveformView view;
            view.setSize(500, 200);
            view.setWaveform(navigationWaveform());
            view.setSelection({ 300, 700 });
            int selectionCount = 0;
            int seekCount = 0;
            view.onSelectionChanged = [&](juce::Range<juce::int64>) { ++selectionCount; };
            view.onSeekRequested = [&](juce::int64) { ++seekCount; };
            const auto rightButton = juce::ModifierKeys::rightButtonModifier;
            view.mouseDown(navigationMouse(view, { 250.0f, 100.0f }, rightButton));
            view.mouseDrag(navigationMouse(view, { 370.0f, 100.0f }, rightButton));
            view.mouseUp(navigationMouse(view, { 370.0f, 100.0f }, 0));
            expectRange(view, 0, 1024);

            view.zoomIn();
            view.mouseDown(navigationMouse(view, { 250.0f, 100.0f }, rightButton));
            expect(view.getMouseCursor() == juce::MouseCursor::DraggingHandCursor);
            view.mouseDrag(navigationMouse(view, { 370.0f, 100.0f }, rightButton));
            expectRange(view, 128, 640);
            view.mouseDrag(navigationMouse(view, { 370.0f, 180.0f }, rightButton));
            expectRange(view, 128, 640);
            view.mouseDrag(navigationMouse(view, { 130.0f, 100.0f }, rightButton));
            expectRange(view, 384, 896);
            view.mouseDrag(navigationMouse(view, { 1250.0f, 100.0f }, rightButton));
            expectRange(view, 0, 512);
            view.mouseDrag(navigationMouse(view, { -750.0f, 100.0f }, rightButton));
            expectRange(view, 512, 1024);
            auto* scrollBar = navigationScrollBar(view);
            expect(scrollBar != nullptr);
            if (scrollBar != nullptr)
            {
                expectEquals(scrollBar->getCurrentRangeStart(), 512.0);
                expectEquals(scrollBar->getCurrentRangeSize(), 512.0);
            }
            view.mouseDrag(navigationMouse(view, { 370.0f, 100.0f }, 0));
            expectRange(view, 512, 1024);
            view.mouseUp(navigationMouse(view, { -750.0f, 100.0f }, 0));
            expect(view.getMouseCursor() == juce::MouseCursor::NormalCursor);
            view.mouseDrag(navigationMouse(view, { 250.0f, 100.0f }, rightButton));
            expectRange(view, 512, 1024);
            expectSelection(view, 300, 700);

            view.mouseDown(navigationMouse(view, { 0.0f, 0.0f }, rightButton));
            view.mouseDrag(navigationMouse(view, { 370.0f, 100.0f }, rightButton));
            view.mouseUp(navigationMouse(view, { 370.0f, 100.0f }, 0));
            expectRange(view, 512, 1024);
            view.mouseDown(navigationMouse(view, { 250.0f, 100.0f }, rightButton));
            view.setWaveform(navigationWaveform(128, 16));
            view.mouseDrag(navigationMouse(view, { 370.0f, 100.0f }, rightButton));
            view.mouseUp(navigationMouse(view, { 370.0f, 100.0f }, 0));
            expectRange(view, 0, 128);
            expectEquals(selectionCount, 0);
            expectEquals(seekCount, 0);
        }

        beginTest("Wheel anchor, panning and scrollbar use one clamped viewport");
        {
            WaveformView view;
            view.setSize(500, 200);
            view.setWaveform(navigationWaveform());
            auto* scrollBar = navigationScrollBar(view);
            expect(scrollBar != nullptr);
            if (scrollBar == nullptr)
                return;
            expect(!scrollBar->isVisible() && !scrollBar->isEnabled());
            const juce::Point<float> pointer(view.getWidth() * 0.25f, view.getHeight() * 0.5f);
            juce::int64 clickedFrame = -1;
            view.onSeekRequested = [&](juce::int64 frame) { clickedFrame = frame; };
            clickNavigation(view, navigationMouse(view, pointer));
            const auto anchorFrame = clickedFrame;
            juce::MouseWheelDetails wheel {};
            wheel.deltaY = 0.25f;
            view.mouseWheelMove(navigationMouse(view, pointer, 0), wheel);
            expectEquals(view.getVisibleFrameRange().getLength(), juce::int64(512));
            clickNavigation(view, navigationMouse(view, pointer));
            expect(std::abs(clickedFrame - anchorFrame) <= 1, "Wheel zoom must retain the pointer's frame");
            expect(scrollBar->isVisible() && scrollBar->isEnabled());
            const auto start = view.getVisibleFrameRange().getStart();
            wheel.deltaY = -0.25f;
            view.mouseWheelMove(navigationMouse(view, pointer, juce::ModifierKeys::shiftModifier), wheel);
            expectEquals(view.getVisibleFrameRange().getStart(), start + 128);
            expectEquals(view.getVisibleFrameRange().getLength(), juce::int64(512));
            wheel.deltaX = -0.25f;
            wheel.deltaY = 0.01f;
            view.mouseWheelMove(navigationMouse(view, pointer, 0), wheel);
            expectEquals(view.getVisibleFrameRange().getStart(), start + 256);
            scrollBar->scrollToBottom(juce::sendNotificationSync);
            expectRange(view, 512, 1024);
            wheel.deltaX = -10.0f;
            view.mouseWheelMove(navigationMouse(view, pointer, 0), wheel);
            expectRange(view, 512, 1024);
            wheel.deltaX = 10.0f;
            view.mouseWheelMove(navigationMouse(view, pointer, 0), wheel);
            expectRange(view, 0, 512);
            expectEquals(scrollBar->getCurrentRangeStart(), 0.0);
            expectEquals(scrollBar->getCurrentRangeSize(), 512.0);
            scrollBar->setCurrentRangeStart(128.0);
            view.setWaveform(navigationWaveform(128, 16));
            scrollBar->handleUpdateNowIfNeeded();
            expectRange(view, 0, 128);
            expect(!scrollBar->isVisible() && !scrollBar->isEnabled());
            view.zoomIn();
            scrollBar->setCurrentRangeStart(0.0);
        }

        beginTest("Clicks map the visible range and ignore non-plot or unavailable waveforms");
        {
            WaveformView view;
            view.setSize(500, 200);
            view.setWaveform(navigationWaveform());
            const auto centre = view.getLocalBounds().toFloat().getCentre();
            int seekCount = 0;
            juce::int64 clickedFrame = -1;
            view.onSeekRequested = [&](juce::int64 frame)
            {
                ++seekCount;
                clickedFrame = frame;
            };
            clickNavigation(view, navigationMouse(view, centre));
            expectEquals(clickedFrame, juce::int64(512));
            view.zoomIn();
            auto* scrollBar = navigationScrollBar(view);
            expect(scrollBar != nullptr);
            if (scrollBar == nullptr)
                return;
            scrollBar->scrollToBottom(juce::sendNotificationSync);
            clickNavigation(view, navigationMouse(view, centre));
            expectEquals(clickedFrame, juce::int64(768));
            expectEquals(seekCount, 2);
            clickNavigation(view, navigationMouse(view, centre, juce::ModifierKeys::rightButtonModifier));
            clickNavigation(view, navigationMouse(view, { 0.0f, 0.0f }));
            clickNavigation(view, navigationMouse(view, scrollBar->getBounds().toFloat().getCentre()));
            clickNavigation(view, navigationMouse(*scrollBar, scrollBar->getLocalBounds().toFloat().getCentre())
                                      .getEventRelativeTo(&view));
            expectEquals(seekCount, 2);
            for (auto state : { WaveformData::State::empty, WaveformData::State::loading,
                                WaveformData::State::error, WaveformData::State::ready })
            {
                WaveformData::Snapshot unavailable;
                unavailable.state = state;
                view.setWaveform(unavailable);
                clickNavigation(view, navigationMouse(view, centre));
                expectEquals(seekCount, 2);
            }
            auto invalid = navigationWaveform();
            invalid.summary = std::make_shared<WaveformData::Summary>();
            view.setWaveform(invalid);
            clickNavigation(view, navigationMouse(view, centre));
            expectEquals(seekCount, 2);
            view.setWaveform(navigationWaveform(1, 16));
            clickNavigation(view, navigationMouse(view, centre));
            expectEquals(clickedFrame, juce::int64(0));
            expectEquals(seekCount, 3);
        }

        beginTest("Dragging creates a normalised, clamped selection reported once on release");
        {
            WaveformView view;
            view.setSize(500, 200);
            view.setWaveform(navigationWaveform());
            int seekCount = 0;
            int selectionCount = 0;
            juce::Range<juce::int64> reported(-1, -1);
            view.onSeekRequested = [&](juce::int64) { ++seekCount; };
            view.onSelectionChanged = [&](juce::Range<juce::int64> frames)
            {
                ++selectionCount;
                reported = frames;
            };
            const auto y = 100.0f;
            view.mouseDown(navigationMouse(view, { navigationX(768), y }));
            view.mouseDrag(navigationMouse(view, { navigationX(768) + 2.0f, y }));
            expect(view.getSelection().isEmpty(), "Movement under the click distance must not select");
            view.mouseDrag(navigationMouse(view, { navigationX(256), y }));
            expectSelection(view, 256, 768);
            view.mouseDrag(navigationMouse(view, { -40.0f, y }));
            expectSelection(view, 0, 768);
            view.mouseDrag(navigationMouse(view, { 600.0f, y }));
            expectSelection(view, 768, 1024);
            view.mouseDrag(navigationMouse(view, { navigationX(768), y }));
            expectSelection(view, 768, 769);
            expectEquals(selectionCount, 0);
            view.mouseUp(navigationMouse(view, { navigationX(768), y }));
            expectEquals(selectionCount, 1);
            expectEquals(seekCount, 0);
            expect(reported == juce::Range<juce::int64>(768, 769));

            view.mouseDown(navigationMouse(view, { navigationX(512), y }));
            view.mouseDrag(navigationMouse(view, { 57.0625f, y }));
            expectSelection(view, 100, 512);
            view.mouseDrag(navigationMouse(view, { 57.15625f, y }));
            expectSelection(view, 101, 512);
            view.mouseUp(navigationMouse(view, { 57.15625f, y }));
            expectEquals(selectionCount, 2);
            expect(reported == juce::Range<juce::int64>(101, 512));
        }

        beginTest("Dragging near a selection boundary adjusts it and boundaries may cross");
        {
            WaveformView view;
            view.setSize(500, 200);
            view.setWaveform(navigationWaveform());
            int selectionCount = 0;
            juce::Range<juce::int64> reported;
            view.onSelectionChanged = [&](juce::Range<juce::int64> frames)
            {
                ++selectionCount;
                reported = frames;
            };
            view.setSelection({ 256, 768 });
            expectEquals(selectionCount, 0);
            const auto y = 100.0f;
            view.mouseMove(navigationMouse(view, { navigationX(256) + 3.0f, y }, 0));
            expect(view.getMouseCursor() == juce::MouseCursor::LeftRightResizeCursor);
            view.mouseMove(navigationMouse(view, { navigationX(512), y }, 0));
            expect(view.getMouseCursor() == juce::MouseCursor::NormalCursor);

            view.mouseDown(navigationMouse(view, { navigationX(256) + 3.0f, y }));
            view.mouseDrag(navigationMouse(view, { navigationX(512), y }));
            expectSelection(view, 512, 768);
            view.mouseDrag(navigationMouse(view, { navigationX(1024), y }));
            expectSelection(view, 768, 1024);
            view.mouseUp(navigationMouse(view, { navigationX(1024), y }));
            expectEquals(selectionCount, 1);
            expect(reported == juce::Range<juce::int64>(768, 1024));

            view.mouseDown(navigationMouse(view, { navigationX(1024) - 4.0f, y }));
            view.mouseDrag(navigationMouse(view, { navigationX(896), y }));
            expectSelection(view, 768, 896);
            view.mouseUp(navigationMouse(view, { navigationX(896), y }));
            expectEquals(selectionCount, 2);
            expect(reported == juce::Range<juce::int64>(768, 896));
        }

        beginTest("Clicks seek and clear an existing selection");
        {
            WaveformView view;
            view.setSize(500, 200);
            view.setWaveform(navigationWaveform());
            int seekCount = 0;
            int selectionCount = 0;
            juce::int64 clickedFrame = -1;
            juce::Range<juce::int64> reported(-1, -1);
            view.onSeekRequested = [&](juce::int64 frame)
            {
                ++seekCount;
                clickedFrame = frame;
            };
            view.onSelectionChanged = [&](juce::Range<juce::int64> frames)
            {
                ++selectionCount;
                reported = frames;
            };
            const auto y = 100.0f;
            view.setSelection({ 256, 768 });
            clickNavigation(view, navigationMouse(view, { navigationX(512), y }));
            expect(view.getSelection().isEmpty());
            expectEquals(selectionCount, 1);
            expect(reported.isEmpty());
            expectEquals(seekCount, 1);
            expectEquals(clickedFrame, juce::int64(512));

            view.mouseDown(navigationMouse(view, { navigationX(256), y }));
            view.mouseDrag(navigationMouse(view, { navigationX(256) + 2.0f, y + 1.0f }));
            view.mouseUp(navigationMouse(view, { navigationX(256) + 2.0f, y + 1.0f }));
            expectEquals(seekCount, 2);
            expectEquals(clickedFrame, juce::int64(256));
            expectEquals(selectionCount, 1);
        }

        beginTest("Selections are clamped and new waveforms clear them without callbacks");
        {
            WaveformView view;
            view.setSize(500, 200);
            int selectionCount = 0;
            view.onSelectionChanged = [&](juce::Range<juce::int64>) { ++selectionCount; };
            view.setSelection({ 0, 10 });
            expect(view.getSelection().isEmpty(), "A selection needs a valid waveform");
            const auto snapshot = navigationWaveform();
            view.setWaveform(snapshot);
            view.setSelection({ -10, 2000 });
            expectSelection(view, 0, 1024);
            view.setSelection({ 2000, 3000 });
            expect(view.getSelection().isEmpty());
            view.setSelection({ 5, 5 });
            expect(view.getSelection().isEmpty());
            view.setSelection({ 100, 200 });
            view.setWaveform(snapshot);
            view.zoomIn();
            expectSelection(view, 100, 200);
            view.setWaveform(navigationWaveform());
            expect(view.getSelection().isEmpty());
            view.setSelection({ 100, 200 });
            WaveformData::Snapshot loading;
            loading.state = WaveformData::State::loading;
            view.setWaveform(loading);
            expect(view.getSelection().isEmpty());
            view.setWaveform(snapshot);
            view.setSelection({ 100, 200 });
            view.clearSelection();
            expect(view.getSelection().isEmpty());

            const auto y = 100.0f;
            view.mouseDown(navigationMouse(view, { navigationX(256), y }));
            view.mouseDrag(navigationMouse(view, { navigationX(768), y }));
            expectSelection(view, 256, 768);
            view.setWaveform(navigationWaveform());
            view.mouseUp(navigationMouse(view, { navigationX(768), y }));
            expect(view.getSelection().isEmpty());
            expectEquals(selectionCount, 0);
        }

        beginTest("Combined and separate views retain both channels and leave mono unchanged");
        {
            WaveformView view;
            view.setSize(500, 200);
            setWaveformTestColours(view);
            view.setWaveform(opposingWaveform());
            view.setPlaybackPosition(-1.0);
            const auto combined = renderWaveform(view);
            expect(hasWaveformAt(combined, 250, 60), "Combined view must retain the positive channel");
            expect(hasWaveformAt(combined, 250, 165), "Combined view must retain the negative channel");
            expect(!hasWaveformAt(combined, 250, 35));
            expect(!hasWaveformAt(combined, 250, 180));

            view.setChannelDisplayMode(WaveformView::ChannelDisplayMode::separate);
            const auto separate = renderWaveform(view);
            expect(hasWaveformAt(separate, 250, 35), "The first channel must have its own lane");
            expect(hasWaveformAt(separate, 250, 175), "The second channel must have its own lane");
            expect(!hasWaveformAt(separate, 250, 60));
            expect(!hasWaveformAt(separate, 250, 165));

            view.setChannelDisplayMode(WaveformView::ChannelDisplayMode::combined);
            expect(samePixels(combined, renderWaveform(view)), "Switching back must rebuild the combined view");
            view.zoomIn();
            view.setSelection({ 1, 3 });
            int callbacks = 0;
            view.onSeekRequested = [&](juce::int64) { ++callbacks; };
            view.onSelectionChanged = [&](juce::Range<juce::int64>) { ++callbacks; };
            view.setChannelDisplayMode(WaveformView::ChannelDisplayMode::separate);
            expectRange(view, 1, 3);
            expectSelection(view, 1, 3);
            expectEquals(callbacks, 0);

            view.setWaveform(opposingWaveform());
            view.setPlaybackPosition(-1.0);
            expect(hasWaveformAt(renderWaveform(view), 250, 35),
                   "The display mode must survive a new sample");
            auto mono = opposingWaveform();
            auto monoSummary = std::make_shared<WaveformData::Summary>(*mono.summary);
            monoSummary->channels.resize(1);
            mono.summary = std::move(monoSummary);
            view.setWaveform(mono);
            view.setPlaybackPosition(-1.0);
            const auto monoSeparate = renderWaveform(view);
            view.setChannelDisplayMode(WaveformView::ChannelDisplayMode::combined);
            expect(samePixels(monoSeparate, renderWaveform(view)),
                   "Changing the mode must not alter mono waveforms");
        }

        beginTest("Combined view retains a narrow peak from the second channel");
        {
            auto snapshot = navigationWaveform(4096, 1);
            auto summary = std::make_shared<WaveformData::Summary>(*snapshot.summary);
            for (auto& channel : summary->channels)
                std::fill(channel.begin(), channel.end(), WaveformData::Peak {});
            summary->channels[1][2048] = { -1.0f, -1.0f };
            snapshot.summary = std::move(summary);

            WaveformView view;
            view.setSize(60, 200);
            setWaveformTestColours(view);
            view.setWaveform(snapshot);
            view.setPlaybackPosition(-1.0);
            const auto image = renderWaveform(view);
            expect(hasWaveformAt(image, 30, 170), "A right-channel spike must remain visible when reduced");
            expect(!hasWaveformAt(image, 29, 170));
        }

        beginTest("Cool studio gradients and playhead stay distinct in light and dark themes");
        {
            for (const auto background : { juce::Colours::white, juce::Colour(0xff1c1c1c) })
            {
                WaveformView view;
                view.setSize(500, 200);
                view.setColour(juce::ListBox::backgroundColourId, background);
                view.setWaveform(navigationWaveform(480000, 1000));
                view.setPlaybackPosition(-1.0);
                const auto unmarked = renderWaveform(view);
                const auto upperBackground = unmarked.getPixelAt(4, 4);
                const auto lowerBackground = unmarked.getPixelAt(4, 195);
                expect(std::abs(upperBackground.getBrightness() - lowerBackground.getBrightness()) > 0.02f,
                       "The background must have a subtle visible gradient");
                const auto upperPeak = unmarked.getPixelAt(250, 60);
                const auto centrePeak = unmarked.getPixelAt(250, 100);
                expect(upperPeak.getGreen() > upperPeak.getRed() && upperPeak.getBlue() > upperPeak.getRed(),
                       "The waveform must be teal/cyan rather than neutral grey");
                expect(upperPeak != centrePeak, "The waveform fill must have its own gradient");
                expect(colourContrast(upperPeak, unmarked.getPixelAt(4, 60)) >= 3.0,
                       "The waveform must contrast with the background in both themes");

                view.setSelection({ 120000, 360000 });
                view.setPlaybackPosition(5.0);
                const auto marked = renderWaveform(view);
                const auto amber = [](juce::Colour colour)
                {
                    return colour.getSaturation() > 0.45f && colour.getRed() > colour.getGreen()
                        && colour.getGreen() > colour.getBlue();
                };
                for (const auto y : { 40, 100 })
                {
                    int width = 0;
                    for (int x = 240; x <= 260; ++x)
                        if (amber(marked.getPixelAt(x, y)))
                            ++width;
                    expect(width >= 3, "The amber playhead must be at least 3 px wide over background and selected audio");
                    expect(colourContrast(marked.getPixelAt(250, y), marked.getPixelAt(248, y)) >= 3.0,
                           "The playhead outline must keep the marker distinct over the waveform");
                }
                int headWidth = 0;
                for (int x = 240; x <= 260; ++x)
                    if (amber(marked.getPixelAt(x, 11)))
                        ++headWidth;
                expect(headWidth >= 8, "The playhead must have a wider triangular head");
                const auto handle = marked.getPixelAt(127, 13);
                expect(handle.getBlue() > handle.getRed() && handle.getRed() > handle.getGreen(),
                       "Selection handles must be violet, distinct from the amber playhead");
                expect(marked.getPixelAt(127, 187) == handle,
                       "Larger selection handles must be visible at both ends of each boundary");

                view.setPlaybackPosition(440000.0 / 48000.0);
                expect(amber(renderWaveform(view).getPixelAt(450, 25)),
                       "The playhead must remain visible near the right edge");
                view.zoomIn();
                view.setPlaybackPosition(-1.0);
                const auto withoutCursor = renderWaveform(view);
                view.setPlaybackPosition(0.0);
                expect(samePixels(withoutCursor, renderWaveform(view)),
                       "An offscreen playhead must not leave a marker at the viewport edge");
            }
        }

        beginTest("Position-only animation frames retain the waveform and track the current playback position");
        {
            WaveformView view;
            view.setSize(1280, 300);
            view.setColour(juce::ListBox::backgroundColourId, juce::Colour(0xff1c1c1c));
            view.setWaveform(navigationWaveform(4096, 1));
            view.setChannelDisplayMode(WaveformView::ChannelDisplayMode::separate);
            view.setPlaybackPosition(-1.0);
            const auto unmarked = renderWaveform(view);
            juce::Image frame(juce::Image::RGB, view.getWidth(), view.getHeight(), true, juce::SoftwareImageType());
            double renderMilliseconds = 0.0;
            for (int index = 0; index < 60; ++index)
            {
                const auto position = 64 + index * 24;
                view.setPlaybackPosition(static_cast<double>(position) / 48000.0);
                const auto started = juce::Time::getMillisecondCounterHiRes();
                {
                    juce::Graphics graphics(frame);
                    view.paint(graphics);
                }
                renderMilliseconds += juce::Time::getMillisecondCounterHiRes() - started;
                const auto x = static_cast<int>(std::floor(10.0 + static_cast<double>(position) / 4096.0 * 1260.0));
                const auto cursor = frame.getPixelAt(x, 20);
                expect(cursor.getRed() > cursor.getGreen() && cursor.getGreen() > cursor.getBlue(),
                       "Every animation frame must draw the playhead at the actual transport position");
                expect(frame.getPixelAt(1100, 100) == unmarked.getPixelAt(1100, 100),
                       "Moving the playhead must not change the waveform artwork");
            }
            logMessage("1280 x 300 stereo software rendering: " + juce::String(renderMilliseconds / 60.0, 3)
                       + " ms/frame (60 frames, excluding pixel checks and GPU synchronisation).");
        }

        beginTest("Static waveform artwork refreshes after geometry, source and theme changes");
        {
            WaveformView view;
            auto snapshot = opposingWaveform();
            auto size = juce::Point<int>(500, 200);
            auto background = juce::Colours::white;
            auto border = juce::Colours::white;
            auto mode = WaveformView::ChannelDisplayMode::combined;
            bool zoomed = false;
            const auto configure = [&](WaveformView& target)
            {
                target.setSize(size.x, size.y);
                target.setColour(juce::ListBox::backgroundColourId, background);
                target.setColour(juce::ListBox::outlineColourId, border);
                target.setColour(juce::Label::textColourId, juce::Colours::black);
                target.setWaveform(snapshot);
                target.setChannelDisplayMode(mode);
                if (zoomed)
                    target.zoomIn();
                target.setPlaybackPosition(-1.0);
            };
            const auto expectFreshArtwork = [&]
            {
                WaveformView fresh;
                configure(fresh);
                expect(samePixels(renderWaveform(view), renderWaveform(fresh)),
                       "A previously painted view must match a fresh rendering after invalidation");
            };
            configure(view);
            renderWaveform(view);
            size = { 700, 240 };
            view.setSize(size.x, size.y);
            expectFreshArtwork();
            background = juce::Colour(0xff1c1c1c);
            view.setColour(juce::ListBox::backgroundColourId, background);
            expectFreshArtwork();
            border = juce::Colours::red;
            view.setColour(juce::ListBox::outlineColourId, border);
            expectFreshArtwork();
            mode = WaveformView::ChannelDisplayMode::separate;
            view.setChannelDisplayMode(mode);
            expectFreshArtwork();
            zoomed = true;
            view.zoomIn();
            expectFreshArtwork();
            snapshot = navigationWaveform();
            zoomed = false;
            view.setWaveform(snapshot);
            view.setPlaybackPosition(-1.0);
            expectFreshArtwork();
            snapshot = {};
            snapshot.state = WaveformData::State::loading;
            view.setWaveform(snapshot);
            expectFreshArtwork();
        }

        beginTest("Transport retains playback and selection status without repeating file metadata");
        {
            DesktopLayout layout;
            layout.setSize(1280, 800);
            auto* position = findComponent<juce::Label>(layout, "Playback position");
            expect(findComponent<juce::Label>(layout, "Sample details") == nullptr);
            expect(position != nullptr);
            if (position == nullptr)
                return;

            int callbacks = 0;
            layout.onPlayRequested = [&] { ++callbacks; };
            layout.onStopRequested = [&] { ++callbacks; };
            layout.onSeekRequested = [&](juce::int64) { ++callbacks; };
            layout.onSelectionChanged = [&](juce::Range<juce::int64>) { ++callbacks; };
            layout.onLoopToggled = [&](bool) { ++callbacks; };
            AudioPreview::Snapshot snapshot;
            snapshot.state = AudioPreview::State::ready;
            snapshot.durationSeconds = 125.125;
            snapshot.positionSeconds = 1.0;
            snapshot.sampleRate = 44100.0;
            snapshot.region = { 44100, 88200 };
            snapshot.loopEnabled = true;
            layout.updatePreview(snapshot);
            expect(position->getText().contains("0:01 / 2:05"));
            expect(position->getText().contains("Selection 0:01.000-0:02.000"));
            expect(position->getText().contains("Loop: selection"));
            expectEquals(position->getTooltip(), position->getText());

            snapshot.state = AudioPreview::State::playing;
            snapshot.positionSeconds = 2.5;
            layout.updatePreview(snapshot);
            expect(position->getText().contains("0:02 / 2:05"));

            snapshot.region = {};
            layout.updatePreview(snapshot);
            expect(position->getText().contains("Loop: whole sample"));
            expect(!position->getText().contains("Selection"));
            snapshot.loopEnabled = false;
            layout.updatePreview(snapshot);
            expect(!position->getText().contains("Loop"));
            layout.updatePreview({});
            expectEquals(position->getText(), juce::String("--:-- / --:--"));
            expectEquals(callbacks, 0);
        }

        beginTest("Loop status stays in the transport without adding a waveform reminder");
        {
            DesktopLayout layout;
            layout.setSize(1280, 800);
            layout.updateWaveform(navigationWaveform(480000, 1000));
            auto* view = findComponent<WaveformView>(layout);
            auto* position = findComponent<juce::Label>(layout, "Playback position");
            auto* loop = findComponent<juce::TextButton>(layout, "Loop");
            expect(view != nullptr && position != nullptr && loop != nullptr);
            if (!view || !position || !loop)
                return;
            AudioPreview::Snapshot preview;
            preview.state = AudioPreview::State::ready;
            preview.sampleRate = 48000.0;
            preview.durationSeconds = 10.0;
            preview.positionSeconds = 5.0;
            for (const auto region : { juce::Range<juce::int64>(), juce::Range<juce::int64>(120000, 360000) })
            {
                preview.region = region;
                preview.loopEnabled = false;
                view->setSelection(region);
                layout.updatePreview(preview);
                const auto withoutLoop = renderWaveform(*view);
                preview.loopEnabled = true;
                layout.updatePreview(preview);
                expect(samePixels(withoutLoop, renderWaveform(*view)),
                       "Looping must not add a badge over either the full waveform or a selection");
                expect(loop->getToggleState());
                expect(position->getText().contains(region.isEmpty() ? "Loop: whole sample" : "Loop: selection"));
            }
        }

        beginTest("Clearing selection resets region controls without changing waveform navigation or loop mode");
        {
            DesktopLayout layout;
            layout.setSize(1280, 800);
            layout.updateWaveform(navigationWaveform(480000, 1000));
            auto* view = findComponent<WaveformView>(layout);
            auto* position = findComponent<juce::Label>(layout, "Playback position");
            expect(view != nullptr && position != nullptr);
            if (!view || !position)
                return;
            AudioPreview::Snapshot preview;
            preview.state = AudioPreview::State::playing;
            preview.sampleRate = 48000.0;
            preview.durationSeconds = 10.0;
            preview.positionSeconds = 5.0;
            preview.region = { 48000, 96000 };
            preview.loopEnabled = true;
            layout.updatePreview(preview);
            view->setSelection(preview.region);
            view->zoomIn();
            const auto visible = view->getVisibleFrameRange();
            int selectionChanges = 0, transportChanges = 0;
            layout.onSelectionChanged = [&](juce::Range<juce::int64> region)
            {
                expect(region.isEmpty());
                ++selectionChanges;
            };
            layout.onPlayRequested = [&] { ++transportChanges; };
            layout.onStopRequested = [&] { ++transportChanges; };
            layout.onLoopToggled = [&](bool) { ++transportChanges; };
            layout.clearSelection();
            expect(view->getSelection().isEmpty());
            expect(view->getVisibleFrameRange() == visible);
            expect(!layout.zoomToSelection());
            expect(!position->getText().contains("Selection"));
            expect(position->getText().contains("Loop: whole sample"));
            expectEquals(selectionChanges, 1);
            layout.clearSelection();
            expectEquals(selectionChanges, 1, "Clearing an empty selection must not report another change");
            expectEquals(transportChanges, 0, "The caller owns stopping playback; clearing must not toggle looping");
        }

        beginTest("Waveform and transport use the available pane without a metadata row or blank gap");
        {
            DesktopLayout layout;
            auto* position = findComponent<juce::Label>(layout, "Playback position");
            auto* view = findComponent<WaveformView>(layout);
            auto* transport = findComponent<juce::Toolbar>(layout, "Sample transport");
            expect(position != nullptr && view != nullptr && transport != nullptr);
            if (position == nullptr || view == nullptr || transport == nullptr)
                return;
            for (const auto size : { juce::Point<int>(720, 480), juce::Point<int>(999, 600),
                                    juce::Point<int>(1000, 600), juce::Point<int>(1280, 800) })
            {
                layout.setSize(size.x, size.y);
                auto* pane = view->getParentComponent();
                expect(pane == position->getParentComponent());
                expect(position->getY() >= view->getBottom());
                expect(transport->getY() - view->getBottom() <= 8,
                       "Removing the details row must reclaim its space, not leave a blank strip");
                expect(view->getHeight() >= 89, "The pane must retain its minimum waveform drawing height");
                if (size.x == 1280)
                    expect(view->getHeight() >= 145, "The default waveform height must remain close to 161 px; got "
                                                   + juce::String(view->getHeight()));
                expect(position->getWidth() >= juce::GlyphArrangement::getStringWidth(
                           position->getFont(), "--:-- / --:--") + 10.0f);
                for (auto* child : pane->getChildren())
                {
                    expect(pane->getLocalBounds().contains(child->getBounds()),
                           child->getName() + " must fit inside the waveform pane");
                    expect(child->getWidth() > 0 && child->getHeight() > 0);
                    for (auto* other : pane->getChildren())
                        if (child != other)
                            expect(!child->getBounds().intersects(other->getBounds()),
                                   child->getName() + " must not overlap " + other->getName());
                }
            }
            auto* pane = view->getParentComponent();
            pane->setSize(720, 185);
            expectEquals(view->getHeight(), 89);
            expect(position->getY() >= view->getBottom());
        }

        beginTest("Larger transport text fits without shrinking at normal and minimum window sizes");
        {
            DesktopLayout layout;
            auto* position = findComponent<juce::Label>(layout, "Playback position");
            auto* transport = findComponent<juce::Toolbar>(layout, "Sample transport");
            expect(position != nullptr && transport != nullptr);
            if (!position || !transport)
                return;
            AudioPreview::Snapshot preview;
            preview.state = AudioPreview::State::ready;
            preview.sampleRate = 48000.0;
            preview.durationSeconds = 10.0;
            preview.region = { 48000, 96000 };
            preview.loopEnabled = true;
            layout.updatePreview(preview);
            for (const auto width : { 720, 1280 })
            {
                layout.setSize(width, 800);
                expect(position->getFont().getHeight() >= 16.0f);
                expectEquals(position->getMinimumHorizontalScale(), 1.0f);
                expect(position->getWidth() >= juce::GlyphArrangement::getStringWidth(
                           position->getFont(), position->getText()) + 10.0f,
                       "Selection and loop details must fit at both window sizes");
                expect(width == 720 ? position->getY() >= transport->getBottom()
                                    : position->getY() == transport->getY(),
                       "Only narrow windows should put playback details on a second line");
                for (const auto& caption : { "Open...", "Fit", "Zoom selection", "Loop" })
                {
                    auto* button = findComponent<juce::TextButton>(layout, caption);
                    expect(button != nullptr);
                    if (!button)
                        continue;
                    const auto font = button->getLookAndFeel().getTextButtonFont(*button, button->getHeight());
                    expect(font.getHeight() >= 16.0f);
                    expect(button->getHeight() >= 32);
                    expect(button->getWidth() >= juce::GlyphArrangement::getStringWidth(font, caption) + 12.0f,
                           juce::String(caption) + " must fit at the larger text size");
                }
            }
        }

        beginTest("The Sample menu gates edit commands without blocking browsing");
        {
            DesktopLayout layout;
            layout.setSize(720, 480);
            auto* bar = findComponent<juce::MenuBarComponent>(layout, "Application menu");
            auto* view = findComponent<WaveformView>(layout);
            expect(bar != nullptr && bar->getModel() != nullptr && view != nullptr);
            if (!bar || !bar->getModel() || !view)
                return;
            auto& model = *bar->getModel();
            expectEquals(model.getMenuBarNames().joinIntoString(","), juce::String("Sample,View"));
            expect(bar->getBottom() <= view->getParentComponent()->getY());
            expect(findComponent<juce::Slider>(layout, "Edit gain") == nullptr);
            for (const auto& caption : { "Apply gain", "Undo", "Redo", "Discard", "Export...", "Cancel" })
                expect(findComponent<juce::TextButton>(layout, caption) == nullptr,
                       juce::String(caption) + " must not occupy the waveform pane");
            const auto item = [&](const juce::String& caption)
            {
                const auto menu = model.getMenuForIndex(0, "Sample");
                for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
                    if (it.getItem().text == caption)
                        return it.getItem();
                return juce::PopupMenu::Item();
            };
            expect(item("Gain...").itemID > 0 && !item("Gain...").isEnabled);
            expect(item("Normalise...").itemID > 0 && !item("Normalise...").isEnabled);
            expect(item("Reverse").itemID > 0 && !item("Reverse").isEnabled);
            expect(item("Fade in...").itemID > 0 && !item("Fade in...").isEnabled);
            expect(item("Fade out...").itemID > 0 && !item("Fade out...").isEnabled);
            EditSession::Snapshot edit;
            edit.state = EditSession::State::ready;
            layout.updateEditing(edit);
            expect(item("Gain...").isEnabled && item("Export WAV...").isEnabled);
            expect(item("Normalise...").isEnabled && item("Reverse").isEnabled);
            expect(item("Fade in...").isEnabled && item("Fade out...").isEnabled);
            expect(!item("Undo").isEnabled && !item("Redo").isEnabled && !item("Cancel processing").isEnabled);
            int undoCount = 0, redoCount = 0, discardCount = 0, exportCount = 0, cancelCount = 0, reverseCount = 0;
            layout.onUndoRequested = [&] { ++undoCount; };
            layout.onRedoRequested = [&] { ++redoCount; };
            layout.onDiscardRequested = [&] { ++discardCount; };
            layout.onExportRequested = [&] { ++exportCount; };
            layout.onCancelEditRequested = [&] { ++cancelCount; };
            layout.onReverseRequested = [&] { ++reverseCount; };
            const auto invoke = [&](const juce::String& caption) { model.menuItemSelected(item(caption).itemID, 0); };
            invoke("Undo");
            expectEquals(undoCount, 0, "Disabled menu items must not route commands");
            edit.canUndo = true;
            edit.canRedo = true;
            edit.hasEdits = edit.needsExport = true;
            layout.updateEditing(edit);
            expect(layout.getSamples().isEnabled(), "Unexported edits must not block choosing another sample");
            expect(item("Undo").isEnabled && view->isEnabled());
            invoke("Undo");
            invoke("Redo");
            invoke("Discard edits...");
            invoke("Export WAV...");
            invoke("Reverse");
            expectEquals(undoCount, 1);
            expectEquals(redoCount, 1);
            expectEquals(discardCount, 1);
            expectEquals(exportCount, 1);
            expectEquals(reverseCount, 1);
            edit.state = EditSession::State::error;
            edit.auditionFile = juce::File::getCurrentWorkingDirectory().getChildFile("working.wav");
            layout.updateEditing(edit);
            expect(item("Gain...").isEnabled && item("Undo").isEnabled && item("Export WAV...").isEnabled,
                   "A recoverable edit/export error must not trap unexported work");
            expect(item("Normalise...").isEnabled && item("Reverse").isEnabled);
            expect(item("Fade in...").isEnabled && item("Fade out...").isEnabled);
            edit.state = EditSession::State::busy;
            layout.updateEditing(edit);
            expect(!item("Gain...").isEnabled && !item("Export WAV...").isEnabled && !view->isEnabled());
            expect(!item("Normalise...").isEnabled && !item("Reverse").isEnabled);
            expect(!item("Fade in...").isEnabled && !item("Fade out...").isEnabled);
            expect(item("Cancel processing").isEnabled);
            expect(layout.getSamples().isEnabled(), "Browsing must be able to cancel in-flight sample work");
            auto* open = findComponent<juce::TextButton>(layout, "Open...");
            expect(open != nullptr && open->isEnabled(), "Folder navigation must remain available");
            invoke("Undo");
            invoke("Export WAV...");
            invoke("Cancel processing");
            invoke("Reverse");
            invoke("Fade in...");
            invoke("Fade out...");
            expect(juce::Component::getCurrentlyModalComponent() == nullptr,
                   "Disabled fades must not open a dialog");
            expectEquals(undoCount, 1);
            expectEquals(exportCount, 1);
            expectEquals(cancelCount, 1);
            expectEquals(reverseCount, 1, "A disabled Reverse command must not be dispatched");
            edit.state = EditSession::State::ready;
            edit.needsExport = false;
            layout.updateEditing(edit);
            expect(layout.getSamples().isEnabled());
            expect(item("Undo").isEnabled, "Export must not remove access to edit history");
            edit.state = EditSession::State::loading;
            layout.updateEditing(edit);
            expect(!item("Fade in...").isEnabled && !item("Fade out...").isEnabled);
            expect(layout.getSamples().isEnabled(), "Header loading must not prevent rapid sample browsing");
        }

        beginTest("Crop requires a selection and only committed duration changes clear the region and fit the view");
        {
            DesktopLayout layout;
            layout.setSize(1280, 800);
            auto* bar = findComponent<juce::MenuBarComponent>(layout, "Application menu");
            auto* view = findComponent<WaveformView>(layout);
            auto* loop = findComponent<juce::TextButton>(layout, "Loop");
            expect(bar != nullptr && bar->getModel() != nullptr && view != nullptr && loop != nullptr);
            if (!bar || !bar->getModel() || !view || !loop)
                return;
            auto& model = *bar->getModel();
            const auto cropItem = [&]
            {
                const auto menu = model.getMenuForIndex(0, "Sample");
                for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
                    if (it.getItem().text == "Crop to selection")
                        return it.getItem();
                return juce::PopupMenu::Item();
            };
            EditSession::Snapshot edit;
            edit.state = EditSession::State::ready;
            edit.totalFrames = 480000;
            layout.updateEditing(edit);
            layout.updateWaveform(navigationWaveform(480000, 1000));
            expect(cropItem().itemID > 0 && !cropItem().isEnabled);
            AudioPreview::Snapshot preview;
            preview.state = AudioPreview::State::ready;
            preview.sampleRate = 48000.0;
            preview.durationSeconds = 10.0;
            preview.region = { 120000, 360000 };
            preview.loopEnabled = true;
            view->setSelection(preview.region);
            layout.updatePreview(preview);
            view->zoomIn();
            const auto selectedRange = view->getVisibleFrameRange();
            int crops = 0, cleared = 0;
            layout.onCropRequested = [&] { ++crops; };
            layout.onSelectionChanged = [&](juce::Range<juce::int64> range)
            {
                expect(range.isEmpty());
                ++cleared;
                preview.region = {};
            };
            expect(cropItem().isEnabled);
            model.menuItemSelected(cropItem().itemID, 0);
            expectEquals(crops, 1);
            edit.state = EditSession::State::busy;
            layout.updateEditing(edit);
            expect(!cropItem().isEnabled);
            model.menuItemSelected(cropItem().itemID, 0);
            expectEquals(crops, 1, "Crop must not dispatch while processing");
            edit.state = EditSession::State::error;
            edit.auditionFile = juce::File::getCurrentWorkingDirectory().getChildFile("crop-audition.wav");
            layout.updateEditing(edit);
            expectSelection(*view, 120000, 360000);
            expect(view->getVisibleFrameRange() == selectedRange);
            expectEquals(cleared, 0, "A failed crop must retain its region and zoom");
            edit.state = EditSession::State::ready;
            layout.updateEditing(edit);
            expect(view->getVisibleFrameRange() == selectedRange);
            expectEquals(cleared, 0, "Cancellation and no-op edits must not reset navigation");
            edit.totalFrames = 240000;
            layout.updateEditing(edit);
            expectSelection(*view, 0, 0);
            expectEquals(cleared, 1);
            layout.updateWaveform(navigationWaveform(240000, 1000), true);
            expectRange(*view, 0, 240000);
            expect(!cropItem().isEnabled && loop->getToggleState());
            preview.region = { 10000, 20000 };
            view->setSelection(preview.region);
            layout.updatePreview(preview);
            view->zoomIn();
            edit.totalFrames = 480000;
            layout.updateEditing(edit);
            layout.updateWaveform(navigationWaveform(480000, 1000), true);
            expectSelection(*view, 0, 0);
            expectRange(*view, 0, 480000);
            expectEquals(cleared, 2, "Undoing a crop must also clear stale frame coordinates");
            edit.totalFrames = 240000;
            layout.updateEditing(edit);
            layout.updateWaveform(navigationWaveform(240000, 1000), true);
            expectRange(*view, 0, 240000);
            expect(!cropItem().isEnabled && loop->getToggleState());
        }

        beginTest("Gain and normalise dialogs confirm edits, keep separate levels and reject changed targets");
        {
            DesktopLayout layout;
            auto* bar = findComponent<juce::MenuBarComponent>(layout);
            expect(bar != nullptr && bar->getModel() != nullptr);
            if (!bar || !bar->getModel())
                return;
            EditSession::Snapshot edit;
            edit.state = EditSession::State::ready;
            layout.updateEditing(edit);
            const auto menu = bar->getModel()->getMenuForIndex(0, "Sample");
            int gainID = 0, normaliseID = 0;
            for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
                if (it.getItem().text == "Gain...")
                    gainID = it.getItem().itemID;
                else if (it.getItem().text == "Normalise...")
                    normaliseID = it.getItem().itemID;
            expect(gainID > 0 && normaliseID > 0);
            if (gainID == 0 || normaliseID == 0)
                return;
            int gainCount = 0;
            double decibels = 0.0;
            layout.onGainRequested = [&](double db) { ++gainCount; decibels = db; };
            const auto finish = [&](juce::AlertWindow& dialog, int result)
            {
                const juce::Component::SafePointer<juce::AlertWindow> safe(&dialog);
                dialog.exitModalState(result);
                const auto deadline = juce::Time::getMillisecondCounterHiRes() + 2000.0;
                while (safe != nullptr && juce::Time::getMillisecondCounterHiRes() < deadline)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
                expect(safe == nullptr, "The level dialog must release its controls after dismissal");
            };
            for (const auto result : { 0, 1, 1 })
            {
                bar->getModel()->menuItemSelected(gainID, 0);
                auto* dialog = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
                expect(dialog != nullptr);
                if (!dialog)
                    return;
                expectEquals(dialog->getDescription().trim(), dialog->getName() + ".",
                             "Gain needs controls, not a block of help text");
                auto* slider = findComponent<juce::Slider>(*dialog, "Edit gain");
                expect(slider != nullptr);
                if (!slider)
                    return;
                auto* levelText = findComponent<juce::Label>(*slider);
                expect(levelText != nullptr);
                if (levelText)
                {
                    const auto font = levelText->getFont();
                    expect(font.getHeight() >= 16.0f, "Editable gain values must use the larger font too");
                    expect(levelText->getWidth() >= juce::GlyphArrangement::getStringWidth(font, "-60.0") + 10.0f);
                    expect(levelText->getHeight() >= 32);
                }
                if (result == 0)
                {
                    for (const auto value : { -24.1, 12.0 })
                    {
                        slider->setValue(value, juce::dontSendNotification);
                        const auto snapshot = slider->createComponentSnapshot(slider->getLocalBounds());
                        for (const auto background : { juce::Colour(0xff263238), juce::Colours::white })
                        {
                            juce::Image rendered(juce::Image::RGB, slider->getWidth(), slider->getHeight(), true);
                            {
                                juce::Graphics graphics(rendered);
                                graphics.fillAll(background);
                                graphics.drawImageAt(snapshot, 0, 0);
                            }
                            const auto x = static_cast<int>(std::round(slider->getPositionOfValue(20.0)));
                            const auto track = rendered.getPixelAt(x, slider->getHeight() / 2);
                            const auto contrast = colourContrast(track, background);
                            expect(contrast >= 3.0, "The unfilled positive gain track must have at least 3:1 "
                                                   "contrast against both light and dark backgrounds; got "
                                                   + juce::String(contrast, 2) + " at x=" + juce::String(x)
                                                   + ", colour " + track.toDisplayString(false)
                                                   + " against " + background.toDisplayString(false));
                        }
                    }
                }
                slider->setValue(-6.0, juce::dontSendNotification);
                if (gainCount == 1)
                {
                    AudioPreview::Snapshot preview;
                    preview.region = { 100, 200 };
                    layout.updatePreview(preview);
                }
                finish(*dialog, result);
                expectEquals(gainCount, result == 0 ? 0 : 1);
            }
            expectEquals(decibels, -6.0);

            int normaliseCount = 0;
            double targetDecibels = 0.0;
            layout.onNormaliseRequested = [&](double db) { ++normaliseCount; targetDecibels = db; };
            for (int action = 0; action < 3; ++action)
            {
                bar->getModel()->menuItemSelected(normaliseID, 0);
                auto* dialog = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
                expect(dialog != nullptr);
                if (!dialog)
                    return;
                expectEquals(dialog->getDescription().trim(), dialog->getName() + ".",
                             "Normalise must keep the same compact dialog layout");
                auto* slider = findComponent<juce::Slider>(*dialog, "Normalise target");
                expect(slider != nullptr);
                if (!slider)
                    return;
                if (action == 0)
                    slider->setValue(-12.0, juce::dontSendNotification);
                else if (action == 2)
                    slider->setValue(-3.0, juce::dontSendNotification);
                finish(*dialog, action == 0 ? 0 : 1);
                expectEquals(normaliseCount, action);
                if (action > 0)
                    expectEquals(targetDecibels, action == 1 ? -1.0 : -3.0,
                                 "Cancel must not remember its level; Apply routes the chosen dBFS target");
                expectEquals(gainCount, 1, "Normalisation must not dispatch manual gain");
            }
            bar->getModel()->menuItemSelected(gainID, 0);
            auto* gainDialog = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
            expect(gainDialog != nullptr);
            if (!gainDialog)
                return;
            finish(*gainDialog, 1);
            expectEquals(gainCount, 2);
            expectEquals(decibels, -6.0, "Normalising must not replace the remembered gain level");
        }

        beginTest("Fade dialogs route explicit shapes and directions, remember Apply only and reject changed targets");
        {
            DesktopLayout layout;
            layout.setSize(720, 480);
            auto* bar = findComponent<juce::MenuBarComponent>(layout);
            expect(bar != nullptr && bar->getModel() != nullptr);
            if (!bar || !bar->getModel())
                return;
            EditSession::Snapshot edit;
            edit.state = EditSession::State::ready;
            edit.source = juce::File::getCurrentWorkingDirectory().getChildFile("fade.wav");
            layout.updateEditing(edit);
            const auto menu = bar->getModel()->getMenuForIndex(0, "Sample");
            int inID = 0, outID = 0, gainID = 0;
            for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
            {
                if (it.getItem().text == "Fade in...")
                    inID = it.getItem().itemID;
                else if (it.getItem().text == "Fade out...")
                    outID = it.getItem().itemID;
                else if (it.getItem().text == "Gain...")
                    gainID = it.getItem().itemID;
            }
            expect(inID > 0 && outID > 0 && gainID > 0);
            if (inID == 0 || outID == 0 || gainID == 0)
                return;
            int fadeCount = 0, levelCount = 0;
            auto direction = EditSession::FadeDirection::in;
            auto shape = EditSession::FadeShape::linear;
            layout.onFadeRequested = [&](EditSession::FadeDirection chosenDirection, EditSession::FadeShape chosenShape)
            {
                ++fadeCount;
                direction = chosenDirection;
                shape = chosenShape;
            };
            layout.onGainRequested = [&](double) { ++levelCount; };
            layout.onNormaliseRequested = [&](double) { ++levelCount; };
            const auto finish = [&](juce::AlertWindow& dialog, int result)
            {
                const juce::Component::SafePointer<juce::AlertWindow> safe(&dialog);
                dialog.exitModalState(result);
                const auto deadline = juce::Time::getMillisecondCounterHiRes() + 2000.0;
                while (safe != nullptr && juce::Time::getMillisecondCounterHiRes() < deadline)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
                expect(safe == nullptr, "Dismissed fade dialogs must release their controls");
            };
            for (int action = 0; action < 4; ++action)
            {
                const bool fadeIn = action % 2 == 0;
                bar->getModel()->menuItemSelected(fadeIn ? inID : outID, 0);
                auto* dialog = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
                expect(dialog != nullptr);
                if (!dialog)
                    return;
                expectEquals(dialog->getName(), juce::String(fadeIn ? "Fade in" : "Fade out"));
                expectEquals(dialog->getDescription().trim(), dialog->getName() + ".",
                             "Fades need a compact selector, not a help-text block");
                auto* selector = findComponent<juce::ComboBox>(*dialog, "Fade shape");
                expect(selector != nullptr && findComponent<juce::Slider>(*dialog) == nullptr);
                if (!selector)
                    return;
                expect(selector->getParentComponent()->getLocalBounds().contains(selector->getBounds()));
                expectEquals(selector->getText(), juce::String(action < 3 ? "Linear" : "Equal-power"),
                             "Cancel must not remember its choice; Apply shares the shape between directions");
                bar->getModel()->menuItemSelected(gainID, 0);
                expect(juce::Component::getCurrentlyModalComponent() == dialog,
                       "Only one edit dialog may be open");
                if (action == 0 || action == 2)
                    selector->setSelectedItemIndex(1, juce::dontSendNotification);
                finish(*dialog, action == 0 ? 0 : 1);
                expectEquals(fadeCount, action);
                if (action > 0)
                {
                    expect(direction == (fadeIn ? EditSession::FadeDirection::in : EditSession::FadeDirection::out));
                    expect(shape == (action == 1 ? EditSession::FadeShape::linear : EditSession::FadeShape::equalPower));
                }
            }
            for (int change = 0; change < 3; ++change)
            {
                bar->getModel()->menuItemSelected(inID, 0);
                auto* dialog = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
                expect(dialog != nullptr);
                if (!dialog)
                    return;
                auto* selector = findComponent<juce::ComboBox>(*dialog, "Fade shape");
                expect(selector != nullptr);
                if (!selector)
                    return;
                expectEquals(selector->getText(), juce::String("Equal-power"));
                selector->setSelectedItemIndex(0, juce::dontSendNotification);
                if (change == 0)
                    edit.source = edit.source.getSiblingFile("other.wav");
                else if (change == 1)
                {
                    AudioPreview::Snapshot preview;
                    preview.region = { 100, 200 };
                    layout.updatePreview(preview);
                }
                else
                    edit.state = EditSession::State::busy;
                layout.updateEditing(edit);
                finish(*dialog, 1);
                expectEquals(fadeCount, 3, "Changed sample, selection or processing state must reject Apply");
                bool visibleError = false;
                for (auto* child : layout.getChildren())
                    if (auto* label = dynamic_cast<juce::Label*>(child))
                        visibleError = visibleError || label->getText().contains("Reopen Fade in");
                expect(visibleError, "Rejected fades must show a useful status message");
                edit.state = EditSession::State::ready;
                layout.updateEditing(edit);
            }
            expectEquals(levelCount, 0, "Fade dialogs must not dispatch gain or normalisation");
        }

        beginTest("Cleaning commands are gated and trim Apply/Cancel remembers parameters without targeting the selection");
        {
            DesktopLayout layout;
            auto* bar = findComponent<juce::MenuBarComponent>(layout, "Application menu");
            expect(bar != nullptr && bar->getModel() != nullptr);
            if (!bar || !bar->getModel())
                return;
            auto& model = *bar->getModel();
            const auto item = [&](const juce::String& caption)
            {
                const auto menu = model.getMenuForIndex(0, "Sample");
                for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
                    if (it.getItem().text == caption)
                        return it.getItem();
                return juce::PopupMenu::Item();
            };
            for (const auto caption : { "Trim silence...", "Remove DC offset", "Invert polarity" })
                expect(item(caption).itemID > 0 && !item(caption).isEnabled);
            EditSession::Snapshot edit;
            edit.state = EditSession::State::ready;
            edit.source = juce::File::getCurrentWorkingDirectory().getChildFile("cleaning-source.wav");
            edit.auditionFile = edit.source;
            edit.totalFrames = 480000;
            layout.updateEditing(edit);
            int dcCalls = 0, polarityCalls = 0, trims = 0;
            double threshold = 0.0, padding = 0.0;
            layout.onRemoveDcOffsetRequested = [&] { ++dcCalls; };
            layout.onInvertPolarityRequested = [&] { ++polarityCalls; };
            layout.onTrimSilenceRequested = [&](double level, double milliseconds)
            {
                ++trims;
                threshold = level;
                padding = milliseconds;
            };
            model.menuItemSelected(item("Remove DC offset").itemID, 0);
            model.menuItemSelected(item("Invert polarity").itemID, 0);
            expectEquals(dcCalls, 1);
            expectEquals(polarityCalls, 1);
            const auto finish = [&](juce::AlertWindow& dialog, int result)
            {
                const juce::Component::SafePointer<juce::AlertWindow> safe(&dialog);
                dialog.exitModalState(result);
                const auto deadline = juce::Time::getMillisecondCounterHiRes() + 2000.0;
                while (safe != nullptr && juce::Time::getMillisecondCounterHiRes() < deadline)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
                expect(safe == nullptr, "The trim dialog must release its controls after dismissal");
            };
            for (int action = 0; action < 4; ++action)
            {
                model.menuItemSelected(item("Trim silence...").itemID, 0);
                auto* dialog = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
                expect(dialog != nullptr);
                if (!dialog)
                    return;
                auto* level = findComponent<juce::Slider>(*dialog, "Silence threshold");
                auto* extra = findComponent<juce::Slider>(*dialog, "Trim padding");
                expect(level != nullptr && extra != nullptr);
                if (!level || !extra)
                    return;
                expectEquals(level->getValue(), action <= 1 ? -60.0 : -48.0);
                expectEquals(extra->getValue(), action <= 1 ? 0.0 : 3.0);
                level->setValue(action == 0 ? -45.0 : action == 1 ? -48.0 : -36.0);
                extra->setValue(action == 0 ? 12.0 : action == 1 ? 3.0 : 5.0);
                if (action == 1)
                {
                    AudioPreview::Snapshot preview;
                    preview.region = { 48000, 96000 };
                    layout.updatePreview(preview);
                }
                if (action == 2)
                {
                    edit.auditionFile = edit.source.getSiblingFile("cleaning-changed-audition.wav");
                    layout.updateEditing(edit);
                }
                finish(*dialog, action == 0 ? 0 : 1);
                expectEquals(trims, action == 0 ? 0 : action == 3 ? 2 : 1);
                if (action == 1)
                {
                    expectEquals(threshold, -48.0);
                    expectEquals(padding, 3.0);
                }
            }
            expectEquals(threshold, -36.0);
            expectEquals(padding, 5.0);
            edit.state = EditSession::State::busy;
            layout.updateEditing(edit);
            for (const auto caption : { "Trim silence...", "Remove DC offset", "Invert polarity" })
            {
                expect(!item(caption).isEnabled);
                model.menuItemSelected(item(caption).itemID, 0);
            }
            expectEquals(dcCalls, 1);
            expectEquals(polarityCalls, 1);
            expect(juce::Component::getCurrentlyModalComponent() == nullptr);
        }

        beginTest("The waveform view menu switches modes without changing playback or selection");
        {
            DesktopLayout layout;
            layout.setSize(720, 480);
            auto* bar = findComponent<juce::MenuBarComponent>(layout, "Application menu");
            auto* view = findComponent<WaveformView>(layout);
            auto* position = findComponent<juce::Label>(layout, "Playback position");
            expect(bar != nullptr && bar->getModel() != nullptr && view != nullptr && position != nullptr);
            if (bar == nullptr || bar->getModel() == nullptr || view == nullptr || position == nullptr)
                return;
            expect(findComponent<juce::ComboBox>(layout, "Waveform channel view") == nullptr);
            auto& model = *bar->getModel();
            expectEquals(model.getMenuBarNames().joinIntoString(","), juce::String("Sample,View"));
            expectEquals(model.getMenuForIndex(1, "View").getNumItems(), 2);
            const auto item = [&](const juce::String& caption)
            {
                const auto menu = model.getMenuForIndex(1, "View");
                for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
                    if (it.getItem().text == caption)
                        return it.getItem();
                return juce::PopupMenu::Item();
            };
            const auto combined = item("Combined waveform");
            const auto stereo = item("Stereo waveform");
            expect(combined.itemID > 0 && combined.isEnabled && combined.isTicked);
            expect(stereo.itemID > 0 && stereo.isEnabled && !stereo.isTicked);
            expect(position->getWidth() >= juce::GlyphArrangement::getStringWidth(
                       position->getFont(), "--:-- / --:--"));

            int callbacks = 0;
            layout.onPlayRequested = [&] { ++callbacks; };
            layout.onStopRequested = [&] { ++callbacks; };
            layout.onSeekRequested = [&](juce::int64) { ++callbacks; };
            layout.onSelectionChanged = [&](juce::Range<juce::int64>) { ++callbacks; };
            layout.onLoopToggled = [&](bool) { ++callbacks; };
            model.menuItemSelected(stereo.itemID, 1);
            expect(!item("Combined waveform").isTicked && item("Stereo waveform").isTicked);
            layout.updateWaveform(opposingWaveform());
            setWaveformTestColours(*view);
            view->setPlaybackPosition(-1.0);
            const auto x = view->getWidth() / 2;
            const auto y = view->getHeight() * 3 / 10;
            expect(!hasWaveformAt(renderWaveform(*view), x, y), "Stereo menu choice must show separate lanes");
            model.menuItemSelected(combined.itemID, 1);
            expect(item("Combined waveform").isTicked && !item("Stereo waveform").isTicked);
            expect(hasWaveformAt(renderWaveform(*view), x, y), "Combined menu choice must show one lane");

            view->zoomIn();
            view->setSelection({ 1, 3 });
            model.menuItemSelected(stereo.itemID, 1);
            expectRange(*view, 1, 3);
            expectSelection(*view, 1, 3);
            layout.updateWaveform({});
            layout.updateWaveform(opposingWaveform());
            view->setPlaybackPosition(-1.0);
            expect(item("Stereo waveform").isTicked && !item("Combined waveform").isTicked);
            expect(!hasWaveformAt(renderWaveform(*view), x, y), "The menu choice must survive sample changes");
            expectEquals(callbacks, 0);
        }
    }

private:
    void expectSelection(const WaveformView& view, juce::int64 start, juce::int64 end)
    {
        expectEquals(view.getSelection().getStart(), start);
        expectEquals(view.getSelection().getEnd(), end);
    }

    void expectRange(const WaveformView& view, juce::int64 start, juce::int64 end)
    {
        expectEquals(view.getVisibleFrameRange().getStart(), start);
        expectEquals(view.getVisibleFrameRange().getEnd(), end);
    }
};

static WaveformNavigationTests waveformNavigationTests;
}
}
