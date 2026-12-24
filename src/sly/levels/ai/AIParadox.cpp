// openTIT - Paradox boss behaviour (vtable 0x00B0EC30), partial.
#include "sly/levels/ai/AIBehaviours.h"
#include "ape/core/ApeString.h"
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
    if (command == ape::NameHash("PlayerAttacks")) {
        static constexpr uint32_t kCameras[3] = {ape::NameHash("Fencing_Global_Camera_Round01"), ape::NameHash("Fencing_Global_Camera_Round02"), ape::NameHash("Fencing_Global_Camera_Round03")};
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
        player->SetScriptState(ape::NameHash("ReturnCaneToNormal"));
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
        static constexpr uint32_t kObjectVars[5] = {ape::NameHash("Arm5_Spline1"), ape::NameHash("Arm4_Spline1"), ape::NameHash("Arm3_Spline1"), ape::NameHash("Arm2_Spline1"),
                                                    ape::NameHash("Arm1_Spline1")};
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
    hud::SetContext(character, ape::NameHash("Paradox"));
    RegisterListener(entity, ape::NameHash("Fencing"), true);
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
    qteMaxTimeBetweenPresses = 1.0f;
    qteButtonMashDuration = 5.0f;
    field_1D4 = 1;
    qteInputTime = 1.0f;
    settled = 1;
    field_202 = cameraOnPlayer = false;
    arena = entity::FindEntity(ape::NameHash("INST_Hovercraft01"));
    static constexpr uint32_t kBars[4] = {ape::NameHash("ButtonX"), ape::NameHash("ButtonSquare"), ape::NameHash("ButtonCircle"), ape::NameHash("ButtonTriangle")};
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
        static constexpr uint32_t kObjectVars[5] = {ape::NameHash("Stage2_Arm3_Spline1"), ape::NameHash("Stage2_Arm2_Spline1"), ape::NameHash("Stage2_Arm1_Spline1"), ape::NameHash("Stage2_Arm6_Spline1"),
                                                    ape::NameHash("Stage2_Arm5_Spline1")};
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
    phaseObjects[0] = static_cast<ape::ApeRefCounted*>(FindSplineDefByName(ape::NameHash("Spline_RailRound3")));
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
        ape::NameHash("Spline_BlimpGrind01"), ape::NameHash("Spline_BlimpGrind02"), ape::NameHash("Spline_BlimpGrind03"), ape::NameHash("Spline_BlimpGrind04"), ape::NameHash("Spline_BlimpGrind05"), ape::NameHash("Spline_BlimpGrind06"),
        ape::NameHash("Spline_BlimpGrind07"), ape::NameHash("Spline_BlimpGrind08"), ape::NameHash("Spline_BlimpGrind09"), ape::NameHash("Spline_BlimpGrind010"), ape::NameHash("Spline_BlimpGrind011"),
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
    static const uint32_t kPlayerClips[4] = { ape::NameHash("Fencing_Attack01"), ape::NameHash("Fencing_Attack02"), ape::NameHash("Fencing_Attack03"), ape::NameHash("Fencing_Attack04") };
    static const uint32_t kParadoxClips[4] = { ape::NameHash("Fencing_Parry01"), ape::NameHash("Fencing_Parry02"), ape::NameHash("Fencing_Parry03"), ape::NameHash("Fencing_Parry04") };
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
        ape::NameHash("ParadoxFencingSeq1"), ape::NameHash("ParadoxFencingSeq2"), ape::NameHash("ParadoxFencingSeq3"), 0xC27D9DF6u, 0xC27D9DF7u, 0xC27D9DF8u,
        0xC27D9DF9u, 0xC27D9DFAu, 0xC27D9DFBu, ape::NameHash("ParadoxFencingSeq10"), ape::NameHash("ParadoxFencingSeq11"), ape::NameHash("ParadoxFencingSeq12"),
        ape::NameHash("ParadoxFencingSeq13"), ape::NameHash("ParadoxFencingSeq14"), ape::NameHash("ParadoxFencingSeq15"), ape::NameHash("ParadoxFencingSeq16"),
    };
    if (g_paradoxDebugTestSequence)
        return ape::NameHash("ParadoxFencingSeqTest");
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
constexpr uint32_t kClip_GrindJumpDown = ape::NameHash("JumpLeft");
constexpr uint32_t kClip_GrindJumpUp = ape::NameHash("JumpRight");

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
        if (field_1C4 > qteMaxTimeBetweenPresses) {
            field_1FF = false;
            bars[field_1D4]->Show(true, true, false);
            if (state == 7) {
                oneShotScript = 0xB3AA2A42u;
                SetState(8);
            } else if (state == 10) {
                EntitySetScriptState(player, ape::NameHash("SwapCaneToLeftHand"));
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
        if (CharacterPlayClip(characterComp, ape::NameHash("Fencing_Idle")))
            currentClip = ape::NameHash("Fencing_Idle");
        Entity* player = PlayerCharacter();
        CharacterPlayClip(player->GetCharacterComponent(), ape::NameHash("Fencing_Idle"));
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
    case ape::NameHash("Beatdown"): {
        settled = 0;
        qteButtonMashDuration = value;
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
    case ape::NameHash("Clash"):
        settled = 0;
        qteButtonMashDuration = value;
        SetState(7);
        break;
    case ape::NameHash("WindUp"):
        settled = 0;
        qteButtonMashDuration = value;
        SetState(10);
        break;
    case ape::NameHash("PlayerAttacks"):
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

    constexpr uint32_t kClip_StrikeA = ape::NameHash("Fencing_Beatdown_Left_Hit");
    constexpr uint32_t kClip_StrikeB = ape::NameHash("Fencing_Beatdown_Right_Hit");
    constexpr uint32_t kClip_Clash = ape::NameHash("Fencing_Idle");
    if (state == 9 && button == 1 && (strikePending || currentClip == 0xF0C73C6Au)) {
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
        strikePending = false;
    }

    if (field_1FD && button == 1) {
        if (currentClip != kClip_Clash && !strikePending)
            return;
        if (stateTime > field_1D8) {
            settled = 1;
            field_1FD = false;
        } else {
            PlayClashPair();
            strikePending = false;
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
    StartOneShotScript(ape::NameHash("ParadoxSuccessSound"));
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
            {ape::NameHash("Fencing_Camera_Sly_Parry_01"), ape::NameHash("Fencing_CameraFinale_Sly_Parry_01")}, {ape::NameHash("Fencing_Camera_Sly_Parry_02"), ape::NameHash("Fencing_CameraFinale_Sly_Parry_02")}, {ape::NameHash("Fencing_Camera_Sly_Parry_03"), ape::NameHash("Fencing_CameraFinale_Sly_Parry_03")},
            {ape::NameHash("Fencing_Camera_Sly_Parry_04"), ape::NameHash("Fencing_CameraFinale_Sly_Parry_04")}, {ape::NameHash("Fencing_Camera_Fight_Sequence01"), ape::NameHash("Fencing_CameraFinale_Fight_Sequence01")}, {ape::NameHash("Fencing_Camera_Fight_Sequence02"), ape::NameHash("Fencing_CameraFinale_Fight_Sequence02")},
            {ape::NameHash("Fencing_Camera_Fight_Sequence03"), ape::NameHash("Fencing_CameraFinale_Fight_Sequence03")}, {ape::NameHash("Fencing_Camera_Fight_Sequence04"), ape::NameHash("Fencing_CameraFinale_Fight_Sequence04")}, {ape::NameHash("Fencing_Camera_Beatdown_Start"), ape::NameHash("Fencing_CameraFinale_Beatdown_Start")},
            {ape::NameHash("Fencing_Camera_Beatdown_Finish_Start"), ape::NameHash("Fencing_CameraFinale_Beatdown_Finish_Start")}, {ape::NameHash("Fencing_Camera_Beatdown_Finish_End"), ape::NameHash("Fencing_CameraFinale_Beatdown_Finish_End")}, {ape::NameHash("Camera_Fencing_Clash_Start"), ape::NameHash("CameraFinale_Fencing_Clash_Start")},
            {ape::NameHash("Camera_Fencing_Clash_Loop"), ape::NameHash("CameraFinale_Fencing_Clash_Loop")}, {ape::NameHash("Camera_Fencing_Clash_Sly_Lose"), ape::NameHash("CameraFinale_Fencing_Clash_Sly_Lose")}, {ape::NameHash("Camera_Fencing_Clash_Sly_Win_Shot1"), ape::NameHash("CameraFinale_Fencing_Clash_Sly_Win_Shot1")},
            {ape::NameHash("Fencing_Camera_LeParadox_CounterAttack"), ape::NameHash("Fencing_CameraFinale_LeParadox_CounterAttack")},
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
        character->AttachWeapon(ape::NameHash("SlyCrook"));  // NOTE: weapon definition, name unknown
        character->SetActive(true);
        character->SetScriptState(ape::NameHash("SwapCaneToLeftHand"));
    }
    GameWorldSetBossFlag(true);
}

// The bar hides with the clip matching its slot.
void ParadoxAI::HideCurrentBar()
{
    if (field_1FF)
        return;
    static const uint32_t kHideClips[4] = {ape::NameHash("ButtonX_Mash"), ape::NameHash("ButtonSquare_Mash"), ape::NameHash("ButtonCircle_Mash"), ape::NameHash("ButtonTriangle_Mash")};
    field_1FF = true;
    field_1C4 = -qteInputTime;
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
    case ape::NameHash("QTEButtonMashButton"):  // which bar is current
        if (field_1FF) {
            field_1FF = false;
            bars[field_1D4]->Show(true, true, false);
        }
        if (msg.argument == ape::NameHash("circle"))
            field_1D4 = 2;
        else if (msg.argument == 0x58u)
            field_1D4 = 0;
        else if (msg.argument == ape::NameHash("Triangle"))
            field_1D4 = 3;
        else
            field_1D4 = 1;
        break;
    case ape::NameHash("QTEInputX"):  // prompt bars 0-3
        ShowPromptBar(0);
        oneShotScript = msg.argument;
        break;
    case ape::NameHash("QTEInputSquare"):
        ShowPromptBar(1);
        oneShotScript = msg.argument;
        break;
    case ape::NameHash("QTEInputCircle"):
        ShowPromptBar(2);
        oneShotScript = msg.argument;
        break;
    case 0xE9A57870u:
        ShowPromptBar(3);
        oneShotScript = msg.argument;
        break;
    case 0x6EFBD12Bu:   // a random prompt bar
        ShowPromptBar(ape::RandomInt(ape::g_gameRandom, 0, 3));
        oneShotScript = msg.argument;
        break;
    case ape::NameHash("QTEButtonMash"):
        HideCurrentBar();
        oneShotScript = msg.argument;
        break;
    case 0x5944459Fu:
        if (field_1FF) {
            field_1FF = false;
            bars[field_1D4]->Show(true, true, false);
        }
        break;
    case ape::NameHash("HitIfNoParry"):  // the prompt was answered
        if (field_1E0 != -1) {
            bars[field_1E0]->Show(true, true, false);
            field_1E0 = -1;
            tellTime = 0.0f;
            SetState(8);
        }
        break;
    case ape::NameHash("SlowTell"):  // the attack tell starts while a prompt shows
        if (field_1E0 != -1)
            tellTime = qteInputTime;
        break;
    case ape::NameHash("AllowCancel"):
        strikePending = true;
        break;
    case ape::NameHash("QTEInputTime"):
        qteInputTime = value;
        break;
    case ape::NameHash("QTEMaxTimeBetweenPresses"):
        qteMaxTimeBetweenPresses = value;
        break;
    case ape::NameHash("QTEButtonMashDuration"):
        qteButtonMashDuration = value;
        break;
    case ape::NameHash("QTECameraAnim"):
        PlayCamera(msg.argument, 0.5f);
        break;
    case ape::NameHash("QTEPairedAnim"):  // a clip on the player
        static_cast<components::AnimComponent*>(player->GetCharacterComponent())
            ->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, msg.argument, 0, false, -1);
        break;
    case ape::NameHash("Fail"):  // the player dies
        playerEntity->Damage(10000.0f, nullptr, 0);
        break;
    case ape::NameHash("DealDamage"):  // Paradox hits the player; a fatal hit loses the fight
        if (playerEntity->health <= float(g_paradoxDamageToSly))
            SetState(13);
        else
            playerEntity->Damage(float(g_paradoxDamageToSly), nullptr, 0);
        break;
    case ape::NameHash("PlayerDealsDamage"):  // the player hits Paradox
        self->Damage(float(g_paradoxDamageToParadox), nullptr, 0);
        hud::SnapMeterA();
        break;
    case 0x0020CF7Bu:
        SetState(13);
        break;
    case ape::NameHash("AddSpline"):   // a phase spline by name
        phaseObjects[phaseObjectCount++] =
            reinterpret_cast<ape::ApeRefCounted*>(FindLevelSplineInstance(msg.argument));
        break;
    case ape::NameHash("Recover"): {  // play the phase's cut scene
        field_1FE = true;
        const uint32_t sequence = PhaseSequence(phase);
        gameplay::StopSequenceByName(sequence);
        g_game->QueueCutscene(sequence, 0x7719A548u, true, nullptr, 0, 0, nullptr, false, false, false);
        SetState(6);
        break;
    }
    case ape::NameHash("EndSequence"): {  // the phase sequence is over
        FinishPhaseSequence();
        GameEvent event{};
        const uint32_t defName = character->def ? character->def->nameHash : 0;
        InitEvent01(event, AsWorldObject(character), defName, ape::NameHash("SequenceComplete"), 0, 0, 0);
        g_game->RecordEvent(0xFFFFFFFFu, event);
        field_1DC = 0;
        traversalStep = 0;
        phaseObjectCount = 0;
        SetState(12);
        break;
    }
    case ape::NameHash("Round3FightStart"):
        StartPhaseThree();
        break;
    case ape::NameHash("Round3"):
        StartGrindPhase();
        break;
    case ape::NameHash("Round2"):
        StartPhaseTwo();
        break;
    case ape::NameHash("Round1"):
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
        static const uint32_t kIdleClips[3] = {ape::NameHash("Idle"), ape::NameHash("Jump"), ape::NameHash("Grind")};
        if (CharacterPlayClip(characterComp, kIdleClips[state]))
            currentClip = kIdleClips[state];
        break;
    }
    case 4:
        BeginPhaseSequence();
        PlayCamera(phase == 1 ? ape::NameHash("Fencing_Global_Camera_Intro_Round01") : phase == 2 ? ape::NameHash("Fencing_Global_Camera_Intro_Round02") : ape::NameHash("Fencing_Global_Camera_Intro_Round03"), 0.5f);
        CharacterPlayClip(playerComp, ape::NameHash("Fencing_Perch_To_Idle"));
        if (CharacterPlayClip(characterComp, ape::NameHash("Fencing_Idle")))
            currentClip = ape::NameHash("Fencing_Idle");
        break;
    case 5:
        HideCurrentBar();
        field_1FD = true;
        playBoth(ape::NameHash("Fencing_Idle"), ape::NameHash("Fencing_Idle"));
        break;
    case 6:
        playBoth(ape::NameHash("Fencing_Idle"), ape::NameHash("Fencing_Idle"));
        break;
    case 7:
        CharacterPlayClip(playerComp, ape::NameHash("Fencing_Clash"));
        if (CharacterPlayClip(characterComp, ape::NameHash("Fencing_Clash")))
            currentClip = ape::NameHash("Fencing_Clash");
        HideCurrentBar();
        break;
    case 8:
        fightCamera->PlayClipByHash(1.0f, 0.25f, 0.0f, ape::NameHash("Camera_Fencing"), 0, false);
        gameplay::SetSequenceEnabled(PhaseSequence(phase), false, true);
        entity->SetAnimPaused(0, true);
        if (player)
            player->SetAnimPaused(0, true);
        StartOneShotScript(ape::NameHash("ParadoxFailSound"));
        StartOneShotScript(oneShotScript);
        break;
    case 9:
        CharacterPlayClip(playerComp, 0xF0C73C6Au);
        if (CharacterPlayClip(characterComp, 0xF0C73C6Au))
            currentClip = 0xF0C73C6Au;
        HideCurrentBar();
        break;
    case 10:
        if (player)
            player->SetScriptState(ape::NameHash("ReturnCaneToNormal"));
        playBoth(0xF0C73C6Au, ape::NameHash("Fencing_Beatdown_Wind_Up"));
        HideCurrentBar();
        break;
    case 11:
        playBoth(ape::NameHash("Fencing_Beatdown_Last_Hit"), ape::NameHash("Fencing_Beatdown_Last_Hit"));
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
    stateTime += dt;
    const float elapsed = stateTime;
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
        if (elapsed > qteButtonMashDuration) {
            if (field_1FF) {
                field_1FF = false;
                bars[field_1D4]->Show(true, true, false);
            }
            SetState(6);
        }
        break;
    case 9:
        if (elapsed > qteButtonMashDuration) {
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
        character->SetScriptState(ape::NameHash("ReturnCaneToNormal"));
        BodySync(character->GetComponent00());
    }
    field_1FD = false;
    gameplay::StopSequenceByName(PhaseSequence(phase));
    GameWorldSetBossFlag(false);
}

} // namespace ai
} // namespace levels
} // namespace sly
