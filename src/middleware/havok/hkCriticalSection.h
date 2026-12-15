// hkCriticalSection: a recursive lock (the owning thread may enter again), and the
// hkpWorld helpers that take the world's constraint-modification section around
// changes to constraints and islands made from several threads.
#pragma once
#include <atomic>
#include <mutex>
#include <thread>

namespace hk {

class CriticalSection {
public:
    void enter();
    void leave();
    int recursionCount() const { return m_recursion; }

private:
    std::atomic<std::thread::id> m_owner{};
    int m_recursion = 0;
    std::mutex m_mutex;
};

// The part of hkpWorld these helpers use.
struct WorldConstraintSection {
    CriticalSection* m_modifyConstraintCriticalSection = nullptr;   // +0xB4 (multithreaded worlds only)

    // Enters the section when the world has one. NOTE: the console inlines this pair in
    // two places; the names are best guesses.
    void lockForConstraintUpdate();
    void unlockForConstraintUpdate();
};

} // namespace hk
