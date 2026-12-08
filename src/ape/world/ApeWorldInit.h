// openTIT - Start-up of the world object module (pools, name maps, level
// chunk handlers of the definition and instance types, regions, quads,
// locators).
#pragma once

#include <cstdint>

namespace agl { namespace gpu { class CommandList; } class AglMaterial; class AglShaderClass; class AglSubMesh; struct AglVertexDecl; }

namespace ape::world {

// Sets up every world object type; called once at engine start.
bool InitWorld();
// Counterpart of InitWorld at engine shutdown (0x00588C3C).
bool ShutdownWorld();

// Per-type parts of InitWorld.
void InitGeomDefs();
void InitLightDefs();
void InitEmitterDefs();
void InitCameraDefs();
void InitSplineDefs();
void InitPointDefs();
void InitGeomInstances();
void InitLightInstances();
void InitEmitterInstances();
void InitCameraInstances();
void InitPointInstances();
void InitSplineInstances();

// World debug drawing (0x0119509C): set up only when the engine
// configuration enables debug drawing (InitWorldDebugMaterials), and its
// queued shape counters (0x011957E0..0x011957E4).
bool WorldDebugDrawReady();
uint16_t WorldDebugShapeCount(int index);

// The parts of the world debug drawing the projector passes use: the
// projected decal material (0x00F8896C, drawn with its class 0x00F88964),
// the projected light texture class (0x00F88968) and the position-only
// vertex layout (0x0116BE00). Null before InitWorldDebugMaterials.
agl::AglMaterial* WorldDecalMaterial();
agl::AglShaderClass* WorldLightTextureClass();
const agl::AglVertexDecl& WorldPositionDecl();
// The program blocks of the decal material's two techniques (0x01195900 /
// 0x01195940), recorded by RecordWorldDebugPrograms.
const agl::gpu::CommandList& WorldDecalProgramBlock(int technique);

// The untextured box (0x00F8895C) and its stencil-only material
// (0x00F88960) the world draws volumes with; null before InitWorld.
agl::AglMaterial* WorldShadowVolumeMaterial();
agl::AglSubMesh* WorldShadowVolumeBox();

} // namespace ape::world
