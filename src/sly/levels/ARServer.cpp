// openTIT - AR debug server (0x000A85C0-0x000ABAD4).
#include "sly/levels/ARServer.h"
#include "ape/core/ApeString.h"

#include "agl/AglDisplay.h"
#include "agl/AglRenderTarget.h"
#include "ape/level/ApeGui.h"
#include "sly/game/hud/HudManager.h"
#include "sly/levels/ARNetProbe.h"
#include "sly/levels/DeferredRequests.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/AudioVoices.h"
#include "sly/game/SlyGame.h"
#include "sly/game/Upgrades.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/JobManager.h"
#include "sly/tuning/GameTuning.h"
#include "ape/world/ApeObj.h"
#include "platform/Platform.h"

#include <cmath>
#include <cstring>
#include <thread>
#include <vector>

namespace sly {
namespace levels {

namespace {
ARState g_arState;
// Last running job / tracked goal seen by the update (0x00F9CDBC /
// 0x00F9CDC0). NOTE: nothing reads them back.
uint32_t g_arLastJob = 0;
uint32_t g_arLastGoal = 0;
// Items captured with the AR client, one bit per item number.
// NOTE: the console keeps these bits in the profile record (PlayerProgress
// +0xFD0, so they are saved); the port's record does not reach that far.
uint64_t g_arCapturedItems = 0;


// @func 0x000ABAD4 ARDiscoveryThread
void ARDiscoveryThread()
{
    g_arState.discoveredHost = 0;
    g_arState.discoveryDone = false;
    g_arState.discoveredHost = DiscoverARClient();
    g_arState.discoveryDone = true;
}

gameplay::DebugNetServerConfig ARServerConfig()
{
    gameplay::DebugNetServerConfig config;
    config.port = kARServerPort;
    config.maxClients = 1;
    return config;
}
} // namespace

// @func 0x000A88C0 DiscoverARClient
// Looks for the AR client on the local /24 network: every other host first
// gets a throwaway connection attempt on port 333 (wakes the peers / fills
// the ARP cache), then the hosts are probed a hundred at a time: connect to
// all, wait a third of a second, connect again - a host whose second
// connect reports "already connected" answered.
// NOTE: the console returns (and stores) 1 when a client answered, not the
// client's octet, despite the global's use elsewhere.
uint8_t DiscoverARClient()
{
    constexpr int kBatch = 100;
    constexpr uint64_t kWaitUsec = 333 * 1000;
    const gameplay::NetAddress local = gameplay::GetLocalServerAddress();
    uint8_t ip[4] = {local.ip[0], local.ip[1], local.ip[2], 0};
    const uint8_t ownHost = local.ip[3];

    for (int host = 3; host < 0xFF; ++host) {
        if (host == ownHost)
            continue;
        ip[3] = uint8_t(host);
        const intptr_t s = ProbeOpen();
        ProbeConnect(s, ip, kARServerPort);
        ProbeClose(s);
    }

    uint8_t found = 0;
    int next = 0;
    while (next < 0xFF && !found) {
        intptr_t sockets[kBatch];
        for (intptr_t& s : sockets)
            s = ProbeOpen();
        const int first = next;
        for (int i = 0; i < kBatch && next < 0xFF; ++i, ++next) {
            ip[3] = uint8_t(next);
            ProbeConnect(sockets[i], ip, kARServerPort);
        }
        plat::SleepUsec(kWaitUsec);
        for (int i = 0; i < kBatch && first + i < 0xFF; ++i) {
            ip[3] = uint8_t(first + i);
            if (ProbeConnect(sockets[i], ip, kARServerPort) == ProbeState::Connected)
                found = 1;
        }
        for (intptr_t s : sockets)
            ProbeClose(s);
    }
    g_arState.discoveredHost = found;
    return found;
}

ARState& GetARState() { return g_arState; }
uint16_t ARQueuedCount() { return uint16_t(DeferredRequests().size()); }

// @func 0x000A85C0 ARServer::ARServer
// Resets the shared state and creates the full-screen orthographic render
// target the AR view is drawn into.
ARServer::ARServer()
    : DebugNetServer(ARServerConfig())
{
    g_arState.targetId = -1;
    g_arState.field_D8 = 0;
    g_arState.field_E0 = 0;
    g_arState.field_DA = 0;
    g_arState.dirty = false;
    g_arState.field_DC = 0;
    g_arState.captured = false;
    g_arState.sentCount = 0;
    keepAlive = 0;

    agl::AglRenderTarget* target = agl::AglRenderTarget::CreatePrimary(2, false);
    g_arState.renderTarget = target;
    std::strncpy(target->name, "RenderTarget_SlyAR", sizeof(target->name) - 1);
    target->name[sizeof(target->name) - 1] = '\0';
    target->SetProjectionType(agl::kAglProjection_Ortho);
    const agl::AglDisplaySettings& display = agl::GetDisplaySettings();
    const uint16_t viewport[4] = { 0, 0, display.width, display.height };
    target->SetViewport(viewport);
}

// @func 0x000A86D8 ARServer::~ARServer
// @func 0x000A8784 ARServer::~ARServer (deleting)
ARServer::~ARServer()
{
    if (m_listen) {
        m_listen->Close();
        delete m_listen;
    }
    m_listen = nullptr;
    if (g_arState.renderTarget)
        g_arState.renderTarget->Release();
    g_arState.renderTarget = nullptr;
}

namespace {
constexpr const char* kImageSmall = "InGame.ARTarget.ImageSmall";
constexpr const char* kImageBig = "InGame.ARTarget.ImageBig";
constexpr const char* kImageBig95 = "InGame.ARTarget.ImageBig95";
constexpr const char* kPing = "InGame.ARPing";
// NOTE: the name runs on into the following string in the console's data.
constexpr const char* kPingReticle = "InGame.ARPing.BicomReticleAquired";

// Keep-alive refills (updates).
constexpr uint32_t kKeepAlive_Short = 600;
constexpr uint32_t kKeepAlive_Long = 3600;
constexpr uint32_t kKeepAlive_Tap = 90;

// Client commands, as the little-endian value of the 4 bytes received.
constexpr uint32_t kCmd_Hello = 0x00257972u;
constexpr uint32_t kCmd_GetAspect = ape::NameHash("System");
constexpr uint32_t kCmd_Captured = 0x3FBF2BBDu;
constexpr uint32_t kCmd_QueueSeen = 0xFF572B44u;
constexpr uint32_t kCmd_ResendDone = 0xB746BB65u;
constexpr uint32_t kCmd_GetProgress = ape::NameHash("Treasure");
constexpr uint32_t kCmd_HideImages = ape::NameHash("snap");
constexpr uint32_t kCmd_CaptureItem = ape::NameHash("Art Capture");
constexpr uint32_t kCmd_ShowSmall = ape::NameHash("Track");
constexpr uint32_t kCmd_GetCamera = ape::NameHash("Camera");
constexpr uint32_t kCmd_ToggleImage = ape::NameHash("SYNC");
constexpr uint32_t kCmd_Tap = 0x00014383u;
constexpr uint32_t kCmd_Ping = 0x00000001u;
// Commands compared with the big-endian value instead.
constexpr uint32_t kCmdBE_TargetQuery = 0xD7DD8C27u;
constexpr uint32_t kCmdBE_ZoomImage = 0x7951DBC1u;

// Fixed 4-byte replies (0x00AC5A7C..0x00AC5A90), sent as big-endian words.
constexpr uint32_t kReply_Camera = 0xC18B2087u;
constexpr uint32_t kReply_Hello = 0xF88F2500u;
constexpr uint32_t kReply_Zoom = 0x7951DBC1u;
constexpr uint32_t kReply_NoTarget = 0x6D4F78F5u;
constexpr uint32_t kReply_StatusHeader = 0x4F774CA1u;
constexpr uint32_t kReply_Resend = 0x2F25A404u;
constexpr uint32_t kReply_QueueHeader = 0xD084B36Bu;

// Level ids, running jobs and tracked goals with nothing to capture
// (0x00AC5A94, 0x00AC5B80, 0x00AC5B8C). NOTE: names unknown.
constexpr uint32_t kNoTargetLevels[] = {
    ape::NameHash("FrontEnd"), 0xFE492072u, 0xC9A34D20u, ape::NameHash("England Hideout"), ape::NameHash("Arabia Hideout"), ape::NameHash("Paris Hideout"), 0xF69E5536u, 0x3B677F57u,
    0x3B677F58u, 0x3B677F59u, 0x3B677F5Au, ape::NameHash("System Cracker05"), 0x3B677F5Cu, ape::NameHash("System Cracker07"), ape::NameHash("System Cracker08"), 0x3B677F5Fu,
    0x3B677F75u, ape::NameHash("System Cracker08b"), ape::NameHash("System Cracker08c"), ape::NameHash("System Cracker08d"), ape::NameHash("System Cracker09Multi"), 0xE3607734u, 0xE3607735u, 0xE3607736u,
    0xE3607737u, 0xE3607738u, 0xE3607739u, 0xE360773Au, ape::NameHash("Alter Ego01"), ape::NameHash("Alter Ego02"), ape::NameHash("Alter Ego03"), ape::NameHash("Alter Ego04"),
    ape::NameHash("Alter Ego05"), ape::NameHash("Alter Ego06"), ape::NameHash("Alter Ego07"), ape::NameHash("Alter Ego08"), 0x264C560Cu, ape::NameHash("Alter Ego06B"), ape::NameHash("Alter Ego06bMulti"), ape::NameHash("Alter Ego06C"),
    ape::NameHash("Alter Ego06cMulti"), ape::NameHash("Alter Ego06d"), ape::NameHash("Alter Ego06dMulti"), ape::NameHash("Alter Ego06Multi"), 0xA33E6B6Fu, ape::NameHash("Alter Ego06xMulti"), ape::NameHash("Alter Ego07B"), ape::NameHash("Alter Ego07bMulti"),
    ape::NameHash("Alter Ego07C"), ape::NameHash("Alter Ego07cMulti"), ape::NameHash("Alter Ego07D"), ape::NameHash("Alter Ego07dMulti"), ape::NameHash("Alter Ego07x"), 0x40C17A4Bu, ape::NameHash("Alter Ego07Multi"), ape::NameHash("Japan Rooftops"),
    0xDE07516Fu, ape::NameHash("England Bakery"), 0x85EA7462u,
};
constexpr uint32_t kNoTargetJobs[] = {ape::NameHash("England_OperationMousetrap"), ape::NameHash("IceAge_GettingStronger"), ape::NameHash("Arabia_UpInSmoke")};
constexpr uint32_t kNoTargetGoals[] = {
    ape::NameHash("Cross the Bridge"), 0x1772A922u, ape::NameHash("Unplug the Moat Monster"), 0xE8478FF0u, 0xE847900Fu, ape::NameHash("Shoot the targets"), ape::NameHash("Defeat Grizz Round 1"), ape::NameHash("Defeat Grizz Phase 2"),
    ape::NameHash("Defeat Grizz Phase 3"), 0xC3CE1328u, 0xD9AED35Au, 0xA9300924u, 0xD16FD6C0u, ape::NameHash("Defeat Toothpick Tutorial"), ape::NameHash("Defeat Toothpick Round 1"), ape::NameHash("Defeat Toothpick Round 2"),
    ape::NameHash("Defeat Toothpick Round 3"), ape::NameHash("Clear the path for the Stagecoach"), ape::NameHash("Protect the stagecoach from the Jackalopes"), ape::NameHash("Get to the Furnaces"), ape::NameHash("Protect the Stagecoach and knock down the bridge"), ape::NameHash("Get to the Train Graveyard"), 0x4FBC7142u, ape::NameHash("Protect the Stagecoach in the Train Graveyard"),
    ape::NameHash("Catch up to the Stagecoach again"), 0x4119F054u, ape::NameHash("Get to the end"), ape::NameHash("Blind Date End"), 0x61EE7D6Eu, 0x9A087C42u, 0x85800157u, 0x9A087C43u,
    ape::NameHash("Decibel Glass Fight2"), 0x9A087C44u, ape::NameHash("Decibel Music Fight2"), ape::NameHash("Final Fight Decibel"), 0x87B5EDBEu, 0x4D32D15Au, ape::NameHash("Rio Cane Recover IGC"), ape::NameHash("Big Brawl 1"),
    ape::NameHash("Big Brawl 2"), ape::NameHash("Big Brawl 3"), 0xAC160A57u, ape::NameHash("Boss Fight Round 1"), ape::NameHash("Boss Fight Round 2"), ape::NameHash("Boss Fight Round 3"), ape::NameHash("Boss Fight Fencing 3"),
};

template <size_t N>
bool Contains(const uint32_t (&table)[N], uint32_t value)
{
    for (uint32_t entry : table)
        if (entry == value)
            return true;
    return false;
}

// The client is little-endian: numbers go out byte-swapped from the
// console's order. The fixed reply words go out as they are (big-endian).
void PutLE16(uint8_t* out, uint16_t v)
{
    out[0] = uint8_t(v);
    out[1] = uint8_t(v >> 8);
}
void PutLE32(uint8_t* out, uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        out[i] = uint8_t(v >> (8 * i));
}
void PutBE32(uint8_t* out, uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        out[i] = uint8_t(v >> (24 - 8 * i));
}
void PutLEFloat(uint8_t* out, float f)
{
    uint32_t bits;
    std::memcpy(&bits, &f, 4);
    PutLE32(out, bits);
}
float GetLEFloat(const uint8_t* in)
{
    const uint32_t bits = uint32_t(in[0]) | uint32_t(in[1]) << 8 | uint32_t(in[2]) << 16 | uint32_t(in[3]) << 24;
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

ape::ApeGuiObject* Gui(const char* name) { return ape::FindGuiObject(name, nullptr); }

void HideIfVisible(const char* name)
{
    if (ape::ApeGuiObject* object = Gui(name); object && object->IsVisible())
        object->SetVisible(false);
}
void SetGuiVisible(const char* name, bool visible)
{
    if (ape::ApeGuiObject* object = Gui(name))
        object->SetVisible(visible);
}
void HideTargetImages()
{
    HideIfVisible(kImageSmall);
    HideIfVisible(kImageBig);
    HideIfVisible(kImageBig95);
}
bool AnyTargetImageVisible()
{
    for (const char* name : {kImageSmall, kImageBig, kImageBig95})
        if (ape::ApeGuiObject* object = Gui(name); object && object->IsVisible())
            return true;
    return false;
}

// Scale and place "InGame.ARTarget" for the SD output modes (480 / 576
// lines; 4:3 or 16:9). Other modes keep the GUI file's layout.
void LayOutTargetFrame()
{
    const agl::AglDisplaySettings& display = agl::GetDisplaySettings();
    const bool wide = display.aspect == 16.0f / 9.0f;
    float scaleX, scaleY, x, y;
    if (display.height == 480) {
        if (wide) { scaleX = 0.58f; scaleY = 0.65f; x = -23.0f; y = 5.0f; }
        else { scaleX = scaleY = 0.6f; x = -28.0f; y = 40.0f; }
    } else if (display.height == 576) {
        if (wide) { scaleX = 0.58f; scaleY = 0.75f; x = -22.0f; y = 10.0f; }
        else { scaleX = scaleY = 0.6f; x = -28.0f; y = 60.0f; }
    } else {
        return;
    }
    ape::ApeGuiObject* frame = Gui("InGame.ARTarget");
    if (!frame)
        return;
    frame->SetScale({scaleX, scaleY, 1.0f, 0.0f});
    frame->SetPosition({46.0f + x, -10.0f + y, 0.0f, 0.0f});
}

// Collectible state of the running episode the client shows: masks and
// treasures per episode slot, then the clue bottles of the current one.
struct ProgressSnapshot {
    uint16_t masks[game::PlayerProgress::kEpisodeSlots] = {};
    uint16_t treasures[game::PlayerProgress::kEpisodeSlots] = {};
    uint32_t bottles = 0;
    bool haveBottles = false;
};
ProgressSnapshot TakeSnapshot(const game::PlayerProgress& progress, const game::Job* episode)
{
    ProgressSnapshot snap;
    std::memcpy(snap.masks, progress.maskBits, sizeof(snap.masks));
    std::memcpy(snap.treasures, progress.jobBits, sizeof(snap.treasures));
    if (episode) {
        snap.bottles = progress.bottleBits[episode->bottleSlot];
        snap.haveBottles = true;
    }
    return snap;
}
} // namespace

// @func 0x000A9768 ARServer::Update
void ARServer::Update(float dt)
{
    game::JobManager* jobs = game::GetJobManager();
    const game::Job* episode = jobs ? jobs->CurrentEpisode() : nullptr;
    const game::Episode* runningJob = jobs ? jobs->instance : nullptr;
    const goals::Goal* trackedGoal = jobs ? jobs->trackedGoal : nullptr;
    game::PlayerProgress& progress = game::ProfileProgress(g_game->players[0].index);
    // A cutscene or a held picture pauses the AR view.
    const bool paused = dt > 0.0f && (g_game->cutsceneQueue.Count() != 0 || g_game->HoldsFrame());

    LayOutTargetFrame();

    // -- the target: the level, unless it or the running job or tracked goal
    // has nothing to capture.
    int32_t target;
    if (g_game->pendingLevel != 0) {
        target = int32_t(g_game->pendingLevel);
    } else {
        // NOTE: field names from other uses; the console reads +0x128114.
        target = int32_t(g_game->pendingLevelHash);
        if (g_game->minigame || uint32_t(target) == kNoTargetLevels[0])
            target = -1;
    }
    if (Contains(kNoTargetLevels, uint32_t(target)))
        target = -1;
    if (runningJob && Contains(kNoTargetJobs, runningJob->nameHash))
        target = -1;
    if (trackedGoal && Contains(kNoTargetGoals, trackedGoal->nameHash))
        target = -1;
    if (target != 0 && target != g_arState.targetId) {
        g_arState.targetId = target;
        g_arState.sentCount = 0;
        g_arState.captured = false;
        g_arState.dirty = true;
    }
    if (runningJob)
        g_arLastJob = runningJob->nameHash;
    if (trackedGoal)
        g_arLastGoal = trackedGoal->nameHash;

    // Collectibles of the episode changed: tell the client.
    if (episode && g_arState.targetId != -1) {
        if (g_arState.field_E0 != episode->maskSlot) {
            g_arState.dirty = true;
            g_arState.field_E0 = episode->maskSlot;
        }
        const uint16_t masks = progress.maskBits[episode->maskSlot];
        if (uint16_t(g_arState.field_D8) != masks) {
            g_arState.dirty = true;
            g_arState.field_D8 = int16_t(masks);
        }
        const uint16_t treasures = progress.jobBits[episode->bitGroup];
        if (uint16_t(g_arState.field_DA) != treasures) {
            g_arState.dirty = true;
            g_arState.field_DA = int16_t(treasures);
        }
        const uint32_t bottles = progress.bottleBits[episode->bottleSlot];
        if (uint32_t(g_arState.field_DC) != bottles) {
            g_arState.dirty = true;
            g_arState.field_DC = int32_t(bottles);
        }
    }

    if (paused)
        HideTargetImages();

    if (dt != 0.0f) {
        // The 95% image shrinks back to the small one over six seconds.
        ape::ApeGuiObject* big95 = Gui(kImageBig95);
        if (big95 && big95->IsVisible()) {
            ape::Vec3 scale = big95->GetScale();
            scale.x -= dt / 6.0f;
            scale.y -= dt / 6.0f;
            if (scale.x <= 0.75f) {
                big95->SetVisible(false);
                SetGuiVisible(kImageSmall, true);
            } else {
                big95->SetScale(scale);
                const float size[2] = {512.0f * scale.x, 512.0f * scale.y};
                big95->SetSize(size);
            }
        }
        // The tap marker's reticle grows until it is gone.
        ape::ApeGuiObject* ping = Gui(kPing);
        if (ping && ping->IsVisible()) {
            if (ape::ApeGuiObject* reticle = Gui(kPingReticle)) {
                float size[2];
                reticle->GetSize(size);
                size[0] += dt * 64.0f * 10.0f;
                size[1] += dt * 64.0f * 10.0f;
                if (size[0] > 256.0f)
                    ping->SetVisible(false);
                else
                    reticle->SetSize(size);
            }
        }
    }

    gameplay::NetSocketSet* net = m_listen;
    if (!net)
        return;   // PC: the port could not be opened (in use, or no network)
    if (keepAlive == 0) {
        net->DropClient();
        if (dt != 0.0f)
            HideTargetImages();
    }
    net->AcceptClient();

    const auto send = [net](const void* data, size_t size) { net->Send(0, data, size); };
    const auto sendWord = [&send](uint32_t word) {
        uint8_t bytes[4];
        PutBE32(bytes, word);
        send(bytes, 4);
    };

    int received = 0;
    for (int budget = 10; budget > 0; --budget) {
        uint8_t raw[4] = {};
        received = net->Receive(0, raw, 4);
        if (received <= 0)
            break;
        const uint32_t cmd = uint32_t(raw[0]) | uint32_t(raw[1]) << 8 | uint32_t(raw[2]) << 16 | uint32_t(raw[3]) << 24;
        const uint32_t cmdBE = uint32_t(raw[0]) << 24 | uint32_t(raw[1]) << 16 | uint32_t(raw[2]) << 8 | raw[3];

        if (cmd == kCmd_Hello) {
            sendWord(kReply_Hello);
            keepAlive = kKeepAlive_Short;
        } else if (cmd == kCmd_GetAspect) {
            uint8_t bytes[4];
            PutLEFloat(bytes, agl::GetDisplaySettings().aspect);
            send(bytes, 4);
            keepAlive = kKeepAlive_Short;
        } else if (cmd == kCmd_Captured) {
            g_arState.captured = true;
            keepAlive = kKeepAlive_Long;
        } else if (cmd == kCmd_QueueSeen) {
            if (dt != 0.0f)
                g_arState.sentCount = ARQueuedCount();
            keepAlive = kKeepAlive_Long;
        } else if (cmd == kCmd_ResendDone) {
            g_arState.resendRequested = false;
            keepAlive = kKeepAlive_Long;
        } else if (cmd == kCmd_GetProgress) {
            // 12 mask words, 12 treasure words, the bottle word (all zero
            // without a target).
            // NOTE: the console copies 0x1A bytes per table, so without an
            // episode the last word holds the record bytes after jobBits.
            uint8_t packet[0x34] = {};
            if (g_arState.targetId != -1) {
                const ProgressSnapshot snap = TakeSnapshot(progress, episode);
                for (int i = 0; i < game::PlayerProgress::kEpisodeSlots; ++i) {
                    PutLE16(packet + 2 * i, snap.masks[i]);
                    PutLE16(packet + 0x18 + 2 * i, snap.treasures[i]);
                }
                PutLE32(packet + 0x30, snap.bottles);
            }
            send(packet, sizeof(packet));
            keepAlive = kKeepAlive_Short;
        } else if (cmd == kCmd_HideImages) {
            SetGuiVisible(kImageSmall, false);
            SetGuiVisible(kImageBig, false);
            SetGuiVisible(kImageBig95, false);
            keepAlive = kKeepAlive_Short;
        } else if (cmd == kCmd_CaptureItem) {
            // One more byte: the item number (1-based).
            int8_t item = 0;
            net->Receive(0, &item, 1);
            const uint64_t bit = uint64_t(std::pow(2.0f, float(item - 1)));
            if (g_arCapturedItems & bit) {
                constexpr uint32_t kSound_AlreadyCaptured = 0x7AFCC9ADu;
                constexpr uint32_t kHud_Message = 0x0001447Bu;
                static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
                audio::SoundName* sound =
                    audio::CreateSoundName(kSound_AlreadyCaptured, g_audioDefaultMenuSoundBank.Get());
                audio::PlaySound(sound, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
                hud::ShowTextByName(3.0f, kHud_Message, "This Item Has Already Been Captured.", true, false,
                                    nullptr, kNoTint);
                audio::SoundNameRelease(sound);
            } else {
                // Play the "Art Capture" cutscene.
                constexpr uint32_t kVar_Player = ape::NameHash("Player");  // NOTE: variable names unknown
                constexpr uint32_t kCutscene_ArtCapture = ape::NameHash("Common_Collect_Item");
                g_arCapturedItems |= bit;
                std::vector<TextField> bindings;
                bindings.reserve(6);
                AddEntityBinding(bindings, kVar_Player, reinterpret_cast<WorldObject*>(g_game->players[0].character));
                AddEntityBinding(bindings, ape::NameHash("Pickpocketee"), nullptr);
                AddEntityBinding(bindings, ape::NameHash("Item"), nullptr);
                TextField title;
                title.Clear();
                title.id = 0x00012B61u;
                title.flagA = kBinding_String;
                std::strncpy(title.text, "Art Capture", sizeof(title.text) - 1);
                bindings.push_back(title);
                TextField kind;
                kind.Clear();
                kind.id = 0x0EA7B96Eu;
                kind.flagA = kBinding_Hash;
                kind.hash = ape::NameHash("Art_Capture");
                bindings.push_back(kind);
                AddUIntBinding(bindings, ape::NameHash("MonetaryValue"), 50);
                g_game->QueueCutscene(kCutscene_ArtCapture, 0, false, bindings.data(), bindings.size(), 0, nullptr,
                                      false, false, false);
            }
        } else if (cmdBE == kCmdBE_TargetQuery || !g_arState.captured) {
            // The client asks for (or has not captured) the target: its id.
            uint8_t reply[8];
            PutLE32(reply + 4, uint32_t(g_arState.targetId));
            if (cmdBE != kCmdBE_TargetQuery) {
                PutBE32(reply, kCmdBE_TargetQuery);
                send(reply, 8);
            } else {
                g_arState.sentCount = 0;
                send(reply + 4, 4);
                keepAlive = kKeepAlive_Short;
            }
        } else if (cmd == kCmd_ShowSmall) {
            SetGuiVisible(kImageSmall, true);
        } else if (g_arState.resendRequested) {
            sendWord(kReply_Resend);
            keepAlive = kKeepAlive_Short;
        } else if (dt == 0.0f || paused || g_arState.targetId == -1 || g_game->pendingLevel != 0) {
            sendWord(kReply_NoTarget);
            keepAlive = kKeepAlive_Short;
        } else if (g_arState.dirty) {
            // Status: header, 12 mask words, 12 treasure words, bottles.
            // NOTE: the console leaves the last two treasure words in its
            // own (big-endian) byte order.
            uint8_t packet[0x38] = {};
            PutBE32(packet, kReply_StatusHeader);
            const ProgressSnapshot snap = TakeSnapshot(progress, episode);
            for (int i = 0; i < game::PlayerProgress::kEpisodeSlots; ++i) {
                PutLE16(packet + 4 + 2 * i, snap.masks[i]);
                uint8_t* slot = packet + 0x1C + 2 * i;
                if (i < 10) {
                    PutLE16(slot, snap.treasures[i]);
                } else {
                    slot[0] = uint8_t(snap.treasures[i] >> 8);
                    slot[1] = uint8_t(snap.treasures[i]);
                }
            }
            PutLE32(packet + 0x34, snap.bottles);
            send(packet, sizeof(packet));
            g_arState.dirty = false;
            keepAlive = kKeepAlive_Short;
        } else if (g_arState.sentCount < ARQueuedCount()) {
            // The deferred requests the client has not seen: header word,
            // count byte, then four little-endian words per request.
            // NOTE: the console sizes the packet for the whole queue.
            const std::vector<DeferredRequest>& queue = DeferredRequests();
            std::vector<uint8_t> packet(5 + 16 * queue.size(), 0);
            PutBE32(packet.data(), kReply_QueueHeader);
            packet[4] = uint8_t(queue.size());
            uint8_t* out = packet.data() + 5;
            for (uint32_t i = g_arState.sentCount; i < queue.size(); ++i, out += 16) {
                const DeferredRequest& request = queue[i];
                PutLE32(out, request.target);
                PutLE32(out + 4, request.value);
                PutLE32(out + 8, uint32_t(request.kind));
                PutLE32(out + 12, request.flag);
                g_arState.sentCount = i + 1;
            }
            send(packet.data(), packet.size());
            keepAlive = kKeepAlive_Short;
        } else if (cmd == kCmd_GetCamera) {
            // The view of the camera source: field of view in degrees and
            // the world-to-camera matrix (16 floats).
            if (const auto* view = static_cast<const agl::AglRenderTarget*>(g_arState.cameraSource)) {
                float values[16];
                static_assert(sizeof(view->view) == sizeof(values), "Matrix34 is 16 floats");
                std::memcpy(values, &view->view, sizeof(values));
                uint8_t fov[4];
                PutLEFloat(fov, view->fov * 57.29578f);
                uint8_t matrix[0x40];
                for (int i = 0; i < 16; ++i)
                    PutLEFloat(matrix + 4 * i, values[i]);
                sendWord(kReply_Camera);
                send(fov, 4);
                send(matrix, sizeof(matrix));
            }
            keepAlive = kKeepAlive_Short;
        } else if (cmd == kCmd_ToggleImage) {
            if (AnyTargetImageVisible()) {
                if (ape::ApeGuiObject* big = Gui(kImageBig)) {
                    big->SetVisible(true);
                    const float size[2] = {512.0f, 512.0f};
                    big->SetSize(size);
                }
                SetGuiVisible(kImageSmall, false);
                SetGuiVisible(kImageBig95, false);
            } else {
                SetGuiVisible(kImageSmall, true);
            }
            keepAlive = kKeepAlive_Tap;
        } else if (cmdBE == kCmdBE_ZoomImage) {
            sendWord(kReply_Zoom);
            SetGuiVisible(kImageBig, false);
            if (ape::ApeGuiObject* big95 = Gui(kImageBig95)) {
                big95->SetVisible(true);
                big95->SetScale({0.95f, 0.95f, 0.0f, 0.0f});
                const float size[2] = {512.0f, 512.0f};
                big95->SetSize(size);
            }
            keepAlive = kKeepAlive_Short;
        } else if (cmd == kCmd_Tap) {
            // A tap on the client's screen (x, y in -1..1, plus padding):
            // the ping marker goes there unless a prompt is up.
            uint8_t tap[16] = {};
            net->Receive(0, tap, sizeof(tap));
            constexpr uint32_t kPromptElement = ape::NameHash("HudPrompt_Menu");  // console global 0x00F64D4C
            for (hud::HudObject* prompt : {hud::FindType20000(kPromptElement), hud::FindActiveType200()}) {
                if (prompt && prompt->object && prompt->object->IsVisible())
                    return;
            }
            ape::ApeGuiObject* ping = Gui(kPing);
            const float tapX = GetLEFloat(tap);
            const float tapY = GetLEFloat(tap + 4);
            if (ping && (tapX != 0.0f || tapY != 0.0f)) {
                const agl::AglDisplaySettings& display = agl::GetDisplaySettings();
                const float halfWidth = IsSdHudLayout() ? float(display.height / 2) * (16.0f / 9.0f)
                                                        : float(display.width / 2);
                const ape::Vec3 at = {halfWidth * tapX, float(-int(display.height) / 2) * tapY, 0.0f, 0.0f};
                ping->SetVisible(true);
                ping->SetPosition(at);
                if (ape::ApeGuiObject* reticle = Gui(kPingReticle)) {
                    const float size[2] = {64.0f, 64.0f};
                    reticle->SetSize(size);
                }
            }
            keepAlive = kKeepAlive_Short;
        } else if (cmd == kCmd_Ping) {
            keepAlive = kKeepAlive_Short;
        }
    }
    // Nothing (or an error) this time: the keep-alive runs down.
    if (received < 0 && keepAlive != 0)
        --keepAlive;
}

// @func 0x000A884C ARResetQueue
void ARResetQueue()
{
    DeferredRequests().clear();
    g_arState.sentCount = 0;
}

// @func 0x000A8868 ARRequestResend
void ARRequestResend()
{
    if (!DeferredRequests().empty())
        g_arState.resendRequested = true;
}

// @func 0x000A9670 ARStartDiscovery
// The console runs the discovery on its own thread (priority 0x600, 8 KB
// stack, joinable).
void ARStartDiscovery()
{
    std::thread(ARDiscoveryThread).detach();
}

// @func 0x000AB7B0 ARDrawTargetImages
void ARDrawTargetImages()
{
    if (!hud::Hud().allEnabled)
        return;
    for (const char* name : {"InGame.ARTarget.ImageSmall", "InGame.ARTarget.ImageBig", "InGame.ARTarget.ImageBig95"}) {
        if (ape::ApeGuiObject* image = ape::FindGuiObject(name, nullptr)) {
            image->Tick(0.0f);
            image->Draw();
        }
    }
}

// @func 0x000A96B8 ARDiscoveredHost
int ARDiscoveredHost()
{
    return g_arState.discoveryDone ? int(g_arState.discoveredHost) : -1;
}

// @func 0x000A96D8 ARSwap32
uint32_t ARSwap32(uint32_t value)
{
    return (value >> 24) | ((value >> 8) & 0xFF00u) | ((value << 8) & 0xFF0000u) | (value << 24);
}

// @func 0x000AB93C ARRenderTarget
agl::AglRenderTarget* ARRenderTarget()
{
    return g_arState.renderTarget;
}

// @func 0x000AB948 ARSetCameraSource
void ARSetCameraSource(const void* source)
{
    g_arState.cameraSource = source;
}

} // namespace levels
} // namespace sly
