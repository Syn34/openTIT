// openTIT - Game helpers for world objects (0x004A5854-0x004A5C20,
// 0x004AFCB4, 0x004B00EC): material lookup on geometry, render LOD and
// name search over an object hierarchy.
#pragma once

#include "ape/math/ApeMath.h"

#include <cstdint>

namespace ape::world { class ApeObj; }
namespace agl { class AglMaterial; }

namespace sly {

// PC: something a level refers to is not there. Logged once per thing, with
// its name (or its hash when only that is known) and what asked for it.
void LogMissing(const char* what, const char* name, uint32_t hash, const char* user);


// Material with name hash 'materialHash' used by any LOD of a geometry
// instance (searched in LOD then part order), or null.
agl::AglMaterial* FindGeomMaterial(ape::world::ApeObj* geom, uint32_t materialHash);
// Same, also searching the geometry instances below 'object' depth first.
agl::AglMaterial* FindMaterialInHierarchy(ape::world::ApeObj* object, uint32_t materialHash);
// Every material of the object's geometry passes the depth test (depth
// function "always"), e.g. for objects drawn on top of the scene.
void SetGeomDepthAlways(ape::world::ApeObj* geom);
// Sets `flags` (AglMaterial::Flags) on every material of the geometry.
void MarkGeomMaterials(ape::world::ApeObj* geom, uint8_t flags);
// Tints every material of a geometry (their first colour constant).
void SetGeomColor(ape::world::ApeObj* geom, const uint8_t color[4]);
// Stores the bits `value` in shader constant `constant` of the materials drawn
// by the shader class `technique`.
void SetGeomTechniqueConstant(ape::world::ApeObj* geom, uint32_t technique, uint32_t constant, uint32_t value);
// Render LOD of a render object and all of its descendants.
void SetHierarchyLod(ape::world::ApeObj* object, uint32_t lod);
// The object itself or its first descendant named 'nameHash' (objects
// without a cached hash are compared by their hashed name), or null.
ape::world::ApeObj* FindInHierarchy(ape::world::ApeObj* object, uint32_t nameHash);
// The first object of the tree starting at `object` (the object itself,
// then its later siblings, then its children, depth first) whose definition
// has the animation name hash `animHash`; null if none (0x00280A0C, used by
// the AeSpline component). Every object visited must have a definition.
ape::world::ApeObj* FindByDefAnimHash(ape::world::ApeObj* object, uint32_t animHash);

// Screen position (0..1, y down; z 0) of a world position in the main view.
ape::Vec3 WorldToScreenPoint(const ape::Vec3& position);
// World point at view depth `distance` from the main view's camera through screen
// position `screen` (0..1).
ape::Vec3 ScreenToWorldPoint(const float screen[2], float distance);

} // namespace sly
