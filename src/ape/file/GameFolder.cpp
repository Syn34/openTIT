// openTIT - Finding and checking the user's copy of the game (see GameFolder.h).
#include "ape/file/GameFolder.h"

#include "ape/file/Psarc.h"
#include "ape/file/PsarcExport.h"
#include "ape/sys/ApeNameBook.h"
#include "platform/DiscImage.h"
#include "platform/Platform.h"
#include "platform/UserFiles.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <system_error>
#include <vector>

namespace ape::file {

namespace {

namespace fs = std::filesystem;

const char* const kArchiveName = "sly4.psarc";

// How far the search goes down from the folder given (a whole drive may be dropped), and up.
constexpr int kMaxDepth = 6;
constexpr int kMaxFolders = 20000;
constexpr int kMaxParents = 3;

std::string LowerName(const fs::path& path)
{
    std::string name = plat::ToUtf8(path.filename());
    for (char& c : name)
        if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    return name;
}

struct Search {
    fs::path archive;             // empty = not found
    fs::path gameFolder;          // a PS3_GAME or USRDIR folder seen on the way
    std::vector<fs::path> images; // disc images seen on the way
};

bool IsDiscImageName(const fs::path& path)
{
    const std::string name = LowerName(path);
    return name.size() > 4 && name.compare(name.size() - 4, 4, ".iso") == 0;
}

// Breadth first, so the copy nearest to the folder given wins.
void SearchBelow(const fs::path& start, int maxDepth, Search& search)
{
    struct Folder {
        fs::path path;
        int depth;
    };
    std::deque<Folder> open{ { start, 0 } };
    for (int visited = 0; !open.empty() && visited < kMaxFolders; ++visited) {
        const Folder folder = std::move(open.front());
        open.pop_front();
        const std::string folderName = LowerName(folder.path);
        if (folderName == "usrdir" || (folderName == "ps3_game" && search.gameFolder.empty()))
            search.gameFolder = folder.path;
        std::error_code ec;
        fs::directory_iterator it(folder.path, fs::directory_options::skip_permission_denied, ec);
        for (const fs::directory_iterator end; !ec && it != end; it.increment(ec)) {
            std::error_code ignored;
            if (LowerName(it->path()) == kArchiveName && !it->is_directory(ignored)) {
                search.archive = it->path();
                return;
            }
            if (IsDiscImageName(it->path()) && it->is_regular_file(ignored))
                search.images.push_back(it->path());
            // Links are not followed: they can lead in circles.
            if (folder.depth < maxDepth && !it->is_symlink(ignored) && it->is_directory(ignored))
                open.push_back({ it->path(), folder.depth + 1 });
        }
    }
}

std::string SizeText(uint64_t bytes)
{
    char text[32];
    if (bytes < 1000000u)
        std::snprintf(text, sizeof(text), "%.1f KB", double(bytes) / 1e3);
    else if (bytes < 100000000u)
        std::snprintf(text, sizeof(text), "%.1f MB", double(bytes) / 1e6);
    else
        std::snprintf(text, sizeof(text), "%.2f GB", double(bytes) / 1e9);
    return text;
}

GameFolder CheckArchive(const fs::path& archivePath)
{
    GameFolder result;
    const std::string name = plat::ToUtf8(archivePath);
    std::unique_ptr<plat::File> file = plat::File::OpenHost(name, plat::File::Mode::Read);
    if (!file) {
        result.problem = "Sly4.psarc was found but cannot be opened. Another program may be using it, or you may "
                         "not have permission to read it.";
        return result;
    }
    if (file->Size() == 0) {
        result.problem = "Sly4.psarc is empty (0 bytes). Copy it from your disc again.";
        return result;
    }
    char magic[4] = {};
    if (plat::IsInDiscImage(name) &&
        (file->Read(magic, sizeof(magic)) != sizeof(magic) || std::memcmp(magic, "PSAR", 4) != 0)) {
        result.problem = "This disc image is still encrypted, the way the disc itself is. The game needs a decrypted "
                         "copy of it.";
        return result;
    }
    file->Seek(0, SEEK_SET);
    std::string why;
    const std::unique_ptr<PsarcArchive> archive = PsarcArchive::Open(std::move(file), name.c_str(), &why);
    if (!archive) {
        result.problem = "Sly4.psarc was found but is damaged or not the right file: " + why + ".";
        return result;
    }
    if (archive->FileSize() < archive->RequiredSize()) {
        result.problem = "Sly4.psarc is incomplete: it is " + SizeText(archive->FileSize()) + " long but should be " +
                         SizeText(archive->RequiredSize()) + ". Copy it from your disc again.";
        return result;
    }
    result.usable = true;
    WriteArchiveFileList(*archive);
    for (const auto& [path, index] : archive->NamedEntries()) {
        const std::string file = path.substr(path.rfind('/') + 1);
        RememberName(file);
        RememberName(std::string_view(file).substr(0, file.find('.')));
    }
    result.root = plat::ToUtf8(archivePath.parent_path());
    plat::Log(plat::LogLevel::Info, "Game found: '%s', %s, %zu files\n", name.c_str(),
              SizeText(archive->FileSize()).c_str(), archive->EntryCount());
    return result;
}

// Path of Sly4.psarc in a mounted disc image; empty when it is not there.
std::string FindArchiveInImage(const std::string& image)
{
    std::deque<std::string> open{ image };
    while (!open.empty()) {
        const std::string folder = std::move(open.front());
        open.pop_front();
        std::vector<plat::HostEntry> entries;
        plat::ListHostFolder(folder, entries);
        for (const plat::HostEntry& entry : entries) {
            const std::string path = folder + "/" + entry.name;
            if (entry.isDirectory)
                open.push_back(path);
            else if (LowerName(plat::HostPath(entry.name)) == kArchiveName)
                return path;
        }
    }
    return std::string();
}

GameFolder CheckDiscImage(const fs::path& imagePath)
{
    GameFolder result;
    std::string image = plat::ToUtf8(imagePath);
    std::replace(image.begin(), image.end(), '\\', '/');
    if (!plat::MountDiscImage(image)) {
        result.problem = "This file cannot be read as a disc image: " + plat::ToUtf8(imagePath.filename()) + ".";
        return result;
    }
    const std::string archive = FindArchiveInImage(image);
    if (archive.empty()) {
        result.problem = "Sly4.psarc is not on this disc image. Is it the image of Sly Cooper: Thieves in Time?";
        return result;
    }
    return CheckArchive(plat::HostPath(archive));
}

} // namespace

GameFolder FindGameFolder(const std::string& path)
{
    std::error_code ec;
    fs::path start = fs::absolute(plat::HostPath(path), ec).lexically_normal();
    if (!start.has_filename())
        start = start.parent_path();   // a slash at the end
    GameFolder result;
    // A folder in a disc image, as it was saved: the image itself is the file above it.
    for (fs::path above = start; !above.empty() && above.has_filename(); above = above.parent_path())
        if (IsDiscImageName(above) && fs::is_regular_file(above, ec))
            return CheckDiscImage(above);
    if (!fs::exists(start, ec)) {
        result.problem = "This folder does not exist (any more): " + path;
        return result;
    }
    if (!fs::is_directory(start, ec)) {
        if (LowerName(start) == kArchiveName)
            return CheckArchive(start);
        start = start.parent_path();
    }

    Search search;
    SearchBelow(start, kMaxDepth, search);
    // A folder inside the game (Movies, say): look at the folders around it.
    for (int up = 0; up < kMaxParents && search.archive.empty() && start.has_parent_path() &&
                     start.parent_path() != start; ++up) {
        start = start.parent_path();
        SearchBelow(start, 0, search);
    }
    if (!search.archive.empty())
        return CheckArchive(search.archive);
    for (const fs::path& image : search.images) {
        result = CheckDiscImage(image);
        if (result.usable)
            return result;
    }
    if (!search.images.empty())
        return result;
    if (!search.gameFolder.empty())
        result.problem = "Sly4.psarc is missing. The game's folder is there (" + plat::ToUtf8(search.gameFolder.filename()) +
                         "), but this file, which holds nearly all of the game, is not in it.";
    else
        result.problem = "Sly4.psarc was not found in what you dropped. Drop the disc image (.iso) or "
                         "the folder PS3_GAME.";
    return result;
}

} // namespace ape::file
