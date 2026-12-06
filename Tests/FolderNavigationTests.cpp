#include "DesktopLayout.h"
#include "LibraryTree.h"
#include "SampleBrowser.h"

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

namespace wavecrate
{
namespace
{
class NavigationTestFolder final
{
public:
    NavigationTestFolder()
        : root(juce::File::getCurrentWorkingDirectory().getChildFile("out")
                   .getChildFile("tests").getChildFile("navigation-" + juce::Uuid().toString())),
          opened(root.getChildFile("opened")),
          child(opened.getChildFile("child")),
          grandchild(child.getChildFile("grandchild"))
    {
        created = grandchild.createDirectory().wasOk()
            && opened.getChildFile("root.wav").replaceWithText("not audio")
            && opened.getChildFile("ignore.txt").replaceWithText("not audio")
            && child.getChildFile("child.WAV").replaceWithText("not audio")
            && grandchild.getChildFile("nested.wav").replaceWithText("not audio");
    }

    ~NavigationTestFolder()
    {
        root.deleteRecursively();
    }

    const juce::File root, opened, child, grandchild;
    bool created = false;
};

bool waitForNavigation(const std::function<bool()>& ready)
{
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 5000.0;

    while (!ready() && juce::Time::getMillisecondCounterHiRes() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);

    return ready();
}

template <typename ComponentType>
ComponentType* findComponent(juce::Component& component, const juce::String& name = {})
{
    if (auto* match = dynamic_cast<ComponentType*>(&component); match && (name.isEmpty() || match->getName() == name))
        return match;

    for (auto* child : component.getChildren())
    {
        if (auto* match = findComponent<ComponentType>(*child, name))
            return match;
    }

    return nullptr;
}

LibraryTree* folderBrowser(juce::Component& component)
{
    return findComponent<LibraryTree>(component);
}

juce::TreeViewItem* childItem(juce::TreeViewItem* parent, const juce::File& folder)
{
    if (parent != nullptr)
    {
        for (int index = 0; index < parent->getNumSubItems(); ++index)
        {
            auto* item = parent->getSubItem(index);
            if (item->getUniqueName() == folder.getFullPathName())
                return item;
        }
    }

    return nullptr;
}

bool waitForRoot(LibraryTree& tree, SampleBrowser& samples,
                 const juce::File& folder, int numChildren)
{
    return waitForNavigation([&]
    {
        auto* root = tree.getRootItem();
        return root != nullptr && root->getUniqueName() == folder.getFullPathName()
            && root->isOpen() && root->isSelected() && root->getNumSubItems() == numChildren
            && samples.getCurrentFolder() == folder && !samples.isLoading();
    });
}

class FolderNavigationTests final : public juce::UnitTest
{
public:
    FolderNavigationTests()
        : juce::UnitTest("Folder navigation", "WaveCrate")
    {
    }

    void runTest() override
    {
        testCase("Successful exports refresh the displayed folder without replacing the edited selection", [this]
        {
            NavigationTestFolder fixture;
            if (!require(fixture.created))
                return;
            const auto source = fixture.opened.getChildFile("root.wav");
            expect(source.deleteFile());
            {
                std::unique_ptr<juce::OutputStream> stream = source.createOutputStream();
                juce::WavAudioFormat format;
                auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions()
                    .withSampleRate(48000.0).withNumChannels(1).withBitsPerSample(16));
                if (!require(writer != nullptr))
                    return;
                juce::AudioBuffer<float> audio(1, 4800);
                audio.clear();
                expect(writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()));
            }
            DesktopLayout layout;
            auto* tree = folderBrowser(layout);
            if (!require(tree != nullptr))
                return;
            auto& samples = layout.getSamples();
            tree->setFolder(fixture.opened);
            if (!require(waitForRoot(*tree, samples, fixture.opened, 1)))
                return;

            EditSession session;
            int selections = 0;
            samples.onSelectionChanged = [&](const SampleSource& next)
            {
                ++selections;
                session.loadFile(next.local);
            };
            session.onStateChanged = [&] { layout.updateEditing(session.getSnapshot()); };
            samples.selectRow(0);
            if (!require(waitForNavigation([&] { return session.getSnapshot().state == EditSession::State::ready; })))
                return;
            session.applyGain({}, -6.0);
            if (!require(waitForNavigation([&] { return session.getSnapshot().state == EditSession::State::ready; })))
                return;
            const auto edited = session.getSnapshot();
            expect(edited.hasEdits && edited.canUndo);
            const auto exported = fixture.opened.getChildFile("a-exported.wav");
            session.exportTo(exported);
            if (!require(waitForNavigation([&]
            {
                return session.getSnapshot().state == EditSession::State::ready
                    && session.getSnapshot().lastExport == exported
                    && !samples.isLoading() && samples.getNumFiles() == 2;
            })))
                return;
            auto* table = findComponent<juce::TableListBox>(samples);
            if (!require(table != nullptr))
                return;
            expectEquals(table->getSelectedRow(), 1, "The source stays selected when a new filename sorts before it");
            expect(samples.getSelectedFile() == source);
            expectEquals(selections, 1, "Export refresh must not reload the original or discard editing history");
            const auto saved = session.getSnapshot();
            expect(saved.auditionFile == edited.auditionFile && saved.hasEdits && saved.canUndo && !saved.needsExport);
            auto* model = table->getTableListBoxModel();
            expect(waitForNavigation([&]
            {
                return model->getCellTooltip(0, 1) == exported.getFullPathName()
                    && model->getCellTooltip(0, 5) == "48 kHz";
            }), "The new export must receive ordinary background metadata");
            layout.updateEditing(saved);
            expect(!samples.isLoading(), "Repeated state updates must not repeatedly rescan the folder");

            session.exportTo(exported);
            if (!require(waitForNavigation([&] { return session.getSnapshot().state == EditSession::State::error; })))
                return;
            expect(!samples.isLoading() && samples.getNumFiles() == 2 && samples.getSelectedFile() == source);

            const auto elsewhere = fixture.child.getChildFile("exported.wav");
            session.exportTo(elsewhere);
            if (!require(waitForNavigation([&]
            {
                return session.getSnapshot().state == EditSession::State::ready
                    && session.getSnapshot().lastExport == elsewhere;
            })))
                return;
            expect(!samples.isLoading() && samples.getNumFiles() == 2 && samples.getSelectedFile() == source,
                   "An export to another folder must not replace or rescan the current listing");
            expectEquals(selections, 1);

            samples.refreshAfterExport(exported);
            tree->setFolder(fixture.child);
            expect(waitForRoot(*tree, samples, fixture.child, 1));
            expectEquals(samples.getNumFiles(), 2, "Navigation must discard a pending export refresh");
            expect(samples.getSelectedFile() == juce::File());
            samples.onSelectionChanged = {};
            session.onStateChanged = {};
        });

        testCase("Restart restores the selected real folder and falls back directly to home", [this]
        {
            NavigationTestFolder fixture;
            const auto settings = fixture.root.getChildFile("config").getChildFile("settings.xml");
            const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
            const auto sibling = fixture.opened.getChildFile("sibling");
            expect(sibling.createDirectory().wasOk());
            {
                DesktopLayout layout(settings);
                auto* tree = folderBrowser(layout);
                expect(waitForNavigation([&] { return layout.getSamples().getCurrentFolder() == home; }));
                tree->setFolder(fixture.opened);
                if (!require(waitForRoot(*tree, layout.getSamples(), fixture.opened, 2)))
                    return;
                auto* child = childItem(tree->getRootItem(), fixture.child);
                if (!require(child != nullptr))
                    return;
                child->setOpen(true);
                if (!require(waitForNavigation([&] { return childItem(child, fixture.grandchild) != nullptr; })))
                    return;
                childItem(child, fixture.grandchild)->setSelected(true, true);
                expect(waitForNavigation([&] { return layout.getSamples().getCurrentFolder() == fixture.grandchild; }));
            }
            {
                DesktopLayout layout(settings);
                auto* tree = folderBrowser(layout);
                expect(waitForNavigation([&] { return layout.getSamples().getCurrentFolder() == fixture.grandchild; }));
                expect(tree->getRootFolder() == fixture.opened);
                auto* child = childItem(tree->getRootItem(), fixture.child);
                expect(child && child->isOpen() && childItem(child, fixture.grandchild) == tree->getSelectedItem(0));
                auto* other = childItem(tree->getRootItem(), sibling);
                expect(other && !other->isOpen());
            }
            expect(fixture.child.moveFileTo(fixture.opened.getChildFile("renamed")));
            {
                DesktopLayout layout(settings);
                expect(waitForNavigation([&] { return layout.getSamples().getCurrentFolder() == home; }));
            }
            expect(settings.replaceWithText("invalid settings"));
            DesktopLayout layout(settings);
            expect(waitForNavigation([&] { return layout.getSamples().getCurrentFolder() == home; }));
        });

        testCase("A selection saved before library roots were recorded still restores with ancestors", [this]
        {
            NavigationTestFolder fixture;
            const auto settings = fixture.root.getChildFile("settings.xml");
            {
                juce::PropertiesFile legacy(settings, {});
                legacy.setValue("lastFolder", fixture.grandchild.getFullPathName());
                expect(legacy.saveIfNeeded());
            }
            DesktopLayout layout(settings);
            expect(waitForNavigation([&] { return layout.getSamples().getCurrentFolder() == fixture.grandchild; }));
            auto* selected = folderBrowser(layout)->getSelectedItem(0);
            auto* parent = selected ? selected->getParentItem() : nullptr;
            auto* grandparent = parent ? parent->getParentItem() : nullptr;
            expect(parent && parent->isOpen() && parent->getUniqueName() == fixture.child.getFullPathName());
            expect(grandparent && grandparent->isOpen() && grandparent->getUniqueName() == fixture.opened.getFullPathName());
            auto* menu = findComponent<juce::ComboBox>(layout, "Folder location");
            if (!require(menu != nullptr))
                return;
            expectEquals(menu->getText(), fixture.grandchild.getFullPathName());
            expectEquals(menu->getItemText(1), fixture.child.getFullPathName());
            expectEquals(menu->getItemText(2), fixture.opened.getFullPathName());
            const auto root = folderBrowser(layout)->getRootFolder();
            menu->setSelectedItemIndex(1, juce::sendNotificationSync);
            expect(waitForNavigation([&] { return layout.getSamples().getCurrentFolder() == fixture.child; }));
            expectEquals(menu->getText(), fixture.child.getFullPathName());
            expectEquals(menu->getItemText(1), fixture.opened.getFullPathName());
            expect(folderBrowser(layout)->getRootFolder() == root);
        });

        testCase("Restart restores pack root and exact nested ZIP selection, not a cache path", [this]
        {
            NavigationTestFolder fixture;
            const auto settings = fixture.root.getChildFile("settings.xml");
            const auto pack = fixture.opened.getChildFile("A & B.ZIP");
            const auto writePack = [&](const juce::String& path)
            {
                juce::ZipFile::Builder builder;
                builder.addFile(fixture.opened.getChildFile("root.wav"), 6, path);
                juce::TemporaryFile temp(pack);
                auto output = temp.getFile().createOutputStream();
                const bool wrote = output && builder.writeToStream(*output, nullptr);
                output.reset();
                return wrote && temp.overwriteTargetFileWithTemporary();
            };
            expect(writePack("Drums/Kicks/Kick.wav"));
            {
                DesktopLayout layout(settings);
                auto* tree = folderBrowser(layout);
                tree->setFolder(fixture.root);
                if (!require(waitForRoot(*tree, layout.getSamples(), fixture.root, 1)))
                    return;
                auto* opened = childItem(tree->getRootItem(), fixture.opened);
                if (!require(opened != nullptr))
                    return;
                opened->setOpen(true);
                if (!require(waitForNavigation([&] { return childItem(opened, pack) != nullptr; })))
                    return;
                auto* child = childItem(opened, pack);
                if (!require(child != nullptr))
                    return;
                child->setSelected(true, true);
                expect(waitForNavigation([&]
                {
                    return layout.getSamples().getCurrentFolder() == pack && !layout.getSamples().isLoading();
                }));
            }
            {
                DesktopLayout layout(settings);
                auto* tree = folderBrowser(layout);
                if (!require(waitForNavigation([&]
                {
                    return layout.getSamples().getCurrentFolder() == pack && !layout.getSamples().isLoading();
                })))
                    return;
                auto* node = tree->getSelectedItem(0);
                expect(tree->getRootFolder() == fixture.root);
                expectEquals(node->getUniqueName(), pack.getFullPathName());
                auto* drums = node->getSubItem(0);
                if (!require(drums != nullptr))
                    return;
                drums->setOpen(true);
                if (!require(waitForNavigation([&] { return drums->getNumSubItems() == 1; })))
                    return;
                drums->getSubItem(0)->setSelected(true, true);
                expect(waitForNavigation([&] { return layout.getSamples().getNumFiles() == 1; }));
            }
            {
                DesktopLayout layout(settings);
                expect(waitForNavigation([&] { return layout.getSamples().getNumFiles() == 1; }));
                auto* selected = folderBrowser(layout)->getSelectedItem(0);
                expect(selected && selected->getUniqueName() == pack.getFullPathName() + "::Drums/Kicks/");
                expect(layout.getSamples().getSelectedFile() == juce::File());
                auto* menu = findComponent<juce::ComboBox>(layout, "Folder location");
                if (!require(menu != nullptr))
                    return;
                expectEquals(menu->getText(), pack.getFullPathName() + "\\Drums\\Kicks");
                expectEquals(menu->getItemText(1), pack.getFullPathName() + "\\Drums");
                expectEquals(menu->getItemText(2), pack.getFullPathName());
                expectEquals(menu->getItemText(3), fixture.opened.getFullPathName());
            }
            expect(writePack("Drums/Other.wav"));
            DesktopLayout layout(settings);
            const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
            expect(waitForNavigation([&] { return layout.getSamples().getCurrentFolder() == home; }),
                   "A removed ZIP subfolder must not silently reopen the pack or its nearest parent");
        });

        testCase("ZIPs sit beside folders and implied subfolders list only their direct WAVs", [this]
        {
            NavigationTestFolder fixture;
            const auto pack = fixture.opened.getChildFile("Kit.ZIP");
            juce::ZipFile::Builder builder;
            for (auto path : { "Loose.wav", "Drums/Kick.WAV", "Drums/More/Other.wav", "Drums/Notes.txt" })
                builder.addFile(fixture.opened.getChildFile("root.wav"), 6, path);
            {
                auto output = pack.createOutputStream();
                expect(output && builder.writeToStream(*output, nullptr));
            }
            DesktopLayout layout;
            auto* tree = folderBrowser(layout);
            expect(tree != nullptr);
            if (!tree)
                return;
            auto& samples = layout.getSamples();
            tree->setFolder(fixture.opened);
            expect(waitForRoot(*tree, samples, fixture.opened, 2));
            auto* node = childItem(tree->getRootItem(), pack);
            expect(node != nullptr);
            if (!node)
                return;
            expectEquals(node->getNumSubItems(), 0);
            node->setSelected(true, true);
            node->setOpen(true);
            expect(waitForNavigation([&]
            {
                return samples.getCurrentFolder() == pack && !samples.isLoading()
                    && node->getNumSubItems() == 1;
            }));
            expectEquals(samples.getNumFiles(), 1);
            auto* drums = node->getSubItem(0);
            if (!drums)
                return;
            std::optional<ZipEntry> selected;
            samples.onSelectionChanged = [&](const SampleSource& source) { selected = source.entry; };
            samples.selectRow(0);
            expect(selected && selected->path == "Loose.wav");
            drums->setSelected(true, true);
            expect(waitForNavigation([&] { return !selected && !samples.isLoading(); }));
            expectEquals(samples.getNumFiles(), 1);
            samples.selectRow(0);
            expect(selected && selected->path == "Drums/Kick.WAV");
            auto* menu = findComponent<juce::ComboBox>(layout, "Folder location");
            if (!require(menu != nullptr))
                return;
            menu->setSelectedItemIndex(1, juce::sendNotificationSync);
            expect(waitForNavigation([&] { return tree->getSelectedItem(0) == node && !selected && !samples.isLoading(); }));
            samples.selectRow(0);
            expect(selected && selected->path == "Loose.wav");
            expectEquals(menu->getText(), pack.getFullPathName());
        });

        testCase("Opening exposes folders, not files, and deeper expansion is lazy", [this]
        {
            NavigationTestFolder fixture;
            expect(fixture.created);
            if (!fixture.created)
                return;

            const auto empty = fixture.opened.getChildFile("empty");
            expect(empty.createDirectory().wasOk());
            DesktopLayout layout;
            auto* tree = folderBrowser(layout);
            expect(tree != nullptr);
            if (tree == nullptr)
                return;

            tree->setFolder(fixture.opened);
            // Do not open the root here: Open must expose its children itself.
            const auto ready = waitForRoot(*tree, layout.getSamples(), fixture.opened, 2);
            expect(ready, "The opened root did not expose its immediate folders");
            if (!ready)
                return;

            auto* root = tree->getRootItem();
            expect(root->getItemHeight() >= 30, "Folder rows must leave space around the larger text");
            auto* child = childItem(root, fixture.child);
            expect(child != nullptr);
            expect(childItem(root, empty) != nullptr);
            expect(childItem(root, fixture.opened.getChildFile("root.wav")) == nullptr);
            expect(childItem(root, fixture.opened.getChildFile("ignore.txt")) == nullptr);
            if (child == nullptr)
                return;

            expect(!child->isOpen());
            expectEquals(child->getNumSubItems(), 0, "Closed descendants must not be preloaded");
            child->setOpen(true);
            expect(waitForNavigation([&]
            {
                return child->getNumSubItems() == 1
                    && childItem(child, fixture.grandchild) != nullptr;
            }), "Expanding a child did not reveal its grandchild folder");
            expect(childItem(child, fixture.child.getChildFile("child.WAV")) == nullptr);
            child->setOpen(false);
            expect(!child->isOpen());
            expect(waitForNavigation([&]
            {
                return !layout.getSamples().isLoading();
            }));
        });

        testCase("Tree selection changes samples, clears selection and returns to the parent", [this]
        {
            NavigationTestFolder fixture;
            expect(fixture.created);
            if (!fixture.created)
                return;

            std::vector<juce::File> selections;
            DesktopLayout layout;
            auto& samples = layout.getSamples();
            samples.onSelectionChanged = [&](const SampleSource& source) { selections.push_back(source.local); };
            auto* tree = folderBrowser(layout);
            expect(tree != nullptr);
            if (tree == nullptr)
                return;

            tree->setFolder(fixture.opened);
            const auto ready = waitForRoot(*tree, samples, fixture.opened, 1);
            expect(ready, "Initial folder scan timed out");
            if (!ready)
                return;

            expectEquals(samples.getNumFiles(), 1);
            samples.selectRow(0);
            expect(samples.getSelectedFile() == fixture.opened.getChildFile("root.wav"));
            selections.clear();

            auto* child = childItem(tree->getRootItem(), fixture.child);
            expect(child != nullptr);
            if (child == nullptr)
                return;

            child->setSelected(true, true);
            expect(waitForNavigation([&]
            {
                return !selections.empty() && !samples.isLoading();
            }), "Child selection or scan timed out");
            expect(tree->getSelectedItem(0) == child);
            expect(samples.getSelectedFile() == juce::File());
            expect(!selections.empty() && selections.back() == juce::File(),
                   "Changing folders must notify the preview that the old selection is cleared");
            expectEquals(samples.getNumFiles(), 1, "Only WAVs directly inside the child belong here");
            samples.selectRow(0);
            expect(samples.getSelectedFile() == fixture.child.getChildFile("child.WAV"));
            selections.clear();

            tree->getRootItem()->setSelected(true, true);
            expect(waitForNavigation([&]
            {
                return !selections.empty() && !samples.isLoading();
            }), "Parent selection or scan timed out");
            expect(waitForRoot(*tree, samples, fixture.opened, 1), "Parent folder was not selected");
            expect(samples.getSelectedFile() == juce::File());
            expect(!selections.empty() && selections.back() == juce::File());
            expectEquals(samples.getNumFiles(), 1);
            samples.selectRow(0);
            expect(samples.getSelectedFile() == fixture.opened.getChildFile("root.wav"));
        });

        testCase("Replacing the opened root removes stale folders and samples, including an empty root", [this]
        {
            NavigationTestFolder fixture;
            expect(fixture.created);
            if (!fixture.created)
                return;

            const auto replacement = fixture.root.getChildFile("replacement");
            const auto newChild = replacement.getChildFile("new-child");
            const auto empty = fixture.root.getChildFile("empty");
            expect(newChild.createDirectory().wasOk());
            expect(replacement.getChildFile("new.wav").replaceWithText("not audio"));
            expect(empty.createDirectory().wasOk());
            DesktopLayout layout;
            auto& samples = layout.getSamples();
            auto* tree = folderBrowser(layout);
            expect(tree != nullptr);
            if (tree == nullptr)
                return;

            tree->setFolder(fixture.opened);
            const auto initialReady = waitForRoot(*tree, samples, fixture.opened, 1);
            expect(initialReady, "Initial folder scan timed out");
            if (!initialReady)
                return;
            samples.selectRow(0);
            expect(samples.getSelectedFile() == fixture.opened.getChildFile("root.wav"));
            auto* oldChild = childItem(tree->getRootItem(), fixture.child);
            expect(oldChild != nullptr);
            if (oldChild == nullptr)
                return;
            oldChild->setSelected(true, true);
            expect(waitForNavigation([&]
            {
                return samples.getSelectedFile() == juce::File() && !samples.isLoading();
            }), "Child selection or scan timed out");
            samples.selectRow(0);
            expect(samples.getSelectedFile() == fixture.child.getChildFile("child.WAV"));

            tree->setFolder(replacement);
            const auto replacementReady = waitForRoot(*tree, samples, replacement, 1);
            expect(replacementReady, "Replacement folder scan timed out");
            if (!replacementReady)
                return;
            expect(childItem(tree->getRootItem(), fixture.child) == nullptr);
            expect(childItem(tree->getRootItem(), newChild) != nullptr);
            expect(samples.getSelectedFile() == juce::File());
            expectEquals(samples.getNumFiles(), 1);
            samples.selectRow(0);
            expect(samples.getSelectedFile() == replacement.getChildFile("new.wav"));

            tree->setFolder(empty);
            expect(waitForRoot(*tree, samples, empty, 0), "Empty root retained stale folders");
            expectEquals(samples.getNumFiles(), 0);
            expect(samples.getSelectedFile() == juce::File());
            expectEquals(samples.getStatusText(), juce::String("No WAV files in this folder."));
        });
    }
private:
    bool require(bool success)
    {
        expect(success);
        return success;
    }
};

FolderNavigationTests folderNavigationTests;
}
}
