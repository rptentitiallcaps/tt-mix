#include "LibraryQuery.h"

#include <cmath>
#include <sstream>

namespace ttmix::sampler
{
namespace
{
    int tonicOf (char c)
    {
        switch (c)
        {
            case 'c': return 0;
            case 'd': return 2;
            case 'e': return 4;
            case 'f': return 5;
            case 'g': return 7;
            case 'a': return 9;
            case 'b': return 11;
            default: return -1;
        }
    }

    // Whole word only ("am" must not match "samples").
    bool containsWord (const std::string& text, const std::string& w)
    {
        auto isAlnum = [] (char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '#'; };
        for (size_t at = text.find (w); at != std::string::npos; at = text.find (w, at + 1))
        {
            const bool startOk = at == 0 || ! isAlnum (text[at - 1]);
            const size_t end = at + w.size();
            const bool endOk = end >= text.size() || ! isAlnum (text[end]);
            if (startOk && endOk)
                return true;
        }
        return false;
    }

    bool tempoClose (double a, double b)
    {
        return a > 0.0 && b > 0.0 && std::abs (a - b) <= 2.0;
    }
}

LibraryQuery parseLibraryQuery (const std::string& text)
{
    LibraryQuery q;
    std::istringstream in (text);
    std::string w;
    while (in >> w)
    {
        if (w == "loop" || w == "loops")
        {
            q.loopsOnly = true;
            continue;
        }
        if (w == "one" || w == "oneshot" || w == "one-shot")
        {
            q.oneShotsOnly = true;
            continue;
        }
        if (w == "*" || w == "fav")
        {
            q.favouritesOnly = true;
            continue;
        }
        LibraryQuery::Word word;
        word.text = w;

        // Tempo: digits, optionally followed by "bpm".
        std::string digits = w;
        if (digits.size() > 3 && digits.compare (digits.size() - 3, 3, "bpm") == 0)
            digits.resize (digits.size() - 3);
        if (! digits.empty() && digits.find_first_not_of ("0123456789") == std::string::npos && digits.size() <= 3)
        {
            const double v = std::stod (digits);
            if (v >= 40.0 && v <= 240.0)
                word.bpm = v;
        }

        // Key: a letter, optional # or b, optional m (or "min" / "maj").
        if (! w.empty() && tonicOf (w[0]) >= 0)
        {
            size_t i = 1;
            int tonic = tonicOf (w[0]);
            if (i < w.size() && (w[i] == '#' || w[i] == 'b'))
            {
                tonic = (tonic + (w[i] == '#' ? 1 : 11)) % 12;
                ++i;
            }
            const std::string rest = w.substr (i);
            if (rest.empty() || rest == "maj")
            {
                word.keyTonic = tonic;
                word.keyModeGiven = rest == "maj";
            }
            else if (rest == "m" || rest == "min")
            {
                word.keyTonic = tonic;
                word.keyMinor = true;
                word.keyModeGiven = true;
            }
        }
        q.words.push_back (std::move (word));
    }
    return q;
}

bool matchesLibraryQuery (const LibraryQuery& q, const LibraryItem& item)
{
    if (q.loopsOnly && ! item.loop)
        return false;
    if (q.oneShotsOnly && item.loop)
        return false;
    if (q.favouritesOnly && ! item.favourite)
        return false;
    for (const auto& w : q.words)
    {
        const bool found = w.keyTonic >= 0 ? containsWord (item.search, w.text) : item.search.find (w.text) != std::string::npos;
        if (found)
            continue;
        if (w.bpm > 0.0 && (tempoClose (item.bpm, w.bpm) || tempoClose (item.bpm * 2.0, w.bpm) || tempoClose (item.bpm * 0.5, w.bpm)))
            continue;
        if (w.keyTonic >= 0 && item.keyTonic == w.keyTonic && (! w.keyModeGiven || item.keyMinor == w.keyMinor))
            continue;
        return false;
    }
    return true;
}
} // namespace ttmix::sampler
