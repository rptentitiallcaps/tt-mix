#include "PackLibrary.h"
#include "SampleLoader.h"

namespace ttmix::sampler
{
namespace
{
    juce::PropertiesFile::Options settingsOptions()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "Bep Anh Trung 2";
        o.folderName = "Bep Anh Trung 2";
        o.filenameSuffix = ".settings";
        o.osxLibrarySubFolder = "Application Support";
        return o;
    }
}

PackLibrary::PackLibrary() : juce::Thread ("BAT2 library scan")
{
    settings = std::make_unique<juce::PropertiesFile> (settingsOptions());
    juce::StringArray paths;
    paths.addLines (settings->getValue ("packFolders"));
    for (auto& p : paths)
        if (p.isNotEmpty() && juce::File::isAbsolutePath (p))
            folders.add (juce::File (p));
    rescan();
}

PackLibrary::~PackLibrary()
{
    stopThread (4000);
}

juce::Array<juce::File> PackLibrary::getFolders() const
{
    const juce::ScopedLock sl (lock);
    return folders;
}

void PackLibrary::saveFolders()
{
    juce::StringArray paths;
    {
        const juce::ScopedLock sl (lock);
        for (auto& f : folders)
            paths.add (f.getFullPathName());
    }
    settings->setValue ("packFolders", paths.joinIntoString ("\n"));
    settings->saveIfNeeded();
}

void PackLibrary::addFolder (const juce::File& folder)
{
    {
        const juce::ScopedLock sl (lock);
        if (! folder.isDirectory() || folders.contains (folder))
            return;
        folders.add (folder);
    }
    saveFolders();
    rescan();
}

void PackLibrary::removeFolder (int index)
{
    {
        const juce::ScopedLock sl (lock);
        if (! juce::isPositiveAndBelow (index, folders.size()))
            return;
        folders.remove (index);
    }
    saveFolders();
    rescan();
}

void PackLibrary::rescan()
{
    stopThread (4000);
    startThread (juce::Thread::Priority::low);
}

void PackLibrary::run()
{
    scanning.store (true);
    std::vector<Entry> found;
    const auto roots = getFolders();

    for (int fi = 0; fi < roots.size() && ! threadShouldExit(); ++fi)
    {
        const auto& root = roots.getReference (fi);
        for (const auto& it : juce::RangedDirectoryIterator (root, true, audioFileWildcard(), juce::File::findFiles))
        {
            if (threadShouldExit() || (int) found.size() >= maxEntries)
                break;
            const auto file = it.getFile();
            Entry e;
            e.file = file;
            e.name = file.getFileNameWithoutExtension();
            e.folder = fi;
            const auto nameLower = e.name.toLowerCase();
            const auto foldersLower = file.getParentDirectory().getRelativePathFrom (root).toLowerCase()
                                      + " " + root.getFileName().toLowerCase();
            e.tag = guessTag (nameLower.toStdString(), foldersLower.toStdString());
            e.loop = looksLikeLoop (nameLower.toStdString(), foldersLower.toStdString());
            e.search = nameLower + " " + foldersLower;
            found.push_back (std::move (e));
        }
    }

    if (! threadShouldExit())
    {
        std::sort (found.begin(), found.end(), [] (const Entry& a, const Entry& b) {
            return a.name.compareNatural (b.name) < 0;
        });
        const juce::ScopedLock sl (lock);
        entries = std::move (found);
    }
    scanning.store (false);
    version.fetch_add (1);
}

std::vector<PackLibrary::Entry> PackLibrary::getEntries() const
{
    const juce::ScopedLock sl (lock);
    return entries;
}

juce::File PackLibrary::findByName (const juce::String& fileName) const
{
    const juce::ScopedLock sl (lock);
    for (const auto& e : entries)
        if (e.file.getFileName().equalsIgnoreCase (fileName))
            return e.file;
    return {};
}
} // namespace ttmix::sampler
