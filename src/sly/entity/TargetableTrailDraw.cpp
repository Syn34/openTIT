// openTIT - drawing of SystemCrackerShip (the System Cracker figure): the hit fade,
// the glowing tail and the electric paths it draws (0x00180150, 0x00180E50,
// 0x00181DDC, 0x0018D200).
#include "ape/sys/ApeFrameClock.h"
#include "sly/entity/PropEntities.h"

#include "agl/AglDrawList.h"
#include "agl/AglResources.h"
#include "agl/gpu/GpuTypes.h"
#include "ape/math/ApeMath.h"
#include "ape/spline/ApeSpline.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "sly/game/GameMath.h"
#include "sly/game/SlyGame.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace sly {
namespace entity {

namespace {

using Color = std::array<uint8_t, 4>;

// The current frame's draw list (null between frames).
agl::AglDrawList* FrameDrawList()
{
    if (!g_game || !g_game->frameRing || !g_game->frameRing->current)
        return nullptr;
    return g_game->frameRing->current;
}

// @func 0x0074E294 CopyColor
void CopyColor(uint8_t* dst, const Color& color)
{
    std::copy(color.begin(), color.end(), dst);
}

// Colour of the vertex under the write cursor (bytes +0xC).
// @func 0x0074E2B8 SetVertexColor
void SetVertexColor(agl::AglDrawVertex* const& cursor, const Color& color)
{
    CopyColor(cursor->color, color);
}

void PutVertex(agl::AglDrawVertex*& out, const ape::Vec3& p, const Color& color, float u, float v)
{
    out->position[0] = p.x;
    out->position[1] = p.y;
    out->position[2] = p.z;
    SetVertexColor(out, color);
    out->uv[0] = u;
    out->uv[1] = v;
    ++out;
}

ape::Vec3 Offset(const ape::Vec3& p, const ape::Vec3& dir, float amount)
{
    return {p.x + dir.x * amount, p.y + dir.y * amount, p.z + dir.z * amount, 0.0f};
}

Color RandomColor(uint8_t alpha)
{
    const uint8_t r = uint8_t(ape::RandomInt(ape::g_gameRandom, 0, 255));
    const uint8_t g = uint8_t(ape::RandomInt(ape::g_gameRandom, 0, 255));
    const uint8_t b = uint8_t(ape::RandomInt(ape::g_gameRandom, 0, 255));
    return {r, g, b, alpha};
}

constexpr float kPi = 3.1415f;

} // namespace

// @func 0x00180150 SystemCrackerShip::DrawPathRibbon
// @func 0x00180E50 SystemCrackerShip::DrawPathRibbon (flared)
// A band along the points, two triangles above and two below a centre line
// per segment. The centre line wobbles sideways (in the ground plane) by a
// sine of the point index, a random walk and the shared clock, its
// amplitude growing along the path (0.3 of the way at the end; a closed loop
// uses full width); the band reaches 0.55 to either side of it. Edges are
// v = 1 / v = 0, the centre v = 0.5, u the fraction along the path (0.5 for
// a loop). The flared variant doubles the wobble and widens the band over
// the five points next to each flashing end.
// NOTE: the flared variant's end sway is reproduced from its structure; its
// exact constants (5 points, squared falloff, sway by the trail's elapsed
// time) are read, the sway frequency is approximated.
void SystemCrackerShip::DrawPathRibbon(const Trail& trail, const ape::ApeTArray<ape::Vec3>& points, bool flashStart,
                                 bool flashEnd, bool flared)
{
    // PC: as much as the console's 60 frames a second add up to, however short the frames are.
    s_trailClock += (ape::RandomSigned(ape::g_gameRandom) * (1.0f / 60.0f) + (1.0f / 30.0f)) * ape::FrameShare();

    const Color white = {0xFF, 0xFF, 0xFF, 0xFF};
    const Color startFlash = RandomColor(0xC0);
    const Color endFlash = RandomColor(0xC0);

    const uint32_t count = points.Count();
    agl::AglDrawList* list = FrameDrawList();
    const uint32_t material = uint32_t(trail.pulseFrame) & 3u;
    if (!list || count < 2)
        return;
    list->SetMaterial(s_sharedObjects[material], 0);
    list->SetWorldMatrix(ape::world::kWorldIdentity, 0);
    agl::AglDrawPrimitive primitive;
    list->AllocPrimitive(&primitive, uint8_t(agl::gpu::PrimitiveType::Triangles), (count - 1) * 12, 0);
    agl::AglDrawVertex* out = primitive.vertices;

    const bool loop = trail.state == Trail::kTrail_Holding;
    const float wobbleScale = flared ? 2.0f : 1.0f;
    const float halfWidth = 0.55f;
    float walk = 0.0f;
    // The near end of each segment continues the far end of the previous one.
    ape::Vec3 prevOuter{}, prevCentre{}, prevInner{};

    for (uint32_t i = 0; i + 1 < count; ++i) {
        uint32_t next = i + 1;
        if (loop && next == count - 1)
            next = 0;
        float u0 = float(i) / float(count);
        float u1 = float(i + 1) / float(count);
        float amp0 = float(i) / float(count) * 0.3f;
        float amp1 = float(next) / float(count) * 0.3f;
        if (loop) {
            u0 = u1 = 0.5f;
            amp0 = amp1 = 1.0f;
        }

        Color edge = white, centre = white;
        if (flashStart && i < 5)
            edge = centre = startFlash;
        if (flashEnd && i + 6 >= count)
            edge = centre = endFlash;

        float step = ape::RandomSigned(ape::g_gameRandom);
        if (loop)
            step *= 4.0f;
        walk += step;
        const float phase = walk * 0.2f + s_trailClock * kPi * 2.0f * 2.0f;
        float wave0 = amp0 * 0.7f * wobbleScale * ape::FastSin(float(i) / 3.0f + phase);
        float wave1 = amp1 * 0.7f * wobbleScale * ape::FastSin(float(next) / 3.0f + phase);
        float width0 = halfWidth, width1 = halfWidth;
        if (flared) {
            const auto flare = [&](uint32_t k) {
                float f = 0.0f;
                if (flashStart && k < 5)
                    f = float(5 - k) / 5.0f;
                if (flashEnd && k + 5 >= count)
                    f = std::max(f, float(k + 5 - count + 1) / 5.0f);
                return f * f;
            };
            const float f0 = flare(i), f1 = flare(next);
            width0 += f0 * 0.5f;
            width1 += f1 * 0.5f;
            wave0 += f0 * ape::FastSin((trail.elapsed + f0) * kPi * 2.0f) * 2.0f;
            wave1 += f1 * ape::FastSin((trail.elapsed + f1) * kPi * 2.0f) * 2.0f;
        }

        const ape::Vec3& a = points[i];
        const ape::Vec3& b = points[next];
        ape::Vec3 side = {-(b.z - a.z), 0.0f, b.x - a.x, 0.0f};
        ape::Vec3Normalize(side);

        const ape::Vec3 outer0 = i ? prevOuter : Offset(a, side, wave0 + width0);
        const ape::Vec3 centre0 = i ? prevCentre : Offset(a, side, wave0);
        const ape::Vec3 inner0 = i ? prevInner : Offset(a, side, wave0 - width0);
        const ape::Vec3 outer1 = Offset(b, side, wave1 + width1);
        const ape::Vec3 centre1 = Offset(b, side, wave1);
        const ape::Vec3 inner1 = Offset(b, side, wave1 - width1);

        PutVertex(out, outer0, edge, u0, 1.0f);
        PutVertex(out, outer1, edge, u1, 1.0f);
        PutVertex(out, centre1, centre, u1, 0.5f);
        PutVertex(out, outer0, edge, u0, 1.0f);
        PutVertex(out, centre1, centre, u1, 0.5f);
        PutVertex(out, centre0, centre, u0, 0.5f);

        PutVertex(out, inner0, edge, u0, 0.0f);
        PutVertex(out, inner1, edge, u1, 0.0f);
        PutVertex(out, centre1, centre, u1, 0.5f);
        PutVertex(out, inner0, edge, u0, 0.0f);
        PutVertex(out, centre1, centre, u1, 0.5f);
        PutVertex(out, centre0, centre, u0, 0.5f);

        prevOuter = outer1;
        prevCentre = centre1;
        prevInner = inner1;
    }
    list->EndPrimitive();
}

// @func 0x00181DDC SystemCrackerShip::Trail::Draw
void SystemCrackerShip::Trail::Draw() const
{
    switch (state) {
    case 0:
        DrawPathRibbon(*this, points, false, false, false);
        return;
    case kTrail_Holding:
        if (blink) {
            const uint8_t fill[4] = {0x66, 0x66, 0xFF, 0x80};
            DrawTrianglesXZ(field_14, fill, s_sharedObjects[4]);
        }
        DrawPathRibbon(*this, points, false, false, false);
        return;
    case kTrail_Growing:
    case kTrail_Stepping:
    case kTrail_Stepping4:
        break;
    default:
        return;
    }

    // Split at the step: the points before `stepsLeft` (ending part of the
    // way into its segment, at hitFraction) and those after `step` (starting
    // part of the way back from the next point, at field_2C).
    ape::ApeTArray<ape::Vec3> before(16, nullptr, true);
    ape::ApeTArray<ape::Vec3> after(16, nullptr, true);
    const uint32_t count = points.Count();
    const auto lerp = [](const ape::Vec3& from, const ape::Vec3& to, float t) {
        return ape::Vec3{from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t,
                         from.z + (to.z - from.z) * t, 0.0f};
    };
    for (uint32_t i = 0; i < count; ++i) {
        if (i == stepsLeft) {
            if (i != 0)
                before.Add(lerp(points[i - 1], points[i], field_30));
        } else if (i < stepsLeft) {
            before.Add(points[i]);
        }
        if (i == step) {
            if (i + 1 < count)
                after.Add(lerp(points[i + 1], points[i], field_2C));
        } else if (i > step) {
            after.Add(points[i]);
        }
    }
    const bool flared = state == kTrail_Growing;
    if (before.Count() > 1)
        DrawPathRibbon(*this, before, false, true, flared);
    if (after.Count() > 1)
        DrawPathRibbon(*this, after, true, false, flared);
}

// The figure's tail: a Bezier from the model through the model part to the
// tail follow point, ten samples, drawn as a glowing band of four strips
// (0.75 to 0.65 of the side width in green, 0.65 to the middle fading to a
// faint yellow, on both sides). The band narrows towards the tip and the
// last segment fades out.
void SystemCrackerShip::DrawTail()
{
    ape::world::ApeObj* part = FindModelPart();
    if (!part || !held || !model)
        return;
    agl::AglDrawList* list = FrameDrawList();
    if (!list)
        return;

    const ape::Vec3 start = model->GetWorld().translation;
    const ape::Vec3 middle = part->GetWorld().translation;
    const ape::Vec3 end = followTail.position;
    ape::BezierSegment curve;
    curve.p[0] = start;
    ape::Vec3Lerp(0.5f, curve.p[1], start, middle);
    ape::Vec3Lerp(0.5f, curve.p[2], middle, end);
    curve.p[3] = end;

    constexpr int kSamples = 10;
    ape::Vec3 position[kSamples];
    ape::Vec3 side[kSamples];
    for (int i = 0; i < kSamples; ++i) {
        const float t = float(i) / 9.0f;
        ape::BezierEvaluate(t, position[i], curve);
        ape::Vec3 tangent;
        ape::BezierTangent(t, tangent, curve);
        ape::Vec3 s = {-tangent.z, 0.0f, tangent.x, 0.0f};
        if (std::sqrt(s.x * s.x + s.z * s.z) >= 0.001f)
            ape::Vec3Normalize(s);
        float width = 1.0f - float(i / 9) * 0.5f;
        if (i > 5)
            width *= 1.0f - float(i - 5) / 5.0f;
        side[i] = {s.x * width, s.y * width, s.z * width, 0.0f};
    }

    const Color rim = {0x66, 0xFF, 0x33, 0xC0};
    const Color glow = {0x99, 0xFF, 0x66, 0xC0};
    const Color core = {0xFF, 0xFF, 0x00, 0x10};
    const Color rimClear = {0x66, 0xFF, 0x33, 0x00};
    const Color glowClear = {0x99, 0xFF, 0x66, 0x00};
    const Color coreClear = {0xFF, 0xFF, 0x00, 0x00};

    list->SetMaterial(s_sharedObjects[5], 0);
    list->SetWorldMatrix(ape::world::kWorldIdentity, 0);
    agl::AglDrawPrimitive primitive;
    list->AllocPrimitive(&primitive, uint8_t(agl::gpu::PrimitiveType::Triangles), (kSamples - 1) * 6 * 4, 0);
    agl::AglDrawVertex* out = primitive.vertices;

    // One strip between offsets `outer` and `inner` (fractions of the side).
    const auto strip = [&](float outer, float inner, const Color& outerColor, const Color& innerColor,
                           const Color& outerClear, const Color& innerClear) {
        for (int i = 0; i + 1 < kSamples; ++i) {
            const bool last = i == kSamples - 2;
            const ape::Vec3 o0 = Offset(position[i], side[i], outer);
            const ape::Vec3 i0 = Offset(position[i], side[i], inner);
            const ape::Vec3 o1 = Offset(position[i + 1], side[i + 1], outer);
            const ape::Vec3 i1 = Offset(position[i + 1], side[i + 1], inner);
            const Color& o1Color = last ? outerClear : outerColor;
            const Color& i1Color = last ? innerClear : innerColor;
            PutVertex(out, o0, outerColor, 0.0f, 0.0f);
            PutVertex(out, o1, o1Color, 0.0f, 0.0f);
            PutVertex(out, i1, i1Color, 0.0f, 0.0f);
            PutVertex(out, o0, outerColor, 0.0f, 0.0f);
            PutVertex(out, i1, i1Color, 0.0f, 0.0f);
            PutVertex(out, i0, innerColor, 0.0f, 0.0f);
        }
    };
    strip(0.75f, 0.65f, rim, glow, rimClear, glowClear);
    strip(0.65f, 0.0f, glow, core, glowClear, coreClear);
    strip(-0.75f, -0.65f, rim, glow, rimClear, glowClear);
    strip(-0.65f, 0.0f, glow, core, glowClear, coreClear);
    list->EndPrimitive();
}

namespace {
// Before a flash hides the targetable: a dead one is shown in full again,
// then the flash remembers whether it was visible (an inline header helper,
// kept out of line on the console).
// @func 0x0074E578 RememberFlashVisibility
void RememberFlashVisibility(SystemCrackerShip& targetable)
{
    if (targetable.health <= 0.0f)
        targetable.SetVisible(true, true, true, true);
    targetable.flashVisible = (targetable.flags & kEnt_Visible) != 0;
}
} // namespace

// @func 0x0018D200 SystemCrackerShip::UpdateFade
void SystemCrackerShip::UpdateFade()
{
    Entity::UpdateFade();
    // Only a flashing figure gets the colour drawn over it, blinking five
    // times a second.
    const bool blinkOn = flashing && std::cos(flashTime * kPi * 2.0f / 0.2f) >= 0.0f;
    if (health > 0.0f && blinkOn && (flags & kEnt_Visible)) {
        EntityApplyFade(this, flashFade, true);
        RememberFlashVisibility(*this);
        SetVisible(false, true, true, false);
    }

    if (!s_sharedObjects[5])
        return;
    for (const Trail* trail : trails)
        trail->Draw();
    DrawTail();
}

} // namespace entity
} // namespace sly
