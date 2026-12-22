// openTIT - Scene set-up: the passes FinishSceneLoad runs over the objects of
// a freshly loaded scene (world transforms, region masks, the light grid,
// the global lights, dynamic objects) and their counterparts used while the
// game runs.
#pragma once

#include "ape/math/ApeBounds.h"
#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"

#include <cstdint>

namespace ape::world {

class ApeObj;
class ApeScene;

// Global light colours taken from the level's ambient and directional
// light instances (0x010C5AD0 ambient, 0x010C5AE0 directional colour,
// 0x010C5AF0 direction; on the console these live in the engine
// configuration block).
struct ApeSceneLighting {
    Vec3 ambient = {0.0f, 0.0f, 0.0f, 0.0f};
    Vec3 directionalColor = {1.0f, 0.0f, 0.0f, 0.0f};
    Vec3 directionalDir = {1.0f, 0.0f, 0.0f, 0.0f};
};
extern ApeSceneLighting g_sceneLighting;

// Bounds reset by every scene load (0x01194530); NOTE: its readers are not
// ported.
extern Aabb g_sceneObjectBounds;

// Brings world transforms up to date. With `allInstances` every dirty root
// geometry, light and emitter instance is updated; otherwise the queued
// dirty roots are processed and the queue is emptied.
void UpdateWorldTransforms(bool allInstances);
// Updates every root instance's world transform and the region masks of
// the renderable ones (end of a scene load).
void UpdateAllInstanceWorlds();
// Fits the light grid around the level's local lights.
void ComputeLightGrid();
// Takes the global ambient and directional light from the light instances.
void UpdateSceneLighting();
// The x/z extent of the visible opaque geometry of the draw table (y fixed
// to [-1, 10]) is set by FinishSceneBounds at the end of a scene load into
// the world shadow state (WorldShadowState::worldBounds, 0x0118E0B0), where
// the shadow cascades read it.
// Empties g_sceneObjectBounds.
void ResetSceneObjectBounds();
// Puts dynamic geometry/emitter instances (and with `recurse` their
// children) into the dynamic object list.
void AddToDynamicObjects(ApeObj* obj, bool recurse);
// AddToDynamicObjects for every emitter and geometry instance.
void CollectDynamicObjects();

// Per-frame world update, once per clock frame: procedural animations,
// animated lights, then the queued world transforms. 'dt' is the frame
// time in seconds.
void UpdateWorld(float dt);
// Pass masks read by the emitter and light updates and the renderer, all
// set together (0x00599024). NOTE: the bit meanings are unknown; the game
// shell sets 0xFF in play and 2 under the menus.
void SetUpdateMasks(uint8_t mask);
struct WorldUpdateMasks {
    uint8_t field_1194550 = 0;   // 0x01194550 NOTE: reader not identified
    // 0x01194570: emitter definitions update when bit (definition +0x78,
    // 1 for dynamic instances) is set (0x005902B8); the shell's 2 keeps
    // only the dynamic ones running under the menus.
    uint8_t emitterClasses = 0xFF;
    uint8_t render = 0xFF;       // 0x010DDA70
};
const WorldUpdateMasks& GetUpdateMasks();
// Frame time of the last world update (0x01194560; also copied to the
// renderer's animation time step 0x010DD5A8).
float GetWorldFrameTime();

// Per-frame procedural animation update (phase as for agl::EndFrame).
void UpdateProcAnims(int phase);
// Visible objects of the dynamic object list, collected by UpdateProcAnims
// (0x011944D8).
ApeTArray<ApeObj*>& GetVisibleDynamicObjectList();
// Procedural animation manager and animated light list of the level
// (0x01194EC4, 0x01194ED0; the light list lives in ApeLightAnim.cpp).
void CreateProcAnimManager();
void DestroyProcAnimManager();
void ReleaseLightList();
// Procedural animation and light animation steps of UpdateWorld.
void AdvanceProcAnims(float dt);
void ApplyProcAnims(float dt);
void UpdateLightAnimations(float dt);

// Builds the level's particle cull boxes from its tagged point instances
// (end of a level load).
void BuildLevelCullBoxes();

// Geometry instances of a definition take over the settings and children
// of the instance named after the definition (scene load).
void ApplyInstanceTemplates(ApeScene* scene);
// Per-object preparation of a loaded hierarchy (see ApeSceneSetup.cpp).
void PrepareSceneHierarchy(ApeScene* scene, ApeObj* obj);
void BuildInstanceBatches();
void SetupLightList();
void HideEmptyGeometry();
void SetupObjectLighting();
void SetupSceneViews();
void FinishSceneBounds(ApeScene* scene);
void ReleaseInstanceBatches();

} // namespace ape::world
