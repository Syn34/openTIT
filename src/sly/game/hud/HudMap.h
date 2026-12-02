// openTIT - The map / status screen of the pause menu (HUD definition type
// bit 0x10000, "HudMap"; vtable 0x00B1FA08, 0x3D0 bytes, built by
// 0x00356BA0).
//
// The element has two pages. The status page fills its text records with
// the running episode, job and goal and the collection counts; the map page
// draws the level's map texture (one texture per floor, each floor a height
// band of the level marked by four point instances) inside a frame of four
// instances and puts blips on it: the players, enemies, goal markers (an
// edge blip when the marker lies outside the visible part), the clue bottles
// still to find, the safe, and an icon for the episode at the episode
// marker. On the map page the left stick zooms and the right stick pans.
//
// It runs its own copy of the show/hide state machine with these states
// (HudObject::animState >> 1): 0 hidden, 1 intro, 2 update (shown again),
// 3 map page, 4 status page, 5 turning to the map, 6 turning to the status
// page, 7 outro.
#pragma once

#include "sly/game/hud/HudManager.h"

namespace agl { class AglMaterial; }
namespace ape::world { class ApeObj; }
namespace sly { namespace audio { struct SoundName; } }

namespace sly {
namespace hud {

class HudType10000 : public HudObject {
public:
    // Flag word (+0x3C0).
    enum MapFlags : uint32_t {
        // bit 20: the map may be shown (set by the constructor and by a HUD
        // reset with its request flag). Without it the map page shows
        // "$STR_MAP_NOT_AVAILABLE" and draws nothing.
        kM_MapAvailable = 0x00100000,
        kM_OutroB     = 0x00200000,   // bit 21: handed to Hide as `b` when the hold time ends
        kM_OutroA     = 0x00400000,   // bit 22: handed to Hide as `a` when the hold time ends
        kM_ScriptOk   = 0x00800000,   // bit 23: the anim script took the last state
        kM_AnimOk     = 0x01000000,   // bit 24: the last state clip started
        kM_Suppressed = 0x02000000,   // bit 25: show/hide requests are ignored
        kM_HideReq    = 0x04000000,   // bit 26: hide at the next update
        kM_ShowReq    = 0x08000000,   // bit 27: show at the next update
        kM_LeaveB     = 0x10000000,   // bit 28: destroyed once hidden
        kM_LeaveA     = 0x20000000,   // bit 29
        kM_Shown      = 0x40000000,   // bit 30
        kM_Persistent = 0x80000000u,  // bit 31: "StartActive"
    };
    // Page states (animState >> 1).
    enum MapState : uint32_t {
        kMap_Hidden = 0,
        kMap_Intro = 1,
        kMap_Update = 2,
        kMap_MapPage = 3,
        kMap_StatusPage = 4,
        kMap_ToMap = 5,
        kMap_ToStatus = 6,
        kMap_Outro = 7,
        kMap_StateCount = 8,
    };
    static constexpr int kMaxFloors = 10;
    static constexpr int kPlayerBlips = 9;
    static constexpr int kEnemyBlips = 32;
    static constexpr int kGoalBlips = 8;
    static constexpr int kBottleBlips = 32;
    static constexpr int kEpisodeIcons = 7;

    // 0x00356BA0: the text records, clip names, frame and floor instances,
    // materials, blips and sounds.
    explicit HudType10000(HudObjectDef* def);
    // 0x003848FC / 0x00384E9C.
    ~HudType10000() override;

    // Slot 2 (0x00386768): pending show/hide requests, the three frame
    // callbacks, the text colours and the page state machine.
    void Update(float dt) override;
    // Slot 3 (0x00387868): hidden at the stack origin, blips hidden, the
    // zoom sound stopped.
    void Refresh() override;
    // Slot 5 (0x00384808): the element's object and its text records.
    void SetActive(bool active) override;
    // Slot 6 (0x00387A80): shown (unless already shown) or hidden.
    void SetEnabled(bool enabled, bool flag) override;
    // Slot 7 (0x00387188): the map page: slide, hold time, zoom and pan;
    // the status button turns to the status page.
    virtual void UpdateMapPage(float dt);
    // Slot 8 (0x00387748): once the update clip and script are done the
    // element goes to the map page for the hold time.
    virtual void FinishUpdate();

    // 0x00386560: shows the element for `fade` seconds (< 0: the default)
    // with a tint and, when given, the text of its first record; `linkedTo`:
    // only once that element's object is hidden.
    void Show(float fade, const char* text, bool flag, HudObject* linkedTo, const uint8_t color[4]);
    // 0x00386140: plays the outro, or (when hidden) refreshes / queues the
    // element for destruction.
    void Hide(bool a, bool b);
    // 0x00385008: starts the intro: the record intro scripts, the status
    // texts, the floor the player is on and the view around the player.
    void BeginShow();
    // 0x00385F00: shows or hides every blip.
    void SetBlipsVisible(bool visible);
    // 0x00384EE4: the text of the definition's record with id `id`.
    void SetRecordText(const char* text, uint32_t id);

    // 0x00387E98: map position (fractions of the floor's extent along its
    // two edges) of a world position.
    void MapCoords(float out[2], const ape::Vec3& position) const;
    // 0x00387B00: the frame of a blip at map position `uv` on the map
    // plane; `uv` is turned into the fraction of the visible part.
    void BlipFrame(ape::Matrix34& out, float uv[2]) const;
    // 0x00388070 (callback list 4, 0x00389334): places the blips.
    void UpdateBlips();
    // 0x00389368 (callback list 8, 0x00389544): draws the text records.
    void DrawRecords();
    // 0x00389570 (callback list 6, 0x00389C04): draws the frame and the
    // visible part of the floor's map.
    void DrawMap();
    static void UpdateBlipsCallback(void* unused, void* context);
    static void DrawRecordsCallback(void* unused, void* context);
    static void DrawMapCallback(void* unused, void* context);

    bool Suppressed10000() const { return (mapFlags & kM_Suppressed) != 0; }

    uint32_t clips[kMap_StateCount] = {};   // +0xC8 clip per state (none for 4)
    uint8_t tint[4] = {};              // +0xE8 text tint (alpha 0: the records' own colours)
    HudTextField* records = nullptr;   // +0xEC one per definition record
    float defaultFade10000 = 0.0f;     // +0xF0 "DisplayTime"
    float fadeTime10000 = -1.0f;       // +0xF4 requested time (< 0: the default)
    float holdTime10000 = 0.0f;        // +0xF8 time left on the map page
    HudObject* linked10000 = nullptr;  // +0xFC
    agl::AglMaterial* frameMaterial = nullptr;   // +0x100 the frame's material (definition +0xA4)
    ape::world::ApeObj* frameCorners[4] = {};    // +0x104 "TLPoint", "TRPoint", "BLPoint", "BRPoint"
    agl::AglMaterial* floorMaterials[kMaxFloors] = {};   // +0x114 map texture of each floor
    // +0x13C: corners of the map plane: top left, top right, bottom left,
    // bottom right (definition +0xF4..+0x100, in the element's hierarchy).
    ape::world::ApeObj* mapCorners[4] = {};
    // +0x14C: the four point instances of each floor (definition names
    // +0x104..+0x164 with "_01".."_10"): origin, the ends of its two edges
    // (optional) and the far corner.
    struct Floor {
        ape::world::ApeObj* origin = nullptr;
        ape::world::ApeObj* edgeU = nullptr;
        ape::world::ApeObj* edgeV = nullptr;
        ape::world::ApeObj* corner = nullptr;
    };
    Floor floors[kMaxFloors];
    float floorMinY = 0.0f;            // +0x1EC height band of the current floor
    float floorMaxY = 0.0f;            // +0x1F0
    // +0x1F4: episode icons (instances of table 0x00F64F48, hidden); the
    // running episode's is shown at the episode marker.
    ape::world::ApeObj* episodeIcons[kEpisodeIcons] = {};
    ape::world::ApeObj* episodeMarker = nullptr;   // +0x210 definition +0xC8
    ape::world::ApeObj* statusLight = nullptr;     // +0x214 definition +0xCC, tinted by the safe state
    int32_t floor = 0;                 // +0x218 floor the player is on
    int32_t floorCount = 0;            // +0x21C
    float playerU = 0.0f, playerV = 0.0f;   // +0x220 player's map position
    float floorWidth = 0.0f;           // +0x228 |origin.x - corner.x|
    float floorDepth = 0.0f;           // +0x22C |origin.z - corner.z|
    float mapWidth = 0.0f;             // +0x230 of the map plane
    float mapHeight = 0.0f;            // +0x234
    float zoom = 0.0f;                 // +0x238
    // +0x23C: the visible part of the map (map coordinates).
    float viewLeft = 0.0f, viewTop = 0.0f, viewRight = 0.0f, viewBottom = 0.0f;
    ape::world::ApeObj* playerBlips[kPlayerBlips] = {};   // +0x24C "MapBlipPlayer_NN"
    ape::world::ApeObj* enemyBlips[kEnemyBlips] = {};     // +0x270 "MapBlipEnemy_NN"
    ape::world::ApeObj* goalBlips[kGoalBlips] = {};       // +0x2F0 "MapBlipGoal_NN"
    ape::world::ApeObj* goalEdgeBlips[kGoalBlips] = {};   // +0x310 "MapBlipGoalEdge_NN"
    ape::world::ApeObj* bottleBlips[kBottleBlips] = {};   // +0x330 "MapBlipBottle_NN"
    ape::world::ApeObj* safeBlip = nullptr;               // +0x3B0 "MapBlipSafe_01"
    audio::SoundName* pageSound = nullptr;   // +0x3B4 a page turns (sound 0x89D631DE)
    audio::SoundName* zoomSound = nullptr;   // +0x3B8 while zooming (sound 0x34C6B374)
    uint32_t zoomVoice = 0;            // +0x3BC
    uint32_t mapFlags = 0;             // +0x3C0 MapFlags
    ape::world::ApeObj* glow = nullptr;      // +0x3C4 definition +0x1A4 NOTE: not used by the ported code

private:
    uint32_t PageState() const { return animState >> 1; }
    void SetPageState(uint32_t state) { animState = (animState & 1u) | (state << 1); }
    // Plays the clip and script state of `state`.
    void PlayPageState(uint32_t state, bool loop);
    // The state's clip and script are done.
    bool PageStateDone() const;
    // The view rectangle around the player's position at the current zoom.
    void CenterView();
    // Recomputes the rectangle around its centre after a zoom change.
    void ResizeView();
    // Puts a blip at map position `uv` turned by `turn` (may be null).
    void PlaceBlip(ape::world::ApeObj* blip, float uv[2], const ape::Matrix34* turn, const uint8_t color[4],
                   const ape::Vec3& scale);
    bool InView(const float uv[2]) const;
};

} // namespace hud
} // namespace sly
