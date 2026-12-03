#pragma once

// The folders of one pack as a tree, with how many sounds each holds (its subfolders included).
// Built from the folders of the pack's sounds, relative to the pack ("" = the pack itself,
// "Drums/Kicks" = a subfolder). Message thread; no JUCE so it can be tested.

#include <algorithm>
#include <cctype>
#include <map>
#include <string>
#include <vector>

namespace ttmix::sampler
{
struct FolderNode
{
    std::string rel;            // path from the pack, '/' between folders ("" = the pack)
    std::string name;           // last part of rel
    int depth = 0;              // 0 = the pack
    int count = 0;              // sounds in it and below
    int parent = -1;
    std::vector<int> children;  // sorted by name
};

// Node 0 is the pack. fileDirs: the folder of each sound, relative to the pack.
inline std::vector<FolderNode> buildFolderTree (const std::vector<std::string>& fileDirs, const std::string& packName)
{
    std::vector<FolderNode> nodes (1);
    nodes[0].name = packName;
    std::map<std::string, int> index { { "", 0 } };

    auto nodeFor = [&] (const std::string& rel) {
        // Every folder on the way down exists before its children.
        int at = 0;
        size_t start = 0;
        while (start < rel.size())
        {
            size_t end = rel.find ('/', start);
            if (end == std::string::npos)
                end = rel.size();
            const std::string path = rel.substr (0, end);
            auto it = index.find (path);
            if (it == index.end())
            {
                FolderNode n;
                n.rel = path;
                n.name = rel.substr (start, end - start);
                n.depth = nodes[(size_t) at].depth + 1;
                n.parent = at;
                nodes.push_back (n);
                const int created = (int) nodes.size() - 1;
                nodes[(size_t) at].children.push_back (created);
                it = index.emplace (path, created).first;
            }
            at = it->second;
            start = end + 1;
        }
        return at;
    };

    for (const auto& d : fileDirs)
    {
        std::string rel = d;
        std::replace (rel.begin(), rel.end(), '\\', '/');
        while (! rel.empty() && rel.back() == '/')
            rel.pop_back();
        for (int n = nodeFor (rel); n >= 0; n = nodes[(size_t) n].parent)
            ++nodes[(size_t) n].count;
    }

    auto lower = [] (std::string s) {
        for (auto& c : s)
            c = (char) std::tolower ((unsigned char) c);
        return s;
    };
    for (auto& n : nodes)
        std::sort (n.children.begin(), n.children.end(), [&] (int a, int b) {
            return lower (nodes[(size_t) a].name) < lower (nodes[(size_t) b].name);
        });
    return nodes;
}
} // namespace ttmix::sampler
