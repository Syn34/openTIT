// openTIT - The radar component (type 0x18, vtable 0x00B1C8D8, 0x930 bytes;
// constructor 0x0025AAE0, members 0x00299F74-0x0029FA28).
//
// The radar is the player's objective finder. Pressing the radar button runs
// its activation script on a geometry instance around the player (the
// "sweep"); while it is up the radar gathers waypoint markers (the active
// goal's, the job triggers', scripted ones added through AddMarker) and
// keeps one navigation path per marker (a line of path pieces, built by
// BuildPaths). A guide entity spawned from a definition can fly along the
// goal's spline. The HUD radar (0x00382308) and the binocucom read the
// markers through CollectMarkers.
#pragma once

#include "sly/components/ComponentDescs.h"
#include "sly/entity/Entity.h"
#include "sly/game/goals/Goal.h"

#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"

#include <cstdint>

namespace ape { class ApeAnimScriptInstance; }
namespace ape::world { class ApeObj; class ApeSplineInstance; }
namespace sly {
namespace audio { struct SoundName; }
namespace levels::ai { struct NavAgent; }
namespace components {

// One navigation path of the radar (0x50 bytes): the line of pieces from the
// player to a marker.
struct RadarPath {
    struct Piece {
        ape::world::ApeObj* object = nullptr;   // counted reference: a clone of a radar definition's geometry
        ape::world::ApeObj* part = nullptr;     // the clone's child named by the definition's value
    };
    // Flag bits (+0x48).
    static constexpr uint32_t kHideout = 1u << 23;      // marker bit 29
    static constexpr uint32_t kOpt21 = 1u << 24;        // marker bit 21
    static constexpr uint32_t kOpt22 = 1u << 25;        // marker bit 22 (nav path)
    static constexpr uint32_t kOptShift = 26;           // bits 26-29: marker bits 24-27
    static constexpr uint32_t kShowPieces = 1u << 30;   // the pieces are drawn (marker bit 23)
    static constexpr uint32_t kShowGuide = 1u << 31;    // the guide is shown (marker bit 28)

    // 0x002997C8: a path to the marker's source (spline, entity or point)
    // with the marker's option bits; two nav agents are created for it.
    RadarPath(const goals::GoalMarker& marker, entity::Entity* guideEntity, bool showGuide, bool showPieces);
    ape::ApeTArray<Piece> pieces;          // +0x00 (element size 8)
    ape::world::ApeSplineInstance* spline = nullptr;  // +0x14 the marker's spline it was built for
    entity::Entity* target = nullptr;      // +0x18 the marker's entity
    ape::Vec3 targetPosition{};            // +0x20 offset from the entity
    ape::world::ApeObj* point = nullptr;   // +0x30 the marker's point instance
    entity::Entity* guide = nullptr;       // +0x34 entity spawned at the marker, or null
    levels::ai::NavAgent* navAgent[2] = {};  // +0x38 / +0x3C NavPower agents
    float width = 0.0f;                    // +0x40
    int32_t headPiece = -1;                // +0x44 piece that points at the marker (set by UpdatePath)
    // +0x48 bits 26-29: the marker options it was built with (marker flags
    // bits 24-27). NOTE: the other bits are set by the builder, not decoded.
    uint32_t flags = 0;
};

// Bits of GoalMarker::flags78 the radar reads: how scripts and goals want the
// marker shown. Without the "always" bits the marker and its arrow come up
// with the radar (at the start of a goal and with the radar button).
constexpr uint32_t kMarkerArrowAlwaysShown = 1u << 23;
constexpr uint32_t kMarkerNoRadarBlip = 1u << 24;
constexpr uint32_t kMarkerNoArrow = 1u << 25;
constexpr uint32_t kMarkerNoFooter = 1u << 26;
constexpr uint32_t kMarkerHidden = 1u << 27;
constexpr uint32_t kMarkerAlwaysShown = 1u << 28;
constexpr uint32_t kMarkerHideout = 1u << 29;     // the level exit (safehouse)
constexpr uint32_t kMarkerJobTrigger = 1u << 30;  // a job trigger
constexpr uint32_t kMarkerDefault = 1u << 31;

class RadarComponent;
// The radar component of an entity (component type 0x18), or null.
RadarComponent* EntityRadar(const entity::Entity* entity);

class RadarComponent : public entity::EntityComponent {
public:
    explicit RadarComponent(const RadarComponentDesc* desc);
    ~RadarComponent() override;

    // Slot 6: the radar button, the HUD counters, the activation script
    // and the follow element.
    void Update(float dt) override;
    // Slot 7: keeps the sweep geometry on the owner, rebuilds the paths for
    // the current markers and updates paths and guide.
    void PostUpdate(float dt) override;
    // Slot 12: shown or hidden; an enabled radar (re)starts or stops its
    // activation script at the next update.
    void SetVisible(bool visible, bool immediate) override;
    // Slot 13: the owner enables or disables the radar.
    void SetVisibleFromOwner(bool visible, bool immediate) override;

    static constexpr int kMaxMarkers = 16;

    // -- scripted markers --------------------------------------------------------------
    // A free marker record (filled by the caller), null when all 16 are used.
    goals::GoalMarker* AddMarker();
    // Drops the markers of `entity`.
    void RemoveMarker(void* entity);
    // Appends every marker of the radar to `list`.
    void CollectMarkers(goals::GoalMarkerList* list) const;
    // 0x0029E820 / 0x0029E958 / 0x0029ECD4: marker sources (the safe once
    // every clue bottle is found, job triggers, the running goals).
    void CollectSafeMarker(goals::GoalMarkerList* list);
    void CollectTriggerMarkers(goals::GoalMarkerList* list);
    void CollectGoalMarkers(goals::GoalMarkerList* list);

    // -- paths -------------------------------------------------------------------------
    // Drops the paths built for the entity named `entityName`.
    void RemovePathsFor(uint32_t entityName);
    // Hidden paths keep their pieces invisible.
    void SetPathsVisible(bool visible);

    // -- activation --------------------------------------------------------------------
    // Asks for the activation to run again (`force`: even while it runs).
    void RequestRefresh(bool force);
    // Ends the activation and hides the radar's HUD counters.
    void ClearTargets();
    // Keeps the coin and bottle counters hidden.
    void SetHudHidden(bool hidden);
    // Time the active / refresh script states last (seconds).
    void SetActiveDuration(float seconds);
    void SetRefreshDuration(float seconds);

    // -- members -----------------------------------------------------------------------
    ape::ApeTArray<uint32_t> markerTypes;          // +0x18 marker type per radar mode (desc +0x14)
    ape::ApeTArray<RadarDefEntry> defs;            // +0x2C (desc +0x28, when the sweep geometry exists)
    ape::ApeTArray<RadarPath*> paths;              // +0x40
    ape::ApeTArray<entity::Entity*> jobTriggers;   // +0x54 type-0x1E entities, collected once
    goals::GoalMarker markers[kMaxMarkers];        // +0x70
    int32_t markerCount = 0;                       // +0x870
    entity::Entity* guide = nullptr;               // +0x880 spawned from the desc's definition (+0x50)
    ape::world::ApeSplineInstance* guideSpline = nullptr;   // +0x884 the active goal's spline
    float guideParam = 0.0f;                       // +0x888
    float guideSpeed = 0.0f;                       // +0x88C
    float guideTimeLeft = 0.0f;                    // +0x890 on the spline until SplineMoveTimeout runs out
    float guideCooldown = 0.0f;                    // +0x894 SplineMoveInputWaitTime after a start
    float guideAlpha = 0.0f;                       // +0x898 1 while the guide flies, else 0
    uint32_t guideMode = 0;                        // +0x89C bits 30-31: 0 to the spline, 1 along it
    ape::Vec3 guideTarget{};                       // +0x8A0 closest spline point
    ape::Vec3 guideDirection{};                    // +0x8B0 spline tangent there
    ape::Vec3 guidePosition{};                     // +0x8C0
    audio::SoundName* activateSound = nullptr;     // +0x8D0
    uint32_t initScript = 0;                       // +0x8D4 desc +0x3C
    uint32_t activateScript = 0;                   // +0x8D8 desc +0x40
    ape::world::ApeObj* sweep = nullptr;           // +0x8DC geometry the scripts animate (desc +0x44)
    float compassScale = 1.0f;                     // +0x8E0 desc +0x48
    ape::ApeAnimScriptInstance* script = nullptr;  // +0x8E4 running script
    uint32_t hash8E8 = 0;                          // +0x8E8 desc +0x4C. NOTE: meaning unknown
    float activeDuration = 0.0f;                   // +0x8EC desc +0x54
    float refreshDuration = 0.0f;                  // +0x8F0 desc +0x58
    float scriptTimer = 0.0f;                      // +0x8F4 until the script is told to stop
    float counterTimer = 0.0f;                     // +0x8F8
    uint32_t lastScriptState = 0;                  // +0x8FC
    ape::Vec3 exitPosition{};                      // +0x900
    void* exitStart = nullptr;                     // +0x910 point instance 0x36A46DA8
    void* exitEnd = nullptr;                       // +0x914 point instance "Spawn_Safehouse"
    void* exitNavPoint = nullptr;                  // +0x918 NavPower point at exitEnd
    // +0x920..0x923 flag bits.
    bool showGoals = false;        // +0x920 bit 0 (player option 2)
    bool showOption1 = true;       // +0x920 bit 1 (player option 1). NOTE: use unknown
    bool showOption0 = true;       // +0x920 bit 2 (player option 0). NOTE: use unknown
    bool refreshPending = false;   // +0x920 bit 3
    bool stopping = false;         // +0x920 bit 4
    bool enabled = true;           // +0x920 bit 5 (slot 13)
    bool visible = true;           // +0x920 bit 6 (slot 12)
    bool running = false;          // +0x920 bit 7 the activation script runs
    bool hasExitNavPoint = false;  // +0x921 bit 0
    bool hasExit = false;          // +0x921 bit 1
    bool markerWantsPath = false;  // +0x921 bit 2 a goal marker has flag bit 22
    bool goalWantsPath = false;    // +0x921 bit 3 the goal's field_8B4 bit 0
    bool jobTextPending = false;   // +0x921 bit 4
    bool hudHidden = false;        // +0x921 bit 5
    bool triggersCollected = false;// +0x921 bit 6
    bool showOption3 = false;      // +0x921 bit 7 (player option 3)
    bool buttonHeld = false;       // +0x922 bit 0 the radar button is down
    bool returnsTreasure = false;  // +0x922 bit 1, set by the return treasure microgame
    bool ignoreEntities = false;   // +0x922 bit 2 desc +0x5C
    // @func 0x00772874 RadarComponent::IgnoresEntities
    bool IgnoresEntities() const { return ignoreEntities; }
    bool flag922_3 = false;        // +0x922 bit 3. NOTE: set outside the ported code
    bool activatePending = false;  // +0x922 bit 4
    bool deactivatePending = false;// +0x922 bit 5
    bool pathsVisible = true;      // +0x922 bit 6
    bool usePath = false;          // +0x922 bit 7 paths follow the nav mesh
    bool blocked = false;          // +0x923 bit 7
    // @func 0x0074C5C4 RadarComponent::SetBlocked
    void SetBlocked(bool on) { blocked = on; }

private:
    // 0x0025A8A8: new instance of `scriptHash` (library 0) with the sweep
    // geometry bound, registered and run once; `removeWhenFinished` drops it
    // at its end.
    ape::ApeAnimScriptInstance* RunScript(uint32_t scriptHash, bool removeWhenFinished);
    // 0x0025A690: hides the sweep, the guide and every path.
    void HideAll();
    // 0x0025A55C: the nav point at the level exit (point instances).
    void InitExit();
    // 0x00299F74: releases a path, its pieces and its guide.
    void DestroyPath(RadarPath* path);
    // 0x0029998C: the path was built for `marker`.
    static bool PathMatches(const RadarPath* path, const goals::GoalMarker& marker);
    // 0x0029A420: starts (`activate`) or stops the activation script.
    void Activate(bool activate);
    // Parts of Update.
    void ShowCounters(uint8_t profile);
    void UpdateActivation(bool pressed);
    void UpdateFollowElement(float dt, int8_t slot);
    // 0x0029A598 / 0x0029B5F0 / 0x0029A828: the guide flight.
    void RestartGuide();
    void UpdateGuide(float dt);
    void StartSplineFlight();
    void FindGoalSpline();
    // 0x0029D2A8 / 0x0029DFC0: path updates and building.
    void UpdatePaths(float dt);
    void BuildPaths(const goals::GoalMarkerList& list);
    // 0x0029D8B0: a new path for one marker (see BuildPaths for the flags).
    void CreatePath(const goals::GoalMarker& marker, entity::EntityDef* guideDef, void* label, bool wantsPieces,
                    bool showGuideOption, bool showPiecesOption);
    // 0x0029D58C: the path pieces, one clone of each radar definition's
    // geometry tinted with the marker colour (or the owner's HUD colour).
    void AddPieces(RadarPath* path, const goals::GoalMarker& marker);
    // 0x0029C0E8: the point GuidanceSplnPosOffset metres ahead of the
    // owner's closest point on `spline` (zero without a spline).
    ape::Vec3 SplinePointAhead(ape::world::ApeSplineInstance* spline) const;
    // 0x0029C240: places the guide at the marker and points the path's
    // piece for the marker's elevation at it (along the nav route when the
    // path follows the nav mesh); `order` numbers the pieces drawn (five per
    // path). Returns the squared distance to the marker scaled by the
    // path's width (FLT_MAX when nothing is shown).
    float UpdatePath(float dt, RadarPath* path, int32_t& order);
    // 0x0029BD38: turns the head piece of every path to its heading, spread
    // so that no two point the same way, at the sweep geometry.
    void SpreadPathHeads();
    // Part of BuildPaths: the GUI name tag of a job trigger / safehouse marker.
    void* MarkerLabel(const goals::GoalMarker& marker);
    // 0x0029E684: drops the paths no marker of `list` asks for.
    void PrunePaths(const goals::GoalMarkerList& list);
};

} // namespace components
} // namespace sly
