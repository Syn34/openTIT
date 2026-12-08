// openTIT - The level light's snapshot and its animation (0x0042A480-
// 0x0042AD94): the light settings are kept at level start and put back when
// a script asks for the defaults or the level ends; while the player's
// character is in state 7 the sun turns about an axis perpendicular to the
// character's facing and its intensity fades to the level's value.
//
// The level parameters give the animation: the angle the sun turns to
// (+0x15AC, degrees) and its turn rate (+0x15B0, degrees per second); the
// intensity fade is enabled by +0x15B4 with its target in +0x15B8. The
// intensity always moves by 0.1 per second.
#include "sly/game/GameShellHooks.h"
#include "sly/game/LevelParams.h"
#include "sly/game/SlyGame.h"
#include "sly/game/SunAnimation.h"

#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeObj.h"
#include "sly/entity/Entity.h"
#include "sly/levels/LevelServices.h"

#include <cmath>

namespace sly {

namespace {

// Character state that drives the animation. NOTE: which state 7 is (on
// the character's layer 0) is not known.
constexpr int kSunState = 7;
constexpr float kEpsilon = 1e-5f;
constexpr float kIntensityRate = 0.1f;
constexpr float kDegToRad = 0.017453292f;

// Module state (0x010AA620..0x010AA680).
struct SunAnimation {
    ape::Vec3 direction{};       // 0x010AA620 the light's direction at level start
    float field_40 = 0.0f;       // 0x010AA630 light +0x40
    float intensity = 0.0f;      // 0x010AA634 light +0x44
    float range = 0.0f;          // 0x010AA638 light slot 7
    float field_58 = 0.0f;       // 0x010AA63C light +0x58
    float turnAngle = 0.0f;      // 0x010AA640 level params +0x15AC
    float turnRate = 0.0f;       // 0x010AA644 level params +0x15B0
    bool fadeEnabled = false;    // 0x010AA648 level params +0x15B4
    float fadeIntensity = 0.0f;  // 0x010AA64C level params +0x15B8
    ape::Vec3 facing{};          // 0x010AA650 the character's forward axis
    ape::Vec3 axis{};            // 0x010AA660 the sun turns about it
    float angle = 0.0f;          // 0x010AA670
    float targetAngle = 0.0f;    // 0x010AA674
    float currentIntensity = 0.0f; // 0x010AA678
    float targetIntensity = 0.0f;  // 0x010AA67C
    uint8_t lastState = 0xFF;    // 0x010AA680
};

SunAnimation g_sun;

const ape::Vec3 kZero = {0.0f, 0.0f, 0.0f, 0.0f};   // console global 0x01164B40

ape::Vec3 Normalized(const ape::Vec3& v)
{
    const float scale = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x * scale, v.y * scale, v.z * scale, 0.0f};
}

// Moves `value` towards `target` by `amount`; `sign` is the direction.
void Approach(float& value, float target, float amount, float sign)
{
    value += amount * sign;
    if (sign * value > sign * target)
        value = target;
}

} // namespace

// Keeps the level light's settings and resets the animation; a light still
// at the engine defaults (range 75, grey 0.5/0.5/0.5/1) gets the game's own
// (range 50, colour 0/0/0.05/0.5).
// @func 0x0042A480 SaveSunLight
void SaveSunLight()
{
    levels::SunLightSettings* light = levels::GetSunLightSettings();
    if (!light)
        return;
    if (std::fabs(levels::SunLightRange(*light) - 75.0f) < kEpsilon)
        levels::SunLightSetRange(*light, 50.0f);
    float* color = light->sunColor;
    if (std::fabs(color[0] - 0.5f) < 0.002f && std::fabs(color[1] - 0.5f) < 0.002f &&
        std::fabs(color[2] - 0.5f) < 0.002f && std::fabs(color[3] - 1.0f) < 0.002f) {
        color[0] = 0.0f;
        color[1] = 0.0f;
        color[3] = 0.5f;
        color[2] = 0.05f;
    }

    const LevelParams* params = g_game->levelParams;
    g_sun.direction = light->sunDirection;
    g_sun.field_40 = light->field_40;
    g_sun.intensity = light->intensity;
    g_sun.range = levels::SunLightRange(*light);
    g_sun.field_58 = light->field_58;
    g_sun.turnAngle = params ? params->float15AC : 0.0f;
    g_sun.turnRate = params ? params->float15B0 : 0.0f;
    g_sun.fadeEnabled = params ? params->bool15B4 : false;
    g_sun.fadeIntensity = params ? params->float15B8 : 0.0f;
    g_sun.facing = kZero;
    g_sun.axis = kZero;
    g_sun.angle = 0.0f;
    g_sun.targetAngle = 0.0f;
    g_sun.currentIntensity = g_sun.intensity;
    g_sun.targetIntensity = g_sun.intensity;
    g_sun.lastState = 0xFF;
    light->flags |= levels::SunLightSettings::kFlag_Dirty;
}

// Puts the kept settings back and the shadow set-up of the light's mode to
// its defaults.
// @func 0x0042A740 RestoreSunLight
void RestoreSunLight()
{
    levels::SunLightSettings* light = levels::GetSunLightSettings();
    if (!light)
        return;
    light->sunDirection.x = g_sun.direction.x;
    light->sunDirection.y = g_sun.direction.y;
    light->sunDirection.z = g_sun.direction.z;
    light->field_40 = g_sun.field_40;
    light->intensity = g_sun.intensity;
    levels::SunLightSetRange(*light, g_sun.range);
    light->field_58 = g_sun.field_58;
    light->flags |= levels::SunLightSettings::kFlag_Dirty;
    if (light->mode == 0) {
        light->value100 = 20.0f;
        light->value108 = 0.1f;
        light->value10C = 0.4f;
        light->cascades[0]->depthMin = -50.0f;
        light->cascades[0]->depthMax = 150.0f;
    } else if (light->mode == 1) {
        levels::SunLightCascade* nearCascade = light->cascades[0];
        levels::SunLightCascade* farCascade = light->cascades[1];
        nearCascade->splitStart = 0.0f;
        nearCascade->splitEnd = 0.25f;
        nearCascade->field_600 = 1.0f;
        farCascade->splitStart = 0.25f;
        farCascade->splitEnd = 1.0f;
        farCascade->field_600 = 1.0f;
        nearCascade->depthMin = -50.0f;
        nearCascade->depthMax = 150.0f;
        farCascade->depthMin = -50.0f;
        farCascade->depthMax = 150.0f;
    }
}

// Follows the first local player whose character has entity type 3: on
// entering or leaving state 7 the targets switch (turn angle / level fade
// intensity in the state, 0 / the kept intensity outside), then the
// intensity and the angle move towards them and the light's direction is
// the kept direction turned by the angle about the axis.
// @func 0x0042A8B0 UpdateSunAnimation
void UpdateSunAnimation(float dt)
{
    const bool turning = g_sun.turnAngle > 0.0f && g_sun.turnRate > 0.0f;
    const bool fading = g_sun.fadeEnabled;
    if (!turning && !fading)
        return;

    SlyGame& game = *g_game;
    entity::Entity* character = nullptr;
    for (uint32_t i = 0; i < game.localPlayerCount && !character; ++i) {
        entity::Entity* candidate = game.players[i].character;
        if (candidate && candidate->HasTypeBit(3))
            character = candidate;
    }
    if (!character)
        return;

    const ape::world::ApeObj* object = character->object;
    const int state = CharacterState(character, 0);
    const bool inState = state == kSunState;
    if (state != g_sun.lastState) {
        if (turning)
            g_sun.targetAngle = inState ? g_sun.turnAngle : 0.0f;
        if (fading)
            g_sun.targetIntensity = inState ? g_sun.fadeIntensity : g_sun.intensity;
    }

    levels::SunLightSettings* light = levels::GetSunLightSettings();
    bool applyIntensity = inState;
    if (std::fabs(g_sun.currentIntensity - g_sun.targetIntensity) >= kEpsilon) {
        // NOTE: the console picks the direction by comparing the target
        // intensity with the current angle, not the current intensity.
        const float sign = g_sun.targetIntensity < g_sun.angle ? -1.0f : 1.0f;
        Approach(g_sun.currentIntensity, g_sun.targetIntensity, dt * kIntensityRate, sign);
        applyIntensity = true;
    }
    if (applyIntensity && light)
        light->intensity = g_sun.currentIntensity;

    if (std::fabs(g_sun.angle - g_sun.targetAngle) >= kEpsilon) {
        const float sign = g_sun.targetAngle - g_sun.angle < 0.0f ? -1.0f : 1.0f;
        Approach(g_sun.angle, g_sun.targetAngle, g_sun.turnRate * dt, sign);
    } else if (!inState) {
        g_sun.lastState = uint8_t(state);
        return;
    }

    if (inState) {
        // The axis is perpendicular to the kept direction and the
        // character's forward axis.
        g_sun.facing = object->GetWorld().zAxis;
        const ape::Vec3& d = g_sun.direction;
        const ape::Vec3& f = g_sun.facing;
        g_sun.axis = Normalized({d.y * f.z - d.z * f.y, d.z * f.x - d.x * f.z, d.x * f.y - d.y * f.x, 0.0f});
    }

    const ape::Vec3 axis = Normalized(g_sun.axis);
    const float half = g_sun.angle * kDegToRad * 0.5f;
    const float s = std::sin(half);
    const ape::Quat rotation = {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
    ape::Matrix34 turn;
    ape::Matrix34FromQuat(turn, rotation, kZero);
    const ape::Vec3& d = g_sun.direction;
    const ape::Vec3 turned = {
        turn.xAxis.x * d.x + turn.yAxis.x * d.y + turn.zAxis.x * d.z + turn.translation.x,
        turn.xAxis.y * d.x + turn.yAxis.y * d.y + turn.zAxis.y * d.z + turn.translation.y,
        turn.xAxis.z * d.x + turn.yAxis.z * d.y + turn.zAxis.z * d.z + turn.translation.z, 0.0f};
    if (light) {
        const ape::Vec3 direction = Normalized(turned);
        light->sunDirection.x = direction.x;
        light->sunDirection.y = direction.y;
        light->sunDirection.z = direction.z;
    }
    g_sun.lastState = uint8_t(state);
}

} // namespace sly
