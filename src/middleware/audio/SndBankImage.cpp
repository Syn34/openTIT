// See SndBankImage.h.
#include "middleware/audio/SndBankImage.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <set>

#include "middleware/audio/SndLog.h"

namespace snd {

namespace {

constexpr uint32_t kNativeMagic = 0x6B6C4253;  // 'klBS'

uint32_t Swapped(uint32_t v) { return v >> 24 | (v >> 8 & 0xFF00) | (v << 8 & 0xFF0000) | v << 24; }

// File directory: version, chunk count, then {offset, size} per chunk (the bank block, its
// sample data, ...).
struct Directory {
    uint32_t version = 0, chunks = 0;
    bool swapped = false;
};
constexpr uint32_t kMaxChunks = 8;

Directory ReadDirectory(const uint8_t* file) {
    Directory d;
    std::memcpy(&d.version, file, 4);
    std::memcpy(&d.chunks, file + 4, 4);
    if (d.version != 1 && d.version != 3) {
        d.version = Swapped(d.version);
        d.chunks = Swapped(d.chunks);
        d.swapped = true;
    }
    if ((d.version != 1 && d.version != 3) || d.chunks == 0 || d.chunks > kMaxChunks) return {};
    return d;
}

// Converts fields in place, each at most once: records and sample headers can be shared by
// several grains.
class Converter {
public:
    Converter(uint8_t* base, size_t size) : m_base(base), m_size(size) {}
    bool Ok() const { return m_ok; }

    uint32_t Word(size_t at) {
        uint32_t v = 0;
        if (!Check(at, 4)) return 0;
        if (m_done.insert(at).second) {
            std::reverse(m_base + at, m_base + at + 4);
        }
        std::memcpy(&v, m_base + at, 4);
        return v;
    }
    uint16_t Half(size_t at) {
        uint16_t v = 0;
        if (!Check(at, 2)) return 0;
        if (m_done.insert(at).second) std::swap(m_base[at], m_base[at + 1]);
        std::memcpy(&v, m_base + at, 2);
        return v;
    }
    void Words(size_t at, size_t count) {
        for (size_t i = 0; i < count && m_ok; ++i) Word(at + i * 4);
    }
    void Halves(size_t at, size_t count) {
        for (size_t i = 0; i < count && m_ok; ++i) Half(at + i * 2);
    }
    uint8_t Byte(size_t at) { return Check(at, 1) ? m_base[at] : 0; }

private:
    bool Check(size_t at, size_t bytes) {
        if (at + bytes > m_size) m_ok = false;
        return m_ok;
    }
    uint8_t* m_base;
    size_t m_size;
    std::set<size_t> m_done;
    bool m_ok = true;
};

// The {type, size} chain of effect records behind a tone or stream record.
void ConvertEffects(Converter& c, size_t at) {
    while (c.Ok()) {
        const uint32_t type = c.Word(at);
        if (type == 0) return;
        const uint32_t size = c.Word(at + 4);
        if (size < 8) return;
        switch (type) {
        case 1:  // filter: two halfwords, then words
            c.Halves(at + 8, 2);
            c.Words(at + 0xC, 4);
            break;
        case 3:  // channel levels as bytes
        case 7:  // quality byte
            break;
        default:
            c.Words(at + 8, (size - 8) / 4);
            break;
        }
        at += size;
    }
}

// A tone record and the header or trailer its sample data carries.
void ConvertTone(Converter& c, size_t at, size_t samples) {
    c.Half(at + 4);
    c.Halves(at + 0xA, 3);
    const uint16_t flags = c.Half(at + 0xE);
    const uint32_t offset = c.Word(at + 0x10);
    const uint32_t size = c.Word(at + 0x14);
    size_t header = 0x18;
    if (flags & 0x4000) header += 4;
    if (flags & 0x8000) header += 8;
    c.Words(at + 0x18, (header - 0x18) / 4);
    if (flags & 0x100) ConvertEffects(c, at + header);

    const size_t data = samples + offset;
    if (flags & 0x800) {  // {format, header size} and the codec's header
        const uint32_t format = c.Word(data);
        const uint32_t headerBytes = c.Word(data + 4);
        c.Words(data + 8, std::min<uint32_t>(headerBytes, 0x100) / 4);
        if (format == 0x80000002u) c.Words(data + 8 + headerBytes, 0x20);
    } else if (flags & 0x80) {
        c.Words(data, 4);  // PCM: loop start, sample count
    } else if (flags & 0x1000) {
        c.Words(data, 0x20);  // MP3 header
    } else if ((flags & 0x40) && size >= 16) {
        c.Words(data + size - 16, 2);  // ADPCM: loop marker and sample at the end
    }
}

void ConvertStream(Converter& c, size_t at) {
    c.Half(at + 4);
    c.Halves(at + 0xA, 3);
    const uint16_t flags = c.Half(at + 0xE);
    c.Words(at + 0x10, 5);
    size_t header = 0x24;
    if (flags & 0x4000) header += 4;
    if (flags & 0x8000) header += 8;
    c.Words(at + 0x24, (header - 0x24) / 4);
    if (c.Word(at + 0x14) & 0x40) {
        c.Words(at + header, 9);
        header += 0x24;
    }
    if (flags & 0x100) ConvertEffects(c, at + header);
}

// The record a grain's 24-bit operand points at.
void ConvertGrainRecord(Converter& c, uint8_t type, size_t at, uint32_t version, size_t samples) {
    switch (type) {
    case 0x01: case 0x09: ConvertTone(c, at, samples); break;
    case 0x04:  // LFO
        c.Halves(at + 4, 4);
        c.Word(at + 0xC);
        break;
    case 0x05: case 0x06: case 0x08:  // child sounds: volume, pan, index and the name's hash
        c.Words(at, 2);
        c.Word(at + 0xC);
        if (version >= 4) c.Word(at + 0x10);
        break;
    case 0x07: c.Words(at, 2); break;  // plugin: only its two ids; the payload is the plugin's
    case 0x0A:  // ducker
        c.Halves(at, 2);
        c.Words(at + 4, 4);
        break;
    case 0x2D: ConvertStream(c, at); break;
    case 0x32:  // multi-track volumes
        c.Half(at + 2);
        c.Words(at + 4, 32);
        break;
    case 0x33: c.Words(at, 4); break;  // sync event
    default: break;                    // operands in the grain itself, or records of bytes
    }
}

bool ConvertBank(Converter& c, size_t bank) {
    if (c.Word(bank) != kNativeMagic) return false;
    const uint32_t version = c.Word(bank + 4);
    const uint32_t flags = c.Word(bank + 8);
    c.Word(bank + 0xC);
    c.Halves(bank + 0x10, 4);
    const auto sounds = static_cast<int16_t>(c.Half(bank + 0x16));
    c.Words(bank + 0x18, 10);
    if (!c.Ok() || sounds < 0) return false;
    if (c.Word(4) < 2) return false;  // no sample data
    const size_t soundTable = bank + c.Word(bank + 0x1C), grains = bank + c.Word(bank + 0x20);
    const size_t samples = c.Word(0x10);  // the second chunk; the library stores it at +0x24
    const size_t records = bank + c.Word(bank + 0x34);

    for (int s = 0; s < sounds && c.Ok(); ++s) {
        const size_t sound = soundTable + size_t(s) * 12;
        c.Half(sound + 2);  // pan
        c.Half(sound + 6);  // flags
        const size_t first = grains + c.Word(sound + 8);
        const int count = static_cast<int8_t>(c.Byte(sound + 4));
        for (int g = 0; g < count && c.Ok(); ++g) {
            const size_t grain = first + size_t(g) * 8;
            const uint32_t operand = uint32_t(c.Byte(grain + 1)) << 16 | uint32_t(c.Byte(grain + 2)) << 8 | c.Byte(grain + 3);
            c.Word(grain + 4);  // delay
            ConvertGrainRecord(c, c.Byte(grain), records + operand, version, samples);
        }
    }

    // Name directory: the bank's name, the offsets of the entries and of the strings.
    if (flags & 0x100) {
        const size_t names = bank + c.Word(bank + 0x38);
        c.Words(names + 8, 2);
        const size_t entries = names + c.Word(names + 8);
        for (int s = 0; s < sounds && c.Ok(); ++s) {
            c.Words(entries + size_t(s) * 16, 2);
            c.Halves(entries + size_t(s) * 16 + 8, 3);
        }
    }
    if (flags & 0x200) c.Words(bank + c.Word(bank + 0x3C), size_t(sounds) * 12);
    return c.Ok();
}

}  // namespace

size_t BankImageSize(const void* file) {
    if (!file) return 0;
    const auto* bytes = static_cast<const uint8_t*>(file);
    const Directory d = ReadDirectory(bytes);
    size_t end = 0;
    for (uint32_t i = 0; i < d.chunks; ++i) {
        uint32_t range[2];
        std::memcpy(range, bytes + 8 + i * 8, 8);
        if (d.swapped) range[0] = Swapped(range[0]), range[1] = Swapped(range[1]);
        end = std::max(end, size_t(range[0]) + range[1]);
    }
    return end;
}

bool PrepareBankImage(void* file) {
    const size_t size = BankImageSize(file);
    if (size == 0) return false;
    auto* bytes = static_cast<uint8_t*>(file);
    const Directory d = ReadDirectory(bytes);
    if (!d.swapped) return true;
    Converter c(bytes, size);
    c.Words(0, 2 + size_t(d.chunks) * 2);
    if (ConvertBank(c, c.Word(8))) return true;
    ErrorPrintf("Sound bank image is damaged or of an unknown kind\n");
    return false;
}

}  // namespace snd
