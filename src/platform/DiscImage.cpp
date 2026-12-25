// openTIT - A disc image read as if it were a folder (see DiscImage.h).
//
// PS3 discs hold an ISO 9660 file system, usually with a second set of folders ("Joliet") whose
// names are longer and in Unicode. A file of more than 4 GB is recorded as several pieces under
// the same name.
#include "platform/DiscImage.h"

#include "platform/UserFiles.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>

namespace plat {

namespace {

constexpr uint32_t kSector = 2048;
constexpr uint32_t kFirstDescriptor = 16;     // sector of the first volume descriptor
constexpr uint32_t kMaxDescriptors = 64;
constexpr uint32_t kMaxFolderBytes = 64u << 20;
constexpr int kMaxDepth = 16;

struct Extent {
    uint64_t start = 0;   // byte position in the image
    uint64_t size = 0;
};

struct Node {
    HostEntry entry;
    std::vector<Extent> extents;
    std::vector<Node> children;
};

struct Image {
    std::string path;     // with '/' separators
    Node root;
};

std::mutex g_lock;
// Mounted images stay until the program ends; their addresses do not change.
std::vector<std::unique_ptr<Image>> g_images;

char LowerChar(char c)
{
    return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
}

bool SameName(const std::string& a, const std::string& b)
{
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
                                              [](char x, char y) { return LowerChar(x) == LowerChar(y); });
}

std::string WithForwardSlashes(std::string path)
{
    std::replace(path.begin(), path.end(), '\\', '/');
    return path;
}

bool SeekTo(std::FILE* file, uint64_t position)
{
#if defined(_WIN32)
    return _fseeki64(file, int64_t(position), SEEK_SET) == 0;
#else
    return fseeko(file, off_t(position), SEEK_SET) == 0;
#endif
}

uint64_t FileLength(std::FILE* file)
{
#if defined(_WIN32)
    return _fseeki64(file, 0, SEEK_END) == 0 ? uint64_t(std::max<int64_t>(_ftelli64(file), 0)) : 0;
#else
    return fseeko(file, 0, SEEK_END) == 0 ? uint64_t(std::max<int64_t>(int64_t(ftello(file)), 0)) : 0;
#endif
}

// Numbers are stored in both byte orders; the little-endian one comes first.
uint32_t Number32(const uint8_t* p)
{
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

void AppendUtf8(std::string& text, uint32_t c)
{
    if (c < 0x80) {
        text += char(c);
    } else if (c < 0x800) {
        text += char(0xC0 | c >> 6);
        text += char(0x80 | (c & 0x3F));
    } else {
        text += char(0xE0 | c >> 12);
        text += char(0x80 | ((c >> 6) & 0x3F));
        text += char(0x80 | (c & 0x3F));
    }
}

// The name of a record without its version ("NAME.EXT;1").
std::string RecordName(const uint8_t* name, uint32_t length, bool unicode)
{
    std::string text;
    if (unicode) {
        for (uint32_t i = 0; i + 1 < length; i += 2)
            AppendUtf8(text, uint32_t(name[i]) << 8 | name[i + 1]);
    } else {
        text.assign(reinterpret_cast<const char*>(name), length);
    }
    const size_t version = text.rfind(';');
    if (version != std::string::npos)
        text.erase(version);
    if (!text.empty() && text.back() == '.')
        text.pop_back();
    return text;
}

// Seven bytes: years since 1900, month, day, hour, minute, second, zone in quarter hours.
int64_t RecordTime(const uint8_t* p)
{
    // Days from 1970 to the date, from the length of the 400-year cycle.
    const int month = std::clamp<int>(p[1], 1, 12), day = std::clamp<int>(p[2], 1, 31);
    const int year = 1900 + p[0] - (month <= 2);
    const int era = year / 400, yearOfEra = year - era * 400;
    const int dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const int dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    const int64_t days = int64_t(era) * 146097 + dayOfEra - 719468;
    return days * 86400 + p[3] * 3600 + p[4] * 60 + p[5] - int64_t(int8_t(p[6])) * 900;
}

class FolderReader {
public:
    FolderReader(std::FILE* file, uint64_t length, bool unicode) : m_file(file), m_length(length), m_unicode(unicode) {}

    bool Read(Node& folder, int depth)
    {
        if (depth > kMaxDepth || folder.extents.empty())
            return false;
        const Extent where = folder.extents.front();
        if (where.size == 0 || where.size > kMaxFolderBytes || where.start + where.size > m_length)
            return false;
        std::vector<uint8_t> data(size_t(where.size));
        if (!SeekTo(m_file, where.start) || std::fread(data.data(), 1, data.size(), m_file) != data.size())
            return false;

        bool morePieces = false;
        for (size_t at = 0; at < data.size();) {
            const uint8_t* const record = data.data() + at;
            const uint32_t bytes = record[0];
            if (bytes == 0) {   // records do not cross sectors
                at = (at / kSector + 1) * kSector;
                continue;
            }
            const uint32_t nameLength = bytes >= 34 ? record[32] : 0;
            if (bytes < 34 || at + bytes > data.size() || 33 + nameLength > bytes)
                break;
            at += bytes;
            if (nameLength == 1 && record[33] <= 1)   // the folder itself and the one above
                continue;

            constexpr uint8_t kFlag_Folder = 0x02, kFlag_MorePieces = 0x80;
            const uint8_t flags = record[25];
            const Extent extent{ uint64_t(Number32(record + 2) + record[1]) * kSector, Number32(record + 10) };
            if (morePieces && !folder.children.empty()) {
                Node& file = folder.children.back();
                file.extents.push_back(extent);
                file.entry.size += extent.size;
            } else {
                Node node;
                node.entry.name = RecordName(record + 33, nameLength, m_unicode);
                node.entry.isDirectory = (flags & kFlag_Folder) != 0;
                node.entry.size = node.entry.isDirectory ? 0 : extent.size;
                node.entry.modified = RecordTime(record + 18);
                node.entry.readOnly = true;
                node.extents.push_back(extent);
                folder.children.push_back(std::move(node));
            }
            morePieces = (flags & kFlag_MorePieces) != 0;
        }
        for (Node& child : folder.children)
            if (child.entry.isDirectory)
                Read(child, depth + 1);
        return true;
    }

private:
    std::FILE* m_file;
    uint64_t m_length;
    bool m_unicode;
};

bool ReadContents(std::FILE* file, Node& root)
{
    const uint64_t length = FileLength(file);
    std::array<uint8_t, kSector> sector{};
    std::array<uint8_t, 34> rootRecord{};
    bool found = false, unicode = false;
    for (uint32_t i = 0; i < kMaxDescriptors; ++i) {
        if (!SeekTo(file, uint64_t(kFirstDescriptor + i) * kSector) ||
            std::fread(sector.data(), 1, kSector, file) != kSector || std::memcmp(&sector[1], "CD001", 5) != 0)
            break;
        constexpr uint8_t kPrimary = 1, kSupplementary = 2, kEnd = 255;
        const uint8_t type = sector[0];
        if (type == kEnd)
            break;
        // Escape sequences "%/@", "%/C" and "%/E" announce the Unicode names.
        const bool joliet = type == kSupplementary && sector[88] == '%' && sector[89] == '/' &&
                            (sector[90] == '@' || sector[90] == 'C' || sector[90] == 'E');
        if ((type == kPrimary && !found) || joliet) {
            std::memcpy(rootRecord.data(), &sector[156], rootRecord.size());
            found = true;
            unicode = joliet;
        }
    }
    if (!found)
        return false;
    root.entry.isDirectory = true;
    root.extents = { { uint64_t(Number32(&rootRecord[2]) + rootRecord[1]) * kSector, Number32(&rootRecord[10]) } };
    return FolderReader(file, length, unicode).Read(root, 0);
}

// The mounted image a path lies in and the rest of the path; null for other paths.
const Image* ImageOf(const std::string& path, std::string* rest)
{
    std::lock_guard<std::mutex> guard(g_lock);
    if (g_images.empty())
        return nullptr;
    const std::string plain = WithForwardSlashes(path);
    for (const std::unique_ptr<Image>& image : g_images) {
        const size_t length = image->path.size();
        if (!SameName(plain.substr(0, length), image->path) || (plain.size() > length && plain[length] != '/'))
            continue;
        if (rest)
            *rest = plain.substr(length);
        return image.get();
    }
    return nullptr;
}

const Node* FindNode(const std::string& path, const Image** imageOut = nullptr)
{
    std::string rest;
    const Image* const image = ImageOf(path, &rest);
    if (imageOut)
        *imageOut = image;
    if (!image)
        return nullptr;
    const Node* node = &image->root;
    for (size_t start = 0; start < rest.size();) {
        size_t end = rest.find('/', start);
        if (end == std::string::npos)
            end = rest.size();
        const std::string part = rest.substr(start, end - start);
        start = end + 1;
        if (part.empty() || part == ".")
            continue;
        const auto child = std::find_if(node->children.begin(), node->children.end(),
                                        [&](const Node& n) { return SameName(n.entry.name, part); });
        if (child == node->children.end())
            return nullptr;
        node = &*child;
    }
    return node;
}

class DiscFile final : public File {
public:
    DiscFile(std::FILE* file, const Node& node) : m_file(file), m_node(node) {}
    ~DiscFile() override { std::fclose(m_file); }

    size_t Read(void* dst, size_t bytes) override
    {
        size_t done = 0;
        uint64_t before = 0;   // bytes in the pieces in front of this one
        for (const Extent& extent : m_node.extents) {
            if (done < bytes && m_position >= before && m_position < before + extent.size) {
                const uint64_t within = m_position - before;
                const size_t want = size_t(std::min<uint64_t>(bytes - done, extent.size - within));
                const uint64_t from = extent.start + within;
                if (from != m_filePosition && !SeekTo(m_file, from)) {
                    m_filePosition = kNowhere;
                    break;
                }
                const size_t got = std::fread(static_cast<char*>(dst) + done, 1, want, m_file);
                m_filePosition = got == want ? from + got : kNowhere;
                m_position += got;
                done += got;
                if (got != want)
                    break;
            }
            before += extent.size;
        }
        return done;
    }
    size_t Write(const void*, size_t) override { return 0; }
    bool Seek(int64_t offset, int whence) override
    {
        const int64_t base = whence == SEEK_CUR ? int64_t(m_position) : whence == SEEK_END ? Size() : 0;
        if (base + offset < 0)
            return false;
        m_position = uint64_t(base + offset);
        return true;
    }
    int64_t Tell() const override { return int64_t(m_position); }
    int64_t Size() const override { return int64_t(m_node.entry.size); }

private:
    static constexpr uint64_t kNowhere = UINT64_MAX;

    std::FILE* m_file;
    const Node& m_node;          // of a mounted image, which stays
    uint64_t m_position = 0;
    uint64_t m_filePosition = kNowhere;
};

} // namespace

bool MountDiscImage(const std::string& imagePath)
{
    if (IsInDiscImage(imagePath))
        return true;
    std::FILE* const file = OpenHostFile(imagePath, "rb");
    if (!file)
        return false;
    auto image = std::make_unique<Image>();
    image->path = WithForwardSlashes(imagePath);
    const bool good = ReadContents(file, image->root);
    std::fclose(file);
    if (!good)
        return false;
    Log(LogLevel::Info, "Disc image: %s\n", imagePath.c_str());
    std::lock_guard<std::mutex> guard(g_lock);
    g_images.push_back(std::move(image));
    return true;
}

bool IsInDiscImage(const std::string& path)
{
    return ImageOf(path, nullptr) != nullptr;
}

bool FindInDiscImage(const std::string& path, HostEntry& entry)
{
    const Node* const node = FindNode(path);
    if (!node)
        return false;
    entry = node->entry;
    return true;
}

std::vector<HostEntry> ListDiscFolder(const std::string& path)
{
    std::vector<HostEntry> entries;
    if (const Node* const node = FindNode(path))
        for (const Node& child : node->children)
            entries.push_back(child.entry);
    return entries;
}

std::unique_ptr<File> OpenDiscFile(const std::string& path)
{
    const Image* image = nullptr;
    const Node* const node = FindNode(path, &image);
    if (!node || node->entry.isDirectory)
        return nullptr;
    std::FILE* const file = OpenHostFile(image->path, "rb");
    return file ? std::make_unique<DiscFile>(file, *node) : nullptr;
}

} // namespace plat
