// openTIT - Parts of the wheeled vehicle definition read from XML: the
// <Engine> and <Transmission> blocks of the definition's parser (0x0022DFD8).
// The fields follow the physics engine's default vehicle engine and
// transmission; names come from the attribute hashes where they are known,
// the rest keep their offset.
#pragma once

#include "ape/container/ApeTSortedMap.h"
#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"

#include <cstdint>

namespace ape::xml { class XmlElement; }

namespace sly {
namespace objects {

// <Engine> (element 0x7A2AEE42, 0x68 bytes). Every attribute defaults to the
// value already held (the parent definition's).
struct WheeledVehicleEngineDesc {
    // Reads the attributes of `elem` (nothing without one); `root` is not
    // used. The attributes 0xB9929A14 / 0xFE6B4E76, when given, are stored
    // relative to MaxTorque (0x0022CDE4).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem);

    float minRPM = 0.0f;                        // +0x00 "MinRPM"
    float optimalRPM = 0.0f;                    // +0x04 "OptimalRPM"
    float maxRPM = 0.0f;                        // +0x08 "MaxRPM"
    float maxTorque = 0.0f;                     // +0x0C "MaxTorque"
    float field_10 = 0.0f;                      // +0x10 attribute 0xB9929A14
    float field_14 = 0.0f;                      // +0x14 attribute 0xEB520DD7
    float field_18 = 0.0f;                      // +0x18 attribute 0xFE6B4E76
    float torqueFactorAtMinRPM = 0.0f;          // +0x1C "TorqueFactorAtMinRPM"
    float torqueFactorAtMaxRPM = 0.0f;          // +0x20 "TorqueFactorAtMaxRPM"
    float resistanceFactorAtMinRPM = 0.0f;      // +0x24 "ResistanceFactorAtMinRPM"
    float resistanceFactorAtOptimalRPM = 0.0f;  // +0x28 "ResistanceFactorAtOptimalRPM"
    float resistanceFactorAtMaxRPM = 0.0f;      // +0x2C "ResistanceFactorAtMaxRPM"
    float clutchSlipRPM = 0.0f;                 // +0x30 "ClutchSlipRPM"
    // +0x34..+0x54: attributes 0xC1430B1E, 0x199012B5, 0x3C62C907,
    // 0x5497B0D4, 0xA2F8435A, 0x41DDD71A, 0xE8255C41, 0xDB0B8253, 0x4B4910D7.
    // NOTE: names unknown.
    float field_34[9] = {};
    bool field_58 = false;                      // +0x58 attribute 0x32376944
    float field_5C = 0.0f;                      // +0x5C attribute 0x87B7924C
    float field_60 = 0.0f;                      // +0x60 attribute 0xDD3EA7BA
    float field_64 = 0.0f;                      // +0x64 attribute 0xCA98C11E
};

// <Transmission> block: shift points and the gear ratios (one <Gear Ratio=>
// child per forward gear, ratio 2 by default).
struct WheeledVehicleTransmissionDesc {
    // Reads the attributes and appends the gears of `elem` (nothing without
    // one); `root` is not used (0x0022D1E0).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem);

    float downshiftRPM = 0.0f;                  // +0x00 "DownshiftRPM"
    float upshiftRPM = 0.0f;                    // +0x04 "UpshiftRPM"
    float clutchDelayTime = 0.0f;               // +0x08 "ClutchDelayTime"
    float reverseGearRatio = 0.0f;              // +0x0C "ReverseGearRatio"
    ape::ApeTArray<float> gearRatios;           // +0x10
};

// <Controls> block (element 0x0CDB36B6, 0x48 bytes). NOTE: the attribute
// names are unknown; the fields keep their offsets.
struct WheeledVehicleControlsDesc {
    // Reads the attributes of `elem` (nothing without one), each defaulting
    // to the value held, except +0x10 and +0x14 which default to +0x0C; then
    // keeps +0x08 within 0..1 (0x0022A7B0). `root` is not used.
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem);

    // +0x00..+0x30: attributes 0x073FDA26, 0x828A472C, 0x830581A9,
    // 0x656C2768, 0x8CAF155E, 0xB12704BB, 0x20541870, 0x800468F9,
    // 0xE71A7685, 0xC5998708, 0x6F1FE90F, 0x78B2E37F, 0xE627F803.
    float values[13] = {};
    // +0x34..+0x37: attributes 0x11DF5AF3, 0xAF71B899, 0xE36D9B92, 0xCBEB973F.
    bool flags[4] = {};
    // +0x38..+0x40: attributes 0x2F0F9838, 0x1C738971, 0x5D88B981.
    float values38[3] = {};
    bool flag44 = false;                        // +0x44 attribute 0x4587F608
};

// One <Effect> child of the <Effects> block (element 0xEDA93D29, 0x40
// bytes): an effect placed on the vehicle. NOTE: most attribute names are
// unknown.
struct WheeledVehicleEffectDesc {
    // Reads the attributes of `elem` (nothing without one), each defaulting
    // to the value held; "Rot" (Euler angles in degrees) becomes the
    // rotation, and +0x2C / +0x30 are kept within 0..1 (0x00229F70).
    void Parse(ape::xml::XmlElement* elem);

    ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};   // +0x00 quaternion ("Rot")
    ape::Vec3 offset{};                          // +0x10 "Offset"
    uint32_t field_20 = 0;                       // +0x20 attribute 0xFE6BD5D7 (hash)
    float field_24 = 0.0f;                       // +0x24 attribute 0x08DD8365
    float field_28 = 0.0f;                       // +0x28 attribute 0x12E79A42
    float field_2C = 0.0f;                       // +0x2C attribute 0xF7654CCA (0..1)
    float field_30 = 1.0f;                       // +0x30 attribute 0xF7654BDC (0..1)
    bool field_34 = true;                        // +0x34 attribute 0x5312BD7B
    bool field_35 = false;                       // +0x35 attribute 0x0F59A2EC
    bool field_36 = true;                        // +0x36 attribute 0x8B8C3D4B
    float field_38 = -1.0f;                      // +0x38 attribute 0x9526986B
    float field_3C = -1.0f;                      // +0x3C attribute 0x0FC125FC
};

// <Effects> block (element 0xBD7C04E2): the effects and six hashes.
struct WheeledVehicleEffectsDesc {
    // Reads the hashes and the float, then appends one effect per <Effect>
    // child (0x0022A310). `root` is not used.
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem);
    // Appends the effects of `from` to `to`; with `onlyField36` only those
    // with field_36 set (0x0022A610). NOTE: used when definitions inherit
    // or combine effect lists.
    static void AppendEffects(ape::ApeTArray<WheeledVehicleEffectDesc>& to,
                              const ape::ApeTArray<WheeledVehicleEffectDesc>& from, bool onlyField36);

    ape::ApeTArray<WheeledVehicleEffectDesc> effects;   // +0x00
    // +0x14..+0x28: attributes 0x1B080CD1, 0x29B8712A, 0xAEFB8B49,
    // 0x21EB6449, 0x6B85440E, 0x6350BDB4 (hashes). NOTE: names unknown.
    uint32_t hashes[6] = {};
    float field_2C = 0.0f;                       // +0x2C attribute 0xC4EC7385
};

// <Sounds> block (element 0x92234D44, 0x4C bytes): sound names and their
// values. NOTE: attribute names unknown; +0x0C/+0x10, +0x14/+0x18 and
// +0x1C/+0x20 look like sound / value pairs.
struct WheeledVehicleSoundsDesc {
    // Reads the attributes of `elem` (nothing without one), each defaulting
    // to the value held except +0x00, which is 0 when missing (0x00229CC4).
    // `root` is not used.
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem);

    uint32_t field_00 = 0;      // +0x00 attribute 0x3A15BFAB (hash)
    uint32_t field_04 = 0;      // +0x04 attribute 0x736363FD (hash)
    uint32_t field_08 = 0;      // +0x08 NOTE: not read
    uint32_t field_0C = 0;      // +0x0C attribute 0x35453DCF (hash)
    float field_10 = 0.0f;      // +0x10 attribute 0x7F549444
    uint32_t field_14 = 0;      // +0x14 attribute 0x35454047 (hash)
    float field_18 = 0.0f;      // +0x18 attribute 0x52CCA2BC
    uint32_t field_1C = 0;      // +0x1C attribute 0x73609267 (hash)
    float field_20 = 0.0f;      // +0x20 attribute 0x9CD41A9E
    // +0x24..+0x34: attributes 0x79930AF1, 0x6E695AF2, 0xA26189D4,
    // 0x2289ADF9, 0x228D0181 (hashes).
    uint32_t hashes24[5] = {};
    // +0x38..+0x48: attributes 0x37D348F8, 0x45C73F02, 0x85FDED67,
    // 0x459F3B32, 0x012409E4.
    float values38[5] = {};
};

// One wheel of the vehicle definition (0x154 bytes; read by 0x0022AD08).
// Only the defaults its constructor sets are known; the fields keep their
// offsets. Fields the constructor leaves alone are zeroed here.
struct WheeledVehicleWheelDesc {
    // Sets the defaults below and five empty effect lists (0x0022AB00).
    WheeledVehicleWheelDesc();
    // Takes the settings of `other` (a parent definition's wheel) and appends
    // its effect lists to these. +0x58, +0x84..+0xA0 and the last bytes of
    // +0x2C are not copied (0x0022C01C).
    void CopyFrom(const WheeledVehicleWheelDesc& other);

    ape::Vec3 field_00{};           // +0x00
    ape::Vec3 field_10{};           // +0x10
    uint32_t field_20 = 0;          // +0x20
    uint32_t field_24 = 0;          // +0x24
    bool field_28 = false;          // +0x28
    bool field_29 = false;          // +0x29
    uint32_t field_2C[8] = {};      // +0x2C NOTE: not set by the constructor
    uint32_t field_4C = 0;          // +0x4C
    uint32_t field_50 = 0;          // +0x50
    uint32_t field_54 = 0;          // +0x54
    uint32_t field_58[2] = {};      // +0x58 NOTE: not set by the constructor
    float field_60 = 0.4f;          // +0x60
    float field_64 = 10.0f;         // +0x64
    float field_68 = 0.2f;          // +0x68
    float field_6C = 1.5f;          // +0x6C
    float field_70 = -1.0f;         // +0x70
    float field_74 = 0.25f;         // +0x74
    float field_78 = 3.0f;          // +0x78 (1.5 * 2 on the console)
    uint32_t field_7C = 0;          // +0x7C
    float field_80 = 0.1f;          // +0x80
    float field_84 = 19.6f;         // +0x84 NOTE: twice the gravity, by the look of it
    float field_88 = 1.0f;          // +0x88
    float field_8C[6] = {-1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f};   // +0x8C
    bool field_A4 = false;          // +0xA4
    float field_A8 = 0.2f;          // +0xA8
    float field_AC = 1500.0f;       // +0xAC
    float field_B0 = 0.9f;          // +0xB0
    bool field_B4 = false;          // +0xB4
    ape::Vec3 field_C0{};           // +0xC0
    ape::Vec3 field_D0{0.0f, -1.0f, 0.0f, 0.0f};   // +0xD0 straight down
    float field_E0 = 0.35f;         // +0xE0
    float field_E4 = 50.0f;         // +0xE4
    float field_E8 = 3.0f;          // +0xE8
    float field_EC = 3.0f;          // +0xEC
    ape::ApeTArray<WheeledVehicleEffectDesc> effects[5];   // +0xF0 (0x14 bytes each)
};

// Wheel descriptions registered by name hash (the vehicle code's file-local
// map 0x01056C00, 4 entries to start with, bucket allocated): a named wheel
// of a definition can be inherited by later wheels.
ape::ApeTSortedMap<WheeledVehicleWheelDesc*>& WheelDescRegistry();
// Deletes every registered wheel description and empties the registry
// (0x00234558; run when the level's entities are unloaded).
void ClearWheelDescRegistry();

} // namespace objects
} // namespace sly
