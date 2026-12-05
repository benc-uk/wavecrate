#pragma once

#include "LibraryTree.h"

#include <juce_data_structures/juce_data_structures.h>

namespace wavecrate
{
class BrowserSettings final
{
public:
    explicit BrowserSettings(const juce::File& file) : properties(file, {}) {}

    ~BrowserSettings()
    {
        if (!properties.saveIfNeeded())
            juce::Logger::writeToLog("Cannot save WaveCrate settings: " + properties.getFile().getFullPathName());
    }

    static juce::File defaultFile()
    {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("WaveCrate").getChildFile("settings.xml");
    }

    struct Location
    {
        juce::File root;
        LibraryFolder selection;
    };

    std::optional<Location> lastLocation() const
    {
        auto path = properties.getValue("lastFolder");
        const bool archive = properties.containsKey("zipFolder");
        if (properties.isValidFile() && path.isEmpty() && !archive)
            return {};
        if (!archive && path.length() == 2 && path[1] == ':' && juce::CharacterFunctions::isLetter(path[0]))
            path = juce::File::addTrailingSeparator(path);
        const std::filesystem::path native(path.toWideCharPointer());
        if (!properties.isValidFile() || !native.is_absolute()
            || (archive && !path.endsWithIgnoreCase(".zip")))
        {
            juce::Logger::writeToLog("Invalid saved browser location. Opening Windows home.");
            return {};
        }
        LibraryFolder selection { juce::File(path), archive, properties.getValue("zipFolder") };
        const auto rootPath = properties.getValue("libraryRoot");
        if (std::filesystem::path(rootPath.toWideCharPointer()).is_absolute())
        {
            const juce::File root(rootPath);
            if ((!archive && selection.file == root) || selection.file.isAChildOf(root))
                return Location { root, selection };
        }
        // Earlier settings saved only the selection. Rebuild its ancestry from the drive or share.
        auto volume = native.root_path();
        if (path.startsWith("\\\\") && native.has_relative_path())
            volume /= *native.relative_path().begin();
        return Location { juce::File(volume.c_str()), selection };
    }

    void remember(const juce::File& root, const LibraryFolder& folder)
    {
        properties.setValue("libraryRoot", juce::File::addTrailingSeparator(root.getFullPathName()));
        properties.setValue("lastFolder", folder.archive ? folder.file.getFullPathName()
            : juce::File::addTrailingSeparator(folder.file.getFullPathName()));
        if (folder.archive)
            properties.setValue("zipFolder", folder.prefix);
        else
            properties.removeValue("zipFolder");
    }

private:
    juce::PropertiesFile properties;
};
}
