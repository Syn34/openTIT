// openTIT - Copying part of an archive into smaller ones (see PsarcExport.h).
#include "ape/file/PsarcExport.h"

#include "platform/Platform.h"
#include "platform/UserFiles.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <string_view>
#include <tuple>
#include <unordered_map>

namespace ape::file {

namespace {

constexpr uint32_t kTocEntrySize = 30;
constexpr uint32_t kNoBlocks = 0xFFFFFFFFu;
constexpr size_t kCopyChunk = 1u << 20;

using StoredEntry = PsarcArchive::StoredEntry;

void PutBig(std::vector<uint8_t>& out, uint64_t value, int bytes)
{
    for (int i = bytes - 1; i >= 0; --i)
        out.push_back(uint8_t(value >> (8 * i)));
}

int SlotBytes(uint32_t blockSize)
{
    int bytes = 1;
    while (bytes < 4 && (uint64_t(1) << (8 * bytes)) < blockSize)
        ++bytes;
    return bytes;
}

// One part being put together: the entries it takes and how long that makes it.
struct Part {
    std::vector<StoredEntry> entries;
    std::string manifest;
    uint64_t dataBytes = 0;
    uint64_t blocks = 0;

    void Add(StoredEntry entry)
    {
        if (!manifest.empty())
            manifest += '\n';
        manifest += entry.name;
        dataBytes += entry.storedSize;
        blocks += entry.blockSizes.size();
        entries.push_back(std::move(entry));
    }
    uint64_t FileBytes(uint32_t blockSize) const
    {
        const uint64_t manifestBlocks = manifest.size() / blockSize + 1;
        return psarc::Header::kSize + (entries.size() + 1) * kTocEntrySize +
               (blocks + manifestBlocks) * uint64_t(SlotBytes(blockSize)) + manifest.size() + dataBytes;
    }
};

// Header, table of contents and block sizes. The manifest is kept uncompressed, in blocks.
std::vector<uint8_t> BuildFront(const Part& part, uint32_t blockSize, uint32_t flags)
{
    const int slotBytes = SlotBytes(blockSize);
    std::vector<uint32_t> slots;
    for (size_t at = 0; at < part.manifest.size(); at += blockSize) {
        const size_t length = std::min<size_t>(blockSize, part.manifest.size() - at);
        slots.push_back(length == blockSize ? 0 : uint32_t(length));
    }
    std::vector<uint32_t> firstBlocks;
    for (const StoredEntry& entry : part.entries) {
        firstBlocks.push_back(entry.hasBlocks ? uint32_t(slots.size()) : kNoBlocks);
        slots.insert(slots.end(), entry.blockSizes.begin(), entry.blockSizes.end());
    }
    const uint64_t frontSize = psarc::Header::kSize + (part.entries.size() + 1) * uint64_t(kTocEntrySize) +
                               slots.size() * uint64_t(slotBytes);

    std::vector<uint8_t> out;
    for (char c : { 'P', 'S', 'A', 'R' })
        out.push_back(uint8_t(c));
    PutBig(out, 1, 2);
    PutBig(out, 3, 2);
    for (char c : { 'z', 'l', 'i', 'b' })
        out.push_back(uint8_t(c));
    PutBig(out, frontSize, 4);
    PutBig(out, kTocEntrySize, 4);
    PutBig(out, part.entries.size() + 1, 4);
    PutBig(out, blockSize, 4);
    PutBig(out, flags & ~psarc::kFlagTocSorted, 4);

    const uint8_t noDigest[16] = {};
    const auto putEntry = [&out](const uint8_t* digest, uint32_t firstBlock, uint64_t size, uint64_t offset) {
        out.insert(out.end(), digest, digest + 16);
        PutBig(out, firstBlock, 4);
        PutBig(out, size, 5);
        PutBig(out, offset, 5);
    };
    uint64_t offset = frontSize;
    putEntry(noDigest, 0, part.manifest.size(), offset);
    offset += part.manifest.size();
    for (size_t i = 0; i < part.entries.size(); ++i) {
        putEntry(part.entries[i].digest, firstBlocks[i], part.entries[i].size, offset);
        offset += part.entries[i].storedSize;
    }
    for (uint32_t slot : slots)
        PutBig(out, slot, slotBytes);
    return out;
}

std::string PartName(const std::string& folder, const std::string& stem, int number)
{
    char suffix[24];
    std::snprintf(suffix, sizeof(suffix), "-part%02d.psarc", number);
    return folder + stem + suffix;
}

std::string Lower(std::string text)
{
    for (char& c : text)
        c = c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c == '\\' ? '/' : c;
    return text;
}

bool HasAny(std::string_view text, std::initializer_list<const char*> parts)
{
    for (const char* part : parts)
        if (text.find(part) != std::string_view::npos)
            return true;
    return false;
}

std::string_view FileName(std::string_view path)
{
    const size_t slash = path.rfind('/');
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

std::string_view Stem(std::string_view path)
{
    const std::string_view name = FileName(path);
    return name.substr(0, name.find('.'));
}

// The level a file belongs to: the folder below a "levels" folder, empty for shared files.
std::string LevelOf(const std::string& path)
{
    size_t at = path.compare(0, 7, "levels/") == 0 ? 7 : path.find("/levels/");
    if (at == std::string::npos)
        return std::string();
    if (at != 7)
        at += 8;
    const size_t end = path.find('/', at);
    return end == std::string::npos ? std::string() : path.substr(at, end - at);
}

// Whether a file belongs to the level folder `level` ("episode/level", lower case).
bool InLevel(const std::string& path, const std::string& level)
{
    const std::string folder = "levels/" + level + "/";
    const size_t at = path.find(folder);
    return at != std::string::npos && (at == 0 || path[at - 1] == '/');
}

bool IsMovie(const std::string& path)
{
    return HasAny(path, { ".bik" });
}

// Spoken lines in another language than English.
bool IsOtherLanguage(const std::string& path)
{
    return path.find("/vo/") != std::string::npos && !HasAny(path, { "/vo/en", "/vo/us", "/vo/uk" });
}

// The second set: for each episode the folder its shared files have, and the level folders
// taken: the main level, the hideout and the first level a mission goes to. The minigames come
// first, the first mission of the game needs one of them.
struct EpisodeChoice {
    const char* episode;
    const char* levels[3];
};
constexpr EpisodeChoice kMoreLevels[] = {
    { "minigames", { "systemcracker01", "alterego01", "sparkrunner01" } },
    { "japan", { "village", "hideout", "prison" } },
    { "west", { "town", "hideout", "presidio" } },
    { "iceage", { "village", "hideout", "arena" } },
    { "england", { "village", "hideout", "tavern" } },
    { "arabia", { "village", "hideout", "lampshop" } },
};

// How the choice of test files goes: groups of files in order of importance, each group's
// small files first.
class TestFileChooser {
public:
    TestFileChooser(PsarcArchive& archive, uint64_t maxBytes, uint64_t maxFileBytes,
                    const std::function<bool(size_t)>& goOn)
        : m_archive(archive), m_left(maxBytes), m_maxFile(maxFileBytes), m_goOn(goOn)
    {
        for (auto& [path, index] : archive.NamedEntries()) {
            StoredEntry stored;
            if (!archive.GetStoredEntry(index, stored))
                continue;
            m_byPath[path] = m_files.size();
            m_files.push_back({ path, index, stored.storedSize, false });
        }
        for (size_t i = 0; i < m_files.size(); ++i)
            m_byStem[std::string(Stem(m_files[i].path))].push_back(i);
    }

    std::vector<int> Choose()
    {
        const auto wantedLevel = [](const std::string& p) {
            return HasAny(p, { "frontend", "front_end", "paris", "prologue", "tutorial" });
        };
        // 1: what every start reads.
        Take([&](const std::string& p) {
            return !IsMovie(p) && LevelOf(p).empty() &&
                   (HasAny(p, { "gui/", "system/", "loading", "font", "strings" }) || p.compare(0, 8, "scripts/") == 0);
        });
        // 2: the front end and the first level.
        const size_t levelsBegin = m_chosen.size();
        Take([&](const std::string& p) { return !IsMovie(p) && !IsOtherLanguage(p) && wantedLevel(p); });
        // 3: what these files name, and what that names.
        if (!TakeReferences(levelsBegin))
            return {};
        // 4: everything shared by all levels.
        Take([&](const std::string& p) { return !IsMovie(p) && !IsOtherLanguage(p) && LevelOf(p).empty() && HasAny(p, { "global", "common", "shared" }); });
        // 5: the other levels' descriptions (small text files), for checks of the readers.
        Take([&](const std::string& p) { return !IsMovie(p) && HasAny(p, { ".xmb", "navgraph" }); });
        // 6: whatever else is shared, as far as there is room.
        Take([&](const std::string& p) { return !IsMovie(p) && !IsOtherLanguage(p) && LevelOf(p).empty(); });
        return Indices();
    }

    // After Choose: the files of the second set, without any that Choose took.
    std::vector<int> ChooseMoreLevels(uint64_t maxBytes, uint64_t maxFileBytes)
    {
        m_chosen.clear();
        m_seen.clear();
        m_left = maxBytes;
        m_maxFile = maxFileBytes;
        m_maxScanned = maxFileBytes;
        m_englishOnly = true;
        for (const EpisodeChoice& choice : kMoreLevels) {
            const std::string episode = choice.episode;
            const size_t begin = m_chosen.size();
            for (const char* level : choice.levels) {
                Take([&](const std::string& p) {
                    return !IsMovie(p) && !IsOtherLanguage(p) && InLevel(p, episode + "/" + level);
                });
            }
            // What the levels name, then the episode's sounds and other shared files.
            if (!TakeReferences(begin))
                return {};
            Take([&](const std::string& p) {
                return !IsMovie(p) && !IsOtherLanguage(p) && LevelOf(p).empty() &&
                       p.find("/" + episode + "/") != std::string::npos;
            });
        }
        return Indices();
    }

    // After ChooseMoreLevels: every level the first two sets left out, the episodes' own
    // before the minigames, and what else they name.
    std::vector<int> ChooseOtherLevels(uint64_t maxBytes, uint64_t maxFileBytes)
    {
        m_chosen.clear();
        m_seen.clear();
        m_left = maxBytes;
        m_maxFile = maxFileBytes;
        m_maxScanned = maxFileBytes;
        m_englishOnly = true;
        for (const bool minigames : { false, true }) {
            Take([&](const std::string& p) {
                return !IsMovie(p) && !IsOtherLanguage(p) && !LevelOf(p).empty() &&
                       (LevelOf(p) == "minigames") == minigames;
            });
        }
        if (!TakeReferences(0))
            return {};
        return Indices();
    }

private:
    struct FileInfo {
        std::string path;    // lower case
        int index;
        uint64_t stored;
        bool taken;
    };

    std::vector<int> Indices() const
    {
        std::vector<int> indices;
        for (size_t i : m_chosen)
            indices.push_back(m_files[i].index);
        return indices;
    }

    static constexpr size_t kMinName = 4;   // shorter texts in binary data are chance

    void TakeFile(size_t i)
    {
        FileInfo& file = m_files[i];
        if (file.taken || file.stored > m_maxFile || file.stored > m_left)
            return;
        file.taken = true;
        m_left -= file.stored;
        m_chosen.push_back(i);
    }

    template <class Wanted>
    void Take(Wanted wanted)
    {
        std::vector<size_t> group;
        for (size_t i = 0; i < m_files.size(); ++i)
            if (!m_files[i].taken && wanted(m_files[i].path))
                group.push_back(i);
        std::sort(group.begin(), group.end(), [this](size_t a, size_t b) {
            return std::tie(m_files[a].stored, m_files[a].path) < std::tie(m_files[b].stored, m_files[b].path);
        });
        for (size_t i : group)
            TakeFile(i);
    }

    // A text found in a file: a path (whatever its ending: the archive has compiled files), or
    // the name of something that has a file of its own.
    void TakeNamed(const std::string& text)
    {
        const std::string path = Lower(text);
        const bool isPath = path.find('/') != std::string::npos || path.find('.') != std::string::npos;
        const std::string stem(Stem(path));
        const auto it = m_byStem.find(stem);
        if (it == m_byStem.end() || stem.size() < kMinName)
            return;
        const size_t slash = path.rfind('/');
        const std::string folder = slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
        constexpr size_t kMaxSameName = 12;   // a common word otherwise
        const bool few = it->second.size() <= kMaxSameName;
        for (size_t i : it->second) {
            const std::string& candidate = m_files[i].path;
            const bool sameFolder = !folder.empty() && candidate.find(folder) != std::string::npos;
            if (IsMovie(candidate) || (m_englishOnly && IsOtherLanguage(candidate)))
                continue;
            if (sameFolder || (few && (isPath || LevelOf(candidate).empty())))
                TakeFile(i);
        }
    }

    bool TakeReferences(size_t first)
    {
        for (size_t at = first; at < m_chosen.size(); ++at) {
            if (!m_goOn(at - first))
                return false;
            const FileInfo file = m_files[m_chosen[at]];
            if (!HasAny(file.path, { ".xmb", ".san", ".ftd", ".cooked", ".xml" }) || file.stored > m_maxScanned)
                continue;
            const std::vector<uint8_t> data = m_archive.ReadEntry(file.index);
            size_t start = 0;
            for (size_t i = 0; i < data.size(); ++i) {
                const uint8_t c = data[i];
                if (c > ' ' && c < 0x7F)
                    continue;
                if (i - start >= kMinName && i - start < 200) {
                    std::string text(reinterpret_cast<const char*>(data.data()) + start, i - start);
                    if (m_seen.emplace(text, true).second)
                        TakeNamed(text);
                }
                start = i + 1;
            }
        }
        return true;
    }

    PsarcArchive& m_archive;
    uint64_t m_left;
    uint64_t m_maxFile;
    uint64_t m_maxScanned = 64u << 20;
    bool m_englishOnly = false;
    const std::function<bool(size_t)>& m_goOn;
    std::vector<FileInfo> m_files;
    std::unordered_map<std::string, size_t> m_byPath;
    std::unordered_map<std::string, std::vector<size_t>> m_byStem;
    std::unordered_map<std::string, bool> m_seen;
    std::vector<size_t> m_chosen;
};

} // namespace

std::vector<int> ChooseTestFiles(PsarcArchive& archive, uint64_t maxBytes, uint64_t maxFileBytes,
                                 const std::function<bool(size_t)>& goOn)
{
    return TestFileChooser(archive, maxBytes, maxFileBytes, goOn).Choose();
}

std::vector<int> ChooseMoreLevelFiles(PsarcArchive& archive, uint64_t firstMaxBytes, uint64_t firstMaxFileBytes,
                                      uint64_t maxBytes, uint64_t maxFileBytes,
                                      const std::function<bool(size_t)>& goOn)
{
    bool stopped = false;
    const std::function<bool(size_t)> watch = [&](size_t looked) {
        stopped = stopped || !goOn(looked);
        return !stopped;
    };
    TestFileChooser chooser(archive, firstMaxBytes, firstMaxFileBytes, watch);
    chooser.Choose();
    return stopped ? std::vector<int>() : chooser.ChooseMoreLevels(maxBytes, maxFileBytes);
}

std::vector<int> ChooseOtherLevelFiles(PsarcArchive& archive, uint64_t firstMaxBytes, uint64_t firstMaxFileBytes,
                                       uint64_t moreMaxBytes, uint64_t maxBytes, uint64_t maxFileBytes,
                                       const std::function<bool(size_t)>& goOn)
{
    bool stopped = false;
    const std::function<bool(size_t)> watch = [&](size_t looked) {
        stopped = stopped || !goOn(looked);
        return !stopped;
    };
    TestFileChooser chooser(archive, firstMaxBytes, firstMaxFileBytes, watch);
    chooser.Choose();
    if (!stopped)
        chooser.ChooseMoreLevels(moreMaxBytes, maxFileBytes);
    return stopped ? std::vector<int>() : chooser.ChooseOtherLevels(maxBytes, maxFileBytes);
}

ExportResult ExportEntries(PsarcArchive& archive, const std::vector<int>& indices, const std::string& folder,
                           const std::string& stem, uint64_t maxPartBytes, const ExportProgressCallback& progress)
{
    ExportResult result;
    const uint32_t blockSize = archive.BlockSize();
    std::vector<Part> parts(1);
    ExportProgress state;
    for (int index : indices) {
        StoredEntry entry;
        if (!archive.GetStoredEntry(index, entry))
            continue;
        Part alone;
        alone.Add(entry);
        if (alone.FileBytes(blockSize) > maxPartBytes) {
            plat::Log(plat::LogLevel::Info, "Export: '%s' is too long for a part and left out\n", entry.name.c_str());
            continue;
        }
        const uint64_t added = entry.storedSize + entry.name.size() + 1 + kTocEntrySize + 4 * (entry.blockSizes.size() + 1);
        if (parts.back().FileBytes(blockSize) + added > maxPartBytes)
            parts.emplace_back();
        state.bytesTotal += entry.storedSize;
        parts.back().Add(std::move(entry));
    }

    std::error_code ec;
    std::filesystem::create_directories(plat::HostPath(folder), ec);
    // Parts of an earlier export go first: they may be in the way of the free space.
    for (int number = 1; std::filesystem::remove(plat::HostPath(PartName(folder, stem, number)), ec); ++number) {
    }
    const std::filesystem::space_info space = std::filesystem::space(plat::HostPath(folder), ec);
    const uint64_t needed = state.bytesTotal + state.bytesTotal / 50 + (100u << 20);
    if (!ec && space.available < needed) {
        char text[160];
        std::snprintf(text, sizeof(text), "There is not enough free space on the disk: %.1f GB are needed, %.1f GB are free.",
                      double(needed) / 1e9, double(space.available) / 1e9);
        result.problem = text;
        return result;
    }
    std::vector<uint8_t> buffer(kCopyChunk);
    for (const Part& part : parts) {
        if (part.entries.empty())
            continue;
        ++state.part;
        const std::string name = PartName(folder, stem, state.part);
        const std::string unfinished = name + ".unfinished";
        std::unique_ptr<std::FILE, int (*)(std::FILE*)> file(plat::OpenHostFile(unfinished, "wb"), &std::fclose);
        const auto fail = [&](const std::string& problem) {
            file.reset();
            std::filesystem::remove(plat::HostPath(unfinished), ec);
            for (const std::string& done : result.parts)
                std::filesystem::remove(plat::HostPath(done), ec);
            result.parts.clear();
            result.problem = problem;
            return result;
        };
        if (!file)
            return fail("Cannot write to " + folder);
        const std::vector<uint8_t> front = BuildFront(part, blockSize, archive.ArchiveFlags());
        bool written = std::fwrite(front.data(), 1, front.size(), file.get()) == front.size() &&
                       std::fwrite(part.manifest.data(), 1, part.manifest.size(), file.get()) == part.manifest.size();
        for (const StoredEntry& entry : part.entries) {
            for (uint64_t at = 0; at < entry.storedSize && written;) {
                const size_t length = size_t(std::min<uint64_t>(kCopyChunk, entry.storedSize - at));
                if (!archive.ReadBytes(entry.offset + at, buffer.data(), length))
                    return fail("'" + entry.name + "' cannot be read from Sly4.psarc.");
                written = std::fwrite(buffer.data(), 1, length, file.get()) == length;
                at += length;
                state.bytesDone += length;
                if (progress && !progress(state))
                    return fail(std::string());
            }
        }
        written = written && std::fflush(file.get()) == 0;
        if (!written)
            return fail("The disk is full or cannot be written to: " + folder);
        file.reset();
        std::filesystem::rename(plat::HostPath(unfinished), plat::HostPath(name), ec);
        if (ec)
            return fail("Cannot replace " + name);
        result.parts.push_back(name);
        result.bytes += part.FileBytes(blockSize);
    }
    result.ok = true;
    return result;
}

void WriteArchiveFileList(const PsarcArchive& archive)
{
    const std::string name = plat::GetUserFolder() + "opentit_files.txt";
    char title[160];
    std::snprintf(title, sizeof(title), "Files of an archive of %llu bytes with %zu entries",
                  static_cast<unsigned long long>(archive.FileSize()), archive.EntryCount());
    using File = std::unique_ptr<std::FILE, int (*)(std::FILE*)>;
    if (File old{ plat::OpenHostFile(name, "rb"), &std::fclose }) {
        char line[160] = "";
        if (std::fgets(line, sizeof(line), old.get()) && std::string(line).compare(0, std::strlen(title), title) == 0)
            return;
    }

    struct Total {
        uint64_t files = 0, bytes = 0, stored = 0;
    };
    std::map<std::string, Total> folders;     // the first two levels
    std::map<std::string, std::string> lines;
    for (const auto& [path, index] : archive.NamedEntries()) {
        StoredEntry entry;
        if (!archive.GetStoredEntry(index, entry))
            continue;
        const size_t first = path.find('/');
        const size_t second = first == std::string::npos ? first : path.find('/', first + 1);
        const std::string folder = second != std::string::npos ? path.substr(0, second) : path.substr(0, first == std::string::npos ? 0 : first);
        Total& total = folders[folder];
        ++total.files;
        total.bytes += entry.size;
        total.stored += entry.storedSize;
        char sizes[48];
        std::snprintf(sizes, sizeof(sizes), "%12llu %12llu  ", static_cast<unsigned long long>(entry.size),
                      static_cast<unsigned long long>(entry.storedSize));
        lines[path] = sizes + entry.name;
    }
    File file{ plat::OpenHostFile(name, "wb"), &std::fclose };
    if (!file)
        return;
    std::fprintf(file.get(), "%s\n\nFolders (files, bytes, bytes in the archive)\n", title);
    for (const auto& [folder, total] : folders)
        std::fprintf(file.get(), "%8llu %14llu %14llu  %s/\n", static_cast<unsigned long long>(total.files),
                     static_cast<unsigned long long>(total.bytes), static_cast<unsigned long long>(total.stored), folder.c_str());
    std::fprintf(file.get(), "\nFiles (bytes, bytes in the archive)\n");
    for (const auto& [path, line] : lines)
        std::fprintf(file.get(), "%s\n", line.c_str());
    plat::Log(plat::LogLevel::Info, "The list of the archive's files is in %s\n", name.c_str());
}

} // namespace ape::file
