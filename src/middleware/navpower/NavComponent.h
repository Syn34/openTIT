// Interface of a NavPower system component (the planner, navigator and mover modules ...).
#pragma once

#include <cstdint>

namespace navpower::r23 {

// Up to eight components run together in a ComponentSet (slots filled by SetSlotIfFree).
struct Component {
    virtual void Slot0() {}           // complete destructor in the original
    virtual void Destroy() = 0;       // deleting destructor
    virtual void Start() = 0;         // system start
    virtual void Slot3() {}
    virtual void Stop() = 0;          // system stop
    virtual void Notify(void* arg) = 0;  // a new space (arg) was created
    virtual void Update() = 0;
};

struct ComponentSet {
    // @func 0x0066A978 ComponentSet::ComponentSet
    ComponentSet() = default;
    Component* slots_0[8] = {};
    int32_t state_20 = 0;
    void DestroyAll();         // destroys every component and clears the slots
    void Broadcast(void* arg); // Notify(arg) on every component
    bool Start();              // from "never started" or "stopped"; false otherwise
    void Stop();               // when running; components stop in reverse order
    void Update();             // when running
};
struct MoverRegistry;

}  // namespace navpower::r23
