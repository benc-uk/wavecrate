#include "LibraryTree.h"
#include "UiMetrics.h"

#include <algorithm>

namespace wavecrate
{
class LibraryTree::Node final : public juce::TreeViewItem
{
public:
    Node(LibraryTree& t, LibraryFolder location, juce::String title)
        : tree(t), folder(std::move(location)), label(std::move(title)) {}
    ~Node() override { cancel.request_stop(); }

    bool mightContainSubItems() override { return !loaded || !children.empty(); }
    int getItemHeight() const override { return ui::rowHeight; }
    juce::String getUniqueName() const override
    {
        return folder.file.getFullPathName() + (folder.prefix.isEmpty() ? "" : "::" + folder.prefix);
    }
    juce::String getTooltip() override { return listing.error.isEmpty() ? getUniqueName() : listing.error; }
    juce::String getAccessibilityName() override
    {
        return folder.archive && folder.prefix.isEmpty() ? "ZIP pack: " + label : label;
    }
    void paintItem(juce::Graphics& g, int width, int height) override
    {
        if (isSelected())
            g.fillAll(tree.findColour(juce::DirectoryContentsDisplayComponent::highlightColourId));
        g.setColour(tree.findColour(juce::Label::textColourId));
        const float iconTop = static_cast<float>(height / 2 - 5);
        g.drawRoundedRectangle(3.5f, iconTop, 16.0f, 11.0f, 2.0f, 1.0f);
        if (folder.archive && folder.prefix.isEmpty())
        {
            for (int i = 1; i < 5; ++i)
                g.fillRect(9 + i % 2 * 2, static_cast<int>(iconTop) + i * 2 - 1, 2, 2);
        }
        else
            g.drawLine(5.0f, iconTop - 1.5f, 11.0f, iconTop - 1.5f, 2.0f);
        g.setFont(juce::FontOptions(ui::textSize));
        g.drawText(label, 25, 0, juce::jmax(0, width - 25), height, juce::Justification::centredLeft);
    }

    void itemSelectionChanged(bool nowSelected) override
    {
        if (nowSelected)
        {
            if (!tree.selectingForRestore)
                tree.restoreTarget.reset();
            if (folder.archive)
                load();
            tree.triggerAsyncUpdate();
        }
        else if (loading && !isOpen())
        {
            cancel.request_stop();
            loading = false;
        }
    }
    void itemOpennessChanged(bool open) override
    {
        if (open)
        {
            if (!loaded)
                load();
            else
                showChildren();
        }
        else
        {
            if (tree.restoreTarget && isSelected())
            {
                tree.restoreTarget.reset();
                tree.triggerAsyncUpdate();
            }
            // Dropping descendants also cancels their outstanding directory reads.
            for (auto* item = tree.getSelectedItem(0); item != nullptr; item = item->getParentItem())
            {
                if (item == this)
                {
                    setSelected(true, true);
                    break;
                }
            }
            clearSubItems();
            cancel.request_stop();
            loading = loaded = false;
            children.clear();
            listing = {};
            if (isSelected() && folder.archive)
                load();
        }
    }

    void showChildren()
    {
        if (getNumSubItems() != 0 || !isOpen())
            return;
        for (const auto& child : children)
        {
            const auto title = child.prefix.isEmpty() ? child.file.getFileName()
                : child.prefix.dropLastCharacters(1).fromLastOccurrenceOf("/", false, false);
            addSubItem(new Node(tree, child, title));
        }
        treeHasChanged();
    }

    void load()
    {
        if (loading || loaded)
            return;
        loading = true;
        cancel = {};
        const auto token = cancel.get_token();
        tree.worker.addJob([this, location = folder, token]
        {
            if (token.stop_requested())
                return;
            std::vector<LibraryFolder> found;
            ZipFolder result;
            if (location.archive)
            {
                result = readZipFolder(location.file, location.prefix, token);
                for (const auto& child : result.folders)
                    found.push_back({ location.file, true, location.prefix + child + "/" });
            }
            else
            {
                std::error_code ec;
                const std::filesystem::path path(juce::File::addTrailingSeparator(
                    location.file.getFullPathName()).toWideCharPointer());
                for (std::filesystem::directory_iterator i(path, ec), end;
                     !ec && i != end && !token.stop_requested(); i.increment(ec))
                {
                    const juce::String name(i->path().filename().wstring().c_str());
                    const auto dir = i->is_directory(ec);
                    if (ec)
                        break;
                    if (dir || (name.endsWithIgnoreCase(".zip") && i->is_regular_file(ec)))
                        found.push_back({ location.file.getChildFile(name), !dir, {} });
                    if (ec)
                        break;
                }
                if (ec)
                    result.error = "Cannot list folders: " + juce::String(ec.message());
                std::sort(found.begin(), found.end(), [](const auto& a, const auto& b)
                {
                    return a.file.getFileName().compareNatural(b.file.getFileName()) < 0;
                });
            }
            if (token.stop_requested())
                return;
            juce::MessageManager::callAsync([this, token, result = std::move(result), found = std::move(found)]() mutable
            {
                // Destruction and completion both run on the message thread.
                if (token.stop_requested())
                    return;
                listing = std::move(result);
                children = std::move(found);
                loading = false;
                loaded = true;
                showChildren();
                if ((folder.archive || tree.restoreTarget) && isSelected())
                    tree.triggerAsyncUpdate();
                repaintItem();
            });
        });
    }

    LibraryTree& tree;
    const LibraryFolder folder;
    const juce::String label;
    std::stop_source cancel;
    std::vector<LibraryFolder> children;
    ZipFolder listing;
    bool loading = false, loaded = false;
};

LibraryTree::LibraryTree()
{
    setName("Library folders");
    setRootItemVisible(true);
    setDefaultOpenness(false);
}

LibraryTree::~LibraryTree()
{
    onFolder = {};
    onRestoreFailed = {};
    setRootItem(nullptr);
    root.reset();
    cancelPendingUpdate();
    worker.removeAllJobs(true, -1);
}

void LibraryTree::setFolder(const juce::File& folder, std::optional<LibraryFolder> restore)
{
    restoreTarget.reset();
    setRootItem(nullptr);
    root = std::make_unique<Node>(*this, LibraryFolder { folder, false, {} }, folder.getFullPathName());
    setRootItem(root.get());
    root->setOpen(true);
    root->setSelected(true, true);
    restoreTarget = std::move(restore);
}

juce::File LibraryTree::getRootFolder() const
{
    return root ? root->folder.file : juce::File();
}

bool LibraryTree::selectAncestor(const LibraryFolder& folder)
{
    for (auto* item = getSelectedItem(0); item != nullptr; item = item->getParentItem())
    {
        if (static_cast<Node*>(item)->folder == folder)
        {
            item->setSelected(true, true);
            scrollToKeepItemVisible(item);
            return true;
        }
    }
    return false;
}

void LibraryTree::handleAsyncUpdate()
{
    auto* item = static_cast<Node*>(getSelectedItem(0));
    if (item == nullptr)
        return;
    if (restoreTarget)
    {
        if (!item->loaded)
            return;
        const auto& target = *restoreTarget;
        const bool reached = item->folder.file == target.file && item->folder.archive == target.archive
                          && item->folder.prefix == target.prefix;
        if (!reached && item->listing.error.isEmpty())
        {
            // Follow only the saved branch, using the same directory jobs as manual navigation.
            for (int i = 0; i < item->getNumSubItems(); ++i)
            {
                auto* child = static_cast<Node*>(item->getSubItem(i));
                const auto& folder = child->folder;
                const bool onBranch = folder.file == target.file
                    ? folder.archive == target.archive && target.prefix.startsWith(folder.prefix)
                    : !folder.archive && target.file.isAChildOf(folder.file);
                if (onBranch)
                {
                    const juce::ScopedValueSetter<bool> restoring(selectingForRestore, true);
                    child->setOpen(true);
                    child->setSelected(true, true);
                    return;
                }
            }
        }
        restoreTarget.reset();
        if (!reached || item->listing.error.isNotEmpty())
        {
            const auto reason = item->listing.error.isNotEmpty() ? item->listing.error
                                                                 : juce::String("Saved folder not found.");
            if (onRestoreFailed)
                onRestoreFailed(reason);
            return;
        }
        scrollToKeepItemVisible(item);
    }
    if (onFolder)
        onFolder(item->folder, item->loaded ? &item->listing : nullptr);
}
}
