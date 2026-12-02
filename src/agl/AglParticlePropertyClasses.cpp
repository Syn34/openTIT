// openTIT - Agl particle property classes: destructors of the property
// kinds and the four emitter shapes of the initial velocity
// (0x0079C884-0x0079C8B4, 0x0079ED88-0x007A0808).
#include "agl/AglParticleProps.h"

#include "ape/math/ApeMath.h"

#include <cmath>
#include <cstdint>

namespace agl {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kHalfPi = 1.57079633f;
constexpr float kTwoPi = 6.28318531f;

// The particles' "up" direction. NOTE: the console reads the vector at
// 0x01164B60, assumed to be the Y axis like the axis table in
// LoadRotationChunk.
constexpr float kUp[3] = { 0.0f, 1.0f, 0.0f };

float RandomUnit()
{
    return ape::RandomUnit(ape::g_gameRandom);
}

// Uniform value in [-1, 1].
float RandomSigned()
{
    return ape::RandomRange(-1.0f, 1.0f, ape::g_gameRandom);
}

// Normalised direction from three samples of the cube [-1, 1]^3 (not
// uniformly distributed over the sphere).
void RandomDirection(float dir[3])
{
    const float x = RandomSigned();
    const float y = RandomSigned();
    const float z = RandomSigned();
    const float inv = 1.0f / std::sqrt(x * x + y * y + z * z);
    dir[0] = x * inv;
    dir[1] = y * inv;
    dir[2] = z * inv;
}

// Parabolic sine approximation with one refinement step (valid on [-pi, pi]).
float ParabolicSin(float a)
{
    const float y = a * 1.2732395f - a * 0.40528473f * std::fabs(a);
    return (y * std::fabs(y) - y) * 0.225f + y;
}

// Sine and cosine of an angle after wrapping it into [-pi, pi].
void SinCos(float angle, float& s, float& c)
{
    const float bias = angle < 0.0f ? -kPi : kPi;
    const float shifted = angle + bias;
    const float wrapped = shifted - static_cast<float>(static_cast<int64_t>(shifted / kTwoPi)) * kTwoPi - bias;
    float cosAngle = wrapped + kHalfPi;
    if (cosAngle > kPi)
        cosAngle -= kTwoPi;
    s = ParabolicSin(wrapped);
    c = ParabolicSin(cosAngle);
}

void Scale(float out[3], const float v[3], float s)
{
    out[0] = v[0] * s;
    out[1] = v[1] * s;
    out[2] = v[2] * s;
}

} // namespace

// -- velocity ----------------------------------------------------------------

// @func 0x0079ED88 AglVelocityProperty::~AglVelocityProperty
// @func 0x0079ED98 AglVelocityProperty::~AglVelocityProperty (deleting)
AglVelocityProperty::~AglVelocityProperty() = default;

void AglVelocityProperty::CopySettings(const AglVelocityProperty& from)
{
    speed = from.speed;
    speedVariance = from.speedVariance;
    hasSpread = from.hasSpread;
    minAngleX = from.minAngleX;
    spreadX = from.spreadX;
    minAngleZ = from.minAngleZ;
    spreadZ = from.spreadZ;
}

float AglVelocityProperty::RandomSpeed() const
{
    return speed - speedVariance * RandomUnit();
}

void AglVelocityProperty::ApplySpread(float velocity[3]) const
{
    if (!hasSpread)
        return;
    // Both angles are always drawn, even when the first one comes out zero.
    const float angleX = spreadX * RandomUnit() + minAngleX;
    if (angleX != 0.0f) {
        float s, c;
        SinCos(angleX, s, c);
        const float y = velocity[1], z = velocity[2];
        velocity[1] = c * y - s * z;
        velocity[2] = s * y + c * z;
    }
    const float angleZ = spreadZ * RandomUnit() + minAngleZ;
    if (angleZ != 0.0f) {
        float s, c;
        SinCos(angleZ, s, c);
        const float x = velocity[0], y = velocity[1];
        velocity[0] = c * x - s * y;
        velocity[1] = s * x + c * y;
    }
}

// Sphere surface.

// @func 0x0079C884 AglSphereSurfaceVelocity::~AglSphereSurfaceVelocity
// @func 0x0079F288 AglSphereSurfaceVelocity::~AglSphereSurfaceVelocity (deleting)
AglSphereSurfaceVelocity::~AglSphereSurfaceVelocity() = default;

// @func 0x0079EDDC AglSphereSurfaceVelocity::RequiresUpdate
bool AglSphereSurfaceVelocity::RequiresUpdate() const
{
    return false;
}

// @func 0x0079EDE4 AglSphereSurfaceVelocity::Clone
AglVelocityProperty* AglSphereSurfaceVelocity::Clone() const
{
    auto* copy = new AglSphereSurfaceVelocity();
    copy->CopySettings(*this);
    copy->radius = radius;
    return copy;
}

// @func 0x0079EEAC AglSphereSurfaceVelocity::SetSize
void AglSphereSurfaceVelocity::SetSize(const float size[3])
{
    radius = size[0];
}

// @func 0x0079EEF8 AglSphereSurfaceVelocity::Emit
// A random point of the sphere; the particle leaves along the same
// direction.
void AglSphereSurfaceVelocity::Emit(float position[3], float velocity[3]) const
{
    float dir[3];
    RandomDirection(dir);
    Scale(position, dir, radius);
    Scale(velocity, dir, RandomSpeed());
    ApplySpread(velocity);
}

// Sphere volume.

// @func 0x0079C894 AglSphereVolumeVelocity::~AglSphereVolumeVelocity
// @func 0x0079F7B8 AglSphereVolumeVelocity::~AglSphereVolumeVelocity (deleting)
AglSphereVolumeVelocity::~AglSphereVolumeVelocity() = default;

// @func 0x0079F2CC AglSphereVolumeVelocity::RequiresUpdate
bool AglSphereVolumeVelocity::RequiresUpdate() const
{
    return false;
}

// @func 0x0079F2D4 AglSphereVolumeVelocity::Clone
AglVelocityProperty* AglSphereVolumeVelocity::Clone() const
{
    auto* copy = new AglSphereVolumeVelocity();
    copy->CopySettings(*this);
    copy->radius = radius;
    return copy;
}

// @func 0x0079F39C AglSphereVolumeVelocity::SetSize
void AglSphereVolumeVelocity::SetSize(const float size[3])
{
    radius = size[0];
}

// @func 0x0079F3E8 AglSphereVolumeVelocity::Emit
// A random direction at a random distance up to the radius; the particle
// goes up.
void AglSphereVolumeVelocity::Emit(float position[3], float velocity[3]) const
{
    float dir[3];
    RandomDirection(dir);
    Scale(position, dir, radius * RandomUnit());
    Scale(velocity, kUp, RandomSpeed());
    ApplySpread(velocity);
}

// Box surface.

// @func 0x0079C8A4 AglBoxSurfaceVelocity::~AglBoxSurfaceVelocity
// @func 0x0079FDD0 AglBoxSurfaceVelocity::~AglBoxSurfaceVelocity (deleting)
AglBoxSurfaceVelocity::~AglBoxSurfaceVelocity() = default;

// @func 0x0079F7FC AglBoxSurfaceVelocity::RequiresUpdate
bool AglBoxSurfaceVelocity::RequiresUpdate() const
{
    return false;
}

// @func 0x0079F850 AglBoxSurfaceVelocity::Clone
AglVelocityProperty* AglBoxSurfaceVelocity::Clone() const
{
    auto* copy = new AglBoxSurfaceVelocity();
    copy->CopySettings(*this);
    for (int i = 0; i < 3; ++i)
        copy->halfExtents[i] = halfExtents[i];
    return copy;
}

// @func 0x0079F810 AglBoxSurfaceVelocity::SetSize
void AglBoxSurfaceVelocity::SetSize(const float size[3])
{
    for (int i = 0; i < 3; ++i)
        halfExtents[i] = size[i] * 0.5f;
}

// @func 0x0079F9A0 AglBoxSurfaceVelocity::Emit
// A random direction pushed out to the face of the box it points at; the
// particle goes up.
void AglBoxSurfaceVelocity::Emit(float position[3], float velocity[3]) const
{
    float dir[3];
    RandomDirection(dir);
    const float ax = std::fabs(dir[0]), ay = std::fabs(dir[1]), az = std::fabs(dir[2]);
    int axis = 2;
    if (ax >= ay && ax >= az)
        axis = 0;
    else if (ay >= ax && ay >= az)
        axis = 1;
    Scale(position, dir, halfExtents[axis] / std::fabs(dir[axis]));
    Scale(velocity, kUp, RandomSpeed());
    ApplySpread(velocity);
}

// Box volume.

// @func 0x0079C8B4 AglBoxVolumeVelocity::~AglBoxVolumeVelocity
// @func 0x007A0330 AglBoxVolumeVelocity::~AglBoxVolumeVelocity (deleting)
AglBoxVolumeVelocity::~AglBoxVolumeVelocity() = default;

// @func 0x0079FE14 AglBoxVolumeVelocity::RequiresUpdate
bool AglBoxVolumeVelocity::RequiresUpdate() const
{
    return false;
}

// @func 0x0079FE68 AglBoxVolumeVelocity::Clone
AglVelocityProperty* AglBoxVolumeVelocity::Clone() const
{
    auto* copy = new AglBoxVolumeVelocity();
    copy->CopySettings(*this);
    for (int i = 0; i < 3; ++i)
        copy->halfExtents[i] = halfExtents[i];
    return copy;
}

// @func 0x0079FE28 AglBoxVolumeVelocity::SetSize
void AglBoxVolumeVelocity::SetSize(const float size[3])
{
    for (int i = 0; i < 3; ++i)
        halfExtents[i] = size[i] * 0.5f;
}

// @func 0x0079FFB0 AglBoxVolumeVelocity::Emit
// A uniformly random point of the box; the particle goes up.
void AglBoxVolumeVelocity::Emit(float position[3], float velocity[3]) const
{
    position[0] = RandomSigned() * halfExtents[0];
    position[1] = RandomSigned() * halfExtents[1];
    position[2] = RandomSigned() * halfExtents[2];
    Scale(velocity, kUp, RandomSpeed());
    ApplySpread(velocity);
}

// -- the other kinds ---------------------------------------------------------
// The concrete classes have nothing to release (the path's spline member
// cleans up after itself); the console's concrete destructors only restore
// the base vtable.

// @func 0x007A0374 AglColorPropertyBase::~AglColorPropertyBase
// @func 0x007A0384 AglColorPropertyBase::~AglColorPropertyBase (deleting)
AglColorPropertyBase::~AglColorPropertyBase() = default;

// @func 0x007A03C8 AglColorProperty::~AglColorProperty
// @func 0x007A03D8 AglColorProperty::~AglColorProperty (deleting)
AglColorProperty::~AglColorProperty() = default;

// @func 0x007A041C AglSizePropertyBase::~AglSizePropertyBase
// @func 0x007A042C AglSizePropertyBase::~AglSizePropertyBase (deleting)
AglSizePropertyBase::~AglSizePropertyBase() = default;

// @func 0x007A0470 AglSizeProperty::~AglSizeProperty
// @func 0x007A0480 AglSizeProperty::~AglSizeProperty (deleting)
AglSizeProperty::~AglSizeProperty() = default;

// @func 0x007A04C4 AglRotationPropertyBase::~AglRotationPropertyBase
// @func 0x007A04D4 AglRotationPropertyBase::~AglRotationPropertyBase (deleting)
AglRotationPropertyBase::~AglRotationPropertyBase() = default;

// @func 0x007A0518 AglRotationProperty::~AglRotationProperty
// @func 0x007A0528 AglRotationProperty::~AglRotationProperty (deleting)
AglRotationProperty::~AglRotationProperty() = default;

// @func 0x007A056C AglForcePropertyBase::~AglForcePropertyBase
// @func 0x007A057C AglForcePropertyBase::~AglForcePropertyBase (deleting)
AglForcePropertyBase::~AglForcePropertyBase() = default;

// @func 0x007A05C0 AglForceProperty::~AglForceProperty
// @func 0x007A05D0 AglForceProperty::~AglForceProperty (deleting)
AglForceProperty::~AglForceProperty() = default;

// @func 0x007A0614 AglTexAnimPropertyBase::~AglTexAnimPropertyBase
// @func 0x007A0624 AglTexAnimPropertyBase::~AglTexAnimPropertyBase (deleting)
AglTexAnimPropertyBase::~AglTexAnimPropertyBase() = default;

// @func 0x007A0668 AglTexAnimProperty::~AglTexAnimProperty
// @func 0x007A0678 AglTexAnimProperty::~AglTexAnimProperty (deleting)
AglTexAnimProperty::~AglTexAnimProperty() = default;

// @func 0x007A06BC AglCollisionPropertyBase::~AglCollisionPropertyBase
// @func 0x007A06CC AglCollisionPropertyBase::~AglCollisionPropertyBase (deleting)
AglCollisionPropertyBase::~AglCollisionPropertyBase() = default;

// @func 0x007A0710 AglCollisionProperty::~AglCollisionProperty
// @func 0x007A0720 AglCollisionProperty::~AglCollisionProperty (deleting)
AglCollisionProperty::~AglCollisionProperty() = default;

// @func 0x007A0764 AglPathPropertyBase::~AglPathPropertyBase
// @func 0x007A0774 AglPathPropertyBase::~AglPathPropertyBase (deleting)
AglPathPropertyBase::~AglPathPropertyBase() = default;

// @func 0x007A07B8 AglPathProperty::~AglPathProperty
// @func 0x007A0808 AglPathProperty::~AglPathProperty (deleting)
AglPathProperty::~AglPathProperty() = default;

} // namespace agl
