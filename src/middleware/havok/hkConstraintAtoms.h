// hkpConstraintData::getConstraintInfoUtil and the per-constraint getConstraintInfo
// wrappers: walk a constraint's atom block and add up what the solver schema needs.
#pragma once
#include <cstdint>

namespace hk::atoms {

// hkpConstraintAtom::AtomType (Havok 2011.3).
enum AtomType : std::uint16_t {
    kInvalid = 0, kBridge, kSetLocalTransforms, kSetLocalTranslations, kSetLocalRotations,
    kBallSocket, kStiffSpring, kLin, kLinSoft, kLinLimit, kLinFriction, kLinMotor,
    kAng2d, kAng, kAngLimit, kTwistLimit, kConeLimit, kAngFriction, kAngMotor,
    kRagdollMotor, kPulley, kRackAndPinion, kCogWheel, kSetupStabilization,
    kOverwritePivot, kContact,
};

// hkpConstraintData::ConstraintInfo as the console lays it out.
struct ConstraintInfo {
    int maxSizeOfSchema = 0;
    int sizeOfSchemas = 0;
    int numSolverResults = 0;
    int numSolverElemTemps = 0;
    const void* atoms = nullptr;
    int sizeOfAllAtoms = 0;
    int schemaAdjustment = 0;   // NOTE: +0x18, lowered by 16 per ball-socket atom
};

void getConstraintInfoUtil(const void* atoms, int sizeOfAllAtoms, ConstraintInfo& info);

// A constraint data whose atoms are one fixed-size block after the 0x10-byte object header.
template <int AtomsSize>
struct FixedAtomsData {
    std::uint8_t header[0x10];
    alignas(16) std::uint8_t atoms[AtomsSize];
    void getConstraintInfo(ConstraintInfo& info) const { getConstraintInfoUtil(atoms, AtomsSize, info); }
};

void ballAndSocketInfo(const FixedAtomsData<0x50>& d, ConstraintInfo& info);
void cogWheelInfo(const FixedAtomsData<0xA0>& d, ConstraintInfo& info);
void hingeInfo(const FixedAtomsData<0xB4>& d, ConstraintInfo& info);
void limitedHingeInfo(const FixedAtomsData<0xE4>& d, ConstraintInfo& info);
void pointToPlaneInfo(const FixedAtomsData<0x94>& d, ConstraintInfo& info);
void prismaticInfo(const FixedAtomsData<0xC0>& d, ConstraintInfo& info);
void rackAndPinionInfo(const FixedAtomsData<0x9C>& d, ConstraintInfo& info);
void ragdollInfo(const FixedAtomsData<0x148>& d, ConstraintInfo& info);
void rotationalInfo(const FixedAtomsData<0x74>& d, ConstraintInfo& info);
void stiffSpringInfo(const FixedAtomsData<0x38>& d, ConstraintInfo& info);
void wheelInfo(const FixedAtomsData<0x124>& d, ConstraintInfo& info);
void hingeLimitsInfo(const FixedAtomsData<0x84>& d, ConstraintInfo& info);
void ragdollLimitsInfo(const FixedAtomsData<0xAC>& d, ConstraintInfo& info);
void pulleyInfo(const FixedAtomsData<0x70>& d, ConstraintInfo& info);

// hkpSimpleContactConstraintData keeps a pointer to its contact atom block (+0x28); the
// block records its own total size.
struct ContactAtomsHeader { std::uint16_t type; std::uint16_t sizeOfAllAtoms; };
struct SimpleContactDataView {
    std::uint8_t pad[0x28];
    const ContactAtomsHeader* atoms;
    void getConstraintInfo(ConstraintInfo& info) const;
};

// The size the heap really hands out for a request of `numBytes` (its block size
// classes up to 4 KB, 8 KB below 8 KB, the request itself above). Contact atom blocks
// grow and are freed with this size. NOTE: the name is a guess.
int roundUpToAllocatorBlockSize(int numBytes);

// Modifier atoms (types 26..31) wrap the atoms of a constraint and adjust what the
// solver needs. Each one contributes schema space and a callback request bit.
enum ModifierType : std::uint16_t {
    kModifierSoftContact = 26, kModifierMassChanger, kModifierViscousSurface,
    kModifierMovingSurface, kModifierIgnoreConstraint, kModifierCenterOfMassChanger,
};
// hkpModifierConstraintAtom header as laid out on the console.
struct ModifierAtomView {
    std::uint16_t type;
    std::uint8_t pad[0x10];
    std::uint16_t childSize;   // +0x12
    const void* child;         // +0x14 (next modifier or the constraint's own atoms)
};
// Adds one modifier's needs to `info`; always succeeds (returns 0).
int addModifierDataToConstraintInfo(const ModifierAtomView& modifier, ConstraintInfo& info,
                                    std::uint8_t& callbackRequests);
// The same for the whole chain of modifiers starting at `first`.
int addAllModifierDataToConstraintInfo(const ModifierAtomView* first, ConstraintInfo& info,
                                       std::uint8_t& callbackRequests);

// Ragdoll motor atom accessors and cone-limit stabilisation switches.
struct RagdollMotors {
    void* twist;   // +0xF0
    void* plane;   // +0xF4
    void* cone;    // +0xF8
};
void* getTwistMotor(const RagdollMotors& m);
void* getPlaneMotor(const RagdollMotors& m);
void* getConeMotor(const RagdollMotors& m);
// The cone limit reads its angle offset from the runtime only when stabilised.
void setConeLimitStabilization(std::uint8_t& memOffsetToAngleOffset, bool enable, int runtimeOffset);
void ragdollSetConeLimitStabilization(std::uint8_t& memOffsetToAngleOffset, bool enable);
void ragdollLimitsSetConeLimitStabilization(std::uint8_t& memOffsetToAngleOffset, bool enable);
// Finish constructors: a loaded cone limit that had stabilization on gets its runtime
// offset set up again for this build's solver layout.
void finishRagdollConeLimit(std::uint8_t& memOffsetToAngleOffset, int finishing);
void finishRagdollLimitsConeLimit(std::uint8_t& memOffsetToAngleOffset, int finishing);

// hkpLimitedHingeConstraintData::setMotorActive: the motor and the friction atom take turns;
// the motor's solver results in the instance's runtime are reset.
struct ConstraintInternalView { std::uint8_t pad[0x1C]; std::uint32_t* runtime; };
struct ConstraintInstanceView { std::uint8_t pad[0x30]; ConstraintInternalView* internal; };
void limitedHingeSetMotorActive(std::uint8_t& motorEnabled, std::uint8_t& frictionEnabled,
                                ConstraintInstanceView* instance, bool active);

} // namespace hk::atoms
