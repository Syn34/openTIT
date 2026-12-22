// openTIT - The binocucom gadget component (type 0x1A, vtable 0x00B1C988,
// 0xB60 bytes; constructor 0x00258E38, members 0x002A0F5C-0x002ACAB8).
//
// The binocucom is the player's spyglass: a HUD geometry (the binocucom
// model with meter, reticle and compass materials, animated by its own
// controller), two HUD model slots that preview scanned characters, the
// subtitle line, the photo mode (a render target shown on a GUI image),
// thermal/normal vision with replacement materials for the objects it
// scans, eight projectile slots and the radar blips (instances cloned from
// the "UI.Binocucom.Radar.Blip*" geometry).
//
// Every open binocucom is linked into a global list (0x00F64A58, through
// +0xA08/+0xA0C). The view mode switches (0x002A1658 enter, 0x002A2998
// leave), the render callbacks (0x002ABF18 / 0x002AC1E8) and the radar blip
// placement (0x002A60A0) are ported; the per-frame view logic (0x002A9190 /
// 0x002A6498) is ported too.
#pragma once

#include "sly/components/ComponentDescs2.h"
#include "sly/entity/Entity.h"
#include "sly/game/hud/HudModelSlot.h"
#include "sly/game/goals/Goal.h"

#include "ape/container/ApeTSortedMap.h"
#include "ape/memory/ApeTArray.h"
#include "ape/xml/ApeXml.h"

#include <cstdint>

namespace agl { class AglMaterial; class AglTexture; class AglRenderTarget; }
namespace ape { class ApeAnimScriptInstance; class ApeRefCounted; class ApeGuiObject; class ApeGuiResource; class GuiScriptPlayer; }
namespace ape::world { class ApeObj; }
namespace sly {
namespace hud { class HudMeter; }
namespace anim { class AnimController; }
namespace audio { struct SoundName; struct SoundRequest; }
namespace camera { class BinocucomCameraMode; }
namespace components {


class BinocucomComponent : public entity::EntityComponent {
public:
    explicit BinocucomComponent(const BinocucomComponentDesc* desc);
    ~BinocucomComponent() override;

    // Slot 4: puts the gadget away and forgets the scanned objects.
    void ResetState() override;
    // Slot 6: the view logic (0x002A9190).
    void Update(float dt) override;

    // -- state word (+0xF4) ------------------------------------------------------------
    enum Flags : uint32_t {
        kFlag_WasVisible    = 1u << 6,    // the geometry was shown when the gadget was paused
        kFlag_ZoomOut       = 1u << 7,    // the target is too close (help text: zoom out)
        kFlag_ZoomIn        = 1u << 8,    // the target is too far (help text: zoom in)
        kFlag_TargetSeen    = 1u << 9,    // there is a photo target (framed badly unless the stages below are set)
        kFlag_OnScreen      = 1u << 10,   // ... near the screen centre with power left
        kFlag_Locked        = 1u << 11,   // scripts locked the gadget (only a forced call opens/closes it)
        kFlag_Static        = 1u << 12,   // the view shows the static overlay (showStaticScript)
        kFlag_TargetingSet  = 1u << 13,   // the targeting component's option was changed while viewing
        kFlag_TargetingWas  = 1u << 14,   // ... and this was its previous value
        kFlag_Leaving       = 1u << 15,   // asked to leave the view at the next update
        kFlag_16            = 1u << 16,   // the zoom-out sound plays (voice900); cleared on opening
        kFlag_ZoomInSound   = 1u << 17,   // the zoom-in sound plays (voice8FC)
        kFlag_InRange       = 1u << 18,   // ... facing the camera and zoomed in at least to distMax
        kFlag_PhotoReady    = 1u << 19,   // a photo can be taken now (UpdateReticle)
        kModeShift          = 20,         // bits 20-27: view mode (0 = put away)
        kViewTypeShift      = 28,         // bits 28-31: view type the gadget was opened with
    };
    uint32_t Mode() const { return (flags >> kModeShift) & 0xFFu; }
    uint32_t ViewType() const { return flags >> kViewTypeShift; }
    // No view mode: the gadget is put away (0x0029A40C).
    bool IsPutAway() const;
    // @func 0x0074B588 BinocucomComponent::IsLocked
    bool IsLocked() const { return (flags & kFlag_Locked) != 0; }
    // @func 0x0074B65C BinocucomComponent::SetLocked
    void SetLocked(bool locked) { flags = locked ? (flags | kFlag_Locked) : (flags & ~uint32_t(kFlag_Locked)); }

    // The binocucom geometry is shown (0x002A6044).
    bool IsVisible() const;
    // Opens (`open`) or closes the gadget (0x002A8AE0); see the definition
    // for the modes `smooth` picks.
    void Open(bool open, uint32_t viewType, bool smooth);
    // Opens with a view type (0x002AB8C4) / closes keeping it (0x002AB8F0).
    void OpenView(uint32_t viewType);
    void Close();
    // Paused (counted): the HUD geometry and blips are hidden (0x002AAEBC).
    void SetPaused(bool paused);

    // -- scanned objects (+0x99C) ------------------------------------------------------
    // A geometry instance seen through the vision: drawn with the vision
    // material whose name is `material` (0 for none), once (0x002ACAB8).
    void AddScanObject(ape::ApeRefCounted* object, uint32_t material);
    // Forgets one (0x002A8F18) / every one nobody else references any more
    // (0x002A9004).
    void RemoveScanObject(ape::ApeRefCounted* object);
    void PruneScanObjects();

    // -- model slots (+0x44) -------------------------------------------------------------
    // Shows the colour style `style` in model slot `slot` (0x002AB920).
    void SetModelStyle(uint32_t slot, uint32_t style);
    entity::Entity* ModelEntity(uint32_t slot) const;      // 0x002AB9B0
    agl::AglMaterial* ModelMaterial(uint32_t slot) const;  // 0x002AB9D0
    ape::world::ApeDef* ModelCamera(uint32_t slot) const;  // 0x002AB9F0
    ape::xml::Color8 ModelColorA(uint32_t slot) const;     // 0x002ABA10
    ape::xml::Color8 ModelColorB(uint32_t slot) const;     // 0x002ABAB8

    // The alert variant of the meter: on when asked or when a character of
    // the player's team is targeted by an awake enemy (0x002ABB60).
    void SetMeterVariant(bool on);
    // Selects what the gadget is used for by name: "Photo" or "shooting"
    // (0x002ABD08); other names are ignored.
    void SetUsage(uint32_t usageName);
    // The subtitle line: text, display time, sound request and its two
    // extra words (0x002ABD48).
    void SetSubtitle(float time, const char* text, uint32_t textHash, uint32_t field19C, uint32_t field1A0,
                     audio::SoundRequest* request);
    // The photo mode queues the photo render callback (0x002ABE5C).
    void QueuePhotoRender();

    // -- every binocucom ---------------------------------------------------------------
    static BinocucomComponent* First();
    // Thermal vision (vision 1) while open: the four vision draw materials
    // get the display texture and a fresh random noise offset, then every
    // visible scanned object drawn this frame is drawn again (bucket 16)
    // with its vision material (0x002AC808, from SlyGame::DrawMainView).
    void DrawScanObjects();
    BinocucomComponent* Next() const { return next; }
    // Per-frame update of every binocucom and of its preview models
    // (0x002AA8A0), then their post update (0x002AA938).
    static void UpdateAll(float dt);
    static void PostUpdateAll(float dt);
    // Level start: power cleared, the gadget script reset, the photo render
    // target and its GUI texture made (0x002AAC48).
    static void LevelInit();
    // Forgets the power meter HUD element (0x002AAEA8); the HUD code sets it.
    static void ForgetPowerMeter();
    static void SetPowerMeter(hud::HudMeter* meter);
    // Power drained (positive) or charged per second.
    static void SetPowerRate(float rate);
    // Power drain/charge and the power meter (0x002A3AD0); skipped while the
    // binocucoms are paused (0x002A3EBC).
    static void UpdatePower(float dt);
    static void UpdatePowerUnlessPaused(float dt);
    // The last projectile slot the owner may fire, null when none (0x002A11D8).
    struct Projectile;
    Projectile* AvailableProjectile();
    // Reticle states (0x002A4D08 none, 0x002A4E7C full, 0x002A4FF0
    // partial): the help text and the reticle scripts follow.
    // kReticle_Seen: a target is seen but not centred (help text: move).
    enum Reticle : uint32_t { kReticle_Seen = 1, kReticle_None = 2, kReticle_Partial = 3, kReticle_Full = 4 };
    void SetReticleNone();
    void SetReticleFull();
    void SetReticlePartial();
    // Hides every radar blip (0x002A0F5C).
    void HideBlips();
    // Turns the compass with the camera (0x002A80D0).
    void UpdateCompass();
    // Runs the binocucom script `name` from the binocucom library (or the
    // default one) in place of the previous one (0x002AA9C8).
    static void SetGadgetScript(uint32_t name);
    // Pauses or resumes every binocucom (counted, 0x002AB340).
    static void SetAllPaused(bool paused);
    // The game may pause: no binocucom is in modes 6..9 (0x002AB3E0).
    static bool AllowPause();
    // Photo power (0x002AB428) and its maximum (0x002AB5F8).
    static void SetPower(float power);
    static void SetPowerMax(float power);
    // Power to take a photo: always without a power maximum, else any power
    // left (0x0074E780).
    static bool HasPower();
    static float Power();
    // Activation without power plays the "no power" script (0x002ABEB8).
    static void PlayNoPowerScript();

    // One scanned object (0x0C bytes).
    struct ScanObject {
        ape::ApeRefCounted* object = nullptr;   // +0x00 (one reference held)
        uint32_t material = 0;                  // +0x04 vision material name (0 for none)
        uint32_t materialIndex = 0;             // +0x08 index into visionMaterials
    };
    struct Projectile {
        entity::EntityDef* def = nullptr;       // +0x00 projectile definition (def flag 0x2000)
        float reloadTime = 0.0f;                // +0x04
        int32_t ability = -1;                   // +0x08
        ape::world::ApeObj* icon = nullptr;     // +0x0C icon object in the geometry
    };

    ape::ApeTSortedMap<bool> savedVisibility;   // 0x18 geometry objects' visibility by name while paused
    ape::world::ApeObj* geometry = nullptr;     // 0x30 the binocucom model (desc hash14)
    anim::AnimController* geometryAnim = nullptr;   // 0x34
    ape::world::ApeObj* photoGeometry = nullptr;    // 0x38 3DPhotoAnimGeo
    anim::AnimController* photoAnim = nullptr;      // 0x3C
    ape::world::ApeObj* staticGeometry = nullptr;   // 0x40 DBStatic
    hud::HudModelSlot modelSlots[2];            // 0x44 drawn on the IGC actor materials
    uint32_t inGameShowScript = 0;              // 0x74
    uint32_t cinematicShowScript = 0;           // 0x78
    uint32_t tutorialShowScript = 0;            // 0x7C
    uint32_t showLCharScript = 0;               // 0x80
    uint32_t showRCharScript = 0;               // 0x84
    uint32_t inGameHideScript = 0;              // 0x88
    uint32_t cinematicHideScript = 0;           // 0x8C
    uint32_t tutorialHideScript = 0;            // 0x90
    uint32_t showStaticScript = 0;              // 0x94
    uint32_t staticScript = 0;                  // 0x98
    uint32_t alertScript = 0;                   // 0x9C
    uint32_t fullReticleScript = 0;             // 0xA0
    uint32_t partialReticleScript = 0;          // 0xA4
    uint32_t centeredNGReticleScript = 0;       // 0xA8
    ape::ApeGuiObject* subtitle = nullptr;      // 0xB0 "InGame.Binoccucom01Subtitle.Subtitle*"
    float field_B4 = -5.0f;                     // 0xB4
    ape::ApeGuiObject* subtitleText = nullptr;  // 0xB8 "Clip.Spacing.text" (a text object, type 100)
    ape::ApeAnimScriptInstance* scripts[5] = {};    // 0xBC 0: alert (meter variant), 1: show/hide
    agl::AglMaterial* meterMaterial = nullptr;      // 0xD0
    agl::AglMaterial* reticleMaterial = nullptr;    // 0xD4
    agl::AglMaterial* compassMaterial = nullptr;    // 0xD8
    uint32_t anims[6] = {};                     // 0xDC intro/idle/outro, in game and IGC
    uint32_t flags = 0;                         // 0xF4 Flags
    camera::BinocucomCameraMode* cameraMode = nullptr;   // 0xF8 the view pushed on the game camera
    // 0xFC object the owner is moved to when the view opens (then forgotten).
    // NOTE: set outside the ported code.
    ape::world::ApeObj* viewPoint = nullptr;
    float field_100 = 5.0f;                     // 0x100
    float field_104 = 52.0f;                    // 0x104
    char subtitleBuffer[0x80] = {};             // 0x108
    uint32_t subtitleHash = 0;                  // 0x188
    float subtitleTime = 0.0f;                  // 0x18C
    float field_190 = 0.0f;                     // 0x190 subtitle line spacing
    bool subtitlePending = false;               // 0x198 bit 30
    bool subtitleShown = false;                 // 0x198 bit 31
    uint32_t subtitle19C = 0;                   // 0x19C
    uint32_t subtitle1A0 = 0;                   // 0x1A0
    audio::SoundRequest* subtitleSound = nullptr;   // 0x1A4 (one reference held)
    // 0x1A8 entity a photo is taken of (its name goes to photoTargetName).
    // NOTE: set outside the ported code.
    entity::Entity* photoTarget = nullptr;
    // 0x1B0 the photo marker the view is aimed at (SelectPhotoTarget):
    // texts[1] goes on the reticle title, texts[2] on the photo title.
    goals::GoalMarker photoMarker;
    // 0x230 the best scoring photo marker in range, aimed at or not.
    goals::GoalMarker nearestMarker;
    float photoTime = 0.0f;                     // 0x220 how long a taken photo stays up
    ape::ApeGuiObject* uiParentGroup = nullptr; // 0x2B0
    ape::ApeGuiObject* fullReticle = nullptr;   // 0x2B4
    ape::ApeGuiObject* partialReticle = nullptr;    // 0x2B8
    ape::ApeGuiObject* ngReticle = nullptr;     // 0x2BC
    ape::ApeGuiObject* reticleTitle = nullptr;  // 0x2C0 (text, type 3)
    ape::ApeGuiObject* photoParentGroup = nullptr;  // 0x2C4
    ape::ApeGuiObject* photoImage = nullptr;    // 0x2C8 (image, type 1)
    ape::ApeGuiObject* photoTitle = nullptr;    // 0x2CC (text)
    ape::ApeGuiObject* photoDate = nullptr;     // 0x2D0 (text)
    // 0x2D4: target list rows (four groups of four): text, check box and
    // check mark objects. Only the first row's objects are looked up.
    ape::ApeGuiObject* targetText[16] = {};     // 0x2D4 (text)
    ape::ApeGuiObject* checkMark[16] = {};      // 0x314
    ape::ApeGuiObject* checkBox[16] = {};       // 0x354
    uint32_t photo2DStartAnim = 0;              // 0x394
    uint32_t photo2DEndAnim = 0;                // 0x398
    // 0x39C the photo GUI script started by modes 7 and 9 (photo2DStartAnim /
    // photo2DEndAnim on the photo group); owned, dropped when they end.
    ape::GuiScriptPlayer* photoJob = nullptr;
    float photoTimer = 0.0f;                    // 0x3A0 counts photoTime down while the photo shows
    float photoDisplayTime = 0.0f;              // 0x3A4
    float targetTextY = 0.0f;                   // 0x3A8 rest height of the target list's text
    float checkBoxY = 0.0f;                     // 0x3AC ... check box
    float checkMarkY = 0.0f;                    // 0x3B0 ... check mark
    ape::ApeGuiObject* helpText = nullptr;      // 0x3B4 (text)
    ape::ApeGuiObject* helpTextSecondary = nullptr; // 0x3B8 (text)
    ape::world::ApeObj* bicomText = nullptr;    // 0x3BC
    float helpTextFade = 0.0f;                  // 0x3C0 the help text fades in from 0
    uint8_t helpTextAlpha = 0;                  // 0x3C4 the help text's own opacity
    uint32_t radarField8D0 = 0;                 // 0x8D0 NOTE: cleared by UpdateRadar; reader unknown
    float radarSweepAngle = 0.0f;               // 0x8D4 angle of the radar sweep (radians)
    audio::SoundName* showSound = nullptr;      // 0x8D8
    audio::SoundName* hideSound = nullptr;      // 0x8DC
    audio::SoundName* ambientSound = nullptr;   // 0x8E0
    audio::SoundName* zoomInSound = nullptr;    // 0x8E4
    audio::SoundName* zoomOutSound = nullptr;   // 0x8E8
    audio::SoundName* photoSound = nullptr;     // 0x8EC
    uint32_t photo3DAnimGeo = 0;                // 0x8F0
    uint32_t photo3DAnim = 0;                   // 0x8F4
    uint32_t ambientVoice = 0;                  // 0x8F8 audio::VoiceId of the ambient sound while open
    uint32_t voice8FC = 0;                      // 0x8FC NOTE: started outside the ported code
    uint32_t voice900 = 0;                      // 0x900 NOTE: started outside the ported code
    uint32_t photoVoice = 0;                    // 0x904
    // 0x908 framing when the photo was taken (mode 10), picking the error
    // text: 0 too far (zoom in), 1 too close (zoom out), 2 bad framing,
    // 3 nothing in view. 0x90C: time the error text stays up (1 s).
    uint32_t photoFraming = 0;
    float photoErrorTime = 0.0f;
    uint32_t photoTargetName = 0;               // 0x910 recorded as a game event once the photo is done
    int32_t pauseCount = 0;                     // 0x914
    Projectile projectiles[8];                  // 0x918
    uint32_t visionIndex = 0;                   // 0x998 0 normal, 1 thermal
    ape::ApeTArray<ScanObject> scanObjects;     // 0x99C
    BinocucomVision visions[2] = {};            // 0x9B0 normal, thermal
    BinocucomVisionMaterial visionMaterials[4] = {};   // 0x9D0
    agl::AglMaterial* visionDrawMaterials[4] = {};     // 0x9F0
    uint32_t reticle = 0;                       // 0xA00 Reticle
    uint32_t usage = 0;                         // 0xA04 0 photo, 1 shooting
    BinocucomComponent* next = nullptr;         // 0xA08 next live binocucom
    BinocucomComponent* prev = nullptr;         // 0xA0C (linked while open: 0x002A2998 / 0x002A1658)
    float field_A10 = -1.0f;                    // 0xA10 description value130
    float field_A14 = 0.0f;                     // 0xA14 description angle134
    float field_A18 = -1.0f;                    // 0xA18 description angle138
    ape::world::ApeObj* playerBlips[9] = {};    // 0xA1C "RadarBlipPlayer_%02d"
    ape::world::ApeObj* enemyBlips[12] = {};    // 0xA40 "RadarBlipEnemy_%02d"
    ape::world::ApeObj* goalBlips[12] = {};     // 0xA70 "RadarBlipGoal_%02d"
    ape::world::ApeObj* goalEdgeBlips[12] = {}; // 0xAA0 "RadarBlipGoalEdge_%02d"
    ape::world::ApeObj* bottleBlips[32] = {};   // 0xAD0 "RadarBlipBottle_%02d"
    ape::world::ApeObj* hideoutBlip = nullptr;  // 0xB50
    ape::world::ApeObj* followBlip = nullptr;   // 0xB54
    ape::world::ApeObj* safeBlip = nullptr;     // 0xB58

private:
    void ShowHelpText(const char* text);
    // A material for drawing scanned objects through the vision (0x00258D44).
    static agl::AglMaterial* CreateVisionDrawMaterial();
    // Render callbacks of world lists 8 and 6 (0x002AC1B8 / 0x002AC7CC).
    static void RenderCallback8(void* unused, BinocucomComponent* component);
    static void RenderCallback6(void* unused, BinocucomComponent* component);
    // The photo render callback of world list 11 (0x002AB76C).
    static void PhotoRenderCallback(void* unused, BinocucomComponent* component);
    // The help text lines in the world (0x002ABF18) and the radar's debug
    // lines (0x002AC1E8).
    void Render8();
    void Render6();

    // Mode changes (0x002A2998 leaves `mode`, 0x002A1658 enters `mode`).
    void LeaveMode(uint32_t mode);
    void EnterMode(uint32_t mode);
    // Sets the view's post effects up for `vision`: the thermal vision
    // effect (tint, mono, offset, scan line frequency, its two textures) is
    // switched on, bloom only for visions that ask for it; the vision draw
    // materials get the same textures and constants (0x002A1290).
    void ApplyVision(agl::AglRenderTarget* view, const BinocucomVision& vision);
    // Places a radar blip (0x002A60A0): `blip` holds the blipped entity's
    // world transform on entry and the blip's panel transform on return. Its
    // rotation turns it by the heading between the entity and `camera`;
    // with `project` set it moves onto the panel (the offset from the player
    // on the ground plane, through `toPanel`, clamped to the radar's world
    // radius) and `alpha` gets the height fade; otherwise it sits at the
    // panel's origin and `alpha` is left alone.
    void PlaceRadarBlip(ape::Matrix34& blip, float* alpha, const ape::Matrix34& camera,
                        const ape::Matrix34& toPanel, bool project) const;
    // Switches from the current mode to `mode`.
    void ChangeMode(uint32_t mode);
    // Per-frame input while viewing: zoom sounds follow the camera's zoom,
    // and in the plain view (mode 3, view type 0) the photo button takes a
    // photo (mode 6) or, when none can be taken and UsePhotoError is on,
    // shows the photo error (mode 10) (0x002A3EF8).
    void UpdateInput();
    // Mode state machine and per-frame view logic (0x002A9190), split into
    // the end of the photo (mode 9), the shown UI, the help text and the
    // subtitle line.
    void UpdateView(float dt);
    void FinishPhoto();
    void UpdateViewUi(float dt);
    void UpdateHelpText(float dt);
    void UpdateSubtitle(float dt);
    // Photo marker options (GoalMarker::flags74) choosing which reticles show.
    enum MarkerOptions : uint32_t {
        kMarker_FullReticle    = 1u << 21,
        kMarker_PartialReticle = 1u << 22,
        kMarker_NGReticle      = 1u << 23,
    };
    // Frames the photo target and places the reticles (0x002A51F0).
    void UpdateReticle();
    // The radar sweep and blips of the in-game view (0x002A6498).
    void UpdateRadar();
    // The photo checklist rows (0x002A44FC).
    void UpdateTargetList();
    // Picks the photo marker the view is aimed at and the nearest one
    // (0x002A82B8).
    void SelectPhotoTarget();
    // Hierarchy walk of the geometry (0x002D6800): records the visibility
    // of every object by name, or puts the recorded visibility back.
    struct VisibilityWalk {
        bool record = false;
        BinocucomComponent* owner = nullptr;
    };
    static bool VisitVisibility(ape::world::ApeObj* object, void* walk);
};

} // namespace components
} // namespace sly
