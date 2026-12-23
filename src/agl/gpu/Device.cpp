// openTIT - GPU device interface (backend boundary of the Agl graphics layer).
#include "agl/gpu/Device.h"

#include "agl/gpu/NullDevice.h"
#include "agl/gpu/gl/GlDevice.h"

#include <atomic>
#include <memory>

namespace agl::gpu {

namespace {

std::unique_ptr<Device> g_device;
size_t g_commandBudget = 0;

} // namespace

Device* GetDevice()
{
    return g_device.get();
}

// @func 0x005E0530 cellGcmInit
bool InitDevice(size_t commandBudget)
{
    g_device = gl::CreateGlDevice();
    if (!g_device)
        g_device = std::make_unique<NullDevice>();   // headless
    g_commandBudget = commandBudget;
    return g_device != nullptr;
}

void ShutdownDevice()
{
    g_device.reset();
}

void PrepareProgram(const char* vertex, const char* fragment)
{
    if (g_device && vertex && fragment)
        g_device->PrepareProgram(vertex, fragment);
}

// @func 0x005E17BC cellGcmFlush
void Flush(CommandList& list)
{
    if (g_device)
        g_device->Execute(list);
    list.Reset(g_commandBudget);
}

namespace {
std::atomic<uint32_t> g_memoryGeneration{ 1 };
}

void NoteMemoryChange()
{
    g_memoryGeneration.fetch_add(1, std::memory_order_relaxed);
}

uint32_t MemoryGeneration()
{
    return g_memoryGeneration.load(std::memory_order_relaxed);
}

// @func 0x005E3B84 cellGcmFinish
void Finish(CommandList& list, uint32_t reference)
{
    list.SetReference(reference);
    Flush(list);
    if (!g_device)
        return;
    // The console spun on the control register until the GPU reported the
    // reference value.
    while (g_device->GetReference() != reference)
        g_device->WaitIdle();
}

} // namespace agl::gpu
