// openTIT - The bartender minigame (see MinigameClasses.h): seats, customers,
// the bartender's input and slide, the thrown beers and the scoring.
#include "sly/gameplay/MinigameClasses.h"

#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/core/ApeString.h"
#include "ape/input/ApeInputDevice.h"
#include "ape/level/ApeGui.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeObj.h"
#include "sly/anim/AnimController.h"
#include "sly/anim/AnimHavok.h"
#include "sly/camera/CameraModes.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/RadarComponent.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/GameEvent.h"
#include "sly/game/GameMath.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudPopup.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/physics/PhysicsWorld.h"

#include <cmath>

namespace sly {
namespace gameplay {

namespace {

// Listener group of the bartender's throw clip events.
constexpr uint32_t kListenGroup = 0x63352675u;
// The throw clip's events: a beer appears in the hand / leaves it.
constexpr uint32_t kEvent_PickUpBeer = ape::NameHash("AttachBeer");
constexpr uint32_t kEvent_ReleaseBeer = ape::NameHash("DetachBeer");

// Body properties of a thrown beer: the slot it was thrown at, and whether
// it counts as served (no miss when it is lost).
constexpr uint32_t kProp_TargetSeat = ape::NameHash("slot");
constexpr uint32_t kProp_IgnoreBeer = ape::NameHash("IgnoreBeer");

// Director script states. NOTE: names unknown.
constexpr uint32_t kScript_Served = 0x25640E74u;
constexpr uint32_t kScript_Won = ape::NameHash("onGameEnd");
constexpr uint32_t kScript_Harder = ape::NameHash("onThresholdChanged");
constexpr uint32_t kScript_Missed = ape::NameHash("onBeerFail");
constexpr uint32_t kScript_Over = 0xC6A7094Eu;
constexpr uint32_t kScript_SlideStart = ape::NameHash("onNewLaneMove");
constexpr uint32_t kScript_ThirstyCustomer = ape::NameHash("onTellMutlipleBeers");  // a customer wanting more than one beer
// Beer entity script states.
constexpr uint32_t kBeer_Thrown = ape::NameHash("OnThrown");
constexpr uint32_t kBeer_Caught = ape::NameHash("OnCaught");
constexpr uint32_t kBeer_Broken = ape::NameHash("Destroy");
// Director script variable holding the misses at the end.
constexpr uint32_t kVar_Misses = ape::NameHash("numBeersFailed");
// The scripts' own object variable ("this").
constexpr uint32_t kVar_This = 0x0027469Eu;
// Text child of the impatience GUI object.
constexpr uint32_t kGui_ImpatienceText = ape::NameHash("Text");
constexpr const char* kGui_Impatience = "InGame.BartenderMinigame";

constexpr float kDefaultBlend = 0.25f;
// Extra field of view of the camera with the SD HUD layout.
constexpr float kSdFovBonus = 10.0f;
constexpr uint8_t kNoTint[4] = {0, 0, 0, 0};                         // 0x01164CA4
constexpr ape::xml::Color8 kClear{0, 0, 0, 0};                       // 0x01164CA4
constexpr ape::xml::Color8 kBlack{0, 0, 0, 0xFF};                    // 0x01164CA8 NOTE: assumed opaque black
constexpr ape::Vec3 kZero{0.0f, 0.0f, 0.0f, 0.0f};                   // 0x01164B40
// NOTE: the attach rotation is the console global 0x01164C80; assumed to be
// the identity quaternion.
constexpr ape::Vec4 kIdentityQuat{0.0f, 0.0f, 0.0f, 1.0f};

uint32_t RotateLeft(uint32_t v, int bits) { return (v << bits) | (v >> (32 - bits)); }
uint32_t RandomStep(uint32_t seed) { return (RotateLeft(seed, 4) + RotateLeft(seed, 16)) ^ 0x87654321u; }
uint32_t RandomMix(uint32_t value) { return (RotateLeft(value, 20) + value) ^ 0x87654321u; }

ape::ApeAnimScriptInstance* ScriptOf(entity::Entity* entity)
{
    return entity ? static_cast<ape::ApeAnimScriptInstance*>(entity->GetAnimScript()) : nullptr;
}

physics::WorldObject* BodyOf(entity::Entity* entity)
{
    return entity ? reinterpret_cast<physics::WorldObject*>(entity->GetRigidBody()) : nullptr;
}

bool BodyHasProperty(const physics::WorldObject* body, uint32_t key) { return body && body->HasProperty(key); }

// The entity that owns a body (its "OwnerPtr" property).
entity::Entity* OwnerOf(physics::Body* body)
{
    if (!body)
        return nullptr;
    return reinterpret_cast<entity::Entity*>(uintptr_t(body->GetProperty(physics::kProp_OwnerPtr, 0)));
}

// Length of a clip, or 0 when it is not loaded.
float ClipLength(uint32_t clip)
{
    auto* binding = static_cast<anim::HkaAnimationBinding*>(anim::FindAnimClip(clip));
    return binding && binding->animation ? binding->animation->duration : 0.0f;
}

// Runs a script from any library on a thought bubble (its object variable
// is the bubble); the script goes away once finished.
void RunBubbleScript(uint32_t scriptName, ape::world::ApeObj* bubble)
{
    ape::ApeAnimScript* source = ape::ApeAnimScriptLibrary::FindScriptAnywhere(scriptName, 0, true);
    if (!source)
        return;
    auto* instance = new ape::ApeAnimScriptInstance(source);
    if (ape::ApeAnimScriptVar* var = instance->FindVar(kVar_This)) {
        if (var->GetType() == ape::AnimScriptVarType::Object)
            static_cast<ape::ApeAnimScriptObjectVar*>(var)->SetSceneObject(bubble);
    }
    instance->SetRemoveWhenFinished(true);
    ape::ApeAnimScriptInstance::Register(instance);
}

// U channel of the first material of a geometry's first LOD.
agl::AglMaterialAnim* FillAnim(ape::world::ApeObj* geom)
{
    if (!geom || !geom->GetDef())
        return nullptr;
    auto* def = static_cast<ape::world::ApeGeomDef*>(geom->GetDef());
    auto* topology = reinterpret_cast<agl::AglTopology*>(def->m_lods[0].mesh);
    return topology && topology->meshCount ? topology->meshes[0].material->anim : nullptr;
}

} // namespace

// @func 0x003A3B30 BartenderMinigame::BartenderMinigame
BartenderMinigame::BartenderMinigame(SlyGame* gameIn, const Config* configIn,
                                     const ape::ApeTArray<SlotEntry>* slotsIn, uint32_t scriptLibraryIn,
                                     void* ownerIn)
    : Minigame(gameIn, scriptLibraryIn, configIn->lifetimeScript, ownerIn), config(configIn), slots(slotsIn)
{
    seats.reserve(slotsIn->Count());
    freeSeats.reserve(slotsIn->Count());
    occupiedSeats.reserve(slotsIn->Count());
    caughtBeers.reserve(16);
    flags1C |= 0x40u;   // accepts sequencer control
}

// @func 0x003A67C0 BartenderMinigame::Seat::SetPatienceFill
void BartenderMinigame::Seat::SetPatienceFill(float ratio)
{
    // The fills scroll over the second half of their texture.
    const float value = ratio * 0.5f + 0.5f;
    if (agl::AglMaterialAnim* anim = FillAnim(fillA))
        anim->u.value = value;
    if (agl::AglMaterialAnim* anim = FillAnim(fillB))
        anim->u.value = value;
}

// @func 0x003A3F90 BartenderMinigame::BindFill
void BartenderMinigame::BindFill(ape::world::ApeObj* fill)
{
    if (agl::AglMaterialAnim* anim = FillAnim(fill))
        anim->u.SetManual();
}

void BartenderMinigame::PlayClip(entity::Entity* entity, uint32_t clip, float duration, float blend, bool loop,
                                 uint32_t layer, float speed)
{
    if (!entity)
        return;
    if (speed <= 0.0f) {
        speed = 1.0f;
        if (duration > 0.0f) {
            if (const float length = ClipLength(clip); length != 0.0f)
                speed = length / duration;
        }
    }
    if (blend < 0.0f)
        blend = kDefaultBlend;
    if (auto* anim = static_cast<components::AnimComponent*>(entity->GetCharacterComponent()))
        anim->PlayAnim(speed, blend, 0.0f, 0.0f, clip, layer, loop, -1);
    else
        entity->PlayClipByHash(speed, blend, 0.0f, clip, layer, loop);
}

bool BartenderMinigame::PushCommand(int32_t type, bool flag)
{
    if (commandCount == kCommandCapacity)
        return false;
    Command& slot = commands[(commandRead + commandCount) % kCommandCapacity];
    slot.type = type;
    slot.flag = flag;
    ++commandCount;
    return true;
}

void BartenderMinigame::PopCommand()
{
    commandRead = (commandRead + 1) % kCommandCapacity;
    --commandCount;
}

// @func 0x003A4030 BartenderMinigame::Reset
// The tutorial variant (general flag "StartDisabled") starts with every control
// off and the score hidden; the sequencer turns them on.
void BartenderMinigame::Reset()
{
    gameFlags &= ~(kGame_Lost | kGame_Won | kGame_PlayerDisarmed);
    served = 0;
    misses = 0;
    customersPresent = 0;
    controls = config->general_CD9D94BE ? 0u : uint32_t(kControl_All);
    RegisterListener(static_cast<GameEventListener*>(this), kListenGroup, false);

    // The player character stands by: no targeting, no body, an extra
    // reference for as long as the game runs.
    SlyGame* world = GetGame();
    if (entity::Entity* player = world->PlayerCharacter()) {
        if (entity::EntityComponent* targeting = entity::EntityTargeting(player))
            targeting->SetOption(false);
        player->AddRef();
        player->SetActive(true);
        if (auto* body = static_cast<components::PhysicsComponent*>(player->GetComponent00()))
            body->SetBodyEnabled(false);
    }

    // The game's camera: the configured camera definition.
    if (entity::GameCamera* camera = world->camera) {
        auto* def = static_cast<ape::world::ApeCameraDef*>(
            ape::world::FindDef(config->cameraStartDef, ape::world::kObjType_CameraDef));
        ape::Matrix34 view = ape::world::kWorldIdentity;
        float fov = config->cameraFov;
        if (def) {
            view = def->m_transform;
            if (fov <= 0.0f)
                fov = def->m_fov;
            if (IsSdHudLayout())
                fov += kSdFovBonus;
        }
        auto* mode = new camera::FixedCameraMode(camera, view, fov, nullptr);
        mode->dofIterations = 1;
        cameraMode = mode;
        camera->PushMode(-1.0f, mode, false);
    }

    if (config->hud[0]) {
        bubbleTemplate = ape::world::FindGeomInstance(config->hud[0]);
        if (!bubbleTemplate)
            ape::TempHexString(config->hud[0]);   // the console reports the missing object
    }
    if (config->hud[7]) {
        markers = ape::world::FindGeomInstance(config->hud[7]);
        if (markers) {
            // Every slot marker starts hidden.
            markers->SetVisible(false, true);
            markers->SetVisible(true, false);
        } else {
            ape::TempHexString(config->hud[7]);
        }
    }
    if ((impatienceGui = ape::FindGuiObject(kGui_Impatience, nullptr)) != nullptr) {
        impatienceGui->SetVisible(false);
        ape::ApeGuiObject* text = ape::FindGuiChild(kGui_ImpatienceText, impatienceGui);
        if (text && text->GetType() == 3) {
            impatienceText = text;
            text->SetVisible(false);
        }
    }

    // One seat per <SLOT> whose two points exist.
    for (const SlotEntry& entry : *slots) {
        ape::world::ApeObj* stand = penguin::FindPoint(entry.a);
        ape::world::ApeObj* target = penguin::FindPoint(entry.b);
        if (!stand || !target)
            continue;
        Seat seat;
        seat.stand = stand;
        seat.target = target;
        if (markers)
            seat.marker = FindInHierarchy(markers, entry.c);
        if (bubbleTemplate) {
            ape::world::ApeObj* bubble =
                bubbleTemplate->Clone(ape::world::kClone_Children | ape::world::kClone_Def | ape::world::kClone_04);
            seat.bubble = bubble;
            if (bubble) {
                seat.fillA = FindInHierarchy(bubble, config->hud[1]);
                BindFill(seat.fillA);
                seat.fillB = FindInHierarchy(bubble, config->hud[2]);
                BindFill(seat.fillB);
                seat.partC = FindInHierarchy(bubble, config->hud[3]);
                seat.partD = FindInHierarchy(bubble, config->hud[4]);
                for (int i = 0; i < 3; ++i)
                    seat.beerParts[i] = FindInHierarchy(bubble, config->thoughtBubbleBeerPart[i]);
                bubble->SetVisible(false, true);
            }
        }
        seats.push_back(seat);
        freeSeats.push_back(uint32_t(seats.size() - 1));
    }

    // The bartender, at the default slot.
    currentSlot = targetSlot = uint32_t(config->defaultSlot);
    if (config->playerStartDef) {
        const bool atSeat = currentSlot < seats.size() && seats[currentSlot].stand;
        const ape::Matrix34& at = atSeat ? seats[currentSlot].stand->GetWorld() : ape::world::kWorldIdentity;
        entity::EntityPlacement placement("", nullptr, nullptr, at, ape::world::kWorldUnitScale, true, false, 0);
        bartender = entity::SpawnEntity(config->playerStartDef, placement);
        if (bartender) {
            bartender->SetActive(true);
            if (auto* body = static_cast<components::PhysicsComponent*>(bartender->GetComponent00()))
                body->SetBodyEnabled(true);
        } else {
            ape::TempHexString(config->playerStartDef);
        }
    }
    if (currentSlot < seats.size() && seats[currentSlot].marker)
        seats[currentSlot].marker->SetVisible(true, true);

    commandRead = 0;
    commandCount = 0;
    playerState = kPlayer_Idle;
    leftHeld = leftRepeating = rightHeld = rightRepeating = throwServed = false;
    repeatTimer = 0.0f;
    PlayClip(bartender, config->playerIdleAnim, 0.0f, kDefaultBlend, true);

    if (config->beerStartDef && !(beerDef = entity::FindEntityDef(config->beerStartDef)))
        ape::TempHexString(config->beerStartDef);
    for (int i = 0; i < 3; ++i) {
        const uint32_t name = config->customers[i].startDef;
        if (name && !(customerDefs[i] = entity::FindEntityDef(name)))
            ape::TempHexString(name);
    }

    // The score element and the misses popup.
    if (!(scoreHud = hud::Find(config->hud[8])))
        ape::TempHexString(config->hud[8]);
    missesHud = nullptr;
    if (config->hud[9]) {
        hud::HudObject* popup = hud::Find(config->hud[9]);
        if (popup && (popup->typeFlags & hud::kHud_Popup))
            missesHud = popup;
    }
    if (!missesHud)
        ape::TempHexString(config->hud[9]);
    if (!config->general_CD9D94BE) {
        ShowScore();
        ShowMisses();
    }
    if (scoreHud) {
        scoreHud->SetFieldText(ape::TempFormat("%i", served), 0);
        scoreHud->SetFieldText(ape::TempFormat("%i", config->general_251D3437), 1);
    }
    if (missesHud)
        penguin::SetPopupVariant(missesHud, int32_t(misses));

    difficulty = 0;
    missesVar = nullptr;
    if (script) {
        ape::ApeAnimScriptVar* var = script->FindVar(kVar_Misses);
        if (var && var->GetType() == ape::AnimScriptVarType::Int) {
            missesVar = static_cast<ape::ApeAnimScriptIntVar*>(var);
            missesVar->SetInt(0);
        }
    }
    SetState(0, 0);
}

// @func 0x003A5108 BartenderMinigame::ReleaseBeer
void BartenderMinigame::ReleaseBeer(entity::Entity* beer)
{
    if (!beer)
        return;
    if (physics::WorldObject* body = BodyOf(beer); body && physics::CurrentWorld()) {
        entity::RigidBodyRemoveContactListener(body, static_cast<entity::EntityInterface17C*>(this));
        entity::RigidBodyRemoveEntityListener(body, static_cast<entity::EntityInterface180*>(this));
        body->RemoveProperty(kProp_TargetSeat);
        body->RemoveProperty(kProp_IgnoreBeer);
    }
    beer->Release(true);
}

// @func 0x003A52D0 BartenderMinigame::CleanUp
void BartenderMinigame::CleanUp()
{
    UnregisterListener(static_cast<GameEventListener*>(this), false);
    scoreHud->Show(true, true, false);
    if (missesHud)
        missesHud->SetEnabled(false, false);
    if (bartender) {
        bartender->Release(true);
        bartender = nullptr;
    }
    if (markers)
        markers->SetVisible(false, true);
    if (impatienceGui)
        impatienceGui->SetVisible(false);
    if (impatienceText)
        impatienceText->SetVisible(false);

    for (uint32_t index : occupiedSeats) {
        Seat& seat = seats[index];
        if (seat.customer) {
            if (seat.heldBeer) {
                seat.customer->DetachChild(seat.heldBeer);
                seat.heldBeer->Release(true);
                seat.heldBeer = nullptr;
            }
            seat.customer->SetVisible(false, true, true, true);
            seat.customer->Release(true);
            seat.customer = nullptr;
        }
        seat.customerType = nullptr;
        if (seat.bubble) {
            seat.bubble->SetVisible(false, true);
            seat.bubble->Release();
            seat.bubble = nullptr;
        }
    }
    for (const LiveBeer& live : liveBeers)
        ReleaseBeer(live.beer);
    liveBeers.clear();
    spilledBeers.clear();
    caughtBeers.clear();
    seats.clear();
    freeSeats.clear();
    occupiedSeats.clear();

    SlyGame* world = GetGame();
    if (entity::GameCamera* camera = world->camera; camera && cameraMode && camera->TopMode() == cameraMode) {
        camera->RemoveMode(-1.0f, cameraMode);
        delete cameraMode;
        cameraMode = nullptr;
    }
    if (entity::Entity* player = world->PlayerCharacter()) {
        if (entity::EntityComponent* targeting = entity::EntityTargeting(player))
            targeting->SetOption(true);
        player->SetActive(false);
        player->Release(false);
        if (auto* body = static_cast<components::PhysicsComponent*>(player->GetComponent00()))
            body->SetBodyEnabled(true);
    }
}

void BartenderMinigame::UpdateDifficulty()
{
    // The last threshold block whose served count has been reached.
    uint32_t level = 4;
    for (uint32_t i = 0; i < 5; ++i) {
        if (served < uint32_t(config->thresholds[i].field_0C)) {
            level = i > 0 ? i - 1 : 0;
            break;
        }
    }
    const uint32_t previous = difficulty;
    difficulty = level;
    if (level != previous && script)
        script->SetStateAndUpdate(kScript_Harder);
}

// @func 0x003A57E8 BartenderMinigame::OnServedChanged
// Enough customers served wins: the screen fades and the director script
// hears it (with the misses in its variable). Otherwise the difficulty
// follows the served count.
void BartenderMinigame::OnServedChanged()
{
    if (script)
        script->SetStateAndUpdate(kScript_Served);
    const uint32_t target = uint32_t(config->general_251D3437);
    if (served > target)
        served = target;
    if (scoreHud) {
        scoreHud->SetFieldText(ape::TempFormat("%i", served), 0);
        scoreHud->SetFieldText(ape::TempFormat("%i", target), 1);
    }
    if (served < target) {
        UpdateDifficulty();
        return;
    }
    SetState(0, 1);
    gameFlags |= kGame_Won;
    GetGame()->screenFade.Start(config->general_E879F570, kClear, kBlack, false, false);
    if (script) {
        if (missesVar)
            missesVar->SetInt(int32_t(misses));
        script->SetStateAndUpdate(kScript_Won);
    }
}

// @func 0x003A5A00 BartenderMinigame::ProcessSpilledBeers
// A beer that touched the world is broken, unless it is the one a customer
// holds; it counts as a miss unless it was thrown as "served". The slot it
// was thrown at stops waiting for it.
void BartenderMinigame::ProcessSpilledBeers()
{
    for (const SpilledBeer& spilled : spilledBeers) {
        entity::Entity* beer = spilled.beer;
        if (!(beer->flags & entity::kEnt_Alive))
            continue;
        physics::WorldObject* body = BodyOf(beer);
        if (body && !body->InWorld())
            continue;
        bool breaks = true;
        bool wasServed = false;
        if (body) {
            if (BodyHasProperty(body, kProp_TargetSeat)) {
                Seat& seat = seats[size_t(body->GetProperty(kProp_TargetSeat))];
                if (seat.heldBeer == beer) {
                    breaks = false;
                } else {
                    --seat.beersInFlight;
                    body->RemoveProperty(kProp_TargetSeat);
                }
            }
            if (BodyHasProperty(body, kProp_IgnoreBeer)) {
                wasServed = body->GetProperty(kProp_IgnoreBeer) != 0;
                if (!breaks)
                    continue;
                body->RemoveProperty(kProp_IgnoreBeer);
            }
            if (!breaks)
                continue;
        }
        if (ape::ApeAnimScriptInstance* beerScript = ScriptOf(beer))
            beerScript->SetStateAndUpdate(kBeer_Broken);
        beer->Release(true);
        if (!wasServed)
            ++misses;
    }
    spilledBeers.clear();
}

// @func 0x003A5D80 BartenderMinigame::ProcessCaughtBeers
// A beer that reaches the customer of its slot while the customer waits
// (and was not thrown as "served") lands in the customer's hand: the
// previous one goes away, one beer less is wanted. A customer with all his
// beers is served and leaves (with the bubble's "served" script), the
// others drink first. Any other beer touching a customer is spilled.
void BartenderMinigame::ProcessCaughtBeers()
{
    for (const CaughtBeer& caught : caughtBeers) {
        entity::Entity* beer = caught.beer;
        if (!beer)
            continue;
        physics::WorldObject* body = BodyOf(beer);
        if (!body || !body->InWorld())
            continue;
        int64_t seatIndex = -1;
        bool wasServed = false;
        if (BodyHasProperty(body, kProp_TargetSeat))
            seatIndex = int64_t(body->GetProperty(kProp_TargetSeat));
        if (BodyHasProperty(body, kProp_IgnoreBeer))
            wasServed = body->GetProperty(kProp_IgnoreBeer) != 0;
        if (seatIndex == -1)
            continue;
        Seat& seat = seats[size_t(seatIndex)];
        if (seat.heldBeer && seat.heldBeer == beer)
            continue;

        if (wasServed || seat.state == kSeat_Leaving) {
            if (beer != seat.heldBeer && (beer->flags & entity::kEnt_Alive) && beer->nameHash != 0) {
                bool known = false;
                for (const SpilledBeer& spilled : spilledBeers)
                    known = known || spilled.name == beer->nameHash;
                if (!known)
                    spilledBeers.push_back({beer->nameHash, beer});
            }
            continue;
        }

        if (seat.heldBeer) {
            seat.customer->DetachChild(seat.heldBeer);
            seat.heldBeer->Release(true);
            seat.heldBeer = nullptr;
        }
        entity::EntityChildLink link;
        link.offset = kZero;
        link.rotation = kIdentityQuat;
        link.partName = seat.customerType->attachBeerPart;
        link.child = beer;
        seat.customer->AttachChild(link);
        seat.heldBeer = beer;
        beer->SetVelocity(kZero);
        beer->SetFlag80(true, -1);
        if (ape::ApeAnimScriptInstance* beerScript = ScriptOf(beer))
            beerScript->SetStateAndUpdate(kBeer_Caught);
        if (BodyHasProperty(body, kProp_TargetSeat))
            --seat.beersInFlight;

        --seat.beersWanted;
        for (uint32_t i = 0; i < 3; ++i)
            seat.beerParts[i]->SetVisible(seat.beersWanted > i, true);

        uint32_t clip;
        float duration;
        float blend;
        if (seat.beersWanted == 0) {
            ++served;
            if (config->hud[5] && seat.bubble)
                RunBubbleScript(config->hud[5], seat.bubble);
            seat.state = kSeat_Leaving;
            clip = seat.customerType->field_20;
            duration = seat.customerType->outroTime;
            blend = seat.customerType->outroAnimBlend;
        } else {
            seat.state = kSeat_Drinking;
            clip = seat.customerType->field_18;
            duration = seat.customerType->field_44;
            blend = seat.customerType->field_1C;
        }
        PlayClip(seat.customer, clip, duration, blend, false);
    }
    caughtBeers.clear();
}

// @func 0x003A6880 BartenderMinigame::UpdateSeats
// Waiting and drinking customers lose patience (the bubble fills); a
// waiting customer turns impatient past the configured ratio and leaves
// when his patience runs out with no beer on the way (a miss). Once the
// intro or outro clip ends a customer starts waiting or is removed; the
// emptied slot cools down for a random time of the difficulty's range.
void BartenderMinigame::UpdateSeats(float dt)
{
    const float impatience = config->general_CDBE582D;
    for (size_t k = 0; k < occupiedSeats.size(); ++k) {
        Seat& seat = seats[occupiedSeats[k]];
        const Config::Customer& type = *seat.customerType;
        if (seat.state == kSeat_Waiting || seat.state == kSeat_Drinking) {
            const float before = seat.patienceLimit > 0.0f ? seat.patience / seat.patienceLimit : 1.0f;
            seat.patience = std::fmin(seat.patience + dt, seat.patienceLimit);
            const float ratio = seat.patienceLimit > 0.0f ? seat.patience / seat.patienceLimit : 1.0f;
            seat.SetPatienceFill(ratio);
            if (seat.state == kSeat_Drinking) {
                if (seat.customer && seat.customer->IsAnimDone(0, false)) {
                    if (seat.heldBeer) {
                        seat.customer->DetachChild(seat.heldBeer);
                        seat.heldBeer->Release(true);
                        seat.heldBeer = nullptr;
                    }
                    seat.state = kSeat_Waiting;
                    PlayClip(seat.customer, ratio >= impatience ? type.field_28 : type.idleAnim, 0.0f,
                             kDefaultBlend, true);
                }
            } else if (before < impatience && ratio >= impatience && seat.customer) {
                PlayClip(seat.customer, type.field_28, 0.0f, kDefaultBlend, true);
            }
            if (seat.beersInFlight != 0 || seat.patience < seat.patienceLimit)
                continue;
            --customersPresent;
            ++misses;
            if (config->hud[6] && seat.bubble)
                RunBubbleScript(config->hud[6], seat.bubble);
            seat.state = kSeat_Leaving;
            PlayClip(seat.customer, type.outroAnim, type.outroTime, type.outroAnimBlend, false);
            continue;
        }
        if (seat.state != kSeat_Arriving && seat.state != kSeat_Leaving)
            continue;
        if (seat.customer && !seat.customer->IsAnimDone(0, false))
            continue;
        if (seat.state == kSeat_Arriving) {
            seat.state = kSeat_Waiting;
            PlayClip(seat.customer, type.idleAnim, 0.0f, kDefaultBlend, true);
            continue;
        }
        // The customer has left.
        if (seat.customer) {
            if (seat.heldBeer) {
                seat.customer->DetachChild(seat.heldBeer);
                seat.heldBeer->Release(true);
                seat.heldBeer = nullptr;
            }
            seat.customer->SetVisible(false, true, true, true);
            seat.customer->Release(true);
            seat.customer = nullptr;
        }
        seat.customerType = nullptr;
        if (seat.bubble)
            seat.bubble->SetVisible(false, true);
        const Config::Threshold& range = config->thresholds[difficulty];
        seat.cooldown = ape::RandomRange(range.valueMin, range.valueMax, ape::g_gameRandom);
        occupiedSeats[k] = occupiedSeats.back();
        occupiedSeats.pop_back();
        --k;
    }
}

// @func 0x003A7264 BartenderMinigame::RandomCustomerType
// Small customers only at the first two difficulties, small or medium at
// the third, any size above.
int BartenderMinigame::RandomCustomerType() const
{
    switch (difficulty) {
    case 2:
        return ape::RandomInt(ape::g_gameRandom, 0, 1);
    case 3:
    case 4:
        return ape::RandomInt(ape::g_gameRandom, 0, 2);
    default:
        return 0;
    }
}

// @func 0x003A7368 BartenderMinigame::SpawnCustomers
// While fewer customers than the game's total are in and the difficulty
// allows more at once, a customer of a random size takes a random free
// slot: intro clip, a random number of beers, a random patience, and the
// thought bubble over his head.
void BartenderMinigame::SpawnCustomers()
{
    const Config::Threshold& range = config->thresholds[difficulty];
    while (customersPresent < uint32_t(config->general_251D3437) &&
           occupiedSeats.size() < uint32_t(range.field_08) && !freeSeats.empty()) {
        const int pick = ape::RandomInt(ape::g_gameRandom, 0, int(freeSeats.size()) - 1);
        const uint32_t index = freeSeats[size_t(pick)];
        Seat& seat = seats[index];
        const int typeIndex = RandomCustomerType();
        const Config::Customer& type = config->customers[typeIndex];

        const ape::Matrix34& at = seat.target ? seat.target->GetWorld() : ape::world::kWorldIdentity;
        entity::EntityDef* def = customerDefs[typeIndex];
        entity::EntityPlacement placement("", def, nullptr, at, ape::world::kWorldUnitScale, true, false, 0);
        seat.customer = entity::SpawnFromDef(def, placement);
        seat.customerType = &type;
        seat.state = kSeat_Arriving;
        PlayClip(seat.customer, type.introAnim, type.introTime, type.introAnimBlend, false);

        ++customersPresent;
        seat.beersWanted = uint32_t(ape::RandomInt(ape::g_gameRandom, type.countMin, type.countMax));
        if (seat.beersWanted > 1 && script)
            script->SetStateAndUpdate(kScript_ThirstyCustomer);
        seat.patience = 0.0f;
        seat.patienceLimit = ape::RandomRange(type.delayMin, type.delayMax, ape::g_gameRandom);

        if (ape::world::ApeObj* bubble = seat.bubble) {
            bubble->SetVisible(true, true);
            seat.SetPatienceFill(0.0f);
            // The bubble floats at the type's offset from the slot, unrotated.
            ape::Matrix34 place = ape::world::kWorldIdentity;
            ape::Matrix34TransformPoint(place.translation, type.position, at);
            bubble->SetLocal(place);
            bubble->MarkDirty();
            for (uint32_t i = 0; i < 3; ++i)
                seat.beerParts[i]->SetVisible(seat.beersWanted > i, true);
        }

        occupiedSeats.push_back(index);
        freeSeats[size_t(pick)] = freeSeats.back();
        freeSeats.pop_back();
    }
}

// @func 0x003A7CF8 BartenderMinigame::UpdateBartender
// Left/right (d-pad, or the stick past its dead zone while the other axis
// stays inside its own) queue slot steps with a key repeat (first delay
// input[2], then input[3]); cross queues a throw. Idle, the bartender takes
// the queued commands: a step slides him to the next slot (the slot
// markers follow), a throw plays the throw clip, whose events spawn and
// release the beer. The slide blends position and rotation between the
// two slots at the configured speed.
void BartenderMinigame::UpdateBartender(float dt)
{
    SlyGame* world = GetGame();
    const uint8_t pad = world->Player(0).padIndex;
    const AppPlayer& input = GetAppRuntime().players[pad < kLocalPlayerCount ? pad : 0];
    const float verticalDeadZone = std::fabs(config->input[0]);
    const float horizontalDeadZone = std::fabs(config->input[1]);
    const bool vertical = std::fabs(input.GetAnalog(1)) >= verticalDeadZone;

    bool left = false;
    bool right = false;
    if (controls & kControl_Move) {
        left = (input.inputFlags & ape::input::kButton_Left) ||
               (!vertical && input.GetAnalog(0) < -horizontalDeadZone);
        right = (input.inputFlags & ape::input::kButton_Right) ||
                (!vertical && input.GetAnalog(0) > horizontalDeadZone);
    }
    // Key repeat: a step at once, the next after the first delay, then one
    // every repeat delay.
    auto repeat = [&](bool& held, bool& repeating, int32_t command) {
        if (repeating) {
            repeatTimer += dt;
            if (repeatTimer < config->input[3])
                return;
        } else if (held) {
            repeatTimer += dt;
            if (repeatTimer < config->input[2])
                return;
            repeating = true;
        } else {
            held = true;
        }
        repeatTimer = 0.0f;
        PushCommand(command);
    };
    if (left) {
        repeat(leftHeld, leftRepeating, Command::kMoveLeft);
    } else {
        leftHeld = leftRepeating = false;
    }
    if (right) {
        repeat(rightHeld, rightRepeating, Command::kMoveRight);
    } else {
        rightHeld = rightRepeating = false;
    }
    if ((controls & kControl_Throw) && (input.inputFlags & input.inputMask & ape::input::kButton_Cross))
        PushCommand(Command::kThrow, !(controls & kControl_Bit3));

    // The throw clip ended: back to idle.
    if (playerState == kPlayer_Throwing && bartender &&
        bartender->IsAnimDone(config->player_5533B0E5, false)) {
        playerState = kPlayer_Idle;
        throwServed = false;
        PlayClip(bartender, config->playerIdleAnim, 0.0f, kDefaultBlend, true);
    }

    while (commandCount != 0 && playerState == kPlayer_Idle) {
        const Command command = commands[commandRead];
        if (command.type == Command::kMoveLeft || command.type == Command::kMoveRight) {
            // NOTE: the console bounds the target by the number of <SLOT>s,
            // which is also the number of seats when every slot's points exist.
            if (command.type == Command::kMoveLeft) {
                if (targetSlot != 0)
                    --targetSlot;
            } else if (targetSlot < uint32_t(slots->Count()) - 1) {
                ++targetSlot;
            }
            if (currentSlot != targetSlot && targetSlot < seats.size()) {
                if (seats[currentSlot].marker)
                    seats[currentSlot].marker->SetVisible(false, true);
                if (seats[targetSlot].marker)
                    seats[targetSlot].marker->SetVisible(true, true);
                if (script)
                    script->SetStateAndUpdate(kScript_SlideStart);
                playerState = kPlayer_Moving;
                const ape::Matrix34& from =
                    seats[currentSlot].stand ? seats[currentSlot].stand->GetWorld() : ape::world::kWorldIdentity;
                const ape::Matrix34& to =
                    seats[targetSlot].stand ? seats[targetSlot].stand->GetWorld() : ape::world::kWorldIdentity;
                const float dx = to.translation.x - from.translation.x;
                const float dy = to.translation.y - from.translation.y;
                const float dz = to.translation.z - from.translation.z;
                const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
                const float speed = config->player_E6DF8EF6;
                moveDuration = speed > 0.0f ? distance / speed : 0.0f;
                moveElapsed = 0.0f;
                ape::QuatFromMatrix34(moveRotFrom, from);
                movePosFrom = from.translation;
                ape::QuatFromMatrix34(moveRotTo, to);
                movePosTo = to.translation;
                const uint32_t clip = targetSlot < currentSlot ? config->player_DF38C969 : config->player_4271AD5C;
                PlayClip(bartender, clip, moveDuration, kDefaultBlend, false, config->player_5533B0E5,
                         config->player_E3997805);
            }
        } else if (command.type == Command::kThrow) {
            playerState = kPlayer_Throwing;
            throwServed = command.flag;
            PlayClip(bartender, config->player_5B3F95D7, 0.0f, kDefaultBlend, false, config->player_5533B0E5,
                     config->player_89CE80B0 > 0.0f ? config->player_89CE80B0 : 1.0f);
        }
        PopCommand();
    }

    if (playerState != kPlayer_Moving)
        return;
    moveElapsed = std::fmin(moveElapsed + dt, moveDuration);
    const bool arrived = moveElapsed >= moveDuration;
    const float t = moveDuration > 0.0f ? moveElapsed / moveDuration : 1.0f;
    ape::Quat rotation{};
    ape::QuatSlerp(rotation, moveRotFrom, moveRotTo, t);
    const ape::Vec3 position = {movePosFrom.x + (movePosTo.x - movePosFrom.x) * t,
                                movePosFrom.y + (movePosTo.y - movePosFrom.y) * t,
                                movePosFrom.z + (movePosTo.z - movePosFrom.z) * t, 0.0f};
    ape::Matrix34 m{};
    ape::Matrix34FromQuat(m, rotation, position);
    bartender->SetTransform(m);
    if (!arrived)
        return;
    currentSlot = targetSlot;
    playerState = kPlayer_Idle;
    PlayClip(bartender, config->playerIdleAnim, 0.0f, kDefaultBlend, true, 0, 1.0f);
}

// @func 0x003A8C30 BartenderMinigame::OnMessage
// Update: in the playing state the misses popup's owner hears of it, the
// player's targets are cleared once, the empty slots cool down (and become
// free), the bartender runs and customers arrive. Then, like the late
// update, the customers, caught and spilled beers are processed and the
// served/missed counts checked: enough misses lose the game. After the win
// (state 1) the screen fades out and the goal hears of the result.
bool BartenderMinigame::OnMessage(const Message& message)
{
    if (message.type == kMsg_Update) {
        const uint8_t state = GetState(0);
        if (state == 1) {
            if (!GetGame()->screenFade.active) {
                SetState(0, 2);
                if (script)
                    script->SetStateAndUpdate(kScript_Over);
                GetGame()->screenFade.Start(config->general_E879F570, kClear, kBlack, false, false);
                GameEvent event;
                InitEvent0D(event, reinterpret_cast<uintptr_t>(this));
                GetGame()->RecordEvent(0, event);
            }
        } else if (state == 0 && !(gameFlags & (kGame_Lost | kGame_Won))) {
            // The second health meter stays off.
            if (hud::HudObject* meter = hud::Hud().meterB)
                meter->SetEnabled(false, false);
            if (!(gameFlags & kGame_PlayerDisarmed)) {
                gameFlags |= kGame_PlayerDisarmed;
                if (entity::Entity* player = GetGame()->PlayerCharacter()) {
                    if (auto* radar = static_cast<components::RadarComponent*>(entity::EntityTargeting(player)))
                        radar->ClearTargets();
                }
            }
            for (size_t i = 0; i < seats.size(); ++i) {
                Seat& seat = seats[i];
                if (seat.cooldown <= 0.0f)
                    continue;
                seat.cooldown -= message.dt;
                if (seat.cooldown < 0.0f) {
                    seat.cooldown = 0.0f;
                    freeSeats.push_back(uint32_t(i));
                }
            }
            UpdateBartender(message.dt);
            if (controls & kControl_SpawnCustomers)
                SpawnCustomers();
        }
    } else if (message.type != kMsg_LateUpdate) {
        return true;
    }

    if (GetState(0) != 0 || (gameFlags & (kGame_Lost | kGame_Won)))
        return true;
    const uint32_t servedBefore = served;
    const uint32_t missesBefore = misses;
    UpdateSeats(message.dt);
    ProcessCaughtBeers();
    ProcessSpilledBeers();
    if (!(gameFlags & kGame_Lost) && served != servedBefore)
        OnServedChanged();
    if ((gameFlags & kGame_Won) || misses == missesBefore)
        return true;
    if (script)
        script->SetStateAndUpdate(kScript_Missed);
    const uint32_t maxMisses = uint32_t(config->general_1051D289);
    if (misses > maxMisses)
        misses = maxMisses;
    if (missesHud)
        penguin::SetPopupVariant(missesHud, int32_t(misses));
    if (misses >= maxMisses) {
        GameEvent event;
        InitEvent0E(event, reinterpret_cast<uintptr_t>(this));
        GetGame()->RecordEvent(0, event);
        gameFlags |= kGame_Lost;
    }
    return true;
}

// @func 0x003A92A0 BartenderMinigame::PrepareRender
void BartenderMinigame::PrepareRender()
{
    if (impatienceGui)
        impatienceGui->SetVisible(true);
    if (impatienceText)
        impatienceText->SetVisible(true);
    // Facing the camera: its axes reversed.
    const agl::AglRenderTarget* view = GetGame()->mainView;
    ape::Matrix34 billboard = view->camera;
    for (ape::Vec3* axis : {&billboard.xAxis, &billboard.yAxis, &billboard.zAxis}) {
        axis->x = -axis->x;
        axis->y = -axis->y;
        axis->z = -axis->z;
    }
    const char* text = config->globalImpatienceStr;
    for (uint32_t index : occupiedSeats) {
        const Seat& seat = seats[index];
        if (seat.state == kSeat_Leaving)
            continue;
        const float ratio = seat.patienceLimit > 0.0f ? seat.patience / seat.patienceLimit : 1.0f;
        if (ratio < config->general_CDBE582D || !seat.bubble)
            continue;
        const ape::Vec3& at = seat.bubble->GetWorld().translation;
        billboard.translation = {at.x, at.y, at.z, billboard.translation.pad};
        if (!text[0] || !impatienceGui || !impatienceText)
            continue;
        impatienceGui->SetTransform(billboard);
        impatienceText->SetText(text, true);
        impatienceGui->Tick(0.0f);
        impatienceGui->Draw();
    }
    if (impatienceGui)
        impatienceGui->SetVisible(false);
    if (impatienceText)
        impatienceText->SetVisible(false);
}

// @func 0x003A9160 BartenderMinigame::SetHudHidden
void BartenderMinigame::SetHudHidden(bool hidden)
{
    Minigame::SetHudHidden(hidden);
    if (hidden) {
        ShowScore();
        ShowMisses();
        return;
    }
    scoreHud->Show(true, true, false);
    if (missesHud)
        missesHud->SetEnabled(false, false);
}

// @func 0x003AAB08 BartenderMinigame::ShowScore
void BartenderMinigame::ShowScore()
{
    scoreHud->ShowText(-1.0f, nullptr, true, false, nullptr, kNoTint);
}

// @func 0x003AAB54 BartenderMinigame::ShowMisses
void BartenderMinigame::ShowMisses()
{
    if (!missesHud)
        return;
    static_cast<hud::HudPopup*>(missesHud)->SetActiveFlag(true);
    missesHud->SetEnabled(true, false);
}

// @func 0x003A95F4 BartenderMinigame::AddCaughtBeer
void BartenderMinigame::AddCaughtBeer(entity::Entity* beer, entity::Entity* customer)
{
    if (!beer || !(beer->flags & entity::kEnt_Alive) || beer->nameHash == 0)
        return;
    for (const CaughtBeer& caught : caughtBeers) {
        if (caught.beer == beer)
            return;
    }
    caughtBeers.push_back({beer, customer});
}

// @func 0x003A96F8 BartenderMinigame::Interface17CSlot5
// @func 0x003A9C1C BartenderMinigame::Interface17CSlot5 (thunk, +0x38)
// Contacts between two beers, and of a beer with the bartender or another
// entity, are ignored. A beer touching a customer is queued as caught;
// touching the world (a body with no owner) as spilled.
// NOTE: the console also writes 1 to the event's word +0x20 on every path;
// its meaning is not known (it is not taken as disabling the contact here).
void BartenderMinigame::Interface17CSlot5(const void* event)
{
    const auto* contact = static_cast<const physics::ContactPointEvent*>(event);
    entity::Entity* owners[2] = {OwnerOf(contact->bodies[0]), OwnerOf(contact->bodies[1])};
    bool isBeer[2] = {};
    bool isBartender[2] = {};
    bool isCustomer[2] = {};
    for (int i = 0; i < 2; ++i) {
        entity::Entity* owner = owners[i];
        if (!owner)
            continue;
        isBeer[i] = owner->def == beerDef;
        isBartender[i] = owner == bartender;
        if (owner->def) {
            for (entity::EntityDef* customerDef : customerDefs)
                isCustomer[i] = isCustomer[i] || owner->def == customerDef;
        }
    }
    if (isBeer[0] == isBeer[1])
        return;   // two beers, or no beer at all
    const int beer = isBeer[0] ? 0 : 1;
    const int other = 1 - beer;
    if (isCustomer[0] || isCustomer[1]) {
        AddCaughtBeer(owners[beer], owners[other]);
        return;
    }
    if (isBartender[0] || isBartender[1] || (owners[0] && owners[1]))
        return;
    entity::Entity* spilled = owners[beer];
    if (!(spilled->flags & entity::kEnt_Alive) || spilled->nameHash == 0)
        return;
    for (const SpilledBeer& known : spilledBeers) {
        if (known.name == spilled->nameHash)
            return;
    }
    spilledBeers.push_back({spilled->nameHash, spilled});
}

// @func 0x003A9C44 BartenderMinigame::Interface180Slot6
// @func 0x003A9D7C BartenderMinigame::Interface180Slot6 (copy, +0x3C)
void BartenderMinigame::Interface180Slot6(void* bodyIn)
{
    auto* body = static_cast<physics::WorldObject*>(bodyIn);
    body->RemoveProperty(kProp_TargetSeat);
    body->RemoveProperty(kProp_IgnoreBeer);
    for (size_t i = 0; i < liveBeers.size(); ++i) {
        if (liveBeers[i].body == bodyIn) {
            liveBeers.erase(liveBeers.begin() + std::ptrdiff_t(i));
            break;
        }
    }
    entity::RigidBodyRemoveContactListener(body, static_cast<entity::EntityInterface17C*>(this));
    entity::RigidBodyRemoveEntityListener(body, static_cast<entity::EntityInterface180*>(this));
}

// @func 0x003A9EF8 BartenderMinigame::ThrowBeer
// The beer leaves the hand at the configured offset, aimed at the target
// point of the current slot (offset beer_4036DEFB in its frame), with the
// configured speed and a random spin (either direction). Its body reports
// its contacts and deletion to the minigame and carries the slot and the
// "served" flag.
void BartenderMinigame::ThrowBeer()
{
    entity::Entity* beer = beerInHand;
    if (!beer || !bartender)
        return;
    beerInHand = nullptr;
    bartender->DetachChild(beer);

    const ape::Matrix34& from = bartender->transform;
    Seat& seat = seats[currentSlot];
    ape::Vec3 aim = config->beer_4036DEFB;
    if (seat.target)
        ape::Matrix34TransformPoint(aim, config->beer_4036DEFB, seat.target->GetWorld());
    ape::Vec3 direction = {aim.x - from.translation.x, aim.y - from.translation.y, aim.z - from.translation.z, 0.0f};
    const float length = std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
    direction.x /= length;
    direction.y /= length;
    direction.z /= length;
    ape::Matrix34 start = from;
    OrientAlong(direction, start);
    ape::Vec3 hand{};
    ape::Matrix34TransformPoint(hand, config->beer_A1235AD9, start);
    start.translation = {hand.x, hand.y, hand.z, start.translation.pad};
    beer->SetTransform(start);
    if (ape::ApeAnimScriptInstance* beerScript = ScriptOf(beer))
        beerScript->SetStateAndUpdate(kBeer_Thrown);

    physics::WorldObject* body = BodyOf(beer);
    if (!body || !body->InWorld())
        return;
    const float speed = config->beer_04B70827;
    entity::RigidBodySetLinearVelocity(body, {direction.x * speed, direction.y * speed, direction.z * speed, 0.0f});

    // Spin: a random sign from the current seed, then one sample per axis.
    ape::RandomState& rng = ape::g_gameRandom;
    const float sign = (rng.seed & 1u) ? 1.0f : -1.0f;
    const uint32_t step1 = RandomStep(rng.seed);
    const uint32_t step2 = RandomMix(step1);
    const uint32_t step3 = RandomMix(step2);
    const uint32_t step4 = RandomMix(step3);
    rng.value = step4 & 0xFFFF;
    rng.seed = RotateLeft(step4, 16);
    constexpr float kInv65535 = 1.0f / 65535.0f;
    const ape::Vec3& lo = config->beerAngleMin;
    const ape::Vec3& hi = config->beerAngleMax;
    const ape::Vec3 spin = {
        (lo.x + (hi.x - lo.x) * float(step1 & 0xFFFF) * kInv65535) * sign,
        (lo.y + (hi.y - lo.y) * float(step2 & 0xFFFF) * kInv65535) * sign,
        (lo.z + (hi.z - lo.z) * float(step3 & 0xFFFF) * kInv65535) * sign, 0.0f};
    entity::RigidBodySetAngularVelocity(body, spin);

    entity::RigidBodyAddContactListener(body, static_cast<entity::EntityInterface17C*>(this));
    entity::RigidBodyAddEntityListener(body, static_cast<entity::EntityInterface180*>(this));
    liveBeers.push_back({body, beer});
    body->SetProperty(kProp_TargetSeat, currentSlot);
    body->SetProperty(kProp_IgnoreBeer, throwServed ? 1u : 0u);
    ++seat.beersInFlight;
}

// @func 0x003AA638 BartenderMinigame::SpawnBeerInHand
void BartenderMinigame::SpawnBeerInHand()
{
    entity::EntityPlacement placement("", beerDef, nullptr, ape::world::kWorldIdentity, ape::world::kWorldUnitScale,
                                      true, false, 0);
    beerInHand = entity::SpawnFromDef(beerDef, placement);
    if (!beerInHand || !bartender)
        return;
    entity::EntityChildLink link;
    link.offset = kZero;
    link.rotation = kIdentityQuat;
    link.partName = config->beer_A7E293B8;
    link.child = beerInHand;
    bartender->AttachChild(link);
}

// @func 0x003AA9F0 BartenderMinigame::OnGameMessage
// @func 0x003AAA64 BartenderMinigame::OnGameMessage (copy, +0x40)
void BartenderMinigame::OnGameMessage(const entity::EntityMessage& msg)
{
    if (playerState != kPlayer_Throwing)
        return;
    if (msg.id == kEvent_PickUpBeer)
        SpawnBeerInHand();
    else if (msg.id == kEvent_ReleaseBeer)
        ThrowBeer();
}

} // namespace gameplay
} // namespace sly
