# ape/world notes (world object layer, range 0x00578000-0x005B0000)

Work log, oldest entries first: the "TODO", "stub" and "not ported" remarks below were true when written; that work is finished.

## Layout
* `ApeBase.h/.cpp`: shared base of definitions and instances (console vtable 0x00B242B8):
  16-bit reference count, 6-bit type, unique id (counter 0x01164CD0), tag block pointer.
  Also the world constants (unit scale, zero, empty sphere, identity).
* `ApeDef.h/.cpp`: `ApeDef` (vtable 0x00B246B0), `ApeTDefList<T>` (per-type pool +
  load callback + name map, the static blocks at 0x00F8F12C..0x00F8F140), `FindDef`,
  `FindInstance`/`FindObject`/`FindGeomInstance`, deferred destruction hook.
* `ApeDefTypes.h/.cpp`: geometry (0x00B246D8), light (0x00B24700), camera (0x00B247B8),
  emitter (0x00B247E0, partial), point (0x00B24808) and spline (0x00B24830) definitions and
  their chunk handlers.
* `ApeObj.h/.cpp`: `ApeObj` (vtable 0x00B24610): transforms, dirty-root list (0x0116BD00),
  hierarchy, world update, bounds.
* `ApeInstances.h/.cpp`: `ApeRenderObj` (0x00B24660) and the instance types (geometry
  0x00B24858, light 0x00B248A8, emitter 0x00B248F8, camera 0x00B24948, point 0x00B24998,
  spline 0x00B249E8), `ApeTInstanceList<T>` (0x00F8F144..0x00F8F158), instance chunk handlers.
* `ApeSkeleton.h/.cpp`: skeleton definitions ("numBones") and posed skeletons.
* `ApeLocators.cpp`: definition locators ("numLocators"); the definition field at 0x6C.
* `ApeRegions.h/.cpp`: visibility regions ("numRegions") and quads ("numQuads").
* `ApeRenderNode.h/.cpp`: the per-object node table at 0x01194598.
* `ApeWorldMath.h/.cpp`, `ApeWorldHooks.h`: small geometry queries; renderer hooks.

## Identifications / uncertainties
* The table at 0x01194598 is created by `ApeProceduralMatrixAnimMgr::Create` (0x0059541C:
  512 nodes of 0xA0 bytes + 512 bounds entries of 0x20, plus a 0x70-byte element pool used for
  the node blocks at +0x84/+0x88). It is kept under the neutral name "render node table"
  (`ApeRenderNode`), because nodes also carry the culling sphere. It is most likely the ProcAnim
  manager's per-object animation state; rename once ProcAnim is ported.
* Object flag 0x4000 (`kObjFlag_4000`): when set, UpdateWorld uses the inverse of the local
  matrix (camera style). Flag 0x0100 selects the animated-bones bounds path.
* Transform byte 0x0A9: 0x04 inherit parent scale, 0x08 scale translation + normalise parent,
  0x10 follow parent position only (decoded from the disassembly; Ghidra truncated it).
* `ApeObj::UpdateWorld` (0x0057EE00) and `UpdateWorldFromParent` (0x0057E260) were decoded
  from the disassembly (Ghidra stopped at Cell `lvlx` instructions).
* Type 0x13 (`kObjType_HierarchyRoot`): AttachChild stops climbing at it; class unknown.
* Reader flag 0x04 is treated as "reload" (quad list / spline definitions keep existing data).
* `LoadSplineDefPointsChunk` reproduces a console quirk: re-initialising a closed spline passes
  count + 1 to `ApeSpline::Init`, which adds the closing point again.
* `LoadRegionChunk` keeps the read nameHash (the console computes the name hash and overwrites it).
* Region test uses `AabbContainsBox` (0x00557430) as named by the math module.

## Requests for other modules
* `ApeBase` (0x00558A48/0x00558B84/0x00558CE8 dtors, 0x00558F34 empty Release, 0x00558E24 tag
  share) releases its tag block; tags live in `ApeTags.h/.cpp` (TAG2 chunks, ApeTagData,
  ApeTagBlock, the tag cache). The older 'ATAG' form (0x00563808/0x00563368) is read by AtagChunkHandler.
* `ApeRegionSet` is now an ApeBase class (type 0x12, 0x0057711C..0x00577520) with the object
  mask and camera visibility queries; `BuildRegionVolume`/`BuildBoxPlanes` (0x00576F28/
  0x00576BD8) build oriented regions (plane order of the vector routine is a guess).
* `ApeScene.h/.cpp`: scene slot table, construction/destruction (0x00586440..0x00586744) and
  `CreateScene` (0x005903F4); the scene virtuals (0x00586xxx-0x0059AF54) are still open.
* Region volume builder 0x00576F28 (scene module) is a local stub (`BuildRegionVolume`) that only
  fills the bounds.
* Renderer: mesh lookups/refs, light links, particle systems and the deferred destruction queue
  (0x005082F4) are reached through `g_worldRenderHooks` / `g_deferredDestroy`.
* The spline definitions use `ape/spline/ApeSpline.h` (Init, ComputeLength, GetBounds,
  Evaluate*, FindClosestParam, GetFlag/IsClosed/GetPoint).
* Duplicates outside the range tagged here because they are the same class: 0x007A9964
  (ApeObj::OnBoundsChanged copy). Not tagged: 0x007A9F38 (identical to ApeObj dtor, used by
  the point instance vtable), 0x007A9A1C (render object GetSkeleton), 0x007A99F8.

## Not done in the range
* 0x005784E8.. area: 0x005786C0 (segment vs plane set clip, initial values look odd),
  0x00578868-0x0057CE08 (render node/vis-slot maintenance, ProcAnim node setup 0x0057BEE0).
* ProcAnim proper (0x005922A8-0x00598E60): parameter parser 0x00592DA8 reads the tag blocks
  ("%sPosPingPong", "%sPosAmplitude", ...), the build 0x005947D0 and update code are large
  vector routines. Needs the tag block port first.
* Level/scene orchestration 0x0058AC70-0x00591A30, 0x005964B4.. (load sequence calling the
  per-type setup functions), light list 0x01194EC0 (0x005965BC), light linking
  0x00581D48/0x00582848/0x00582A84, vis table 0x01193004 (0x0057A1D8, 0x0057A46C, 0x00582F3C).
* Emitter definition particle setup 0x0059D360/0x0059D578/0x0059D6BC/0x0059DB28/0x0058E140,
  light instance construction 0x005A2528/0x005A2BA8, instance clone functions (0x005A089C...),
  light/emitter/camera instance load handlers (implemented generically, untagged).
* 0x005A9914/0x005A9AA8 (ProcAnim candidate collection), point instance table 0x0119458C
  (0x005A8BA8, 0x005A8BE4, 0x005A8C30), 0x005A9B48.. to the end of the range (render passes:
  "Reflection", "TextureWarp", "Outline", "LineOutline").
* Skeleton debug dump 0x00584160/0x00583FBC (stripped prints only).

## Scene loading and world start-up (agent1, pass 3)
* `ApeScene.cpp`: LoadSceneFile (0x005904EC), FinishSceneLoad (0x005964B4), DestroyScene
  (0x00596E3C), the load callback every object list runs while a scene file is parsed
  (0x00588E70: phase 0 marks the object with the scene slot, phase 1 adds it to the scene's
  object list) and the ApeBase destruction hook 0x00588F44 (removes a destroyed object from its
  scene). The former `ApeBase::m_tagFlags` is the scene slot (bits 6..9 of the flags word);
  textures and materials carry the same field (`AglRefCounted::sceneSlot`). The scene keeps
  `ApeSceneObject {object, release}` entries because the port has no common base for
  ApeBase and the Agl resources (on the console they share one: same unique id counter, same
  flags word layout).
* CreateScene disables Agl deferred destruction (0x010DDC90) and FinishSceneLoad enables it
  again. 0x0116BD05 is set while DestroyScene releases objects (readers not ported).
* `ApeSceneSetup.cpp`: the FinishSceneLoad passes. Done: world transform updates (0x00588FFC,
  0x0058F118), light grid (0x0058FD50, grid = 128x128 around the local lights' centre, at
  least covering them), global ambient/directional light (0x00590DA0, `g_sceneLighting`,
  EngineConfig block 0x010C5AD0 on the console), dynamic objects (0x00590FEC, 0x00591178),
  empty geometry hiding (0x0058F8C4, through two new mesh hooks), object lighting
  (0x0058FADC). TODO stubs: render nodes 0x0058EA70 (instance batching 0x00595968 is now
  ported, ApeInstanceBatches.h),
  ProcAnim manager create/destroy/update (0x0059541C, 0x00596770, 0x00596A8C), light list
  0x00591A30/0x005965BC, light links 0x00583518/0x005832FC, views 0x005908A0, shadow bounds
  0x0058DBE8.
* `ApeLightInstance::m_lightType` (+0x170): 0 ambient, 1 directional, 2 local (inferred).
* Instance creation/cloning (ApeInstances.cpp): CreateGeomInstance 0x005A05E8,
  CreateCameraInstance 0x005A59AC, CreatePointInstance 0x005A68EC and `ApeObj::Clone` (console
  slot 14) for geometry 0x005A089C, camera 0x005A5B28 and point 0x005A6B28 instances. Clone
  flags: 1 children, 2 own definition copy, 4 (emitters), 8 no ProcAnim registration, 0x10
  (lights) skip light construction. Light 0x005A2E50 / emitter 0x005A42D0 / spline
  0x005A7E80 clones and their creators (0x005A2BA8, 0x005A3FFC, 0x005A7CB4) are open; the
  light construction 0x005A2528 is the light animation set-up (tags "IntensityOffset",
  "IntensityAmplitude", "IntensityPeriod", "IntensityRandomStart", parsed by 0x00591410).
* `ApeWorldInit.cpp`: InitWorld 0x00588828 and the twelve per-type start-up functions (pool
  sizes from EngineConfig +0x168..+0x182, new 16-bit fields; chunk ids GEOB/GEOH/GLOD,
  LITB/LITH, EMIT/EMIH, CAMC/CAMH, SPDS/SPDH/SPDP, PNDC/PNDH, GINS/GINH + SKEL/SKHD/BONS,
  LINS/LINH, EINS/EINH, CAMI/CMIH, PNTC/PNTH, SPIS/SPIH, regions "PVS "/PVSH/PVSR, occluder
  quads OCCP/OCCH/OCCV/OCHT/OCFT/OCNT, locators LOCA/LCRH/LCRD). SystemInit flag 2 runs it
  (flag 4 is the Agl init 0x0050F520). The emitter definition chunk 0x0059DB28 is a skipping
  stub (particle systems); the GPU parts of InitWorld (0x00586DB4, 0x00586BF4, 0x00586B3C)
  are stubs. InitWorldShadowMaps 0x005868D0 creates the sun's shadow settings
  (agl::AglSunShadowSettings, two cascades sharing a 1024x2048 depth target) and installs them
  as the render hook.
* The scene virtuals (vtables 0x00B24728/0x00B24770) are the SPU render job set-up
  (0x005894F8 copies the view into the job block 0x0117E280, 0x00589BC8 walks the
  visibility table, 0x00599804/0x00599FA8 wait on SPU job counters): console specific.
* Per-frame `UpdateWorld` (0x005988C8, once per frame of the clock 0x011DE094, whose frame
  number field +0x00 was added to `FrameClock`): ProcAnim advance/apply (0x0059845C,
  0x005981D4) and light animation (0x00597158) are TODO stubs.
* Instance virtuals added: geometry SetBoundingRadius 0x005A14A0 (draw distance = last LOD
  distance + definition radius) and slot 15 0x005A0BCC; light SetDef 0x005A2FDC (copies type,
  colour, model, intensity squared, priority, attenuation; type 3 without definition) and
  slot 15 0x005A30CC; camera SetDef 0x005A5C28 (fov +0x154, local transform from the
  definition) and slot 15 0x005A5DC0. The skeleton dump 0x00584160 they call is a stub.
  Still open: geometry/light/spline destructors (visibility table 0x01193004 upkeep),
  emitter SetDef/slot 15 (particle system), spline slot 9.
* Level scene helpers (ApeLevelScene.cpp): 0x004F04D4 loads the level's scene files with
  their world offsets, 0x004F2FC0 finishes the scene (camera set-up 0x005A5130 is a stub).

## agent2: draw record tables
* `ApeVisTable.h/.cpp`: the instance draw records (0x01193004, 0x80 bytes, geometry from the
  front 0x01193008, emitters from the back 0x0119300A): AllocVisRecord 0x0057A53C,
  LinkVisRecord 0x0057A46C (render node +0x90, renamed `visRecord`), MoveVisRecord 0x0057A1D8,
  `ApeRenderObj::SyncVisRecord` 0x00582F3C, geometry/emitter destructors 0x005A0158/0x005A3DC0.
  Light records (0x011945A0, 0x40 bytes; local lights front 0x011945A4, others back
  0x011945A6): MoveLightRecord 0x005A2024, light destructor 0x005A21B4. Light record
  allocation (light instance set-up 0x005A2528/0x005A2BA8) and the callers of AllocVisRecord
  (OnBoundsChanged 0x005A0CD4/0x005A46FC via 0x00579C50) are not ported. Both tables are
  created on first use (EngineConfig +0x154 records).

## agent2: render passes
* `ApeRenderPasses.*`: the instance render pass table (0x01194ED8, 200-byte records; only one
  fits before the count at 0x01194FA0) with its per-frame view banks (0x01194FB0), cleared by
  0x005AC64C; ForEachPassView 0x005AC470; the camera instance list (0x01193088) cleared by
  0x005A5864. The pass creator 0x005A9DB0 ("Reflection"/"TextureWarp") is not ported.

## agent2: pass 6
* Emitter definition destructor 0x0059D360/0x0059D4DC (render hooks releaseParticleDef /
  releaseParticleBuffer; `AglEmitProperties::Release` 0x005003F4 and its full destructor
  0x004FFA98 in agl).
* Spline instances: constructor 0x005A74A8 takes a property record (ApeSplineProperty is now
  laid out: world transform, bounds, spline, points, owner, count, kind, flags), destructor
  0x005A7680/0x005A77A4, SyncProperty 0x005A782C, OnBoundsChanged 0x005A79A4, SetKind
  0x005A7B38, CreateSplineInstance 0x005A7CB4, Clone 0x005A7E80, ApeSplineDef::Clone 0x0059F248
  (ApeSpline::CopyFrom). CreateLightInstance 0x005A2BA8 (light clone 0x005A2E50 still needs the
  light set-up 0x005A2528). AddHierarchyToScene 0x0058E990.

## Draw records and end of frame (worker C, round 3)
* `UpdateProcAnims` 0x00596A8C is complete: phases 0/2 update emitters, refresh the queued draw records
  (`FlushVisRecordUpdates`, queue 0x0116BD08 with object flag 0x0200 `kObjFlag_VisQueued`), skin the
  queued skeletons and collect the visible objects of the dynamic list (last to first) into
  `GetVisibleDynamicObjectList` (0x011944D8); phases 1/2 advance EngineConfig +0x60 (= `g_lightChangeStamp`).
* `FillVisRecord` 0x00579C50: `ApeVisRecord` fields are named (bounds, half extents, region mask, draw
  distance, near fade, LOD distances, flags `kVisRecord_*`, light link / light group mask / shadow mesh /
  shadow cull distance, which the console keeps in the fourth lanes of the matrix rows).
* Geometry / emitter `OnBoundsChanged` 0x005A0CD4 / 0x005A46FC: immediate refresh while a scene loads
  (`IsSceneLoading`, 0x0119300E), queued otherwise, then the base render node update.
* `ApeEmitterInstance::SetCullList` 0x005A4890 (`ApeEmitterCull.h`: the game's cull box set; the volumes
  at +8 go to the emitter's `SetCullVolumes`).

## Visibility walks, per-view draw, projectors (worker C, round 12)
* `ApeVisibility.h/.cpp`: the scene's per-view draw `ApeScene::DrawView` (slot 14, 0x00598B3C) and the level
  scene's (0x0059AD20: base draw, shadow caster record choice + `UpdateShadowCasters`, decal draws). The scene
  virtual slots are named now: 2 BuildVisibilityContext (0x005894F8), 3 CullGeometry (0x00589BC8), 4/8
  WaitFor*Jobs, 5 DrawVisibleGeometry, 6 UpdateGeometryLights, 7 CullEmitters (0x0058B4B8), 9 UpdateEmitterLights
  (0x0058C8D8). The level scene versions (0x005996BC, 0x00599E40, 0x00599D14, 0x0059A008) pick SPU jobs on the
  console; the PC always takes the base CPU walks. Not ported: level slot 2 0x00599154 (alternate shadow record
  list for job walks), level slot 5 0x00599864 (SPU draw jobs + outline queue), base slot 12 0x0058D6E0.
* The walk: dynamic records skipped, region mask, draw distance (zoomed), flags 3, frustum sphere then box,
  occluder volumes (BuildOccluderVolumes 0x005792F0: the nearest on-screen occluder quads, at most 64; for
  a reflection view quads between the camera and the mirror are skipped), LOD + near/far fade, then the
  decal projector receivers. Output entries are `ApeVisibleDraw` (+0x04 is the record, +0x0A upper bits
  `kVisibleDraw_*`).
* 0x01193088 is the level's particle cull box list (`ApeEmitterCullList` = `ApeLevelCullBoxes`, selection
  0x005843C0), not a camera instance list; its producer is not ported.
* `ApeProjectors.h/.cpp`: projector pool 0x011950A0 (alloc 0x005ACF90, release 0x005AD0A0, swap remove
  0x007A9530), per-frame queue (submit 0x005AC840, max 12; snapshot 0x005ACDE4), frame records 0x01195120 with
  receivers, decal draw records (0x0059AB34 / 0x0059A84C / 0x00572D20). The decal SPU job (0x0056F2C8, an
  embedded 150 KB SPU image writing the draw's command block) runs on the CPU as BuildDecalGeometry: receiver
  submeshes reaching the projector frustum become `ApeDecalPiece`s (skinned receivers left out; the decal
  program's constant registers 0..7 are the port's choice).
* `ApeProjectedLights.h/.cpp`: the passes run by DrawWorldAfterInstances: projected light textures
  (0x005754E0; deferred: the projector box marks the stencil, outside 0x00574370 / inside 0x00573600 marking,
  then a lighting pass reading the eye depth image) and decals (0x0057328C with 0x00572908 / 0x00572728).
  0x0116BE80 (screen texture space -> clip) is assumed to be the inverse of the projector bias.
* Reflection pass creator 0x005A9DB0 + 0x005AC7AC (`CreateReflectionPass`/`CreateInstancePass`);
  SetupInstancePasses (0x004F23C4, ape/level) gives reflection-tagged instances their pass.
* `ApeInstanceBatches.h/.cpp`: instance batching (0x00595968, candidate test 0x0059578C) and the batch
  renderer 0x00575D18 (the "projected lights" pass of earlier notes; called through 0x00576BB4).
* `ApeProcAnim.h/.cpp`: the procedural animation record is the render node (0xA0 bytes): frame at 0x00,
  inline channel block at 0x40, rotation/translation channels at 0x80/0x84, spline part (`ApeSplineAnim`,
  0x70-byte pool block) at 0x88, driven transform at 0x8C, root 0x98, flags 0x9C. The render node table IS
  the ApeProceduralMatrixAnimMgr's table (0x01194EC4: table, block pool, update mask bit): only animated
  objects get nodes (Create 0x0059541C collects the visible tagged geometry hierarchies, RegisterProcAnims
  0x005A0394 adds copies). Ported: tag parsers (0x00593DA8 / 0x00593630 / 0x00592DA8 / 0x00592890; keys
  "{X,Y,Z}Angle*", "{X,Y,Z}Pos*", FollowPath: Path/StartTime/Duration/Delay, LinkRadius, UpdateOffscreen,
  Disabled), build 0x005947D0, spline advance 0x0057BA40 (+0x0057A770 / 0x0057AF20), hierarchy refreshes
  0x005922A8 / 0x00597814, Advance 0x0059845C / Apply 0x005981D4 (+0x00597C9C), Destroy 0x00596770.
  The SPU job of Advance is not in the PPU binary: the PC Advance culls groups like the animated lights
  (same radius fields in ApeRenderNodeBounds) and queues them for Apply's PPU path.
