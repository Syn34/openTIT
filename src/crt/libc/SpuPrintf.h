// openTIT - the SPU printf server, PC version.
//
// On the console SPU programs cannot print: their printf packs the format
// and arguments into a block in the SPU's local store and sends an event to
// a PPU thread, the "_SPU_printf_server", which reads the block out of the
// local store, formats the text on the PPU, hands it to an output handler
// and answers the SPU through its mailbox with the character count.
//
// The PC version keeps that job: clients (the CPU job programs standing in
// for SPU programs) attach to the server and post requests that name their
// memory image (`SpuPrintfStore`) and the offset of the argument block in
// it. The server formats on the host thread and passes the text on.
//
// Argument block layout (one 16-byte slot each, values native-endian at the
// start of their slot, as the SPU ABI passes variadic arguments in
// quadwords): slot 0 holds the store offset of the format string, then one
// slot per argument. Strings and %n targets are store offsets; 64-bit
// integers (ll, j, z, t) and floating point (double) take 8 bytes.
#pragma once

#include <cstddef>
#include <cstdint>

namespace crt {

// A client's memory as the server sees it (the console: an SPU local store).
struct SpuPrintfStore {
    uint8_t* data = nullptr;
    uint32_t size = 0;
};

// Receives each formatted line; returns the count reported back (the
// default writes to standard output).
using SpuPrintfHandler = int (*)(const char* text);

// Error codes (CELL_EBUSY, CELL_ESRCH, CELL_EINVAL).
enum : int32_t {
    kSpuPrintf_Busy = int32_t(0x8001000A),
    kSpuPrintf_NotRunning = int32_t(0x8001000F),
    kSpuPrintf_Invalid = int32_t(0x80010002),
};

int SpuPrintfInitialize(int priority, SpuPrintfHandler handler);
int SpuPrintfFinalize();
int SpuPrintfAttachGroup(uint32_t group);
int SpuPrintfAttachThread(uint32_t thread);
int SpuPrintfDetachGroup(uint32_t group);
int SpuPrintfDetachThread(uint32_t thread);
// Posts a request from `thread` (attached directly or through `group`) and
// waits for the server's answer: the formatted length, or an error code.
int SpuPrintfPost(uint32_t group, uint32_t thread, const SpuPrintfStore& store, uint32_t argsOffset);

// Formats the request at `argsOffset` of `store` into `dst` (at most
// `size` bytes including the terminator). Returns the full length, or -1.
int FormatSpuPrintf(char* dst, size_t size, const SpuPrintfStore& store, uint32_t argsOffset);

} // namespace crt
