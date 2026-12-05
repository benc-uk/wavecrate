#pragma once

#include "ZipSamples.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace wavecrate
{
struct LibraryFolder
{
    juce::File file;
    bool archive = false;
    juce::String prefix;
    bool operator==(const LibraryFolder&) const = default;
};

class LibraryTree final : public juce::TreeView, private juce::AsyncUpdater
{
public:
    LibraryTree();
    ~LibraryTree() override;
    void setFolder(const juce::File& folder, std::optional<LibraryFolder> restore = {});
    juce::File getRootFolder() const;
    bool selectAncestor(const LibraryFolder& folder);
    // A null listing means the selected ZIP folder is still loading.
    std::function<void(const LibraryFolder&, const ZipFolder*)> onFolder;
    std::function<void(const juce::String&)> onRestoreFailed;

private:
    class Node;
    void handleAsyncUpdate() override;
    juce::ThreadPool worker { 1 };
    std::unique_ptr<Node> root;
    std::optional<LibraryFolder> restoreTarget;
    bool selectingForRestore = false;
};
}
