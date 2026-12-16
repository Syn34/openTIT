// Functions shared by the Bink playback files (not part of the public API).
#pragma once

#include "middleware/bink/Bink.h"

namespace bink {

// Locks (Bink.cpp).
void LockMutexTraced(rad::Mutex* mutex);
void UnlockMutexTraced(rad::Mutex* mutex);
bool LockMutexTimeoutTraced(rad::Mutex* mutex, int32_t timeoutMs);
bool TryLockInstanceIo(Bink* bink);
void LockInstanceIo(Bink* bink);
void UnlockInstanceIo(Bink* bink);
bool FileReadFrame(Bink* bink, uint32_t index);
bool FileReadHeader(Bink* bink, int64_t offset, void* dst, uint32_t bytes);

// Background work (BinkBackground.cpp).
void GlobalsAddRef();
void GlobalsRelease();
void RegisterOpen(Bink* bink);
void UnregisterOpen(Bink* bink);
void StopIoThread();
void StopSoundThread();
void WaitForFrameIo(Bink* bink);
void ServiceBackground(Bink* bink);
void MixSound(Bink* bink);
bool ServiceSoundTracks(Bink* bink, bool resync);
void RecordFrameTiming(Bink* bink, uint32_t nowMs);
void FileSetIoBuffer(Bink* bink, uint32_t bytes);
bool FileServiceBackground(Bink* bink);
SoundOutput* CurrentSoundOutput();

}  // namespace bink
