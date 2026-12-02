#pragma once

// Search box of the library: words match the name and folders; a number from 40 to 240 also
// finds loops at that tempo (or half / double); a key ("am", "c#", "bb") also finds samples in
// that key; "loop", "one" and "*" keep only loops, one-shots or favourites.

#include <string>
#include <vector>

namespace ttmix::sampler
{
struct LibraryQuery
{
    struct Word
    {
        std::string text;
        double bpm = 0.0;     // > 0: the word may be a tempo
        int keyTonic = -1;    // >= 0: the word may be a key
        bool keyMinor = false;
        bool keyModeGiven = false;
    };
    std::vector<Word> words;
    bool loopsOnly = false, oneShotsOnly = false, favouritesOnly = false;
};

struct LibraryItem
{
    const std::string& search;  // lower-case name + folders
    bool loop = false;
    bool favourite = false;
    double bpm = 0.0;
    int keyTonic = -1;
    bool keyMinor = false;
};

// text: already lower-case.
LibraryQuery parseLibraryQuery (const std::string& text);
bool matchesLibraryQuery (const LibraryQuery&, const LibraryItem&);
} // namespace ttmix::sampler
