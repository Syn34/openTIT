// Thread-local state of the Havok runtime. On the PS3 the per-thread block (the
// thread's hkMemoryRouter pointer, the hkMultiThreadCheck owner id, the monitor
// stream) is addressed from the thread pointer register; on PC it is an ordinary
// thread_local block.
#include <cstdint>

namespace hk {

namespace {
struct ThreadLocalBlock {
    void* memoryRouter = nullptr;
    std::uint32_t threadId = 0;
    void* monitorStream = nullptr;
};
thread_local ThreadLocalBlock t_block;
} // namespace

// @func 0x007EE084 hkThreadLocalData::getBase (reads the thread pointer)
void* threadLocalBase()
{
    return &t_block;
}

} // namespace hk
