#include "DesktopLayout.h"
#include "BrowserSettings.h"
#include "LibraryTree.h"
#include "PreviewCommands.h"
#include "UiMetrics.h"
#include "WaveformView.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <utility>
#include <vector>

namespace wavecrate
{
namespace
{
constexpr auto folderLocationName = "Folder location";

class DesktopLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    DesktopLookAndFeel()
    {
        setDefaultSansSerifTypefaceName("Segoe UI");
        updateColours();
    }

    void updateColours()
    {
        const auto dark = juce::Desktop::getInstance().isDarkModeActive();
        setColourScheme(dark ? getDarkColourScheme() : getLightColourScheme());
        const juce::Colour chrome(dark ? 0xff252525 : 0xfff3f3f3);
        const juce::Colour surface(dark ? 0xff1c1c1c : 0xffffffff);
        const juce::Colour text(dark ? 0xffeeeeee : 0xff202020);
        const juce::Colour border(dark ? 0xff444444 : 0xffd4d4d4);
        const juce::Colour selection(dark ? 0xff264f73 : 0xffcce8ff);
        setColour(juce::ResizableWindow::backgroundColourId, chrome);
        setColour(juce::Label::textColourId, text);
        setColour(juce::ListBox::backgroundColourId, surface);
        setColour(juce::ListBox::textColourId, text);
        setColour(juce::ListBox::outlineColourId, border);
        setColour(juce::TreeView::backgroundColourId, surface);
        setColour(juce::TreeView::linesColourId, border);
        setColour(juce::TreeView::selectedItemBackgroundColourId, selection);
        setColour(juce::DirectoryContentsDisplayComponent::highlightColourId, selection);
        setColour(juce::DirectoryContentsDisplayComponent::textColourId, text);
        setColour(juce::DirectoryContentsDisplayComponent::highlightedTextColourId, text);
        setColour(juce::TextEditor::highlightColourId, selection);
        setColour(juce::TextEditor::highlightedTextColourId, text);
        const juce::Colour sliderAccent(dark ? 0xff66bfff : 0xff0078d4);
        setColour(juce::Slider::backgroundColourId, juce::Colour(0xff808080));
        setColour(juce::Slider::trackColourId, sliderAccent);
        setColour(juce::Slider::thumbColourId, sliderAccent);
        setColour(juce::TextButton::buttonColourId, surface);
        setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff0078d4));
        setColour(juce::TextButton::textColourOffId, text);
        setColour(juce::TextButton::textColourOnId, juce::Colours::white);
        setColour(juce::FileBrowserComponent::currentPathBoxBackgroundColourId, surface);
        setColour(juce::FileBrowserComponent::currentPathBoxTextColourId, text);
        setColour(juce::FileBrowserComponent::currentPathBoxArrowColourId, text);
        setColour(juce::ComboBox::backgroundColourId, surface);
        setColour(juce::ComboBox::outlineColourId, border);
        setColour(juce::ComboBox::textColourId, text);
        setColour(juce::ComboBox::arrowColourId, text);
        setColour(juce::Toolbar::backgroundColourId, chrome);
        setColour(juce::Toolbar::separatorColourId, border);
        setColour(juce::Toolbar::labelTextColourId, text);
        setColour(juce::Toolbar::buttonMouseOverBackgroundColourId, selection.withAlpha(0.6f));
        setColour(juce::Toolbar::buttonMouseDownBackgroundColourId, selection);
    }

    juce::Font getTextButtonFont(juce::TextButton&, int) override
    {
        return juce::Font(juce::FontOptions(ui::textSize));
    }

    juce::Font getComboBoxFont(juce::ComboBox&) override
    {
        return juce::Font(juce::FontOptions(ui::textSize));
    }

    juce::Font getPopupMenuFont() override
    {
        return juce::Font(juce::FontOptions(ui::headingTextSize));
    }

    juce::Font getMenuBarFont(juce::MenuBarComponent&, int, const juce::String&) override
    {
        return juce::Font(juce::FontOptions(ui::textSize));
    }

    juce::Font getAlertWindowFont() override
    {
        return juce::Font(juce::FontOptions(ui::textSize));
    }

    juce::Label* createSliderTextBox(juce::Slider& slider) override
    {
        auto* label = juce::LookAndFeel_V4::createSliderTextBox(slider);
        label->setFont(juce::FontOptions(ui::textSize));
        label->setMinimumHorizontalScale(1.0f);
        return label;
    }

    void drawTableHeaderColumn(juce::Graphics& graphics, juce::TableHeaderComponent& header,
                               const juce::String& name, int id, int width, int height,
                               bool over, bool down, int flags) override
    {
        juce::LookAndFeel_V4::drawTableHeaderColumn(graphics, header, {}, id, width, height,
                                                   over, down, flags);
        auto bounds = juce::Rectangle<int>(width, height).reduced(8, 0);
        if ((flags & (juce::TableHeaderComponent::sortedForwards
                      | juce::TableHeaderComponent::sortedBackwards)) != 0)
            bounds.removeFromRight(height / 2);
        graphics.setColour(header.findColour(juce::TableHeaderComponent::textColourId));
        graphics.setFont(juce::FontOptions(ui::textSize, juce::Font::bold));
        graphics.drawText(name, bounds, juce::Justification::centredLeft, true);
    }

    void paintToolbarButtonLabel(juce::Graphics& graphics, int x, int y, int width, int height,
                                 const juce::String& text, juce::ToolbarItemComponent& item) override
    {
        graphics.setColour(item.findColour(juce::Toolbar::labelTextColourId)
                               .withMultipliedAlpha(item.isEnabled() ? 1.0f : 0.5f));
        graphics.setFont(juce::FontOptions(ui::textSize));
        graphics.drawText(text, x, y, width, height, juce::Justification::centred, true);
    }

    juce::Rectangle<int> getTooltipBounds(const juce::String& text, juce::Point<int> position,
                                          juce::Rectangle<int> parent) override
    {
        const auto layout = tooltipLayout(text);
        const juce::Rectangle<int> bounds(static_cast<int>(std::ceil(layout.getWidth())) + 16,
                                          static_cast<int>(std::ceil(layout.getHeight())) + 12);
        return bounds.withPosition(position.x > parent.getCentreX() ? position.x - bounds.getWidth() - 12
                                                                   : position.x + 12,
                                   position.y > parent.getCentreY() ? position.y - bounds.getHeight() - 6
                                                                   : position.y + 24)
                     .constrainedWithin(parent);
    }

    void drawTooltip(juce::Graphics& graphics, const juce::String& text, int width, int height) override
    {
        const auto bounds = juce::Rectangle<int>(width, height).toFloat();
        graphics.setColour(findColour(juce::TooltipWindow::backgroundColourId));
        graphics.fillRoundedRectangle(bounds, 3.0f);
        graphics.setColour(findColour(juce::TooltipWindow::outlineColourId));
        graphics.drawRoundedRectangle(bounds.reduced(0.5f), 3.0f, 1.0f);
        tooltipLayout(text).draw(graphics, bounds.reduced(8.0f, 6.0f));
    }

    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override
    {
        juce::LookAndFeel_V4::positionComboBoxText(box, label);
        if (box.getName() == folderLocationName)
            label.setMinimumHorizontalScale(1.0f);
    }

    void drawButtonBackground(juce::Graphics& graphics, juce::Button& button,
                              const juce::Colour& background, bool over, bool down) override
    {
        const auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        auto fill = background;
        if ((over || down) && button.isEnabled())
            fill = button.getToggleState() ? background.brighter(0.15f)
                                           : findColour(juce::TextEditor::highlightColourId);
        graphics.setColour(fill);
        graphics.fillRoundedRectangle(bounds, 3.0f);
        graphics.setColour(findColour(juce::ListBox::outlineColourId)
                               .withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.5f));
        graphics.drawRoundedRectangle(bounds, 3.0f, 1.0f);
    }

    void drawStretchableLayoutResizerBar(juce::Graphics& graphics, int width, int height,
                                         bool vertical, bool over, bool dragging) override
    {
        graphics.fillAll(findColour(juce::ResizableWindow::backgroundColourId));
        graphics.setColour(over || dragging ? juce::Colour(0xff0078d4)
                                           : findColour(juce::ListBox::outlineColourId));
        if (vertical)
            graphics.fillRect(width / 2, 0, 1, height);
        else
            graphics.fillRect(0, height / 2, width, 1);
    }

private:
    juce::TextLayout tooltipLayout(const juce::String& text) const
    {
        juce::AttributedString attributed;
        attributed.append(text, juce::Font(juce::FontOptions(ui::secondaryTextSize)),
                          findColour(juce::TooltipWindow::textColourId));
        juce::TextLayout layout;
        layout.createLayout(attributed, 480.0f);
        return layout;
    }
};

class FolderPane final : public juce::Component
{
public:
    FolderPane()
    {
        heading.setText("Folders", juce::dontSendNotification);
        heading.setFont(juce::FontOptions(ui::headingTextSize));
        addAndMakeVisible(heading);
        openButton.setTooltip("Choose a folder (Ctrl+O)");
        addAndMakeVisible(openButton);
        addAndMakeVisible(browser);
        addAndMakeVisible(location);
        location.setTextWhenNothingSelected("Opening folder...");
        location.onChange = [this]
        {
            const int index = location.getSelectedItemIndex();
            if (index < 0 || static_cast<std::size_t>(index) >= destinations.size())
                return;
            const auto target = destinations[static_cast<std::size_t>(index)];
            if (!browser.selectAncestor(target))
            {
                if (target.archive)
                    browser.setFolder(target.file.getParentDirectory(), target);
                else
                    browser.setFolder(target.file);
            }
        };
    }

    void showLocation(const LibraryFolder& selected)
    {
        if (!destinations.empty() && destinations.front() == selected && location.getSelectedItemIndex() == 0)
            return;
        destinations.clear();
        location.clear(juce::dontSendNotification);
        const auto add = [this](const LibraryFolder& folder)
        {
            auto text = folder.file.getFullPathName();
            if (folder.prefix.isNotEmpty())
                text += "\\" + folder.prefix.dropLastCharacters(1).replaceCharacter('/', '\\');
            destinations.push_back(folder);
            location.addItem(text, static_cast<int>(destinations.size()));
        };
        auto folder = selected;
        while (folder.archive)
        {
            add(folder);
            if (folder.prefix.isEmpty())
                folder = { folder.file.getParentDirectory(), false, {} };
            else
            {
                const auto child = folder.prefix.dropLastCharacters(1);
                folder.prefix = child.substring(0, child.lastIndexOfChar('/') + 1);
            }
        }
        for (auto path = folder.file;; path = path.getParentDirectory())
        {
            add({ path, false, {} });
            const auto parent = path.getParentDirectory();
            if (parent == path || (path.getFullPathName().startsWith("\\\\")
                && !std::filesystem::path(parent.getFullPathName().toWideCharPointer()).has_relative_path()))
                break;
        }
        juce::Array<juce::File> drives;
        juce::File::findFileSystemRoots(drives);
        for (const auto& drive : drives)
        {
            const LibraryFolder driveRoot { drive, false, {} };
            if (std::find(destinations.begin(), destinations.end(), driveRoot) == destinations.end())
                add(driveRoot);
        }
        location.setSelectedId(1, juce::dontSendNotification);
        location.setTooltip(location.getText());
    }

    void paint(juce::Graphics& graphics) override
    {
        graphics.fillAll(findColour(juce::ListBox::backgroundColourId));
        graphics.setColour(findColour(juce::ResizableWindow::backgroundColourId));
        graphics.fillRect(getLocalBounds().removeFromTop(ui::controlHeight + 6));
        graphics.setColour(findColour(juce::ListBox::outlineColourId));
        graphics.drawRect(getLocalBounds());
    }

    void resized() override
    {
        auto bounds = getLocalBounds().reduced(6);
        auto header = bounds.removeFromTop(ui::controlHeight);
        openButton.setBounds(header.removeFromRight(84));
        header.removeFromRight(6);
        heading.setBounds(header);
        bounds.removeFromTop(6);
        location.setBounds(bounds.removeFromTop(ui::controlHeight));
        bounds.removeFromTop(6);
        browser.setBounds(bounds);
    }

    LibraryTree browser;
    juce::TextButton openButton { "Open..." };

private:
    juce::Label heading;
    std::vector<LibraryFolder> destinations;
    juce::ComboBox location { folderLocationName };
};

class SampleWorkspace final : public juce::Component
{
public:
    SampleWorkspace() : divider(&layout, 1, true)
    {
        addAndMakeVisible(folders);
        addAndMakeVisible(divider);
        addAndMakeVisible(samples);
        layout.setItemLayout(0, 180, -0.6, 250);
        layout.setItemLayout(1, 5, 5, 5);
        layout.setItemLayout(2, 250, -1.0, -0.75);
    }

    void resized() override
    {
        juce::Component* panels[] { &folders, &divider, &samples };
        layout.layOutComponents(panels, 3, 0, 0, getWidth(), getHeight(), false, true);
    }

    FolderPane folders;
    SampleBrowser samples;

private:
    juce::StretchableLayoutManager layout;
    juce::StretchableLayoutResizerBar divider;
};

class WaveformPane final : public juce::Component
{
public:
    WaveformPane()
    {
        addAndMakeVisible(display);
        transport.setName("Sample transport");
        transport.setStyle(juce::Toolbar::iconsWithText);
        addAndMakeVisible(transport);
        position.setName("Playback position");
        position.setFont(juce::FontOptions(ui::textSize));
        position.setMinimumHorizontalScale(1.0f);
        addAndMakeVisible(position);
        zoomOut.setTooltip("Zoom out");
        zoomIn.setTooltip("Zoom in (mouse wheel over waveform)");
        fit.setTooltip("Show the full waveform");
        zoomSelection.setTooltip("Show the selected region (Z; limited to overview resolution)");
        for (auto* button : { &zoomOut, &zoomIn, &fit, &zoomSelection })
        {
            button->setEnabled(false);
            button->setMouseClickGrabsKeyboardFocus(false);
            addAndMakeVisible(button);
        }
        zoomOut.onClick = [this] { display.zoomOut(); updateNavigationButtons(); };
        zoomIn.onClick = [this] { display.zoomIn(); updateNavigationButtons(); };
        fit.onClick = [this] { display.fitToWindow(); updateNavigationButtons(); };
        zoomSelection.onClick = [this] { display.zoomToSelection(); updateNavigationButtons(); };
        const juce::String loopHelp("Loop the selection, or the whole sample when nothing is selected (L)");
        loop.setClickingTogglesState(true);
        loop.setTooltip(loopHelp);
        loop.setDescription(loopHelp);
        loop.setEnabled(false);
        loop.setMouseClickGrabsKeyboardFocus(false);
        addAndMakeVisible(loop);
    }

    void paint(juce::Graphics& graphics) override
    {
        graphics.fillAll(findColour(juce::ResizableWindow::backgroundColourId));
    }

    void resized() override
    {
        auto bounds = getLocalBounds();
        const auto stacked = getWidth() < 1000;
        auto transportBounds = bounds.removeFromBottom(stacked ? 84 : 48).reduced(6, 0);
        display.setBounds(bounds.reduced(6));
        auto controls = stacked ? transportBounds.removeFromTop(48) : transportBounds;
        transport.setBounds(controls.removeFromLeft(120));
        auto navigation = controls.removeFromLeft(260).withSizeKeepingCentre(260, ui::controlHeight);
        zoomOut.setBounds(navigation.removeFromLeft(34));
        navigation.removeFromLeft(4);
        zoomIn.setBounds(navigation.removeFromLeft(34));
        navigation.removeFromLeft(4);
        fit.setBounds(navigation.removeFromLeft(46));
        navigation.removeFromLeft(4);
        zoomSelection.setBounds(navigation.removeFromLeft(134));
        controls.removeFromLeft(6);
        loop.setBounds(controls.removeFromLeft(64).withSizeKeepingCentre(64, ui::controlHeight));
        controls.removeFromLeft(6);
        position.setBounds((stacked ? transportBounds : controls).reduced(8, 0));
    }

    void updateNavigationButtons()
    {
        zoomIn.setEnabled(display.canZoomIn());
        zoomOut.setEnabled(display.canZoomOut());
        fit.setEnabled(display.canZoomOut());
        zoomSelection.setEnabled(display.canZoomToSelection());
    }

    WaveformView display;
    juce::Toolbar transport;
    juce::Label position;
    juce::TextButton zoomOut { "-" };
    juce::TextButton zoomIn { "+" };
    juce::TextButton fit { "Fit" };
    juce::TextButton zoomSelection { "Zoom selection" };
    juce::TextButton loop { "Loop" };
};

class LevelControls final : public juce::Component
{
public:
    LevelControls(const juce::String& labelText, const juce::String& controlName, double decibels,
                  double maximum, double minimum = -60.0)
    {
        label.setText(labelText, juce::dontSendNotification);
        label.setFont(juce::FontOptions(ui::textSize));
        addAndMakeVisible(label);
        level.setName(controlName);
        level.setSliderStyle(juce::Slider::LinearHorizontal);
        level.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 68, ui::controlHeight);
        level.setRange(minimum, maximum, 0.1);
        level.setValue(decibels);
        addAndMakeVisible(level);
        setSize(400, 48);
    }

    void resized() override
    {
        auto bounds = getLocalBounds().reduced(0, 6);
        const auto labelWidth = static_cast<int>(std::ceil(
            juce::GlyphArrangement::getStringWidth(label.getFont(), label.getText()))) + 10;
        label.setBounds(bounds.removeFromLeft(labelWidth));
        level.setBounds(bounds);
    }

    juce::Slider level;

private:
    juce::Label label;
};

class TrimControls final : public juce::Component
{
public:
    TrimControls(double thresholdDecibels, double paddingMilliseconds)
        : threshold("Threshold dBFS", "Silence threshold", thresholdDecibels, 0.0, -120.0),
          padding("Padding ms", "Trim padding", paddingMilliseconds, 1000.0, 0.0)
    {
        addAndMakeVisible(threshold);
        addAndMakeVisible(padding);
        threshold.level.setTooltip("Keep frames exceeding this level in either channel.");
        padding.level.setRange(0.0, 1000.0, 1.0);
        padding.level.setTooltip("Keep this much audio before and after the retained region.");
        setSize(440, 96);
    }

    void resized() override
    {
        auto bounds = getLocalBounds();
        threshold.setBounds(bounds.removeFromTop(48));
        padding.setBounds(bounds);
    }

    LevelControls threshold, padding;
};

class FadeControls final : public juce::Component
{
public:
    explicit FadeControls(EditSession::FadeShape selected)
    {
        label.setText("Shape", juce::dontSendNotification);
        label.setFont(juce::FontOptions(ui::textSize));
        addAndMakeVisible(label);
        shape.setName("Fade shape");
        shape.addItem("Linear", 1);
        shape.addItem("Equal-power", 2);
        shape.setSelectedId(selected == EditSession::FadeShape::equalPower ? 2 : 1,
                            juce::dontSendNotification);
        addAndMakeVisible(shape);
        setSize(400, 48);
    }

    void resized() override
    {
        auto bounds = getLocalBounds().reduced(0, 6);
        const auto labelWidth = static_cast<int>(std::ceil(
            juce::GlyphArrangement::getStringWidth(label.getFont(), label.getText()))) + 10;
        label.setBounds(bounds.removeFromLeft(labelWidth));
        shape.setBounds(bounds);
    }

    EditSession::FadeShape getShape() const
    {
        return shape.getSelectedId() == 2 ? EditSession::FadeShape::equalPower
                                         : EditSession::FadeShape::linear;
    }

private:
    juce::Label label;
    juce::ComboBox shape;
};

juce::String formatTime(double seconds)
{
    const auto whole = static_cast<juce::int64>(juce::jmax(0.0, seconds));
    return juce::String(whole / 60) + ":" + juce::String(whole % 60).paddedLeft('0', 2);
}

juce::String formatPreciseTime(double seconds)
{
    const auto milliseconds = static_cast<juce::int64>(std::round(juce::jmax(0.0, seconds) * 1000.0));
    return formatTime(static_cast<double>(milliseconds / 1000)) + "."
        + juce::String(milliseconds % 1000).paddedLeft('0', 3);
}
}

struct DesktopLayout::Impl final : juce::ToolbarItemFactory,
                                   juce::DarkModeSettingListener,
                                   juce::MenuBarModel
{
    enum Item { play = 1, stop };
    enum EditItem { gainEdit = 101, undoEdit, redoEdit, discardEdit, exportEdit, cancelEdit,
                    normaliseEdit, reverseEdit, fadeInEdit, fadeOutEdit, cropEdit,
                    trimSilenceEdit, removeDcEdit, invertPolarityEdit };
    enum ViewItem { combinedWaveform = 201, stereoWaveform };

    Impl(DesktopLayout& component, const juce::File& settingsFile)
        : owner(component), menuBar(this), divider(&layout, 1, false)
    {
        owner.setLookAndFeel(&lookAndFeel);
        owner.setOpaque(true);
        waveform.transport.addDefaultItems(*this);
        waveform.display.onSeekRequested = [this](juce::int64 frame)
        {
            if (owner.onSeekRequested)
                owner.onSeekRequested(frame);
        };
        waveform.display.onSelectionChanged = [this](juce::Range<juce::int64> frames)
        {
            waveform.updateNavigationButtons();
            if (owner.onSelectionChanged)
                owner.onSelectionChanged(frames);
        };
        waveform.loop.onClick = [this]
        {
            if (owner.onLoopToggled)
                owner.onLoopToggled(waveform.loop.getToggleState());
        };
        workspace.folders.openButton.onClick = [this] { owner.showFolderChooser(); };
        menuBar.setName("Application menu");
        owner.addAndMakeVisible(menuBar);
        owner.addAndMakeVisible(waveform);
        owner.addAndMakeVisible(divider);
        owner.addAndMakeVisible(workspace);
        status.setFont(juce::FontOptions(ui::secondaryTextSize));
        status.setMinimumHorizontalScale(1.0f);
        status.setText("Open a folder to browse samples.", juce::dontSendNotification);
        owner.addAndMakeVisible(status);
        shortcuts.setFont(juce::FontOptions(ui::secondaryTextSize));
        shortcuts.setMinimumHorizontalScale(1.0f);
        shortcuts.setJustificationType(juce::Justification::centredRight);
        shortcuts.setText("Space: Play/Stop   Enter: Play   Esc: Stop", juce::dontSendNotification);
        owner.addAndMakeVisible(shortcuts);
        layout.setItemLayout(0, 185, -0.6, 277);
        layout.setItemLayout(1, 5, 5, 5);
        layout.setItemLayout(2, 160, -1.0, -0.7);
        workspace.folders.browser.onFolder = [this](const LibraryFolder& folder, const ZipFolder* listing)
        {
            workspace.folders.showLocation(folder);
            currentFolder = folder.archive ? folder.file.getParentDirectory() : folder.file;
            if (settings && (!folder.archive || (listing && listing->error.isEmpty())))
                settings->remember(workspace.folders.browser.getRootFolder(), folder);
            if (folder.archive)
                workspace.samples.openZipFolder(folder.file, listing);
            else
                workspace.samples.openFolder(folder.file);
        };
        const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
        workspace.folders.browser.onRestoreFailed = [this, home](const juce::String& reason)
        {
            juce::Logger::writeToLog("Cannot restore the last folder. Opening Windows home. " + reason);
            workspace.folders.browser.setFolder(home);
        };
        juce::Desktop::getInstance().addDarkModeSettingListener(this);
        owner.sendLookAndFeelChange();
        if (settingsFile != juce::File())
            settings = std::make_unique<BrowserSettings>(settingsFile);
        const auto saved = settings ? settings->lastLocation() : std::nullopt;
        workspace.folders.showLocation(saved ? saved->selection : LibraryFolder { home, false, {} });
        if (saved)
            workspace.folders.browser.setFolder(saved->root, saved->selection);
        else
            workspace.folders.browser.setFolder(home);
    }

    ~Impl() override
    {
        menuBar.setModel(nullptr);
        juce::Desktop::getInstance().removeDarkModeSettingListener(this);
        workspace.folders.browser.onFolder = {};
        owner.setLookAndFeel(nullptr);
    }

    bool editItemEnabled(int item) const
    {
        const auto ready = editSnapshot.state == EditSession::State::ready
            || (editSnapshot.state == EditSession::State::error && editSnapshot.auditionFile != juce::File());
        switch (item)
        {
            case gainEdit:
            case normaliseEdit:
            case reverseEdit:
            case fadeInEdit:
            case fadeOutEdit:
            case trimSilenceEdit:
            case removeDcEdit:
            case invertPolarityEdit: return ready;
            case cropEdit: return ready && !lastSnapshot.region.isEmpty()
                && lastSnapshot.region.getStart() >= 0 && lastSnapshot.region.getEnd() <= editSnapshot.totalFrames;
            case undoEdit: return ready && editSnapshot.canUndo;
            case redoEdit: return ready && editSnapshot.canRedo;
            case discardEdit: return ready && editSnapshot.hasEdits;
            case exportEdit: return ready;
            case cancelEdit: return editSnapshot.state == EditSession::State::busy
                || editSnapshot.state == EditSession::State::loading;
            default: return false;
        }
    }

    juce::StringArray getMenuBarNames() override { return { "Sample", "View" }; }

    juce::PopupMenu getMenuForIndex(int index, const juce::String&) override
    {
        juce::PopupMenu menu;
        if (index == 1)
        {
            const auto mode = waveform.display.getChannelDisplayMode();
            menu.addItem(combinedWaveform, "Combined waveform", true,
                         mode == WaveformView::ChannelDisplayMode::combined);
            menu.addItem(stereoWaveform, "Stereo waveform", true,
                         mode == WaveformView::ChannelDisplayMode::separate);
            return menu;
        }
        const auto add = [&](int id, const juce::String& text, const juce::String& shortcut = {})
        {
            juce::PopupMenu::Item item(text);
            item.itemID = id;
            item.isEnabled = editItemEnabled(id);
            item.shortcutKeyDescription = shortcut;
            menu.addItem(std::move(item));
        };
        add(gainEdit, "Gain...");
        add(normaliseEdit, "Normalise...");
        add(reverseEdit, "Reverse");
        add(fadeInEdit, "Fade in...");
        add(fadeOutEdit, "Fade out...");
        add(cropEdit, "Crop to selection");
        add(trimSilenceEdit, "Trim silence...");
        add(removeDcEdit, "Remove DC offset");
        add(invertPolarityEdit, "Invert polarity");
        menu.addSeparator();
        add(undoEdit, "Undo", "Ctrl+Z");
        add(redoEdit, "Redo", "Ctrl+Y");
        add(discardEdit, "Discard edits...");
        menu.addSeparator();
        add(exportEdit, "Export WAV...", "Ctrl+E");
        add(cancelEdit, "Cancel processing");
        return menu;
    }

    void menuItemSelected(int item, int) override
    {
        if (item == combinedWaveform || item == stereoWaveform)
        {
            waveform.display.setChannelDisplayMode(item == combinedWaveform
                ? WaveformView::ChannelDisplayMode::combined : WaveformView::ChannelDisplayMode::separate);
            menuItemsChanged();
            return;
        }
        if (!editItemEnabled(item))
            return;
        switch (item)
        {
            case gainEdit: showEditDialog(gainEdit); break;
            case normaliseEdit: showEditDialog(normaliseEdit); break;
            case fadeInEdit: showEditDialog(fadeInEdit); break;
            case fadeOutEdit: showEditDialog(fadeOutEdit); break;
            case trimSilenceEdit: showEditDialog(trimSilenceEdit); break;
            case reverseEdit: if (owner.onReverseRequested) owner.onReverseRequested(); break;
            case cropEdit: if (owner.onCropRequested) owner.onCropRequested(); break;
            case removeDcEdit: if (owner.onRemoveDcOffsetRequested) owner.onRemoveDcOffsetRequested(); break;
            case invertPolarityEdit: if (owner.onInvertPolarityRequested) owner.onInvertPolarityRequested(); break;
            case undoEdit: if (owner.onUndoRequested) owner.onUndoRequested(); break;
            case redoEdit: if (owner.onRedoRequested) owner.onRedoRequested(); break;
            case discardEdit: if (owner.onDiscardRequested) owner.onDiscardRequested(); break;
            case exportEdit: if (owner.onExportRequested) owner.onExportRequested(); break;
            case cancelEdit: if (owner.onCancelEditRequested) owner.onCancelEditRequested(); break;
            default: break;
        }
    }

    void showEditDialog(EditItem item)
    {
        if (editDialog != nullptr)
            return;
        const auto fading = item == fadeInEdit || item == fadeOutEdit;
        const auto normalising = item == normaliseEdit;
        const auto trimming = item == trimSilenceEdit;
        const juce::String title(trimming ? "Trim silence"
            : fading ? (item == fadeInEdit ? "Fade in" : "Fade out") : (normalising ? "Normalise" : "Gain"));
        if (trimming)
        {
            trimControls = std::make_unique<TrimControls>(lastTrimThreshold, lastTrimPadding);
        }
        else if (fading)
        {
            fadeControls = std::make_unique<FadeControls>(lastFadeShape);
        }
        else
        {
            levelControls = std::make_unique<LevelControls>(
                normalising ? "Target dBFS" : "Gain dB", normalising ? "Normalise target" : "Edit gain",
                normalising ? lastNormalise : lastGain, normalising ? 0.0 : 24.0);
            if (!normalising)
                levelControls->level.setTooltip("Peaks above full scale are hard-clipped.");
        }
        editDialog = std::make_unique<juce::AlertWindow>(title, juce::String(),
            juce::MessageBoxIconType::NoIcon, &owner);
        editDialog->setLookAndFeel(&lookAndFeel);
        if (trimming)
            editDialog->addCustomComponent(trimControls.get());
        else if (fading)
            editDialog->addCustomComponent(fadeControls.get());
        else
            editDialog->addCustomComponent(levelControls.get());
        editDialog->addButton("Apply", 1, juce::KeyPress(juce::KeyPress::returnKey));
        editDialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        editDialog->sendLookAndFeelChange();
        const juce::Component::SafePointer<DesktopLayout> safe(&owner);
        const auto source = editSnapshot.source;
        const auto audition = editSnapshot.auditionFile;
        const auto region = lastSnapshot.region;
        editDialog->enterModalState(true, juce::ModalCallbackFunction::create(
            [safe, source, audition, region, item, title, trimming](int result)
        {
            if (safe == nullptr)
                return;
            const auto decibels = safe->impl->levelControls ? safe->impl->levelControls->level.getValue() : 0.0;
            const auto shape = safe->impl->fadeControls ? safe->impl->fadeControls->getShape()
                                                       : EditSession::FadeShape::linear;
            const auto threshold = safe->impl->trimControls ? safe->impl->trimControls->threshold.level.getValue() : 0.0;
            const auto padding = safe->impl->trimControls ? safe->impl->trimControls->padding.level.getValue() : 0.0;
            juce::MessageManager::callAsync([safe, source, audition, region, item, title, trimming,
                                            result, decibels, shape, threshold, padding]
            {
                if (safe == nullptr)
                    return;
                safe->impl->editDialog.reset();
                safe->impl->levelControls.reset();
                safe->impl->fadeControls.reset();
                safe->impl->trimControls.reset();
                if (result == 1)
                {
                    if (!safe->impl->editItemEnabled(item) || source != safe->impl->editSnapshot.source
                        || (trimming ? audition != safe->impl->editSnapshot.auditionFile
                                     : region != safe->impl->lastSnapshot.region))
                    {
                        safe->impl->editSnapshot.message = "The sample or selection changed. Reopen "
                            + title + " before applying.";
                        juce::Logger::writeToLog(safe->impl->editSnapshot.message);
                        safe->updatePreview(safe->impl->lastSnapshot);
                        return;
                    }
                    if (trimming)
                    {
                        safe->impl->lastTrimThreshold = threshold;
                        safe->impl->lastTrimPadding = padding;
                        if (safe->onTrimSilenceRequested)
                            safe->onTrimSilenceRequested(threshold, padding);
                    }
                    else if (item == fadeInEdit || item == fadeOutEdit)
                    {
                        safe->impl->lastFadeShape = shape;
                        if (safe->onFadeRequested)
                            safe->onFadeRequested(item == fadeInEdit ? EditSession::FadeDirection::in
                                                                     : EditSession::FadeDirection::out, shape);
                    }
                    else if (item == normaliseEdit)
                    {
                        safe->impl->lastNormalise = decibels;
                        if (safe->onNormaliseRequested)
                            safe->onNormaliseRequested(decibels);
                    }
                    else
                    {
                        safe->impl->lastGain = decibels;
                        if (safe->onGainRequested)
                            safe->onGainRequested(decibels);
                    }
                }
            });
        }), false);
    }

    void getAllToolbarItemIds(juce::Array<int>& ids) override
    {
        ids = { play, stop };
    }

    void getDefaultItemSet(juce::Array<int>& ids) override { getAllToolbarItemIds(ids); }

    juce::ToolbarItemComponent* createItem(int item) override
    {
        juce::Path path;
        juce::String label;
        juce::String tooltip;
        auto colour = lookAndFeel.findColour(juce::Label::textColourId);
        if (item == play)
        {
            label = "Play";
            tooltip = "Preview the selected sample (Space or Enter)";
            path.addTriangle(5, 3, 20, 12, 5, 21);
            colour = juce::Colour(0xff16844b);
        }
        else if (item == stop)
        {
            label = "Stop";
            tooltip = "Stop playback (Escape)";
            path.addRectangle(4, 4, 16, 16);
        }
        else
        {
            return nullptr;
        }
        auto icon = std::make_unique<juce::DrawablePath>();
        icon->setPath(path);
        icon->setFill(colour);
        auto* button = new juce::ToolbarButton(item, label, std::move(icon), nullptr);
        button->setTooltip(tooltip);
        button->onClick = [this, item]
        {
            if (item == play && owner.onPlayRequested) owner.onPlayRequested();
            else if (item == stop && owner.onStopRequested) owner.onStopRequested();
        };
        return button;
    }

    void enableItem(int item, bool enabled)
    {
        auto& toolbar = waveform.transport;
        for (int index = 0; index < toolbar.getNumItems(); ++index)
            if (toolbar.getItemId(index) == item)
                toolbar.getItemComponent(index)->setEnabled(enabled);
    }

    void darkModeSettingChanged() override
    {
        lookAndFeel.updateColours();
        owner.sendLookAndFeelChange();
        waveform.transport.clear();
        waveform.transport.addDefaultItems(*this);
        owner.updatePreview(lastSnapshot);
    }

    void resized()
    {
        auto bounds = owner.getLocalBounds();
        menuBar.setBounds(bounds.removeFromTop(ui::controlHeight));
        auto footer = bounds.removeFromBottom(ui::rowHeight).reduced(6, 0);
        const auto shortcutWidth = static_cast<int>(std::ceil(
            juce::GlyphArrangement::getStringWidth(shortcuts.getFont(), shortcuts.getText()))) + 10;
        shortcuts.setBounds(footer.removeFromRight(shortcutWidth));
        status.setBounds(footer);
        bounds.reduce(4, 4);
        juce::Component* panels[] { &waveform, &divider, &workspace };
        layout.layOutComponents(panels, 3, bounds.getX(), bounds.getY(), bounds.getWidth(),
                               bounds.getHeight(), true, true);
    }

    DesktopLayout& owner;
    DesktopLookAndFeel lookAndFeel;
    juce::MenuBarComponent menuBar;
    WaveformPane waveform;
    SampleWorkspace workspace;
    juce::StretchableLayoutManager layout;
    juce::StretchableLayoutResizerBar divider;
    juce::Label status;
    juce::Label shortcuts;
    juce::File currentFolder;
    std::unique_ptr<BrowserSettings> settings;
    AudioPreview::Snapshot lastSnapshot;
    EditSession::Snapshot editSnapshot;
    bool refreshingWaveform = false;
    std::unique_ptr<juce::FileChooser> chooser;
    double lastGain = -3.0, lastNormalise = -1.0;
    double lastTrimThreshold = -60.0, lastTrimPadding = 0.0;
    EditSession::FadeShape lastFadeShape = EditSession::FadeShape::linear;
    std::unique_ptr<LevelControls> levelControls;
    std::unique_ptr<FadeControls> fadeControls;
    std::unique_ptr<TrimControls> trimControls;
    std::unique_ptr<juce::AlertWindow> editDialog;
};

DesktopLayout::DesktopLayout(const juce::File& settingsFile)
{
    impl = std::make_unique<Impl>(*this, settingsFile);
}
DesktopLayout::~DesktopLayout() = default;
SampleBrowser& DesktopLayout::getSamples() { return impl->workspace.samples; }

void DesktopLayout::showSampleMenu()
{
    impl->menuBar.showMenu(0);
}

void DesktopLayout::showViewMenu()
{
    impl->menuBar.showMenu(1);
}

void DesktopLayout::showFolderChooser()
{
    if (impl->chooser != nullptr || !impl->workspace.isEnabled())
        return;
    impl->chooser = std::make_unique<juce::FileChooser>("Open a folder of WAV files",
                                                       impl->currentFolder, juce::String(),
                                                       true, false, this);
    const juce::Component::SafePointer<DesktopLayout> safe(this);
    impl->workspace.folders.openButton.setEnabled(false);
    impl->chooser->launchAsync(juce::FileBrowserComponent::openMode
                               | juce::FileBrowserComponent::canSelectDirectories,
                               [safe](const juce::FileChooser& chooser)
    {
        if (safe == nullptr)
            return;
        const auto folder = chooser.getResult();
        safe->impl->workspace.folders.openButton.setEnabled(true);
        if (folder != juce::File())
            safe->impl->workspace.folders.browser.setFolder(folder);
        juce::MessageManager::callAsync([safe]
        {
            if (safe != nullptr)
                safe->impl->chooser.reset();
        });
    });
}

bool DesktopLayout::folderBrowserHasFocus() const
{
    return impl->workspace.folders.browser.hasKeyboardFocus(true);
}

bool DesktopLayout::zoomToSelection()
{
    auto& display = impl->waveform.display;
    if (!display.canZoomToSelection())
        return false;

    display.zoomToSelection();
    impl->waveform.updateNavigationButtons();
    return true;
}

void DesktopLayout::clearSelection()
{
    auto& display = impl->waveform.display;
    const auto selected = !display.getSelection().isEmpty() || !impl->lastSnapshot.region.isEmpty();
    display.clearSelection();
    impl->lastSnapshot.region = {};
    impl->waveform.updateNavigationButtons();
    updatePreview(impl->lastSnapshot);
    if (selected && onSelectionChanged)
        onSelectionChanged({});
}

void DesktopLayout::updateWaveform(const WaveformData::Snapshot& snapshot, bool preserveNavigation)
{
    if (preserveNavigation && snapshot.state == WaveformData::State::loading)
    {
        impl->refreshingWaveform = true;
        impl->waveform.display.setEnabled(false);
        return;
    }
    impl->refreshingWaveform = false;
    impl->waveform.display.setWaveform(snapshot, preserveNavigation);
    impl->waveform.display.setSelection(impl->lastSnapshot.region);
    impl->waveform.display.setEnabled(impl->editSnapshot.state != EditSession::State::busy);
    impl->waveform.updateNavigationButtons();
}

void DesktopLayout::updateEditing(const EditSession::Snapshot& snapshot)
{
    const auto durationChanged = snapshot.state == EditSession::State::ready
        && snapshot.source == impl->editSnapshot.source && impl->editSnapshot.totalFrames > 0
        && snapshot.totalFrames != impl->editSnapshot.totalFrames;
    if (snapshot.state == EditSession::State::ready
        && snapshot.lastExport != impl->editSnapshot.lastExport)
        impl->workspace.samples.refreshAfterExport(snapshot.lastExport);
    impl->editSnapshot = snapshot;
    if (durationChanged)
    {
        clearSelection();
        impl->waveform.display.fitToWindow();
    }
    const auto processing = snapshot.state == EditSession::State::busy;
    auto& waveform = impl->waveform;
    impl->menuItemsChanged();
    waveform.display.setEnabled(!processing && !impl->refreshingWaveform);
    updatePreview(impl->lastSnapshot);
}

void DesktopLayout::updatePreview(const AudioPreview::Snapshot& snapshot)
{
    const auto regionChanged = snapshot.region != impl->lastSnapshot.region;
    impl->lastSnapshot = snapshot;
    if (regionChanged)
        impl->menuItemsChanged();
    impl->waveform.display.setPlaybackPosition(snapshot.positionSeconds);
    impl->waveform.updateNavigationButtons();
    auto positionText = snapshot.durationSeconds > 0
        ? formatTime(snapshot.positionSeconds) + " / " + formatTime(snapshot.durationSeconds)
        : juce::String("--:-- / --:--");
    const auto region = snapshot.region;
    if (snapshot.durationSeconds > 0 && snapshot.sampleRate > 0 && !region.isEmpty())
    {
        const auto start = static_cast<double>(region.getStart()) / snapshot.sampleRate;
        const auto end = static_cast<double>(region.getEnd()) / snapshot.sampleRate;
        positionText += "  Selection " + formatPreciseTime(start) + "-" + formatPreciseTime(end)
            + " (" + juce::String(end - start, 3) + " s)";
    }
    if (snapshot.durationSeconds > 0 && snapshot.loopEnabled)
        positionText += region.isEmpty() ? "  Loop: whole sample" : "  Loop: selection";
    impl->waveform.position.setText(positionText, juce::dontSendNotification);
    impl->waveform.position.setTooltip(positionText);
    impl->waveform.loop.setEnabled(snapshot.state != AudioPreview::State::empty
                                   && snapshot.state != AudioPreview::State::error);
    impl->waveform.loop.setToggleState(snapshot.loopEnabled, juce::dontSendNotification);
    auto message = snapshot.message;
    if (!snapshot.audioAvailable && snapshot.deviceMessage.isNotEmpty())
        message += (message.isEmpty() ? "" : "  ") + snapshot.deviceMessage;
    if (message.isEmpty())
        message = "Select a sample to preview.";
    if (impl->editSnapshot.message.isNotEmpty())
        message = impl->editSnapshot.message + (message.isEmpty() ? "" : "  " + message);
    if (impl->editSnapshot.needsExport)
        message += "  Unexported edits.";
    impl->status.setText(message, juce::dontSendNotification);
    impl->status.setTooltip(message);
    impl->status.setColour(juce::Label::textColourId, snapshot.state == AudioPreview::State::error
        || impl->editSnapshot.state == EditSession::State::error
        ? juce::Colour(0xffd13438) : findColour(juce::Label::textColourId));
    impl->enableItem(Impl::play, snapshot.audioAvailable && !snapshot.playRequested
        && impl->editSnapshot.state != EditSession::State::busy
        && (snapshot.state == AudioPreview::State::ready || snapshot.state == AudioPreview::State::loading));
    impl->enableItem(Impl::stop, canStopPreview(snapshot));
}

void DesktopLayout::paint(juce::Graphics& graphics)
{
    graphics.fillAll(findColour(juce::ResizableWindow::backgroundColourId));
}

void DesktopLayout::resized()
{
    if (impl != nullptr)
        impl->resized();
}
}
