# sly/components notes (range 0x00250000-0x002E0000)

Work log, oldest entries first: the "TODO", "stub" and "not ported" remarks below were true when written; that work is finished.

## Contents
* `ComponentDescs.*`: the XML component description parsers selected by element name from
  the table at 0x00AD4000 (dispatcher 0x00250190). Done: PHYSICS, Anim, ContextualMarker,
  ControlAI, AnimMap, ProcAnim, IK, FacePlayer, RadarBlip, Buoyancy, OffscreenMarker,
  SimplePhysics, JumpRope, AeSpline, tracker, Vortex, Scoring, SystemCracker, MagNet,
  SpeedBoost, WallClimb, BallRoll, MonsterCloset, DamageSequence, Mover, Combat, Interact,
  targeting, ProcEyes, FX, Wheelchair, Radar, Receptacle.
* `IKSolverDefs.*`: the IK file's solver definitions (JointTwo/JointThree/LookAt/Foot) and
  their four registries, plus the file-level parser 0x00292F00.
* `ComponentDescs2.*`: Projector (+ its part-source helper 0x00288C3C), CustomModel, Weapon,
  Binocucom, Shooting, the null parser of element 0xCE95B536 (0x0028363C) and the element
  dispatcher 0x00250190 (`ParseComponentDesc`, table 0x00AD4000 as a static array).
* `InventoryDescs.*`: inventory group file (0x00266C3C), group/slot parser (0x002650D8, the
  two slot classes 0x00B1BEA0 entity / 0x00B1BEC8 loot table with their accessors
  0x00264D70..0x00264F58), item parser (0x00265D60), the <Inventory> description (0x002666C0)
  and its priority insert (0x00266570); registries 0x0105BE04/18/30 as function-local statics.
* `ComponentTuning.*`: the module's static initialiser 0x002D6A40 (303 tuning variables,
  extracted from the disassembly; the registries it also constructs live with their users).
* `Components.*`: the component base (`entity::EntityComponent` ctor 0x00250298 / dtor
  0x00250384 + base copy 0x002505A0 / deleting 0x00250480, live registry 0x01056F1C) and the
  simple component classes: ControlAI (0x00B1C1B8), type-0x23 control (0x00B1C518, read as
  ControlExt), AnimMap (0x00B1C628), IK (0x00B1C7E0, ctor 0x0025E960), RadarBlip
  (0x00B1C930), Vortex (0x00B1CBB8), Scoring (0x00B1CC80), Mover (0x00B1CED0, ctor
  0x00258008), Inventory (0x00B1BF00, ctor 0x0025E7E4, dtor 0x0026694C; Update 0x00267058 and
  the spawn helpers 0x0026621C.. are not ported). The simple classes' destructors are
  byte-identical copies of the base destructor, each tagged
  on its own class.
* `ComponentHooks.*`: TODO stubs for calls out of this directory (level physics world).
* `sly/entity/Entity.h`: `ComponentDesc` gained the registering constructor and the
  scope byte (+0x10) the parsers fill in.

## Attribute names
Attribute and element hashes are `HashNameNoCase` of the name; names were recovered by
hashing the executable's strings and word pairs. Hashes with no match keep a
`NOTE: name unknown` constant.

## Uncertain / notes (agent3 pass)
* The dispatcher table points ControlPlayer/ControlNet/ControlExt at the dispatcher itself
  (it would recurse forever on the console); the port returns null for them.
* Inventory attribute names are mostly unknown (hashes kept). Loot chance defaults to 0.0
  (the parser overwrites the constructor's 0.5). `InventoryLootSlotDesc::GetRotation` with no
  entry returns a zero quaternion like the console.
* Weapon: the console does not bound the <Part> count (six slots); the port stops at six. The
  "LaunchAngle" default (45) stays in degrees when the attribute is missing (console bug).
* Shooting: four angle defaults are pi/4 used as degrees; one attribute (0xE9ED1023) is read
  twice into two fields.
* Binocucom attribute names follow the tuning names (without "Default"); the projectile list is
  not bounded on the console (eight slots).
* `ComponentTuning.cpp` registers "UI.Binocucom.Radar.EnemyColor" twice, like the console.
* Components: the per-class slot-4 empty overrides (0x00288970 AnimMap, 0x00293934 IK) and
  the shared empty slot 8 (0x00264D6C) are not tagged (meaning unknown).

## Not done
* BossGrizz description (0x00063D54 parser, 0x00062824 ctor, 0x000632A8 body, 0x00062E20
  action list helper): a pattern-boss action table (types from 0x00F557FC).
* The component factory 0x002635E8 (done, round 7) and the remaining
  component classes (Physics 0x00261FE0, Targeting, Anim, Combat, ContextualMarker, ProcAnim,
  ProcEyes, FX, FacePlayer, CustomModel, Projector, Weapon, Inventory runtime 0x0026621C..
  0x00267FE0, Radar, Binocucom, Interact, Receptacle, Wheelchair, AeSpline, JumpRope,
  Buoyancy, SimplePhysics, OffscreenMarker, Shooting, tracker, SystemCracker, MagNet,
  SpeedBoost, MonsterCloset, BallRoll, WallClimb, DamageSequence and the control family).
  MagNet/SpeedBoost embed an interface object (vtable 0x00B1CD24, base dtor 0x0048F6B0);
  AeSpline unregisters a game-world listener in its destructor (0x0046B7A4).
* Description destructors (0x0076xxxx, plus 0x00738DB0/0x0074EC00/0x0074EC44/0x00749668)
  and the inventory slot defaults are in `ComponentDescDtors.cpp`.

## Fifth pass (agent3)
* New classes: OffscreenMarker, Tracker, SystemCracker, MagNet/SpeedBoost (PulseField.*),
  DamageSequence, ContextualMarker. Their constructors are built inline by the factory
  (0x002635E8, still TODO) and tagged at the factory's helper addresses where one exists.
* Component virtual slot 8 (`EntityComponent::RenderInstance`, default 0x00264D6C) is called
  for components in the instance render list (kList_C, `entity::AddToInstanceRenderList`,
  0x000D6614); ContextualMarker's override (0x0027BE38) is TODO.
* Factory types 5, 7-13 have no XML parser: control components created by code. Types 8, 10
  and 12 embed a `StateMachine` at +0x50 (vtables 0x00B1C2A8/0x00B1C378/0x00B1C444) whose
  handlers drive scripted movement (move to point, follow spline); not ported (vector code
  and Havok character calls).
* ComponentHooks gained HUD, marker colour, material, listener group and geometry hooks
  (`MarkerGeometry`, `EntityFindLocator` are stubs).
* Engine colour table 0x01164CA0: white, transparent, black, red (0xCAC), green (0xCB0),
  blue (0xCB4), purple (0xCB8), orange (0xCBC), grey (0xCC0), yellow (0xCC4), pink (0xCC8),
  cyan (0xCCC).

## Later pass (agent3)
* `MonsterCloset.*`: the MonsterCloset component and its spawn slots (mine projectiles fired
  from the owner's weapon towards a point instance; turret owners aim first). Projectile
  spawning (0x000EDE30), weapon muzzle (0x00250F40), point instances and turret aiming are hooks.
* `ControlComponents.*`: control input record (`ControlComponent::Input`: stick, world move,
  magnitude, two-bit action states), base update 0x0027C290, the action -> pad button tables of
  the player (type 5), vehicle (9) and radar (11) controllers, the scripted controllers 8/10/12
  (state machine embedded at +0x50; the per-state handlers are TODO). `ControlSlot16` is now
  `ButtonForAction`. The pad controllers' Update functions (0x0027C478, 0x0027E508, 0x0027FCB8)
  are TODO (vector code / bad instruction data).

## FacePlayer (agent3)
* `FacePlayer.*`: component type 0x16 (vtable 0x00B1C730): ctor 0x0025C090, PostUpdate
  0x0028F588, SetOption 0x00290190, ResetFacing 0x00290084, ApplyToPart 0x002901E0 and its
  world callback 0x002908EC. The six anim script state hashes it sets while turning are unnamed.
  The forward default 0x01164B70 is assumed (0,0,1). When the stepped facing degenerates the
  console fills all three components with the old z (kept).

## agent3, fifth pass
* `ReceptacleComponent.*` (type 0x1C, the "carry" component): constructor, destructors,
  CanAccept, FreeSlot, NextSlotPosition, Holds. Insert 0x002B9454, Remove 0x002B99C0 and the
  glide Update 0x002B8A80 are TODO (rigid body mass helpers 0x001FB178/0x001FB1C8, body calls
  0x007EE08C, vector code). The slot "rot" is handed to AttachTransform as a quaternion with an
  undefined w (console bug, w = 0 here).
* `CombatDefs.*`: <Combat> reactions (0x00273E90/0x002741F4, dtors 0x00274144/0x0027418C),
  LoadCombatDefs 0x00274CDC (the <Attack> parser 0x00273088 is TODO), shooting attacks
  (0x002C0EA4, dtors 0x002C0DB8/0x002C0E14) and LoadShootingDefs 0x002C9D0C.
* `DeferredReleases.*`: the one-frame-late release table 0x010573A8 (flush 0x0026F798, reset
  0x0026F8D4). The code that queues into it is not identified.
* The loaders of entity file elements 0xE452FC60 / 0x1F7B9E20 (0x002AD4F4 / 0x002AF5F0) read
  nothing.

## agent3, sixth pass
* `CustomModel.*` (type 0x15): the costume models picked in the profile (costume choices,
  `PlayerProgress::costume`), cloned from a placed instance or made from the geometry
  definition, posed like the owner every frame (world callback list 2).
* `CombatComponent.*` (type 3): constructor (attack/reaction registry lookups), destructor,
  state block, attack slot table (0x00276978), mode requests (0x00276558), ResetState (slot 4,
  0x002766A8), the hit volume list (+0x90, count in field_28 bits 7-10: 0x00275030 /
  0x0027B530) and FindFinishableTarget (0x00279158). field_88/field_8C are the attack and the
  hit reaction being played. Update 0x002794F0 and the attack's hit test 0x00278830 (Havok
  shape casts through 0x00277C90) are TODO. The deferred-switch global 0x0105BC20 has no known
  writer.
* `SimplePhysics.*` (type 0x1F): constructor (capsule phantom + hk::CharacterProxy), destructor, state, centre
  offset; the constructor 0x00256FD0 builds Havok objects and is not ported, so the factory
  still returns null for the type.
* `InteractionComponent::Stop` (0x002B7704): user at +0x40.

## agent3, seventh pass
* `FxComponent.*` (type 0x17, vtable 0x00B1C788): the "mode" functions first put on the
  combat component (0x00276558 SetMode, 0x00275110 ApplyMode) belong to this class. Modes:
  0 none, 1 cloak, 2-5 electricity/fire/poison/ice, 6 glow, 7 slow time, 8 own geometry.
  The old "animation driver" hooks are now `entity::FxCurrentMode` / `entity::FxSetMode`.
  ApplyMode 0x00275110 is still TODO.
* `TargetingComponent.*` (type 1): target list, players/pending candidates, aim frame,
  range and next-target cycling. Update 0x00271530 is TODO beyond the simple mode.
* `CombatDefs.*`: `CombatAttack` (<Attack> parser 0x00273088, ctor 0x00271DA8), upgrade
  resolution and the hit volume test.
* `WheelchairComponent.*` (type 0x24): arm users/values and modes; the constructor
  0x00254CA0 is TODO, so the factory does not build it.
* Inventory: held items/slots, visibility/alpha/time scale passed to the held entities,
  pickpocket records.
* Not started: weapon/skin component (type 0x13, ctor 0x0025DE10, 0x520 bytes; hooks in
  VehicleHooks.h), the targeting gadget (0x0029F5D8-0x0029F760, script stubs
  GadgetSetActiveDuration/RefreshDuration), the class at 0x002A6000-0x002ACAB8 (global
  0x00F64A58).

## agent3, eighth pass
* `TargetingComponent::Update` (0x00271530): simple mode (players), raycast mode (the nearest
  blocking hit along the aim ray, `TargetList::UpdateFromRayHit` 0x002708E8) and the default box
  query (`TargetList::UpdateFromQuery` 0x002704C0; EntityComp.Targeting.Mode bit 0 = pending
  entities only, bit 1 = phantoms too). `physics::QueryAabbEntities` gained `includePhantoms`.
* `FxComponent::ApplyMode` (0x00275110): powers wear the effect geometry (bone map handed to the
  animation controller, `AnimController::boneMap`), run their script and three delayed copies;
  glow and mode 8 use the motion trail effect; slow time sets the world speed, the owner's own
  speed (entity +0xD4 is the time scale, named cullDistance), the audio ramp, the bloom noise pulse
  and the slow-time trails (`game::PlaySlowTimeTrails`, TODO 0x002F429C). The glow record
  (+0x88) is now separate from the five power effects.
* ControlPlayerComponent::SetInputEnabled (0x0027C98C, byte +0x58).
* Radar component (type 0x18, ctor 0x0025AAE0, methods 0x00299F74-0x0029FA28; RadarComponent.h) is
  the waypoint / objective radar. Ported: construction, Update (radar button through a hook), scripted markers (16 GoalMarker records,
  AddMarker/RemoveMarker), marker collection, path pruning, activation script, PostUpdate, HUD
  counters, follow element, guide flight, job trigger / safehouse markers, path construction and
  building (pieces, guide marker entities spawned through GuideMarkerPlacement with a GUI name tag),
  head spreading and the path update loop. TODO: the per-path routing 0x0029C240 (nav agents,
  piece placement; until then no path has a head piece).
* The targeting hooks now call the radar: script gadget (SetMarker, GadgetTarget, durations),
  goals (JobOwner*Target through JobOwnerCharacter, still a stub), mega knight markers, game state
  targeting hooks, ReturnTreasure. `GoalMarker` gained `color` (union with field_00), `spline`
  (+0x04) and `point` (+0x20).
* Wheelchair constructor 0x00254CA0 ends in a keyframed Havok sphere body (bad instruction data).

## agent3, ninth pass
* Marker flag bits (GoalMarker::flags78) used by the radar: 21/22 path options, 23 pieces, 24-27
  copied to the path, 28 guide, 29 safehouse, 30 job trigger, 31 default (pieces wanted).
* `LevelParams::kFlag_FreeRoam` (bit 27 of +0x15C4, attribute 0xF7D706D9): the radar marks the
  safehouse and `CostumeChoiceFree` is true. Name inferred.
* The marker colour lookup 0x004883C0 (one tuning colour per character name, "Safehouse") is the
  `NamedHudColor` hook (returns the fallback).
* JumpRope component (type 0x21): ctor 0x00256684, dtor 0x002AF3AC, reset 0x002AF294, update
  0x002AF610 (bad instruction data), message handler 0x002B05D8.

## agent3, tenth pass
* JumpRope (JumpRope.*): the owner is a spline entity; pieces of the material geometry span
  the segments, anchor entities sit on the inner points and are listened to (the console keys
  the listener group by the anchor pointer, the port by the low half of it). A stepped-on anchor
  bounces on a damped spring (mass 10, damping 3, stiffness 80, gravity 9.8); the rope runs
  straight from the ends to it. The step message's velocity record (argument +0x10) cannot be
  read through the port's 32-bit message argument.
* Radar `UpdatePath` (0x0029C240): the guide sits at the marker; the path's pieces are arrows
  for different elevations (piece i covers 90/(count-1) degrees); the chosen one turns at most
  MaxCompassArrowRotSpeed and flips for markers below. With nav routing the route's first step
  and length replace the straight line (path points through `NavAgentPathLength`, a hook).

## agent3, eleventh pass
* Binocucom: EnterMode (0x002A1658) is ported, so both mode switches are; the photo modes keep
  their GUI script in `photoJob` (a `GuiScriptPlayer`, formerly the placeholder
  BinocucomPhotoJob). Mode 7 captures the next frame through `RequestFrameCapture` (hook; the
  console's app record +0x5E38/+0x5E3C, 0x004645A0). Mode 10 stores the photo framing
  (+0x908: 0 zoom in, 1 zoom out, 2 bad framing, 3 nothing in view) used by the error text.
  PlaceRadarBlip (0x002A60A0) and the vision post effect (0x002A1290) are done; UpdateView
  (0x002A9190) is done (worker B, round 12); the target records at +0x1B0/+0x230 are copied
  with CopyPhotoMarker (0x00760FD8). The zoom arrow / bar materials (+0xD4 / +0xD0) get their
  U offset from the camera's field of view; field_190 is the subtitle's time left on screen.
* The turn axis of both radar blip placements (console global 0x01164B70, filled at start-up) is
  taken to be +Z, as elsewhere.

## Shooting (worker B, round 2)
* `ShootingComponent.*`: component type 0x25 (vtable 0x00B1D070, 0x2D0 bytes, ctor 0x00253390),
  registered in the factory. The console class derives from the component and the state machine
  (base +0x18, vtable 0x00B1D0BC, thunks 0x002C9660 / 0x002C9CE4 / 0x002C9C98); the port keeps
  the machine as the member `AimMachine`. The firing machine (+0x270, vtable 0x00B1D040,
  0x002CB8A0 / 0x002CB098) is `FireMachine`.
* The aim-state handler 0x002C7340 (slot 16, 9 KB) is ported as OnAimMessage plus one helper
  per state. Inputs: kInput_LockOn (L1 "ShootAim") held field_84 s enters aiming, released
  field_88 s leaves it; kInput_Aim (R2) is the super shot (ability 0x43 "SuperShot"); kInput_Fire
  fires, kInput_Bit30 held charges. The super shot steps (layer 1, 0..9) are named in the source.
* Ability indices used: 0x42 ShootAim, 0x56 ShootingAutoFire, 0x57 ShootingChargeShot,
  0x58 ShootingTripleShot, 0x59/0x5A ShootingUpgrade1/2, 0x43 SuperShot.
* Hooks: CharacterShoulderSettings (CharacterDef +0x510 block untyped), ShooterCollisionGroup,
  CountsAsCrackShotKill, EntityShootingIgnored. The spine aim writes `AnimBoneOverride`
  records into AnimController::boneOverrides (+0x70); nothing consumes them yet.
* `ProjectorComponent.*`: <Projector> (type 0x14, vtable 0x00B1C680, 0x290 bytes; ctor
  0x0025D370, mesh builders 0x0025CF78/0x0025D114, methods 0x00289AA8-0x0028BD40). The
  projector pool of the world renderer (0x011950A0) and the light volume call buffer
  (0x00F64A54) are TODO stubs in ComponentHooks (the pool is kept there so the sentry
  light cone works); the light volume renderer (0x0028BDB0 init, 0x0028BF58/0x0028C4B8
  vertex fill, 0x0028CF58 render callback) is not ported.
