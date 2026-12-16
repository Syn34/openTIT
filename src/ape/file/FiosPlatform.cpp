// openTIT - FIOS support layer. See FiosPlatform.h.
#include <cassert>
#include "ape/file/FiosPlatform.h"

#include "ape/file/Md5.h"

#include "platform/Platform.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <system_error>

namespace ape::fios::platform {

namespace {
LogFunction g_logFunction = nullptr;
}

void SetLogFunction(LogFunction function) { g_logFunction = function; }

// @func 0x0060A594 fios::platform::VLog
void VLog(const char* format, va_list args)
{
    if (g_logFunction)
        g_logFunction(format, args);
    else
        std::vfprintf(stderr, format, args);
}

// @func 0x0060A60C fios::platform::Log
void Log(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    VLog(format, args);
    va_end(args);
}

// @func 0x005F6CDC fios::platform::StrLCopy
size_t StrLCopy(char* dst, const char* src, size_t capacity)
{
    if (capacity) {
        std::strncpy(dst, src, capacity - 1);
        dst[capacity - 1] = '\0';
    }
    return std::strlen(src);
}

// @func 0x005F6C20 fios::platform::StrLCat
size_t StrLCat(char* dst, const char* src, size_t capacity)
{
    const size_t used = std::strlen(dst);
    if (used + 1 < capacity) {
        std::strncpy(dst + used, src, capacity - used - 1);
        dst[capacity - 1] = '\0';
    }
    return used + std::strlen(src);
}

// @func 0x005F6F14 fios::platform::StrCaseCompare
int StrCaseCompare(const char* a, const char* b)
{
    auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? int(c) + 0x20 : int(c); };
    for (;; ++a, ++b) {
        const int ca = lower(*a);
        const int cb = lower(*b);
        if (ca != cb)
            return ca - cb;
        if (ca == 0)
            return 0;
    }
}

// @func 0x005FC834 fios::platform::PopCount
int PopCount(uint32_t value)
{
    int count = 0;
    for (; value; value &= value - 1)
        ++count;
    return count;
}

// @func 0x005FC68C fios::platform::CompareDigest
int CompareDigest(const void* a, const void* b) { return std::memcmp(a, b, 16); }

// @func 0x005F6B6C fios::platform::ScaleByteCount
void ScaleByteCount(int64_t bytes, float* value, const char** unit)
{
    static const char* const kUnits[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB", "EiB", "ZiB", "YiB"};
    float scaled = float(bytes);
    const bool negative = scaled < 0.0f;
    if (negative)
        scaled = -scaled;
    int index = 0;
    while (scaled >= 1024.0f && index < 8) {
        scaled *= 1.0f / 1024.0f;
        ++index;
    }
    *value = negative ? -scaled : scaled;
    *unit = kUnits[index];
}

// @func 0x005FC6B8 fios::platform::PathDigest
Digest PathDigest(const char* path)
{
    Digest digest{};
    if (path) {
        const file::Md5Digest md5 = file::Md5Path(path, false);
        std::memcpy(digest.bytes, md5.bytes, 16);
    }
    return digest;
}

// @func 0x005FC7C8 fios::platform::HashedPath::Set
void HashedPath::Set(const char* text)
{
    if (!text) {
        path.clear();
        hash = 0;
        return;
    }
    path = text;
    hash = HashString(text);
}

// @func 0x005F6A08 fios::platform::HashBytes
uint32_t HashBytes(const void* data, size_t length)
{
    const auto* p = static_cast<const uint8_t*>(data);
    if (!p || length == 0)
        return 0;
    auto get16 = [](const uint8_t* b) { return uint32_t(b[0]) | (uint32_t(b[1]) << 8); };

    uint32_t hash = uint32_t(length);
    for (size_t blocks = length / 4; blocks; --blocks, p += 4) {
        hash += get16(p);
        const uint32_t tmp = (get16(p + 2) << 11) ^ hash;
        hash = (hash << 16) ^ tmp;
        hash += hash >> 11;
    }
    switch (length & 3) {
    case 3:
        hash += get16(p);
        hash ^= hash << 16;
        hash ^= uint32_t(int32_t(int8_t(p[2]))) << 18;
        hash += hash >> 11;
        break;
    case 2:
        hash += get16(p);
        hash ^= hash << 11;
        hash += hash >> 17;
        break;
    case 1:
        hash += uint32_t(int32_t(int8_t(p[0])));
        hash ^= hash << 10;
        hash += hash >> 1;
        break;
    }
    hash ^= hash << 3;
    hash += hash >> 5;
    hash ^= hash << 4;
    hash += hash >> 17;
    hash ^= hash << 25;
    hash += hash >> 6;
    return hash;
}

// @func 0x005FC634 fios::platform::HashString
uint32_t HashString(const char* text)
{
    return text ? HashBytes(text, std::strlen(text)) : 0;
}

// @func 0x0060A32C fios::platform::CurrentTimeNs
uint64_t CurrentTimeNs()
{
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::system_clock::now().time_since_epoch()).count());
}

// @func 0x0060B60C fios::platform::SleepUntil
// NOTE: the console takes a time-base deadline and sleeps whole milliseconds
// (rounded up, at least 1 us).
void SleepUntil(uint64_t deadlineUsec)
{
    const uint64_t now = plat::GetSystemTimeUsec();
    if (now >= deadlineUsec)
        return;
    const uint64_t ms = (deadlineUsec - now + 999) / 1000;
    std::this_thread::sleep_for(std::chrono::milliseconds(ms ? ms : 1));
}

// ---------------------------------------------------------------------------

// @func 0x005E7D34 fios::platform::Object::Object
Object::Object() : m_stamp(kLive) {}

// @func 0x007B0390 fios::platform::Object::isValid
bool Object::IsValidObject(const Object* object)
{
    return object && uint32_t(object->m_stamp >> 32) == uint32_t(kLive >> 32);
}

// @func 0x005E7DE0 fios::platform::Object::~Object
Object::~Object()
{
    assert(IsValidObject(this));
    m_stamp = kDead;
}

// @func 0x007B0E00 fios::platform::Mutex::isValid
bool Mutex::IsValidObject(const Mutex* object) { return object && object->IsValid(); }

// @func 0x007B0DD8 fios::platform::Cond::isValid
bool Cond::IsValidObject(const Cond* object) { return object && object->IsValid(); }

// @func 0x007B0DB0 fios::platform::RWLock::isValid
bool RWLock::IsValidObject(const RWLock* object) { return object && object->IsValid(); }

// @func 0x007B0E28 fios::platform::Thread::isValid
bool Thread::IsValidObject(const Thread* object) { return object && object->IsValid(); }

// @func 0x0060ABE8 fios::platform::Mutex::Mutex
Mutex::Mutex(const char* name) : m_name(name ? name : "") {}

// @func 0x0060B10C fios::platform::Mutex::~Mutex
Mutex::~Mutex()
{
    if (!IsValid())
        Log("deleting invalid mutex '%s'\n", m_name.c_str());
}

// @func 0x0060B050 fios::platform::Mutex::Lock
void Mutex::Lock()
{
    if (!IsValid()) {
        Log("attempt to lock invalid mutex '%s'\n", m_name.c_str());
        return;
    }
    m_mutex.lock();
}

// @func 0x0060AF98 fios::platform::Mutex::Unlock
void Mutex::Unlock()
{
    if (!IsValid()) {
        Log("attempt to unlock invalid mutex '%s'\n", m_name.c_str());
        return;
    }
    m_mutex.unlock();
}

// @func 0x0060ACF0 fios::platform::Mutex::TryLock
// NOTE: identified by its sys_lwmutex_trylock import; no logging.
bool Mutex::TryLock() { return IsValid() && m_mutex.try_lock(); }

// @func 0x0060AAC4 fios::platform::Cond::Cond
Cond::Cond(Mutex& mutex, const char* name) : m_mutex(mutex), m_name(name ? name : "") {}

// @func 0x0060AA10 fios::platform::Cond::~Cond
Cond::~Cond() = default;

// @func 0x0060B2B0 fios::platform::Cond::Wait
bool Cond::Wait(uint64_t timeoutUsec)
{
    if (!IsValid()) {
        Log("wait for invalid cond '%s'\n", m_name.c_str());
        return false;
    }
    std::recursive_mutex& native = m_mutex.Native();
    if (timeoutUsec == 0) {
        m_cond.wait(native);
        return true;
    }
    return m_cond.wait_for(native, std::chrono::microseconds(timeoutUsec)) == std::cv_status::no_timeout;
}

// @func 0x0060AEE8 fios::platform::Cond::Signal
void Cond::Signal()
{
    if (!IsValid()) {
        Log("signal of invalid cond '%s'\n", m_name.c_str());
        return;
    }
    m_cond.notify_one();
}

// @func 0x0060AE38 fios::platform::Cond::Broadcast
void Cond::Broadcast()
{
    if (!IsValid()) {
        Log("broadcast of invalid cond '%s'\n", m_name.c_str());
        return;
    }
    m_cond.notify_all();
}

// @func 0x0060B1BC fios::platform::RWLock::RWLock
RWLock::RWLock(const char* name) : m_name(name ? name : "") {}

// @func 0x0060B40C fios::platform::RWLock::~RWLock
RWLock::~RWLock()
{
    if (!IsValid())
        Log("deleting invalid rwlock '%s'\n", m_name.c_str());
}

// @func 0x0060A85C fios::platform::RWLock::ReadLock
void RWLock::ReadLock()
{
    if (!IsValid()) { Log("read-locking invalid rwlock '%s'\n", m_name.c_str()); return; }
    m_lock.lock_shared();
}

// @func 0x0060A7B0 fios::platform::RWLock::ReadUnlock
void RWLock::ReadUnlock()
{
    if (!IsValid()) { Log("read-unlocking invalid rwlock '%s'\n", m_name.c_str()); return; }
    m_lock.unlock_shared();
}

// @func 0x0060A700 fios::platform::RWLock::WriteLock
void RWLock::WriteLock()
{
    if (!IsValid()) { Log("write-locking invalid rwlock '%s'\n", m_name.c_str()); return; }
    m_lock.lock();
}

// @func 0x0060A654 fios::platform::RWLock::WriteUnlock
void RWLock::WriteUnlock()
{
    if (!IsValid()) { Log("write-unlocking invalid rwlock '%s'\n", m_name.c_str()); return; }
    m_lock.unlock();
}

// @func 0x0060B4B0 fios::platform::Thread::Thread
Thread::Thread(const char* name, int index)
{
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%s %d", name ? name : "fios", index);
    m_name = buffer;
}

// @func 0x0060A9A8 fios::platform::Thread::~Thread
Thread::~Thread()
{
    if (m_thread.joinable()) {
        Log("WARNING! FIOS thread %s is still running as object is destroyed.\n", m_name.c_str());
        m_thread.detach();
    }
}

// @func 0x0060AD40 fios::platform::Thread::Create
bool Thread::Create(std::function<void()> entry)
{
    if (m_thread.joinable())
        return false;
    try {
        m_thread = std::thread(std::move(entry));
    } catch (const std::system_error& e) {
        Log("sys_ppu_thread_create failed for thread '%s': %d (%s)\n", m_name.c_str(), e.code().value(), e.what());
        return false;
    }
    return true;
}

// @func 0x0060A90C fios::platform::Thread::Join
void Thread::Join()
{
    if (m_thread.joinable())
        m_thread.join();
}

} // namespace ape::fios::platform
