// hkStreamReader family (see hkStream.h).
#include "middleware/havok/hkStream.h"
#include "middleware/havok/hkMemory.h"

#include <cstdio>
#include <cstring>
#if defined(__GLIBC__)
#include <execinfo.h>
#endif

namespace hk {

// @func 0x007E05D8 hkStreamReader::~hkStreamReader
// @func 0x007E0568 hkStreamReader::~hkStreamReader (deleting)
StreamReader::~StreamReader() = default;

// @func 0x007DF8F4 hkStreamReader::skip
int StreamReader::skip(int numBytes)
{
    char scratch[512];
    int done = 0;
    while (done < numBytes) {
        const int want = numBytes - done < int(sizeof scratch) ? numBytes - done : int(sizeof scratch);
        const int got = read(scratch, want);
        if (got <= 0)
            break;
        done += got;
    }
    return done;
}

// @func 0x007E0308 hkSeekableStreamReader::setMark
bool SeekableStreamReader::setMark()
{
    m_markPos = tell();
    return m_markPos != -1;
}

// @func 0x007E036C hkSeekableStreamReader::rewindToMark
bool SeekableStreamReader::rewindToMark() { return seek(m_markPos, SeekWhence::Set); }

// @func 0x007E04DC hkStdioStreamReader::hkStdioStreamReader
StdioStreamReader::StdioStreamReader(const char* filename)
    : m_file(plat::File::Open(filename, plat::File::Mode::Read))
{
    m_isOk = m_file != nullptr;
}

// @func 0x007E05F8 hkStdioStreamReader::~hkStdioStreamReader
// @func 0x007E065C hkStdioStreamReader::~hkStdioStreamReader (deleting)
StdioStreamReader::~StdioStreamReader() = default; // closes the file

// @func 0x007E03D0 hkStdioStreamReader::isOk
bool StdioStreamReader::isOk() const { return m_isOk; }

// A short read marks the stream as finished.
// @func 0x007E044C hkStdioStreamReader::read
int StdioStreamReader::read(void* buf, int numBytes)
{
    const int got = m_file ? int(m_file->Read(buf, std::size_t(numBytes))) : 0;
    if (got <= 0)
        m_isOk = false;
    return got;
}

// @func 0x007E0410 hkStdioStreamReader::seek
bool StdioStreamReader::seek(int offset, SeekWhence whence)
{
    return m_file && m_file->Seek(offset, int(whence));
}

// @func 0x007E03E4 hkStdioStreamReader::tell
int StdioStreamReader::tell() const { return m_file ? int(m_file->Tell()) : -1; }

// The original only opens the file when a name is given (and records that it owns
// the handle; the FILE-wrapping constructor is not used by the game).
// @func 0x007E15EC hkStdioStreamWriter::hkStdioStreamWriter
StdioStreamWriter::StdioStreamWriter(const char* filename)
{
    if (filename)
        m_file = plat::File::Open(filename, plat::File::Mode::Write);
}

// @func 0x007E17DC hkStdioStreamWriter::~hkStdioStreamWriter
// @func 0x007E1720 hkStdioStreamWriter::~hkStdioStreamWriter (deleting)
StdioStreamWriter::~StdioStreamWriter() = default; // closes the file

// @func 0x007E15C8 hkStdioStreamWriter::isOk
bool StdioStreamWriter::isOk() const { return m_file != nullptr; }

// @func 0x007E1660 hkStdioStreamWriter::write
int StdioStreamWriter::write(const void* buf, int numBytes)
{
    if (!m_file || numBytes <= 0)
        return 0;
    const int written = int(m_file->Write(buf, std::size_t(numBytes)));
    if (written <= 0)
        m_file.reset(); // a failed write ends the stream
    return written;
}

// plat::File has no flush of its own; moving a buffered stream to where it already is
// writes out what it still holds.
// @func 0x007E156C hkStdioStreamWriter::flush
void StdioStreamWriter::flush()
{
    if (m_file)
        m_file->Seek(m_file->Tell(), int(SeekWhence::Set));
}

// @func 0x007E1530 hkStdioStreamWriter::seek
bool StdioStreamWriter::seek(int offset, SeekWhence whence)
{
    return m_file && m_file->Seek(offset, int(whence));
}

// @func 0x007E1504 hkStdioStreamWriter::tell
int StdioStreamWriter::tell() const { return m_file ? int(m_file->Tell()) : -1; }

// -- hkMemoryStreamReader --------------------------------------------------------

// @func 0x00A7ED08 hkMemoryStreamReader::hkMemoryStreamReader
MemoryStreamReader::MemoryStreamReader(const void* mem, int memSize, MemoryType type)
    : m_size(memSize), m_type(type)
{
    m_markPos = -1;
    if (type == MemoryType::Copy) {
        auto* copy = static_cast<char*>(easyAlloc(MemoryRouter::getInstance().heap(), memSize));
        std::memcpy(copy, mem, std::size_t(memSize));
        m_buf = copy;
    } else {
        m_buf = static_cast<const char*>(mem);
    }
}

// @func 0x00A7EDE4 hkMemoryStreamReader::~hkMemoryStreamReader
// @func 0x00A7EE80 hkMemoryStreamReader::~hkMemoryStreamReader (deleting)
MemoryStreamReader::~MemoryStreamReader()
{
    if (m_type != MemoryType::DontTake)
        easyFree(MemoryRouter::getInstance().heap(), const_cast<char*>(m_buf));
}

// @func 0x00A7EBF8 hkMemoryStreamReader::isOk
bool MemoryStreamReader::isOk() const { return m_pos != m_size + 1; }

// @func 0x00A7EAE0 hkMemoryStreamReader::read
int MemoryStreamReader::read(void* buf, int numBytes)
{
    if (!isOk())
        return 0;
    const int left = m_size - m_pos;
    const int n = numBytes < left ? numBytes : left;
    std::memcpy(buf, m_buf + m_pos, std::size_t(n));
    m_pos += n;
    if (n == 0 && numBytes != 0)
        m_pos = m_size + 1; // read at the end: end of file
    return n;
}

// @func 0x00A7EC40 hkMemoryStreamReader::skip
int MemoryStreamReader::skip(int numBytes)
{
    if (!isOk())
        return 0;
    const int left = m_size - m_pos;
    const int n = numBytes < left ? numBytes : left;
    m_pos += n;
    if (n == 0 && numBytes != 0)
        m_pos = m_size + 1;
    return n;
}

// @func 0x00A7EA1C hkMemoryStreamReader::setMark
bool MemoryStreamReader::setMark()
{
    m_markPos = m_pos;
    return true;
}

// @func 0x00A7EA30 hkMemoryStreamReader::rewindToMark
bool MemoryStreamReader::rewindToMark()
{
    if (m_markPos < 0)
        return false;
    m_pos = m_markPos;
    return true;
}

// Out-of-range targets clamp (to 0 or the size) and report failure.
// @func 0x00A7EA50 hkMemoryStreamReader::seek
bool MemoryStreamReader::seek(int offset, SeekWhence whence)
{
    int pos = offset;
    if (whence == SeekWhence::Current)
        pos = m_pos + offset;
    else if (whence == SeekWhence::End)
        pos = m_size - offset;
    if (pos < 0) {
        m_pos = 0;
        return false;
    }
    if (pos > m_size) {
        m_pos = m_size;
        return false;
    }
    m_pos = pos;
    return true;
}

// -- hkBufferedStreamReader ------------------------------------------------------

// @func 0x007DFEF8 hkBufferedStreamReader::hkBufferedStreamReader
BufferedStreamReader::BufferedStreamReader(StreamReader* stream, int bufferSize)
    : m_stream(stream), m_buf(new char[std::size_t(bufferSize)]), m_capacity(bufferSize)
{
    if (m_stream)
        m_stream->addReference();
}

// @func 0x007E0064 hkBufferedStreamReader::~hkBufferedStreamReader
BufferedStreamReader::~BufferedStreamReader()
{
    if (m_stream)
        m_stream->removeReference();
    delete[] m_buf;
}

// @func 0x007DFFAC hkBufferedStreamReader::~hkBufferedStreamReader (deleting)
void BufferedStreamReader::destroyAndFree(BufferedStreamReader* reader)
{
    const int size = reader->m_memSizeAndFlags;
    reader->~BufferedStreamReader();
    MemoryRouter::getInstance().heap().blockFree(reader, size);
}

// @func 0x007DFB78 hkBufferedStreamReader::setMark
bool BufferedStreamReader::setMark(int markLimit)
{
    m_bufferMark = m_cur;
    m_markLimit = markLimit;
    return markLimit <= m_capacity;
}

// @func 0x007DFBA0 hkBufferedStreamReader::rewindToMark
bool BufferedStreamReader::rewindToMark()
{
    if (m_bufferMark < 0)
        return false;
    m_cur = m_bufferMark;
    return true;
}

// Marked bytes are moved to the front of the buffer, padded so that the new data starts
// on a disc sector boundary; a mark whose limit has been passed is dropped.
// @func 0x007E00E0 hkBufferedStreamReader::refillBuffer
bool BufferedStreamReader::refill(int minBytes)
{
    constexpr int kSectorSize = 512;
    constexpr int kReadGranularity = 32;
    if (!m_stream || !m_stream->isOk())
        return false;
    const int kept = m_cur - m_bufferMark;
    if (m_bufferMark < 0 || kept >= m_markLimit) {
        m_bufferMark = m_markLimit = -1;
        m_cur = m_size = 0;
    } else if (m_bufferMark > 0) {
        const int partial = kept % kSectorSize;
        const int newMark = partial == 0 ? 0 : kSectorSize - partial;
        std::memmove(m_buf + newMark, m_buf + m_bufferMark, std::size_t(kept));
        m_bufferMark = newMark;
        m_cur = m_size = newMark + kept;
    }

    int wanted = m_capacity - m_size;
    if (minBytes >= 0 && minBytes < wanted)
        wanted = minBytes;
    int total = 0;
    while (total < wanted) {
        int chunk = wanted - total;
        if (chunk > kReadGranularity)
            chunk -= chunk % kReadGranularity;
        const int got = m_stream->read(m_buf + m_size, chunk);
        if (got <= 0)
            break;
        m_size += got;
        total += got;
        if (got < chunk)
            break;
    }
    return total > 0;
}

// Ok while buffered bytes remain, then as long as the stream is.
// @func 0x007DFE60 hkBufferedStreamReader::isOk
bool BufferedStreamReader::isOk() const
{
    return m_cur != m_size || (m_stream && m_stream->isOk());
}

// @func 0x007DFCF0 hkBufferedStreamReader::read
int BufferedStreamReader::read(void* buf, int numBytes)
{
    char* dst = static_cast<char*>(buf);
    int left = numBytes;
    while (left > m_size - m_cur) {
        const int avail = m_size - m_cur;
        std::memcpy(dst, m_buf + m_cur, std::size_t(avail));
        dst += avail;
        left -= avail;
        m_cur += avail;
        if (!refill())
            return numBytes - left;
    }
    std::memcpy(dst, m_buf + m_cur, std::size_t(left));
    m_cur += left;
    return numBytes;
}

// @func 0x007DFA94 hkBufferedStreamReader::skip
int BufferedStreamReader::skip(int numBytes)
{
    int left = numBytes;
    while (left > m_size - m_cur) {
        left -= m_size - m_cur;
        m_cur = m_size;
        if (!refill())
            return numBytes - left;
    }
    m_cur += left;
    return numBytes;
}

// @func 0x007DFBC0 hkBufferedStreamReader::seekTellSupported
// NOTE: the console asks the wrapped stream; port readers all support seek/tell.
bool BufferedStreamReader::seekTellSupported() const { return m_stream != nullptr; }

// Seeking drops the buffered bytes and the mark.
// @func 0x007DFC20 hkBufferedStreamReader::seek
bool BufferedStreamReader::seek(int offset, SeekWhence whence)
{
    m_cur = m_size = 0;
    m_markPos = -1;
    return m_stream && m_stream->seek(offset, whence);
}

// The stream's position minus what is still buffered.
// @func 0x007DFC80 hkBufferedStreamReader::tell
int BufferedStreamReader::tell() const
{
    const int pos = m_stream ? m_stream->tell() : -1;
    return pos < 0 ? -1 : pos - (m_size - m_cur);
}

// -- hkBufferedStreamWriter ---------------------------------------------------

// @func 0x007E0C1C hkBufferedStreamWriter::hkBufferedStreamWriter(void*, int, hkBool)
BufferedStreamWriter::BufferedStreamWriter(void* memory, int memorySize, bool memoryIsString)
    : m_buf(static_cast<char*>(memory)), m_bufCapacity(memorySize)
{
    if (memoryIsString) {
        m_bufCapacity = memorySize - 1; // keep room for the terminator
        std::memset(memory, 0, std::size_t(memorySize));
    }
}

// @func 0x007E0CE0 hkBufferedStreamWriter::hkBufferedStreamWriter(hkStreamWriter*, int)
BufferedStreamWriter::BufferedStreamWriter(StreamWriter* stream, int bufferSize)
    : m_stream(stream), m_buf(new char[std::size_t(bufferSize)]), m_bufCapacity(bufferSize), m_ownBuffer(true)
{
    if (m_stream)
        m_stream->addReference();
}

// NOTE: which of the two addresses is the deleting variant is a guess.
// @func 0x007E11E8 hkBufferedStreamWriter::~hkBufferedStreamWriter
// @func 0x007E137C hkBufferedStreamWriter::~hkBufferedStreamWriter (deleting)
BufferedStreamWriter::~BufferedStreamWriter()
{
    if (m_stream) {
        flushBuffer();
        m_stream->flush();
        m_stream->removeReference();
    }
    if (m_ownBuffer)
        delete[] m_buf;
}

bool BufferedStreamWriter::flushBuffer()
{
    int done = 0;
    while (done < m_bufSize) {
        const int n = m_stream->write(m_buf + done, m_bufSize - done);
        if (n == 0)
            break;
        done += n;
    }
    const bool complete = done == m_bufSize;
    m_bufSize = 0;
    return complete;
}

// In memory mode the stream stays ok until the memory is full.
// @func 0x007E0B74 hkBufferedStreamWriter::isOk
bool BufferedStreamWriter::isOk() const
{
    return m_stream ? m_stream->isOk() : m_bufSize != m_bufCapacity;
}

// @func 0x007E1020 hkBufferedStreamWriter::write
int BufferedStreamWriter::write(const void* buf, int numBytes)
{
    const char* src = static_cast<const char*>(buf);
    int left = numBytes;
    while (left > 0) {
        const int room = m_bufCapacity - m_bufSize;
        const int n = left < room ? left : room;
        std::memcpy(m_buf + m_bufSize, src, std::size_t(n));
        m_bufSize += n;
        src += n;
        left -= n;
        if (left == 0)
            break;
        // Buffer full: memory mode stops, stream mode drains and carries on.
        if (!m_stream || !flushBuffer())
            break;
    }
    return numBytes - left;
}

// @func 0x007E0F2C hkBufferedStreamWriter::flush
void BufferedStreamWriter::flush()
{
    if (!m_stream)
        return;
    flushBuffer();
    m_stream->flush();
}

// Memory mode can always seek; stream mode asks the target.
// @func 0x007E0AE8 hkBufferedStreamWriter::seekTellSupported
bool BufferedStreamWriter::seekTellSupported() const
{
    return m_stream ? m_stream->seekTellSupported() : true;
}

// Seeking outside the memory clamps (to the start for negative positions, to
// the end past the capacity) and reports failure.
// @func 0x007E0D90 hkBufferedStreamWriter::seek
bool BufferedStreamWriter::seek(int offset, SeekWhence whence)
{
    if (m_stream) {
        flushBuffer();
        return m_stream->seek(offset, whence);
    }
    int pos = offset;
    if (whence == SeekWhence::Current)
        pos = m_bufSize + offset;
    else if (whence == SeekWhence::End)
        pos = m_bufSize - offset; // NOTE: the original measures End from the write position
    if (pos < 0) {
        m_bufSize = 0;
        return false;
    }
    if (pos > m_bufCapacity) {
        m_bufSize = m_bufCapacity;
        return false;
    }
    m_bufSize = pos;
    return true;
}

// @func 0x007E09D0 hkBufferedStreamWriter::tell
int BufferedStreamWriter::tell() const
{
    int base = 0;
    if (m_stream) {
        base = m_stream->tell();
        if (base < 0)
            return -1;
    }
    return base + m_bufSize;
}

// -- hkStackTracer -------------------------------------------------------------

// @func 0x007E18C0 hkStackTracer::create (singleton instance)
StackTracer& StackTracer::getInstance()
{
    static StackTracer s_instance;
    return s_instance;
}

// @func 0x007E1A78 hkStackTracer::~hkStackTracer
// @func 0x007E1A10 hkStackTracer::~hkStackTracer (deleting)
StackTracer::~StackTracer() = default;

// The console walks the PowerPC back-chain; the port asks the C library where
// it can and reports an empty trace elsewhere.
// @func 0x007E188C hkStackTracer::getStackTrace
int StackTracer::getStackTrace(uintptr_t* trace, int maxTrace) const
{
#if defined(__GLIBC__)
    void* frames[128];
    int n = backtrace(frames, maxTrace < 128 ? maxTrace : 128);
    for (int i = 0; i < n; ++i)
        trace[i] = reinterpret_cast<uintptr_t>(frames[i]);
    return n;
#else
    (void)trace;
    (void)maxTrace;
    return 0;
#endif
}

// @func 0x007E1938 hkStackTracer::dumpStackTrace
void StackTracer::dumpStackTrace(const uintptr_t* trace, int numTrace, PrintFunc print, void* context) const
{
    char line[256];
    for (int i = 0; i < numTrace; ++i) {
        std::snprintf(line, sizeof line, "0x%08llx\n", static_cast<unsigned long long>(trace[i]));
        print(line, context);
    }
}

} // namespace hk
