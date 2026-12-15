// hkDebugDisplay (see hkDebugDisplay.h).
#include "middleware/havok/hkDebugDisplay.h"

namespace hk {

// @func 0x0085EED0 hkDebugDisplay::create (hkSingleton factory)
DebugDisplay* DebugDisplay::create()
{
    return new DebugDisplay();
}

// The lock goes first, then the handler list (the handlers are not owned).
// @func 0x0085EC78 hkDebugDisplay::~hkDebugDisplay
DebugDisplay::~DebugDisplay() = default;

// @func 0x0085ED78 hkDebugDisplay::~hkDebugDisplay (deleting)
void DebugDisplay::destroyAndFree(DebugDisplay* display)
{
    delete display;
}

} // namespace hk
