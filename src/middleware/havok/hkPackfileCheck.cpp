#include "middleware/havok/hkPackfileCheck.h"

#include "middleware/havok/hkPackfileData.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <vector>

namespace hk {

namespace {

std::string text(const char* format, ...)
{
    char buffer[256] = {};
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    for (char& c : buffer)   // names from a damaged file
        if (c && (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7E))
            c = '?';
    return buffer;
}

class PackfileCheck {
public:
    PackfileCheck(const std::uint8_t* bytes, std::size_t size) : m_bytes(bytes), m_size(size) {}

    std::string run()
    {
        std::string fault = checkHeader();
        if (fault.empty())
            fault = checkSections();
        for (std::size_t i = 0; fault.empty() && i < m_sections.size(); ++i)
            fault = checkFixups(m_sections[i]);
        if (fault.empty())
            fault = checkContents();
        return fault;
    }

private:
    static constexpr std::size_t kHeaderSize = 0x40;
    static constexpr std::uint32_t kNoEntry = 0xFFFFFFFFu;   // fills up the tables
    static constexpr std::uint32_t kPointerSize = 4;

    // Offsets from `start`; the data ends where the first table begins.
    struct Section {
        std::string name;
        std::uint32_t start, local, global, virtuals, exports, imports, end;
        std::uint32_t dataSize() const { return local; }
    };

    std::uint32_t word(std::size_t at) const
    {
        const std::uint8_t* p = m_bytes + at;
        return m_isLittle ? std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16 | std::uint32_t(p[3]) << 24
                          : std::uint32_t(p[0]) << 24 | std::uint32_t(p[1]) << 16 | std::uint32_t(p[2]) << 8 | std::uint32_t(p[3]);
    }
    std::uint32_t half(std::size_t at) const
    {
        return m_isLittle ? std::uint32_t(m_bytes[at] | m_bytes[at + 1] << 8) : std::uint32_t(m_bytes[at] << 8 | m_bytes[at + 1]);
    }

    std::string checkHeader()
    {
        if (m_size < kHeaderSize)
            return text("%zu bytes are too few for a packfile", m_size);
        const std::uint32_t first = word(0);
        if (first == 0xCAB00D1Eu || first == 0x1E0DB0CAu)
            return "a binary tagfile, not a packfile";
        if (m_bytes[0] == '<')
            return "an XML file, not a binary packfile";
        m_isLittle = m_bytes[0x11] != 0;
        if (word(0) != PackfileHeader::kMagic0 || word(4) != PackfileHeader::kMagic1)
            return text("it starts with %08X %08X, not like a packfile", word(0), word(4));
        if (m_bytes[0x10] != kPointerSize)
            return text("written for %d-byte pointers, not the console's 4", int(m_bytes[0x10]));
        // The version of the classes; "" in files that leave it out.
        static constexpr char kVersion[] = "hk_2011.3";
        const char* const version = reinterpret_cast<const char*>(m_bytes + 0x28);
        const std::size_t length = strnlen(version, 16);
        if (length > 0 && std::uint8_t(version[0]) != 0xFF && std::strncmp(version, kVersion, sizeof kVersion - 1))
            return text("its classes are of version \"%.*s\", not %s", int(length), version, kVersion);
        return {};
    }

    std::string checkSections()
    {
        const std::uint32_t fileVersion = word(0x0C), count = word(0x14);
        std::size_t at = kHeaderSize;
        if (std::int16_t(half(0x3C)) != -1)
            at += half(0x3E);   // predicates between the header and the table
        const std::size_t entrySize = fileVersion >= 11 ? 0x40 : sizeof(PackfileSectionHeader);
        constexpr std::uint32_t kMostSections = 64;
        if (count == 0 || count > kMostSections || at + std::size_t(count) * entrySize > m_size)
            return text("%u sections do not fit into it", count);
        for (std::uint32_t i = 0; i < count; ++i, at += entrySize) {
            Section s;
            const char* const name = reinterpret_cast<const char*>(m_bytes + at);
            s.name.assign(name, strnlen(name, 19));
            std::uint32_t* const fields[] = { &s.start, &s.local, &s.global, &s.virtuals, &s.exports, &s.imports, &s.end };
            for (std::size_t f = 0; f < std::size(fields); ++f)
                *fields[f] = word(at + 0x14 + f * 4);
            const bool isOrdered = s.local <= s.global && s.global <= s.virtuals && s.virtuals <= s.exports
                && s.exports <= s.imports && s.imports <= s.end;
            if (!isOrdered)
                return text("section \"%s\": its tables are out of order", s.name.c_str());
            if (std::uint64_t(s.start) + s.end > m_size)
                return text("section \"%s\" ends at byte %llu of %zu", s.name.c_str(),
                            static_cast<unsigned long long>(std::uint64_t(s.start) + s.end), m_size);
            m_sections.push_back(s);
        }
        return {};
    }

    // Whether `offset` lies in the data of section `index`.
    bool isPlace(std::uint32_t index, std::uint32_t offset) const
    {
        return index < m_sections.size() && offset < m_sections[index].dataSize();
    }
    // Whether a text that starts there ends in the same section.
    bool isText(std::uint32_t index, std::uint32_t offset) const
    {
        if (!isPlace(index, offset))
            return false;
        const Section& s = m_sections[index];
        return std::memchr(m_bytes + s.start + offset, 0, s.dataSize() - offset) != nullptr;
    }

    std::string checkFixups(const Section& s) const
    {
        const auto isSource = [&s](std::uint32_t offset) {
            return offset % kPointerSize == 0 && std::uint64_t(offset) + kPointerSize <= s.dataSize();
        };
        const std::uint32_t own = std::uint32_t(&s - m_sections.data());
        const auto complain = [&s](const char* kind, std::uint32_t source, std::uint32_t section, std::uint32_t target) {
            return text("section \"%s\": the %s at 0x%X leads to 0x%X of section %u, which is nowhere", s.name.c_str(), kind,
                        source, target, section);
        };
        for (std::uint32_t at = s.local; at + 8 <= s.global; at += 8) {
            const std::uint32_t source = word(s.start + at), target = word(s.start + at + 4);
            // An empty array may point right behind the data.
            if (source != kNoEntry && (!isSource(source) || target > s.dataSize()))
                return complain("pointer", source, own, target);
        }
        for (std::uint32_t at = s.global; at + 12 <= s.virtuals; at += 12) {
            const std::uint32_t source = word(s.start + at), section = word(s.start + at + 4), target = word(s.start + at + 8);
            if (source != kNoEntry && (!isSource(source) || !isPlace(section, target)))
                return complain("pointer", source, section, target);
        }
        for (std::uint32_t at = s.virtuals; at + 12 <= s.exports; at += 12) {
            const std::uint32_t source = word(s.start + at), section = word(s.start + at + 4), target = word(s.start + at + 8);
            if (source != kNoEntry && (!isSource(source) || !isText(section, target)))
                return complain("class name", source, section, target);
        }
        return {};
    }

    std::string checkContents() const
    {
        const std::uint32_t section = word(0x18), offset = word(0x1C);
        if (!isPlace(section, offset))
            return text("its contents are said to be at 0x%X of section %u, which is nowhere", offset, section);
        if (!isText(word(0x20), word(0x24)))
            return "its contents have no class name";
        // Every text somebody might find has to end within the file.
        if (m_bytes[m_size - 1] != 0) {
            const std::uint8_t* const end = m_bytes + m_size;
            const auto last = std::max_element(m_sections.begin(), m_sections.end(),
                                               [](const Section& a, const Section& b) { return a.start + a.local < b.start + b.local; });
            if (std::find(m_bytes + last->start + last->local, end, 0) == end && last->local > 0
                && m_bytes[last->start + last->local - 1] != 0)
                return "its last text has no end";
        }
        return {};
    }

    const std::uint8_t* m_bytes;
    std::size_t m_size;
    bool m_isLittle = false;
    std::vector<Section> m_sections;
};

} // namespace

std::string findPackfileFault(const void* bytes, std::size_t size)
{
    return PackfileCheck(static_cast<const std::uint8_t*>(bytes), size).run();
}

} // namespace hk
