// openTIT - Ape engine bring-up and engine-wide configuration.
#pragma once

#include <cstdint>

namespace ape {

// Subsystem groups accepted by SystemInit().
enum SystemInitFlags : uint32_t {
    kInit_Core     = 0x1,  // thread ids, memory, file system
    kInit_Graphics = 0x2,  // NOTE: the world object module (0x00588828); Agl is flag 4
    kInit_Agl      = 0x4,  // the Agl graphics layer (0x0050F520)
    kInit_Debug    = 0x8,  // debug drawing (ApeDebug::Init 0x0056A944)
    kInit_AllButCore = ~kInit_Core,
};

// Engine-wide tunables, filled in by the game's main() before SystemInit().
// The PS3 global lives at 0x010C5A20. Most fields are pool sizes and
// capacities whose consumers have not been reconstructed yet; they keep
// their byte offsets in the name until their meaning is known.
struct EngineConfig {
    const char* gameName = nullptr;   // +0x000 "Sly4"
    float    refreshRate = 0.0f;      // +0x014 of the display, for the frame clock (0: keeps the clock's own)
    bool     field_022 = false;       // +0x022 changes render/tick ordering in the main loop
    bool     field_024 = false;       // +0x024
    bool     field_025 = false;       // +0x025
    float    field_038 = 0.0f;        // +0x038
    float    lodYInfluence = 1.0f;    // +0x03C weight of height differences in LOD distances
    bool     projectorsEnabled = false;  // +0x052 projected lights and decals, light cones; AglInit turns it on
    // Shader archive: an already open stream (+0x054) or a path (+0x058,
    // "System\\Shaders.Zip" when null). Read by the Agl start-up.
    void*    shaderArchiveStream = nullptr;  // +0x054 (an ape::file::File*)
    const char* shaderArchivePath = nullptr; // +0x058
    uint32_t field_05C = 0;           // +0x05C
    // Light relinking distance defaults for levels without a Light element
    // (SystemInit forces 40/75 when zero).
    float    lightNoRescanDist = 0.0f;   // +0x070
    float    lightNoUpdateDist = 0.0f;   // +0x074
    float    field_088 = 0.0f;        // +0x088
    float    field_08C = 0.0f;        // +0x08C
    uint8_t  field_099 = 0;           // +0x099
    uint8_t  field_09A = 0;           // +0x09A
    uint8_t  field_09B = 0;           // +0x09B
    uint8_t  field_09C = 0;           // +0x09C
    uint8_t  field_09D = 0;           // +0x09D
    bool     field_0A1 = false;       // +0x0A1 set by the -c switch
    bool     field_0A2 = false;       // +0x0A2
    bool     field_0A3 = false;       // +0x0A3
    uint32_t field_0A4 = 0;           // +0x0A4
    uint32_t field_0A8 = 0;           // +0x0A8
    float    field_0AC = 0.0f;        // +0x0AC
    // +0x0E0: six RGBA colours reset at every level start and overridden by
    // the level look object (ApeLevelScene.cpp). NOTE: reader not identified.
    float    levelColors[6][4] = {};
    uint32_t field_144 = 0;           // +0x144 Agl render thread scratch size (0x40000)
    uint32_t field_148 = 0;           // +0x148 Agl second (IO mapped) scratch size
    uint32_t field_14C = 0;           // +0x14C draw list vertex count (0x6000)
    uint32_t field_150 = 0;           // +0x150 draw list packet bytes (0x20000)
    uint32_t field_154 = 0;           // +0x154
    uint32_t field_158 = 0;           // +0x158 particle vertex buffer size in vertices (0x5000)
    // Agl resource pool sizes (0 selects the default, 0x100 materials, 0x400 others).
    uint16_t materialCapacity = 0;        // +0x15C
    uint16_t textureCapacity = 0;         // +0x15E
    uint16_t subMeshCapacity = 0;         // +0x160
    uint16_t renderTargetCapacity = 0;    // +0x162 NOTE: pool 0x00F8F110, guessed to be the render targets
    uint16_t topologyCapacity = 0;        // +0x164
    uint16_t emitterPropsCapacity = 0;    // +0x166
    // World object pool sizes (0 selects the module default).
    uint16_t geomInstanceCapacity = 0;    // +0x168
    uint16_t emitterInstanceCapacity = 0; // +0x16A
    uint16_t lightInstanceCapacity = 0;   // +0x16C
    uint16_t field_16E = 0;           // +0x16E point instance pool size
    uint16_t cameraInstanceCapacity = 0;  // +0x172
    uint16_t splineInstanceCapacity = 0;  // +0x174
    uint16_t geomDefCapacity = 0;         // +0x176
    uint16_t emitterDefCapacity = 0;      // +0x178
    uint16_t lightDefCapacity = 0;        // +0x17A
    uint16_t pointDefCapacity = 0;        // +0x17C
    uint16_t field_17E = 0;               // +0x17E
    uint16_t cameraDefCapacity = 0;       // +0x180
    uint16_t splineDefCapacity = 0;       // +0x182
    uint16_t field_18E = 0;           // +0x18E Agl pool 0x010DDC84 size (0x80)
    uint32_t field_1A4 = 0;           // +0x1A4 size of the scratch memory stack SystemInit creates (0x8000)
    uint32_t field_1A8 = 0;           // +0x1A8
    uint16_t capacities_1AC[15] = {}; // +0x1AC..0x1C8 object pool capacities
    uint32_t field_1CC = 0;           // +0x1CC
    uint32_t field_1D0 = 0;           // +0x1D0
    uint32_t field_1D4 = 0;           // +0x1D4
    uint32_t field_1D8 = 0;           // +0x1D8
    uint32_t field_1DC = 0;           // +0x1DC
    uint32_t field_1E0 = 0;           // +0x1E0
    uint32_t field_1E4 = 0;           // +0x1E4
    uint32_t field_1E8 = 0;           // +0x1E8
    uint32_t field_1EC = 0;           // +0x1EC
    uint32_t field_1F0 = 0;           // +0x1F0
    uint32_t field_1F4 = 0;           // +0x1F4
    uint32_t field_1F8 = 0;           // +0x1F8
    uint32_t field_1FC = 0;           // +0x1FC
    uint32_t field_200 = 0;           // +0x200
    const char* titleId = nullptr;    // +0x208 "BCES01284"
    uint64_t field_210 = 0;           // +0x210 opaque 64-bit constant (purpose unknown)
};

extern EngineConfig g_engineConfig;
extern bool g_engineFlag_10F0EA8;     // set by the -t switch, cleared by main

// Brings up the requested engine subsystems. Returns false on failure.
bool SystemInit(uint32_t flags);
// Shuts every engine subsystem down (debug drawing, world, Agl, core,
// platform). Returns false when one of them fails.
bool SystemShutdown();

// Empty hooks kept by the shipping build around game init/shutdown.
void PreGameInitHook();
void PostGameShutdownHook();

} // namespace ape
