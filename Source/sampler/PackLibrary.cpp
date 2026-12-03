#include "PackLibrary.h"
#include "dsp/SoundClass.h"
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
    favourites.addLines (settings->getValue ("favourites"));
    favourites.removeEmptyStrings();
    disabledFolders.addLines (settings->getValue ("disabledFolders"));
    disabledFolders.removeEmptyStrings();
    hiddenFolders.addLines (settings->getValue ("hiddenFolders"));
    hiddenFolders.removeEmptyStrings();
    if (auto xml = juce::parseXML (settings->getValue ("collections")))
        for (auto* c : xml->getChildWithTagNameIterator ("C"))
        {
            Collection col;
            col.name = c->getStringAttribute ("name");
            for (auto* f : c->getChildWithTagNameIterator ("F"))
                col.files.addIfNotAlreadyThere (f->getStringAttribute ("p"));
            collections.push_back (std::move (col));
        }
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

void PackLibrary::applyInfo (Entry& e, const CacheItem& c)
{
    e.analysed = true;
    e.bpm = c.bpm;
    e.keyTonic = c.keyTonic;
    e.keyMinor = c.keyMinor;
    e.note = c.note;
    e.seconds = c.seconds;
    e.levelDb = c.levelDb;
    e.bands = c.bands;
    // What the sound says, when the name said nothing (or little), or clearly the wrong thing.
    if (soundsLikeLoop (c.bpm, (double) c.seconds))
        e.loop = true;
    if (! e.loop && c.soundClass > 0 && c.soundClass < numTags)
        e.tag = combineTags (e.tag, (Tag) c.soundClass, (double) c.seconds);
    if (e.tag == Tag::Other && ! e.loop && c.note >= 0.0f)
        e.tag = c.note < 48.0f ? Tag::Bass : Tag::Keys;
    // The kind can be typed in the search box ("piano", "chuong").
    if (e.tag != Tag::Other)
        e.search << " " << juce::String::fromUTF8 (tagName (e.tag)).toLowerCase();
}

void PackLibrary::run()
{
    loadCache();
    for (;;)
    {
        scanning.store (true);
        const bool changed = scan();
        scanning.store (false);
        if (changed)
            version.fetch_add (1);
        if (threadShouldExit())
            break;
        analyseNew();
        if (cacheDirty)
            saveCache();
        // New files in the pack folders show up within a minute.
        if (threadShouldExit())
            break;
        wait (60000);
        if (threadShouldExit())
            break;
    }
    if (cacheDirty)
        saveCache();
}

bool PackLibrary::scan()
{
    std::vector<Entry> found;
    const auto roots = getFolders();
    juce::StringArray favs;
    {
        const juce::ScopedLock sl (lock);
        favs = favourites;
    }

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
            e.size = it.getFileSize();
            const auto nameLower = e.name.toLowerCase();
            const auto foldersLower = file.getParentDirectory().getRelativePathFrom (root).toLowerCase()
                                      + " " + root.getFileName().toLowerCase();
            e.tag = guessTag (nameLower.toStdString(), foldersLower.toStdString());
            e.loop = looksLikeLoop (nameLower.toStdString(), foldersLower.toStdString());
            e.search = nameLower + " " + foldersLower;
            e.favourite = favs.contains (file.getFullPathName());
            const auto c = cache.find (file.getFullPathName());
            if (c != cache.end() && c->second.size == e.size && c->second.modified == it.getModificationTime().toMilliseconds())
                applyInfo (e, c->second);
            found.push_back (std::move (e));
        }
    }
    if (threadShouldExit())
        return false;

    std::sort (found.begin(), found.end(), [] (const Entry& a, const Entry& b) {
        return a.name.compareNatural (b.name) < 0;
    });
    int analysed = 0;
    for (const auto& e : found)
        analysed += e.analysed ? 1 : 0;

    const juce::ScopedLock sl (lock);
    bool same = found.size() == entries.size() && version.load() > 0;
    for (size_t i = 0; same && i < found.size(); ++i)
        same = found[i].file == entries[i].file && found[i].size == entries[i].size;
    if (same)
        return false;
    entries = std::move (found);
    analysedCount.store (analysed);
    return true;
}

void PackLibrary::analyseNew()
{
    std::vector<std::pair<size_t, juce::File>> todo;
    {
        const juce::ScopedLock sl (lock);
        for (size_t i = 0; i < entries.size(); ++i)
            if (! entries[i].analysed)
                todo.emplace_back (i, entries[i].file);
    }
    int sinceUpdate = 0, sinceSave = 0;
    for (const auto& [index, file] : todo)
    {
        if (threadShouldExit())
            break;
        CacheItem c;
        c.size = file.getSize();
        c.modified = file.getLastModificationTime().toMilliseconds();
        juce::String error;
        if (auto smp = loadSample (file, error, false, true))
        {
            c.bpm = smp->info.bpm;
            c.keyTonic = smp->info.keyTonic;
            c.keyMinor = smp->info.keyMinor;
            c.note = smp->info.note;
            c.seconds = (float) ((double) smp->length / juce::jmax (1.0, smp->sampleRate));
            c.soundClass = smp->info.soundClass;
            c.levelDb = smp->info.levelDb;
            c.bands = smp->info.bands;
        }
        cache[file.getFullPathName()] = c;
        cacheDirty = true;
        {
            const juce::ScopedLock sl (lock);
            if (index < entries.size() && entries[index].file == file)
                applyInfo (entries[index], c);
        }
        analysedCount.fetch_add (1);
        if (++sinceUpdate >= 24)
        {
            sinceUpdate = 0;
            version.fetch_add (1);
        }
        if (++sinceSave >= 200)
        {
            sinceSave = 0;
            saveCache();
        }
    }
    if (sinceUpdate > 0)
        version.fetch_add (1);
}

void PackLibrary::loadCache()
{
    const auto file = settings->getFile().getSiblingFile ("library-cache.xml");
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr)
        return;
    for (auto* f : xml->getChildIterator())
    {
        // Saved before sounds were classified, or before their level and spectrum were measured:
        // analysed again.
        if (! f->hasAttribute ("c") || f->getIntAttribute ("v") < 2)
            continue;
        CacheItem c;
        c.soundClass = f->getIntAttribute ("c", -1);
        c.size = f->getStringAttribute ("s").getLargeIntValue();
        c.modified = f->getStringAttribute ("m").getLargeIntValue();
        c.bpm = f->getDoubleAttribute ("b");
        c.keyTonic = juce::jlimit (-1, 11, f->getIntAttribute ("k", -1));
        c.keyMinor = f->getBoolAttribute ("mi");
        c.note = (float) f->getDoubleAttribute ("n", -1.0);
        c.seconds = (float) f->getDoubleAttribute ("d");
        c.levelDb = (float) f->getDoubleAttribute ("lv", -120.0);
        {
            const auto parts = juce::StringArray::fromTokens (f->getStringAttribute ("bd"), ",", "");
            for (int k = 0; k < (int) c.bands.size() && k < parts.size(); ++k)
                c.bands[(size_t) k] = parts[k].getFloatValue();
        }
        cache[f->getStringAttribute ("p")] = c;
    }
}

void PackLibrary::saveCache()
{
    juce::XmlElement root ("LibraryCache");
    for (const auto& [path, c] : cache)
    {
        if (! juce::File (path).existsAsFile())
            continue;
        auto* f = root.createNewChildElement ("F");
        f->setAttribute ("p", path);
        f->setAttribute ("s", juce::String (c.size));
        f->setAttribute ("m", juce::String (c.modified));
        if (c.bpm > 0.0)
            f->setAttribute ("b", c.bpm);
        if (c.keyTonic >= 0)
        {
            f->setAttribute ("k", c.keyTonic);
            f->setAttribute ("mi", c.keyMinor);
        }
        if (c.note >= 0.0f)
            f->setAttribute ("n", (double) c.note);
        f->setAttribute ("d", (double) c.seconds);
        f->setAttribute ("c", c.soundClass);
        f->setAttribute ("v", 2);
        if (c.levelDb > -119.0f)
        {
            f->setAttribute ("lv", (double) c.levelDb);
            juce::StringArray parts;
            for (float b : c.bands)
                parts.add (juce::String (b, 3));
            f->setAttribute ("bd", parts.joinIntoString (","));
        }
    }
    root.writeTo (settings->getFile().getSiblingFile ("library-cache.xml"));
    cacheDirty = false;
}

std::vector<PackLibrary::Entry> PackLibrary::getEntries() const
{
    const juce::ScopedLock sl (lock);
    return entries;
}

juce::File PackLibrary::findByName (const juce::String& fileName, juce::int64 size) const
{
    const juce::ScopedLock sl (lock);
    juce::File byName;
    for (const auto& e : entries)
        if (e.file.getFileName().equalsIgnoreCase (fileName))
        {
            if (size < 0 || e.size == size)
                return e.file;
            if (byName == juce::File())
                byName = e.file;
        }
    return byName;
}

bool PackLibrary::isFavourite (const juce::File& f) const
{
    const juce::ScopedLock sl (lock);
    return favourites.contains (f.getFullPathName());
}

void PackLibrary::setFavourite (const juce::File& f, bool on)
{
    {
        const juce::ScopedLock sl (lock);
        const auto path = f.getFullPathName();
        if (on == favourites.contains (path))
            return;
        if (on)
            favourites.add (path);
        else
            favourites.removeString (path);
        for (auto& e : entries)
            if (e.file == f)
                e.favourite = on;
    }
    settings->setValue ("favourites", favourites.joinIntoString ("\n"));
    settings->saveIfNeeded();
    version.fetch_add (1);
}

// ---- Packs on / off, hidden folders, collections -----------------------------------------

void PackLibrary::savePrefs()
{
    juce::XmlElement root ("Collections");
    {
        const juce::ScopedLock sl (lock);
        settings->setValue ("disabledFolders", disabledFolders.joinIntoString ("\n"));
        settings->setValue ("hiddenFolders", hiddenFolders.joinIntoString ("\n"));
        for (const auto& col : collections)
        {
            auto* c = root.createNewChildElement ("C");
            c->setAttribute ("name", col.name);
            for (const auto& f : col.files)
                c->createNewChildElement ("F")->setAttribute ("p", f);
        }
    }
    settings->setValue ("collections", root.toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()));
    settings->saveIfNeeded();
    version.fetch_add (1);
}

bool PackLibrary::isFolderEnabled (const juce::File& f) const
{
    const juce::ScopedLock sl (lock);
    return ! disabledFolders.contains (f.getFullPathName());
}

void PackLibrary::setFolderEnabled (const juce::File& f, bool on)
{
    {
        const juce::ScopedLock sl (lock);
        if (on)
            disabledFolders.removeString (f.getFullPathName());
        else
            disabledFolders.addIfNotAlreadyThere (f.getFullPathName());
    }
    savePrefs();
}

juce::StringArray PackLibrary::getDisabledFolders() const
{
    const juce::ScopedLock sl (lock);
    return disabledFolders;
}

juce::StringArray PackLibrary::getHiddenFolders() const
{
    const juce::ScopedLock sl (lock);
    return hiddenFolders;
}

void PackLibrary::setFolderHidden (const juce::File& f, bool hide)
{
    {
        const juce::ScopedLock sl (lock);
        if (hide)
            hiddenFolders.addIfNotAlreadyThere (f.getFullPathName());
        else
            hiddenFolders.removeString (f.getFullPathName());
    }
    savePrefs();
}

void PackLibrary::showHiddenIn (const juce::File& pack)
{
    {
        const juce::ScopedLock sl (lock);
        for (int i = hiddenFolders.size(); --i >= 0;)
            if (juce::File (hiddenFolders[i]).isAChildOf (pack))
                hiddenFolders.remove (i);
    }
    savePrefs();
}

bool PackLibrary::isVisible (const Entry& e, const juce::Array<juce::File>& packs, const juce::StringArray& disabledPacks,
                             const juce::StringArray& hidden)
{
    if (juce::isPositiveAndBelow (e.folder, packs.size()) && disabledPacks.contains (packs.getReference (e.folder).getFullPathName()))
        return false;
    for (const auto& h : hidden)
        if (e.file.isAChildOf (juce::File (h)))
            return false;
    return true;
}

std::vector<PackLibrary::Collection> PackLibrary::getCollections() const
{
    const juce::ScopedLock sl (lock);
    return collections;
}

int PackLibrary::addCollection (const juce::String& name, const juce::StringArray& files)
{
    int index = 0;
    {
        const juce::ScopedLock sl (lock);
        Collection c;
        c.name = name.trim().isEmpty() ? juce::String ("Collection") : name.trim();
        for (const auto& f : files)
            c.files.addIfNotAlreadyThere (f);
        collections.push_back (std::move (c));
        index = (int) collections.size() - 1;
    }
    savePrefs();
    return index;
}

void PackLibrary::renameCollection (int index, const juce::String& name)
{
    {
        const juce::ScopedLock sl (lock);
        if (! juce::isPositiveAndBelow (index, (int) collections.size()) || name.trim().isEmpty())
            return;
        collections[(size_t) index].name = name.trim();
    }
    savePrefs();
}

void PackLibrary::removeCollection (int index)
{
    {
        const juce::ScopedLock sl (lock);
        if (! juce::isPositiveAndBelow (index, (int) collections.size()))
            return;
        collections.erase (collections.begin() + index);
    }
    savePrefs();
}

void PackLibrary::addToCollection (int index, const juce::StringArray& files)
{
    {
        const juce::ScopedLock sl (lock);
        if (! juce::isPositiveAndBelow (index, (int) collections.size()))
            return;
        for (const auto& f : files)
            collections[(size_t) index].files.addIfNotAlreadyThere (f);
    }
    savePrefs();
}

void PackLibrary::removeFromCollection (int index, const juce::StringArray& files)
{
    {
        const juce::ScopedLock sl (lock);
        if (! juce::isPositiveAndBelow (index, (int) collections.size()))
            return;
        for (const auto& f : files)
            collections[(size_t) index].files.removeString (f);
    }
    savePrefs();
}
} // namespace ttmix::sampler
