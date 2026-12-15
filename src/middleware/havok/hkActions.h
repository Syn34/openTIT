// hkpAction and its one- and two-body forms (the world steps them every frame and keeps
// the bodies they act on alive), plus hkpProjectileGun's reload handling.
#pragma once
#include <vector>

#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkString.h"

namespace hk {

class Action : public ReferencedObject {
public:
    Action() = default;
    Action(const Action&) = delete;
    Action& operator=(const Action&) = delete;
    ~Action() override = default;
    // Deleting destructor: destroys and returns the object's bytes to the heap.
    static void destroyAndFree(Action* action);

    // The bodies the action works on (appended to `entitiesOut`).
    virtual void getEntities(std::vector<ReferencedObject*>& entitiesOut) = 0;

    void* m_userData = nullptr;   // +0x08
    void* m_world = nullptr;      // +0x0C
    void* m_island = nullptr;     // +0x10
    StringPtr m_name;             // +0x14

protected:
    // Runs the destructor and returns the object's bytes to the heap allocator.
    template <class T>
    static void freeAction(T* action);
};

// hkpUnaryAction: acts on one body, holding a reference on it.
class UnaryAction : public Action {
public:
    ~UnaryAction() override;
    static void destroyAndFree(UnaryAction* action);
    void getEntities(std::vector<ReferencedObject*>& entitiesOut) override;

    ReferencedObject* m_entity = nullptr;   // +0x18
};

// hkpBinaryAction: acts between two bodies, holding a reference on each.
class BinaryAction : public Action {
public:
    ~BinaryAction() override;
    static void destroyAndFree(BinaryAction* action);
    void getEntities(std::vector<ReferencedObject*>& entitiesOut) override;

    ReferencedObject* m_entityA = nullptr;   // +0x18
    ReferencedObject* m_entityB = nullptr;   // +0x1C
};

// The binary actions of the dynamics utilities; their destructors only run the base
// one. NOTE: the three are told apart by link order (hkpAngularDashpotAction,
// hkpDashpotAction, hkpSpringAction source files), not by a recorded name.
class AngularDashpotAction : public BinaryAction {
public:
    ~AngularDashpotAction() override;
    static void destroyAndFree(AngularDashpotAction* action);
};
class DashpotAction : public BinaryAction {
public:
    ~DashpotAction() override;
    static void destroyAndFree(DashpotAction* action);
};
class SpringAction : public BinaryAction {
public:
    ~SpringAction() override;
    static void destroyAndFree(SpringAction* action);
};

// Unary actions of the dynamics utilities whose destructors only run the base one.
class ReorientAction : public UnaryAction {
public:
    ~ReorientAction() override;
    static void destroyAndFree(ReorientAction* action);
};
class MotorAction : public UnaryAction {
public:
    ~MotorAction() override;
    static void destroyAndFree(MotorAction* action);
};

// hkpProjectileGun: a gun that has to reload between shots.
class ProjectileGun {
public:
    virtual ~ProjectileGun() = default;
    // Fires unless the gun is still reloading; a shot starts the reload.
    virtual void fireGun(void* world, const Transform& viewTransform);
    // Counts the reload down, then lets the gun update its projectiles.
    virtual void stepGun(float timeStep, void* world, const void* characterBody, const Transform& viewTransform,
                         bool fire, bool fireRmb);

protected:
    virtual void onGunFired(void* world, const Transform& viewTransform) = 0;
    virtual void onUpdate(float timeStep, void* world, const void* characterBody, const Transform& viewTransform,
                          bool fire, bool fireRmb) = 0;

    float m_reloadTime = 0.0f;   // +0x24
    float m_reload = 0.0f;       // +0x28: time left until the next shot
};

} // namespace hk
