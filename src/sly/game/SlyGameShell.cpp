// openTIT - Game shell helpers of the game world: options applied to the
// display, the cutscene queue, GUI helpers used by the menus, player blocks.
#include "ape/level/ApeGuiMovie.h"
#include "ape/core/ApeString.h"
#include "sly/game/SlyGame.h"
#include "sly/game/SlyGameStateData.h"
#include "sly/game/SlyGameRender.h"

#include "agl/AglDisplay.h"
#include <algorithm>
#include "agl/AglTypes.h"
#include "agl/AglTexture.h"
#include "agl/AglResources.h"
#include "agl/AglRenderTarget.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/input/ApeInputDevice.h"
#include "ape/level/ApeGui.h"
#include "ape/sys/ApeFrameClock.h"
#include "sly/game/hud/HudMeter.h"
#include "sly/tuning/GameTuning.h"
#include "sly/entity/Entity.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/AudioSystem.h"
#include "sly/entity/Character.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/CharacterHooks.h"
#include "ape/world/ApeObj.h"
#include "sly/game/LevelParams.h"
#include "sly/gameplay/ReturnTreasure.h"
#include "ape/xml/ApeXml.h"

#include <cmath>
#include <cstring>

namespace sly {

// @func 0x00470560 BlurAnimation::Start
void BlurAnimation::Start(float fromAmount, float toAmount, float time, uint32_t passes, bool disableAtEnd)
{
    from = fromAmount;
    to = toAmount;
    duration = time;
    quality = passes;
    elapsed = 0.0f;
    disableWhenDone = disableAtEnd;
    active = true;
}

// @func 0x00470590 SlyGame::SetLetterbox
void SlyGame::SetLetterbox(bool on)
{
    if (ape::ApeGuiObject* letterbox = ape::FindGuiObject("InGame.Cutscene.Letterbox", nullptr))
        letterbox->SetVisible(on);
}

// Shows or hides the language choice of a menu screen ("Data.Language" at
// the root and "Menu.Language" under `screen`).
// @func 0x004704A8 ShowLanguageMenu
void ShowLanguageMenu(ape::ApeGuiObject* screen, bool visible)
{
    // NOTE: the console passes the scope of the first lookup in a register
    // it does not set up; the root is assumed.
    if (ape::ApeGuiObject* data = ape::FindGuiObject("Data.Language", nullptr))
        data->SetVisible(visible);
    if (ape::ApeGuiObject* menu = ape::FindGuiObject("Menu.Language", screen))
        menu->SetVisible(visible);
}

// First object (depth first, siblings in order) of a GUI tree that can take
// the pad focus and is visible.
// @func 0x0046E7B0 FindFocusableGuiObject
ape::ApeGuiObject* FindFocusableGuiObject(ape::ApeGuiObject* object)
{
    for (; object; object = object->nextSibling) {
        if (object->GetFlag30() && object->IsVisible())
            return object;
        for (ape::ApeGuiObject* child = object->firstChild; child; child = child->nextSibling) {
            if (ape::ApeGuiObject* found = FindFocusableGuiObject(child))
                return found;
        }
    }
    return nullptr;
}

// @func 0x0046C8D0 SlyGame::ApplyBrightness
void SlyGame::ApplyBrightness() const
{
    // Brightness 0..1 maps to a gamma of 1.2..0.8.
    float gamma = (1.0f - settings.brightness) * 0.40000004f + 0.8f;
    if (1.2f - gamma < 0.0f)
        gamma = 1.2f;
    if (gamma - 0.8f < 0.0f)
        gamma = 0.8f;
    agl::SetDisplayGamma(gamma);
}

// @func 0x0046C830 SlyGame::ApplyStereoOptions
void SlyGame::ApplyStereoOptions() const
{
    if (!agl::GetDisplaySettings().stereoAvailable)
        return;
    agl::SetStereoConvergence(settings.screenScale * 0.09f + 0.01f);
    agl::SetStereoEnabled((settings.flags & (1u << 26)) != 0);
}

// The HUD uses its corrected layouts on a 4:3 output other than 720 lines.
// NOTE: name from the "...480Correct" HUD tuning it selects.
// @func 0x0046C7B0 IsSdHudLayout
bool IsSdHudLayout()
{
    const agl::AglDisplaySettings& display = agl::GetDisplaySettings();
    return display.height != 720 && !display.widescreen;
}

// @func 0x0046C750 SlyGame::IsSequenceQueued
bool SlyGame::IsSequenceQueued(uint32_t sequence) const
{
    for (const QueuedCutscene* entry : cutsceneQueue) {
        if (entry->sequence == sequence)
            return true;
    }
    return false;
}

// @func 0x00465C50 GamePlayer::ReleaseCharacter
void GamePlayer::ReleaseCharacter()
{
    if (character) {
        character->Release(false);
        character = nullptr;
    }
}

// @func 0x0045B160 AppPlayer::GetAnalog
float AppPlayer::GetAnalog(uint32_t index) const
{
    if (!pad || !(analogMask & (1u << (index & 31))))
        return 0.0f;
    return index < uint32_t(ape::input::kAnalog_Count) ? pad->GetAnalog(int(index)) : 0.0f;
}

// @func 0x0045B820 AppPlayer::IsPadConnected
bool AppPlayer::IsPadConnected() const
{
    return pad && pad->IsConnected();
}

// @func 0x004843A4 SlyGame::FrameTime
float SlyGame::FrameTime() const
{
    float dt = timeSource ? timeSource->deltaTime : ape::GetFrameClock().deltaTime;
    if (timeRamp.active)
        dt *= timeRamp.value;
    return dt;
}

// @func 0x00484488 SlyGame::SetListenerCameraWeight
void SlyGame::SetListenerCameraWeight(float weight, float time, float curve)
{
    if (std::fabs(time) < 1e-5f) {
        listenerCameraWeight = weight;
        time = 0.0f;
    } else {
        listenerWeightStart = listenerCameraWeight;
        listenerWeightTarget = weight;
        listenerWeightCurve = curve;
        listenerWeightProgress = 0.0f;
    }
    listenerWeightTime = time;
}

// @func 0x0047BBEC SlyGame::ShowPlayerPower
void SlyGame::ShowPlayerPower(uint32_t player) const
{
    const GamePlayer& block = players[player];
    // NOTE: the console passes the player index as well; the HUD keeps a
    // single meter B.
    hud::SetMeterBSecondFill(block.meter / block.meterMax);
}

// @func 0x0047BE90 ContextualMarkerFor
uint32_t ContextualMarkerFor(uint32_t characterHash)
{
    switch (characterHash) {
    case ape::NameHash("Sly"): return g_gameContextualSly.Get();
    case ape::NameHash("Murray"): return g_gameContextualMurray.Get();
    case ape::NameHash("Bentley"): return g_gameContextualBentley.Get();
    case ape::NameHash("Rioichi"): return g_gameContextualRioichi.Get();
    case ape::NameHash("KidCooper"): return g_gameContextualKidCooper.Get();
    case ape::NameHash("CavemanCooper"): return g_gameContextualCavemanCooper.Get();
    case ape::NameHash("SirGalleth"): return g_gameContextualSirGalleth.Get();
    case ape::NameHash("Salim"): return g_gameContextualSalim.Get();
    case ape::NameHash("CarmelitaFox"): return g_gameContextualCarmelita.Get();
    default: return g_gameContextualSly.Get();
    }
}


// @func 0x004829F0 SlyGame::LoadLevelParams
void SlyGame::LoadLevelParams(ape::file::File& file)
{
    constexpr uint32_t kLevelParamsElement = ape::NameHash("LevelParams");
    ape::xml::XmlDocument document;
    if (!document.LoadFromStream(file, nullptr))
        return;
    ape::xml::XmlElement* element = document.FirstChildElement();
    if (!element) {
        document.GetDocumentPath();   // NOTE: the console builds a diagnostic and drops it
        return;
    }
    for (; element; element = element->NextSiblingElement()) {
        if (!element->IsValid() || element->GetNameHash() != kLevelParamsElement)
            continue;
        if ((flags1C >> 6) != 0 || levelParams)
            continue;
        if (LevelParams* params = CreateLevelParams(document, element))
            levelParams = params;
    }
}

// @func 0x00476C30 SlyGame::LevelParamsMode1
bool SlyGame::LevelParamsMode1() const
{
    return levelParams && levelParams->field_1544 == 1;
}

// Runs a script of the default library once on its own: the instance is
// registered (and dropped when finished) and given its first frame.
// @func 0x00491000 RunGlobalScript
void RunGlobalScript(uint32_t scriptHash)
{
    ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0);
    if (!library)
        return;
    ape::ApeAnimScript* script = library->FindScript(scriptHash);
    if (!script)
        return;
    auto* instance = new ape::ApeAnimScriptInstance(script);
    ape::ApeAnimScriptInstance::Register(instance);
    instance->Update(1.0f / 60.0f);
    instance->SetRemoveWhenFinished(true);
}

// @func 0x00489DF8 SlyGame::StartReturnTreasure
void SlyGame::StartReturnTreasure(float limit, entity::Entity* carrier, entity::Entity* treasure,
                                  uint32_t carrierPart, const ape::Vec3& offset, const ape::Vec4& rotation,
                                  const ape::Vec3& scale)
{
    if (returnTreasure)
        returnTreasure->Start(limit, carrier, treasure, carrierPart, offset, rotation, scale);
}

// @func 0x00489E78 SlyGame::ReturnTreasureActive
bool SlyGame::ReturnTreasureActive() const
{
    return returnTreasure && returnTreasure->IsActive();
}

// @func 0x00489EAC SlyGame::CompleteReturnTreasure
void SlyGame::CompleteReturnTreasure()
{
    if (ReturnTreasureActive())
        returnTreasure->Complete();
}

// @func 0x00489EF4 SlyGame::UpdateReturnTreasurePlacement
void SlyGame::UpdateReturnTreasurePlacement()
{
    if (ReturnTreasureActive())
        returnTreasure->UpdatePlacement();
}

// @func 0x00489F3C SlyGame::StopReturnTreasure
void SlyGame::StopReturnTreasure(bool lost)
{
    if (ReturnTreasureActive())
        returnTreasure->Stop(lost);
}

// @func 0x00489F88 SlyGame::PauseReturnTreasure
void SlyGame::PauseReturnTreasure(bool on)
{
    if (ReturnTreasureActive())
        returnTreasure->SetPaused(on);
}

// @func 0x00489FD4 SlyGame::RefreshReturnTreasureHud
void SlyGame::RefreshReturnTreasureHud()
{
    if (ReturnTreasureActive())
        returnTreasure->RefreshHud();
}

// @func 0x0048A01C SlyGame::SetReturnTreasureHudActive
void SlyGame::SetReturnTreasureHudActive(bool on)
{
    if (ReturnTreasureActive())
        returnTreasure->SetHudActive(on);
}

// @func 0x00488D68 SlyGame::RestartLevelState
void SlyGame::RestartLevelState()
{
    RequestMainState(3);
    if (uint8_t* data = StateData(0))
        std::memset(data, 0, sizeof(MovieStateData));   // 0x34 bytes on the console
}

// Sub state data of the job-complete screen (sub state 7).
struct JobCompleteData {
    uint8_t field_00[0x44];
    uint32_t field_44;
    uint32_t completion;    // +0x48 what CompleteRunningJob returned
};
static_assert(sizeof(JobCompleteData) <= 0x80, "fits the state data block");

// @func 0x0048EC44 SlyGame::OnJobFinished
bool SlyGame::OnJobFinished()
{
    SetLetterbox(false);
    game::JobManager* jobs = game::GetJobManager();
    finishedJobName = (jobs && jobs->instance) ? jobs->instance->nameHash : 0;
    const uint32_t completion = jobs ? jobs->CompleteRunningJob() : 0;
    progress.AddPendingCount(pendingCounts[players[0].index & 7]);

    if (jobs && !game::ProgressFlag149() && !game::IsInJob() && jobs->currentJob &&
        jobs->currentJob->ProgressState() == 2) {
        jobs->RestartEpisodeById(jobs->currentJob->field_2D4);
    } else if (completion == 0) {
        RequestSubState(2);
    } else {
        RequestSubState(7);
        if (auto* data = reinterpret_cast<JobCompleteData*>(StateData(1))) {
            data->field_44 = 0;
            data->completion = completion;
        }
    }
    return false;
}

// @func 0x00482D14 SlyGame::RecordEvent
void SlyGame::RecordEvent(uint32_t player, const GameEvent& event)
{
    if (event.type == kEvent_01 && timeSource) {
        entity::Entity* tracked = timeSource->trackedEntity;
        if (tracked && (tracked->flags & (1u << 18)) && tracked->nameHash == event.objectId) {
            timeSource->field_158 = 0;
            timeSource->trackedEntity = nullptr;
            timeSource->tracking = false;
        }
    }

    const bool playing = transition != 2 && GetState(0) == 1 && (GetState(1) == 2 || GetState(1) == 3);
    if (playing && cutsceneQueue.Count() == 0) {
        if (player < localPlayerCount)
            players[player].eventLog.Push(event);
        if (game::JobManager* jobs = game::GetJobManager())
            jobs->OnGameEvent(int(player), event);
        return;
    }
    if (cutsceneQueue.Count() != 0 && (flags2D & 0x04))
        players[0].deferredEvents.Push(event);
}

// @func 0x0048A57C SlyGame::QuitToFrontEnd
void SlyGame::QuitToFrontEnd()
{
    if (game::JobManager* jobs = game::GetJobManager())
        jobs->EndJob(false);
    if (ape::ApeGuiObject* letterbox = ape::FindGuiObject("InGame.Cutscene.Letterbox", nullptr))
        letterbox->SetVisible(false);
    RequestMainState(0);
    RequestSubState(7);
}

// @func 0x0048A4E0 SlyGame::OnCinematicSkipped
void SlyGame::OnCinematicSkipped()
{
    audio::SoundName* music = audio::CreateSoundName(g_audioPostCinematicSkipMusic.Get(), 0);
    if (audio::SoundNameHasDef(music))
        audio::SetPendingMusic(music, false, false);
    else
        audio::StopMusic(true);
    audio::SoundNameRelease(music);
    stateFlags = uint8_t((stateFlags & ~0x20) | 0x60);
}

// @func 0x0047BC68 SlyGame::OnPlayerDown
void SlyGame::OnPlayerDown(uint32_t player)
{
    // NOTE: the console passes the player index to the HUD; it keeps a single
    // meter B.
    hud::SnapMeterB();
    if (ReturnTreasureActive())
        returnTreasure->OnEntityRemoved(players[player].character);
}

// @func 0x0048C7DC SlyGame::AnswerYes
void SlyGame::AnswerYes()
{
    if (uint8_t* data = StateData(1))
        data[0] = 1;
    stateFlags |= 0x01;
}

// @func 0x0048C804 SlyGame::AnswerNo
void SlyGame::AnswerNo()
{
    if (uint8_t* data = StateData(1))
        data[0] = 1;
    stateFlags &= ~0x01;
}

// @func 0x00488004 SlyGame::SetPlayerPhysicsTarget
void SlyGame::SetPlayerPhysicsTarget(uint32_t player, const ape::Vec3& point)
{
    entity::Entity* character = players[player].character;
    if (character && character->HasTypeBit(3))
        static_cast<entity::Character*>(character)->SetPhysicsTarget(point);
}

namespace {

void PlaceCharacter(entity::Entity* character, const ape::Matrix34& transform)
{
    if (!character)
        return;
    character->SetTransform(transform);
    character->SetLocalTransform(transform);
    if (character->object)
        character->object->UpdateWorld(false, false);
    character->ResetState();
    if (character->HasTypeBit(3)) {
        entity::CharacterSettleAfterMove(character, 0.5f, -1, -1);
        entity::CharacterStoreRestorePoint(character);
    }
}

} // namespace

// @func 0x00488178 SlyGame::PlacePlayer
void SlyGame::PlacePlayer(GamePlayer& player, const ape::Matrix34& transform)
{
    PlaceCharacter(player.character, transform);
}

// @func 0x00488298 SlyGame::PlacePlayer(index)
void SlyGame::PlacePlayer(uint32_t player, const ape::Matrix34& transform)
{
    PlaceCharacter(players[player].character, transform);
}

// @func 0x0048C6EC SetDarkScreen
void SetDarkScreen(float distance, float ramp, float minValue, bool enabled)
{
    g_gameDarkScreenEnabled.SetBool(enabled);
    g_gameDarkScreenDistance.SetFloat(distance);
    g_gameDarkScreenRamp.SetFloat(ramp);
    g_gameDarkScreenMinValue.SetFloat(minValue);
}

// @func 0x00467C4C TrophyCommId
const char* TrophyCommId()
{
    return "NPWR03581";
}

// NpCommunicationPassphrase (0x0048A680) is not needed on the PC, see docs/not_needed_on_pc.tsv.
// The 128-byte network passphrase that goes with the communication id
// (the save module opens its online score context with both).
// NOTE: the console's passphrase is not reproduced: the PC build has no
// network service to present it to, so the block stays zero.
const uint8_t* NpCommunicationPassphrase()
{
    static const uint8_t s_passphrase[128] = {};
    return s_passphrase;
}

// @func 0x00488ADC PlayerPlayingScript
bool PlayerPlayingScript()
{
    entity::Entity* character = g_game ? g_game->PlayerCharacter(0) : nullptr;
    if (!character)
        return false;
    for (entity::EntityComponent* c = character->GetComponent(entity::kComp_17); c;
         c = character->GetComponent(entity::kComp_17, c)) {
        if (entity::FxCurrentMode(c) == 7)
            return true;
    }
    return false;
}

} // namespace sly

#include "ape/level/ApeLevelDef.h"
#include "ape/input/ApeInputDevice.h"
#include "sly/entity/Awards.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/HavokMemory.h"
#include "sly/game/Upgrades.h"
#include "sly/game/Wind.h"
#include "sly/game/goals/JobManager.h"
#include "sly/save/GameSettings.h"
#include "sly/trophy/TrophyManager.h"
#include "sly/tuning/GameTuning.h"
#include "sly/SlyApp.h"
#include "middleware/bink/Bink.h"
#include "middleware/bink/BinkSoundOutput.h"
#include "sly/objects/TypewriterLabel.h"
#include "ape/level/ApeGuiCreate.h"
#include "ape/core/ApeString.h"
#include "ape/file/Fios.h"
#include "platform/Platform.h"
#include "sly/game/ContentOverlay.h"

#include <cstdio>
#include <memory>

namespace sly {

namespace {
// The game's trophy set.
constexpr const char* kTrophyCommId = "NPWR03581";
// Output channels of the audio device when the game started (0x00F66844).
int g_startOutputChannels = 2;

// GUI element and GUI type of the game's own GUI class (the typewriter label).
constexpr uint32_t kGuiElement_TypewriterLabel = ape::NameHash("BinocucomLabel");
constexpr int32_t kGuiType_TypewriterLabel = 100;

// @func 0x0048CCC8 CreateGameGuiElement
// GUI elements the engine does not know.
ape::ApeGuiObject* CreateGameGuiElement(ape::xml::XmlDocument* doc, ape::xml::XmlElement* element,
                                        const ape::GuiObjectDesc& base, ape::ApeGuiObject* source)
{
    const uint32_t tag = element->IsValid() ? element->GetNameHash() : 0;
    if (tag != kGuiElement_TypewriterLabel)
        return nullptr;
    return objects::CreateTypewriterLabel(doc, element, base, source);
}

// @func 0x0048CD50 CloneGameGuiObject
// "clone" elements whose source is an object of a game GUI class.
ape::ApeGuiObject* CloneGameGuiObject(ape::xml::XmlDocument* doc, ape::xml::XmlElement* element,
                                      const ape::GuiObjectDesc& base, ape::ApeGuiObject* source)
{
    if (source->GetType() != kGuiType_TypewriterLabel)
        return nullptr;
    return objects::CreateTypewriterLabel(doc, element, base, source);
}
} // namespace

// The game's content directory (0x010BB809) and the check's state.
char g_contentDir[64] = {};            // 0x010BB809
bool g_contentDirMounted = false;      // 0x010BB848 NOTE: cleared, never set here
bool g_preorderChecked = false;        // 0x010BB84A

// The game is going away: the content directory and the pre-order state
// are forgotten (part of SlyGame::~SlyGame).
void ClearGameContentDir()
{
    std::memset(g_contentDir, 0, sizeof g_contentDir);
    g_preorderUnlocked = false;
    g_preorderChecked = false;
}

// @func 0x00467C58 FindGameContentDir
// The installed game data's user directory (the console asks the system
// for the data of title "BCES01284"); false when there is none.
bool FindGameContentDir(char* out, size_t size)
{
    if (!out || size == 0)
        return false;
    out[0] = '\0';
    const char* dir = "/dev_hdd0/game/BCES01284/USRDIR";
    if (!plat::FileExists(dir))
        return false;
    std::snprintf(out, size, "%s", dir);
    return true;
}

// @func 0x00467E68 CheckPreorderUnlock
// The pre-order bonus is unlocked by a key file in the game's content
// directory that contains the studio's thank-you line.
void CheckPreorderUnlock()
{
    if (g_preorderChecked)
        return;
    g_preorderChecked = true;
    char dir[128] = {};
    if (!FindGameContentDir(dir, sizeof(dir)))
        return;
    std::snprintf(g_contentDir, sizeof(g_contentDir), "%s", dir);
    g_contentDirMounted = false;
    // The content directory is overlaid at "/" while the key is read.
    ContentOverlay overlay;
    overlay.Mount(dir);
    ape::fios::Scheduler* scheduler = ape::fios::Scheduler::GetDefault();
    ape::fios::OpAttributes attr;
    ape::fios::FileHandle* handle = nullptr;
    ape::fios::Op* open = scheduler->OpenFile(&attr, "/Preorder/UnlockKey.txt.edat", ape::fios::kOpen_Read, &handle);
    scheduler->WaitOp(open);
    scheduler->DeleteOp(open);
    if (!handle) {
        overlay.Unmount();
        return;
    }
    char key[129] = {};
    ape::fios::Op* read = scheduler->ReadFile(&attr, handle, key, 0, 128);
    scheduler->WaitOp(read);
    const uint64_t got = read->FulfilledSize();
    scheduler->DeleteOp(read);
    ape::fios::Op* close = scheduler->CloseFile(&attr, handle);
    scheduler->WaitOp(close);
    scheduler->DeleteOp(close);
    overlay.Unmount();
    if (got == 0)
        return;
    g_preorderUnlocked = std::strstr(key, "Sanzaru thanks you: you rock!") != nullptr;
    plat::Log(plat::LogLevel::Info, "Preorder loot unlock key detected & validated: %s\n",
              g_preorderUnlocked ? "YES" : "no");
}

// The gadget view images (0x010BD5E8, four records set up once).
agl::AglTextureImage g_gadgetImages[4];

// A render target for a gadget view texture: square, dark grey clear, the
// gadget scene draw and its own stereo settings.
agl::AglRenderTarget* CreateGadgetTarget(agl::AglTexture* texture, const char* name)
{
    agl::AglRenderTarget* target = agl::AglRenderTarget::CreateForTexture(texture);
    if (!target)
        return nullptr;
    target->SetAspect(1.0f);
    if (target->surface) {
        static const uint8_t kClear[4] = {0x40, 0x40, 0x40, 0xFF};   // 0x01164CC0
        std::memcpy(target->surface->clearColor, kClear, sizeof(kClear));
    }
    std::snprintf(target->name, sizeof(target->name), "%s", name);
    target->drawScene = &DrawGadgetScene;
    // NOTE: the separation comes from the global 0x010B9818 on the console;
    // the default is kept here.
    target->stereoParams[1] = 0.0f;
    target->customStereo = true;
    return target;
}

// @func 0x00467050 SlyGame::CreateGadgetViews
// One 512x512 colour/depth pair backs four view textures (512, the two 256
// halves of the binocucom, 128); "Binoc_Left"/"Binoc_Right" draw into the
// halves and "WindowSilhouette" into the full size one.
void CreateGadgetViews(SlyGame& game)
{
    agl::AglSurface* depth = agl::SurfaceCreateDepth(512, 512, 7, 0);
    agl::AglSurface* color = agl::SurfaceCreate(512, 512, 3, 0, agl::gpu::MemoryLocation::Local);
    uint16_t width = 512;
    uint16_t height = 512;
    for (int i = 0; i < 4; ++i) {
        agl::AglSurface* depthView = agl::SurfaceCreateView(depth, width, height, 0);
        agl::AglSurface* colorView = agl::SurfaceCreateView(color, width, height, 0);
        agl::TextureFromSurface(&g_gadgetImages[i], colorView);
        game.gadgetTextures[i] = agl::TextureCreateFromImage(g_gadgetImages[i], depthView);
        if (width == 256 && height == 256) {
            game.gadgetViews[0] = CreateGadgetTarget(game.gadgetTextures[i], "Binoc_Left");
            // The right half: the rows below the left one.
            ++i;
            agl::AglSurface* lower = agl::SurfaceCreateView(color, width, height, height);
            agl::TextureFromSurface(&g_gadgetImages[i], lower);
            game.gadgetTextures[i] = agl::TextureCreateFromImage(g_gadgetImages[i], depthView);
            game.gadgetViews[1] = CreateGadgetTarget(game.gadgetTextures[i], "Binoc_Right");
        }
        width = std::max<uint16_t>(1, width / 2);
        height = std::max<uint16_t>(1, height / 2);
    }
    game.silhouetteView = CreateGadgetTarget(game.gadgetTextures[0], "WindowSilhouette");
    if (game.silhouetteView)
        game.silhouetteView->field_100 = 0;
}

// @func 0x004682C8 SlyGame::Begin
void SlyGame::Begin()
{
    CheckPreorderUnlock();
    // NOTE: the console hands the trophy set its signature (0x00AE6B4C) and
    // the save space query (0x0049AF80) as the callback; the PC build has no
    // trophy service.
    new TrophyManager(kTrophyCommId, nullptr, nullptr, 0x80, false);
    HavokMemory::Init();
    settings.Reset();
    for (uint32_t i = 0; i < kLocalPlayerCount; ++i) {
        const ape::input::ApePadDevice* pad = GetAppRuntime().players[i].pad;
        if (pad && (pad->GetFlags() & ape::input::kDeviceFlag_Connected))
            audio::SetPadAudioOutput(1u << i, true);
    }
    // The game's GUI pad filter is installed by LoadGui as well (the console
    // sets it here first).
    ape::SetGuiObjectFactories(CreateGameGuiElement, CloneGameGuiObject);
    LoadGui(-1, false);
    g_fadeObject = ape::FindGuiObject("Common.Fade", nullptr);
    if (g_fadeObject)
        g_fadeObject->SetVisible(false);
    SaveSystemInit();
    LoadUpgrades("Scripts/Upgrades.xml");
    LoadAwards("Scripts/Awards.xml");
    ape::LoadLevelList("Scripts/Sly4Levels.xml");
    // Every level but the development ones has its level data read now.
    const uint32_t levels = ape::GetLevelDefCount();
    for (uint32_t i = 0; i < levels; ++i) {
        ape::ApeLevelDef* level = ape::GetLevelDefByIndex(i);
        if (level && ape::StrNCaseCompare(level->path, "Dev/", 4) != 0)
            level->LoadLevelData();
    }
    audio::StartAudioSystem();
    audio::SetPauseAll(true);
    g_startOutputChannels = audio::OutputChannelCount();
    ape::SetMovieAudioChannels(g_startOutputChannels);
    bink::InstallMovieDecoder();  // port: Bink is the GuiMovie decoder
    bink::InstallMoviePresenter();
    bink::InstallPcSoundOutput();  // port: movie sound queued for the platform mixer
    ResetWindGlobals();
    gameplay::StateMachine::Begin();

    // Where the game starts: an episode, a job or a level named on the
    // command line, else in the tuning.
    const SlyApp& app = g_app;
    const uint32_t level = app.levelNameHash ? app.levelNameHash : ape::HashNameNoCase(g_gameLevelName.Get());
    const uint32_t episode = app.episodeNameHash;
    const uint32_t job = app.jobNameHash ? app.jobNameHash : g_gameJobName.Get();
    const uint32_t goal = app.tagListHash ? app.tagListHash : ape::HashNameListSum(g_gameJobGoalName.Get());
    const bool toHideout = app.optH || g_gameStartJobInHideout.Get();
    const bool toHub = app.optB || g_gameStartJobInHub.Get();
    game::JobManager* jobs = game::GetJobManager();
    if (episode != 0) {
        if (jobs)
            jobs->StartEpisodeById(episode);
    } else if (job != 0) {
        if (jobs)
            jobs->StartJobFromHubByName(job, goal, toHub, toHideout, false, false, false);
    } else if (level != 0) {
        if (g_gameType.Get() >= 0)
            flags1C = uint8_t((flags1C & 0x3F) | (g_gameType.Get() << 6));
        RequestLevel(level, false);
    }
    CreateGadgetViews(*this);
}

} // namespace sly
