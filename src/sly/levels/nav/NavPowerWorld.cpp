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
        // The system is created in the AI arena first (unit scale 1, up axis Y, no
        // category tracking: the values the AI manager constructor 0x000186CC passes);
        // then the planner, navigator and mover modules go into the system's component
        // slots, and the system starts every component.
        if (!navpower::small::g_navSystem) {
            const navpower::r23::AxisContext context{1.0f, 1, 0};
            navpower::CreateSystem(arena, static_cast<uint32_t>(arenaSize), context, nullptr);
        }
        navpower::api::RegisterPlannerModule();
        navpower::api::RegisterNavigatorModule();
        navpower::api::RegisterMoverModule();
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
