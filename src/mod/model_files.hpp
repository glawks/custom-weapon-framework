// The files of a weapon's own model: a .glb and the pictures it names, copied from a tree of files
// (an installed game's prepared data, or a weapon mod's own folder) into another that keeps their
// places. No engine calls here.
#pragma once

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace model_files {

namespace fs = std::filesystem;

inline std::vector<char> read_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::vector<char>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

inline bool write_file(const fs::path& p, const std::vector<char>& data) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(out);
}

// The "uri" values in a .glb's JSON chunk (its external pictures).
inline std::vector<std::string> glb_uris(const std::vector<char>& glb) {
    std::vector<std::string> uris;
    if (glb.size() < 20 || std::memcmp(glb.data(), "glTF", 4) != 0) return uris;
    std::uint32_t len = 0;
    std::memcpy(&len, glb.data() + 12, 4);
    if (len > glb.size() - 20 || std::memcmp(glb.data() + 16, "JSON", 4) != 0) return uris;
    const std::string json(glb.data() + 20, len);
    std::size_t at = 0;
    while ((at = json.find("\"uri\"", at)) != std::string::npos) {
        const std::size_t open = json.find('"', json.find(':', at) + 1);
        const std::size_t close = open == std::string::npos ? open : json.find('"', open + 1);
        if (close == std::string::npos) break;
        const std::string uri = json.substr(open + 1, close - open - 1);
        if (uri.rfind("data:", 0) != 0) uris.push_back(uri);
        at = close + 1;
    }
    return uris;
}

// Whether `name` is the name of one folder (a game's or a mod's id).
inline bool one_folder(const std::string& name) {
    return !name.empty() && name != "." && name != ".." && name.find_first_of("/\\:") == std::string::npos;
}

// Whether `rel` (made normal) is a .glb that stays inside the tree it is in.
inline bool inside(const fs::path& rel) {
    return !rel.empty() && rel.is_relative() && !rel.has_root_path() && *rel.begin() != ".." && rel.extension() == ".glb";
}

// Copies `source`, which is `rel` in its tree, to `rel` in `tree`, with the pictures it names that
// stay in the tree. "" or what went wrong.
inline std::string copy(const fs::path& source, const fs::path& rel, const fs::path& tree, int* pictures) {
    const fs::path target = tree / rel;
    const std::vector<char> glb = read_file(source);
    if (glb.empty() || !write_file(target, glb)) {
        return "cannot copy " + source.u8string() + " to " + target.u8string();
    }
    for (const std::string& uri : glb_uris(glb)) {
        const fs::path in_tree = (rel.parent_path() / fs::u8path(uri)).lexically_normal();
        if (!in_tree.is_relative() || in_tree.has_root_path() || in_tree.empty() || *in_tree.begin() == "..") continue;
        const std::vector<char> bytes = read_file(source.parent_path() / fs::u8path(uri));
        if (bytes.empty() || !write_file(tree / in_tree, bytes)) return "cannot copy the picture " + uri;
        ++*pictures;
    }
    return "";
}

}  // namespace model_files
