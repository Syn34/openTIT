# sly/objects notes (range 0x00180000-0x00260000: world entity classes)

Work log, oldest entries first: the "TODO", "stub" and "not ported" remarks below were true when written; that work is finished.

## Layout
* `ObjectsBase.h`: brings the entity module's `EntityDef`, `EntityDefDesc`, `EntityPlacement`
  and `EntityInstanceDesc` (sly/entity/EntityDef.h) and `entity::Entity` into this namespace,
  plus the entity type bits the objects test (`kType_*`) and small helpers (`EntityIsDead`,
  `EntityIsPlayer`, `EntityPlayerIndex`). The former stand-ins (`ObjEntity` etc.) are gone:
  triggers derive from `entity::Entity` and their definitions override `EntityDef::Spawn`.
* `ObjectsHooks.h/.cpp`: every call out of this directory (Havok phantoms, nav obstacles,
  game events, audio, job manager, spline lookup, ...) as TODO stubs naming the console
  function/member.
* `Trigger.*`: trigger volume base (def 0x00B19510, placement 0x00B19540, entity 0x00B19558,
  plain trigger 0x00B19698): XML def/placement parsing, Create, occupant bookkeeping,
  enter/exit report queues, nav obstacle registration, events.
* `TriggerTypes.*`: alert, crawl, filtered (physics state), job, jump-direction and
  update-enable triggers.
* `TriggerSound.*`: polled triggers (0x00B197D8; listener-position polling for sphere/box
  volumes), ambient sound and sound zone triggers.
* `TriggerCamera.*`: camera trigger def/placement/Create/ctor.
* `TriggerEnv.*`: damage trigger (def/placement/Create/ctor) and wind trigger def side.
* Tuning globals: `CharacterMoveTuning` (534 "Entity.Character.*"/"Camera.*"/
  "Mechanic.SystemCracker.*" variables, 0x0019FED0/0x0019D2DC), `ChainTuning`
  ("Entity.Chain/PushBlock/Rope/Springboard/SentryLight.*", 0x001D50C4/0x001D4C28),
  `TriggerTuning` ("Debug.Display.Trigger.*" etc., 0x00226288/0x00226060),
  `VehicleTuning` (0x0024F034/0x0024EEDC). The CharacterMove values were extracted from the
  disassembly (Ghidra lost the float arguments).

## Changes needed outside this directory
* When `sly/entity` lands, `ObjectsBase.h` should be replaced by the real `EntityDef`,
  placement, instance description and `Entity` classes; field offsets are noted on every
  member. Entity slots used here: 2 OnCreated, 4 Update, 7/8 Set/GetState(layer),
  10 Release(bool), 16 physics component, 19 GetName, 24 SetBusy, 40 GetBounds(world),
  43 HandleMessage, 55 ApplyVisibility, 57/58 OnEntered/OnLeftTrigger, 80.
* `EntityDefDesc::typeBits` (+0x04) / `EntityDef::typeBits` (+0x18) and
  `EntityPlacement::typeBits` (+0x08) are per-class type bits (trigger types: push block 1,
  wind 2, crawl 4, alert 8, filtered 0x10, jump dir 0x20, update enable 0x80).
* `TriggerPlacement` constructor is console 0x00746148 (tagged). The base placement constructor
  inlined into it (and every other placement constructor) copies the definition's 0xC0-byte
  attachment records (def +0x88) into the placement's owned array (+0x10); the stand-in
  `EntityDef::attachments` stays null until the entity module's definition code is used.
* Trigger name accessor 0x00759E30 is `TriggerBase::GetName` (tagged by the 0x0072-0x007B range owner).
* Tagged byte-identical copies outside this range (same classes): trigger def destructor
  copies 0x0075AE14..0x0075BE38, 0x0075B6D8; trigger entity destructor copies 0x00759E74,
  0x0075A110, 0x0075BB14, 0x0075A250.
* ObjectsHooks.cpp stubs should forward to: Havok (0x007D48C4/0x007D4EA8 references,
  0x00931D10/0x00931F00 add/remove phantom, 0x0093FE00/0x0093FED8 properties,
  0x00928828/0x009288D8 listeners, 0x00924B90 setAabb, 0x009315F0 filter update),
  nav (0x000110EC/0x000112D8 in sly/levels), 0x0012E824/0x0012E8B0, game events
  (0x0046502C/0x00465124/0x004650A8/0x00464F88 + 0x00482D14), audio (0x00446984,
  0x0044C474, 0x0044C758, 0x0044C404, 0x0044C43C, 0x00441C68/0x00441CB8/0x00441D18,
  0x0044D5BC/0x0044D614), 0x00129894 disguise test, 0x002E1220 job lookup, spline def
  list 0x007335C4. Game world: listener position +0x128260, player +0x1078, player count
  byte +0x1D.
* The phantom listener callbacks (0x0075A6xx-0x0075ACxx, outside range) should call
  `TriggerBase::QueueEnter/QueueExit`.

## Uncertain identifications / behaviour notes
* Trigger flags 0x1EF4F9F5 ("players only") and 0x2D407057 ("events for every entity")
  have no recovered names; their meaning follows how the instance uses them.
* Placement bit 7 (instance flag bit 27) is read as "AABB phantom fed by the listener";
  clear means a shape phantom whose overlaps are polled each frame.
* `TriggerBase::Update` reproduces the console's index walk over the occupant list while
  OnExit swap-removes (an occupant can be skipped for one frame).
* `TriggerBase::GetBounds`: for phantom types outside 0..2 the console copies an
  uninitialised box; the port keeps the zero-point box.
* `ExitAll`/`Release` guard against an OnExit override that does not remove the occupant
  (the console would loop forever).
* Camera states: Ground 1, Air 2, Climb 4, Crawl 8; a volume allowing Climb never
  excludes Air.
* Damage instance flag slot 2 is never fed by the def or the placement (console skips it).
* Damage orientation is a quaternion from XYZ Euler half angles (FastCos/FastSin).
* Wind types: "Directional" + two unnamed hashes (0x9D9722F0, 0xDCC384C1).

## TODO in this range (not tagged)
* 0x0020FD30 PolledTrigger::IsInside (box branch is undecodable vector code; reconstructed),
  0x00210D80 ambient sound parameters, 0x00213870 sound zone fade weight, 0x0020D7E8 trigger
  SetTransform, 0x0020F400/0x0020F914 global deferred report queue (0x01055B80),
  0x002108A8/0x00213398 phantom shape rebuild, 0x00211780/0x00211E40/0x00214640/0x00225E8C
  sound trigger shape set-up, sound zone Update 0x00213C78.
* Trigger types not started: death (0x0021B898..0x0021D3C8), FX (0x0021DEE0..0x002203EC),
  push block (0x00221760..0x00221F38), weather (0x00221F3C..0x00223C9C), camera behavior
  (0x00216AB0..0x002198A4), wind instance (0x00224170..0x0022515C), update-enable/crawl/
  camera instance logic (Update/OnEnter beyond what is tagged), job OnEnter 0x00220E64.
* Everything outside the trigger family: character state code (0x00180150-0x0019FB9C),
  breakable chains/chain physics (0x001A44E0-0x001A9C80, 0x001BBC40..), ropes/EntityDefRope
  (0x001B9B70..), push blocks (0x001B37E8..), sentry lights (0x001D0450..), safes
  (0x001E5398..), costume prompt/smoke bomb (0x001978F0), turrets, item/remote code,
  vehicles (0x00226A28..0x0024EEDC), entity components (0x00250000..). These are built on
  three def families of the entity module (plain 0x000C2B90, actor 0x000E27FC, physical
  0x000C3078) that would need the same stand-in treatment.

## Build state
* All files here compile warning-free and the full tree builds and links (an earlier
  break was only in in-progress `src/sly/entity` files).

## Third pass (agent3)
* New trigger classes: `TriggerDeath.*` (death volumes; OnEnter 0x0021C8B8 still TODO),
  `TriggerFx.*` (FX and push-block volumes; Update/OnEnter/OnExit TODO),
  `TriggerWeather.*` (def and entity basics; per-player blend TODO),
  `TriggerCameraBehavior.*` (entity side; def parsing needs the camera module).
* Wind trigger instance (`TriggerEnv.cpp`): constructor, wind field calls, lifetime script
  states ("Spawn", "OnEnter", "OnExit"), SetEnabled. The wind field object is a
  `sly::WindSystem` built by the wind module (hooks `WindField*`).
* Update-enable triggers track player characters (`UpdateEnableTrigger::Update/OnEnter/
  OnExit`); job triggers offer their job on entry (prompt or immediate start).
* Camera trigger OnEnter/OnExit/ReleaseCameraMode (camera mode calls are hooks).
* `InheritDefDesc` (0x000C387C) is now tagged: the stand-in is the complete function.
* New hooks in ObjectsHooks.h: entity scripts, script variables/states, volume shape
  queries, wind fields, jobs, text display, camera modes, `EntityClass2`.

## Fourth pass
* Damage trigger: ApplyDamage (0x0021B0E0, hit record sent through the entity hit hook),
  Update / OnEnter / OnExit; camera behaviour definition destructor (0x002172A8 / 0x00217374).
* Not decodable with the current tools: trigger SetTransform 0x0020D7E8 and the polled
  trigger's IsInside 0x0020FD30 use Cell `lvlx` loads that the disassembler stops at.
* The operand order of the in-place matrix multiply 0x005541F0 used by ApplyDamage is assumed.

## Fourth pass (agent3)
* `TriggerSound.*`: PolledTrigger::IsInside, AmbientSoundTrigger::ComputeSoundParams (inner
  radius / falloff fields), SoundZoneTrigger fade weight (fade curve from
  `SoundZone::fadeCurve`, +0x04) and Update.

## Vehicles (agent3, 0x00229CC4-0x0024EEDC)
* Definition elements: "WheeledVehicle" (kind 1, vtables 0x00B1B710/0x00B1B740), "HoverVehicle"
  (kind 2, `HoverVehicle.*`) and "SimpleWheeledVehicle" (kind 3, `SimpleWheeledVehicle.*`).
* `VehiclePhysics.*`: the opaque `PhysicsBody` abstraction the vehicles use instead of Havok
  (lookup/clone of template bodies, velocities, impulses, listeners, phantoms, contact events);
  stubs forward to sly/entity PhysicsHooks where those exist.
* VehicleEntity slots 94-99 are the body interface (centre of mass, angular velocity get/set,
  point impulse, mass, SetEnabled); flag bit 31 = kVehicle_Enabled, bit 29 = kVehicle_ShowHelp.
  Entity slot 70 now takes a name hash and returns a body (`Slot70(uint32_t)`).
* Not ported (TODO stubs): the hover flight model 0x002418B0/0x00241500/0x002430C8, the
  SimpleWheeled body build 0x00247068, driving 0x0024A4D0, wheels 0x00249C18/0x0024C860,
  probe 0x00248E00, definition swap 0x0024B1E8, its state handler slot 9
  (0x0024E6EC/0x0024DF08), SetTransform/SetVelocity/PostUpdate/OnHitReaction (bad instruction
  data), the definition parsers (0x0023E590, 0x00244CF8; HoverVehicleSettings::Parse holds the
  hover attribute part) and the whole WheeledVehicle kind (0x00229CC4-0x0023E0F0).

## agent3, sixth pass
* `TriggerBase::SetTransform` (0x0020D7E8): phantom type 0 (AABB) gets its box re-centred,
  types 1/2 (shape phantoms) `VolumeSetTransform` (0x00929E98). WindTrigger now uses it.
* Camera triggers re-resolve their splines under a new attach parent (0x002167BC);
  `FindSplineDef` returns the spline instance (the map of 0x00F8F158 is the spline instance
  list).
* Placement copies 0x00204AE0 (B19198 rigid entity) and 0x0020AB8C (GuideMarkerPlacement) with
  their instance descriptions.

## agent3, eighth pass
* `WheeledVehicle.*`: the entity of the "WheeledVehicle" kind (vtable 0x00B1B740, 0x450 bytes):
  destructor and thunks, Release (+ part release 0x002349E0), ResetState, SetTransform, the body
  slots 34-36/71/72/94-99, OnDestroyed (a vehicle destroyed by water freezes), OnHitReaction
  (impulse along the definition's +0x410), contact added/removed bookkeeping (impact sound,
  contact effect, run-over event, contact dropping at speed), IsAirborne (0x00235D48) and the
  controller hand-over (0x00230990 / 0x0023DF6C). The physics side goes through new
  `VehiclePhysics.h` calls: `RaycastVehicle` (vehicle kit instance: chassis, driver input,
  wheels), added/removed contact point events, constraints, `BodySetFixed`, `BodyOwnerEntity`.
  TODO: the definition (0x0022D44C ctor, 0x0022DD9C dtor, parser 0x0022F630/0x0022DFD8 and its
  element helpers 0x00229CC4-0x0022D3B4, slot 3 0x0022F860, Spawn 0x00234324), the entity
  constructor 0x00233728 and vehicle set-up 0x002331C0 / 0x0023099C-0x00232F00, Update 0x00238F78,
  PostUpdate 0x0023C168, ResetTransforms 0x002300D0 and the vehicle kit components
  (0x0023D800, 0x0023DF90, vtables 0x00B1B940/0x00B1B960).
* SimpleWheeledVehicle: SetTransform, SetVelocity, GetRigidBody (0x0075DBB4),
  GetCenterOfMass (0x0075DB90), OnHitReaction.
* CameraTrigger: occupant camera states (`CameraStateOf`, 0x0021612C), BuildCameraMode,
  DeactivateCamera and Update. The spline mode is created through `NewSplineCameraMode`
  (ObjectsHooks), which forwards to the camera module constructor 0x00108AF8.
  Entity type bits 74/75 (+0xC8 0x400/0x800) are taken for "vehicle" / "wheeled vehicle".

## Vehicle definitions (worker A, round 4)
* `Vehicle.*`: the vehicle definition chain. `VehicleCameraBlock` (0x002266C0, def +0xF0 / desc
  +0xB0: behavior "Normal" chase camera = `VehicleChaseCameraDesc` (layout of
  camera::VehicleCameraDesc), "default" follow camera = camera::CameraSettings, "Havok" two
  groups, "Ortho" = camera::OrthoCameraDesc), `VehicleDefDesc` (inline ctor 0x0075C364, parser
  0x00226FA8: targetingFlags, DeathAnim, InvulnerableTime, playerName, Team, <Camera>,
  <Damage>) and the `VehicleDef` constructor 0x00226A28. Registry bits: 0x400 vehicle, 0x800
  wheeled, 0x1000 hover, 0x2000 simple wheeled.
* `WheeledVehicle.*`: `WheeledVehicleSettings` (the plain fields, desc +0x2AC / def +0x2EC,
  grouped by element: Sounds, Controls, the chassis body element 0xC539E29C, driverInput,
  Steering, Engine, brake, Aerodynamics, VelocityDamper, TyreMarks, Disguise, Collision, Reorient,
  Combat), `WheeledVehicleDefDesc` (ctor 0x0075CBEC, parser 0x0022DFD8), definition ctor
  0x0022D44C / dtor 0x0022DD9C, factory 0x0022F630 (wired in entity/EntityDefLoader.cpp).
  `WheeledVehicleParts.*`: wheel parser 0x0022AD08 (havok wheel/brake/suspension names, the
  "inherit"/"name" wheel registry), <Axle> 0x0022C2B0, <Chassis> parse/copy 0x0022C840/0x0022C4A8.
  TODO: definition slot 3 (0x0022F860, vector code) and Spawn 0x00234324.
* `HoverVehicle.*`: `HoverVehicleDefDesc::Parse` 0x0023E590 and the factory 0x0023FA28 (wired),
  AlignBody 0x002430C8 (tilt with the acceleration when the flight model is off).
  `SimpleWheeledVehicle.*`: definition ctor 0x00244980; its parser 0x00244CF8 and factory
  0x00245A30 are still TODO.

## Vehicles (worker A, round 5)
* `WheeledVehicleDef`: bounds (slot 3, the chassis template's shape box), the physics templates
  0x0022FAA0 (chassis body with the chassis mass/friction/centre of mass in a fresh collision
  group, layer 12; one template body per wheel "rbDefName", layer 14) and Spawn 0x00234324.
* `VehicleKit.h` (new): the raycast vehicle kit as plain data (vehicle data, analog driver input,
  steering, engine, transmission, brakes, suspension, aerodynamics, velocity damper, wheel collide,
  tyre marks, driver status) = `RaycastVehicle`. `WheeledVehicle::CreateVehicleComponents`
  0x002331C0 / `SetUpVehicleComponents` 0x00232F00 and the helpers 0x00232B60 (data),
  0x002329DC (steering), 0x002327A8 (transmission; Havok's primary ratio formula, top speed in mph
  = engine field_34[0]), 0x00232650 (brakes), 0x00232360 (suspension). Per-wheel arrays are indexed
  axle * axleCount + wheel like on the console. The VehiclePhysics vehicle queries now read it.
* WheeledVehicle: CreateControllers 0x0023099C, CreateEffectInstances 0x00231208 (emitter clones
  "%s_clone", rate/speed saved and zeroed), CreateWheels 0x00231470 (Part = one wheel; parts is a
  deque), StartScripts 0x00231928 (gun/turbo/horn scripts = effects hashes 2/3/4; the old
  "rider script" +0x300 is the turbo script), CreateTriggerProxy 0x00230CA0 ("vehicle trigger
  proxy" sphere). Renamed: field_4B4 -> maxSpeedFullSteeringAngle, field_560 -> extraGravity,
  field_5A4 -> tyremarkPoints, field_5DC/5E0 -> triggerProxyRadius/Offset, wheel field_74 ->
  viscosityFriction, field_A4 -> steers, field_A8 -> torqueRatio.
* SimpleWheeled: parser 0x00244CF8 + factory 0x00245A30 (wired, element 0xA273E6E4), PostUpdate
  0x0024C230 (acceleration limit 5 m/s^2).
* SimpleWheeled round 6: the body is an hkpCharacterRigidBody (+0x19C and +0x1A0 hold the same
  object). ProbeGround 0x0024BD80 = getSupportInfo (vtable slot 5) + getGround (slot 6): grounded[0]
  supported, grounded[1] sliding, airTime (+0x1F8), groundNormal/groundDistance (+0x1E0/+0x1F0),
  stepSide (+0x1FC). IntegrateBody 0x00248470 (old TODO name "UpdateSounds"): gravity and impulses
  into field_4A0 -> setLinearVelocity(v, dt) 0x009D2460, the rotation to `chassis` as Euler rates ->
  setAngularVelocity 0x009D2378. The PC support query (VehiclePhysics BodySupportPoints/BodyGround)
  is a ray cast down through the shape, not Havok's.
* CameraBehaviorTrigger::OnExit 0x002194DC (definition +0xB0 behaviour kind added; ApplyBehavior
  0x00218DD8 still TODO: it copies blocks into camera mode internals).
