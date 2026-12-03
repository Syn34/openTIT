// openTIT - Wheeled vehicle definition parts (see WheeledVehicleParts.h).
#include "sly/objects/WheeledVehicleParts.h"

#include "ape/memory/ApeAllocator.h"
#include "ape/xml/ApeXml.h"

#include <cstring>

namespace sly {
namespace objects {

// @func 0x0022CDE4 WheeledVehicleEngineDesc::Parse
void WheeledVehicleEngineDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    (void)root;
    if (!elem)
        return;
    // True when the attribute was given.
    auto read = [elem](uint32_t attr, float& value) {
        return elem->GetFloat(attr, &value, value) == ape::xml::kQuery_Ok;
    };

    read(0x878E8E5Du, minRPM);
    read(0x6AB3212Du, optimalRPM);
    read(0x87225E0Bu, maxRPM);
    read(0xBBBCFC4Eu, maxTorque);
    if (read(0xB9929A14u, field_10))
        field_10 -= maxTorque;
    read(0xEB520DD7u, field_14);
    if (read(0xFE6B4E76u, field_18))
        field_18 -= maxTorque;
    read(0x67090F29u, torqueFactorAtMinRPM);
    read(0x669CDED7u, torqueFactorAtMaxRPM);
    read(0x94A37F18u, resistanceFactorAtMinRPM);
    read(0x0E1B3C68u, resistanceFactorAtOptimalRPM);
    read(0x94374EC6u, resistanceFactorAtMaxRPM);
    read(0xFECDC4C2u, clutchSlipRPM);
    constexpr uint32_t kAttrs34[9] = {0xC1430B1Eu, 0x199012B5u, 0x3C62C907u, 0x5497B0D4u, 0xA2F8435Au,
                                      0x41DDD71Au, 0xE8255C41u, 0xDB0B8253u, 0x4B4910D7u};
    for (int i = 0; i < 9; ++i)
        read(kAttrs34[i], field_34[i]);
    elem->GetBool(0x32376944u, &field_58, field_58);
    read(0x87B7924Cu, field_5C);
    read(0xDD3EA7BAu, field_60);
    read(0xCA98C11Eu, field_64);
}

// @func 0x0022D1E0 WheeledVehicleTransmissionDesc::Parse
void WheeledVehicleTransmissionDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    constexpr uint32_t kElem_Gear = 0x0021518Fu;     // "Gear"
    constexpr uint32_t kAttr_Ratio = 0x04A257EBu;    // "Ratio"
    (void)root;
    if (!elem)
        return;
    elem->GetFloat(0x3EE830CFu, &downshiftRPM, downshiftRPM);
    elem->GetFloat(0x811B15C8u, &upshiftRPM, upshiftRPM);
    elem->GetFloat(0x80C35223u, &clutchDelayTime, clutchDelayTime);
    elem->GetFloat(0x5538433Au, &reverseGearRatio, reverseGearRatio);
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid() || child->GetNameHash() != kElem_Gear)
            continue;
        float ratio = 2.0f;
        child->GetFloat(kAttr_Ratio, &ratio, 2.0f);
        gearRatios.PushBack(ratio);
    }
}

// @func 0x0022A7B0 WheeledVehicleControlsDesc::Parse
void WheeledVehicleControlsDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    constexpr uint32_t kValueAttrs[13] = {0x073FDA26u, 0x828A472Cu, 0x830581A9u, 0x656C2768u, 0x8CAF155Eu,
                                          0xB12704BBu, 0x20541870u, 0x800468F9u, 0xE71A7685u, 0xC5998708u,
                                          0x6F1FE90Fu, 0x78B2E37Fu, 0xE627F803u};
    constexpr uint32_t kFlagAttrs[4] = {0x11DF5AF3u, 0xAF71B899u, 0xE36D9B92u, 0xCBEB973Fu};
    constexpr uint32_t kValue38Attrs[3] = {0x2F0F9838u, 0x1C738971u, 0x5D88B981u};
    (void)root;
    if (!elem)
        return;
    for (int i = 0; i < 13; ++i) {
        // The two values after +0x0C fall back to it.
        const float fallback = (i == 4 || i == 5) ? values[3] : values[i];
        elem->GetFloat(kValueAttrs[i], &values[i], fallback);
    }
    for (int i = 0; i < 4; ++i)
        elem->GetBool(kFlagAttrs[i], &flags[i], flags[i]);
    for (int i = 0; i < 3; ++i)
        elem->GetFloat(kValue38Attrs[i], &values38[i], values38[i]);
    elem->GetBool(0x4587F608u, &flag44, flag44);
    if (values[2] > 1.0f)
        values[2] = 1.0f;
    if (values[2] < 0.0f)
        values[2] = 0.0f;
}

// @func 0x00229F70 WheeledVehicleEffectDesc::Parse
void WheeledVehicleEffectDesc::Parse(ape::xml::XmlElement* elem)
{
    constexpr uint32_t kAttr_Offset = 0x8ACA5893u;   // "Offset"
    constexpr uint32_t kAttr_Rot = 0x00013DB7u;      // "Rot"
    if (!elem)
        return;
    elem->GetHash(0xFE6BD5D7u, &field_20, field_20);
    float o[3] = {offset.x, offset.y, offset.z};
    elem->GetVec3(kAttr_Offset, o, o);
    offset = {o[0], o[1], o[2], offset.pad};
    elem->GetFloat(0x08DD8365u, &field_24, field_24);
    elem->GetFloat(0x12E79A42u, &field_28, field_28);
    elem->GetBool(0x5312BD7Bu, &field_34, field_34);
    elem->GetBool(0x0F59A2ECu, &field_35, field_35);
    elem->GetBool(0x8B8C3D4Bu, &field_36, field_36);
    elem->GetFloat(0x9526986Bu, &field_38, field_38);
    elem->GetFloat(0x0FC125FCu, &field_3C, field_3C);

    // Euler angles (degrees when given) to a quaternion.
    constexpr float kZero[3] = {0.0f, 0.0f, 0.0f};
    float angles[3];
    if (elem->GetVec3(kAttr_Rot, angles, kZero) == ape::xml::kQuery_Ok) {
        for (float& a : angles)
            a *= 0.0174532925f;
    }
    const float hx = angles[0] * 0.5f, hy = angles[1] * 0.5f, hz = angles[2] * 0.5f;
    const float cy = ape::FastCos(hy), cz = ape::FastCos(hz), cx = ape::FastCos(hx);
    const float sy = ape::FastSin(hy), sz = ape::FastSin(hz), sx = ape::FastSin(hx);
    rotation.x = sy * sz * cx + cy * cz * sx;
    rotation.y = cz * sy * cx + cy * sz * sx;
    rotation.z = cy * sz * cx - cz * sy * sx;
    rotation.w = cy * cz * cx - sy * sz * sx;

    elem->GetFloat(0xF7654CCAu, &field_2C, field_2C);
    elem->GetFloat(0xF7654BDCu, &field_30, field_30);
    auto unit = [](float v) {
        const float upper = v < 1.0f ? v : 1.0f;
        return upper > 0.0f ? upper : 0.0f;
    };
    field_2C = unit(field_2C);
    field_30 = unit(field_30);
}

// @func 0x0022A310 WheeledVehicleEffectsDesc::Parse
void WheeledVehicleEffectsDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    constexpr uint32_t kHashAttrs[6] = {0x1B080CD1u, 0x29B8712Au, 0xAEFB8B49u,
                                        0x21EB6449u, 0x6B85440Eu, 0x6350BDB4u};
    constexpr uint32_t kElem_Effect = 0xEDA93D29u;
    (void)root;
    if (!elem)
        return;
    for (int i = 0; i < 6; ++i)
        elem->GetHash(kHashAttrs[i], &hashes[i], hashes[i]);
    elem->GetFloat(0xC4EC7385u, &field_2C, field_2C);
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid() || child->GetNameHash() != kElem_Effect)
            continue;
        WheeledVehicleEffectDesc effect;
        effect.Parse(child);
        effects.PushBack(effect);
    }
}

// @func 0x0022A610 WheeledVehicleEffectsDesc::AppendEffects
void WheeledVehicleEffectsDesc::AppendEffects(ape::ApeTArray<WheeledVehicleEffectDesc>& to,
                                              const ape::ApeTArray<WheeledVehicleEffectDesc>& from,
                                              bool onlyField36)
{
    for (size_t i = 0; i < from.Count(); ++i) {
        const WheeledVehicleEffectDesc& effect = from[i];
        if (onlyField36 && !effect.field_36)
            continue;
        to.PushBack(effect);
    }
}

// @func 0x00229CC4 WheeledVehicleSoundsDesc::Parse
void WheeledVehicleSoundsDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem)
{
    constexpr uint32_t kValue38Attrs[5] = {0x37D348F8u, 0x45C73F02u, 0x85FDED67u, 0x459F3B32u, 0x012409E4u};
    constexpr uint32_t kHash24Attrs[5] = {0x79930AF1u, 0x6E695AF2u, 0xA26189D4u, 0x2289ADF9u, 0x228D0181u};
    (void)root;
    if (!elem)
        return;
    for (int i = 0; i < 5; ++i)
        elem->GetFloat(kValue38Attrs[i], &values38[i], values38[i]);
    elem->GetFloat(0x7F549444u, &field_10, field_10);
    elem->GetFloat(0x52CCA2BCu, &field_18, field_18);
    elem->GetFloat(0x9CD41A9Eu, &field_20, field_20);
    elem->GetHash(0x3A15BFABu, &field_00, 0);
    for (int i = 0; i < 5; ++i)
        elem->GetHash(kHash24Attrs[i], &hashes24[i], hashes24[i]);
    elem->GetHash(0x736363FDu, &field_04, field_04);
    elem->GetHash(0x35453DCFu, &field_0C, field_0C);
    elem->GetHash(0x35454047u, &field_14, field_14);
    elem->GetHash(0x73609267u, &field_1C, field_1C);
}

// @func 0x0022AB00 WheeledVehicleWheelDesc::WheeledVehicleWheelDesc
WheeledVehicleWheelDesc::WheeledVehicleWheelDesc() = default;

// @func 0x0022C01C WheeledVehicleWheelDesc::CopyFrom
void WheeledVehicleWheelDesc::CopyFrom(const WheeledVehicleWheelDesc& other)
{
    if (this == &other)
        return;
    auto copyXYZ = [](ape::Vec3& to, const ape::Vec3& from) {
        to.x = from.x;
        to.y = from.y;
        to.z = from.z;
    };
    copyXYZ(field_00, other.field_00);
    copyXYZ(field_10, other.field_10);
    field_20 = other.field_20;
    field_24 = other.field_24;
    field_28 = other.field_28;
    field_29 = other.field_29;
    std::memcpy(field_2C, other.field_2C, 0x1E);   // bytes +0x2C..+0x49
    field_4C = other.field_4C;
    field_50 = other.field_50;
    field_54 = other.field_54;
    field_60 = other.field_60;
    field_64 = other.field_64;
    field_68 = other.field_68;
    field_6C = other.field_6C;
    field_70 = other.field_70;
    field_74 = other.field_74;
    field_78 = other.field_78;
    field_7C = other.field_7C;
    field_80 = other.field_80;
    field_A4 = other.field_A4;
    field_A8 = other.field_A8;
    field_AC = other.field_AC;
    field_B0 = other.field_B0;
    field_B4 = other.field_B4;
    copyXYZ(field_C0, other.field_C0);
    copyXYZ(field_D0, other.field_D0);
    field_E0 = other.field_E0;
    field_E4 = other.field_E4;
    field_E8 = other.field_E8;
    field_EC = other.field_EC;
    for (int i = 0; i < 5; ++i)
        WheeledVehicleEffectsDesc::AppendEffects(effects[i], other.effects[i], false);
}

ape::ApeTSortedMap<WheeledVehicleWheelDesc*>& WheelDescRegistry()
{
    static ape::ApeTSortedMap<WheeledVehicleWheelDesc*> registry(4, ape::GetBucketAllocator());
    return registry;
}

// @func 0x00234558 ClearWheelDescRegistry
void ClearWheelDescRegistry()
{
    ape::ApeTSortedMap<WheeledVehicleWheelDesc*>& registry = WheelDescRegistry();
    auto* entries = registry.Data();
    for (uint16_t i = 0; i < registry.Count(); ++i) {
        delete entries[i].value;
        entries[i].value = nullptr;
    }
    registry.Clear();
}

} // namespace objects
} // namespace sly
