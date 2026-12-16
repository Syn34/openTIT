// openTIT - Ape engine constant tables and shared static containers.
#include "ape/core/ApeStatics.h"

namespace ape {

ApeConstants g_constants;
ApeTSortedMap<uint32_t>* g_iffDescriptorMap = nullptr;
ApeArrayBase* g_staticIdArray = nullptr;

namespace {

constexpr Matrix34 kIdentity34 = {
    {1.0f, 0.0f, 0.0f, 0.0f},
    {0.0f, 1.0f, 0.0f, 0.0f},
    {0.0f, 0.0f, 1.0f, 0.0f},
    {0.0f, 0.0f, 0.0f, 0.0f},
};

// Owns the static id array's storage; ApeArrayBase itself never frees.
void ReleaseStaticIdArray()
{
    if (!g_staticIdArray)
        return;
    g_staticIdArray->Release();
    delete g_staticIdArray;
    g_staticIdArray = nullptr;
}

} // namespace

// @func 0x0056B93C ApeStatics (static constructors)
// Fills the constant tables and creates the shared containers.
void InitApeStatics()
{
    ApeConstants& c = g_constants;
    c.vec2One = {1.0f, 1.0f};
    c.vec2Zero = {0.0f, 0.0f};
    c.vec2UnitX = {1.0f, 0.0f};
    c.vec2UnitY = {0.0f, 1.0f};
    c.vec2NegX = {-1.0f, 0.0f};
    c.vec2NegY = {0.0f, -1.0f};

    c.vec3One = {1.0f, 1.0f, 1.0f, 0.0f};
    c.vec3Zero = {0.0f, 0.0f, 0.0f, 0.0f};
    c.vec3UnitX = {1.0f, 0.0f, 0.0f, 0.0f};
    c.vec3UnitY = {0.0f, 1.0f, 0.0f, 0.0f};
    c.vec3UnitZ = {0.0f, 0.0f, 1.0f, 0.0f};
    c.vec3NegX = {-1.0f, 0.0f, 0.0f, 0.0f};
    c.vec3NegY = {0.0f, -1.0f, 0.0f, 0.0f};
    c.vec3NegZ = {0.0f, 0.0f, -1.0f, 0.0f};

    c.vec4One = {1.0f, 1.0f, 1.0f, 1.0f};
    c.vec4Zero = {0.0f, 0.0f, 0.0f, 0.0f};
    c.identity34 = kIdentity34;
    c.identity44 = {{{1.0f, 0.0f, 0.0f, 0.0f},
                     {0.0f, 1.0f, 0.0f, 0.0f},
                     {0.0f, 0.0f, 1.0f, 0.0f},
                     {0.0f, 0.0f, 0.0f, 1.0f}}};
    c.identityTransform = kIdentity34;
    c.identityQuat = {0.0f, 0.0f, 0.0f, 1.0f};

    c.white = {0xFF, 0xFF, 0xFF, 0xFF};
    c.transparent = {0x00, 0x00, 0x00, 0x00};
    c.black = {0x00, 0x00, 0x00, 0xFF};
    c.red = {0xFF, 0x00, 0x00, 0xFF};
    c.green = {0x00, 0xFF, 0x00, 0xFF};
    c.blue = {0x00, 0x00, 0xFF, 0xFF};
    c.purple = {0xA0, 0x20, 0xF0, 0xFF};
    c.orange = {0xFF, 0xA5, 0x00, 0xFF};
    c.grey = {0x40, 0x40, 0x40, 0xFF};
    c.yellow = {0xFF, 0xFF, 0x00, 0xFF};
    c.pink = {0xFF, 0xA0, 0xD7, 0xFF};
    c.cyan = {0x00, 0xFF, 0xFF, 0xFF};

    // NOTE: the console also zeroes the scene-object hook (0x01164CD4) and a
    // 12-byte record at 0x01164888 here; the port initialises those where
    // they are defined.

    ReleaseStaticIdArray();
    g_staticIdArray = new ApeArrayBase(sizeof(uint32_t));
    g_staticIdArray->Init(0, nullptr, false);

    delete g_iffDescriptorMap;
    g_iffDescriptorMap = new ApeTSortedMap<uint32_t>(256, GetBucketAllocator(), 0, &CompareSortedMapKeys);
}

// @func 0x0056B6A8 ApeStatics (static destructors)
// Releases the shared containers. The function-local allocator objects the
// console tears down here (their vtables rewound to ApeDefaultAllocator's)
// are ordinary C++ statics in the port.
void ShutdownApeStatics()
{
    if (g_iffDescriptorMap) {
        g_iffDescriptorMap->Release();
        delete g_iffDescriptorMap;
        g_iffDescriptorMap = nullptr;
    }
    ReleaseStaticIdArray();
}

} // namespace ape
