// openTIT - The NavPower world binding: brings the navigation system up and
// down for the AI manager (the NavPower part of the AI manager constructor
// 0x000186CC and of the AI systems teardown 0x00018B30).
#include "sly/levels/nav/NavGraph.h"

#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSpace.h"

namespace sly {
namespace levels {

namespace {
// Only StartWorld/StopWorld talk to NavPower; the other services keep the
// inert defaults until the queries are bound.
class NavPowerWorld final : public NavPowerInterface {
public:
    void StartWorld(void* arena, size_t arenaSize) override
    {
        (void)arena;
        (void)arenaSize;
        // The planner, navigator and mover modules go into the system's
        // component slots, then the system starts every component.
        navpower::api::RegisterPlannerModule();
        navpower::api::RegisterNavigatorModule();
        navpower::api::RegisterMoverModule();
        // NOTE: the console first creates the system in the arena
        // (0x0067B670) and sets its options (0x0067D190); until the port's
        // NavPower creates its system object, starting has nothing to run on.
        if (navpower::small::g_navSystem) {
            navpower::SystemStart();
            running = true;
        }
    }

    void StopWorld() override
    {
        if (running)
            navpower::r23::SystemStop();
        running = false;
    }

private:
    bool running = false;
};

NavPowerWorld g_navPowerWorld;
} // namespace

void InstallNavPowerWorld()
{
    SetNavPower(&g_navPowerWorld);
}

} // namespace levels
} // namespace sly
