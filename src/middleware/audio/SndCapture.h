// brbCapture: records the mixer output (through a capture plugin on the master rack) into
// files on disk, one per track.
#pragma once

#include <cstdint>

#include "middleware/audio/SndRound16.h"


namespace snd::capture {

struct Capture {
    r16::Allocator* allocator_0;
    const r16::OutputRouting* routing_4;
    uint8_t* buffer_8;              // blockCount_28 frames of frameBytes_14
    uint32_t field_C;
    uint32_t blockBytes_10;         // bytes written per channel and block
    uint32_t frameBytes_14;
    uint32_t field_18;
    uint32_t writeBlock_1C;         // block the plugin fills next
    uint32_t readBlock_20;          // block written to disk next
    uint32_t routingIndex_24;       // 0xFF = current routing
    uint32_t blockCount_28;
    uint32_t blocksPerFile_2C;      // the file offset restarts after this many blocks
    uint32_t blockInFile_30;
    uint32_t fields_34[4];
    uint32_t flags_44;              // bit 2: one interleaved file; bit 6: don't warn on blocking
    uint32_t field_48, field_4C;
    uint8_t recording_50;
    uint8_t blockPending_51;        // a block was handed to the plugin and is not ready yet
    uint32_t trackCount_54;
    uint32_t nextTrack_58;
    mod::ModuleHost* host_5C;       // the capture plugin instance; null = not running
    uint64_t fileOffset_60;
    r16::AioOwner files_68[8];      // one per output channel
    r16::AioRequest* tracks_A8;     // write requests, used round robin

    // Stops recording, waits for the plugin and every track to drain, closes the files,
    // ends async I/O and frees the buffer.
    void Shutdown();
    // Per frame: once the plugin has filled a block, queues it to the channel files and hands
    // the plugin the next block; once recording was stopped and the plugin is done, drains the
    // writes, closes the files and detaches. 0, or -1 when a write could not be started.
    int32_t Process();
};

// Mount point async I/O was started on (empty when none).
extern char g_captureMountPoint[32];  // NOTE: 0x00F8EDE4, length unknown

// The session's capture unit (brb globals +0x2A80). NOTE: kept as its own global.
extern Capture g_capture;

}  // namespace snd::capture
