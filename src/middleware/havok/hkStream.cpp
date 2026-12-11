// hkStreamReader family (see hkStream.h).
#include "middleware/havok/hkStream.h"

#include <cstdio>
#include <cstring>
#if defined(__GLIBC__)
#include <execinfo.h>
#endif

namespace hk {

// @func 0x007E05D8 hkStreamReader::~hkStreamReader
// @func 0x007E0568 hkStreamReader::~hkStreamReader (deleting)
StreamReader::~StreamReader() = default;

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

// NOTE: plat::File writes straight through, so there is nothing to flush.
// @func 0x007E156C hkStdioStreamWriter::flush
void StdioStreamWriter::flush() {}

// @func 0x007E1530 hkStdioStreamWriter::seek
bool StdioStreamWriter::seek(int offset, SeekWhence whence)
{
    return m_file && m_file->Seek(offset, int(whence));
}

// @func 0x007E1504 hkStdioStreamWriter::tell
int StdioStreamWriter::tell() const { return m_file ? int(m_file->Tell()) : -1; }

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
