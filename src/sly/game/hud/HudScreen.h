// openTIT - Screen HUD element (definition type bit 2; vtable 0x00B1F720,
// 0xE0 bytes): intro -> idle -> outro clips on its scene object, six named
// sub-objects that the definition can hide, and an optional lock that keeps
// it on screen through resets.
#pragma once

#include "ape/core/ApeString.h"
#include "sly/game/hud/HudManager.h"

namespace sly {
namespace hud {

class HudScreen : public HudObject {
public:
    // Names of the six sub-objects (hashes; NOTE: names unknown).
    static constexpr uint32_t kSubObjects[6] = {ape::NameHash("STATIC_DWHintHandle"), ape::NameHash("STATIC_DWBottleHandle"), ape::NameHash("STATIC_DWTreasureHandle"),
                                                ape::NameHash("STATIC_DWSafeHandle"), ape::NameHash("STATIC_DWMaskHandle"), ape::NameHash("STATIC_DWTrophyHandle")};

    // 0x0035A5B0.
    explicit HudScreen(HudObjectDef* def);
    // 0x0036C400 / 0x0036C574.
    ~HudScreen() override;
    // Slot 2 (0x0036C5BC).
    void Update(float dt) override;
    // Slot 3 (0x0036C818): nothing while locked.
    void Refresh() override;
    // Slot 5 (0x0036CA0C).
    void SetActive(bool active) override;
    // Slot 6 (0x0036CA70): nothing.
    void SetEnabled(bool enabled, bool flag) override;

    // 0x0036CA78: plays the intro (unless already in or idle).
    void Open();
    // 0x0036CB58: plays the outro (unless already leaving).
    void Close();
    // 0x0036CC28: shows the screen idle at once.
    void ShowIdle();
    // 0x0036CDA8: empties the labels of the definition's fields.
    void ClearLabels();
    // 0x0036CCA0: text of the label of the field whose key (field +0x1C) is `key`.
    void SetLabelText(const char* text, uint32_t key);
    // 0x0036C898: hides the sub-objects when the definition says so
    // (definition byte +0x9C).
    void HideSubObjects();
    // 0x0036CEA0: queues the visible screen (after hiding its sub-objects)
    // and draws the field frames at their scene objects (world callback
    // 0x0036D0EC).
    void Draw();
    static void DrawCallback(void* unused, void* context);

    uint32_t field_A4 = 0;            // +0xA4
    uint32_t introAnim = 0;           // +0xA8
    uint32_t updateAnim = 0;          // +0xAC never set here
    uint32_t idleAnim = 0;            // +0xB0
    uint32_t outroAnim = 0;           // +0xB4
    HudTextField* fields = nullptr;   // +0xB8 copies of the definition's fields
    ape::world::ApeObj* subObjects[6] = {};   // +0xBC
    bool locked = false;              // +0xD4
};

} // namespace hud
} // namespace sly
