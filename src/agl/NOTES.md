# Agl graphics layer: notes for integration

## Layout

* `gpu/` is the backend boundary. `CommandList` records typed commands (the libgcm
  helpers 0x005DF950-0x005E5000 became its methods), `Device` executes them.
  `gl/` is the OpenGL 3.3 backend (needs SDL2, see `platform/Window.h`); `NullDevice`
  validates and counts, and draws nothing (headless runs).
  Console microcode is never run: `gl/GlShaders.cpp` picks a GLSL program by the console
  program's name (exact, approximated or left out; the last two are logged). Programs carry
  a `ProgramInfo` (name, places of the fragment constants) for that.
  `AglStandInPrograms.*` makes up program images when `System\Shaders.Zip` is missing.
  `CgProgram` parses the shipped Cg binary images (.vpo/.fpo).
* `AglTypes.h` / `AglSurface.cpp`: GPU memory blocks, the format and AA tables,
  render surfaces (`AglSurface`, the 0x3C console struct), texture images.
* `AglState.*`: the render state shadow (globals 0x010F1020-0x010F1180) and the
  state functions that use it.
* `AglShader.*`, `AglPostProcShaders.*`: shader loading, caching, fragment constant patching,
  and the shader sets of the post-process passes.
* `AglTexture.*`, `AglResources.*`, `AglDeferred.*`: pooled, reference-counted resources and
  deferred destruction.

## Facts for other modules (please merge where it fits)

* Memory classes 4 and 5 (`ape::kMemClass_HeapA/HeapB`) are the RSX **local** (video)
  memory and the **IO-mapped main** memory. Agl allocates every GPU block with
  `SysAlloc(align, size, 4|5, category)`. The NOTE in `src/ape/memory/ApeMem.h` can be
  updated to say this. (Source: AglMemBlock::Alloc 0x0052F198, AglMemBlock::Free 0x0052EFE0.)
* 0x01164CD0 is a global resource id counter that textures (0x0050A2F0) and render
  surfaces (0x0051AB74) share. Agl keeps its own counters for now.
* 0x0050AFDC (vtable store, 57 callers) is in an exact group with 0x007A0EB4,
  0x007ABB3C... and is not Agl specific, so it is not tagged here.

## Functions outside the Agl range that Agl needs

Untagged equivalents live in `gpu/CgProgram.cpp`, so the owner of these addresses
can tag them or point them at that file:

* 0x005E5E28 GetUCode, 0x005E5E54 GetNamedParameter, 0x005E5F10 GetParameterType,
  0x005E5F20 GetParameterResourceIndex, 0x005E5F28 InitProgram, 0x005E5F38/0x005E5F9C
  Get/SetRegisterCount, 0x005E5FF0 (vertex register count), 0x005E60DC
  GetEmbeddedConstCount, 0x005E610C GetEmbeddedConstOffset (all cellGcmCg* runtime).
* 0x005E5CB0 is called with (ctx, register, floatCount, values). It behaves like
  SetVertexProgramConstants, which is how Agl uses it (`Begin2DPass`).
* 0x005E5914 (records the vertex program load into a sub-buffer) and 0x005E51AC (called at
  the end of the commit-draw-state function with (ctx, 9, stride, table)) are not
  identified. `CommitDrawState` binds vertex streams relative to
  `AglRenderState::vertexBuffer` instead.

## Not done / uncertain

* 0x005E3FA4 (RSX method 0x1E98), 0x005E403C (method 0x1D84), 0x005E4014 and
  0x005E4B24/0x005E4C2C (scaled-transfer setup) are not tagged because their methods are
  not identified. `ResetRenderState` leaves the 0x1E98 write out, with a NOTE.
* 0x005E1814 (parameter-default upload by Cg type, jump table) is implemented by type
  family (float and half vectors and matrices). The jump table was not decoded.
* `AglTopology/AglRenderTarget` contents are still placeholders; only
  Create/Destroy/Release are reimplemented. `AglMaterial` and `AglSubMesh` now have
  their console layout (see below).
* `AglTexture::sampler[7]` defaults are copied from the constructor. Their meaning is unknown.
* Console-only mechanisms were dropped or turned into bookkeeping: memory tiles and
  z-cull (`SurfaceBindTile/BindZcull` keep the region indices only), jump-patching of
  command buffers (0x00537D5C/0x00537DD4), and the command ring buffer (0x00537F28,
  0x0052F670, 0x0052F780).
* `EndFrame` (0x005124F4) is implemented. The engine services it calls outside Agl
  (0x0056B4E8, 0x0056E038, 0x0056E1F0, 0x0056B2B8: debug draw and SPU job dispatch)
  are local empty functions in `AglRenderThread.cpp`; the Agl ones it calls
  (0x00548938, 0x00548A10, 0x00511F8C) are TODO stubs.

## Build state seen while working

The full link was failing because of files outside `src/agl`: missing
`ape::world::Matrix34Mul/Matrix34FromBasis`, and `ape::FileData` in
`sly/game/AudioSystem.cpp`. All `src/agl` sources build with no warnings
(`cmake --build ... -- -k`).

## Second pass (materials, shader classes, Cg runtime)

### Files

* `AglShaderClass.h/.cpp`: the material type system. `AglShaderClass` (console
  object 0x20 bytes: vtable, name, name hash, technique array) owns techniques
  (`AglTechnique`, an `AglShader` with BeginMaterial/Draw/End). Registry 0x010F0BA8,
  `RegisterShaderClass` 0x0050AFEC, `RegisterShaderClasses` 0x0050B138 (four static
  lists at 0x00F88A08/0x00F88A4C/0x00F88A68/0x00F88A8C, the last three gated by the
  bytes 0x010C5ABC..0x010C5ABE), `FindShaderClass` 0x004FE990 (with four alias hashes).
* `AglShaderClasses.cpp`: the 63 built-in classes (statics 0x01196A80..0x01197230).
  Program names, the extra parameter tables and the variant tables were read from
  the binary. Every class's `CreateTechniques` in 0x005B0000-0x005DF950 is done, most
  `SelectTechnique`s, the simple `SetupMaterial`s and the empty technique methods.
  The big technique `Draw` functions (VMX matrix uploads plus constant patching,
  300-4000 bytes each) and the larger `BeginMaterial`/`SetupMaterial` ones are
  listed as `TODO(...)` comments inside the class declarations (the base class does
  nothing). `SlyWater2/3` and `SHO_NightBlend` selection are also TODO.
* `AglMaterial.cpp`: `AglMaterial` (0x90 bytes) construction/destruction, textures,
  the float constant block (0x0050C018) and the UV transform upload (0x0050BE5C,
  0x0050D124). The material animation matrix (0x0050B980) is a TODO stub returning
  identity.

### Facts for other modules

* Technique vtable slots: 2 = BeginMaterial(material) (called by the material
  apply function 0x0079CD0C), 3 = Draw(renderItem), 4 = End(material or null).
  Class vtable: 0 = CreateTechniques, 1 = SetupMaterial(material, desc), 2/3 dtors,
  4 = SelectTechnique(material, renderItem). The renderer loop is 0x00512C30.
* Material words decoded from 0x0079CD0C: 0x68 bit 31 = blend enable, bits 15..30 =
  source factor; 0x6C = blend equation; 0x6E = destination factor; 0x70 bit 31 =
  depth test, bits 15..30 = depth function; 0x74 = culled front face (0 = no culling).
* Render items: +0x0C submesh, +0x1C material, +0x2C light set, +0x30 position,
  +0x45 light mask written by SelectTechnique.
* Functions outside the Agl ranges that this code needs (not tagged here):
  0x007A0E98 (AglTextureBase::SetWrap, implemented untagged in `AglTexture.cpp`),
  the `CreateTechniques` of Debug/Prim*/SimpleColor*/TextureWarp/ScreenWarp/
  LineOutline/Outline (0x005AD...-0x005AFF0C, in the world range) and of the classes
  whose code is at 0x007A.... (stubs with TODO in `AglShaderClasses.cpp`), and the
  base class defaults 0x007A349C/0x007A3518.
* 0x010DDAF4 is the texture name map (`FindTexture` 0x0050C398), not a mutex as the
  first pass assumed; `RegisterTextureName` fills it (its console writer is unknown).
* 0x005E6154 (floorf) and 0x005E61D4 (_FDint) are SN libc, not Agl: they belong in
  `src/crt`.
* 0x005D9810 (6240 bytes) and 0x005DB070..0x005DF294 at the end of range 1 are not
  Agl material code (static initialisers and zlib inflate); not touched.

### Uncertain

* Technique class names for vtables whose class code is outside the range
  (0x00B25220 ParticleMaterial, 0x00B25358 ProjTxrDeferred, 0x00B254B0 Decal,
  0x00B25DC8 SlyScreenWarp) are guesses from their position in the binary.
* `AglMaterialDesc` field names (0x04 diffuse hash, 0x10 texture hash, 0x4C wrap
  mode, 0x54/0x58 parameters) come from the few SetupMaterial functions done.
* The flag at 0x010C5AB8 (sign bit disables material parameters) is unexplained.
* `AglLightSet::variant` is a 0/1 selector of every lit technique pair.

## Third pass (agl3: render targets, post-process chain, draw list, queries, loaders)

### New files

* `AglRenderTarget.h/.cpp`: `AglRenderTarget` (pool object 0x730, the game's "view"):
  camera/view matrices, projection types (ortho / perspective / oblique), viewport,
  fog layers, render callbacks, post-process chain, the render copy used by the
  render thread (`CopyToRenderCopy` 0x005109B0, `UpdateAll` 0x00511F8C, now called
  by `EndFrame`), `UpdateMatrices` 0x005115F0, frustum planes 0x004FDEA0, view
  constant block (0x010DD780). Replaces the placeholder in `AglResources.h`.
  Vtable: 0 dtor, 1 deleting dtor, 2 Release, 4 OnProjectionUpdated (stereo,
  0x005483EC), 5 ApplyViewport, 6 SetOrthoProjection, 7 RunPostProcess.
* `AglPostProc.h/.cpp`: the ten-effect chain (0x0051F850) and the effect classes
  whose constructors/setup are known (screen warp grid, motion trail, thermal vision,
  fading effects, god rays / motion trail tuning). The pass bodies (`Apply`, e.g.
  0x0053DF98 bloom, 0x00540D1C DoF, 0x00545A38 warp, 0x005437F0 god rays, 0x00544870
  motion trail, 0x0054664C thermal vision) are still TODO. `AglPostProcShaders` gained
  the thermal vision, DoF, bloom noise and dark screen shader sets.
* `AglDrawList.h/.cpp`: the packet stream at 0x010DDBB4 (set projection/view/world,
  material, texture, scissor, state byte, callback, immediate primitive). The packet
  reader (render thread replay) was not found; the PC format is its own.
* `AglOcclusion.h/.cpp`: the 16 occlusion queries (0x010DFAD0) incl. the EndFrame
  helpers 0x00548938 and 0x00548A10. Reports use `Device::GetReport`.
* `AglPrimitives.h/.cpp`: vertex declarations (`AglVertexDecl`, 0x80 bytes), sphere
  mesh, `CreateSubMesh` 0x0052374C, debug meshes.
* `AglTexturePaths.cpp`, `AglLoaders.cpp`: texture search paths, loose texture files,
  IFF chunk handlers (texture header/file/default, topology header, include, index
  buffer, bone table).
* `AglStencilShadow.h/.cpp`, `AglShadowMap.h/.cpp`: stencil shadow geometry/settings,
  shadow cascade settings and the shadow map objects. The cascade pipeline is ported:
  install (surface views and depth textures), per-view fitting (`PrepareView` 0x0052CD5C:
  slice corners or bounding sphere, texel snapping, depth range from the scene box,
  light view-projection, screen-to-shadow matrix), the cascade pass (`RenderCascades`,
  caster state, `DrawCasters`) and the deferred shadow pass (`DrawShadows` /
  `DrawDeferredShadowPass`, stencil masked). Not ported: the caster volume of the
  shadow map class (slot 7, 0x0052D0F0), the debug view (0x0052C6B8 / 0x0052BC9C) and
  whatever fills the cascades' caster lists (SPU caster job; world side 0x0058CD44..).
  The scene's call of `AglShadowSettings::PrepareView` is ApeScene slot 15 (0x00598E60,
  not ported).

### Changes to earlier files

* `AglSubMesh::Lock` (0x004FCE70) was a misreading: 0x6D is the vertex stream count;
  renamed `AddVertexStream`. Submesh fields 0x28/0x40/0x44 named (vertex count, index
  count, vertex declaration). `AglTopology` got its mesh list, bounds, LOD and name.
* `AglRenderSurface` now has a destructor (0x0051AD90). NOTE: the console releases the
  surfaces of texture wrappers too; here texture wrappers skip that because the
  texture (or the caller, for shared depth buffers) owns those surfaces.
* `AglState`: `InvalidateRenderState` (0x0051279C) and render-loop caches;
  `BindRenderSurface` (0x0053B668) is a simplified untagged version (stereo eye
  buffer selection not done).
* `AglDisplay`: display settings struct, stereo settings (0x00536958..0x00536A38).
  0x00536290 (stereo projection offset, a utility routine with its own parameter
  checks) is approximated untagged.
* `AglMaterial`: CopyFrom 0x00509090, Clone 0x0050956C, built-in materials 0x0050F0F0,
  blend mode classification 0x0050061C.

### Facts for other modules

* The shared resource id counter 0x01164CD0 is used by render targets too.
* IFF reader flag bit 2 (console reader +0xC & 4) marks a "resolve only" pass: texture
  chunks look textures up instead of creating them. Bit 1 means the index data is
  byte swapped. `ape::iff::IffReaderFlags` could name both.
* 0x0055E940 (plane from a matrix, used for the oblique projection) and 0x00536290 are
  outside/unfinished; `UpdateMatrices` uses a stand-in for the oblique clip plane.
* 0x00F8F118 (+8 function, +0xC user data) is a "texture created" hook.

### Not done / uncertain

* BeginRender 0x00521D20 / EndRender 0x00522140 (draw buckets, job lists), the draw
  list reader, 0x00527708 (query sphere draw, listing truncated), the particle system
  (0x004FF4C0.., 0x005019B8.., property chunk loaders 0x005286BC..0x0052A7C0: their
  field names are in the strings, the consumer objects are not modelled), mesh loaders
  0x00524B68 / 0x0051C704 / 0x0051CD48, display/video mode set-up 0x0052FD2C /
  0x0053AC38, and the post-process pass bodies.
* Names guessed: `AglShadowSettings::depthBias`, the stereo layout values,
  `SetRenderSettingInt/Float` (0x00527650/0x0052765C, globals 0x00F66FC8/0x00F66FCC),
  `AglRenderHook` (0x00F66FD0).
* Build: `src/agl` compiles warning-free. The full link currently fails only because
  `src/sly/levels/script/CommandsL.cpp` (another agent's work) does not compile.

## agent1 additions
* World-range shader classes: SelectTechnique of Debug (skinned -> "_SK"),
  SimpleColorTxr(UV), TextureWarp (lit pair), ScreenWarp, LineOutline, and
  CreateTechniques of TextureWarp, LineOutline and Outline (four variants:
  Outline, Outline_SK, OutlineNS, OutlineNS_SK). The technique Draw bodies
  (0x005ADA18, 0x005ADD54, 0x005ADEE4, 0x005AE0F0, 0x005AE9A0/0x005AEB00,
  0x005AF518/0x005AF730, 0x005AFBF8) are still open.
* "TBLK" (0x00542630, slot 0) and "MBLK" (0x00548C00, slot 1) chunks copy raw
  data into memory class 4; base class ApeLoadedData (vtable 0x00B24110) is
  in ape/sys/ApeIff.h. The TBLK registration lives in 0x00542704 together
  with the not yet ported TGTF/DXTN (DDS) handlers 0x005399CC/0x00539C7C.
* AglDrawList gained SetWorldMatrix(Matrix34) and EndPrimitive (0x00523748).

## agent1 pass 3
* TGTF (0x005399CC) and DXTN (0x00539C7C) texture image chunks done. The registration
  function 0x00542704 (also the texture system init 0x0051DF3C and two textures from the
  display images 0x010F0E74/0x010F0E84) is not ported. NOTE: the console DXTN handler uses the
  chunk argument as the texture, the other texture chunks read it through the argument.
* `FlushRendering` 0x005126E4 (render thread wait, frame pacing 0x0053BF70 stub, drain of the
  deferred destruction queue). Material create hook 0x00F8F114 (+8/+0xC) added
  (`SetMaterialCreateHook`); nothing runs it until the material chunk handlers exist.
* Technique Draw functions: the render item starts with the world matrix; its unused fourth
  lanes hold the submesh (+0x0C), material (+0x1C), light set (+0x2C); +0x3C is the bone
  palette (0x30 bytes per bone) and +0x40 an optional RGBA colour. A typical Draw (Debug,
  0x005ADA18) multiplies the matrix by the view-projection (0x010DD7C0), uploads it
  transposed to vertex constants 0..3, sets constant 4 and calls the submesh's virtual Draw
  (platform submesh vtable 0x00B23EC0 slot 4 = 0x00538B44: bone upload to register 0x40,
  vertex attributes, fragment program commit, draw arrays/indexed). None are ported yet.
* Done since: `AglSubMesh::Draw` (0x00538B44; the platform path 0x005382C0 is a stub),
  technique Draws of Debug, PrimTxr, SimpleColorTxr, GeoParticle, SprParticle,
  ProjTxrDeferred, ZPass and Outline (outline params at item +0x40: RGBA + width), the draw
  fog helpers 0x0050CF50/0x0050D0E0 (vertex constant 0x20, fog colour fragment constant).
  `AglRenderState` cache fields renamed: 0x010F10A8 boundVertexBuffer, 0x010F10B0
  boundVertexDecl, 0x010F10B4 vertexProgram (the bound technique's AglVertexProgram),
  0x010F10C0 meshAttributes, 0x010F1178 fogLayer, 0x010F117C fogEnabled[2]. The material
  pointer at +0x7C is the constants block (GeoParticle reads constants[3]).

## agent2 pass (technique Draws)
* Shared per-item code of the technique Draw functions (inlined on the console) is in
  AglShaderClasses.cpp: `BeginItemAlpha`/`EndItemAlpha` (alpha byte +0x47 < 255: no depth
  writes, forced alpha blending unless the material blends, fragment constant (forced, alpha,
  z, 0)), `DrawItemGeometry` (item flag 0x80 = mirrored: front face CW during the draw),
  `ApplyItemStencilRef` (stencil reference ((flag 0x20) ? 0x80 : 0) | material field_65
  masked by `AglItemStencil` at 0x010DDA60/61, set by the renderer loop 0x00512C30),
  `UploadLightBlock` (light set layout: +0 local light count (the former "variant"), +0x10
  ambient, +0x20 directional colour, +0x30 direction, +0x40 0x30-byte local lights; colours
  multiplied by material colour 0; per-pixel = fragment constants, else vertex 0x10..),
  `UploadEnvBasis`, `ApplyItemFogCached` (uses the view constants' precomputed fog params).
* Item light mask bits: 1 lit, 2 per-pixel lights, 4 eye position needed.
* `0x005E4124` takes a count of vec4 registers (cellGcmSetVertexProgramParameterBlock); the
  CommandList port merges it with 0x005E5CB0 (float count). Callers here pass float counts.
* 0x010F10FD bit 0 (restored as depth write mask after translucent draws) is
  `AglRenderState::depthEnabled` (written by SetRenderTargets).
* `AglAnimationClock` (0x010DD5A8: pending step, last step, time) drives the warp/water
  transforms (`BuildWarpMatrices` 0x005AE648 and its copies 0x005D12C8/0x005D70E0); it is
  advanced by 0x0051008C, not ported, so the time stays 0 for now.
* Still open (see the TODO markers in AglShaderClasses.cpp for the current list): Draws of
  ProjTxr, SlyCharacterEye/Fur/FurFin/Collectible, SlyHeightFog (distance fade, item flag
  0x45 bits, helper 0x005C6EB8), SlyMirror, SlyTerrainSnow(+Decal), SlyWater1/2/3;
  BeginMaterial of SprParticle (depth texture + polygon offset); SetupMaterial of SlyWater2/3.
* Water/ScreenWarp/SlyScreenWarp/SlyHeightFog material set-up and the Water/ScreenWarp/
  SlyScreenWarp Draws are ported. The eye depth images (0x010F0E78/88/8C/A4) come from the
  display set-up through `SetDepthImages` like the display images; nothing provides them yet.

## agent2: debug drawing
* `ape/memory/ApeDebugDraw.cpp`: ApeDebug pools (two ApeTListAllocator<Prim> holders that swap
  each frame: EndFrame's main part swaps, the render part frees the new current pool), the
  debug font (descriptor is big-endian; the PC build must supply it and the BMP through
  `ApeDebug::SetFontData`), screen text/line/rect drawing (prim types 3/7/8, 9 = retired).
  The callers of DrawScreenPrims/RetireWorldPrims are in EndRender 0x00522140 (not ported).
* `CreateIndexedSphereMesh` 0x0051BC20 and `CreateBoxMesh` 0x0051C1A8 in AglPrimitives.

## agent2 pass 3 (frame start, draw buckets, mesh chunks)
* `AglRenderThread.cpp`: `BeginRenderFrame` (0x0051008C) now advances `AglAnimationClock`
  (warp/water materials animate) and the render time (0x010DD9E0), then `BeginBackBufferFrame`
  (0x0053BBE0) = `BeginGpuFrame(false)` (0x005325D8: gamma clamp, render state reset, stereo
  eye, optional back buffer clear) + back buffer bind. Dropped console parts are listed in a
  NOTE (profiler 0x011DE300 flip, render thread scratch stacks 0x010DD600/0x010DD700, draw list
  GPU block flip 0x0050FE10). `AglUpdate` 0x0050FDC8 / `AglPlatformUpdate` 0x0053B650 are the
  main thread update (called from `ape::EngineUpdate` 0x005DBB30).
* `AglDrawBucket.h/.cpp`: the shared part of the draw bucket classes (vtables 0x00B233E4..
  0x00B23CA4): Add/AddUnsorted/Terminate, Sort (peak count, overflow drops the bucket, std::sort
  for <= 512 items, radix sort 0x00513394 above), Draw (before/after callbacks, bucket stencil
  set-up 0x00512EF4, items through `DrawRenderItem` 0x00512C30, end 0x00512DA0). Bucket slots
  outside the range (0x007A1080.. key functions, 0x0079C2xx..) are not ported; the translucent
  and two-pass Draws (0x00514074 -> 0x00513B78, 0x00514B0C -> 0x00514200/0x00514838) are open.
  `ApplyMaterialState` in AglDrawBucket.cpp is an untagged stand-in for 0x0079CD0C.
  `AglRenderCallbackList::Insert/Run` are 0x005131E8/0x005132D8. Render target +0x298 is the
  technique override (`techniqueOverride`).
* `AglLoaders.cpp`: skin weights (0x00525A24, `AglSubMesh::skinWeights` = old field_48,
  `LimitBoneInfluences` 0x004FCD78), vertex data (0x00525818) with byte order fix-up
  (0x0052528C, 0x00525174), submesh indices (0x00525904). `AglTopology::MeshEntry::material`
  is an `AglMaterial*`; material +0x28 is its name hash (`nameHash`).
* Still open nearby: 0x0051038C (second stereo eye: needs the MSAA resolve 0x005358A8/
  0x00535C84), 0x00523C98/0x00523DF4/0x00523F04/0x00523F74/0x005241F0 (mesh batch and
  shadow edge chunks; their targets are not modelled), particle system 0x004FF4C0.. and its
  property chunks 0x005286BC.., post-process Apply functions (their vtable slot use does not
  match the port's Init/LoadTuning naming yet: e.g. 0x0053EC58 calls slots 6 and 8).

## Particle properties and material animation (agent2)
* `AglParticleProps.h/.cpp`: emitter properties (ctor 0x004FFFF0) and all scene chunks
  ("EMPC", "EMPH", "EPIB", "EPMN", "EPNM", "EPTC", "EPCT", "EPTS", "EPUV", "EPCP", "EPSP"
  path spline 0x0052996C, "EPTR" rotation keys 0x00529FE0). `RegisterParticleChunkHandlers`
  is untagged and has no caller yet: the Agl start-up 0x0050F520 / 0x0050E614 is not ported.
  `AglEmitProperties::ApplyRecord` 0x004FF4C0 and the particle system itself (0x004FE3DC..,
  emitter vtable 0x00B232D8: 0x00500548/0x0050059C/0x00500908) are open.
* `AglMaterial.cpp`: material UV animation channels (0x00501410, 0x00501520, 0x00501780,
  0x0050BF48, 0x0050B980, 0x0050D1E0).
* `AglDrawListReplay.cpp`: display list replay 0x005159E8 and its packet handlers.

## agent2 pass 4 (start-up, mesh/material records, particles)
* `AglInit.cpp`: `AglInit` 0x0050F520 (called by `ape::SystemInit` flag 4, `kInit_Agl`) and its
  steps: texture system 0x0051DF3C (record chunks TXRF/TEXR/TXRH/TINC, default-image chunks
  DXTN/TDDS/TTGA/TBMP), image chunks 0x00542704, display texture 0x00542804 (display images
  0x010F0E74/0x010F0E84 come from the display set-up, `SetDisplayImages`), materials/shaders
  0x0050F308 (mounts the shader archive from `EngineConfig::shaderArchiveStream` (+0x54, main
  stores the "RamDisk" there) or `shaderArchivePath` (+0x58), unmounts after loading), MEDG
  0x00548BC0, mesh system 0x0050EF04, draw list 0x0050ECD4 (`CreateMainDrawList`, sizes from
  EngineConfig +0x150/+0x14C), particle system 0x0050E614 (`AglParticleGeometry`; this is where
  `RegisterParticleChunkHandlers` is called), stencil shadows 0x0054BF24/0x00527484. TODO stubs:
  display set-up 0x0053AC38, render scratch 0x0050E410, outlines 0x0050D2E0, MEDG handler
  0x0054A490. Pool sizes are only recorded (`GetPoolSizes`). PC only: `InstallWorldRenderHooks`
  fills `ape::world::g_worldRenderHooks` (find/default/release mesh, owner name, shadows, part
  count/flags, light state create/free).
* Mesh records: MESH 0x00525E40 (topology + dictionary `RegisterTopology`/`FindTopology`
  0x004FED94), SMSH 0x00524500, MHDR 0x00524B68 (element list -> `FindOrCreateVertexDecl`
  0x005246A8 / `ConvertVertexElement` 0x0054A930; the element byte the console keeps in the
  stream entry's last byte is the vertex buffer index, the port's `AglVertexStream::skip` stays
  false), packed buffers in the MBLK block 0x00538950, VTXD 0x00525A1C. `AglTopology` got its
  constructor 0x00508690, destructor 0x005087EC, `AddMesh` 0x00508B94 (4 inline entries, then a
  block) and `GetDefaultMesh` 0x00526300. Still open: mesh batch chunks 0x00523C98.. (they
  write the topology's +0x5C batch data, created by 0x004FD8D4), topology clone 0x005095C0,
  LOD release 0x005084CC.
* Material records: MATL 0x0051C640, MTLH 0x0051C704 (versions 2-4), `AglMaterial::Setup`
  0x0050C3D8 (blend/cull/wrap/depth/sort decode, class fallback loop to 0x03DE9E33), MTLC
  0x0051CD48 + `AglMaterialAnim::Configure` 0x0050B6D8, `AglMaterialAnim::CopyFrom` 0x00508FBC.
  `AglMaterialDesc` got the header field names (the texture slot names stay as the shader
  classes use them; see the NOTE there). `FindLiveMaterial` (inline on the console) also backs
  `sly::levels::FindLiveMaterial`.
* Particles: `AglEmitProperties::ApplyRecord` 0x004FF4C0, `SetMaterial` 0x004FEDD0, `AddMesh`
  0x004FEBF0 (the console pre-records a draw command per mesh; not needed here). The emit
  property fields are named. Still open: the emitter object (vtable 0x00B232D8) and its update/
  draw functions 0x00500548.., 0x005019B8.. (the 2 KB functions are per-alignment builders).
* Common post-process shaders 0x00546F6C (Copy, Fill, RenderTxr, ..., Guassian blurs, CopyScale)
  with the blur kernel uploads 0x0053CFD0/0x0053CE00; thermal object class CreateTechniques
  0x0054D4C0 / SelectTechnique 0x0054DAB4 (its technique BeginMaterial/Draw 0x0054CE80/
  0x0054D23C are TODO). `UploadViewSpaceMatrix` 0x004FCC34 (particles), `AglLight`
  (0x00526494 create, 0x0050CAE8 free).

## Particle emitters (worker C, round 2)
* `AglParticleEmitter.h/.cpp`: the three emitter classes (vtables 0x00B232D8 `AglEmitter`, 0x00B23308
  `AglTEmitter`, 0x00B23338 `AglParticleEmitter`), the particle ring (0x24-byte particles, pooled 0x18
  ring header) and emitter update: burst cycle, emission accumulator, transform velocity, spawn
  (0x0079D280), retire, prewarm (props flag 0x40), update culling (emitter flag 0x80 + props flag 0x20),
  collision planes (0x00505E90/0x00505C30/0x00505D50), light tint (0x00500D40, `AglLight` fields named),
  the draw packet (0x00506050), vertex constants (0x005012A4) and the emitter draw queue (0x00527FEC).
* Props `flags2A` bits: 0x10 continuous emission, 0x20 always update, 0x40 prewarm, 0x80 world space
  (the emitter follows the instance's world matrix: `ApeEmitterInstance::SetDef` 0x005A44A4).
  New props field `field_45` (copied, read by the draw path).
* World side (`ape/world`): `ApeEmitterDef` now holds the typed properties/emitter, the emitter def
  list (0x0119457C, relocation callback 0x0059D524), Create/Clone/Destroy, the EMIT chunk (0x0059DB28)
  with the properties load callback (0x0059D6BC), the draw (VirtualSlot5 0x0059D578),
  `UpdateEmitterDefs` (0x005902B8, mask 0x01194570 = `WorldUpdateMasks::emitterClasses`, time scales
  0x01194574), `CreateEmitterInstance` 0x005A3FFC and `ApeEmitterInstance::Clone` 0x005A42D0.
* Particle drawing (worker C, round 2, `AglParticleDraw.cpp`): `Draw` 0x00507B18, evaluation 0x00506598
  into `AglParticleDrawScratch` (the console arrays 0x010CA530..), sprite set-up 0x00501820, the six
  sprite builders 0x005019B8..0x005043B0 (quads written into `AglParticleGeometry`, whose fill state is
  now named and flipped per frame by `FlipParticleGeometry` 0x0050FE10 from `BeginRenderFrame`), mesh
  particles 0x00504D40/0x00504F68/0x005052FC/0x00505518/0x00505740, and the queue drains
  `DrawSpriteEmitters` 0x00517488 / `DrawMeshEmitters` 0x00517754. Emitter +0x44 is a list of cull boxes
  (`AglParticleCullVolumes`). The job paths (0x005073F8, 0x005077B4, 0x00528130, 0x0050809C) are in the same file. `UpdateEmitterDefs` is now called from
  `ape::world::UpdateProcAnims` (partial, still a TODO).
* Scene items (`AglRenderQueue.h/.cpp`): per-frame scratch memory, `BuildRenderItem` 0x0079D6F8,
  `BuildDrawLightSet` 0x0079D920 (lights in object space; `AglLightSet::locals` now holds 3),
  `QueueMeshDraw` 0x005099B8 (installed as the world's `drawMesh` hook) and its material override
  variants 0x00509CEC / 0x00509F08, and the scene bucket table (0x010DDA8C; nothing registers buckets
  yet: `InitRenderScratch` 0x0050E410 / 0x0050D744 create them on the console). Draw bucket vtable slot 2
  (`AddUnsorted`) is the "add item" entry the subclasses override with their own key functions.
  The draw request is `ape::world::ApeDrawParams` (new header `ape/world/ApeDrawParams.h`, 0x60 bytes).
* `AglRenderTarget::BeginRender` 0x00521D20 / `EndRender` 0x00522140 are ported (fog constants, bucket
  clear/terminate/sort, callbacks, emitter queue reset, animation clock scale per LOD group 0x010DD5B8).
  Note the console's render copy points at itself through +0x2A0; the port's copy keeps null there, so
  BeginRender stores the owner as the rendering target.
* `ape::world::DrawObjectOutline` 0x00572420 (AI highlight): silhouette (outline class 0xE8DB9422) or
  additive overlay ("Debug" class) materials, items in scene bucket 0.
* Still open: `ApplyMaterial` texture binding (0x0079CD0C binds the material textures with their filter /
  wrap tables at 0x010F117E..), translucent bucket draw 0x00514074 -> 0x00513B78 (depth pre-pass per sort
  group, needs 0x00538FA0).
* 0x0059D6BC: process class 1 emitters always update and are prewarmed.

## Scene draw buckets (worker C, round 3)
* `AglInit.cpp`: `InitRenderScratch` 0x0050E410 (sizes from EngineConfig +0x144/+0x148/+0x1A8 are only
  recorded; the render thread's stereo layout 0x010DDB88) and `CreateSceneBuckets` 0x0050D744: the 17
  static buckets (0x010DC84C..0x010DD334, names at +0x10 from the static constructor 0x0052E164) are
  registered as scene buckets 0..16 in console order: Opaque, Panorama, PreShadow, Translucent0-2,
  ZTranslucent, WaterResolve, ScreenWarp, Effects1, PostShadow1/2, UI, PostPrim, Occluder, MotionTrail,
  ThermalVision. Capacities from `EngineConfig::capacities_1AC` (default 0x800); Opaque writes stencil
  0xFF, Translucent0 0x20. `kMaxSceneBuckets` is now 32.
* Bucket classes (`AglDrawBucket.h`): `AglOpaqueBucket` (0x00B23410, key 0x007A1120: distance step
  capped by the view light limit = EngineConfig +0x30 (`GetViewLightLimit`), material sort key, texture
  serial, mesh serial), `AglTranslucentBucket` (0x00B23434 and the UI class 0x00B23480, key 0x007A1290:
  view depth + sort bias / 2), `AglZTranslucentBucket` (0x00B23458, Draw 0x00514074 -> depth pre-pass per
  run of equal keys 0x00513B78 with built-in material 2 and `AglSubMesh::DrawDepthPrepass` 0x00538FA0),
  `AglScreenEffectBucket` (0x00B23CA8, Draw 0x00514B0C only when render target field_100 bit 3 is set:
  alpha mask pass 0x00514200 with built-in material 0 and `maskColor` (+0xB0, vertex constant 4), then
  0x00514838: item screen rectangles 0x005145C0 copied into the frame copy (`CopySurfaceRect`
  0x00536C3C from `GetFrameColorSurface` 0x00537CB8), the whole frame above 90% coverage or 96
  rectangles, then the items). Bucket slot 2 is now `AddItem(item, requestKey)`; the request key is
  (sort bias << 8 | bucket). The key functions (0x007A1xxx) are outside the counted range (untagged).
* `UploadWorldViewProj` and `ItemMatrix` (AglShaderClasses.cpp) are now shared (AglShaderClass.h).
* `CloseParticleGeometry` 0x00510554 (free-space low watermarks `minFreeVertexBytes` /
  `minFreeIndexBytes`, old field_DC/field_E0); its caller 0x005105E0 is not ported.
* `ThermalObjectTechnique::BeginMaterial` 0x0054CE80 / `Draw` 0x0054D23C.

## GL backend: units, lights, buffers

* `gl/GlShaders.cpp` builds the material shaders from a table (`kMaterialFamilies`): which unit
  holds the normal, specular and environment map, and in which constants the technique code puts
  the item alpha, the eye and the environment basis. Lights come from vertex constants 0x10.. or,
  for the "PP_Lit" programs, fragment constants 0x10..; the number of local lights is the digit in
  the program's name. The formulas are the port's own (every guess has a NOTE there).
* Every texture unit carries its coordinate scale, an sRGB flag and a "has an image" flag.
  The game itself always passes 0 as the sRGB mask, so the decode is there but unused.
* Cube maps are uploaded and used where an environment map is expected; no class was seen
  binding one.
* A program that reads the depth image it is tested against gets a copy (`SnapshotDepth`).
* `gl/GlGeometry.*`: a vertex or index range moves into a buffer of its own once it is drawn
  with the same contents in a second frame; ranges that keep changing stay in the stream buffer.
* Lines wider than a pixel (`LineOutline`) are widened by a geometry stage (`#define WIDE_LINES`),
  as core GL only draws thin ones.
* The deferred shadow program does the depth bounds test itself (`uDepthBounds`).
* Still left out: fur fins, `FluidSim`, `AngleIndex`; waves and refraction of water.

## Jobs

* `AglOutline.cpp`: the outline edge job finds the silhouette edges and writes them as lines at half
  the set's scale; the outline draw job draws them. The positions are normalised shorts times the
  batch's scale (read from the SPU program at 0x00CE4C80).
* `AglParticleDraw.cpp`: `StartEmitterJobs` builds the particles of every queued emitter ahead of the
  list draws; emitters on a path build theirs when drawn.
* Both run on the calling thread (`ape/sys/ApeJobs.cpp`). The bucket sort job and the command buffer
  stitching that goes with it have no counterpart (`docs/not_needed_on_pc.tsv`).
