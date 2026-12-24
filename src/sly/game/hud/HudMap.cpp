// openTIT - The map / status screen element (type bit 0x10000), see HudMap.h.
#include "sly/game/hud/HudMap.h"

#include "sly/game/hud/HudHooks.h"

#include "agl/AglDrawList.h"
#include "agl/gpu/GpuTypes.h"
#include "agl/AglResources.h"
#include "agl/AglTexture.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/core/ApeString.h"
#include "ape/level/ApeGui.h"
#include "ape/level/ApeGuiScript.h"
#include "ape/level/ApeGuiTypes.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSceneSetup.h"
#include "sly/anim/AnimController.h"
#include "sly/components/ComponentHooks.h"
#include "sly/components/RadarComponent.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityDef.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/AudioVoices.h"
#include "sly/game/LevelParams.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/PlayerAbilities.h"
#include "sly/game/SlyGame.h"
#include "sly/game/SpawnManager.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/JobManager.h"
#include "sly/gameplay/Minigame.h"
#include "sly/levels/LevelServices.h"
#include "sly/tuning/HudTuning.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace sly {
namespace hud {

namespace {

// Script states of the page states (0x00F65018). Only "NONE", "Intro",
// "OnUpdate" and "Outro" are known by name.
constexpr uint32_t kPageScriptStates[HudType10000::kMap_StateCount] = {
    ape::NameHash("NONE"),
    ape::NameHash("Intro"),
    ape::NameHash("OnUpdate"),
    ape::NameHash("IdleMap"),  // map page (plays the "_Idle" clip)
    ape::NameHash("IdleStatus"),  // status page
    ape::NameHash("TransMap"),   // turning to the map
    ape::NameHash("TransStatus"),   // turning to the status page
    ape::NameHash("Outro"),
};

// The sounds of the HUD bank the element plays.
constexpr uint32_t kSound_PageTurn = 0x89D631DEu;
constexpr uint32_t kSound_Zoom = 0x34C6B374u;

// Text record ids the status page fills in.
constexpr uint32_t kRecord_Level = ape::NameHash("LevelTITLE");
constexpr uint32_t kRecord_MapNote = ape::NameHash("NotAvailable");
constexpr uint32_t kRecord_Episode = ape::NameHash("EpisodeTitle");
constexpr uint32_t kRecord_TimePeriod = ape::NameHash("DateTitle");
constexpr uint32_t kRecord_Job = ape::NameHash("JobTitle");
constexpr uint32_t kRecord_Goal = ape::NameHash("GoalTitle");
constexpr uint32_t kRecord_GameComplete = ape::NameHash("GameComplete");
constexpr uint32_t kRecord_EpisodeComplete = ape::NameHash("EpisodeComplete");
constexpr uint32_t kRecord_Bottles = ape::NameHash("Bottles_Numerator");
constexpr uint32_t kRecord_BottleTotal = ape::NameHash("Bottles_Denominator");
constexpr uint32_t kRecord_Masks = ape::NameHash("Masks_Numerator");
constexpr uint32_t kRecord_MaskTotal = ape::NameHash("Masks_Denominator");
constexpr uint32_t kRecord_Treasures = ape::NameHash("Treasures_Numerator");
constexpr uint32_t kRecord_TreasureTotal = ape::NameHash("Treasures_Denominator");
constexpr uint32_t kRecord_Safe = ape::NameHash("Safes_Numerator");
constexpr uint32_t kRecord_SafeTotal = ape::NameHash("Safes_Denominator");

// The back button prompt the hideout shows next to the map (0x00F64CE4).
// NOTE: element name unknown.
constexpr uint32_t kBackPromptElement = ape::NameHash("LeftButton");
// Spawn group of the clue bottles. NOTE: name unknown.
constexpr uint32_t kBottleSpawnGroup = ape::NameHash("SSpawnerGroup_Bottle");
// Episode icon instances per episode id (0x00F64F48). NOTE: the instance
// names are not recovered; the last entry repeats the first instance.
struct EpisodeIcon {
    uint32_t episode;
    uint32_t instance;
};
constexpr EpisodeIcon kEpisodeIconTable[HudType10000::kEpisodeIcons] = {
    {ape::NameHash("Paris Prologue"), ape::NameHash("STATIC_MapMenuMaskIconPA")}, {ape::NameHash("Japan"), ape::NameHash("STATIC_MapMenuMaskIconJP")}, {0x002899AFu, ape::NameHash("STATIC_MapMenuMaskIconWW")},
    {ape::NameHash("IceAge"), ape::NameHash("STATIC_MapMenuMaskIconIA")}, {ape::NameHash("England"), ape::NameHash("STATIC_MapMenuMaskIconEN")}, {ape::NameHash("Arabia"), ape::NameHash("STATIC_MapMenuMaskIconAR")},
    {ape::NameHash("Paris Epilogue"), ape::NameHash("STATIC_MapMenuMaskIconPA")},
};

// Pad buttons of the map pages (application player block +0xB8).
constexpr uint32_t kButton_ToMap = 0x4;
constexpr uint32_t kButton_ToStatus = 0x8;
// Stick axes (0x0045B160): left Y zooms, right X/Y pan.
constexpr uint32_t kAxis_Zoom = 1;
constexpr uint32_t kAxis_PanX = 2;
constexpr uint32_t kAxis_PanY = 3;

// The blips turn about this axis (console global 0x01164B70, filled at
// start-up). NOTE: taken to be +Z as elsewhere.
const ape::Vec3 kTurnAxis = {0.0f, 0.0f, 1.0f, 0.0f};

// Running number appended to cloned record objects (0x00F64F80).
int s_recordCloneCounter = 0;

bool ButtonPressed(uint32_t button)
{
    const AppPlayer& pad = GetAppRuntime().players[0];
    return (pad.inputFlags & pad.inputMask & button) != 0;
}

float StickAxis(uint32_t axis)
{
    return GetAppRuntime().players[0].GetAnalog(axis);
}

uint32_t ClipName(const char* prefix, const char* suffix)
{
    char clip[0x60];
    std::snprintf(clip, sizeof clip, "%s_%s", prefix, suffix);
    return ape::HashNameNoCase(clip);
}

uint32_t NumberedName(const char* base, int number)
{
    char name[0x40];
    std::snprintf(name, sizeof name, "%s_%02d", base, number);
    return ape::HashNameNoCase(name);
}

// The geometry instance named `name`, hidden (the map shows copies).
ape::world::ApeObj* FindBlipTemplate(uint32_t name)
{
    if (name == 0)
        return nullptr;
    ape::world::ApeObj* found = ape::world::FindInstance(name, 0);
    if (!found || found->GetType() != ape::world::kObjType_GeomInstance)
        return nullptr;
    found->SetVisible(false, true);
    return found;
}

ape::world::ApeObj* MakeBlip(ape::world::ApeObj* source, const char* name)
{
    ape::world::ApeObj* blip = source->Clone(5);
    if (!blip)
        return nullptr;
    ape::world::AddToDynamicObjects(blip, true);
    blip->SetName(name, true);
    HudSetObjectLod(blip, 13);
    return blip;
}

void MakeBlips(uint32_t templateName, ape::world::ApeObj** out, int count, const char* format)
{
    ape::world::ApeObj* source = FindBlipTemplate(templateName);
    if (!source)
        return;
    for (int i = 0; i < count; ++i) {
        char name[0x40];
        std::snprintf(name, sizeof name, format, i + 1);
        out[i] = MakeBlip(source, name);
    }
}

void ReleaseObject(ape::world::ApeObj*& object)
{
    if (object)
        object->Release();
    object = nullptr;
}

void ShowObject(ape::world::ApeObj* object, bool visible)
{
    if (object)
        object->SetVisible(visible, true);
}

void SetTintColor(ape::world::ApeObj* object, const uint8_t color[4])
{
    if (!object || object->GetType() != ape::world::kObjType_GeomInstance)
        return;
    std::memcpy(static_cast<ape::world::ApeRenderObj*>(object)->m_color, color, 4);
}

const ape::Vec3& WorldPosition(const ape::world::ApeObj* object)
{
    return object->GetWorld().translation;
}

// The state shared by the map materials: alpha blended, no depth test.
void SetMapBlend(agl::AglMaterial* material)
{
    material->blendEnable = true;
    material->blendSrc = agl::gpu::BlendFactor::SrcAlpha;
    material->blendEquation = agl::gpu::BlendEquation::Add;
    material->blendDst = agl::gpu::BlendFactor::OneMinusSrcAlpha;
    material->depthTest = false;
}

// The HUD colour of a character, white when unknown (0x004883C0 with its
// definition's slot 4 value).
ape::xml::Color8 CharacterColor(const entity::Entity* character)
{
    const ape::xml::Color8 white = {0xFF, 0xFF, 0xFF, 0xFF};
    if (!character || !character->def)
        return white;
    return CharacterHudColor(character->def->DefSlot4(), white);
}

int FloorToInt(float value)
{
    return int(std::floor(value));
}

void SetVertex(agl::AglDrawVertex& v, const ape::Vec3& p, const uint8_t color[4], float u, float t)
{
    v.position[0] = p.x;
    v.position[1] = p.y;
    v.position[2] = p.z;
    std::memcpy(v.color, color, 4);
    v.uv[0] = u;
    v.uv[1] = t;
}

} // namespace

// @func 0x00356BA0 HudType10000::HudType10000
HudType10000::HudType10000(HudObjectDef* def_) : HudObject(0, def_)
{
    const HudObjectDef::MapDef& info = def->map;
    std::memset(tint, 0, sizeof tint);
    defaultFade10000 = info.defaultFade;
    fadeTime10000 = -1.0f;
    holdTime10000 = 0.0f;
    floorMinY = -3.40282347e38f;
    floorMaxY = 3.40282347e38f;
    zoom = g_hudMapZoomDefault.Get();
    typeFlags |= kHud_Type10000;
    text[0] = '\0';
    const bool persistent = info.startActive;
    mapFlags = (mapFlags & 0x001FFFFFu) | kM_MapAvailable | (persistent ? (kM_Persistent | kM_Shown) : 0u);

    // The text records: the definition's GUI objects, or copies of them.
    if (info.fieldCount) {
        records = static_cast<HudTextField*>(std::calloc(info.fieldCount, sizeof(HudTextField)));
        for (uint32_t i = 0; i < info.fieldCount; ++i) {
            const HudObjectDef::MapFieldDef& field = info.fields[i];
            HudTextField& record = records[i];
            record.sceneObject = FindInHierarchy(object, field.objectName);
            if (!(field.flags & 0x80000000u)) {
                record.object = field.object;
                record.field_08 = field.textFrame;
                record.label = field.label;
                continue;
            }
            ape::ApeGuiObject* source = field.object;
            if (!source)
                continue;
            char name[0x40];
            std::snprintf(name, sizeof name, "%s_%i", source->name, ++s_recordCloneCounter);
            ape::ApeGuiObject* clone = source->Clone(name, source->parent, source->owner, true);
            record.object = clone;
            if (!clone)
                continue;
            ape::ApeGuiObject* frame = record.field_08;
            if (field.textFrame) {
                frame = ape::FindGuiObject(field.textFrame->name, clone);
                record.field_08 = frame;
            }
            if (!frame)
                frame = clone;
            if (field.label) {
                ape::ApeGuiObject* label = ape::FindGuiObject(field.label->name, frame);
                if (label && (label->GetType() == ape::kGuiObject_Text || label->GetType() == ape::kGuiObject_Type5))
                    record.label = label;
            }
        }
    }

    const char* prefix = def->animPrefix[0] ? def->animPrefix : def->defName;
    if (prefix && prefix[0]) {
        clips[kMap_Intro] = ClipName(prefix, "Intro");
        clips[kMap_Update] = ClipName(prefix, "OnUpdate");
        clips[kMap_MapPage] = ClipName(prefix, "Idle");
        clips[kMap_ToStatus] = ClipName(prefix, "Status");
        clips[kMap_ToMap] = ClipName(prefix, "Map");
        clips[kMap_Outro] = ClipName(prefix, "Outro");
    }

    for (int i = 0; i < 4; ++i) {
        if (info.corners[i].name)
            frameCorners[i] = ape::world::FindInstance(info.corners[i].name, 8);
    }
    if (agl::AglMaterial* source = agl::FindLiveMaterial(info.backgroundMaterial)) {
        frameMaterial = agl::CreateSpriteMaterial(source->textures[0]);
        if (frameMaterial) {
            SetMapBlend(frameMaterial);
            // Only the frame is seen from both sides; the floors keep the
            // default culling, so the map is gone when the panel has turned
            // to the status page.
            frameMaterial->cullFrontFace = 0;
        }
    }

    for (int i = 0; i < kEpisodeIcons; ++i) {
        episodeIcons[i] = ape::world::FindInstance(kEpisodeIconTable[i].instance, 0);
        if (episodeIcons[i]) {
            episodeIcons[i]->SetVisible(false, true);
            HudSetObjectLod(episodeIcons[i], 13);
        }
    }
    episodeMarker = FindInHierarchy(object, info.field_C8);
    statusLight = FindInHierarchy(object, info.field_CC);
    if (object)
        HudSetObjectLod(object, 13);
    for (int i = 0; i < 4; ++i)
        mapCorners[i] = FindInHierarchy(object, info.field_F4[i]);

    // The floors: four point instances each, "<name>_01" .. "<name>_10",
    // up to the first floor missing its origin or far corner.
    for (int i = 0; i < kMaxFloors; ++i) {
        Floor& f = floors[i];
        f.origin = ape::world::FindInstance(NumberedName(info.names[0], i + 1), 0);
        f.edgeU = ape::world::FindInstance(NumberedName(info.names[1], i + 1), 0);
        f.edgeV = ape::world::FindInstance(NumberedName(info.names[2], i + 1), 0);
        f.corner = ape::world::FindInstance(NumberedName(info.names[3], i + 1), 0);
        if (!f.origin || !f.corner)
            break;
        ++floorCount;
    }
    // Each floor's map texture: the live material "<base>" for the first,
    // "<base>2", "<base>3", ... for the others.
    for (int i = 0; i < floorCount; ++i) {
        char name[0x40];
        if (i == 0)
            ape::StrCopyBounded(name, info.text_D0, sizeof name);
        else
            std::snprintf(name, sizeof name, "%s%d", info.text_D0, i + 1);
        const uint32_t hash = ape::HashNameNoCase(name);
        agl::AglMaterial* source = hash ? agl::FindLiveMaterial(hash) : nullptr;
        if (!source)
            continue;
        floorMaterials[i] = agl::CreateSpriteMaterial(source->textures[0]);
        if (floorMaterials[i])
            SetMapBlend(floorMaterials[i]);
        if (source->textures[0])
            source->textures[0]->SetWrap(3, 3, 1);
    }

    MakeBlips(info.playerBlip, playerBlips, kPlayerBlips, "MapBlipPlayer_%02d");
    MakeBlips(info.enemyBlip, enemyBlips, kEnemyBlips, "MapBlipEnemy_%02d");
    MakeBlips(info.goalBlip, goalBlips, kGoalBlips, "MapBlipGoal_%02d");
    MakeBlips(info.goalEdgeBlip, goalEdgeBlips, kGoalBlips, "MapBlipGoalEdge_%02d");
    MakeBlips(info.bottleBlip, bottleBlips, kBottleBlips, "MapBlipBottle_%02d");
    if (ape::world::ApeObj* source = FindBlipTemplate(info.safeBlip))
        safeBlip = MakeBlip(source, "MapBlipSafe_01");
    pageSound = FindHudSound(kSound_PageTurn);
    zoomSound = FindHudSound(kSound_Zoom);
    glow = FindInHierarchy(object, info.glowName);
}

// @func 0x003848FC HudType10000::~HudType10000
// @func 0x00384E9C HudType10000::~HudType10000 (deleting)
HudType10000::~HudType10000()
{
    if (g_game) {
        g_game->RemoveCallback(8, this, nullptr);
        g_game->RemoveCallback(6, this, nullptr);
        g_game->RemoveCallback(4, this, nullptr);
    }
    if (object)
        object->SetVisible(false, true);
    const HudObjectDef::MapDef& info = def->map;
    for (uint32_t i = 0; i < info.fieldCount; ++i) {
        if (records[i].object)
            records[i].object->SetVisible(false);
    }
    if (frameMaterial) {
        frameMaterial->Release();
        frameMaterial = nullptr;
    }
    for (int i = 0; i < floorCount; ++i) {
        if (floorMaterials[i]) {
            floorMaterials[i]->Release();
            floorMaterials[i] = nullptr;
        }
    }
    // Record objects the element made itself go with it.
    for (uint32_t i = 0; i < info.fieldCount; ++i) {
        if ((info.fields[i].flags & 0x80000000u) && records[i].object)
            delete records[i].object;
    }
    std::free(records);
    records = nullptr;
    for (ape::world::ApeObj*& blip : playerBlips)
        ReleaseObject(blip);
    for (ape::world::ApeObj*& blip : enemyBlips)
        ReleaseObject(blip);
    for (int i = 0; i < kGoalBlips; ++i) {
        ReleaseObject(goalBlips[i]);
        ReleaseObject(goalEdgeBlips[i]);
    }
    for (ape::world::ApeObj*& blip : bottleBlips)
        ReleaseObject(blip);
    ReleaseObject(safeBlip);
    audio::SoundNameRelease(zoomSound);
    audio::SoundNameRelease(pageSound);
    audio::StopVoice(zoomVoice, true);
}

// @func 0x00384808 HudType10000::SetActive
void HudType10000::SetActive(bool active)
{
    if (object)
        object->SetVisible(active, true);
    for (uint32_t i = 0; i < def->map.fieldCount; ++i) {
        if (records[i].object)
            records[i].object->SetVisible(active);
    }
}

// @func 0x00384EE4 HudType10000::SetRecordText
void HudType10000::SetRecordText(const char* newText, uint32_t id)
{
    if (!newText || id == 0)
        return;
    const HudObjectDef::MapDef& info = def->map;
    for (uint32_t i = 0; i < info.fieldCount; ++i) {
        if (info.fields[i].id != id)
            continue;
        // NOTE: the console writes the definition's label, not the record's
        // own (they differ only for cloned records).
        if (ape::ApeGuiObject* label = info.fields[i].label) {
            label->SetText(newText, false);
            label->Invalidate();
        }
        return;
    }
}

void HudType10000::PlayPageState(uint32_t state, bool loop)
{
    const bool started = PlayHudClip(animController, clips[state], 1.0f, loop);
    mapFlags = started ? (mapFlags | kM_AnimOk) : (mapFlags & ~uint32_t(kM_AnimOk));
    if (animScript) {
        auto* script = static_cast<ape::ApeAnimScriptInstance*>(animScript);
        const bool taken = script->SetStateAndUpdate(kPageScriptStates[state]);
        mapFlags = taken ? (mapFlags | kM_ScriptOk) : (mapFlags & ~uint32_t(kM_ScriptOk));
    }
}

bool HudType10000::PageStateDone() const
{
    if ((mapFlags & kM_AnimOk) && !HudClipDone(animController))
        return false;
    if (mapFlags & kM_ScriptOk) {
        auto* script = static_cast<ape::ApeAnimScriptInstance*>(animScript);
        if (!script || !script->IsFinished(false))
            return false;
    }
    return true;
}

bool HudType10000::InView(const float uv[2]) const
{
    return viewLeft <= uv[0] && uv[0] <= viewRight && viewTop <= uv[1] && uv[1] <= viewBottom;
}

void HudType10000::ResizeView()
{
    const float centerU = playerU, centerV = playerV;
    const float halfHeight = 1.0f / zoom * 0.5f;
    const float halfWidth = mapWidth / mapHeight / zoom * 0.5f;
    viewLeft = centerU - halfWidth;
    viewTop = centerV - halfHeight;
    viewRight = centerU + halfWidth;
    viewBottom = centerV + halfHeight;
}

void HudType10000::CenterView()
{
    zoom = g_hudMapZoomDefault.Get();
    ResizeView();
}

// @func 0x00385008 HudType10000::BeginShow
void HudType10000::BeginShow()
{
    const HudObjectDef::MapDef& info = def->map;
    mapFlags |= kM_Shown;
    SetPageState(kMap_Intro);
    if (object)
        object->SetVisible(true, true);
    PlayPageState(kMap_Intro, false);
    for (uint32_t i = 0; i < info.fieldCount; ++i) {
        HudTextField& record = records[i];
        if (!record.object)
            continue;
        record.object->SetVisible(record.field_08 != nullptr);
        if (info.fields[i].introScript) {
            ape::StopGuiScripts("", record.object);
            ape::PlayGuiScript(info.fields[i].introScript, record.object, true, false);
        }
    }

    // The floor the player is on: floors are ordered by height; the player
    // stands on the highest one whose origin is below them.
    ape::Vec3 playerPos = ape::world::kWorldZero;
    floorMinY = -3.40282347e38f;
    floorMaxY = 3.40282347e38f;
    floor = 0;
    const entity::Entity* player = g_game ? g_game->players[0].character : nullptr;
    if (player) {
        playerPos = player->Position();
        for (int i = 1; i < floorCount; ++i) {
            const float originY = WorldPosition(floors[i].origin).y;
            if (playerPos.y <= originY)
                break;
            floor = i;
            floorMinY = originY;
            floorMaxY = i < floorCount - 1 ? WorldPosition(floors[i + 1].origin).y : 3.40282347e38f;
        }
    }

    game::JobManager* jobs = game::GetJobManager();
    game::Job* job = jobs ? jobs->currentJob : nullptr;
    const game::Episode* running = jobs ? jobs->instance : nullptr;
    goals::Goal* tracked = jobs ? jobs->trackedGoal : nullptr;

    const char* levelName = nullptr;
    if (g_game)
        levelName = g_game->levelParams ? g_game->levelParams->headline : g_game->CurrentLevelName();
    SetRecordText(levelName, kRecord_Level);
    const bool mapShown = floorMaterials[floor] && (mapFlags & kM_MapAvailable);
    SetRecordText(mapShown ? "" : "$STR_MAP_NOT_AVAILABLE", kRecord_MapNote);

    char buffer[0x100];
    const float gameComplete = jobs ? jobs->GameCompletion(nullptr) : 0.0f;
    std::snprintf(buffer, sizeof buffer, "$STR_GAME_COMPLETE %d$STR_PERCENTAGE", FloorToInt(gameComplete));
    static const uint8_t kWhite[4] = {0xFF, 0xFF, 0xFF, 0xFF};   // 0x01164CA0
    const ape::xml::Color8 disabled = g_hudMapIconDisabledColor.Get();
    const uint8_t disabledColor[4] = {disabled.r, disabled.g, disabled.b, disabled.a};
    if (!job) {
        SetRecordText("$STR_EPISODE $STR_NONE", kRecord_Episode);
        SetRecordText("", kRecord_TimePeriod);
        SetRecordText("$STR_JOB $STR_NONE", kRecord_Job);
        SetRecordText("$STR_GOAL $STR_NONE", kRecord_Goal);
        SetRecordText(buffer, kRecord_GameComplete);
        SetRecordText("", kRecord_EpisodeComplete);
        const uint32_t unavailable[] = {kRecord_Bottles, kRecord_BottleTotal, kRecord_Masks, kRecord_MaskTotal,
                                        kRecord_Treasures, kRecord_TreasureTotal, kRecord_Safe, kRecord_SafeTotal};
        for (size_t i = 0; i < sizeof unavailable / sizeof unavailable[0]; ++i)
            SetRecordText((i & 1) ? "$STR_NOT_AVAILABLE_02" : "$STR_NOT_AVAILABLE_01", unavailable[i]);
        SetTintColor(statusLight, disabledColor);
    } else {
        char line[0x420];
        std::snprintf(line, sizeof line, "$STR_EPISODE %s", job->name);
        SetRecordText(line, kRecord_Episode);
        SetRecordText(job->timePeriod, kRecord_TimePeriod);
        std::snprintf(line, sizeof line, "$STR_JOB %s", running ? running->name : "$STR_NONE");
        SetRecordText(line, kRecord_Job);
        std::snprintf(line, sizeof line, "$STR_GOAL %s", tracked ? tracked->GetDescription() : "$STR_NONE");
        SetRecordText(line, kRecord_Goal);
        SetRecordText(buffer, kRecord_GameComplete);
        std::snprintf(line, sizeof line, "$STR_EPISODE_COMPLETE %d$STR_PERCENTAGE", FloorToInt(job->Completion()));
        SetRecordText(line, kRecord_EpisodeComplete);
        std::snprintf(line, sizeof line, "%d", job->CollectedMasks());
        SetRecordText(line, kRecord_Masks);
        std::snprintf(line, sizeof line, "%d", job->MaskCount());
        SetRecordText(line, kRecord_MaskTotal);
        // The clue bottles, treasures and safe are only counted in episodes
        // with treasures.
        const int treasures = job->TreasureCount();
        auto count = [&](uint32_t id, bool second, int value) {
            if (!treasures) {
                SetRecordText(second ? "$STR_NOT_AVAILABLE_02" : "$STR_NOT_AVAILABLE_01", id);
                return;
            }
            std::snprintf(line, sizeof line, "%d", value);
            SetRecordText(line, id);
        };
        count(kRecord_Bottles, false, treasures ? job->CollectedBottles() : 0);
        count(kRecord_BottleTotal, true, game::g_defaultBottleCount);
        count(kRecord_Treasures, false, treasures ? job->CollectedTreasures() : 0);
        count(kRecord_TreasureTotal, true, treasures);
        count(kRecord_Safe, false, treasures && job->SafeState() == 3 ? 1 : 0);
        count(kRecord_SafeTotal, true, 1);
        SetTintColor(statusLight, treasures ? kWhite : disabledColor);
    }

    // The view starts around the player on their floor.
    const Floor& f = floors[floor];
    if ((mapFlags & kM_MapAvailable) && floorMaterials[floor] && mapCorners[0] && mapCorners[3] && f.origin &&
        f.corner) {
        zoom = g_hudMapZoomDefault.Get();
        const ape::Vec3& origin = WorldPosition(f.origin);
        const ape::Vec3& corner = WorldPosition(f.corner);
        floorWidth = std::fabs(origin.x - corner.x);
        floorDepth = std::fabs(origin.z - corner.z);
        mapWidth = std::fabs(WorldPosition(mapCorners[0]).x - WorldPosition(mapCorners[3]).x);
        mapHeight = std::fabs(WorldPosition(mapCorners[0]).y - WorldPosition(mapCorners[3]).y);
        float uv[2];
        MapCoords(uv, playerPos);
        playerU = uv[0];
        playerV = uv[1];
        CenterView();
    }

    // In the hideout the back button prompt comes up with the map.
    if (HudObject** prompt = Hud().objects.Find(kBackPromptElement)) {
        if (*prompt && ((*prompt)->typeFlags & kHud_Object))
            (*prompt)->ShowText(-1.0f, "$HIDEOUT_BUTTON_BACK", true);
    }
}

// @func 0x00385F00 HudType10000::SetBlipsVisible
void HudType10000::SetBlipsVisible(bool visible)
{
    for (ape::world::ApeObj* blip : playerBlips)
        ShowObject(blip, visible);
    for (ape::world::ApeObj* blip : enemyBlips)
        ShowObject(blip, visible);
    for (int i = 0; i < kGoalBlips; ++i) {
        ShowObject(goalBlips[i], visible);
        ShowObject(goalEdgeBlips[i], visible);
    }
    for (ape::world::ApeObj* blip : bottleBlips)
        ShowObject(blip, visible);
    ShowObject(safeBlip, visible);
}

// @func 0x00386140 HudType10000::Hide
void HudType10000::Hide(bool a, bool b)
{
    if ((mapFlags & kM_Suppressed) || !(mapFlags & kM_Shown))
        return;
    const HudObjectDef::MapDef& info = def->map;
    const uint32_t state = PageState();
    if (state == kMap_Outro || state == kMap_Hidden) {
        if ((!(mapFlags & kM_LeaveA) && !a) || state != kMap_Hidden) {
            if (((mapFlags & kM_LeaveB) || b) && state == kMap_Hidden && !*Hud().hideList.Find(RegisteredName()))
                Hud().hideList.Add(RegisteredName(), this);
        } else {
            Refresh();
        }
    } else {
        mapFlags = (mapFlags & ~(kM_LeaveB | kM_LeaveA)) | (b ? kM_LeaveB : 0u) | (a ? kM_LeaveA : 0u);
        fadeTime10000 = -1.0f;
        SetPageState(kMap_Outro);
        PlayPageState(kMap_Outro, false);
        if (object)
            object->SetVisible(true, true);
        SetBlipsVisible(false);
        for (uint32_t i = 0; i < info.fieldCount; ++i) {
            HudTextField& record = records[i];
            if (!record.object)
                continue;
            record.object->SetVisible(record.field_08 != nullptr);
            if (info.fields[i].outroScript) {
                ape::StopGuiScripts("", record.object);
                ape::PlayGuiScript(info.fields[i].outroScript, record.object, true, false);
            }
        }
        // The back button prompt leaves with the map.
        if (HudObject** prompt = Hud().objects.Find(kBackPromptElement)) {
            HudObject* element = *prompt;
            if (element && (element->typeFlags & kHud_Object) && !element->Suppressed())
                element->PlayIntro(false, false);
        }
    }
    linked10000 = nullptr;
}

// @func 0x00386560 HudType10000::Show
void HudType10000::Show(float fade, const char* newText, bool flag, HudObject* linkedTo, const uint8_t color[4])
{
    if ((mapFlags & kM_Suppressed) || !(mapFlags & kM_Shown))
        return;
    if (flag)
        mapFlags |= kM_LeaveA;
    std::memcpy(tint, color, 4);
    fadeTime10000 = fade;
    const uint32_t state = PageState();
    if (state == kMap_MapPage || state == kMap_Update) {
        // Already up: the update animation and the hold time start again.
        holdTime10000 = fade < 0.0f ? defaultFade10000 : fade;
        SetPageState(kMap_Update);
        PlayPageState(kMap_Update, false);
    } else if (state == kMap_Hidden || state == kMap_Outro) {
        linked10000 = linkedTo;
        if (!linkedTo || !linkedTo->object || !linkedTo->object->IsVisible())
            BeginShow();
    }
    if (newText && def->map.fieldCount) {
        if (ape::ApeGuiObject* label = records[0].label) {
            label->SetText(newText, false);
            label->Invalidate();
        }
    }
}

// @func 0x00386768 HudType10000::Update
void HudType10000::Update(float dt)
{
    if ((mapFlags & kM_Suppressed) || !(mapFlags & kM_Shown))
        return;
    if (PageState() == kMap_Hidden && !(mapFlags & kM_ShowReq) && !(mapFlags & kM_HideReq) && !linked10000)
        return;
    const HudObjectDef::MapDef& info = def->map;
    if (g_game) {
        g_game->AddCallback(8, reinterpret_cast<void*>(&DrawRecordsCallback), this, nullptr);
        g_game->AddCallback(6, reinterpret_cast<void*>(&DrawMapCallback), this, nullptr);
        g_game->AddCallback(4, reinterpret_cast<void*>(&UpdateBlipsCallback), this, nullptr);
    }
    if (mapFlags & kM_ShowReq) {
        const char* current = nullptr;
        if (info.fieldCount && records[0].label && records[0].label->GetType() == ape::kGuiObject_Text)
            current = static_cast<ape::ApeGuiLabel*>(records[0].label)->GetText();
        static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
        Show(-1.0f, current, false, nullptr, kNoTint);
        // The text kept for the next show goes to the first record.
        if (info.fieldCount && records[0].label) {
            records[0].label->SetText(text, false);
            records[0].label->Invalidate();
        }
        text[0] = '\0';
        mapFlags &= ~uint32_t(kM_ShowReq);
    } else if (mapFlags & kM_HideReq) {
        Hide((mapFlags & kM_LeaveA) != 0, (mapFlags & kM_LeaveB) != 0);
        mapFlags &= ~uint32_t(kM_HideReq);
    }

    // Record colours: the tint, else the player's HUD colour for records
    // that ask for it, else the record's own colour; the alpha follows the
    // element's object.
    if (info.fieldCount) {
        ape::world::ApeObj* geometry =
            (object && object->GetType() == ape::world::kObjType_GeomInstance) ? object : nullptr;
        const entity::Entity* player = g_game ? g_game->players[0].character : nullptr;
        for (uint32_t i = 0; i < info.fieldCount; ++i) {
            ape::ApeGuiObject* label = records[i].label;
            if (!label)
                continue;
            const HudObjectDef::MapFieldDef& field = info.fields[i];
            ape::xml::Color8 color = label->GetColor();
            if (tint[3]) {
                color = {tint[0], tint[1], tint[2], tint[3]};
            } else if ((field.flags & 0x40000000u) && player) {
                color = CharacterColor(player);
            } else if (field.color[3]) {
                color = {field.color[0], field.color[1], field.color[2], field.color[3]};
            }
            if (geometry)
                color.a = geometry->m_byteA8;
            label->SetColor(color);
        }
    }

    switch (PageState()) {
    case kMap_Outro:
        if (PageStateDone()) {
            HudObject* linkedTo = linked10000;
            Refresh();
            if (linkedTo)
                BeginShow();
        }
        break;
    case kMap_ToStatus:
        if (!(mapFlags & kM_AnimOk) || HudClipDone(animController))
            SetPageState(kMap_StatusPage);
        break;
    case kMap_ToMap:
        if (!(mapFlags & kM_AnimOk) || HudClipDone(animController))
            SetPageState(kMap_MapPage);
        break;
    case kMap_StatusPage:
        if (ButtonPressed(kButton_ToMap)) {
            SetPageState(kMap_ToMap);
            PlayPageState(kMap_ToMap, false);
            audio::StopVoice(zoomVoice, true);
            zoomVoice = 0;
            audio::PlaySound(pageSound, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
        }
        break;
    case kMap_MapPage:
        UpdateMapPage(dt);
        break;
    case kMap_Update:
        FinishUpdate();
        break;
    case kMap_Intro:
        if (PageStateDone()) {
            SetPageState(kMap_MapPage);
            holdTime10000 = fadeTime10000 < 0.0f ? defaultFade10000 : fadeTime10000;
            PlayPageState(kMap_MapPage, true);
            // Records without a frame only show once the intro is over.
            for (uint32_t i = 0; i < info.fieldCount; ++i) {
                if (!records[i].field_08 && records[i].object)
                    records[i].object->SetVisible(true);
            }
        }
        break;
    case kMap_Hidden:
        if (linked10000 && (!linked10000->object || !linked10000->object->IsVisible()))
            BeginShow();
        break;
    default:
        break;
    }
    HudObject::Update(dt);
}

// @func 0x00387188 HudType10000::UpdateMapPage
void HudType10000::UpdateMapPage(float dt)
{
    if (!offsetTween.IsFinished()) {
        offsetTween.Update(dt);
        if (object) {
            ape::Matrix34 local = object->GetLocal();
            local.translation.x = offset.x;
            local.translation.y = offset.y;
            local.translation.z = offset.z;
            object->SetLocal(local);
            object->MarkDirty();
        }
    }
    if (holdTime10000 > 0.0f) {
        // The hold time only runs once the element has stopped sliding.
        if (offsetTween.IsFinished())
            holdTime10000 -= dt;
        if (holdTime10000 <= 0.0f)
            Hide((mapFlags & kM_OutroA) != 0, (mapFlags & kM_OutroB) != 0);
    }

    if (ButtonPressed(kButton_ToStatus)) {
        SetPageState(kMap_ToStatus);
        PlayPageState(kMap_ToStatus, false);
        audio::StopVoice(zoomVoice, true);
        zoomVoice = 0;
        audio::PlaySound(pageSound, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
        return;
    }

    // The left stick zooms (up zooms in) between the tuning limits.
    const float oldZoom = zoom;
    float newZoom = zoom - g_hudMapZoomStep.Get() * dt * StickAxis(kAxis_Zoom);
    newZoom = std::min(newZoom, g_hudMapZoomMax.Get());
    newZoom = std::max(newZoom, g_hudMapZoomMin.Get());
    zoom = newZoom;
    // NOTE: the console resizes around the player's position, not the
    // view's centre, then pans by the right stick (both axes scaled by the
    // view's width).
    ResizeView();
    const float width = std::fabs(viewRight - viewLeft);
    const float height = std::fabs(viewBottom - viewTop);
    const float panU = StickAxis(kAxis_PanX) * (g_hudMapPanStep.Get() * dt) * width;
    const float panV = StickAxis(kAxis_PanY) * (g_hudMapPanStep.Get() * dt) * width;
    playerU += panU;
    playerV += panV;
    viewLeft += panU;
    viewRight += panU;
    viewTop += panV;
    viewBottom += panV;
    // At least the buffer's share of the map stays in view.
    const float buffer = g_hudMapUVBuffer.Get() / zoom;
    auto keepInside = [&](float& low, float& high, float& center, float size) {
        if (low > 1.0f - buffer) {
            const float shift = low - (1.0f - buffer);
            low -= shift;
            high -= shift;
            center -= shift;
        }
        if (low < buffer - size) {
            const float shift = low - (buffer - size);
            low -= shift;
            high -= shift;
            center -= shift;
        }
    };
    keepInside(viewLeft, viewRight, playerU, width);
    keepInside(viewTop, viewBottom, playerV, height);

    // The zoom sound loops while the zoom changes.
    if (zoom == oldZoom) {
        audio::StopVoice(zoomVoice, true);
        zoomVoice = 0;
    } else if (!zoomVoice) {
        zoomVoice = audio::PlaySound(zoomSound, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
    }
}

// @func 0x00387748 HudType10000::FinishUpdate
void HudType10000::FinishUpdate()
{
    if (!PageStateDone())
        return;
    SetPageState(kMap_MapPage);
    holdTime10000 = fadeTime10000 < 0.0f ? defaultFade10000 : fadeTime10000;
    PlayPageState(kMap_MapPage, true);
}

// @func 0x00387868 HudType10000::Refresh
void HudType10000::Refresh()
{
    SetActive(false);
    const float origin[3] = {ape::world::kWorldZero.x, ape::world::kWorldZero.y, ape::world::kWorldZero.z};
    SetStackOffset(origin, true);
    linked10000 = nullptr;
    holdTime10000 = 0.0f;
    animState &= 1u;
    fadeTime10000 = -1.0f;
    text[0] = '\0';
    // Keep the suppression, requests and the persistent bit; a persistent
    // element stays shown unless it was told to leave.
    const uint32_t old = mapFlags;
    uint32_t flags = old & 0x927FFFFFu;
    if (!(old & kM_LeaveA))
        flags = (old & 0xB27FFFFFu) | ((old & kM_Persistent) ? kM_Shown : 0u);
    mapFlags = flags;
    if ((mapFlags & kM_LeaveB) && !*Hud().hideList.Find(RegisteredName()))
        Hud().hideList.Add(RegisteredName(), this);
    SetBlipsVisible(false);
    audio::StopVoice(zoomVoice, true);
    zoomVoice = 0;
}

// @func 0x00387A80 HudType10000::SetEnabled
void HudType10000::SetEnabled(bool enabled, bool flag)
{
    if (!enabled) {
        Hide(flag, false);
    } else if (!(mapFlags & kM_Shown)) {
        static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
        Show(-1.0f, nullptr, false, nullptr, kNoTint);
    }
}

// @func 0x00387E98 HudType10000::MapCoords
void HudType10000::MapCoords(float out[2], const ape::Vec3& position) const
{
    out[0] = 0.0f;
    out[1] = 0.0f;
    const Floor& f = floors[floor];
    if (!f.origin || !f.corner)
        return;
    const ape::Vec3& origin = WorldPosition(f.origin);
    float u, v;
    if (!f.edgeU || !f.edgeV) {
        // An axis aligned floor: the ground offsets from its origin.
        u = std::fabs(position.x - origin.x);
        v = std::fabs(position.z - origin.z);
    } else {
        // Distances along the floor's two edges.
        const ape::Vec3& a = WorldPosition(f.edgeU);
        const ape::Vec3& b = WorldPosition(f.edgeV);
        ape::Vec3 edgeU = {a.x - origin.x, a.y - origin.y, a.z - origin.z, 0.0f};
        ape::Vec3 edgeV = {b.x - origin.x, b.y - origin.y, b.z - origin.z, 0.0f};
        const float lenU = 1.0f / std::sqrt(edgeU.x * edgeU.x + edgeU.y * edgeU.y + edgeU.z * edgeU.z);
        const float lenV = 1.0f / std::sqrt(edgeV.x * edgeV.x + edgeV.y * edgeV.y + edgeV.z * edgeV.z);
        const float dx = position.x - origin.x, dy = position.y - origin.y, dz = position.z - origin.z;
        u = std::fabs(dx * edgeU.x * lenU + dy * edgeU.y * lenU + dz * edgeU.z * lenU);
        v = std::fabs(dx * edgeV.x * lenV + dy * edgeV.y * lenV + dz * edgeV.z * lenV);
    }
    // NOTE: both are divided by the floor's depth, as on the console.
    out[0] = u / floorDepth;
    out[1] = v / floorDepth;
}

// @func 0x00387B00 HudType10000::BlipFrame
void HudType10000::BlipFrame(ape::Matrix34& out, float uv[2]) const
{
    const ape::Vec3& topLeft = WorldPosition(mapCorners[0]);
    const ape::Vec3& topRight = WorldPosition(mapCorners[1]);
    const ape::Vec3& bottomLeft = WorldPosition(mapCorners[2]);
    out = ape::world::kWorldIdentity;
    // The position within the visible part of the map.
    uv[0] = std::fabs(uv[0] - viewLeft) / std::fabs(viewRight - viewLeft);
    uv[1] = std::fabs(uv[1] - viewTop) / std::fabs(viewBottom - viewTop);
    // The map plane's axes: x along the top edge, y up the left edge.
    ape::Vec3 x = {topRight.x - topLeft.x, topRight.y - topLeft.y, topRight.z - topLeft.z, 0.0f};
    ape::Vec3 y = {topLeft.x - bottomLeft.x, topLeft.y - bottomLeft.y, topLeft.z - bottomLeft.z, 0.0f};
    auto normalize = [](ape::Vec3& v) {
        const float inv = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        v.x *= inv;
        v.y *= inv;
        v.z *= inv;
    };
    normalize(x);
    normalize(y);
    const ape::Vec3 z = {x.y * y.z - x.z * y.y, x.z * y.x - x.x * y.z, x.x * y.y - x.y * y.x, 0.0f};
    y = {z.y * x.z - z.z * x.y, z.z * x.x - z.x * x.z, z.x * x.y - z.y * x.x, 0.0f};
    out.xAxis = x;
    out.yAxis = y;
    out.zAxis = z;
    ape::Matrix34NormalizeAxes(out);
    out.translation.x = topLeft.x + (topRight.x - topLeft.x) * uv[0];
    out.translation.y = topLeft.y + (bottomLeft.y - topLeft.y) * uv[1];
    out.translation.z = topLeft.z + (topRight.z - topLeft.z) * uv[0];
}

void HudType10000::PlaceBlip(ape::world::ApeObj* blip, float uv[2], const ape::Matrix34* turn, const uint8_t color[4],
                             const ape::Vec3& scale)
{
    if (!blip)
        return;
    ape::Matrix34 frame;
    BlipFrame(frame, uv);
    if (turn)
        ape::Matrix34PreMultiply(frame, *turn);
    blip->SetLocalTransform(frame);
    blip->SetVisible(object && object->IsVisible(), true);
    SetTintColor(blip, color);
    blip->UpdateWorld(false, false);
    blip->SetScale(scale, true);
}

// @func 0x00388070 HudType10000::UpdateBlips
void HudType10000::UpdateBlips()
{
    const HudObjectDef::MapDef& info = def->map;
    game::JobManager* jobs = game::GetJobManager();

    // The running episode's icon sits on the episode marker.
    const uint32_t episode = (jobs && jobs->currentJob) ? jobs->currentJob->field_2D4 : 0;
    int shownIcon = -1;
    for (int i = 0; i < kEpisodeIcons; ++i) {
        if (!episodeIcons[i])
            continue;
        episodeIcons[i]->SetVisible(false, true);
        if (kEpisodeIconTable[i].episode == episode)
            shownIcon = i;
    }
    if (episodeMarker && shownIcon >= 0 && episodeIcons[shownIcon]) {
        ape::world::ApeObj* icon = episodeIcons[shownIcon];
        icon->SetVisible(true, true);
        icon->SetLocalTransform(episodeMarker->GetWorld());
        icon->UpdateWorld(false, false);
    }

    SetBlipsVisible(false);
    const Floor& f = floors[floor];
    if (!(mapFlags & kM_MapAvailable) || !mapCorners[0] || !mapCorners[1] || !mapCorners[2] || !mapCorners[3] ||
        !f.origin || !f.corner || PageState() != kMap_MapPage)
        return;

    // The blips shrink as the map zooms in when the tuning asks for it.
    float size = 1.0f;
    if (g_hudMapBlipScaleEnable.Get())
        size = g_hudMapBlipScaleMin.Get() * (1.0f / (viewBottom - viewTop));
    const ape::Vec3 scale = {size, size, size, 0.0f};
    const auto onFloor = [this](float y) { return floorMinY <= y && y < floorMaxY; };

    // Players, pointing where they face. A racing minigame shows its racers
    // instead of the player slots. Every character takes a blip, shown or not.
    int placed = 0;
    gameplay::Minigame* minigame = g_game ? g_game->minigame : nullptr;
    const bool racers = g_game && g_game->LevelParamsMode1() && minigame && (minigame->flags1C & 2u);
    for (int i = 0; i < kPlayerBlips; ++i) {
        entity::Entity* character = nullptr;
        if (racers)
            character = MinigameRacer(minigame, uint32_t(i));
        else if (g_game)
            character = g_game->pausedEntities[i];
        if (!character)
            continue;
        const ape::Vec3& pos = character->Position();
        float uv[2];
        MapCoords(uv, pos);
        if (onFloor(pos.y) && InView(uv)) {
            const ape::Vec3& facing = character->transform.zAxis;
            const ape::Vec3 ahead = {pos.x + facing.x, pos.y + facing.y, pos.z + facing.z, 0.0f};
            float aheadUv[2];
            MapCoords(aheadUv, ahead);
            const float heading = std::atan2(-(aheadUv[1] - uv[1]), aheadUv[0] - uv[0]);
            ape::Matrix34 turn;
            ape::MatrixAxisAngle(heading - 1.5707964f, turn, kTurnAxis);
            const ape::xml::Color8 c = CharacterColor(character);
            const uint8_t color[4] = {c.r, c.g, c.b, c.a};
            PlaceBlip(playerBlips[placed], uv, &turn, color, scale);
        }
        ++placed;
    }

    // Goal markers from the player's radar; markers outside the view get an
    // edge blip at the view's border pointing at them.
    entity::Entity* player = g_game ? g_game->players[0].character : nullptr;
    auto* radar = player ? static_cast<components::RadarComponent*>(entity::EntityTargeting(player)) : nullptr;
    uint8_t defaultColor[4] = {0xFF, 0xA5, 0x00, 0xFF};   // 0x01164CBC (orange)
    if (player) {
        const ape::xml::Color8 c = CharacterColor(player);
        defaultColor[0] = c.r;
        defaultColor[1] = c.g;
        defaultColor[2] = c.b;
        defaultColor[3] = c.a;
    }
    if (radar) {
        goals::GoalMarkerList markers;
        radar->CollectGoalMarkers(&markers);
        radar->CollectTriggerMarkers(&markers);
        radar->CollectMarkers(&markers);
        int goalsPlaced = 0, edgesPlaced = 0;
        for (size_t i = 0; i < markers.markers.Count() && goalsPlaced < kGoalBlips && edgesPlaced < kGoalBlips; ++i) {
            const goals::GoalMarker& marker = markers.markers[i];
            if ((marker.flags78 & 0x01000000u) || !marker.entity)
                continue;
            const ape::Vec3& pos = static_cast<const entity::Entity*>(marker.entity)->Position();
            if (!onFloor(pos.y))
                continue;
            float uv[2];
            MapCoords(uv, pos);
            const uint8_t* color = marker.color[3] ? marker.color : defaultColor;
            if (InView(uv)) {
                PlaceBlip(goalBlips[goalsPlaced++], uv, nullptr, color, scale);
                continue;
            }
            const float clampedU = std::max(std::min(uv[0], viewRight), viewLeft);
            const float clampedV = std::max(std::min(uv[1], viewBottom), viewTop);
            const float heading = std::atan2(-(uv[1] - clampedV), uv[0] - clampedU);
            ape::Matrix34 turn;
            ape::MatrixAxisAngle(heading - 1.5707964f, turn, kTurnAxis);
            float edgeUv[2] = {clampedU, clampedV};
            PlaceBlip(goalEdgeBlips[edgesPlaced++], edgeUv, &turn, color, scale);
        }
    }

    // Enemies: actors of team 1 or 3 that are not hidden from targeting.
    if (radar && !radar->ignoreEntities) {
        int enemies = 0;
        const uint32_t count = entity::EntityCount(entity::kList_All);
        for (uint32_t i = 0; i < count && enemies < kEnemyBlips; ++i) {
            entity::Entity* e = entity::EntityAt(entity::kList_All, i);
            if (!e || !(e->typeBits[0] & 8u))
                continue;
            const uint32_t team = (e->flags >> 22) & 3u;
            if ((team != 1 && team != 3) || (e->classBits & entity::kClass_20) || !onFloor(e->Position().y))
                continue;
            float uv[2];
            MapCoords(uv, e->Position());
            if (InView(uv))
                PlaceBlip(enemyBlips[enemies], uv, nullptr, info.colors[0], scale);
            ++enemies;
        }
    }

    // Clue bottles not found yet and the closed safe, once the player has
    // the ability that shows them.
    if (!g_game || !game::PlayerProfileRef{g_game->players[0].index}.HasAbility(2))
        return;
    SpawnGroup* group = g_spawnManager ? g_spawnManager->FindGroup(kBottleSpawnGroup) : nullptr;
    game::Job* current = jobs ? jobs->CurrentEpisode() : nullptr;
    if (group && current && current->bottleSlot != 0xFF) {
        // NOTE: the console only warns about an episode slot of 12 or more.
        if (current->bottleSlot < game::PlayerProgress::kEpisodeSlots) {
            const uint32_t found = g_game->progress.bottleBits[current->bottleSlot];
            int bottles = 0;
            for (int i = 0; i < group->spawnerCount && i < kBottleBlips; ++i) {
                if (found & (1u << i))
                    continue;
                if (Spawner* spawner = group->FindSpawner(i)) {
                    const ape::Matrix34 at = levels::SpawnerTransform(spawner);
                    float uv[2];
                    MapCoords(uv, at.translation);
                    if (InView(uv))
                        PlaceBlip(bottleBlips[bottles], uv, nullptr, info.colors[1], scale);
                }
                ++bottles;
            }
        }
    }
    // NOTE: the console compares the source's whole word +0x44 with 2.
    if (jobs && jobs->safeSource && game::SafeSourceState(jobs->safeSource) < 2) {
        if (auto* safe = static_cast<entity::Entity*>(components::SafeSourceEntity(jobs->safeSource))) {
            float uv[2];
            MapCoords(uv, safe->Position());
            if (InView(uv))
                PlaceBlip(safeBlip, uv, nullptr, info.colors[2], scale);
        }
    }
}

// @func 0x00389368 HudType10000::DrawRecords
void HudType10000::DrawRecords()
{
    for (uint32_t i = 0; i < def->map.fieldCount; ++i) {
        ape::ApeGuiObject* frame = records[i].field_08;
        const ape::world::ApeObj* anchor = records[i].sceneObject;
        if (!frame || !anchor || !anchor->IsVisible())
            continue;
        // The GUI's x and y axes point the other way from the scene's.
        ape::Matrix34 transform = anchor->GetWorld();
        transform.xAxis = {-transform.xAxis.x, -transform.xAxis.y, -transform.xAxis.z, 0.0f};
        transform.yAxis = {-transform.yAxis.x, -transform.yAxis.y, -transform.yAxis.z, 0.0f};
        frame->SetTransform(transform);
        frame->Tick(0.0f);
        frame->Draw();
    }
}

// @func 0x00389570 HudType10000::DrawMap
void HudType10000::DrawMap()
{
    const HudObjectDef::MapDef& info = def->map;
    agl::AglDrawList& list = *g_game->frameRing->current;

    // The frame: a quad between the four corner instances in their colours.
    if (frameMaterial) {
        ape::Vec3 corners[4];
        for (int i = 0; i < 4; ++i)
            corners[i] = frameCorners[i] ? WorldPosition(frameCorners[i]) : ape::world::kWorldZero;
        list.SetMaterial(frameMaterial, 0);
        list.SetWorldMatrix(ape::world::kWorldIdentity, 0);
        agl::AglDrawPrimitive primitive;
        list.AllocPrimitive(&primitive, 5, 6, 0);   // NOTE: primitive type 5 read as a triangle list
        agl::AglDrawVertex* v = primitive.vertices;
        SetVertex(v[0], corners[0], info.corners[0].color, 0.0f, 0.0f);
        SetVertex(v[1], corners[2], info.corners[2].color, 0.0f, 1.0f);
        SetVertex(v[2], corners[1], info.corners[1].color, 1.0f, 0.0f);
        SetVertex(v[3], corners[3], info.corners[3].color, 1.0f, 1.0f);
        SetVertex(v[4], corners[1], info.corners[1].color, 1.0f, 0.0f);
        SetVertex(v[5], corners[2], info.corners[2].color, 0.0f, 1.0f);
        list.EndPrimitive();
    }

    // The visible part of the floor's map on the map plane.
    if (!(mapFlags & kM_MapAvailable))
        return;
    agl::AglMaterial* material = floorMaterials[floor];
    const Floor& f = floors[floor];
    if (!material || !mapCorners[0] || !mapCorners[1] || !mapCorners[2] || !mapCorners[3] || !f.origin || !f.corner)
        return;
    const uint32_t state = PageState();
    if (state == kMap_Hidden || state == kMap_Outro || state == kMap_Intro)
        return;
    const ape::Vec3 topLeft = WorldPosition(mapCorners[0]);
    const ape::Vec3 topRight = WorldPosition(mapCorners[1]);
    const ape::Vec3 bottomLeft = WorldPosition(mapCorners[2]);
    const ape::Vec3 bottomRight = WorldPosition(mapCorners[3]);
    list.SetMaterial(material, 0);
    list.SetWorldMatrix(ape::world::kWorldIdentity, 0);
    agl::AglDrawPrimitive primitive;
    list.AllocPrimitive(&primitive, 5, 6, 0);
    agl::AglDrawVertex* v = primitive.vertices;
    const uint8_t* color = info.color_F0;
    SetVertex(v[0], topLeft, color, viewLeft, viewTop);
    SetVertex(v[1], bottomLeft, color, viewLeft, viewBottom);
    SetVertex(v[2], topRight, color, viewRight, viewTop);
    SetVertex(v[3], bottomRight, color, viewRight, viewBottom);
    SetVertex(v[4], topRight, color, viewRight, viewTop);
    SetVertex(v[5], bottomLeft, color, viewLeft, viewBottom);
    list.EndPrimitive();
}

// @func 0x00389334 HudType10000::UpdateBlipsCallback
void HudType10000::UpdateBlipsCallback(void* unused, void* context)
{
    (void)unused;
    if (context)
        static_cast<HudType10000*>(context)->UpdateBlips();
}

// @func 0x00389544 HudType10000::DrawRecordsCallback
void HudType10000::DrawRecordsCallback(void* unused, void* context)
{
    (void)unused;
    if (context)
        static_cast<HudType10000*>(context)->DrawRecords();
}

// @func 0x00389C04 HudType10000::DrawMapCallback
void HudType10000::DrawMapCallback(void* unused, void* context)
{
    (void)unused;
    if (context)
        static_cast<HudType10000*>(context)->DrawMap();
}

} // namespace hud
} // namespace sly
