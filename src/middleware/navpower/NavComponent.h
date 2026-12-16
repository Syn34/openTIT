// Interface of a NavPower system component (the planner, navigator and mover modules ...).
#pragma once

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

}  // namespace navpower::r23
