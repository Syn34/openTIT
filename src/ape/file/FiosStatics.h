// openTIT - the FIOS library's global objects as explicit init / shutdown.
//
// On the console each FIOS source file has a static constructor (run by the
// ELF's init array) and some a destructor. The PC port runs them from
// ape::SystemInit / SystemShutdown, before the file system starts.
#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace ape::fios {

class Media;
class Scheduler;
namespace platform { class Mutex; class Cond; }

// Library start-up parameters (FIOS parameters_t, 0x44 bytes).
struct InitParams {
    static constexpr uint32_t kVersion = 0x01324000;   // FIOS 1.3.2
    uint32_t size = 0x44;
    uint32_t version = kVersion;
    // NOTE: a u16 count the library clamps to 1..256 and rounds up to even;
    // its meaning (operation pool size?) is not confirmed.
    uint16_t field_0C = 0;
    bool silent = false;   // NOTE: a byte the console keeps right after the copy (+0x44)
};

struct Statics {
    // Every live media object (lock created on first registration on the
    // console: "s_mediaListLock").
    std::mutex mediaListLock;
    std::vector<Media*> mediaList;
    // Shared lock / condition operations wait on ("opWait"), created lazily.
    std::unique_ptr<platform::Mutex> opWaitLock;
    std::unique_ptr<platform::Cond> opWaitCond;
    // Last overlay id handed out.
    int32_t lastOverlayId = 0;
    // Scheduler slots: [0] the default scheduler.
    Scheduler* schedulers[2] = {};
    // Serialises cellFs calls on the HDD media ("ps3HDDLock").
    std::unique_ptr<platform::Mutex> hddLock;
    // Time base: ticks per second of the clock CurrentTimeNs is derived
    // from, and the local time zone's offset from UTC in seconds.
    bool initialized = false;
    InitParams params;
    double ticksPerSecond = 0.0;
    int32_t timeZoneOffset = 0;
};
Statics& GetStatics();
// The lock guarding the media list (created on first use).
std::mutex& MediaListLock();

// FIOSInit: validates the parameters, keeps a copy, creates the shared wait
// objects and marks the library ready. Returns false on a header mismatch.
bool Initialize(const InitParams& params);
bool IsInitialized();
const InitParams& GetInitParams();
// The lazily created shared "opWait" lock and condition.
platform::Mutex& OpWaitLock();
platform::Cond& OpWaitCond();

// Runs all FIOS static constructors / destructors (see FiosStatics.cpp).
void InitStatics();
void ShutdownStatics();

// The individual translation units' blocks.
void InitMediaStatics();
void ShutdownMediaStatics();
void InitOpWaitStatics();
void InitOverlayStatics();
void InitSchedulerStatics();
void InitHddStatics();
void ShutdownHddStatics();
void InitTimeStatics();

// Media registration (the console's media list).
void RegisterMedia(Media* media);
void UnregisterMedia(Media* media);

} // namespace ape::fios
