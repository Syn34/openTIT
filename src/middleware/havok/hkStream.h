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
    virtual bool seek(int offset, SeekWhence whence) { (void)offset; (void)whence; return false; }
    virtual int tell() const { return -1; }
};

// A reader that can remember one position and go back to it.
class SeekableStreamReader : public StreamReader {
public:
    // Remembers the current position; false when the stream cannot report one.
    bool setMark();
    bool rewindToMark();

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

// hkStackTracer: captures and prints call stacks for memory debugging.
class StackTracer : public ReferencedObject {
public:
    using PrintFunc = void (*)(const char* text, void* context);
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
