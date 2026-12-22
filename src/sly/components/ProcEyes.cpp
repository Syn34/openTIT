// openTIT - <ProcEyes> component (vtable 0x00B1C5D0).
#include "sly/components/ProcEyes.h"

#include "sly/anim/AnimController.h"
#include "sly/components/ComponentDescs.h"
#include "sly/components/ComponentHooks.h"

#include "agl/AglResources.h"
#include "ape/core/ApeString.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/math/ApeMath.h"
#include "sly/game/SlyGame.h"
#include "sly/game/ObjectHelpers.h"

#include <algorithm>

#include <cstring>

namespace sly {
namespace components {

void ProcEyesComponent::LoadMaterial(Eye& eye, uint32_t materialName)
{
    ape::world::ApeObj* object = owner ? owner->object : nullptr;
    if (object && materialName && object->GetType() == ape::world::kObjType_GeomInstance)
        eye.material = GeomFindMaterial(object, materialName);
    if (!eye.material && materialName)
        LogMissing("eye material", nullptr, materialName, owner && owner->def ? owner->def->name : "");
    if (!eye.material)
        return;
    agl::AglMaterial* m = eye.material;
    for (int i = 0; i < 4; ++i)
        *m->GetConstant(28 + i) = eye.pivots[i];
    // Keep a copy of the material's constants.
    for (int i = 0; i < 32; ++i)
        eye.constants[i] = m->constants ? m->constants[i] : 0.0f;
}

// @func 0x0025EBF8 ProcEyesComponent::ProcEyesComponent
ProcEyesComponent::ProcEyesComponent(const ProcEyesComponentDesc* desc) : EntityComponent(desc)
{
    flag80 = true;
    flag40 = desc->flag11;
    if (!owner)
        return;
    ape::world::ApeObj* object = owner->object;
    ape::world::ApeSkeleton* skeleton = object ? object->GetSkeleton() : nullptr;
    if (skeleton && desc->eyes.Count()) {
        eyeCount = desc->eyes.Count();
        eyes = new Eye[eyeCount];
        for (uint32_t i = 0; i < eyeCount; ++i) {
            const ProcEye& from = desc->eyes[i];
            Eye& eye = eyes[i];
            eye.name = from.name;
            eye.materialNames[0] = from.material;
            eye.materialNames[1] = from.hash08;
            eye.pivots[0] = from.upperRotPivot[0];
            eye.pivots[1] = from.upperRotPivot[1];
            eye.pivots[2] = from.lowerRotPivot[0];
            eye.pivots[3] = from.lowerRotPivot[1];
            const uint32_t boneNames[4] = {from.bone, from.eyelidBone, from.hash14, from.hash18};
            for (int b = 0; b < 4; ++b) {
                if (boneNames[b])
                    eye.bones[b] = skeleton->FindBone(boneNames[b]);
            }
            if (from.enableBlink) {
                eye.blinking = 1.0f;
                eye.blink[0] = from.blinkMin;
                eye.blink[1] = from.blinkMax;
                eye.blink[2] = from.blink28;
            }
            LoadMaterial(eye, eye.materialNames[0]);
        }
    }
    if (auto* controller = static_cast<anim::AnimController*>(owner->animController))
        controller->AddListener(reinterpret_cast<void*>(&AnimEventCallback), this);
}

// @func 0x002869A0 ProcEyesComponent::~ProcEyesComponent
// @func 0x00286B0C ProcEyesComponent::~ProcEyesComponent (deleting)
ProcEyesComponent::~ProcEyesComponent()
{
    delete[] eyes;
    eyes = nullptr;
    eyeCount = 0;
    if (owner) {
        if (auto* controller = static_cast<anim::AnimController*>(owner->animController))
            controller->RemoveListener(reinterpret_cast<void*>(&AnimEventCallback), this);
    }
}

// @func 0x00286B54 ProcEyesComponent::Update
void ProcEyesComponent::Update(float)
{
    QueueWorldCallback(2, reinterpret_cast<void*>(&WorldCallback), this, owner);
}

// @func 0x002878AC ProcEyesComponent::Slot9
void ProcEyesComponent::Slot9()
{
    for (uint32_t i = 0; i < eyeCount; ++i) {
        if (!eyes[i].material)
            continue;
        for (uint32_t c = 0; c < 32; ++c)
            *eyes[i].material->GetConstant(c) = eyes[i].constants[c];
    }
}

// @func 0x00287260 ProcEyesComponent::SetConstant2
void ProcEyesComponent::SetConstant2(uint32_t value)
{
    for (uint32_t i = 0; i < eyeCount; ++i) {
        if (eyes[i].material)
            *eyes[i].material->GetConstant(2) = float(value);
    }
}

// @func 0x00287318 ProcEyesComponent::SwapMaterials
void ProcEyesComponent::SwapMaterials(uint8_t set)
{
    for (uint32_t i = 0; i < eyeCount; ++i)
        LoadMaterial(eyes[i], eyes[i].materialNames[set]);
}

// @func 0x002874E8 ProcEyesComponent::OnAnimEvent
void ProcEyesComponent::OnAnimEvent(float value, const char* event)
{
    const char* underscore = std::strchr(event, '_');
    if (!underscore)
        return;
    char eyeName[0x100];
    const size_t length = size_t(underscore - event) < sizeof eyeName - 1 ? size_t(underscore - event) : sizeof eyeName - 1;
    std::memcpy(eyeName, event, length);
    eyeName[length] = '\0';
    const uint32_t eyeHash = ape::HashNameNoCase(eyeName);
    for (uint32_t i = 0; i < eyeCount; ++i) {
        if (eyes[i].name != eyeHash)
            continue;
        Eye& eye = eyes[i];
        constexpr float kDegToRad = 0.017453292f;
        // NOTE: a debug switch (0x01066B98) also printed the owner's name.
        switch (ape::HashNameNoCase(underscore)) {
        case kChannel_A:
            if (!flag80 || eye.blinking == 0.0f)
                eye.value40 = value;
            break;
        case kChannel_B:
            eye.angle48 = value * kDegToRad;
            break;
        case kChannel_D:
            if (!flag80 || eye.blinking == 0.0f)
                eye.value3C = value;
            break;
        case kChannel_C:
            eye.angle44 = value * kDegToRad;
            break;
        default:
            break;
        }
        return;
    }
}

// @func 0x00286BB8 ProcEyesComponent::UpdateEyes
// Material constants written per eye (index into Eye::constants):
//   3-5   bone 2 position, 6-8 eye bone position, 9-11 eye bone up axis,
//   12-14 bone 3 position, 15-17 eyelid bone position, 18-20 eyelid up axis
//         (positions relative to the skeleton's root bone, model space),
//   24/25 lid values (value3C / value40, or the blink), 26/27 the angles.
// Blinking eyes wait a random time (blink[0]..blink[1]) between blinks; a
// blink closes the lids over blink[2] seconds. With flag40 every eye blinks
// with the first one.
void ProcEyesComponent::UpdateEyes(float dt)
{
    const auto position = [](const ape::Matrix34& bone, const ape::Matrix34& root, float* out) {
        out[0] = bone.translation.x - root.translation.x;
        out[1] = bone.translation.y - root.translation.y;
        out[2] = bone.translation.z - root.translation.z;
    };
    const auto upAxis = [](const ape::Matrix34& bone, float* out) {
        out[0] = bone.yAxis.x;
        out[1] = bone.yAxis.y;
        out[2] = bone.yAxis.z;
    };
    ape::world::ApeObj* object = owner ? owner->object : nullptr;
    ape::world::ApeSkeleton* skeleton = object ? object->GetSkeleton() : nullptr;
    for (uint32_t i = 0; i < eyeCount && skeleton; ++i) {
        Eye& eye = eyes[i];
        if (!eye.material)
            continue;
        const ape::Matrix34* model = skeleton->model;
        const ape::Matrix34& root = model[0];
        position(model[eye.bones[2]], root, &eye.constants[3]);
        position(model[eye.bones[0]], root, &eye.constants[6]);
        upAxis(model[eye.bones[0]], &eye.constants[9]);
        position(model[eye.bones[3]], root, &eye.constants[12]);
        position(model[eye.bones[1]], root, &eye.constants[15]);
        upAxis(model[eye.bones[1]], &eye.constants[18]);
        eye.constants[26] = eye.angle44;
        eye.constants[27] = eye.angle48;

        float lidA = eye.value3C;
        float lidB = eye.value40;
        if (flag80 && eye.blinking != 0.0f) {
            const bool followFirst = flag40 && i != 0;
            if (eye.blinkWait <= 0.0f)
                eye.blinkWait = followFirst ? eyes[0].blinkWait
                                            : ape::RandomRange(eye.blink[0], eye.blink[1], ape::g_gameRandom);
            if (eye.blinkClock < eye.blinkWait)
                eye.blinkClock += dt;
            const float duration = followFirst ? eyes[0].blink[2] : eye.blink[2];
            if (eye.blinkClock >= eye.blinkWait) {
                if (eye.blinkTime <= duration) {
                    eye.blinkTime += dt;
                    const float closed = std::min(eye.blinkTime / duration * 0.5f, 0.5f);
                    lidA = closed;
                    lidB = closed;
                } else {
                    eye.blinkTime = 0.0f;
                    eye.blinkClock = 0.0f;
                    eye.blinkWait = 0.0f;
                }
            }
        }
        eye.constants[24] = lidA;
        eye.constants[25] = lidB;
    }
    entity::AddToComponentSyncList(this);
}

// @func 0x00287874 ProcEyesComponent::AnimEventCallback
void ProcEyesComponent::AnimEventCallback(const char* event, void*, void* context, float value)
{
    auto* eyes = static_cast<ProcEyesComponent*>(context);
    if (eyes)
        eyes->OnAnimEvent(value, event);
}

// @func 0x00287988 ProcEyesComponent::WorldCallback
// NOTE: the console hands the callback the frame time; the port's world
// callbacks do not carry it, so the game's frame time is used.
void ProcEyesComponent::WorldCallback(void*, ProcEyesComponent* eyes)
{
    eyes->UpdateEyes(g_game ? g_game->FrameTime() : 0.0f);
}

} // namespace components
} // namespace sly
