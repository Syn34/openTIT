// openTIT - Scenes: the containers a level's scene files are loaded into.
//
// A scene owns the objects created while its files are parsed (the loaded
// object list), an object table, an optional string pool and, for the main
// scene, the level's region set. Up to eight scenes are registered in a
// global slot table.
//
// Loading (LoadSceneFile), the post-load set-up (FinishSceneLoad) and
// destruction are ported, and so is the per-view draw (ApeVisibility.cpp);
// the query virtual (slot 12) of the scene classes (console vtables
// 0x00B24728 and 0x00B24770) is not.
#pragma once

#include "ape/memory/ApeTArray.h"
#include "ape/world/ApeShadowCasters.h"

#include <cstdint>

namespace ape {
class ApeStringPool;
}

namespace ape::world {

class ApeObj;
class ApeRenderObj;
struct ApeVisRecord;

// An object a scene owns: everything created while its files were loaded
// (definitions, instances, textures, materials). The console keeps plain
// pointers to objects with a common base whose virtual slot 2 releases
// them; here the release function is stored with the pointer.
struct ApeSceneObject {
    void* object;
    void (*release)(void* object, bool clearSlot);
};

enum ApeSceneCreateFlags : uint32_t {
    kSceneCreate_OwnsRegions = 0x01,   // creates (and later releases) the level region set
    kSceneCreate_02          = 0x02,   // NOTE: clears scene flag 0x20; meaning unknown
    kSceneCreate_04          = 0x04,   // NOTE: sets scene flag 0x10; meaning unknown
};

class ApeScene {
public:
    static constexpr int kMaxScenes = 8;

    explicit ApeScene(uint32_t createFlags);
    virtual ~ApeScene();

    ApeScene(const ApeScene&) = delete;
    ApeScene& operator=(const ApeScene&) = delete;

    // The per-view draw (ApeVisibility.cpp). Slot 2: fills the geometry
    // visibility context from the view being drawn.
    virtual void BuildVisibilityContext();
    // Slot 3: the geometry walk (fills the visible geometry list).
    virtual void CullGeometry();
    // Slots 4 and 8: empty in the base scene; the level scene waits there
    // for its geometry / emitter visibility jobs.
    // @func 0x0058AC6C ApeScene::WaitForGeometryJobs
    virtual void WaitForGeometryJobs() {}
    // Slot 5: draws the visible geometry (DrawVisibleObjects).
    virtual void DrawVisibleGeometry();
    // Slot 6: refreshes the lights of the visible geometry.
    virtual void UpdateGeometryLights();
    // Slot 7: the emitter walk (fills the visible emitter list).
    virtual void CullEmitters();
    // @func 0x0058C538 ApeScene::WaitForEmitterJobs
    virtual void WaitForEmitterJobs() {}
    // Slot 9: refreshes the lights of the visible emitters.
    virtual void UpdateEmitterLights();
    // Slot 12: draws the casters of the world's shadow cascades into the
    // shared depth target (ApeShadowCasters.cpp); the level scene replaces
    // it with an empty one (its cascades draw through the shadow settings).
    virtual void RenderShadowCascades();
    // Slot 14: once per render frame, for the view being drawn: visibility,
    // lights and the draws of the visible geometry and emitters.
    virtual void DrawView();

    // Shadow casters (ApeShadowCasters.h/.cpp).
    // Slot 10: tests the draw records of 'count' instances against the
    // cascades of the world's shadow map and queues the casters.
    virtual void GatherShadowCasters(ApeRenderObj* const* objects, uint32_t count);
    // Slot 11: the same for 'count' consecutive draw records.
    virtual void GatherShadowCasters(const ApeVisRecord* records, uint32_t count);
    // Slot 13: the caster test of one group of cascades.
    virtual ApeShadowCasterJob BeginShadowCasterJob(uint32_t cascadesPerJob, uint32_t jobIndex);
    // Slot 15: once per frame for the main view: fits the cascades to
    // 'view' and gathers their casters. The level scene replaces it with an
    // empty one and runs the base version from its own draw.
    virtual void UpdateShadowCasters(agl::AglRenderTarget* view);

    bool OwnsRegions() const { return (m_flags & kFlag_OwnsRegions) != 0; }
    uint8_t GetSlot() const { return m_slot; }
    const char* GetName() const { return m_name; }
    ApeTArray<void*>& LoadedObjects() { return m_loadedObjects; }
    ApeTArray<ApeSceneObject>& Objects() { return m_objects; }

    enum Flags : uint8_t {
        kFlag_10          = 0x10,   // NOTE: from create flag 0x04
        kFlag_20          = 0x20,   // NOTE: set unless create flag 0x02
        kFlag_OwnsRegions = 0x40,
        kFlag_Loading     = 0x80,   // set by CreateScene
    };

protected:
    friend ApeScene* CreateScene(uint32_t createFlags);
    friend bool LoadSceneFile(ApeScene* scene, const char* path, bool flag);
    friend void FinishSceneLoad(ApeScene* scene);
    friend void DestroyScene(ApeScene* scene);
    char m_name[32] = {};               // 0x04 file the scene was loaded from
    ApeTArray<ApeSceneObject> m_objects; // 0x24 (capacity 0x4000)
    uint8_t m_slot = 0;                 // 0x38 1-based index in the scene table, 0 for none
    ApeStringPool* m_strings = nullptr; // 0x3C
    uint8_t m_flags = 0;                // 0x40
    uint8_t m_byte41 = 0xFF;            // 0x41 NOTE: meaning unknown
    ApeTArray<void*> m_loadedObjects;   // 0x44
};

// Adds `object`, its following siblings and all their descendants to the
// scene's object list (each holding a reference) and marks them with the
// scene's slot.
void AddHierarchyToScene(ApeScene* scene, ApeObj* object);

// The level scene class (console vtable 0x00B24770). Its query virtuals are
// not ported.
class ApeLevelScene : public ApeScene {
public:
    using ApeScene::ApeScene;
    // Adds nothing to the scene destructor (the console has its own copy).
    // @func 0x007A9BDC ApeLevelScene::~ApeLevelScene
    // @func 0x007A9D48 ApeLevelScene::~ApeLevelScene (deleting)
    ~ApeLevelScene() override = default;
    // Slots 4 and 8: wait until the scene's visibility jobs are done (the
    // console sleeps 300 us at a time while their counters at 0x0117E200 /
    // 0x0118BF80 are non-zero, when jobs are enabled at 0x00F88944). The PC
    // runs that work synchronously, so there is never anything to wait for.
    // TODO(0x00599804 ApeLevelScene::WaitForGeometryJobs)
    void WaitForGeometryJobs() override {}
    // TODO(0x00599FA8 ApeLevelScene::WaitForEmitterJobs)
    void WaitForEmitterJobs() override {}
    // The walks and light refreshes choose between the SPU jobs and the
    // base versions (ApeVisibility.cpp).
    void BuildVisibilityContext() override;
    void CullGeometry() override;
    void DrawVisibleGeometry() override;
    void UpdateGeometryLights() override;
    void CullEmitters() override;
    void UpdateEmitterLights() override;
    void DrawView() override;
    // @func 0x007A9ECC ApeLevelScene::RenderShadowCascades
    void RenderShadowCascades() override {}
    // The console hands the caster test to SPU jobs; the PC runs it on the
    // CPU, one cascade at a time.
    void GatherShadowCasters(ApeRenderObj* const* objects, uint32_t count) override;
    void GatherShadowCasters(const ApeVisRecord* records, uint32_t count) override;
    ApeShadowCasterJob BeginShadowCasterJob(uint32_t cascadesPerJob, uint32_t jobIndex) override;
    // @func 0x0059AF54 ApeLevelScene::UpdateShadowCasters
    void UpdateShadowCasters(agl::AglRenderTarget*) override {}
};

// Makes objects owned by a scene leave it when they are destroyed (installs
// the ApeBase destruction hook; part of InitWorld).
void InstallSceneObjectHook();
// Creates a level scene and prepares the global load state for parsing its
// files into it.
ApeScene* CreateScene(uint32_t createFlags);
// Registered scene in slot `index` (0..7), or null.
ApeScene* GetScene(int index);
// Number of registered scenes (0x01193080).
int GetSceneCount();
// True while a scene is being created and loaded (0x0119300E).
bool IsSceneLoading();
// Set while the world releases objects in bulk (scene destruction, the
// instances absorbed by the instance batches; 0x0116BD05).
void SetSceneReleasingObjects(bool releasing);
bool IsSceneReleasingObjects();
// Loads the scene file at `path` into `scene` (the texture folder is the
// file's "levels/" prefix). `flag` is passed to the IFF reader as its
// flag bit 0 (NOTE: meaning unknown). False when the file cannot be opened.
bool LoadSceneFile(ApeScene* scene, const char* path, bool flag);
// Sets up the objects loaded into `scene` and ends its load state.
void FinishSceneLoad(ApeScene* scene);
// Destroys `scene` and the objects it owns.
void DestroyScene(ApeScene* scene);

} // namespace ape::world
