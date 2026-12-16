// openTIT - the support layer under Sony's FIOS (logging, hashing, time and
// the named lock / condition / thread objects the scheduler, media and cache
// are built on). On PS3 these wrap sys_lwmutex / sys_lwcond / sys_rwlock /
// sys_ppu_thread and log failures by object name; on PC they sit on the
// standard library.
#pragma once

#include <condition_variable>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <thread>

namespace ape::fios::platform {

// Log sink: the game may install one; otherwise messages go to stderr.
using LogFunction = void (*)(const char* format, va_list args);
void SetLogFunction(LogFunction function);
void VLog(const char* format, va_list args);
void Log(const char* format, ...);

// Bounded string copy that always terminates; returns strlen(src).
size_t StrLCopy(char* dst, const char* src, size_t capacity);
// Appends `src` to the terminated string in `dst`; returns the length the
// result would have had without truncation.
size_t StrLCat(char* dst, const char* src, size_t capacity);
// Case-insensitive strcmp (ASCII).
int StrCaseCompare(const char* a, const char* b);
// Number of set bits.
int PopCount(uint32_t value);
// Compares two 16-byte digests (PSARC name hashes); memcmp result.
int CompareDigest(const void* a, const void* b);
// Scales a byte count for display: *value in the returned unit ("B",
// "KiB", "MiB", ...), keeping the sign.
void ScaleByteCount(int64_t bytes, float* value, const char** unit);

// 16-byte path digest (MD5 of the path as written).
struct Digest {
    uint8_t bytes[16];
};
// All zero for a null path.
Digest PathDigest(const char* path);

// A path copy together with its HashString value.
struct HashedPath {
    std::string path;
    uint32_t hash = 0;
    void Set(const char* text);
};

// Paul Hsieh's SuperFastHash, used for path lookup tables.
uint32_t HashBytes(const void* data, size_t length);
uint32_t HashString(const char* text);   // 0 for null

// Wall clock in nanoseconds.
uint64_t CurrentTimeNs();
// Sleeps until plat::GetSystemTimeUsec() reaches `deadlineUsec`.
void SleepUntil(uint64_t deadlineUsec);

// Every FIOS object carries a validity stamp so use-after-destroy is
// reported instead of crashing.
class Object {
public:
    Object();
    ~Object();
    bool IsValid() const { return m_stamp == kLive; }
    // Null-safe check that `object` still carries the live "FIOS" tag (only
    // the first four bytes are compared; the destructor asserts it).
    static bool IsValidObject(const Object* object);

private:
    static constexpr uint64_t kLive = 0x46494F536F626A20ull;   // "FIOSobj "
    static constexpr uint64_t kDead = 0x66696F5300000000ull;   // "fioS"
    uint64_t m_stamp;
};

class Mutex : public Object {
public:
    // Null-safe validity check (the console asserts it in every method).
    static bool IsValidObject(const Mutex* object);
    explicit Mutex(const char* name);
    ~Mutex();
    void Lock();
    void Unlock();
    bool TryLock();
    const std::string& Name() const { return m_name; }
    std::recursive_mutex& Native() { return m_mutex; }

private:
    std::string m_name;
    std::recursive_mutex m_mutex;
};

class Cond : public Object {
public:
    // Null-safe validity check (the console asserts it in every method).
    static bool IsValidObject(const Cond* object);
    Cond(Mutex& mutex, const char* name);
    ~Cond();
    // Waits (with `mutex` held) for a signal; timeoutUsec 0 = forever.
    // Returns false on timeout.
    bool Wait(uint64_t timeoutUsec = 0);
    void Signal();
    void Broadcast();

private:
    Mutex& m_mutex;
    std::string m_name;
    std::condition_variable_any m_cond;
};

class RWLock : public Object {
public:
    // Null-safe validity check (the console asserts it in every method).
    static bool IsValidObject(const RWLock* object);
    explicit RWLock(const char* name);
    ~RWLock();
    void ReadLock();
    void ReadUnlock();
    void WriteLock();
    void WriteUnlock();

private:
    std::string m_name;
    std::shared_mutex m_lock;
};

class Thread : public Object {
public:
    // Null-safe validity check (the console asserts it in every method).
    static bool IsValidObject(const Thread* object);
    // The name gets the instance number appended ("%s %d").
    Thread(const char* name, int index);
    ~Thread();
    bool Create(std::function<void()> entry);
    void Join();
    bool IsRunning() const { return m_thread.joinable(); }
    const std::string& Name() const { return m_name; }

private:
    std::string m_name;
    std::thread m_thread;
};

} // namespace ape::fios::platform
