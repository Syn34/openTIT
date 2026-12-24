# sly/entity additions for 0x000F0000-0x00200000 (agent1)

## Class model
* `EntityInterfaces.h`: the two listener interfaces at +0x17C/+0x180 (own vtables
  0x00B1200C/0x00B12528). They are mixed in by the *derived* classes (physical entity,
  actors, props), not by Entity itself: the derived destructors restore the interfaces'
  own vtables before calling the base. Thunk destructors are tagged on the class
  destructor ("thunk, +0x17C/+0x180").
* Stand-ins (untagged, minimal): `ScriptedEntity` (0x00B126B8, ctor 0x000E02D8),
  `ScriptedEntityDef` (0x00B11D98), `ActorEntity` (0x00B12898, dtor 0x007476B0),
  `ActorDef` (0x00B12838, dtor 0x000E281C), `PhysicalEntity` (0x00B12CD8, dtor 0x000EB0F8),
  `PhysicalEntityDef` (0x00B12C88, dtor 0x000E9820). Whoever ports the entity module
  (0x000E0000-0x000F0000, 0x0074xxxx) should replace them.
* Class names are descriptive where the originals are unknown (RigidProp, AlterEgoEntity,
  SystemCrackerShip/B/CBase, GadgetActor*, InteractiveProp*, SearchlightActor, ...); each header
  gives the console vtable.
* `Character.h`: Character (0x00B14168, 0x550 bytes) and CharacterDef (0x00B14138);
  only teardown and small helpers are ported. CharacterDef's identical second destructor
  (0x0011BCF4) and 0x00121E6C are tagged as "base object" variants.
* `EntityTuning.cpp`: the entity module's static initialiser (0x000F86DC/0x000F81E4) with
  its seven tuning variables and three key tables; the definition map, entity lists and
  deferred event queue it also constructs live in Entity.cpp/EntityDefs.cpp.

## Hooks
`GameEntityHooks.*` holds the TODO stubs (entity slots not declared on Entity, audio
requests, anim script/driver bits, Havok frees, minigame flag, game camera lookup).

## Second pass (agent1, entity/camera/objects)
* Entity slots 49-52 are on `Entity` now: `PlayClip` (0x000DBE78), `PlayClipByHash`,
  `PlayClipByName` (children linked with kChild_ForwardAnim play "<link name>_<clip>")
  and `RootMotionDelta` (0x000DC730; flags2 bits 10/11 scale the step with the object or
  by `rootMotionScale` (+0xE0) / `rootMotionWeight` (+0xF0)). The anim layer's root track
  extraction (0x00352F70) is a hook (`AnimLayerRootMotion`). The child link record starts
  with a name buffer (0x80 bytes assumed). GameCamera's clip slots override the Entity ones;
  the old `EntityPlayClip` hook is gone.
* Physical entities: slot 94 `AimAt` (aim frame = the `carriedTransform` at +0x1C0; the
  carried entity is a marker sitting at the aim point), slot 95 `OnLaunched` (flight time
  +0x228, script variables, state "Start"), slot 101 `UpdateFromBody`, `SweepTo` (body
  sweep hook `RigidBodySweep`, 0x004A41C0), launch point +0x200. SplineProjectile flies a
  quadratic Bezier (side/forward scales +0x298/+0x29C, time +0x290/+0x2A0); Projectile
  lobs (def +0x1A4). Def flags 10 (die on hit) and 22 (face the motion).
* Placement copies (slot 2 of the placements, `sly/objects/EntityPlacementCopies.cpp`):
  every scripted/actor/sound actor placement hands its fields to an instance description
  0x20 bytes lower (placement +0xF0 -> description +0xD0). `EntityPlacement::FillInstanceDesc`
  (0x000CDB28) is real now; the scripted placement's override lists are 0x4C-byte records.
  The placement parsers (0x000CBE10, constructor 0x000CC188) still need the objects and
  entity definition models to meet (two `EntityDef` classes exist).
* `ActorEntity::GetAimPoint` (slot 71) uses the first definition part's +0x80 offset.
* Follow camera block (vtable 0x00B14120): Camera.Follow.* tuning (all but Interp); the
  variable addresses were matched through the camera tuning initialiser's constructor calls.
* Camera: Strafe update (0x00115FB0), Vehicle activation (0x00111200).
* Not done: LaunchProjectile 0x000EDE30 (needs a PhysicalEntityPlacement on the stack),
  Projectile slot 101 0x000F30B8, the SPU-filtered entity update drivers 0x000CE5D4..
  0x000CFF4C (the filter runs in an SPU program), the Track/Orbit/Shoulder/Spline updates.

## Third pass (agent1): one definition model
* `EntityDef.h`: the single `EntityDef` (0x8C bytes, vtable 0x00B12230: slot 3 GetBounds,
  7 Spawn(placement), 8 InstanceName(placement)), its description `EntityDefDesc`, the placement
  base `EntityPlacement` (vtable 0x00B12260; the old `SpawnParams` was the same record) and the
  instance description `EntityInstanceDesc` (full constructor 0x000CDD28). The real definition
  constructor (0x000C26D8) resolves the geometry/template object, builds the component list from
  the named templates, the Havok bone map, and registers the definition.
* The real entity base (vtable 0x00B12278, 71 slots, constructor 0x000D3578, destructor
  0x000D7024) is what triggers derive from; 0x00B12550 (79 slots, destructor 0x000DF8B4) is a
  derived class that adds the interaction slots 71-78. The port keeps one `Entity` class.
  `Entity(const EntityInstanceDesc&)` is ported; world object set-up 0x000D2F04 and the
  attachment records 0x000D1B10 are hooks.
* Definition flag word +0x20: desc flag i is bit 31-i; bit 26 (kDefFlag_Desc5) becomes placement
  bit 29 and hides new entities, bit 25 the highlight flag, bit 27 "sleeps away", bit 30 the
  instance description's bit 14. Placement bits84 bits 21-28 are the player slot (0xFF none);
  placement +0x60 / description +0x70 is the instance scale; +0x70 the source object.
* Entity type bits as the triggers test them: 1 scripted (ScriptedEntity::IsDead is slot 80),
  3 character, 4 excluded from update-enable tracking, 49 pushable.
* Definitions ported on the new model: ScriptedEntityDef (0x000C2E8C, description
  `ScriptedEntityDefDesc`), ActorDef (0x000C79C0; now derives from ScriptedEntityDef; the Havok
  body of each part comes from the hook `ActorPartCreateBody`), ChainDef (desc parser 0x001A7878,
  loader entry 0x001A7AB0). The definition loader 0x000CA038 and the big shared description
  parsers (physical 0x000C4020, actor 0x000C85A8) are still TODO; MegaKnightDef (gameplay)
  should derive from ActorDef once its loader is ported.
* Placements (sly/objects/EntityPlacements.cpp, PlacementLoader.cpp): scripted placement
  constructor/parser (0x000CC188/0x000CBE10; the 0x4C-byte override records are script variable
  bindings = `TextField`), every class loader called by the placement loader 0x000CC920 except
  the input mover (0x001D7D98, its parser 0x001D7470 reuses the record block per kind) and the
  loader itself (element dispatch table, common attributes, placement map 0x01013B1C,
  attachment records 0x000C9AB8). Placement and instance description fields were retyped from
  word arrays to the floats/hashes/bools the parsers read.
* `GetPlayerCount`/`PlayerCount`/`IsSinglePlayerMode` read the game's local player count;
  `TriggerSetEnabled`/`TriggerOccupantCount` go to TriggerBase.
* Camera: Track update (0x001139C0). The console passes dt and Camera.Track.Interp to the
  approach helpers in swapped positions (kept). Hooks: `DampedApproach` (0x004A8778),
  `CharacterAttachedSpline` (0x0012919C).
* AI: manager tick (0x00019AF0, sly/levels/ai/AIManagerTick.cpp), critter FindPerch (0x00020100)
  with its spline filter (0x000239E4) and the engine's closest-spline query (0x005A8CF8) plus the
  spline property table accessors (0x005A8BA8/0x005A8BE4; the table itself is filled by the
  level loader, not ported). The surround record update 0x000182C0 is TODO.
* Scripted instance description (0x000DFDF8, `objects::ScriptedInstanceDesc`): base description
  without placement defaults, type bits 0/1, defaults read from the ScriptedEntityDef.
* AI surround records (0x000182C0, `AIManager::UpdateRecord50`): the record's spot (last player
  position + direction * radius) is snapped onto the nav mesh; the point counts as good while it
  is near the spot, the target is visible from it and it lies inside the main view frustum
  (`AglFrustum::soa`, margin 1). The line of sight test 0x000138B0 is a Havok ray cast on the
  level physics world (not ported) and still reports "not visible"; who fills `controller` and
  `radius` is not found yet.

## Fourth pass (agent1)
* `EntityDefLoader.cpp`: the definition loader (0x000CA038): shared attributes, "from" parent
  defaults, component template names, attachment records, then a table of class factories by
  element hash (unported factories are listed with their console address and leave the
  definition out). The actor class is built in place (`ActorDefDesc(loader)` = the console
  initialiser 0x00745D88 with its constant arguments); `ActorDefDesc::Parse` (0x000C85A8) is
  still a TODO that reads only the scripted attributes; the physical definition
  (0x000C4020/0x000C30E8) is not ported. `EntityDefDesc` +0x2C is the load scope, +0x3C a float,
  +0x44 the attachment records.
* `ScriptedEntityDefDesc::Parse` (0x000C3910, used by 14 parsers) and the scripted entity
  constructor (0x000E01C0, lifetime script start 0x000E0000). Def class bits: 2 scripted, 4 actor,
  0x2000 physical (`kDefClass_*`).
* `sly/physics/PhysicsQuery.*`: ray casts against the game physics world resolved to entities
  (stubs until a physics layer exists). The AI line of sight (0x000138B0) uses it; controller
  slot 72 is `IsSeeThroughLayer(layer)` (was misnamed IsStateInterruptible).
* `EntityUpdateJobs.cpp`: the per-frame selection job drivers (suspend/resume, delete, update,
  post-update; 0x000CE5D4..0x000CFF4C) and the module's level start (0x000CE0A8). The SPU
  selection programs are hooks (`EntityJobSelect*`); the update ones select every live entity.
* `EntityRenderLists.cpp`: instance render lists B/C (fade pass + component placement), list D
  ("s_compSyncList"), the end-of-frame visibility restore (type bit 3 characters keep their fade
  copy, type bit 77 is SimpleWheeledVehicle).
* `RopeEntity.*` (vtable 0x00B162C8): destructor, slots 5/10/12/22, segment helpers. Segments are
  0x60-byte records (axis +0x10, push +0x40, object +0x50); NOTE: ChainEntity's links share that
  layout (its `Link` array really starts at +0x160, not +0x1B0; count at +0x762 is read by the
  chain push 0x001A97D8).
* AI: CritterAI::EnterState (0x000215D8) and ClampToWanderArea (0x000212B8),
  AIController::BeginMove (0x00014DA8), TargetReachable/IsAtNavPoint/ClipEndsAtNavPoint
  (NavPower behind `NavCreatePoint`/`NavPathToPlayerExists`/`NavPointGroundPosition` hooks), EnemyAI
  TargetInAttackRange and the patrol interaction pair.
* Not done (looked at): ActorEntity constructor 0x000E38F0 (part body cloning, NavPower
  obstacles), ActorDef::Spawn 0x000E4314 and the actor instance description 0x000E40E0 (layer 4,
  0x80 bytes of state, type bits 0-2, C8/CC from the caller), the spawn definition loader
  0x000D5C00 (Ghidra drops the map inserts), entity sound play 0x000DB348/0x000DBA84 (SoundParams
  layout), the Spline camera constructor 0x00108AF8 (per-spline tag table lookups).

## Fifth pass (agent1)
* Definition factories (`ActorDefLoaders.cpp`, `PhysicalEntityDefs.cpp`): `ActorDefDesc::Parse`
  (0x000C85A8; part records are `ActorPartFields` + body name / body), the physical description
  (0x000C4020 parse, 0x000C30E8 constructor; `PhysicalDefFields` shared by description and
  definition, `PhysicalEntityDef` now derives from `ScriptedEntityDef`), and the class factories:
  ActorGroup, HitCounter, Watch, Signal, B15E60, TeleporterActor ("Teleporter"), InteractiveProp use
  definition, TimedStealProp, Searchlight, TargetRangeActor, SpringboardActor, GadgetActorDef and its
  B17728 / sentry light (B174C0) / switch (B16678) / B168E0 / trigger-volume (B17008) / light
  (B16B48) subclasses, Projectile, SplineProjectile, EntityProjectileMine. Each class description keeps
  the class bit in `typeBits` (or `registryFlags`, the second type word) and takes its defaults
  from a "from" parent of the same class. Not done: B16DB0 (0x001C49E8), InteractiveProp
  definition 0x00B17DB0 (0x001DD3F8), Safe (0x001E6300), input mover (0x001D62A8), the plain
  0x000C7104 family, the non-actor classes (chains, ropes, items, laser field...).
* The initialisers 0x00745D88 / 0x0074FD80 (actor) and 0x0074596C (physical) are the description
  constructors (outside this range); the physical one takes stack arguments not recovered.
* `objects::ActorInstanceDesc` (0x000E40E0): four state layers, 0x80 bytes of state; the actor
  instance descriptions of the placements derive from it. `ActorEntity(desc)` (0x000E38F0) clones
  the part bodies through `ActorPartCloneBody`; `ActorDef::Spawn` builds `PlainActor`. Class
  spawns + constructors: ActorGroup (+PostUpdate), HitCounter, Watch, Signal, ScriptObject,
  InteractiveProp/B, Searchlight (+Update/InteractionCancel), teleporter (`Teleporter.cpp`).
* TargetRangeActor is the target range (its camera uses Entity.TgtRange.CamPopTime): owned entity
  release helpers, TakeUser (pose hook through the character controller), Release, Reset,
  ReleaseCamera.
* TeleporterActor is the teleporter (setting association 0x001EB9CC queues a deferred event whose
  data word is the callback; the entity module's frame step 0x000D4D30 calls it).
* AI: nav jump links (`AssociateNavJumpLink`), nav agent creation/snap/path following
  (`NavAgentPathStep` hook; slot 63 is `OnPlatformLink`), vision cone helper (0x000167F0),
  `FindEnemyInCone`, Bismarque constructor.
* Later in the pass: B16DB0 and Safe definitions, the laser field contact callback
  (0x000C21EC), the breakable chain entity release, RacerAI move heading (0x0002D8C8), Ms Decibel
  spline stretch (0x0005BA08), Paradox script commands (0x0005FA08). Next candidates: the Safe
  constructor 0x001E5CD8 (combination from the game RNG 0x01164888), InteractiveProp definition
  0x001DD3F8 + constructor 0x001DCBA0, the input mover definition 0x001D62A8 and placement
  0x001D7D98, TimedStealProp::SpawnAttached 0x001F50E4 (needs Entity::Attach 0x000D15C0).

## Sixth pass (agent1)
* `Safe.cpp`: the combination safe is complete except its per-frame callback 0x001E9228 (camera /
  tilt sensor, vector code): definition constructor, spawn, constructor, part lookup, reset,
  scramble, prompt, update (timer with the countdown beep, dial input per control, solving,
  opening and reward spawn), input reader and InteractionBegin (fixed camera behind the safe).
  The safe's random draws use the game RNG exactly as the console (three fresh samples; the
  first dial's seed test in Reset can never hold). SafeDef/SafePlacement fields are named.
* `GadgetActors.cpp`: GadgetActor constructor and slot-state lookup; spawns of GadgetActor and the
  switch (B16678), B168E0, light (B16B48), B17728 and the gadget turret (B17270, with its
  constructor, aim parts/frames and weapon shot callback). `GadgetActor::kSlotNames` is public;
  `slotTimer` is the script's float variable. Still missing: B16DB0 (0x001C5A80) and B17008
  (0x001C8DB8) constructors, sentry light constructor 0x001D1170.
* Turret definition (B17270) parse/constructor/factory and input mover (InputMoverActor)
  definition parse/constructor/factory, entity constructor and spawn are registered in the
  definition table. `InputMoverControl` (InputMoverControl.h) is the 0x44-byte control block
  shared by definition, placement and instance description (a union per control mode).
  Not done: the input mover placement loader 0x001D7D98 and its parse 0x001D7470 (the mode-3
  branch differs from the definition's).
* `ActorHooks.h/.cpp`: new TODO hooks (interaction stop 0x002B7704, safe callback queue,
  motion sensor samples, skin owner group / shot callback).
* AI: Ms Decibel (counter attack check, damage, glass blocks), Paradox (attach, detach, strafe
  camera, phase one), Bismarque (retreat point, fight visuals, QTE button restart, attack
  clean-up, barrier throw), pattern boss steps, El Jefe arena triggers. AIDamageInfo gained
  the hit source (+0x4C); Bismarque's records are `QteButton`s (+0x134).
* `0x000496CC`, `0x001882F8` and other static helpers are free functions; Character gained
  LeaveInteractState (0x0012D290), CountStealthTakedown (0x0013D530), IdleStateValue
  (0x001293C0).
* The player turret prop's definition (C++ name PlayerTurretDef, class bit 0x40000000):
  parse 0x001DD3F8, constructor 0x001DC5F8, factory 0x001DE610 (registered), and the prop's
  aim frame 0x001DC988 / camera release 0x001DEC60.
* Next candidates: the remaining sound actor constructors, PlayerTurret (turret prop)
  constructor 0x001DCBA0 (two Havok phantoms) and spawn 0x001DD20C, the
  Item family factory chain (0x001F85F0/0x001F9078/0x001F9BA0), breakable chain
  definition (its parse loses the piece loop in the reference).

## Seventh pass (agent1)
* `SpawnDefs.*`: the "Spawn" section of entity files (0x000D5C00) fills three tables kept with
  the module's globals (EntityTuning.cpp): spawn groups (definition + count range), spawn
  volumes (box/sphere/ring shapes; kind 1 placed with a random velocity, kind 2 thrown with
  random angles and speed, slot 2 `RandomVelocity`) and the key pairs. The spawn helpers
  0x000F7C4C/0x000F7E74/0x000F8058 look the tables up; the placement itself 0x000F6A68
  (AltiVec) is a TODO stub. EntityModuleTag (0x000F815C) is the default spawn volume name.
* `GadgetActorTriggers.cpp`: DamageVolumeActor carries up to six damage triggers ("%s_trg%02d"),
  WindVolumeActor six wind triggers; both build box (or AABB) phantoms through the new hooks
  `CreateBoxTriggerVolume`/`CreateAabbTriggerVolume` (ActorHooks.h). B16DB0's +0x234 is a spline
  (script object var / spline instance / level spline), +0x230 an attached entity name.
  Not done: B16DB0 occupancy update 0x001C7348, B17008 constructor 0x001C8DB8 (the console's
  wind trigger reads its wind settings from the instance description; the WindTrigger port
  reads its definition).
* Input mover placement loader/parse (0x001D7D98 / 0x001D7470) in objects/EntityPlacements.cpp.
* AI: Bismarque phases (`BismarquePhase` really starts at pattern +0x58; health scale, QTE lists,
  step lists, phase spline), script commands, QTE helpers, playfield clamp; El Jefe arena stages
  (hard-coded world boxes cleared through `physics::QueryAabbEntities`), tower check, lightning,
  OnDamaged/Think; Ms Decibel goal phase sync, platform keeper, shock wave; Paradox phases two/three,
  clash pairs, state choice, camera freeze and cut scene finish; EnemyAI::OnPlatformLink;
  player turret weapon shot callback; TargetRangeActor rope/interaction helpers.
* Findings: Entity slot 32 (port name SetTimeScale) hands a script state to the entity, its
  children and components; ScriptedEntity stateFlags bit 16 marks entities collected by El Jefe.
  Tuning values sit at object +0x48 (a1tools/tun.py maps value addresses to tuning names).

## Eighth pass (agent1)
* `CharacterStates.cpp`: the movement states' data is reached through `EntityStateData`
  (layer data = StateMachine +0x14, layer stride = +0x06). Rail state (layer 0 state 3):
  +0x10 last point, +0x20 offset, +0x30 spline, +0x38 parameter, +0x54 kind; track state
  (layer 0 state 1 + layer 1 state 2): +0x10 orientation, +0x60 spline, +0x68 parameter.
  Layer 0 state 1 + layer 1 state 7 is the costume swap. Character +0x240 restore point,
  +0x3D4..+0x3DD / +0x3E5 timed fade, +0x314 queued script records (in use + script).
* CharacterDef +0x3D4 is a job id (`Job::field_2D4`); `Character::IsDisguised` (0x00129894).
* `PhysicalEntityCtor.cpp`: PhysicalEntity constructor (Havok parts are hooks:
  `PhysicalEntityCreateBody/TriggerBody/Action`, properties 0xA734004D and 0x91C7CF5B);
  `PhysicalInstanceDesc(name, def)` is what the plain/projectile spawns build (no state
  layers, type bit 0 only). `PhysicalEntityPlacement::owner` / `PhysicalInstanceDesc::owner`
  replace the old `field_114`/`field_F4` words (set by launchers). Projectile, SplineProjectile and
  EntityProjectileMine constructors and the three definition spawns are in `ProjectileCtors.cpp`.
* Definition factories added to the loader table: BreakableChain (0x001A5AD8), laser field
  (0x000C1780). Descriptions of scripted classes have a vtable on the console: their own
  fields follow the scripted part at console desc +0x80 (port offset +0x7C).
* TurretActor (gadget turret): 0x001CED90 is slot 84 (melee), 0x001CEE30 slot 87.
* DamageVolumeActor::UpdateOccupancy (0x001C7348): options bit 29 = occupied while a player is
  on the actor's spline as a rail (kind 2-15), bit 28 = while not; bit 28 of the flags is the
  first player range, bit 29 occupancy. Slot 114 of the sound actors is ResumeSequence.
* Sentry light: patrol stop records (0x1C bytes at +0x22C), patrol advance, aim/linked frames.
  Still TODO: constructor 0x001D1170, spawn 0x001D1B18, update/post-update 0x001D2370/0x001D2728,
  bone pose 0x001D0640 (bad instruction data), 0x001D0E58/0x001D0F68/0x001D3520/0x001D3810.
* AI: PatternBossAI::Attach + projectile filter (descriptor 0x00F2DAA0 -> 0x0002B430), Ms Decibel
  and Bismarque Detach, SentryAI OnScriptCommand/UpdateTargetInfo (AIProp descriptor globals in
  the reference are the AIHooks.h addresses + 0x10).
* Not done (looked at): WindVolumeActor constructor (its wind triggers are built with a null
  definition while the WindTrigger port reads its definition; needs the truncated part of
  0x001C8DB8), Safe motion dial 0x001E9228 (AltiVec), racer state handlers 0x0002C518..0x0002DE70
  (vehicle fields +0x1E0/+0x1E4/+0x224/+0x250 of type bit 9 entities), Havok contact callbacks
  0x00033BB0/0x00048D30.
* Later in the eighth pass: input mover InteractionEnd/StopUsing (0x001DB784/0x001D81F0; flags
  bits 30-31 camera kind, +0x234/+0x238 modes), player turret prop InteractionBegin/OnHitCategory4
  (+0x2C0 mode, +0x2CC..+0x2D4 HUD, +0x2DC saved user health; prompt globals 0x01052EC0/F0C/FD4
  unidentified), Bentley POW meter / HUD level scripts (0x0016BA60/0x0016B248), SystemCrackerDrone
  turret (0x001933F0), Entity::HandOverSound (0x000DBA84), ScriptedEntity::ShowMessages (0x000E1288,
  wired to the EntityMessage command), SoundEntity constructor from the object's sound tag set
  0x04B6D0EF (ApeTagData lookup) and the "Sound_" point spawner (0x000D3BB4/0x000D3EF0).
* Trigger phantoms by definition name (0x000D49BC) and the entity job driver 0x000D4D30 remain.

## Ninth pass (agent1)
* `sly/physics/PhysicsWorld.*` + `PhysicsShapes.cpp`: a small PC physics world standing in for
  Havok (bodies: sphere/box shapes with an optional offset, motion types, velocities, material,
  gravity factor, speed limits, filter word with Havok group-filter semantics, user properties,
  contact/entity listeners; phantoms: AABB or shape, overlap reports; ray casts, box queries,
  linear sweeps; actions). Created on first use (`EnsureWorld`), stepped by `World::Step`
  (nothing calls it yet: the frame loop 0x0045B858/0x00491710 is not ported). Level template
  bodies are looked up by name (`RegisterNamedBody`/`FindNamedBody`); without level physics data
  the definition body builders fall back to a 0.5 m sphere (NOTE in PhysicsHooks.cpp).
* The hook layers run on it: `sly/entity/PhysicsHooks.cpp` (all of it), `sly/physics/PhysicsQuery`,
  the volume functions of `sly/objects/ObjectsHooks.cpp` (TriggerVolume is the opaque handle of a
  `physics::WorldObject`, `VolumeObject`/`VolumeHandle`), `ActorHooks` trigger volume creation,
  `AIHooks::PhysicsRayCastStatic`, `LevelServices` body lookup, `CharacterHooks` gravity factor /
  mass / world-present, `EntityHooks::PhysicsStepInProgress`, `VehiclePhysics.cpp`,
  `camera::HavokRemoveReference`, `GameEntityHooks` HavokAlloc/HavokFree (+ `HkArray::PushBack`).
* Contacts: Interface17C slot 0 is hkpContactListener::contactPointCallback (every step while in
  contact); slot 5 contactPointAddedCallback (first contact only). Havok's contact normal points
  from body 0 to body 1 (`ContactEventNormal`); projected velocity is negative while approaching.
* Rigid body +0x19A/+0x19B are hkUFloat8 max linear/angular velocity (the "half 19A" hook);
  collidable byte +0x2A is the quality type (0 fixed, 4 moving).
* Done: RacerAI state machine (racers drive SystemCrackerDrone entities: +0x1E4 wanted heading, +0x224
  throttle, +0x1F4 aim range, +0x1FC turret model, +0x200 shot def, +0x204 fire rate), SentryAI
  OnMessage/ChooseState/EnterState/UpdateState (formation with the alert receiver), RigidProp and
  AlterEgo definition families (parse/ctor/factory/spawn/entity ctor; both factories are in the
  loader table now), CompoundEntity::OnStep, RigidProp::Interface17CSlot5, spline camera
  constructor (tag set 0x922D3BD1), level spawn driver 0x000D4D30 + trigger volumes 0x000D49BC.
* Not done (looked at): PropObject def/entity ctor (0x000C6648 has undecoded cinfo edits),
  0x000D46F8/0x000D4270 geometry entity spawn (inline placement ctor), 0x000D06B0 ropes, Safe
  dial 0x001E9228 and spawn placement 0x000F6A68 (almost all AltiVec), sentry light bone posing
  (0x001D3520/0x001D0640 AltiVec), 0x00108480 (camera settings copy, class not identified).

## Tenth pass (agent1)
* Player buddy AI (`levels/ai/AIPlayer.cpp`): script commands, the ControlAI pad input
  (`PlayerAI::FillControlInput`, reached through `components::AIBrainFillInput`), state enter/
  update with the state enum, platform links (link ends snapped to the nav mesh, platforms
  woken with "activate", "Land" locator 0x2AF3A6AD), jump with `LaunchVelocity` and the new
  `LaunchAtAngle` (0x004A2D78, `game/GameMath`). `AIController::PushState` now always sets the
  state (a full stack replaces its top, as on the console).
* The AI "character component" hooks (`CharacterPlayClip`, `CharacterClipFinished`, ...) now
  drive the entity's `components::AnimComponent` (type 2). `CharacterHealth` reads the scripted
  entity's health (it returned 0, which made every AI character count as dead).
* Standard enemy: `Update` (shrink scale from AI.Shrink*, facing, taunts, target check and the
  claim of the AI manager's surround records), `OnDamaged`, `OnScriptCommand`, `ExitState`,
  `Kill`, `ApplyPush` (slot 51), `OnNavStep`, `TryPatrolInteraction`. The manager's eight
  records are `AISurroundRecord` (shared with `AIController::claimSlot`; the old `ClaimSlot`
  was the same record). AIDamageInfo: +0x08 reaction, +0x20 direction, +0x3C knockdown.
  Tuning addresses map as value = variable + 0x48 (e.g. 0x00F9C960 = AI.ShrinkTime).
* Critter: `ApplyTransform` (moved timer +0x13C) and `OnNavStep` (avoidance / flee).
* Level spawn: `SpawnGeometryEntities` (0x000D46F8) and `SpawnObjectEntity` (0x000D4270):
  spline-template definitions spawn from their template, every geometry instance spawns the
  first definition of its geometry; "STATIC_<name>" geometry is only hidden.
* Actors: primary slot 97 / +0x17C slot 0 (`ActorEntity::OnStep`, contact point callback)
  builds physics impact hits (category 0, `EntityHitRecord::Collision` normal fields named)
  for both sides; slot 103 is `OnPartContact(otherBody)`.
* Sentry light: placed-object and bone posing of the aiming parts (0x001D0640, 0x001D0E58,
  0x001D3520, 0x001D3810, callback 0x001D3944).
* `ClampHeadingToward` (0x00106770) and Vec3 assign helper copies in `ApeMath.cpp`.
* Not done (looked at): PatternBoss EnterState 0x00028048 (ghost spawn with an inline
  placement), ropes 0x000D06B0 (needs the rope constructor 0x001B9EB8), WindVolumeActor ctor
  0x001C8DB8 (Havok phantoms + WindTrigger instance), EnemyAI ChooseState/EnterState/
  UpdateState/Attach (0x00034598/0x00036DF0/0x00039670/0x0002EE28), EnemyAI slot 52 contact
  0x00033BB0, SystemCrackerShip contact 0x0018CE38, Ms Decibel's mirror render 0x00056ED0..

## Eleventh pass (agent1)
* Ropes: `EntityDefRope` (ActorDefs.h; element "Rope", type bit 0x1000) with `RopeDefDesc`
  parser (segment prototypes, SegmentScale, NumSegments, Tension/SegmentMass/Damping*/Spring*
  defaulting to the Entity.Rope tuning, Thickness, Spacing, SplineType/SurfaceType/Pattern by
  name), constructor, factory and Spawn (RopeDef.cpp). `RopeEntity(desc)` lays the rope out
  (start on the source object, end on the end object or straight down), picks a prototype per
  segment by pattern, builds the spline definition ("Spline_<type>_<name>") and its instance
  through the new hooks `CreateTagData` (0x00557CFC) / `CreateSplineInstance` (0x004A22D8).
  `SpawnRopes` (LevelSpawn.cpp, 0x000D06B0) builds ropes for "Rope_" points (tags of set "Rope",
  consecutive "_N" points give the end object). RopeEntity's +0x190/+0x194 are the spline
  definition and instance; RopePlacement/RopeInstanceDesc +0xE0/+0xB0 are the end object.
* Spawn volumes: `SpawnEntitiesInVolume` (0x000F6A68) with the 0x80-byte `SpawnFrame`
  (transform, offset, orientation, offset/angle ranges); `SpawnRequest` +0x00 is a definition
  override and +0x10 the instance name; the fifth argument is the owner (Item thrower,
  actor field_190), not flags.
* WindVolumeActor constructor (wind triggers; WindTriggerInstanceDesc carries the volume's
  wind values, the WindTrigger port tolerates the null definition).
* Gadget turret (TurretActor.cpp): slots 4/5/18/71, ranges, engagement, target choice, turning
  and firing layers (layer 2 state data byte = turn side), part posing (+ callback 0x001CF5BC).
  Type-3 component = combat component (attack mode 1 while firing).
* Sentry light (SentryLight.cpp/.h): constructor, Spawn, "Sly_SentryLight" association (also
  installs the teleporter association hook), Reset, SetOn, SetSpline, Update (patrol), PostUpdate
  (alert). Light component calls are hooks (`LightSetHalfAngle`, `LightSetLength`,
  `LightSetAlert`, `LightContains`).
* Entity slot 18 `SwapWeapon` (EntityWeapon.cpp; WeaponComponent::Weapon +0x18 is a speed),
  Item mass/impulses, TargetRangeActor helpers, CreateTeleporter tagged (local transform).
* ABI reminder confirmed: a float argument occupies a parameter slot, so the GPR after it is
  skipped (sentry light spline Evaluate, AddPatrolPoint).
* Not done (looked at): Safe dial callback 0x001E9228 (motion sensor tilt, PadMotionHistory),
  spline camera update 0x00109B38, Item CanInteractWith 0x001FC6E8 (carry checks),
  PlayerTurret HUD (HudObject::ShowText call with an extra argument).
* Later in the pass: GadgetActor::OnResume, RollerActor::Update (progress variable 0xFF904425,
  game event kind 0x0F = init 0x004653F4), PressDeactivateActor Update/UpdateTouch (the light names
  resolve to spline instances: script object var, the entity's hierarchy, then the level map;
  touching = railing one of them or standing on/riding one of the light bodies; hooks
  `CharacterRiddenBody`/`CharacterSupportBody`), Character slots 21/39/43/71.
  `PhysicsCompSideVector` (0x0026D8F4) works as a local offset in SetTransform/GetAimPoint/slot 39,
  so "side vector" may be the wrong name. CharacterDef +0x5A0 is an aim offset (x = FLT_MAX: none);
  its loader has not been found. EntityChildLink gained `childPartName` (+0xA8, assumed).
* Open: PullHookActor (ctor 0x001B1990: frame between two bones/objects, Update 0x001B2D84,
  PostUpdate 0x001B2F00), AlterEgoEntity PostUpdate 0x0017B518/0x0017A3F0 and slot 94 0x0017C088,
  CompoundEntity SetTransform 0x001725C0 (component +0x184 offset, tuning 0x010419A0),
  SystemCrackerDrone Update 0x00195F70.

## Twelfth pass (agent1)
* Done since the list above: EnemyAI Attach (0x0002EE28) and EnterState (0x00036DF0), SystemCrackerShip
  contact 0x0018CE38, Bentley/SystemCrackerShipDef/B/C/CLinked/PushBlock/PropObject loaders, SystemCrackerDrone,
  Item and CollectItem constructors and spawns.
* The "threat state" (0x0001BE50..0x0001BEE8) is the AI manager itself: listener +0x24,
  attackRecovery +0x44, chaseVOTimer +0x48. `AIThreatState` was folded into `AIManager`.
* Blocked: EnemyAI helpers 0x00033568 (attack allowed: LOS / random 25%) and 0x00030CE0 (go to
  the home / proxy point) run into bytes that do not decode (from 0x00033674 and nearby) in
  this ELF, so ChooseState 0x00034598 and UpdateState 0x00039670, which call them, are still open.
