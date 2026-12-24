// openTIT - <tracker> component (type 0x26, vtable 0x00B1D100, 0x38 bytes):
// runs a script that follows how far and in which direction the player is,
// switching its states with the player's gadget mode.
#pragma once

#include "sly/components/Components.h"

namespace ape { class ApeAnimScriptInstance; class ApeAnimScriptVar; }

namespace sly {
namespace components {

class TrackerComponent : public EntityComponent {
public:
    explicit TrackerComponent(const TrackerComponentDesc* desc);
    ~TrackerComponent() override;
    // Slot 6: follows the player's gadget mode (script states) and feeds the
    // script's value: the player's distance between minRange and maxRange
    // without a gadget, the camera's angle off the owner between minAngle
    // and maxAngle with one (1 when the binocucom has the owner in view), 0
    // in the camera modes.
    void Update(float dt) override;
    void SetOption(bool enabled) override;

    // Gadget mode classes the script states are chosen by.
    enum Mode : int32_t { kMode_None = 0, kMode_Gadget = 1, kMode_Binocucom = 2 };

    entity::Entity* player = nullptr;            // 0x18 NOTE: set by Update
    ape::ApeAnimScriptInstance* script = nullptr; // 0x1C
    ape::ApeAnimScriptVar* valueVar = nullptr;   // 0x20 float variable "TrackerValue"
    float minRange = 0.0f;                       // 0x24
    float maxRange = 1.0f;                       // 0x28
    float minAngle = 0.0f;                       // 0x2C radians
    float maxAngle = 0.0f;                       // 0x30 radians
    int32_t mode = kMode_None;                   // 0x34
};

} // namespace components
} // namespace sly
