// hkStreamReader family (see hkStream.h).
#include "middleware/havok/hkStream.h"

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

} // namespace hk
