// hkStreamReader / hkSeekableStreamReader / hkStdioStreamReader for the Havok compat
// layer. The console reads through the C stdio FILE API; the port reads through
// plat::File.
#pragma once
#include <cstdint>
#include <memory>

#include "middleware/havok/hkReferencedObject.h"
#include "platform/Platform.h"

namespace hk {

class StreamReader : public ReferencedObject {
public:
    enum class SeekWhence { Set = 0, Current = 1, End = 2 };

    ~StreamReader() override;

    virtual bool isOk() const = 0;
    // Reads up to numBytes; returns the number read.
    virtual int read(void* buf, int numBytes) = 0;
    // Skips up to numBytes; returns the number skipped.
    virtual int skip(int numBytes);
    virtual bool seek(int offset, SeekWhence whence) { (void)offset; (void)whence; return false; }
    virtual int tell() const { return -1; }
};

// A reader that can remember one position and go back to it.
class SeekableStreamReader : public StreamReader {
public:
    // Remembers the current position; false when the stream cannot report one.
    virtual bool setMark();
    virtual bool rewindToMark();

protected:
    int m_markPos = -1;
};

// Reads a file from start to end (hkStdioStreamReader).
class StdioStreamReader : public SeekableStreamReader {
public:
    explicit StdioStreamReader(const char* filename);
    ~StdioStreamReader() override;

    bool isOk() const override;
    int read(void* buf, int numBytes) override;
    bool seek(int offset, SeekWhence whence) override;
    int tell() const override;

private:
    std::unique_ptr<plat::File> m_file;
    bool m_isOk = true;
};

// Reads from a block of memory (hkMemoryStreamReader). Reading past the end puts
// the stream into the end-of-file state (position == size + 1).
class MemoryStreamReader : public SeekableStreamReader {
public:
    enum class MemoryType {
        Copy,      // keep a private copy of the data
        Take,      // take ownership of the caller's heap block
        DontTake,  // borrow the caller's data
    };
    MemoryStreamReader(const void* mem, int memSize, MemoryType type);
    ~MemoryStreamReader() override;
    bool isOk() const override;
    int read(void* buf, int numBytes) override;
    int skip(int numBytes) override;
    // The vtable slot between skip and setMark (hkStreamReader::markSupported): a
    // memory reader supports marks whenever it has a buffer to go back into.
    // NOTE: name from the slot position; the console tests the size field only.
    // @func 0x00A7E9F8 hkMemoryStreamReader::markSupported
    bool markSupported() const { return m_size != 0; }
    bool setMark() override;
    bool rewindToMark() override;
    bool seek(int offset, SeekWhence whence) override;
    int tell() const override { return m_pos; }

private:
    const char* m_buf = nullptr;
    int m_pos = 0;
    int m_size = 0;
    MemoryType m_type = MemoryType::DontTake;
};

// Reads another stream through a buffer of its own (hkBufferedStreamReader).
class BufferedStreamReader : public SeekableStreamReader {
public:
    BufferedStreamReader(StreamReader* stream, int bufferSize);
    ~BufferedStreamReader() override;
    bool isOk() const override;
    int read(void* buf, int numBytes) override;
    int skip(int numBytes) override;
    bool seekTellSupported() const;
    bool seek(int offset, SeekWhence whence) override;
    int tell() const override;
    static void destroyAndFree(BufferedStreamReader* reader);

    // Marks within the buffer: rewinding works until the buffer is refilled. setMark
    // fails when `markLimit` bytes would not fit in the buffer.
    // @func 0x007DFE3C hkBufferedStreamReader::markSupported
    bool markSupported() const { return m_capacity != 0; }
    bool setMark(int markLimit);
    bool rewindToMark() override;

private:
    // Reads more data behind the (fully consumed) buffer contents; false at the end. The
    // bytes since a still valid mark are kept. minBytes < 0 fills the whole buffer,
    // otherwise reading stops once that many bytes arrived.
    bool refill(int minBytes = -1);

    int m_bufferMark = -1;
    int m_markLimit = -1;

    StreamReader* m_stream = nullptr;
    char* m_buf = nullptr;
    int m_cur = 0;      // next byte to hand out
    int m_size = 0;     // bytes in the buffer
    int m_capacity = 0;
};

class StreamWriter : public ReferencedObject {
public:
    enum class SeekWhence { Set = 0, Current = 1, End = 2 };

    virtual bool isOk() const = 0;
    virtual int write(const void* buf, int numBytes) = 0;
    virtual void flush() {}
    virtual bool seekTellSupported() const { return false; }
    virtual bool seek(int offset, SeekWhence whence) { (void)offset; (void)whence; return false; }
    virtual int tell() const { return -1; }
};

// hkBufferedStreamWriter: either batches writes to another writer through a
// buffer of its own, or writes into fixed caller memory (optionally keeping
// the last byte for a terminating zero so the memory stays a C string).
class BufferedStreamWriter : public StreamWriter {
public:
    BufferedStreamWriter(void* memory, int memorySize, bool memoryIsString);
    BufferedStreamWriter(StreamWriter* stream, int bufferSize);
    ~BufferedStreamWriter() override;
    bool isOk() const override;
    int write(const void* buf, int numBytes) override;
    void flush() override;
    bool seekTellSupported() const override;
    bool seek(int offset, SeekWhence whence) override;
    int tell() const override;

private:
    // Writes the buffered bytes to the target stream; false if it stalled.
    bool flushBuffer();

    StreamWriter* m_stream = nullptr; // null in memory mode
    char* m_buf = nullptr;
    int m_bufSize = 0;                // bytes currently in the buffer / write position
    int m_bufCapacity = 0;
    bool m_ownBuffer = false;
};

// hkCrc32StreamWriter: a stream writer that only accumulates a CRC of what it is given.
class Crc32StreamWriter : public StreamWriter {
public:
    explicit Crc32StreamWriter(std::uint32_t initial = 0) : m_crc(initial) {}
    bool isOk() const override { return true; }
    int write(const void* data, int numBytes) override;
    std::uint32_t getCrc() const { return m_crc; }

private:
    std::uint32_t m_crc;
};

// hkStackTracer: captures and prints call stacks for memory debugging.
class StackTracer : public ReferencedObject {
public:
    using PrintFunc = void (*)(const char* text, void* context);
    // The process-wide tracer (the singleton's create function).
    static StackTracer& getInstance();
    ~StackTracer() override;
    // Fills `trace` with up to maxTrace return addresses of the current call
    // stack; returns how many were written.
    int getStackTrace(uintptr_t* trace, int maxTrace) const;
    // Prints one "0x%08x" line per address through `print`.
    void dumpStackTrace(const uintptr_t* trace, int numTrace, PrintFunc print, void* context) const;
};

// Writes a file (hkStdioStreamWriter). A failed write closes the file.
class StdioStreamWriter : public StreamWriter {
public:
    explicit StdioStreamWriter(const char* filename);
    ~StdioStreamWriter() override;

    bool isOk() const override;
    int write(const void* buf, int numBytes) override;
    void flush() override;
    bool seek(int offset, SeekWhence whence) override;
    int tell() const override;

private:
    std::unique_ptr<plat::File> m_file;
};

} // namespace hk
