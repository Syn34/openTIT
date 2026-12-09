// openTIT - Paradox boss behaviour (vtable 0x00B0EC30), partial.
#include "sly/levels/ai/AIBehaviours.h"
#include "sly/camera/CameraModes.h"
#include "sly/camera/CameraHooks.h"
#include "agl/AglRenderTarget.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/GameMessages.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudManager.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/levels/ai/AITuning.h"
#include "sly/levels/LevelServices.h"
#include "sly/gameplay/Sequencer.h"
#include "sly/levels/ai/AIHooks.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/entity/Character.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/anim/AnimController.h"
#include "sly/anim/AnimLayer.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/GameEvent.h"

#include <cmath>
#include <cstring>

namespace sly {
namespace levels {
namespace ai {

// @func 0x0005F9DC ParadoxAI::OnDamaged
void ParadoxAI::OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info)
{
    (void)amount; (void)kind; (void)info;
}

// @func 0x0005F9E8 ParadoxAI::GravitySpeed
float ParadoxAI::GravitySpeed()
{
    return 0.0f;
}

// @func 0x0005F9F8 ParadoxAI::OnTauntChance
void ParadoxAI::OnTauntChance() {}

// @func 0x0005FADC ParadoxAI::IsSettled
bool ParadoxAI::IsSettled()
{
    return settled != 0;
}

// @func 0x0005FE2C ParadoxAI::Think
bool ParadoxAI::Think(float dt)
{
    (void)dt;
    return false;
}

// @func 0x0005FA08 ParadoxAI::OnScriptCommand
void ParadoxAI::OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value)
{
    (void)arg1; (void)arg2;
    if (command == 0xCC65890Au) {
        static constexpr uint32_t kCameras[3] = {0x6021F400u, 0x6021F401u, 0x6021F402u};
        const int index = phase == 1 ? 0 : (phase == 2 ? 1 : 2);
        PlayCamera(kCameras[index], g_paradoxCameraInterp);
    }
    settled = 0;
    pendingCommand = command;
    pendingValue = value;
    hasPendingCommand = true;
}

// @func 0x0005BDC0 ParadoxAI::Detach
void ParadoxAI::Detach()
{
    UnregisterListener(entity, true);
    GameWorldSetBossFlag(false);
    Entity* player = PlayerCharacter();
    if (player && fightCamera) {
        player->DetachChild(fightCamera);
        fightCamera->SetActiveVisual(false);
        fightCamera->flags &= ~0x8000u;
    }
    if (strafeMode) {
        fightCamera->RemoveMode(1.0f, strafeMode);
        delete strafeMode;
        strafeMode = nullptr;
    }
    if (cameraMode) {
        fightCamera->RemoveMode(1.0f, cameraMode);
        delete cameraMode;
        cameraMode = nullptr;
    }
    if (player) {
        player->SetScriptState(0xBC1BA9E7u);
        player->SetActive(false);
    }
    AIController::Detach();
}

// @func 0x0005C848 ParadoxAI::UpdateStrafeCamera
// NOTE: the console reads the player without checking that there is one.
void ParadoxAI::UpdateStrafeCamera()
{
    Entity* player = PlayerCharacter();
    const bool wanted = state == 0 || state == 1;
    if (!strafeMode) {
        if (!wanted)
            return;
        strafeMode = new camera::StrafeCameraMode(player->transform.translation.y, fightCamera, player, entity);
        fightCamera->PushMode(0.0f, strafeMode, false);
        return;
    }
    strafeMode->SetSubject(player);
    strafeMode->current.height = strafeMode->target.height = player->transform.translation.y;
    if (!wanted) {
        fightCamera->RemoveMode(0.0f, strafeMode);
        delete strafeMode;
        strafeMode = nullptr;
    }
}

// @func 0x0005E470 ParadoxAI::StartPhaseOne
void ParadoxAI::StartPhaseOne()
{
    phase = 1;
    phaseObjectCount = 0;
    if (arena) {
        static constexpr uint32_t kObjectVars[5] = {0x11A825BAu, 0x7D63B6B9u, 0xE91F47B8u, 0x54DAD8B7u,
                                                    0xC09669B6u};
        auto* script = static_cast<ape::ApeAnimScriptInstance*>(arena->GetAnimScript());
        for (uint32_t name : kObjectVars) {
            auto* var = static_cast<ape::ApeAnimScriptObjectVar*>(script->FindVar(name));
            phaseObjects[phaseObjectCount++] = var ? var->GetObject() : nullptr;
        }
    }
    SetState(0);
}

// @func 0x0005BB20 ParadoxAI::Attach
// NOTE: the console reads the player and the game camera without checks.
void ParadoxAI::Attach(Entity* attached)
{
    AIController::Attach(attached);
    Entity* player = PlayerCharacter();
    fightCamera = g_game->camera;
    fightCamera->RestartBlend(-1.0f);
    fightCamera->resetTimer = 0.1f;
    player->object->SetBoundingRadius(20.0f);
    entity->object->SetBoundingRadius(20.0f);
    hud::SetContext(character, 0xFB7FA14Du);
    RegisterListener(entity, 0xF11D508Eu, true);
    pendingCommand = 0;
    playerHoldTime = 0.0f;
    field_1DC = 0;
    traversalStep = 0;
    phaseObjectCount = 0;
    splineParam = 0.0f;
    tellTime = 0.0f;
    strafeMode = nullptr;
    cameraMode = nullptr;
    field_1E0 = -1;
    phase = 0;
    field_200 = field_1FD = field_1FE = false;
    clashPair = 0;
    field_1FF = false;
    field_1C8 = 1.0f;
    field_1CC = 5.0f;
    field_1D4 = 1;
    field_1BC = 1.0f;
    settled = 1;
    field_202 = cameraOnPlayer = false;
    arena = entity::FindEntity(0x4E16D4BEu);
    static constexpr uint32_t kBars[4] = {0x392E4B66u, 0xF92BBACFu, 0xDD6C1E82u, 0xE573C33Au};
    for (int i = 0; i < 4; ++i)
        bars[i] = hud::CloneElement(hud::Find(kBars[i]), 0x821DC31Fu);
    state = 0;
    EnterState();
}

// @func 0x0005E178 ParadoxAI::StartPhaseTwo
void ParadoxAI::StartPhaseTwo()
{
    phase = 2;
    phaseObjectCount = 0;
    Entity* player = PlayerCharacter();
    BodySync(player->GetComponent00());
    if (arena) {
        static constexpr uint32_t kObjectVars[5] = {0xF9E58103u, 0x65A11202u, 0xD15CA301u, 0xB6B2CE06u,
                                                    0x226E5F05u};
        auto* script = static_cast<ape::ApeAnimScriptInstance*>(arena->GetAnimScript());
        for (uint32_t name : kObjectVars) {
            auto* var = static_cast<ape::ApeAnimScriptObjectVar*>(script->FindVar(name));
            phaseObjects[phaseObjectCount++] = var ? var->GetObject() : nullptr;
        }
    }
    auto* body = static_cast<entity::ScriptedEntity*>(character);
    const float cap = body->maxHealth * 0.666f;
    body->health = std::fmax(0.0f, std::fmin(body->maxHealth, cap));
    SetState(0);
}

// @func 0x0005DBA0 ParadoxAI::StartPhaseThree
void ParadoxAI::StartPhaseThree()
{
    phase = 3;
    Entity* player = PlayerCharacter();
    BodySync(player->GetComponent00());
    phaseObjectCount = 0;
    phaseObjects[0] = static_cast<ape::ApeRefCounted*>(FindSplineDefByName(0x829A7FC5u));
    if (phaseObjects[0])
        phaseObjectCount = 1;
    auto* body = static_cast<entity::ScriptedEntity*>(character);
    const float cap = body->maxHealth * 0.333f;
    body->health = std::fmax(0.0f, std::fmin(body->maxHealth, cap));
    SetState(4);
}

// @func 0x0005DD20 ParadoxAI::StartGrindPhase
void ParadoxAI::StartGrindPhase()
{
    static constexpr uint32_t kGrindSplines[] = {
        0x48A30841u, 0x48A30842u, 0x48A30843u, 0x48A30844u, 0x48A30845u, 0x48A30846u,
        0x48A30847u, 0x48A30848u, 0x48A30849u, 0xCBBE000Fu, 0xCBBE0010u,
    };
    phase = 3;
    Entity* player = PlayerCharacter();
    if (player && !player->HasTypeBit(1))
        player = nullptr;
    BodySync(player ? player->GetComponent00() : nullptr);
    phaseObjectCount = 0;
    traversalStep = 0;
    splineParam = g_paradoxGrindInitialLead;
    for (uint32_t name : kGrindSplines)
        phaseObjects[phaseObjectCount++] = static_cast<ape::ApeRefCounted*>(FindSplineDefByName(name));
    auto* body = static_cast<entity::ScriptedEntity*>(character);
    const float cap = body->maxHealth * 0.333f;
    body->health = std::fmax(0.0f, std::fmin(body->maxHealth, cap));
    SetState(2);
}

// @func 0x0005BFD0 ParadoxAI::PlayClashPair
void ParadoxAI::PlayClashPair()
{
    // NOTE: the clip names are not in the binary.
    static const uint32_t kPlayerClips[4] = { 0xC7C116DAu, 0xC7C116DBu, 0xC7C116DCu, 0xC7C116DDu };
    static const uint32_t kParadoxClips[4] = { 0xACDA2FD8u, 0xACDA2FD9u, 0xACDA2FDAu, 0xACDA2FDBu };
    clashPair = (clashPair + ape::RandomInt(ape::g_gameRandom, 0, 2) + 1) % 4;
    Entity* player = PlayerCharacter();
    CharacterPlayClip(player->GetCharacterComponent(), kPlayerClips[clashPair]);
    const uint32_t clip = kParadoxClips[clashPair];
    if (CharacterPlayClip(characterComp, clip))
        currentClip = clip;
}

namespace {
// Cut scene of phases 1-16 (0x00AC034C); the debug tuning picks a test
// sequence instead. NOTE: the sequence names are not in the binary, and the
// console indexes the table with any phase.
uint32_t PhaseSequence(int phase)
{
    static const uint32_t kPhaseSequences[16] = {
        0xC27D9DF3u, 0xC27D9DF4u, 0xC27D9DF5u, 0xC27D9DF6u, 0xC27D9DF7u, 0xC27D9DF8u,
        0xC27D9DF9u, 0xC27D9DFAu, 0xC27D9DFBu, 0x8D36209Du, 0x8D36209Eu, 0x8D36209Fu,
        0x8D3620A0u, 0x8D3620A1u, 0x8D3620A2u, 0x8D3620A3u,
    };
    if (g_paradoxDebugTestSequence)
        return 0x1840AF90u;
    return phase >= 1 && phase <= 16 ? kPhaseSequences[phase - 1] : 0u;
}
} // namespace

// NOTE: phase 3 keeps spline instances in the phase object list.
ape::world::ApeSplineInstance* ParadoxAI::PhaseSpline(int index) const
{
    return reinterpret_cast<ape::world::ApeSplineInstance*>(phaseObjects[index]);
}

namespace {
constexpr float kSplineStandParam = 0.25f;
constexpr uint32_t kClip_GrindJumpDown = 0x1F78BD35u;
constexpr uint32_t kClip_GrindJumpUp = 0xCFF54A8Eu;

// Frame facing along `tangent`, upright: x is the horizontal side.
ape::Matrix34 FrameAlong(const ape::Vec3& tangent, const ape::Vec3& position)
{
    ape::Vec3 side = {tangent.z, 0.0f, -tangent.x, 0.0f};
    const float inverse = 1.0f / std::sqrt(side.x * side.x + side.z * side.z);
    side = {side.x * inverse, 0.0f, side.z * inverse, 0.0f};
    ape::Matrix34 frame;
    frame.xAxis = side;
    frame.yAxis = {tangent.y * side.z - tangent.z * side.y, tangent.z * side.x - tangent.x * side.z,
                   tangent.x * side.y - tangent.y * side.x, 0.0f};
    frame.zAxis = {tangent.x, tangent.y, tangent.z, 0.0f};
    frame.translation = {position.x, position.y, position.z, 0.0f};
    return frame;
}

void SetFrameKeepPads(ape::Matrix34& out, const ape::Matrix34& in)
{
    out.xAxis = {in.xAxis.x, in.xAxis.y, in.xAxis.z, out.xAxis.pad};
    out.yAxis = {in.yAxis.x, in.yAxis.y, in.yAxis.z, out.yAxis.pad};
    out.zAxis = {in.zAxis.x, in.zAxis.y, in.zAxis.z, out.zAxis.pad};
    out.translation = {in.translation.x, in.translation.y, in.translation.z, out.translation.pad};
}
} // namespace

// @func 0x0005CA28 ParadoxAI::UpdateSplineMove
void ParadoxAI::UpdateSplineMove(float dt)
{
    Entity* player = PlayerCharacter();
    if (phaseObjectCount <= 0)
        return;
    ape::Vec3 position{}, tangent{};
    PhaseSpline(traversalStep)->Evaluate(kSplineStandParam, position, tangent, false);

    switch (state) {
    case 0:
    case 12:
        SetFrameKeepPads(transform, FrameAlong(tangent, position));
        return;
    case 1: {
        // Jumping over from the previous spline: an arc at least two metres
        // high, timed by the jump clip.
        ape::Vec3 from{};
        PhaseSpline(traversalStep - 1)->EvaluatePosition(kSplineStandParam, from, false);
        const ape::Vec3 delta = {position.x - from.x, position.y - from.y, position.z - from.z, 0.0f};
        const float duration = static_cast<components::AnimComponent*>(characterComp)->LayerDuration(0);
        const float height = delta.y >= 2.0f ? delta.y : 2.0f;
        float s = (stateTime - 0.32f) / (duration - 0.72f);
        s = std::fmax(0.0f, std::fmin(1.0f, s));
        transform.translation.x = from.x + delta.x * s;
        transform.translation.y = from.y + delta.y * s + ape::FastSin(s * 3.1415927f) * height;
        transform.translation.z = from.z + delta.z * s;
        SetFacing(s < 1.0f ? delta : tangent);
        return;
    }
    case 2:
    case 3: {
        // Grinding along the spline.
        auto* def = static_cast<ape::world::ApeSplineDef*>(PhaseSpline(traversalStep)->GetDef());
        splineParam += g_paradoxGrindSpeed / def->m_spline.GetLength() * dt;
        if (splineParam > g_paradoxGrindJumpLead && state == 2 && traversalStep + 1 < phaseObjectCount) {
            // Over to the next spline: the jump goes down or up.
            ++traversalStep;
            ape::world::ApeSplineInstance* next = PhaseSpline(traversalStep);
            splineParam = next->FindClosestParam(transform.translation, nullptr, nullptr);
            ape::Vec3 landing{};
            next->EvaluatePosition(splineParam, landing, false);
            grindJumpFrom = transform.translation;
            SetState(3);
            const uint32_t clip = landing.z < grindJumpFrom.z ? kClip_GrindJumpDown : kClip_GrindJumpUp;
            if (static_cast<components::AnimComponent*>(characterComp)->PlayAnim(1.0f, kSplineStandParam, 0.0f, 0.0f,
                                                                                   clip, 0, false, -1))
                currentClip = clip;
        }
        splineParam = std::fmin(splineParam, 1.0f);
        PhaseSpline(traversalStep)->Evaluate(splineParam, position, tangent, false);
        if (state == 3) {
            // The jump blends height and depth over from where it started.
            float s = (static_cast<components::AnimComponent*>(characterComp)->Progress(0) - 0.27f) / 0.46f;
            s = std::fmax(0.0f, std::fmin(1.0f, s));
            position.z = (position.z - grindJumpFrom.z) * s + grindJumpFrom.z;
            position.y = (position.y - grindJumpFrom.y) * s + grindJumpFrom.y;
        }
        // On his side: a quarter turn about the vertical.
        ape::Matrix34 frame = FrameAlong(tangent, position);
        ape::Matrix34 turn;
        ape::MatrixAxisAngle(-1.5707964f, turn, {0.0f, 1.0f, 0.0f, 0.0f});
        turn.translation = {0.0f, 0.0f, 0.0f, 0.0f};
        ape::Matrix34PreMultiply(frame, turn);
        SetFrameKeepPads(transform, frame);
        return;
    }
    default: {
        // Standing on the spline, the player four metres ahead facing him.
        const ape::Matrix34 frame = FrameAlong(tangent, position);
        SetFrameKeepPads(transform, frame);
        ape::Matrix34 facingBack;
        facingBack.xAxis = {-frame.xAxis.x, -frame.xAxis.y, -frame.xAxis.z, 0.0f};
        facingBack.yAxis = frame.yAxis;
        facingBack.zAxis = {-tangent.x, -tangent.y, -tangent.z, 0.0f};
        facingBack.translation = {position.x + tangent.x * 4.0f, position.y + tangent.y * 4.0f,
                                  position.z + tangent.z * 4.0f, 0.0f};
        if (player)
            player->SetTransform(facingBack);
        return;
    }
    }
}

// @func 0x0005D728 ParadoxAI::Update
void ParadoxAI::Update(float dt)
{
    AIController::Update(dt);
    Entity* player = PlayerCharacter();
    if (!player || !g_game || !g_game->camera)
        return;
    fightCamera = g_game->camera;
    if (pendingCommand) {
        // Commands run one think after they came in.
        if (!hasPendingCommand) {
            RunCommand(pendingCommand, pendingValue);
            pendingCommand = 0;
        } else {
            hasPendingCommand = false;
        }
    }
    UpdateSplineMove(dt);
    UpdateStrafeCamera();
    if (field_1FD && stateTime > field_1D8 + 1.0f) {
        settled = 1;
        field_1FD = false;
    }

    // The attack tell slows everything down.
    float speed = 1.0f;
    if (tellTime > 0.0f) {
        tellTime -= dt;
        speed = g_paradoxAttackTellTimeScale >= 0.01f ? float(g_paradoxAttackTellTimeScale) : 0.01f;
    }
    static_cast<components::AnimComponent*>(character->GetCharacterComponent())->SetLayerSpeed(speed, 0);
    static_cast<components::AnimComponent*>(player->GetCharacterComponent())->SetLayerSpeed(speed, 0);
    if (auto* controller = static_cast<anim::AnimController*>(fightCamera->animController)) {
        if (anim::AnimLayer* layer = controller->FindLayer(0))
            layer->SetPlaybackSpeed(speed);
    }

    if (field_1FF) {
        field_1C4 += dt;
        if (field_1C4 > field_1C8) {
            field_1FF = false;
            bars[field_1D4]->Show(true, true, false);
            if (state == 7) {
                field_1E8 = 0xB3AA2A42u;
                SetState(8);
            } else if (state == 10) {
                EntitySetScriptState(player, 0x24099D19u);
                const uint32_t sequence = PhaseSequence(phase);
                gameplay::StopSequenceByName(sequence);
                g_game->QueueCutscene(sequence, 0x7719A548u, true, nullptr, 0, 0, nullptr, false, false, false);
                SetState(6);
            }
        }
    }
    if (playerHoldTime > 0.0f) {
        playerHoldTime -= dt;
        static_cast<components::PhysicsComponent*>(player->GetComponent00())->StopMotion();
    }
    HandleQteInput();
}

// @func 0x0005FAF8 ParadoxAI::ChooseState
void ParadoxAI::ChooseState()
{
    switch (state) {
    case 9:
        if (CharacterPlayClip(characterComp, 0xF0C73C6Au))
            currentClip = 0xF0C73C6Au;
        break;
    case 8: {
        if (!(stateTime > 0.1f))
            break;
        const uint32_t sequence = PhaseSequence(phase);
        gameplay::StopSequenceByName(sequence);
        g_game->QueueCutscene(sequence, 0x7719A548u, true, nullptr, 0, 0, nullptr, false, false, false);
        SetState(6);
        break;
    }
    case 6: {
        if (CharacterPlayClip(characterComp, 0xB461C8E5u))
            currentClip = 0xB461C8E5u;
        Entity* player = PlayerCharacter();
        CharacterPlayClip(player->GetCharacterComponent(), 0xB461C8E5u);
        break;
    }
    case 3:
        SetState(2);
        break;
    case 1:
        SetState(0);
        break;
    default:
        break;
    }
}

// @func 0x0005D418 ParadoxAI::RunCommand
void ParadoxAI::RunCommand(uint32_t command, float value)
{
    switch (command) {
    case 0x7DC65D58u: {
        settled = 0;
        field_1CC = value;
        const auto* paradox = static_cast<const entity::ScriptedEntity*>(character);
        float threshold = 0.0f;
        if (phase == 1)
            threshold = paradox->maxHealth * 0.666f;
        else if (phase == 2)
            threshold = paradox->maxHealth * 0.333f;
        if (paradox->health - g_paradoxDamageToParadox <= threshold)
            settled = 1;
        else
            SetState(9);
        break;
    }
    case 0x03D3B14Du:
        settled = 0;
        field_1CC = value;
        SetState(7);
        break;
    case 0x989ED0A3u:
        settled = 0;
        field_1CC = value;
        SetState(10);
        break;
    case 0xCC65890Au:
        if (field_1FF) {
            field_1FF = false;
            bars[field_1D4]->Show(true, true, false);
        }
        if (field_1FE) {
            settled = 1;
            field_1FE = false;
            break;
        }
        settled = 0;
        field_1D4 = 1;
        HideCurrentBar();
        field_1FD = true;
        field_1D8 = value;
        break;
    default:
        break;
    }
}

// @func 0x0005C228 ParadoxAI::HandleQteInput
void ParadoxAI::HandleQteInput()
{
    // The QTE button pressed this frame (the later tests win).
    const AppPlayer& pad = GetAppRuntime().players[0];
    const uint32_t pressed = pad.inputFlags & pad.inputMask;
    int button = -1;
    if (pressed & 0x20)
        button = 1;
    if (pressed & 0x80)
        button = 0;
    if (pressed & 0x40)
        button = 2;
    if (pressed & 0x10)
        button = 3;
    if (button == -1)
        return;
    if (button == int(field_1D4))
        field_1C4 = 0.0f;

    constexpr uint32_t kClip_StrikeA = 0xEBEB4CD1u;
    constexpr uint32_t kClip_StrikeB = 0xCA791BDAu;
    constexpr uint32_t kClip_Clash = 0xB461C8E5u;
    if (state == 9 && button == 1 && (field_1FC || currentClip == 0xF0C73C6Au)) {
        const auto* paradox = static_cast<const entity::ScriptedEntity*>(character);
        float threshold = 0.0f;
        if (phase == 1)
            threshold = paradox->maxHealth * 0.666f;
        else if (phase == 2)
            threshold = paradox->maxHealth * 0.333f;
        if (paradox->health - g_paradoxDamageToParadox <= threshold) {
            settled = 1;
            SetState(6);
        } else {
            // Paradox and the player trade the two strike clips.
            const uint32_t clip = currentClip == kClip_StrikeA ? kClip_StrikeB : kClip_StrikeA;
            auto* anim = static_cast<components::AnimComponent*>(characterComp);
            if (anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, false, 0))
                currentClip = clip;
            Entity* player = g_game->PlayerCharacter(0);
            if (player && player->HasTypeBit(1))   // NOTE: unchecked on the console
                static_cast<components::AnimComponent*>(player->GetCharacterComponent())
                    ->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, false, 0);
        }
        field_1FC = false;
    }

    if (field_1FD && button == 1) {
        if (currentClip != kClip_Clash && !field_1FC)
            return;
        if (stateTime > field_1D8) {
            settled = 1;
            field_1FD = false;
        } else {
            PlayClashPair();
            field_1FC = false;
        }
        return;
    }

    if (field_1E0 == -1)
        return;
    if (button != field_1E0) {
        if (g_paradoxPunishIncorrectInput)
            tellTime = 0.0f;
        return;
    }
    StartOneShotScript(0x3DD810B9u);
    bars[field_1E0]->Show(true, true, false);
    field_1E0 = -1;
    tellTime = 0.0f;
    if (!g_paradoxCameraUseRandom)
        return;
    const anim::AnimController* controller = static_cast<const anim::AnimController*>(fightCamera->animController);
    const anim::AnimLayer* layer = controller ? controller->FindLayer(0) : nullptr;
    if (layer && !layer->IsDone(true))
        return;
    static constexpr uint32_t kCameraClips[4] = {0x53CA961Du, 0x53CA961Eu, 0x53CA961Fu, 0x53CA9620u};
    const int pick = ape::RandomInt(ape::g_gameRandom, 0, 3);
    fightCamera->PlayClipByHash(1.0f, 0.25f, 0.0f, kCameraClips[pick], 0, false, 0);
}

// @func 0x0005E990 ParadoxAI::PlayCamera
void ParadoxAI::PlayCamera(uint32_t name, float interp)
{
    if (cameraMode) {
        fightCamera->RemoveMode(1.0f, cameraMode);
        delete cameraMode;
        cameraMode = nullptr;
    }
    Entity* player = g_game->PlayerCharacter(0);
    if (player && !player->HasTypeBit(1))
        player = nullptr;
    if (!cameraOnPlayer) {
        field_202 = false;
        cameraOnPlayer = true;
        entity::EntityChildLink link;
        link.offset = {0.0f, 0.0f, 0.0f, 0.0f};
        link.rotation = {0.0f, 0.0f, 0.0f, 1.0f};
        link.flags = entity::kChild_ForwardAnim;
        link.child = fightCamera;
        if (player)   // NOTE: the console attaches to a missing player too
            player->AttachChild(link);
        fightCamera->SetActiveVisual(true);
        fightCamera->flags |= 0x8000u;
    }
    if (phase == 3) {
        // Clip -> phase 3 clip (table 0x00F5583C). NOTE: clip names not known.
        static constexpr uint32_t kPhase3Clips[16][2] = {
            {0x8A575100u, 0xB72AE431u}, {0x8A575101u, 0xB72AE432u}, {0x8A575102u, 0xB72AE433u},
            {0x8A575103u, 0xB72AE434u}, {0xFED8165Au, 0xA45CA90Bu}, {0xFED8165Bu, 0xA45CA90Cu},
            {0xFED8165Cu, 0xA45CA90Du}, {0xFED8165Du, 0xA45CA90Eu}, {0x93BAA604u, 0xD9F630F5u},
            {0xD0D1BD94u, 0x4F623183u}, {0xA1EA2A8Du, 0x2094CE3Cu}, {0xB6947C85u, 0xB6DCE0F4u},
            {0x81BF7A01u, 0x3FB14BB2u}, {0x8BFDAFB1u, 0x745D40E2u}, {0x507D9318u, 0x8DCE1887u},
            {0x0B2BAE90u, 0x276EE2BFu},
        };
        for (const auto& clip : kPhase3Clips) {
            if (clip[0] == name) {
                name = clip[1];
                break;
            }
        }
    }
    fightCamera->PlayClipByHash(1.0f, interp, 0.0f, name, 0, false, 0);
}

// @func 0x0005FE40 ParadoxAI::FreezeCamera
void ParadoxAI::FreezeCamera()
{
    if (cameraOnPlayer) {
        cameraOnPlayer = false;
        // NOTE: the console detaches from a missing player too.
        if (Entity* player = PlayerCharacter())
            player->DetachChild(fightCamera);
        fightCamera->SetActiveVisual(false);
        fightCamera->flags &= ~0x8000u;
    }
    if (cameraMode) {
        fightCamera->RemoveMode(1.0f, cameraMode);
        delete cameraMode;
        cameraMode = nullptr;
    }
    // The main view's camera frame (camera to world) turned to the camera
    // mode convention: x and z flipped.
    const agl::AglRenderTarget* view = camera::MainRenderTarget();
    auto* mode = new camera::FixedCameraMode(fightCamera);
    const ape::Matrix34& frame = view->camera;
    mode->transform.xAxis = { -frame.xAxis.x, -frame.xAxis.y, -frame.xAxis.z, 0.0f };
    mode->transform.yAxis = { frame.yAxis.x, frame.yAxis.y, frame.yAxis.z, 0.0f };
    mode->transform.zAxis = { -frame.zAxis.x, -frame.zAxis.y, -frame.zAxis.z, 0.0f };
    mode->transform.translation = { frame.translation.x, frame.translation.y, frame.translation.z, 0.0f };
    mode->fov = view->fov * 57.295776f;
    mode->dofEnabled = false;
    mode->dofIterations = 1;
    mode->dofBlendAlpha = 0.0f;
    mode->dofRange = 0.0f;
    mode->focusDistance = 0.0f;
    cameraMode = mode;
    fightCamera->PushMode(0.0f, mode, false);
}

// @func 0x00060100 ParadoxAI::BeginPhaseSequence
void ParadoxAI::BeginPhaseSequence()
{
    if (field_200)
        return;
    field_200 = true;
    fightCamera = g_game->camera;
    Entity* player = PlayerCharacter();
    if (player && player->HasTypeBit(1) && player->HasTypeBit(3)) {
        auto* character = static_cast<entity::Character*>(player);
        character->flags3C8 |= entity::Character::kFlag3C8_NoCostume;
        character->AttachWeapon(0xFE11127Cu);   // NOTE: weapon definition, name unknown
        character->SetActive(true);
        character->SetScriptState(0x24099D19u);
    }
    GameWorldSetBossFlag(true);
}

// The bar hides with the clip matching its slot.
void ParadoxAI::HideCurrentBar()
{
    if (field_1FF)
        return;
    static const uint32_t kHideClips[4] = {0x02759C22u, 0xD5B26659u, 0xBAAB5A86u, 0xB3C5E8CEu};
    field_1FF = true;
    field_1C4 = -field_1BC;
    hud::HudObject* bar = bars[field_1D4];
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};
    // NOTE: the console passes an unset register as ShowText's flag.
    bar->ShowText(-1.0f, nullptr, true, false, nullptr, kNoTint);
    hud::PlayHudClip(bar->animController, kHideClips[field_1D4], 1.0f, true);
}

void ParadoxAI::ShowPromptBar(int32_t bar)
{
    if (state != 6)
        return;
    if (field_1FF) {
        field_1FF = false;
        bars[field_1D4]->Show(true, true, false);
    }
    field_1FD = false;
    if (field_1E0 != -1)
        bars[field_1E0]->Show(false, true, false);
    field_1E0 = bar;
    if (bar != -1) {
        static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // engine colour 0x01164CA4
        bars[bar]->ShowText(-1.0f, nullptr, true, false, nullptr, kNoTint);
    }
}

// @func 0x0005ECB8 ParadoxAI::OnMessage
void ParadoxAI::OnMessage(const entity::EntityMessage& msg)
{
    Entity* player = PlayerCharacter();
    if (!player || !player->HasTypeBit(1))
        return;
    float value;
    std::memcpy(&value, &msg.argument, sizeof(value));
    auto* self = static_cast<entity::ScriptedEntity*>(character);
    auto* playerEntity = static_cast<entity::ScriptedEntity*>(player);

    switch (msg.id) {
    case 0x8EF8C28Fu:   // which bar is current
        if (field_1FF) {
            field_1FF = false;
            bars[field_1D4]->Show(true, true, false);
        }
        if (msg.argument == 0x767FB0D0u)
            field_1D4 = 2;
        else if (msg.argument == 0x58u)
            field_1D4 = 0;
        else if (msg.argument == 0x87EBFA08u)
            field_1D4 = 3;
        else
            field_1D4 = 1;
        break;
    case 0xC29A66F0u:   // prompt bars 0-3
        ShowPromptBar(0);
        field_1E8 = msg.argument;
        break;
    case 0x71954585u:
        ShowPromptBar(1);
        field_1E8 = msg.argument;
        break;
    case 0x55D5A938u:
        ShowPromptBar(2);
        field_1E8 = msg.argument;
        break;
    case 0xE9A57870u:
        ShowPromptBar(3);
        field_1E8 = msg.argument;
        break;
    case 0x6EFBD12Bu:   // a random prompt bar
        ShowPromptBar(ape::RandomInt(ape::g_gameRandom, 0, 3));
        field_1E8 = msg.argument;
        break;
    case 0x51B7B11Du:
        HideCurrentBar();
        field_1E8 = msg.argument;
        break;
    case 0x5944459Fu:
        if (field_1FF) {
            field_1FF = false;
            bars[field_1D4]->Show(true, true, false);
        }
        break;
    case 0x1FD78F97u:   // the prompt was answered
        if (field_1E0 != -1) {
            bars[field_1E0]->Show(true, true, false);
            field_1E0 = -1;
            tellTime = 0.0f;
            SetState(8);
        }
        break;
    case 0xEE1B3532u:   // the attack tell starts while a prompt shows
        if (field_1E0 != -1)
            tellTime = field_1BC;
        break;
    case 0xD6F80AE3u:
        field_1FC = true;
        break;
    case 0x2DF03D35u:
        field_1BC = value;
        break;
    case 0x65FA9638u:
        field_1C8 = value;
        break;
    case 0x7F2181B1u:
        field_1CC = value;
        break;
    case 0xC464D6B8u:
        PlayCamera(msg.argument, 0.5f);
        break;
    case 0x26472A8Cu:   // a clip on the player
        static_cast<components::AnimComponent*>(player->GetCharacterComponent())
            ->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, msg.argument, 0, false, -1);
        break;
    case 0x0020CF1Eu:   // the player dies
        playerEntity->Damage(10000.0f, nullptr, 0);
        break;
    case 0x663B72DBu:   // Paradox hits the player; a fatal hit loses the fight
        if (playerEntity->health <= float(g_paradoxDamageToSly))
            SetState(13);
        else
            playerEntity->Damage(float(g_paradoxDamageToSly), nullptr, 0);
        break;
    case 0xC2973A15u:   // the player hits Paradox
        self->Damage(float(g_paradoxDamageToParadox), nullptr, 0);
        hud::SnapMeterA();
        break;
    case 0x0020CF7Bu:
        SetState(13);
        break;
    case 0xDC851392u:   // a phase spline by name
        phaseObjects[phaseObjectCount++] =
            reinterpret_cast<ape::ApeRefCounted*>(FindLevelSplineInstance(msg.argument));
        break;
    case 0x6B52B944u: { // play the phase's cut scene
        field_1FE = true;
        const uint32_t sequence = PhaseSequence(phase);
        gameplay::StopSequenceByName(sequence);
        g_game->QueueCutscene(sequence, 0x7719A548u, true, nullptr, 0, 0, nullptr, false, false, false);
        SetState(6);
        break;
    }
    case 0x7148897Cu: { // the phase sequence is over
        FinishPhaseSequence();
        GameEvent event{};
        const uint32_t defName = character->def ? character->def->nameHash : 0;
        InitEvent01(event, AsWorldObject(character), defName, 0x644237FAu, 0, 0, 0);
        g_game->RecordEvent(0xFFFFFFFFu, event);
        field_1DC = 0;
        traversalStep = 0;
        phaseObjectCount = 0;
        SetState(12);
        break;
    }
    case 0xB29AE497u:
        StartPhaseThree();
        break;
    case 0x906E7485u:
        StartGrindPhase();
        break;
    case 0x906E7484u:
        StartPhaseTwo();
        break;
    case 0x906E7483u:
        StartPhaseOne();
        break;
    default:
        break;
    }
    AIController::OnMessage(msg);
}

// @func 0x00060238 ParadoxAI::EnterState
void ParadoxAI::EnterState()
{
    AIController::EnterState();
    Entity* player = PlayerCharacter();
    EntityComponent* playerComp = player ? player->GetCharacterComponent() : nullptr;
    // Paradox's clip (remembered when it plays) and the same clip on the player.
    auto playBoth = [&](uint32_t clip, uint32_t playerClip) {
        if (CharacterPlayClip(characterComp, clip))
            currentClip = clip;
        CharacterPlayClip(playerComp, playerClip);
    };
    switch (state) {
    case 0:
    case 1:
    case 2: {
        static const uint32_t kIdleClips[3] = {0x002237D4u, 0x0022EC2Eu, 0x040EE6F4u};
        if (CharacterPlayClip(characterComp, kIdleClips[state]))
            currentClip = kIdleClips[state];
        break;
    }
    case 4:
        BeginPhaseSequence();
        PlayCamera(phase == 1 ? 0x1465EC4Du : phase == 2 ? 0x1465EC4Eu : 0x1465EC4Fu, 0.5f);
        CharacterPlayClip(playerComp, 0xD867A40Au);
        if (CharacterPlayClip(characterComp, 0xB461C8E5u))
            currentClip = 0xB461C8E5u;
        break;
    case 5:
        HideCurrentBar();
        field_1FD = true;
        playBoth(0xB461C8E5u, 0xB461C8E5u);
        break;
    case 6:
        playBoth(0xB461C8E5u, 0xB461C8E5u);
        break;
    case 7:
        CharacterPlayClip(playerComp, 0xD786425Cu);
        if (CharacterPlayClip(characterComp, 0xD786425Cu))
            currentClip = 0xD786425Cu;
        HideCurrentBar();
        break;
    case 8:
        fightCamera->PlayClipByHash(1.0f, 0.25f, 0.0f, 0x80F6B974u, 0, false);
        gameplay::SetSequenceEnabled(PhaseSequence(phase), false, true);
        entity->SetAnimPaused(0, true);
        if (player)
            player->SetAnimPaused(0, true);
        StartOneShotScript(0xB48D49E4u);
        StartOneShotScript(field_1E8);
        break;
    case 9:
        CharacterPlayClip(playerComp, 0xF0C73C6Au);
        if (CharacterPlayClip(characterComp, 0xF0C73C6Au))
            currentClip = 0xF0C73C6Au;
        HideCurrentBar();
        break;
    case 10:
        if (player)
            player->SetScriptState(0xBC1BA9E7u);
        playBoth(0xF0C73C6Au, 0x8E8C15DCu);
        HideCurrentBar();
        break;
    case 11:
        playBoth(0x2E815FE0u, 0x2E815FE0u);
        break;
    case 13:
        if (player)
            player->SetCullDistance(0.01f, true);
        entity->SetCullDistance(0.01f, true);
        FreezeCamera();
        if (g_game->requestedMainState == 1 && g_game->GetState(1) != 5)
            g_game->ChangeState(1, 5);
        break;
    default:
        break;
    }
}

// @func 0x00061178 ParadoxAI::UpdateState
void ParadoxAI::UpdateState(float dt)
{
    const float elapsed = stateTime + dt;
    Entity* player = PlayerCharacter();
    float distance = 1e30f;   // NOTE: the console assumes a player
    if (player) {
        const ape::Vec3& a = player->Position();
        const ape::Vec3& b = Position();
        distance = std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
    }

    switch (state) {
    case 7:
    case 10:
        if (elapsed > field_1CC) {
            if (field_1FF) {
                field_1FF = false;
                bars[field_1D4]->Show(true, true, false);
            }
            SetState(6);
        }
        break;
    case 9:
        if (elapsed > field_1CC) {
            field_1FE = true;
            const uint32_t sequence = PhaseSequence(phase);
            gameplay::StopSequenceByName(sequence);
            g_game->QueueCutscene(sequence, 0x7719A548u, true, nullptr, 0, 0, nullptr, false, false, false);
            SetState(6);
        }
        break;
    case 4: {
        // The clash clip on the fight camera has played out.
        const anim::AnimController* controller =
            static_cast<const anim::AnimController*>(fightCamera->animController);
        const anim::AnimLayer* layer = controller ? controller->FindLayer(0) : nullptr;
        if (!layer || layer->IsDone(true)) {
            const uint32_t sequence = PhaseSequence(phase);
            gameplay::StopSequenceByName(sequence);
            g_game->QueueCutscene(sequence, 0x7719A548u, true, nullptr, 0, 0, nullptr, false, false, false);
            SetState(6);
        }
        break;
    }
    case 0:
        if (phase == 3)
            break;
        if (phaseObjectCount < 1 || traversalStep >= phaseObjectCount - 1) {
            if (distance < 4.5f && player && entity::EntityGetState(player, 0) == 3)
                SetState(4);
        } else if (distance < g_paradoxTraversalDist) {
            // NOTE: the console takes the state from a five-entry table per
            // phase; later steps read past it.
            const uint32_t first = phase == 1 ? 0x45E667DCu : 0x3A2FD8FBu;
            arena->SetScriptState(first + static_cast<uint32_t>(traversalStep));
            ++traversalStep;
            SetState(1);
        }
        break;
    default:
        break;
    }
}

// @func 0x000616C4 ParadoxAI::ExitState
void ParadoxAI::ExitState()
{
    switch (state) {
    case 7:
    case 10:
        settled = 1;
        if (field_1FF) {
            field_1FF = false;
            bars[field_1D4]->Show(true, true, false);
        }
        break;
    case 8:
        gameplay::StopSequenceByName(PhaseSequence(phase));
        break;
    case 6:
        tellTime = 0.0f;
        break;
    default:
        break;
    }
}

// @func 0x0005E6A4 ParadoxAI::FinishPhaseSequence
void ParadoxAI::FinishPhaseSequence()
{
    if (!field_200)
        return;
    field_200 = false;
    if (field_1FF) {
        field_1FF = false;
        bars[field_1D4]->Show(true, true, false);
    }
    Entity* player = PlayerCharacter();
    Entity* character = player && player->HasTypeBit(3) ? player : nullptr;
    if (cameraOnPlayer) {
        cameraOnPlayer = false;
        if (player)
            player->DetachChild(fightCamera);
        fightCamera->SetActiveVisual(false);
        fightCamera->flags &= ~0x8000u;
    }
    if (character) {
        static_cast<entity::Character*>(character)->flags3C8 &= ~entity::Character::kFlag3C8_NoCostume;
        character->SetActive(false);
        character->SetScriptState(0xBC1BA9E7u);
        BodySync(character->GetComponent00());
    }
    field_1FD = false;
    gameplay::StopSequenceByName(PhaseSequence(phase));
    GameWorldSetBossFlag(false);
}

} // namespace ai
} // namespace levels
} // namespace sly
