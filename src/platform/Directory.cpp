#include "platform/Directory.h"

#include <filesystem>

#include "platform/Platform.h"
#include "platform/UserFiles.h"

namespace plat {

bool ListDirectory(const char* gamePath, std::vector<DirectoryEntry>& entriesOut)
{
    namespace fs = std::filesystem;
    std::error_code error;
    fs::directory_iterator it(HostPath(ToHostPath(gamePath)), error);
    if (error)
        return false;
    for (const fs::directory_iterator end; it != end; it.increment(error)) {
        if (error)
            return false;
        DirectoryEntry entry;
        entry.name = ToUtf8(it->path().filename());
        std::error_code ignored;
        entry.isDirectory = it->is_directory(ignored);
        if (!entry.isDirectory) {
            const std::uintmax_t size = it->file_size(ignored);
            entry.size = ignored ? 0 : size;
        }
        entriesOut.push_back(std::move(entry));
    }
    return !error;
}

} // namespace plat
