// openTIT - Built-in anim script commands that act on world objects.
//
// These commands are parsed by the script module but carry out their work
// through the entity, render and GUI systems. Only the data side (XML
// parsing, variable handling) is ported so far; where the effect needs a
// system outside this module the Execute() is still a TODO.
//
// Object operands are given either as a name ("object", hashed) or as a
// ready-made hash ("ObjectHash"); they name an object variable of the
// running instance.
#pragma once

#include "ape/anim/ApeAnimScript.h"
#include "ape/math/ApeMath.h"
#include "ape/xml/ApeXml.h"

namespace ape::input { class ApeInputDevice; }

namespace agl { class AglEmitProperties; class AglRenderTarget; }
namespace ape::world { class ApeObj; class ApeDef; }

namespace ape {

using input::ApeInputDevice;

// "SwapDef": give an object another definition.
class ApeAnimScriptSwapDefCommand : public ApeAnimScriptCommand {
public:
    ~ApeAnimScriptSwapDefCommand() override;
    // The object takes the definition of the "def" object (or the geometry
    // definition of that name) when both are of the same kind; geometry
    // definitions are cloned first with "CloneDef".
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    xml::XmlElement* CreateDebugElement() const override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;

private:
    uint32_t m_object = 0;
    uint32_t m_def = 0;           // "def": object variable (or geometry definition name) holding the new def
    bool m_cloneDef = false;      // "CloneDef"
};

// "SetObject": bind an object variable to another object (or one of its parts).
class ApeAnimScriptSetObjectCommand : public ApeAnimScriptCommand {
public:
    ~ApeAnimScriptSetObjectCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    xml::XmlElement* CreateDebugElement() const override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;

private:
    uint32_t m_target = 0;        // "Target"/"TargetHash": variable to set
    uint32_t m_object = 0;
    uint32_t m_part = 0;          // "part": named sub object
    // NOTE: attribute 0x6334AE6F (name unknown): look the object up in the world.
    bool m_fromWorld = false;
};

// "SpawnObject": puts a new copy of an object (or a new instance of a
// definition) into an object variable, placed at a target object (its bone
// or child "part", then its locator).
class ApeAnimScriptSpawnObjectCommand : public ApeAnimScriptCommand {
public:
    ApeAnimScriptSpawnObjectCommand() = default;
    explicit ApeAnimScriptSpawnObjectCommand(xml::XmlElement* element);
    ~ApeAnimScriptSpawnObjectCommand() override;
    // The variable's previous object is detached and dropped first.
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    xml::XmlElement* CreateDebugElement() const override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;

private:
    // A copy of the object named 'name' ("%s_clone"), or without one a new
    // instance of the geometry or emitter definition of that name
    // ("%s_inst"). Children are renamed "chNN_<name>". The source and the
    // definition found are remembered in 'sourceCache' / 'defCache'.
    static world::ApeObj* SpawnClone(ApeAnimScriptInstance* instance, uint32_t name, world::ApeObj** sourceCache,
                                     world::ApeDef** defCache, bool cloneDef, bool hideSource, bool cloneFlag20);

    uint32_t m_def = 0;           // "def"/"defHash"
    uint32_t m_object = 0;        // object variable that receives the copy
    uint32_t m_target = 0;        // "Target"/"TargetHash"
    uint32_t m_part = 0;          // "part"
    uint32_t m_locator = 0;       // "Locator"/0xABA3F684
    // NOTE: neither cache holds a reference; the console only drops the
    // definition once its reference count reads zero.
    world::ApeObj* m_sourceCache = nullptr;    // 0x20
    world::ApeDef* m_defCache = nullptr;       // 0x24
    bool m_cloneDef = false;      // "CloneDef"
    bool m_hideDef = false;       // "HideDef": the source object is hidden
    bool m_translationOnly = false; // "TranslationOnly"
    bool m_inheritScale = false;  // "InheritScale"
    bool m_flag11605B48 = false;  // NOTE: name unknown; clone flag 0x20
    uint8_t m_visible = 2;        // "visible": 0/1, 2 = keep the def's setting
};

// "SetVisible".
class ApeAnimScriptSetVisibleCommand : public ApeAnimScriptCommand {
public:
    ~ApeAnimScriptSetVisibleCommand() override;
    // A material variable switches its material's draw flag, a GUI variable
    // its node; anything else is a world object (or one of its parts) that
    // is shown or hidden, its children too with the flag.
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    xml::XmlElement* CreateDebugElement() const override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;

private:
    uint32_t m_object = 0;
    uint32_t m_part = 0;          // "part"
    bool m_visible = false;       // "visible"
    bool m_flagF5897C08 = false;  // NOTE: name unknown (also used by other commands); the children follow
    bool m_fromWorld = false;     // attribute 0x6334AE6F
    bool m_setDirty = false;      // "SetDirty"
};

// "SetFOV": camera field of view.
class ApeAnimScriptSetFovCommand : public ApeAnimScriptCommand {
public:
    ~ApeAnimScriptSetFovCommand() override;
    xml::XmlElement* CreateDebugElement() const override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;

private:
    uint32_t m_object = 0;
    float m_fov = 0.0f;           // "FOV"
};

// Command 0x17CD0663 (name unknown): toggles an occlusion plane.
class ApeAnimScriptOcclusionPlaneCommand : public ApeAnimScriptCommand {
public:
    ~ApeAnimScriptOcclusionPlaneCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    xml::XmlElement* CreateDebugElement() const override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;

private:
    uint32_t m_plane = 0;         // "occlPlane" (or int 0x3F4EC4AD)
    bool m_active = false;        // "active"
};

// Command 0xCE800E6C (name unknown): enables or disables an object.
class ApeAnimScriptEnableObjectCommand : public ApeAnimScriptCommand {
public:
    ~ApeAnimScriptEnableObjectCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    // Switches the emission of `object`'s particle emitter (and of its
    // children's with the flag).
    void Apply(ApeRefCounted* object, bool enabled) const;
    xml::XmlElement* CreateDebugElement() const override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;

private:
    uint32_t m_object = 0;
    bool m_enabled = false;       // "enabled"
    bool m_flagF5897C08 = false;
};

// Command 0x2EAE8975 (name unknown): drives an object from a variable at a rate.
class ApeAnimScriptObjectRateCommand : public ApeAnimScriptCommand {
public:
    ~ApeAnimScriptObjectRateCommand() override;
    // Sets the emission rate of the object's particle emitter (children's
    // too with the flag), from the float variable when one is named.
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    xml::XmlElement* CreateDebugElement() const override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;

private:
    uint32_t m_object = 0;
    float m_rate = 0.0f;          // "rate"
    uint32_t m_var = 0;           // "var"
    bool m_flagF5897C08 = false;
    bool m_fromWorld = false;     // attribute 0x6334AE6F
};

// "SetDeflector".
class ApeAnimScriptSetDeflectorCommand : public ApeAnimScriptCommand {
public:
    ~ApeAnimScriptSetDeflectorCommand() override;
    // Gives an emitter's particles a single horizontal collision plane
    // `PlaneDist` above the emitter (with the given bounce).
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    xml::XmlElement* CreateDebugElement() const override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;

private:
    uint32_t m_object = 0;
    float m_planeDist = 0.0f;     // "PlaneDist"
    float m_bounce = 1.0f;        // "bounce"
};

// "Rumble": pad vibration.
class ApeAnimScriptRumbleCommand : public ApeAnimScriptCommand {
public:
    ~ApeAnimScriptRumbleCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    xml::XmlElement* CreateDebugElement() const override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;

private:
    uint32_t m_controller = 0;    // "controller": controller variable
    float m_amplitude = 0.0f;     // "Amplitude"
    float m_decay = 0.0f;         // "Decay"
};

// "SetColor": tint an object or one of its materials.
class ApeAnimScriptSetColorCommand : public ApeAnimScriptCommand {
public:
    ApeAnimScriptSetColorCommand() = default;
    explicit ApeAnimScriptSetColorCommand(xml::XmlElement* element);
    ~ApeAnimScriptSetColorCommand() override;
    xml::XmlElement* CreateDebugElement() const override;
    // Refreshes the command's colour from the channel variables that are
    // set, then writes it into `color` (or adds it, with "add").
    void ApplyColor(ApeAnimScriptInstance* instance, uint8_t color[4]);
    // Tints a GUI node, a material, a light (RGB) or a geometry instance:
    // the named material of its meshes when there is one, else the
    // instance colour.
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;

private:
    uint32_t m_object = 0;        // "object"/"ObjectHash"
    uint32_t m_material = 0;      // "Material"/"materialHash"
    uint8_t m_color[4] = {0xFF, 0xFF, 0xFF, 0xFF}; // "Color"
    bool m_add = false;           // "add"
    uint32_t m_colorVar[4] = {};  // per-channel variables (hashes 0x28162B, 0x281620, 0x28161B, 0x28161A)
};

// "EnableProcAnim".
class ApeAnimScriptEnableProcAnimCommand : public ApeAnimScriptCommand {
public:
    ~ApeAnimScriptEnableProcAnimCommand() override;
    // Restarts (ResetTime) and pauses or resumes ("enable") the object's
    // procedural animation.
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    xml::XmlElement* CreateDebugElement() const override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;

private:
    uint32_t m_object = 0;
    bool m_flag54FEB607 = false;  // NOTE: name unknown
    bool m_enable = false;        // "enable"
    bool m_hasEnable = false;     // "enable" was given
    bool m_resetTime = false;     // "ResetTime"
};

// "SetScale".
class ApeAnimScriptSetScaleCommand : public ApeAnimScriptCommand {
public:
    ~ApeAnimScriptSetScaleCommand() override;
    xml::XmlElement* CreateDebugElement() const override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;

private:
    uint32_t m_object = 0;
    Vec3 m_scale = {1.0f, 1.0f, 1.0f, 0.0f};  // "Scale" (vec3 or uniform float)
    bool m_flagF5897C08 = true;
};

// "SetMatrixVar": copy an object's world transform into a matrix variable.
class ApeAnimScriptSetMatrixVarCommand : public ApeAnimScriptCommand {
public:
    ~ApeAnimScriptSetMatrixVarCommand() override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    xml::XmlElement* CreateDebugElement() const override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;

private:
    uint32_t m_variable = 0;      // "variable"
    uint32_t m_object = 0;        // "object"
};

// "InterpScale": scale an object from one value to another over time.
class ApeAnimScriptInterpScaleCommand : public ApeAnimScriptCommand {
public:
    ApeAnimScriptInterpScaleCommand() = default;
    explicit ApeAnimScriptInterpScaleCommand(xml::XmlElement* element);
    ~ApeAnimScriptInterpScaleCommand() override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;
    // Scales the geometry instance of an object variable from `From` to
    // `To` over the duration, by the time spent in the current state.
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;

private:
    uint32_t m_object = 0;
    Vec3 m_from = {1.0f, 1.0f, 1.0f, 0.0f};  // "From"
    uint32_t m_fromVar = 0;                  // "FromVar"
    Vec3 m_to = {1.0f, 1.0f, 1.0f, 0.0f};    // "To"
    uint32_t m_toVar = 0;                    // "ToVar"
    float m_duration = 0.0f;                 // "Duration"
    uint32_t m_durationVar = 0;              // "DurationVar"
};

// "CreateProcAnim".
class ApeAnimScriptCreateProcAnimCommand : public ApeAnimScriptCommand {
public:
    ~ApeAnimScriptCreateProcAnimCommand() override;
    // Rebuilds the procedural animations of the object's hierarchy and sets
    // their paused flag to the command's flag.
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    xml::XmlElement* CreateDebugElement() const override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;

private:
    uint32_t m_object = 0;
    bool m_flag71B29C0F = false;  // NOTE: name unknown
};

// "PlayGuiScript".
class ApeAnimScriptPlayGuiScriptCommand : public ApeAnimScriptCommand {
public:
    ~ApeAnimScriptPlayGuiScriptCommand() override;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;

private:
    uint32_t m_script = 0;        // "script"
    uint32_t m_object = 0;        // "object": GUI variable
};

// "AttachObject": parents an object to another one (optionally at a part
// or locator, with an offset and rotation, or at a matrix variable).
class ApeAnimScriptAttachObjectCommand : public ApeAnimScriptCommand {
public:
    ApeAnimScriptAttachObjectCommand();
    explicit ApeAnimScriptAttachObjectCommand(xml::XmlElement* element);
    // Attaches the object to the target's bone named by the part (or the
    // object of that name in the target's hierarchy), placed by the offset
    // (or the matrix variable) composed with the target's locator.
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    // @func 0x004C3604 ApeAnimScriptAttachObjectCommand::~ApeAnimScriptAttachObjectCommand
    // @func 0x004C3614 ApeAnimScriptAttachObjectCommand::~ApeAnimScriptAttachObjectCommand (deleting)
    ~ApeAnimScriptAttachObjectCommand() override = default;
    // @func 0x004C3DB4 ApeAnimScriptAttachObjectCommand::CreateDebugElement
    xml::XmlElement* CreateDebugElement() const override { return nullptr; }
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;

private:
    uint32_t m_object = 0;        // +0x0C "object" (hash) / "ObjectHash" (int)
    uint32_t m_target = 0;        // +0x10 "target" / "TargetHash"
    uint32_t m_locator = 0;       // +0x14 "locator" / "LocatorHash"
    uint32_t m_part = 0;          // +0x18 "part": bone (or sub object) of the target
    // +0x1C NOTE: hash attribute 0xFB888634, name unknown: an int variable
    // that supplies the part.
    uint32_t m_field_1C = 0;
    uint32_t m_matrixVar = 0;     // +0x20 "matrix": matrix variable used as the offset
    float m_rotation[3] = {};     // +0x24 "rotX/Y/Z" (radians unless a matrix variable is given)
    float m_offset[3] = {};       // +0x30 "posX/Y/Z" (only without a matrix variable)
    float m_world[3] = {};        // +0x40 "worldX/Y/Z"
    // Flag byte +0x3C.
    bool m_flag72C27306 = true;   // bit 7 NOTE: name unknown (default on)
    bool m_flagE48AEDBD = false;  // bit 6 NOTE: name unknown; sets the object's transform flag 0x10
    bool m_flagFF40848E = false;  // bit 5 NOTE: name unknown
    bool m_flag96423570 = false;  // bit 4 NOTE: name unknown; sets transform flag 0x08
    bool m_inheritScale = false;  // bit 3 "inheritscale" (transform flag 0x04)
    bool m_hasWorldX = false;     // bit 2 "worldX" given
    bool m_hasWorldY = false;      // bit 1
    bool m_hasWorldZ = false;      // bit 0
    // Flag byte +0x3D.
    bool m_flag7631EAF5 = false;  // bit 7 NOTE: name unknown
    bool m_hasMatrixVar = false;  // bit 6 "matrix" given
};

// "MoveObject": places an object relative to a target or a matrix
// variable, with a fixed offset or one read from variables.
class ApeAnimScriptMoveObjectCommand : public ApeAnimScriptCommand {
public:
    ApeAnimScriptMoveObjectCommand() = default;
    explicit ApeAnimScriptMoveObjectCommand(xml::XmlElement* element);
    // Moves a world object (its local transform; only the position with
    // the 0xE48AEDBD flag) or a GUI node.
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    // Refreshes the offset from its variables, then changes `transform`
    // (the object's current local transform): it becomes the target's
    // local transform, the matrix variable (without scale) or takes the
    // offset's position/rotation; "local" composes the offset (or the
    // matrix variable) with it instead.
    void BuildTransform(ApeAnimScriptInstance* instance, Matrix34& transform);
    // @func 0x004C4D48 ApeAnimScriptMoveObjectCommand::~ApeAnimScriptMoveObjectCommand
    // @func 0x004C4D58 ApeAnimScriptMoveObjectCommand::~ApeAnimScriptMoveObjectCommand (deleting)
    ~ApeAnimScriptMoveObjectCommand() override = default;
    // @func 0x004C5BA0 ApeAnimScriptMoveObjectCommand::CreateDebugElement
    xml::XmlElement* CreateDebugElement() const override { return nullptr; }
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;

private:
    uint32_t m_matrixVar = 0;     // +0x0C "matrix"
    uint32_t m_object = 0;        // +0x10 "object" / "ObjectHash"
    uint32_t m_target = 0;        // +0x14 "target"
    Matrix34 m_offset{};          // +0x20 rotation from rotX/Y/Z, translation from posX/Y/Z
    bool m_local = false;         // +0x60 "local"
    bool m_flagE48AEDBD = false;  // +0x61 NOTE: name unknown (also used by AttachObject); only the position moves
    bool m_hasPosition = false;   // +0x62 posX/Y/Z or a varpos/varrot variable given
    bool m_hasRotation = false;   // +0x63 rotX/Y/Z given
    bool m_hasTarget = false;     // +0x64
    uint32_t m_posVars[3] = {};   // +0x68 "varposX/Y/Z": float variables
    uint32_t m_rotVars[3] = {};   // +0x74 "varrotX/Y/Z"
    bool m_hasMatrixVar = false;  // +0x80
    float m_rotation[3] = {};     // +0x90 degrees (defaults of the rotation variables)
    float m_position[3] = {};     // +0xA0 (defaults of the position variables)
};

// "SetPostProc": changes a post-processing effect of the anim script view
// (FxType Bloom, DoF, Blur, RadialBlur, Desaturation or ScreenWarp). Every
// number can also name a time function variable that supplies it.
class ApeAnimScriptSetPostProcCommand : public ApeAnimScriptCommand {
public:
    enum FxType : int32_t {
        kFx_Bloom = 1, kFx_DoF = 2, kFx_Blur = 3, kFx_RadialBlur = 4, kFx_Desaturation = 5,
        kFx_ScreenWarp = 6, kFx_None = 8,
    };

    ApeAnimScriptSetPostProcCommand();
    explicit ApeAnimScriptSetPostProcCommand(xml::XmlElement* element);
    // @func 0x004CDC34 ApeAnimScriptSetPostProcCommand::~ApeAnimScriptSetPostProcCommand
    // @func 0x004CDC44 ApeAnimScriptSetPostProcCommand::~ApeAnimScriptSetPostProcCommand (deleting)
    ~ApeAnimScriptSetPostProcCommand() override = default;
    ApeAnimScriptCommand* Create(xml::XmlElement* element) const override;
    void Execute(ApeAnimScriptInstance* instance, ApeAnimScriptState* state) override;
    // The command has its own (empty) debug element slot.
    // @func 0x00794520 ApeAnimScriptSetPostProcCommand::CreateDebugElement
    xml::XmlElement* CreateDebugElement() const override { return nullptr; }

private:
    // The effect-specific parts of Execute.
    void ApplyBloom(ApeAnimScriptInstance* instance);
    void ApplyRadialBlur(ApeAnimScriptInstance* instance);
    void ApplyDesaturation(ApeAnimScriptInstance* instance);
    void ApplyScreenWarp(ApeAnimScriptInstance* instance);
    // Value of a time function variable, or `value` itself.
    float Resolve(ApeAnimScriptInstance* instance, uint32_t var, float& value) const;

    uint32_t m_object = 0;            // +0x0C "object" / "ObjectHash"
    int32_t m_fxType = kFx_None;      // +0x10 "FxType"
    bool m_enable = false;            // +0x14 "enable"
    float m_intensity = -1.0f;        // +0x18
    uint32_t m_intensityVar = 0;      // +0x1C
    int32_t m_passes = 7;             // +0x20 "numberOfPasses" (7: keep)
    float m_tint[4] = {-1.0f, -1.0f, -1.0f, -1.0f};   // +0x24 tintR..tintA
    uint32_t m_tintVar[4] = {};       // +0x34
    xml::Color8 m_tintColor{0, 0, 0, 0};        // +0x44 "tint"
    float m_threshold[3] = {-1.0f, -1.0f, -1.0f};    // +0x48 thresholdR..B
    uint32_t m_thresholdVar[3] = {};  // +0x54
    xml::Color8 m_thresholdColor{0, 0, 0, 0};    // +0x60 "threshold"
    float m_startingDistance = -1.0f; // +0x64
    uint32_t m_startingDistanceVar = 0;   // +0x68
    int32_t m_times = 0xFF;           // +0x6C
    float m_uvIncrement = 0.0f;       // +0x70
    float m_alphaStart = -1.0f;       // +0x74
    uint32_t m_timesVar = 0;          // +0x78
    uint32_t m_uvIncrementVar = 0;    // +0x7C
    uint32_t m_alphaStartVar = 0;     // +0x80
    int32_t m_gridDim[2] = {};        // +0x84 gridDimX / gridDimY
    float m_amplitude[2] = {-1.0f, -1.0f};   // +0x8C
    float m_frequency[2] = {-1.0f, -1.0f};   // +0x94
    uint32_t m_amplitudeVar[2] = {};  // +0x9C
    uint32_t m_frequencyVar[2] = {};  // +0xA4
    xml::Color8 m_color{0, 0, 0, 0};  // +0xAC attribute 0x911282D5
    uint32_t m_srcBlend = 0;          // +0xB0 "SrcBlend" (GL blend factor)
    uint32_t m_dstBlend = 0;          // +0xB4 "DestBlend"
    bool m_flagB8 = false;            // +0xB8 attribute 0xBB15F792 NOTE: name unknown
    uint8_t m_desatType = 4;          // +0xB9 "Type": monochrome 0, negative 1, solid 2
    int32_t m_blendMode = 1;          // +0xBC "blendMode": opaque 0, blend 2, additive 3, subtractive 4
};

// Hooks into the entity system used by the commands above.
struct AnimScriptObjectHooks {
    // Sub object `partHash` of `object` (borrowed) or null.
    ApeRefCounted* (*findPart)(ApeRefCounted* object, uint32_t partHash) = nullptr;
    // World transform of `object`; false if it has none.
    bool (*getWorldTransform)(ApeRefCounted* object, Matrix34& out) = nullptr;
    // Object SetMatrixVar uses when no variable names one: the level's point
    // instance of that name.
    ApeRefCounted* (*findPointInstance)(uint32_t nameHash) = nullptr;
    // Field of view of a camera instance (ApeObj type 0x0B, +0x154); false
    // for any other object.
    bool (*setCameraFov)(ApeRefCounted* object, float fov) = nullptr;
    // ApeObj::SetScale of a world object.
    void (*setObjectScale)(ApeRefCounted* object, const Vec3& scale, bool recurse) = nullptr;
    // Scale of a GUI object (its virtual SetScale).
    void (*setGuiScale)(void* guiObject, const Vec3& scale) = nullptr;
    // The world object behind an object operand (null for others).
    world::ApeObj* (*asWorldObject)(ApeRefCounted* object) = nullptr;
    // Hierarchy of a world object: first child / next sibling (ApeObj
    // +0x110 / +0x10C), not counted.
    ApeRefCounted* (*firstChild)(ApeRefCounted* object) = nullptr;
    ApeRefCounted* (*nextSibling)(ApeRefCounted* object) = nullptr;
    // Particle emitter properties of an emitter instance (ApeObj type 10:
    // its definition's particle definition, +0xD0 -> +0x70), else null.
    agl::AglEmitProperties* (*emitterProperties)(ApeRefCounted* object) = nullptr;
    // View whose post-processing SetPostProc changes (the console global
    // 0x00F65FF4).
    agl::AglRenderTarget* postProcView = nullptr;
    // Pad Rumble uses when its controller operand is not a controller
    // variable (the console global 0x00F65FF8; its writer was not found).
    ApeInputDevice* defaultRumbleDevice = nullptr;
};
AnimScriptObjectHooks& GetAnimScriptObjectHooks();

// Reads an object operand: "object" as a name, else "ObjectHash" as an int.
uint32_t ReadObjectOperand(xml::XmlElement* element);

} // namespace ape
