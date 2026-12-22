// openTIT - directory listing (PC replacement of cellFsOpendir / cellFsReaddir).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace plat {

struct DirectoryEntry {
    std::string name;        // without the path
    uint64_t size = 0;       // files only
    bool isDirectory = false;
};

// The entries of a directory given by its game path, "." and ".." left out. False when
// it cannot be opened.
bool ListDirectory(const char* gamePath, std::vector<DirectoryEntry>& entriesOut);

} // namespace plat
