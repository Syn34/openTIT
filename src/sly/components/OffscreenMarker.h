// openTIT - <OffscreenMarker> component (type 0x1E, vtable 0x00B1CF28, 0x50
// bytes): two HUD markers following the owner, one used while it is on
// screen and one while it is off screen, each optionally recoloured.
#pragma once

#include "sly/components/ComponentHooks.h"
#include "sly/components/Components.h"

namespace sly {
namespace components {

class OffscreenMarkerComponent : public EntityComponent {
public:
    explicit OffscreenMarkerComponent(const OffscreenMarkerComponentDesc* desc);
    ~OffscreenMarkerComponent() override;
    // Slot 7: projects the target into the HUD_3D view and places the
    // on-screen marker over it, or the off-screen marker on the edge of the
    // HUD frame pointing towards it (0x002BB3F0).
    void PostUpdate(float dt) override;
    // Enables the markers; disabling hides them (slot 11).
    void SetOption(bool enabled) override;

    uint32_t onscreenTemplate = 0;     // 0x18
    uint32_t offscreenTemplate = 0;    // 0x1C
    float rangeSq = -1.0f;             // 0x20
    void* onscreenMarker = nullptr;    // 0x24 HUD element
    void* offscreenMarker = nullptr;   // 0x28
    entity::Entity* target = nullptr;  // 0x2C referenced
    entity::Entity* target2 = nullptr; // 0x30 referenced (same entity)
    // Flag word 0x34: bit 31 enabled, 29/28 colour overrides, 27 the
    // description's flag28 (makes the destructor hide at once).
    bool startEnabled = true;
    bool overrideOnscreen = false;
    bool overrideOffscreen = false;
    bool hideImmediately = false;
    ape::xml::Color8 onscreenColor{};  // 0x35
    ape::xml::Color8 offscreenColor{}; // 0x39
    MarkerColorOverride onscreenOverride;   // 0x40
    MarkerColorOverride offscreenOverride;  // 0x48
    // Flag word 0x34 bit 30: keeps the off-screen marker away; a physical
    // entity sets it while its proximity fuse runs (cleared by the
    // constructor).
    bool offscreenSuppressed = false;

private:
    void HideMarker(void* marker);
    // Shows the on-screen marker while the target is on screen (hides it
    // otherwise) and moves it to `hudPosition` while it is visible
    // (0x002BB168).
    void UpdateOnscreenMarker(const ape::Vec3& hudPosition);
    // Shows the off-screen marker while the target is off screen and within
    // range of target2 (hides it otherwise); places it on the edge of the
    // HUD frame in the direction of `hudPosition`, turned to point at it.
    // `facing` (the cosine of the direction to the target out of the screen
    // plane) flattens the vertical placement towards the frame's middle
    // (0x002BAC40).
    void UpdateOffscreenMarker(float facing, const ape::Vec3& hudPosition);
};

} // namespace components
} // namespace sly
