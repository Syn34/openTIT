// hkOstream: text output onto a stream writer it holds by counted reference.
#pragma once
#include <cstdarg>
#include <cstdint>

#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkStream.h"

namespace hk {

class StringBuf;
class StringPtr;

class Ostream : public ReferencedObject {
public:
    explicit Ostream(StreamWriter* writer);
    // Writes into caller memory, kept zero terminated.
    Ostream(void* memory, int memorySize);
    ~Ostream() override;
    static void destroyAndFree(Ostream* stream);

    bool isOk() const;
    StreamWriter* getStreamWriter() const { return m_writer; }

    // Null strings print as "(null)".
    Ostream& operator<<(const char* s);
    Ostream& operator<<(const StringBuf& s);
    Ostream& operator<<(const StringPtr& s);
    Ostream& operator<<(int i);
    Ostream& operator<<(unsigned u);
    void printf(const char* format, ...);

private:
    void writeString(const char* s, int length);

    StreamWriter* m_writer = nullptr;
};

// hkErrStream: an hkOstream onto the error handler's message buffer; it adds nothing
// to hkOstream but its own vtable.
class ErrStream : public Ostream {
public:
    ErrStream(void* memory, int memorySize) : Ostream(memory, memorySize) {}
    ~ErrStream() override;
    static void destroyAndFree(ErrStream* stream);
};

// hkOArchive: binary output onto a stream writer, optionally byte swapping.
class OArchive : public ReferencedObject {
public:
    OArchive(StreamWriter* writer, bool byteSwap);
    void write16(std::uint16_t value);
    void write32(std::uint32_t value);

private:
    StreamWriter* m_writer = nullptr;
    bool m_byteSwap = false;
};

// hkIArchive: binary input from a stream reader, optionally byte swapping.
class IArchive : public ReferencedObject {
public:
    IArchive(StreamReader* reader, bool byteSwap);
    // Reads raw bytes; returns the number read.
    int readRaw(void* buf, int numBytes);
    // Reads `numElements` elements of `elemSize` bytes (2, 4 or 8 are swapped when the
    // archive swaps).
    void readArrayGeneric(void* buf, int elemSize, int numElements);

private:
    StreamReader* m_reader = nullptr;
    bool m_byteSwap = false;
};

// hkIstream: text input; this port only needs the in-memory form.
class Istream : public ReferencedObject {
public:
    Istream(const void* memory, int memorySize);
    // NOTE: the console destructors (0x00A7E8BC / 0x00A7E90C) are tagged as images.
    ~Istream() override;
    StreamReader* getStreamReader() const { return m_reader; }

private:
    StreamReader* m_reader = nullptr;
};

} // namespace hk
