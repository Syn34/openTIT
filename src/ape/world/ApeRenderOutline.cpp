// openTIT - Drawing a geometry instance again with a highlight material.
#include "ape/world/ApeRenderOutline.h"
#include "ape/core/ApeString.h"

#include "agl/AglDrawBucket.h"
#include "agl/AglRenderQueue.h"
#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"

#include <cstring>

namespace ape::world {

namespace {

constexpr uint32_t kOutlineClassHash = ape::NameHash("Outline");  // NOTE: the outline shader class (silhouette pass)
constexpr uint32_t kDebugClassHash = ape::NameHash("Debug");  // "Debug": flat item colour

agl::AglMaterial* g_silhouetteMaterial = nullptr;     // 0x00F88974
agl::AglMaterial* g_overlayMaterial = nullptr;        // 0x00F88978

void CreateOutlineMaterials()
{
    // Opaque, depth tested, drawn with the front faces culled so only the
    // back of the (expanded) mesh shows around the object; sorted late.
    agl::AglMaterial* silhouette = agl::AglMaterial::CreateForClassHash(kOutlineClassHash);
    silhouette->blendEnable = false;
    silhouette->blendSrc = agl::gpu::BlendFactor::One;
    silhouette->blendEquation = agl::gpu::BlendEquation::Add;
    silhouette->blendDst = agl::gpu::BlendFactor::Zero;
    silhouette->depthTest = true;
    silhouette->cullFrontFace = static_cast<uint16_t>(agl::gpu::FrontFace::CCW);
    silhouette->sortKey = 0xFFF;
    g_silhouetteMaterial = silhouette;

    // Additive glow over everything.
    agl::AglMaterial* overlay = agl::AglMaterial::CreateForClassHash(kDebugClassHash);
    overlay->blendEnable = true;
    overlay->blendSrc = agl::gpu::BlendFactor::SrcAlpha;
    overlay->blendEquation = agl::gpu::BlendEquation::Add;
    overlay->blendDst = agl::gpu::BlendFactor::One;
    overlay->depthTest = false;
    overlay->depthFunc = agl::gpu::CompareFunc::LEqual;
    overlay->cullFrontFace = static_cast<uint16_t>(agl::gpu::FrontFace::CW);
    g_overlayMaterial = overlay;
}

// Extra data of the draws (agl::AglOutlineParams).
struct OutlineParams {
    uint8_t color[4];
    float width;
};

} // namespace

// @func 0x00572420 DrawObjectOutline
void DrawObjectOutline(ApeRenderObj* object, const ApeDrawParams& params, OutlineStyle style,
                       const uint8_t color[4], const float& width)
{
    if (!g_silhouetteMaterial)
        CreateOutlineMaterials();
    agl::AglMaterial* material = style == OutlineStyle::Overlay ? g_overlayMaterial : g_silhouetteMaterial;

    auto* def = static_cast<ApeGeomDef*>(object->GetDef());
    auto* mesh = reinterpret_cast<agl::AglTopology*>(def->m_lods[0].mesh);
    if (!mesh)
        return;
    agl::AglDrawBucket* bucket = agl::GetSceneBucket(0);

    for (int i = int(mesh->meshCount) - 1; i >= 0; --i) {
        agl::AglRenderItem* item = agl::BuildRenderItem(mesh->meshes[i].mesh, material, params);
        OutlineParams extra;
        std::memcpy(extra.color, color, sizeof(extra.color));
        extra.width = width;
        item->field_40 = agl::KeepForFrame(&extra, sizeof(extra));
        item->flags = uint8_t((item->flags & ~agl::kItemFlag_ExtraSizeMask) | agl::ItemExtraSizeBits(sizeof(extra)));
        if (bucket)
            bucket->AddItem(item);
    }
}

} // namespace ape::world
