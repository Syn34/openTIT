#include "middleware/havok/hkConstraintAtoms.h"

#include <cstring>

namespace hk::atoms {
namespace {

std::uint16_t u16(const std::uint8_t* p, int off)
{
    std::uint16_t v;
    std::memcpy(&v, p + off, 2);
    return v;
}

// hkHalf: the top 16 bits of a float.
float half(std::uint16_t bits)
{
    std::uint32_t w = std::uint32_t(bits) << 16;
    float f;
    std::memcpy(&f, &w, 4);
    return f;
}

void add(ConstraintInfo& info, int schema, int results, int temps)
{
    info.sizeOfSchemas += schema;
    info.numSolverResults += results;
    info.numSolverElemTemps += temps;
}

// Contact constraints keep a single contact atom; the schema grows with the reserved points
// (pairs share one 0x70-byte entry) and with rolling friction.
void contactInfo(const std::uint8_t* atom, ConstraintInfo& info)
{
    const int n = u16(atom, 4);
    const int size = (n >> 1) * 0x70 + (n & 1) * 0x30 + 0x80;
    info.sizeOfSchemas = size;
    info.maxSizeOfSchema = size + 0x20;
    info.numSolverResults = n + 2;
    info.numSolverElemTemps = n + 3;
    if (n > 1) {
        info.sizeOfSchemas = size + 0x20;
        info.numSolverResults = n + 3;
        info.numSolverElemTemps = n + 4;
    }
    if (half(u16(atom, 0x14)) != 0.0f) {
        info.sizeOfSchemas += 0x50;
        info.maxSizeOfSchema += 0x50;
        info.numSolverResults += 2;
        info.numSolverElemTemps += 3;
    }
}

} // namespace

// @func 0x0090A420 hkpConstraintData::getConstraintInfoUtil
void getConstraintInfoUtil(const void* atomsIn, int sizeOfAllAtoms, ConstraintInfo& info)
{
    info = ConstraintInfo{};
    info.atoms = atomsIn;
    info.sizeOfAllAtoms = sizeOfAllAtoms;
    auto* p = static_cast<const std::uint8_t*>(atomsIn);
    if (u16(p, 0) == kContact) {
        contactInfo(p, info);
        return;
    }
    info.sizeOfSchemas = 0x10;   // schema header
    const std::uint8_t* end = p + sizeOfAllAtoms;
    while (p < end) {
        switch (u16(p, 0)) {
        case kInvalid:   // padding: skip to the next 16-byte boundary
            p = reinterpret_cast<const std::uint8_t*>((reinterpret_cast<std::uintptr_t>(p) + 15) & ~std::uintptr_t(15));
            break;
        case kSetLocalTransforms: p += 0x90; break;
        case kSetLocalTranslations: p += 0x30; break;
        case kSetLocalRotations: p += 0x70; break;
        case kBallSocket:
            add(info, 0x90, 3, 3);
            info.schemaAdjustment -= 0x10;
            p += 0x10;
            break;
        case kStiffSpring: add(info, 0x30, 1, 1); p += 8; break;
        case kLin: add(info, 0x30, 1, 1); p += 4; break;
        case kLinSoft:
        case kLinLimit:
        case kRackAndPinion: add(info, 0x40, 1, 1); p += 0xC; break;
        case kLinFriction: add(info, 0x40, 1, 2); p += 8; break;
        case kLinMotor: add(info, 0x50, 1, 3); p += 0x10; break;
        case kAng2d: add(info, 0x40, 2, 2); p += 4; break;
        case kAng: {
            const int axes = p[3];
            add(info, axes * 0x20, axes, axes);
            p += 4;
            break;
        }
        case kAngLimit: add(info, 0x30, 1, 1); p += 0x10; break;
        case kTwistLimit:
        case kConeLimit: add(info, 0x30, 1, 1); p += 0x14; break;
        case kAngFriction: {
            const int axes = p[4];
            add(info, axes * 0x30, axes, axes * 2);
            p += 0xC;
            break;
        }
        case kAngMotor: add(info, 0x40, 1, 3); p += 0x14; break;
        case kRagdollMotor: add(info, 0xC0, 3, 9); p += 0x50; break;
        case kPulley: add(info, 0x40, 1, 1); p += 0x40; break;
        case kCogWheel: add(info, 0x40, 1, 1); p += 0x10; break;
        case kSetupStabilization: p += 0x10; break;
        case kOverwritePivot:
        case kContact:
            // NOTE: not valid inside a list; the console loops on them forever. Stop instead.
            return;
        default:   // bridge and modifier atoms end the list
            return;
        }
    }
}

// @func 0x0097ED38 hkpSimpleContactConstraintData::getConstraintInfo
void SimpleContactDataView::getConstraintInfo(ConstraintInfo& info) const
{
    getConstraintInfoUtil(atoms, atoms->sizeOfAllAtoms, info);
}

// @func 0x0097E0B0 roundUpToAllocatorBlockSize
int roundUpToAllocatorBlockSize(int numBytes)
{
    static const int kClasses[] = {0x10, 0x20, 0x30, 0x40, 0x60, 0x80, 0xA0, 0xC0, 0x100,
                                   0x140, 0x200, 0x280, 0x400, 0x800, 0x1000};
    for (int size : kClasses)
        if (numBytes <= size)
            return size;
    return numBytes < 0x2000 ? 0x2000 : numBytes;
}

namespace {

bool isModifier(std::uint16_t type) { return type > kContact; }

// An ignore-constraint modifier switches the wrapped constraint off: take away what its
// own atoms would have asked for (contacts and bridges are left alone).
void removeWrappedConstraint(const ModifierAtomView& modifier, ConstraintInfo& info)
{
    const void* atoms = &modifier;
    int size = 0;
    for (auto* m = &modifier; isModifier(m->type); m = static_cast<const ModifierAtomView*>(m->child)) {
        atoms = m->child;
        size = m->childSize;
    }
    const std::uint16_t type = *static_cast<const std::uint16_t*>(atoms);
    if (type == kContact || type == kBridge)
        return;
    ConstraintInfo wrapped;
    getConstraintInfoUtil(atoms, size, wrapped);
    info.sizeOfSchemas -= wrapped.sizeOfSchemas;
    info.numSolverResults -= wrapped.numSolverResults;
    info.numSolverElemTemps -= wrapped.numSolverElemTemps;
}

} // namespace

// @func 0x0090BE48 hkpModifierConstraintAtom::addModifierDataToConstraintInfo
int addModifierDataToConstraintInfo(const ModifierAtomView& modifier, ConstraintInfo& info,
                                    std::uint8_t& callbackRequests)
{
    switch (modifier.type) {
    case kModifierSoftContact: callbackRequests |= 0x08; break;
    case kModifierMassChanger: info.sizeOfSchemas += 0x50; callbackRequests |= 0x01; break;
    case kModifierViscousSurface: callbackRequests |= 0x10; break;
    case kModifierMovingSurface: info.sizeOfSchemas += 0x50; callbackRequests |= 0x04; break;
    case kModifierIgnoreConstraint: removeWrappedConstraint(modifier, info); break;
    case kModifierCenterOfMassChanger: info.sizeOfSchemas += 0xD0; callbackRequests |= 0x02; break;
    default: break;
    }
    return 0;
}

// @func 0x0090BFB8 hkpModifierConstraintAtom::addAllModifierDataToConstraintInfo
int addAllModifierDataToConstraintInfo(const ModifierAtomView* first, ConstraintInfo& info,
                                       std::uint8_t& callbackRequests)
{
    for (auto* m = first; isModifier(m->type); m = static_cast<const ModifierAtomView*>(m->child))
        addModifierDataToConstraintInfo(*m, info, callbackRequests);
    return 0;
}

// @func 0x0090C228 hkpBallAndSocketConstraintData::getConstraintInfo
void ballAndSocketInfo(const FixedAtomsData<0x50>& d, ConstraintInfo& info) { d.getConstraintInfo(info); }
// @func 0x0090C438 hkpCogWheelConstraintData::getConstraintInfo
void cogWheelInfo(const FixedAtomsData<0xA0>& d, ConstraintInfo& info) { d.getConstraintInfo(info); }
// @func 0x0090C694 hkpHingeConstraintData::getConstraintInfo
void hingeInfo(const FixedAtomsData<0xB4>& d, ConstraintInfo& info) { d.getConstraintInfo(info); }
// @func 0x0090C9FC hkpLimitedHingeConstraintData::getConstraintInfo
void limitedHingeInfo(const FixedAtomsData<0xE4>& d, ConstraintInfo& info) { d.getConstraintInfo(info); }
// @func 0x0090F3D8 hkpPointToPlaneConstraintData::getConstraintInfo
void pointToPlaneInfo(const FixedAtomsData<0x94>& d, ConstraintInfo& info) { d.getConstraintInfo(info); }
// @func 0x0090F610 hkpPrismaticConstraintData::getConstraintInfo
void prismaticInfo(const FixedAtomsData<0xC0>& d, ConstraintInfo& info) { d.getConstraintInfo(info); }
// @func 0x0090F9E8 hkpRackAndPinionConstraintData::getConstraintInfo
void rackAndPinionInfo(const FixedAtomsData<0x9C>& d, ConstraintInfo& info) { d.getConstraintInfo(info); }
// @func 0x0090FBE0 hkpRagdollConstraintData::getConstraintInfo
void ragdollInfo(const FixedAtomsData<0x148>& d, ConstraintInfo& info) { d.getConstraintInfo(info); }
// @func 0x00910180 hkpRotationalConstraintData::getConstraintInfo
void rotationalInfo(const FixedAtomsData<0x74>& d, ConstraintInfo& info) { d.getConstraintInfo(info); }
// @func 0x00910324 hkpStiffSpringConstraintData::getConstraintInfo
void stiffSpringInfo(const FixedAtomsData<0x38>& d, ConstraintInfo& info) { d.getConstraintInfo(info); }
// @func 0x009104A4 hkpWheelConstraintData::getConstraintInfo
void wheelInfo(const FixedAtomsData<0x124>& d, ConstraintInfo& info) { d.getConstraintInfo(info); }
// @func 0x00911E8C hkpHingeLimitsData::getConstraintInfo
void hingeLimitsInfo(const FixedAtomsData<0x84>& d, ConstraintInfo& info) { d.getConstraintInfo(info); }
// @func 0x009132FC hkpRagdollLimitsData::getConstraintInfo
void ragdollLimitsInfo(const FixedAtomsData<0xAC>& d, ConstraintInfo& info) { d.getConstraintInfo(info); }
// @func 0x009160E4 hkpPulleyConstraintData::getConstraintInfo
void pulleyInfo(const FixedAtomsData<0x70>& d, ConstraintInfo& info) { d.getConstraintInfo(info); }

// NOTE: twist/plane/cone order follows hkpRagdollMotorConstraintAtom::m_motors.
// @func 0x0090FB90 hkpRagdollConstraintData::getTwistMotor
void* getTwistMotor(const RagdollMotors& m) { return m.twist; }
// @func 0x0090FBA0 hkpRagdollConstraintData::getPlaneMotor
void* getPlaneMotor(const RagdollMotors& m) { return m.plane; }
// @func 0x0090FB98 hkpRagdollConstraintData::getConeMotor
void* getConeMotor(const RagdollMotors& m) { return m.cone; }

void setConeLimitStabilization(std::uint8_t& memOffsetToAngleOffset, bool enable, int runtimeOffset)
{
    memOffsetToAngleOffset = enable ? std::uint8_t(runtimeOffset) : 0;
}

// The cone angle follows the 7 solver results of the ragdoll runtime.
// @func 0x0090FB70 hkpRagdollConstraintData::setConeLimitStabilization
void ragdollSetConeLimitStabilization(std::uint8_t& offset, bool enable) { setConeLimitStabilization(offset, enable, 7 * 8); }

// @func 0x009132BC hkpRagdollLimitsData::setConeLimitStabilization
void ragdollLimitsSetConeLimitStabilization(std::uint8_t& offset, bool enable) { setConeLimitStabilization(offset, enable, 2 * 8); }

// @func 0x00905BE0 hkpRagdollConstraintData::hkpRagdollConstraintData(hkFinishLoadedObjectFlag)
void finishRagdollConeLimit(std::uint8_t& offset, int finishing)
{
    if (finishing && offset != 0)
        ragdollSetConeLimitStabilization(offset, true);
}

// @func 0x00905E28 hkpRagdollLimitsData::hkpRagdollLimitsData(hkFinishLoadedObjectFlag)
void finishRagdollLimitsConeLimit(std::uint8_t& offset, int finishing)
{
    if (finishing && offset != 0)
        ragdollLimitsSetConeLimitStabilization(offset, true);
}

// @func 0x0090CBC0 hkpLimitedHingeConstraintData::setMotorActive
void limitedHingeSetMotorActive(std::uint8_t& motorEnabled, std::uint8_t& frictionEnabled,
                                ConstraintInstanceView* instance, bool active)
{
    motorEnabled = active;
    frictionEnabled = !active;
    if (!instance || !instance->internal || !instance->internal->runtime)
        return;
    std::memset(instance->internal->runtime, 0, 16);   // the motor's two solver results
}

} // namespace hk::atoms
