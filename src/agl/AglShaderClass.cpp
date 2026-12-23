// openTIT - Agl shader classes: registry and the base class behaviour.
#include "agl/AglShaderClass.h"

#include "agl/AglResources.h"

#include "ape/core/ApeString.h"

#include <cstring>

namespace agl {

namespace {

// Registered classes (0x010F0BA8, created on first use with room for 512).
ape::ApeTArray<AglShaderClass*>& Registry()
{
    static ape::ApeTArray<AglShaderClass*> registry(0x200);
    return registry;
}

// The game specific class sets can be switched off (0x010C5ABC..0x010C5ABE).
bool g_basicClassesDisabled = false;
bool g_sacClassesDisabled = false;
bool g_slyClassesDisabled = false;

// Classes that were renamed or merged: materials exported with the old
// name hash are drawn by the replacement.
struct ShaderClassAlias {
    uint32_t from;
    uint32_t to;
};
constexpr ShaderClassAlias kAliases[] = {
    { ape::NameHash("SlyParticle"), ape::NameHash("ParticleMaterial") },
    { ape::NameHash("SHO_Particle"), ape::NameHash("ParticleMaterial") },
    { ape::NameHash("SlyShadow"), ape::NameHash("Shadow") },
    { ape::NameHash("Standard"), ape::NameHash("Diffuse") },
};

void RegisterList(AglShaderClass* const* list)
{
    for (; *list; ++list)
        RegisterShaderClass(*list);
}

} // namespace

// --- AglShaderClass ---

// The classes are static objects. The console reserved room for two
// techniques here; the array is left empty so that nothing is allocated
// before the memory system is up (it grows on the first AddTechnique).
AglShaderClass::AglShaderClass(const char* className)
    : m_name(className), m_nameHash(ape::HashNameNoCase(className))
{
}

// @func 0x007A344C AglShaderClass::~AglShaderClass
// @func 0x007A34A4 AglShaderClass::~AglShaderClass (deleting)
// Only the technique list's storage is released: the techniques themselves
// live as long as the program (the classes are static objects).
AglShaderClass::~AglShaderClass() = default;

// @func 0x007A349C AglShaderClass::SetupMaterial
bool AglShaderClass::SetupMaterial(AglMaterial* /*material*/, const AglMaterialDesc* /*desc*/)
{
    return true;
}

// @func 0x007A3518 AglShaderClass::SelectTechnique
AglTechnique* AglShaderClass::SelectTechnique(AglMaterial* /*material*/, AglRenderItem* /*item*/)
{
    return m_techniques[0];
}

// --- AglMaterialDesc ---

uint32_t AglMaterialDesc::ParamBits(int index) const
{
    uint32_t bits;
    std::memcpy(&bits, &params[index], sizeof(bits));
    return bits;
}

// --- AglTechnique ---

AglTechnique::~AglTechnique() = default;

void AglTechnique::BeginMaterial(AglMaterial* /*material*/)
{
}

void AglTechnique::Draw(AglRenderItem* /*item*/)
{
}

void AglTechnique::End(AglMaterial* /*material*/)
{
}

// --- registry ---

// @func 0x0050AFEC AglShaderClass::Register
bool RegisterShaderClass(AglShaderClass* shaderClass)
{
    shaderClass->CreateTechniques();
    Registry().PushBack(shaderClass);
    shaderClass->SetRegistered();
    return true;
}

bool AreSlyShadersDisabled()
{
    return g_slyClassesDisabled;
}

void SetShaderClassSetsDisabled(bool basic, bool sac, bool sly)
{
    g_basicClassesDisabled = basic;
    g_sacClassesDisabled = sac;
    g_slyClassesDisabled = sly;
}

// @func 0x0050B138 AglShaderClass::RegisterAll
bool RegisterShaderClasses()
{
    // NOTE: the console also pointed a global (0x00F66FB0) into default
    // texture 2 here; nothing in Agl reads it.
    RegisterList(GetCoreShaderClasses());
    if (!g_basicClassesDisabled)
        RegisterList(GetBasicShaderClasses());
    if (!g_sacClassesDisabled)
        RegisterList(GetSacShaderClasses());
    if (!g_slyClassesDisabled)
        RegisterList(GetSlyShaderClasses());
    return true;
}

void AglShaderClass::ReleaseTechniques()
{
    for (uint32_t i = 0; i < m_techniques.Count(); ++i)
        delete m_techniques[i];
    m_techniques.Clear(true);
    m_registered = false;
}

namespace {
void ResetShaderClasses()
{
    for (AglShaderClass* const* list : { GetUnlistedShaderClasses(), GetCoreShaderClasses(), GetBasicShaderClasses(), GetSacShaderClasses(),
                                          GetSlyShaderClasses() }) {
        for (; *list; ++list)
            (*list)->ReleaseTechniques();
    }
    // The thermal vision registers a class of its own.
    for (uint32_t i = 0; i < Registry().Count(); ++i)
        Registry()[i]->ReleaseTechniques();
    Registry().Clear(true);
}
} // namespace

// @func 0x005D9810 InitShaderClassStatics
// The console's static constructor gives each of the 63 built-in classes its name,
// name hash and an empty technique array (room for two). The port's class objects
// are built by C++; this returns them to that state.
void InitShaderClassStatics()
{
    ResetShaderClasses();
}

// @func 0x005D8E50 ShutdownShaderClassStatics
// The matching static destructor: releases each class's technique array.
void ShutdownShaderClassStatics()
{
    ResetShaderClasses();
}

// @func 0x004FE990 AglShaderClass::Find
AglShaderClass* FindShaderClass(uint32_t nameHash)
{
    for (AglShaderClass* shaderClass : Registry()) {
        if (shaderClass->GetNameHash() == nameHash)
            return shaderClass;
    }
    for (const ShaderClassAlias& alias : kAliases) {
        if (alias.from == nameHash)
            return FindShaderClass(alias.to);
    }
    return nullptr;
}

// @func 0x004FEBD0 GetShaderClass
AglShaderClass* GetShaderClass(uint32_t nameHash)
{
    return FindShaderClass(nameHash);
}

// --- selection helpers ---

bool IsSkinned(const AglRenderItem* item)
{
    return item->geometry->skinMatrices != nullptr;
}

bool IsLit(const AglRenderItem* item)
{
    return (item->material->flags & AglMaterial::kFlag_Lit) && item->lights;
}

} // namespace agl
