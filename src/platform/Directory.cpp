#include "platform/Directory.h"

#include "platform/Platform.h"

namespace plat {

bool ListDirectory(const char* gamePath, std::vector<DirectoryEntry>& entriesOut)
{
    std::vector<HostEntry> entries;
    if (!ListHostFolder(ToHostPath(gamePath), entries))
        return false;
    for (HostEntry& found : entries) {
        DirectoryEntry entry;
        entry.name = std::move(found.name);
        entry.size = found.size;
        entry.isDirectory = found.isDirectory;
        entriesOut.push_back(std::move(entry));
    }
    return true;
}

} // namespace plat
