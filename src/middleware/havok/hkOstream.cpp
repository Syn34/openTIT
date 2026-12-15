// hkOstream; see hkOstream.h.
#include "middleware/havok/hkOstream.h"

#include <cstdio>
#include <cstring>

#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkString.h"
#include "middleware/havok/hkStringBuf.h"

namespace hk {

namespace {
constexpr int kFormatBufferSize = 0x2728;   // the original's on-stack format buffer
const char kNullString[] = "(null)";
} // namespace

// @func 0x007DF3CC hkOstream::hkOstream(hkStreamWriter*)
Ostream::Ostream(StreamWriter* writer) : m_writer(writer)
{
    if (m_writer)
        m_writer->addReferenceLockUnchecked();
}

// NOTE: the console places the buffered writer object in the last 32 bytes of
// `memory` and writes into the rest; the port allocates the writer separately and
// keeps the same usable size.
// @func 0x007DE4A0 hkOstream::hkOstream(void*, int, hkBool)
Ostream::Ostream(void* memory, int memorySize)
{
    constexpr int kWriterSize = 0x20;
    m_writer = new BufferedStreamWriter(memory, memorySize - kWriterSize, true);
}

// @func 0x007DF5C0 hkOstream::~hkOstream
// @func 0x007DF610 hkOstream::~hkOstream (identical copy)
Ostream::~Ostream()
{
    if (m_writer)
        m_writer->removeReferenceLockUnchecked();
}

// @func 0x007DF660 hkOstream::~hkOstream (deleting)
void Ostream::destroyAndFree(Ostream* stream)
{
    const int size = stream->m_memSizeAndFlags;
    stream->~Ostream();
    MemoryRouter::getInstance().heap().blockFree(stream, size);
}

// @func 0x007D6F50 hkErrStream::~hkErrStream
ErrStream::~ErrStream() = default;

// @func 0x007D6EA8 hkErrStream::~hkErrStream (deleting)
void ErrStream::destroyAndFree(ErrStream* stream)
{
    const int size = stream->m_memSizeAndFlags;
    stream->~ErrStream();
    MemoryRouter::getInstance().heap().blockFree(stream, size);
}

// @func 0x007DEC74 hkOstream::isOk
bool Ostream::isOk() const
{
    return m_writer->isOk();
}

void Ostream::writeString(const char* s, int length)
{
    if (s)
        m_writer->write(s, length);
    else
        m_writer->write(kNullString, int(sizeof(kNullString)) - 1);
}

// @func 0x007DF2E8 hkOstream::operator<<(const char*)
Ostream& Ostream::operator<<(const char* s)
{
    writeString(s, s ? int(std::strlen(s)) : 0);
    return *this;
}

// @func 0x007DF41C hkOstream::operator<<(const hkStringBuf&)
Ostream& Ostream::operator<<(const StringBuf& s)
{
    writeString(s.cString(), s.getLength());
    return *this;
}

// @func 0x007DF4D8 hkOstream::operator<<(const hkStringPtr&)
Ostream& Ostream::operator<<(const StringPtr& s)
{
    const char* chars = s.cString();
    writeString(chars, chars ? s.getLength() : 0);
    return *this;
}

// @func 0x007DF850 hkOstream::operator<<(int)
Ostream& Ostream::operator<<(int i)
{
    char buf[kFormatBufferSize];
    std::snprintf(buf, sizeof buf, "%i", i);
    return *this << static_cast<const char*>(buf);
}

// @func 0x007DF7AC hkOstream::operator<<(unsigned)
Ostream& Ostream::operator<<(unsigned u)
{
    char buf[kFormatBufferSize];
    std::snprintf(buf, sizeof buf, "%u", u);
    return *this << static_cast<const char*>(buf);
}

// @func 0x007DF6F8 hkOstream::printf
void Ostream::printf(const char* format, ...)
{
    char buf[kFormatBufferSize];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buf, sizeof buf, format, args);
    va_end(args);
    m_writer->write(buf, int(std::strlen(buf)));
}

// --- hkOArchive ------------------------------------------------------------------------

// NOTE: the archive's destructors (0x007DED08 / 0x007DED50) are modelled as images in
// hkCompleteDtors.cpp / hkMemberDtors.cpp; they release the writer reference taken here.
// @func 0x007DECBC hkOArchive::hkOArchive(hkStreamWriter*, hkBool)
OArchive::OArchive(StreamWriter* writer, bool byteSwap) : m_writer(writer), m_byteSwap(byteSwap)
{
    m_writer->addReference();
}

// @func 0x007DEDE0 hkOArchive::write16
void OArchive::write16(std::uint16_t value)
{
    if (m_byteSwap)
        value = std::uint16_t((value >> 8) | (value << 8));
    m_writer->write(&value, int(sizeof value));
}

// @func 0x007DF028 hkOArchive::write32
void OArchive::write32(std::uint32_t value)
{
    if (m_byteSwap)
        value = (value >> 24) | ((value >> 8) & 0xFF00u) | ((value << 8) & 0xFF0000u) | (value << 24);
    m_writer->write(&value, int(sizeof value));
}

// --- hkIArchive / hkIstream -------------------------------------------------------------

// @func 0x00A7E6B8 hkIArchive::hkIArchive(hkStreamReader*, hkBool)
IArchive::IArchive(StreamReader* reader, bool byteSwap) : m_reader(reader), m_byteSwap(byteSwap)
{
    m_reader->addReference();
}

// @func 0x00A7E670 hkIArchive::readRaw
int IArchive::readRaw(void* buf, int numBytes)
{
    return m_reader->read(buf, numBytes);
}

// @func 0x00A7E428 hkIArchive::readArrayGeneric
void IArchive::readArrayGeneric(void* buf, int elemSize, int numElements)
{
    m_reader->read(buf, elemSize * numElements);
    if (!m_byteSwap || (elemSize != 2 && elemSize != 4 && elemSize != 8))
        return;
    auto* bytes = static_cast<std::uint8_t*>(buf);
    for (int i = 0; i < numElements; ++i) {
        std::uint8_t* elem = bytes + i * elemSize;
        for (int lo = 0, hi = elemSize - 1; lo < hi; ++lo, --hi) {
            const std::uint8_t t = elem[lo];
            elem[lo] = elem[hi];
            elem[hi] = t;
        }
    }
}

// The memory is borrowed, not copied.
// @func 0x00A7E7F8 hkIstream::hkIstream(const void*, int)
Istream::Istream(const void* memory, int memorySize)
    : m_reader(new MemoryStreamReader(memory, memorySize, MemoryStreamReader::MemoryType::DontTake))
{
}

Istream::~Istream()
{
    if (m_reader)
        m_reader->removeReference();
}

} // namespace hk
