# sly/game notes for the lead

## Changes needed outside this directory
* `src/sly/SlyApp.h`: the app struct really runs to 0x5E40 bytes (frame stack +0xA0,
  frame time +0xA4, two 0x2EC0-byte player blocks from +0xB4 with the pad at +0xCC,
  cursors at +0x5E30, pause request +0x5E38/+0x5E3C). Until it is extended these live in
  `sly/game/AppRuntime.h` (`GetAppRuntime()`).
* `src/sly/SlyApp.cpp`: `AppEndFrame` (already tagged) should call
  `g_game->ResetFrameLists()` (0x00458B50, in `sly/game/SlyGame.cpp`) for phases 1 and 2
  instead of its TODO comment. I only changed the stub bodies (AppInit, AppShutdown) and
  added the includes they need.
* `src/sly/SlyMain.cpp` `GetFrameRing(SlyGame*)` can use a member of `sly::SlyGame`
  (`sly/game/SlyGame.h`) once the frame ring is added there.
* `sly/game/WorldInterface.cpp` holds TODO stubs for world-object accessors (positions, ids,
  alive flag, kill/release, level instance lookup, camera visibility). They should forward to
  the world module when it lands.
* `audio::BusAddRef/BusRelease` (AudioSystem.cpp) are no-ops until the engine audio bus object
  (use count at +0xB2, virtual Release slot 10) exists.
* Linking currently fails only because of `src/ape/world` (Matrix34FromBasis/Matrix34Mul are
  missing); nothing in this directory is involved.

## Work log

Entries below are in the order they were written; "TODO", "stub" and "not ported" were true then, that work is finished.

* 0x0045CC18 SlyGame::SlyGame (25 KB) and 0x0045B858 AppTick: not done.
* 0x00452058 Spawner::SpawnOne, 0x00453A68 SpawnGroup::PickSpawner, 0x00455038 character
  spawner loader (subclass ctor at 0x00061810).
* 0x00445A40 SoundQueue::Update, 0x00447860 mix apply, 0x004480D0 / 0x00447D88 sound zone and
  mix state XML loaders, 0x004AC820 WindInstance::Update (gust part).

## Uncertain identifications
* Game event types are only known by number (InitEventNN).
* Spawner setting properties are named from use; the property descriptor globals are listed
  next to each field in `SpawnerSettings`/`SpawnGroupSettings`.
* Tween easing 2 ("Overshoot") name is a guess from its curve.
* AppShutdown calls pad virtual slot 8 with 0; read as `StopRumble(0)`.

## File streaming / effect manager (agent2)
* `FileStreaming.*` (0x002E80C0-0x002EC2F8): stream groups (packed "Streaming/<name>.ftd"
  groups from the ASTF/ASTH/ASTD table, plain-file groups from the level definition's async
  file groups), per-type callbacks and factories (`RegisterStreamType`, called from
  SlyGame::SlyGame, not ported), the character pack prefetcher. The group prerequisite
  (`StreamBlob`, +0x14) is never created here; its layout is inferred. Group type 0x63C971C0
  (kept by CancelNonCharacterGroups) has no known name. `UpdateFileStreaming` should be
  called per frame (0x0047C2B8 / 0x00491710), `ClearStreamGroups` at level unload
  (0x0047E578), `CreateStreamGroupsFromLevel` from 0x0047C8A0.
* `FxManager.*`: walkers of the effect handle list and the camera shake queue of the
  manager at 0x00F64C38. `gameplay::StartCameraShake` and the LevelServices camera shake
  stub could forward to `FxManager::AddCameraShake`. Not done: 0x002EF7B8 (argument order
  unclear), the effect classes, effect creation (0x002F0E0C), shake update (0x002F27D0).

## Job manager records and loader (agent3, 0x002D9740-0x002DE1F4)
* The console's terms are the other way round from the port's type names: the 0x35C-byte
  records (`Job`) are its episodes (<Episode>: timePeriod, start/end movies, hub and hideout
  levels, collectible weights) and the 0x218-byte records (`Episode`) its jobs (<Job>:
  jobScript, movieOnJobComplete). The names were kept to avoid churn; see JobManager.h.
* `JobRecords.cpp`: per-profile progress accessors (state bits 3-4, completed 0x40, flags
  0x80/0x100 of unknown meaning, safe state bits 0-2, current stage byte), collectible counts
  (bottles +0x34 words, masks +0x64, treasures +0x7C, job states +0x1D0 of the profile
  record), the completion formula (0x002DB040) and stage advancement. `PlayerProgress` was
  corrected: 12 episode slots (0x1A0..0x1D0), not 0x20.
* The mask (0x0106819C) and treasure (0x01068184) tables are `ApeTSortedMap<CollectibleRecord*>`;
  nothing fills them yet (their loader is outside this range). A mask counts when its bit is
  set in the mask word of the episode named by its `foundIn` field.
* `JobManagerLoad.cpp`: constructor (12 episode / 144 job records), Scripts/Episodes.xml and
  episode file parsers, movie unlockables (`Unlockable`, replacing the old stubs), movie
  entries and the entity index table (element/attribute names marked NOTE where unknown),
  job script loading into library 0x7719A548, level start. Not ported: the package streaming
  of a job (0x002D9A14-0x002DA5E0, load state +0x1FC), 0x002DDAB0 ClearGoals (still the
  `JobManagerCleanup` stub), 0x002DE258 HUD bottle counter, 0x002DE41C-0x002DEA50 goal
  selection/teleport (game world player block).
* Job texts: ShowVarText (0x00089048) stores its text in the running job and ShowText
  (0x0007AE74) reads it back (`Episode::StoreText/LoadText`); the levels services
  `TextDisplayShow*` now forward there.
* 0x00F64C24 (30) is the default clue bottle count (`g_defaultBottleCount`).
* Collectible spawning (0x002DF010 masks, 0x002DFAA0 / 0x002DFC2C treasures and safes) uses
  spawn groups 0xFB673D64 (treasures) and 0x5E69B571 (safes); their names are unknown. The
  safe table is 0x010681B4 (`SafeTable`).

## Goals: base class and type ids (agent1, 0x00769xxx-0x0076Bxxx)
* `goals/Goal.cpp`: the base constructor 0x00769BD8 now copies the full parse
  description (`GoalDesc`, laid out from what the constructor reads; the parser 0x00322D88
  that fills it is not ported) and the destructor 0x00769480 frees the same members. The
  console goal also derives from the event-listener base (vtable 0x00B21A30, ctor 0x0048F27C,
  dtor 0x0048F6B0, not ported); `GoalStopListening` stands in for its destructor.
  `JobTakeGoalSaveSlot` (GoalHooks) is the job's goal counter (Job +0x04 top 12 bits).
* `goals/GoalTypeIds.cpp`: every goal class's type id (slot 3), GoalSet, the penguin goal
  base and the health monitor / score destructors. The two goal classes with ids 0x22
  (vtable 0x00B1EDE8) and 0x23 (0x00B1EFD0) are not ported.

## Job manager and goal parser (agent3, later pass)
* `goals/GoalParser.*`: the goal XML parser 0x00322D88 (`ParseGoal`: common attributes, nine
  checkpoints, hints, `<Script>` children with their text bindings, cycling texts, factory
  table by element name), group options 0x00321D3C, script slots 0x00322AC0, GoalSet,
  GoalScore, OperationMousetrap and fishing factories. Still TODO: 0x003373E8 (class of vtable
  0x00B1EDE8), penguin montage 0x003396A8, binocucom photo 0x0032B358, shooting gallery
  0x0033DC0C, bartender 0x003292C8, QTE 0x0033A520 (their `Create*` stubs return null).
  Attribute names were recovered by hashing string pairs; the rest keep their hash.
* GoalDesc: `field_70` holds checkpoint names [0..8], respawn entities [9..17] and Y offsets
  [18..26] (floats); `checkpoints` (+0xEC) are the checkpoints' "associatedPlayer"; the four
  `blobs` are nine-bit sets (respawnAt / attachToSpline / teleportTo / attachToWall).
  `field_134` is the float "hintChance". Hint element kinds: trigger 0, Interactive 1,
  Spawner 2, SpawnerGroup 3, laser 4, LaserField 5, laserGroup 6, teleporter 7 (the enum names
  in Goal.h for 4-6 may be swapped).
* `goals/JobStreaming.cpp`: streaming of a job's goal file and script files (0x002D9A14-
  0x002DA718); `JobManager::LoadJobScripts` now reads the streamed copies.
* JobManager: ClearGoals, goal selection/placement (0x002DE41C-0x002DEDB4), job start
  bookkeeping and pending start state machine (0x002E0008-0x002E1F44, 0x002E0C38), character
  and hideout queries, completion percentages, trophies (entity found, penguins, arcade
  scores, treasures), job completion 0x002E5414, goal failure 0x002E5DD8 (wired to the goal
  hook), respawn 0x002E3AEC. The game world parts (players block, playable characters, point
  instances, state machine, level requests) are hook stubs in JobManager.cpp.
* `SlyGame` gained the player goal list (+0x10C0) and the job state word (+0x1074).
* `PlayerProgress` grew the fields these use (costume choices +0x160, arcade tables +0x260,
  unlock entries +0xD60, notification word +0x15C, counters); `Reset` (0x000ADE04) builds a new
  profile. `jobStates` holds 144 entries (it overlapped the arcade tables before).
* Not done here: HUD bottle counter 0x002DE258 and the other HUD text users (need the HudObject
  text fields 0x003632C8 / 0x00363A3C), 0x002DF198, 0x002E4040, 0x002E4750 (end-of-job state),
  0x002E4AAC, 0x002E58C8, 0x002E5C68, 0x002E70B8, 0x002E74C8, 0x002E7588, 0x002E7694.

## HUD elements (agent3, later pass, 0x0035695C-0x00381758)
* `hud/HudManager.*`: HudObject now carries the real base layout (+0x0C name .. +0xA0 state)
  plus the fields of the common element (+0xA4 text .. +0x18C state word) that the existing code
  already used; base constructor/destructor, Update (placement), Refresh, SetActive, stack offset
  slides and priority insertion (EnterStack), hide queue (0x0106C240), the show/intro/outro state
  machine (PlayState, BeginShow, ShowTimed, ShowText, PlayIntro), text field helpers, busy
  element, enable-all. `GuiIsPlaying` was really "object visible" (ApeObj flags bit 15): renamed
  `ObjectVisible`; HudObject::gui is now `object` (ape::world::ApeObj*).
* Element classes: `HudElement` (0x00B1F6B0, common element with text fields, spring and hold
  time), `HudPopup` (0x20), `HudScreen` (2), `HudPrompt` (0x40), `HudSubtitle` (0x4000, timed
  lines), `HudArElement` (0x20000). The type-bit factory 0x0035AC7C is not ported (needs the other
  seven constructors: 0x00356BA0, 0x00357DC4, 0x00358760, 0x00358B64, 0x00359284, 0x003599C4,
  0x00359E08, 0x0035A3A0).
* Definition stand-in `HudObjectDef`: several kinds reuse the same offsets for different data
  (text fields vs prompt objects, defaultFade vs the screen's hide flag); those overlays are
  separate members with NOTEs.
* `JobManager::UpdateBottleHud` (0x002DE258) uses the HUD text; the counter is "BottleCounter".
* Not done: meter elements (vtables 0x00B1F758/0x00B1F790, created by 0x00364980/0x003651F0),
  the remaining element classes' Update functions (2-5 KB each), the factory, 0x00365F28 /
  0x00366710 (HUD per-frame update), 0x00367C20, 0x00368360.. (the 0x214-state element family).
* Hooks: `hud/HudHooks.*` (world callback lists, placement query, anchor stack refresh, object
  cloning, LOD, sounds, confirm button, continue, player HUD colour).

## agent2: game messages, callback lists, audio controls
* `GameMessages.*`: game message queue (128 records, 0x010BA138) and listener registry (256
  nodes 0x010BAB38, key map 0x010BB738): Register/Unregister (0x0048FA54/0x0048F298),
  HasListeners 0x0048FC68, Post 0x004705F8, PostToListeners 0x00470660, in range 0x0048F90C,
  Dispatch 0x0048F800, `GameEventListener` (vtable 0x00B21A30, 0x0048F27C/0x0048F3F8/
  0x0048F6B0/0x0048F548). `entity::EntityMessage` is the queue record (sender, receiver, id,
  argument, toEntity). Hooks in EntityHooks/AIHooks/KnowledgeHooks/GameServices/
  ComponentHooks now post through it; SystemCracker's listener derives from GameEventListener.
  Goals and MinigameListener still use their own stubs (not converted). Nothing calls
  `DispatchGameMessages` yet (the game update 0x00491710 is not ported).
* `SlyGame` callback lists (+0x128480, 13 lists, 5..11 cleared per frame): AddCallback
  0x0046B5F8, RemoveCallback 0x0046B7A4, ForgetEntity 0x0046B6CC, RunCallbacks 0x0045900C.
  NOTE: the console calls the callback with the context in r4 and dt in f1 (r3 is not set up);
  the port calls fn(nullptr, context).
* `ObjectHelpers.*`: geometry material lookup 0x004A59B4/0x004A5A48, depth-always 0x004A5B80,
  hierarchy LOD 0x004A5C20 (+visitor 0x004B00EC), name search 0x004A5AE8 (+visitor 0x004AFCB4).
* `AudioControls.cpp`: voice registers/position/level, pause groups, output channel count, bus
  fades, category/tracked voice queries, audio heap (0x0044D880). New AudioBackend virtuals for
  the library calls; Voice gained the volume/position fields 0x5C..0xD0.

## HUD meters, frame update, physics memory (agent3, third pass)
* `hud/HudMeter.*`: health meter (type 8, vtable 0x00B1F758) and POW meter (type 0x10,
  0x00B1F790) with their manager functions (CreateMeter, meter A/B/POW rebuilds, owner meters,
  second bar), global anim script helpers (0x00364408 / 0x0036E568). The meter fill is the U
  scroll of the fill geometry's first material: `agl::AglMaterialAnim` is now laid out in
  AglResources.h (three 0x30-byte channels).
* HudObject: `targetValue/shownValue` were really the meter hold time/timer (renamed
  `meterHoldTime/meterHoldTimer`); `meterOwner` and the HUD context value are entity pointers
  (`hud::SetContext(entity::Entity*, name)`, wired from the AI hooks).
* HudManager: lifetime scripts (0x0035BD08/0x0035BFB0), per-frame update 0x003655D0
  (`UpdateHud`), unload 0x0035B668 (`UnloadHud`), suspend/resume 0x00366E20/0x00367018,
  element cloning 0x003677C4/0x00367900. `hideList` is really a destroy-at-end-of-frame queue.
  The definition map (0x0106C210) and HudObjectDef::typeMask (+0x50) and the meter definition
  overlays are new; nothing fills them until the definition loader (0x0036196C) is ported.
* Still TODO: the text override animation 0x00363B78 (stub `UpdateTextOverride`), the type
  factory 0x0035AC7C (needs the seven element classes 0x00356BA0..0x00359E08), the 0x214-state
  element family (0x003686D0..0x00368D78), callers of UpdateHud/UnloadHud in the game update.
* `HavokMemory.*`: the physics block router ("gmHkMemory", 0x00354F60-0x003554D4). Blocks carry
  a small header on PC (the region heap does not own an address range).
* Save: `save/GameSettings.*` (options block at game world +0x1030: page defaults, save system
  start-up/shut-down), BuildSaveDescription 0x000AE78C. PlayerProgress gained +0x24/+0x2C (last
  episode id / last job name, used for the save subtitle).
* Job manager: StartJobFromHubByName 0x002E1DB0, safe callbacks 0x002E74C8/0x002E7588 (the
  console passes the safe's cracking session; the port takes the player / state directly).
  0x002E7694 and 0x002E70B8 (the other safe callbacks) and 0x002E5C68 (mask counter text; the
  pointer passed where HudObject::ShowText has `flag` needs checking) are not done.

## agent3, fourth pass
* `hud/HudRadar.*`: element of type bit 0x8000 (vtable 0x00B1F9C8): its own show/hide state
  machine (0x003686D0-0x00368D78, flag word +0x214), Refresh/SetActive/destructor and slots 6-8.
  Constructor 0x00357DC4 done elsewhere; PlaceBlip 0x00381ED0 done (agent3); Update 0x00382308 done (UpdateBlips / UpdateBottleBlips).
* `hud::UpdateTextOverride` (0x00363B78) is the coin counter count-up ("Game.MonetaryCollect.
  CoinCounter.*" tuning); HudTextOverride fields renamed. `ProfileCoinCount` is a HudHooks stub
  (profile record +0x70).
* JobManager: ShowMaskCount 0x002E5C68 (total in `g_maskCounterTotal`, 0x010682A4, never set
  yet), OnSafeSessionEnded 0x002E7694. 0x002E70B8 (bottle pickup callback) still TODO.
* Goal type 0x22 (0x003373E8, vtable 0x00B1EDE8, 0xBB0 bytes) is a penguin goal over five
  spawners named <base>+0..4 (spawn manager map); not ported.

## agent2: audio mix
* `ApplyMix` 0x00447860 blends the mix and hands the group volumes to the
  sound library (`AudioBackend::SetGroupVolume`; groups: sfx 0x9FFFFFF9, music 0x60000004, dialogue bit 1). The volume
  sources (0x00F65B40..0x00F65B4C, option volumes 0x010AED90/0x010AEDDC/0x010AEE28/0x010AECF8)
  are `g_volumeSettings`; their writers are not identified. NOTE: GameplayWorld.h calls
  0x00F65B4C the time scale, but here it scales dialogue volume; one of the two is wrong.

## agent2: game world model (SlyGame layout, pass 5)
* `SlyGame` now derives from `gameplay::StateMachine` (4 layers, 0x80 bytes of state data;
  console vtable 0x00B21A00: dtor 0x00466860, Begin 0x004682C8, Update 0x00469D98, GetState
  0x0046B5DC, OnMessage 0x00491710 = the game shell update). Layer 0 is the main state, layer 1
  its sub state. Main state requests go through a transition (+0x32: 1..11 running; sub state
  requests are held in +0x31 meanwhile): `RequestMainState`/`RequestSubState`/`ChangeState`
  (0x004665C0). GetState(0) returns the requested main state (+0x30); the real state is
  `m_states[0]`. `EventTime()` is the bit pattern of the layer-0 timer (the console's "clock"
  at +0x0C was the state machine's timer array).
* Layout (SlyGame.h, offsets in comments): save data at +0x50 (`progress`, the profile's
  `game::PlayerProgress`; `CurrentProgress()` now returns it), pending counters +0x1028,
  options `GameSettings` +0x1030, nine `GamePlayer` blocks of 0x20C80 at +0x1070 (character
  +0x08, spawn transform, goals +0x50, power meter +0x64.."Game.Player.Power.*", 4096-event log
  +0x70, 64-event deferred log +0x20474), render targets (+0x128168 main view, HUD_3D,
  PostHUD_3D/2D, SplitRender%d), level params +0x128164, cutscene queue +0x12820C, listener
  weight +0x128270, screen fade +0x128290, slow-motion/audio ramps +0x1282A4/+0x1282C0, DoF
  animation +0x1282DC, bloom noise pulse +0x128308, desaturation queue +0x128334, blur
  animation +0x1283A8, dialog block +0x1283C0, return-treasure microgame +0x12847C, callback
  lists +0x128480, time scales +0x128588/+0x128594.
* The gameplay hooks StartColorFilter/StartDepthOfField/StartFocusPull/StartExposureRamp were
  really the blur animation, the slow-motion (+audio) ramps, the DoF animation and the screen
  fade; they now forward to them (GameplayWorld.cpp). SetLetterbox, PadAxis,
  GameWorldPostEvent (= `SlyGame::RecordEvent` 0x00482D14) and GameWorldRestartState
  (0x00488D68) are wired as well.
* 0x00F65BE8 is the spawn manager (ctor 0x004518D0 sets it), not a GUI manager as some hook
  comments say. 0x00F65C88 is the "Common.Fade" object (`g_fadeObject`).
* Post-process effect fields added (AglPostProc.h): DoF (+0x14 near blur, +0x18 focus, +0x1C
  range, +0x20 intensity, +0x40 quality), blur (+0x14 quality, +0x18 amount), desaturation
  (+0x14 amount, +0x20 colour, +0x30/+0x34 modes), bloom noise +0xA4 pulse amount.
* `tuning/GameTuning.*`: the game shell's tuning variables (StaticInit 0x0049B558).
* `LevelFiles.*`: LevelData.Level.Havok*/Entity/LevelParams file loaders (arena 0x010B7834);
  IffChunkHandlers got GOAH/ENTH/ENTD/LVLH/LVLD; `LevelParams.h` stands in for the 0x15D0-byte
  level params object (parser 0x00481A88 still a stub).
* `gameplay/ReturnTreasure.*`: the return-treasure microgame (ctor, shutdown, reset, stop,
  complete, pause, HUD); Start 0x00424FB8, Update 0x00426380 and the placement 0x00425F18 /
  0x0042685C are TODO (vector code past Ghidra), as are the targeting component flags it sets.
* Still open here: the game update 0x00491710 and its menu/transition helpers (0x00470750
  OpenMenu, 0x0047C8A0 level start, 0x0047E578 unload, 0x00479400, 0x004734E0/0x00476C70
  options menus, 0x00484BE0/0x00484858 player placement, 0x0048B810 cutscene queue,
  0x00488DF4/0x004890A0/0x00489328/0x00489A60 dialogs), SlyGame ctor/dtor/Begin/Update
  (stubs; the ctor's script command registration exists as RegisterLevelScriptCommands),
  AppTick 0x0045B858, the penguin minigames (0x004003A0-0x0041FB9C).

## agent3, fifth pass
* `FxEffects.*`: the play request (FxManager::Play 0x002F0E0C) and the effect descriptions
  (head: kind, owner time scale, object). Kinds: object shake (ctor/dtors/slot 2/tick callback;
  the vector tick 0x002F4A38 is TODO), motion trail (fully ported against
  `agl::AglMotionTrailEffect`, effects[8] of the main view's chain; object draw 0x005A1548 is a
  stub), trail / geometry display / delayed copies ("FXDly%02d_%s") only stubbed constructors.
  FxEffect::value is the owner's time scale (FxManager::SetTimeScaleOn 0x002EF7B8, called by
  Entity::SetCullDistance 0x000DAB90, which therefore really sets the time scale).
* `hud/HudModelSlot.*`: 3D models shown by the HUD (0x0036A504/0x0036A5F0); the "colour style"
  records are really model styles (Entity / Camera / IdleAnim attributes).
* HudRadar: SetAlert (0x00384750) and the follow element block toggle (0x0029F428; element
  name 0x00F64D3C is `g_followElementName`, never set yet).
* HudSelectionMenu (upgrade list): ShowTimed 0x003780E0, RefreshRows 0x0037744C, Update 0x00378540,
  DrawFields 0x00379960, PlaceRows 0x00379B90 and their callbacks, comparator 0x00389C5C. The
  icon table 0x00F64D68 maps the upgrade's character (Sly, Bentley, Murray, one unknown) to an
  icon object. Upgrade state bits (game world +0xFBC + index: 1 available, 2 purchased, 4 new)
  are agent2's `UpgradeStateOf` (sly/game/Upgrades.*, kUpgrade_Bought / kUpgrade_New);
  purchase/afford (0x0049E0DC/0x0049E268) and the coin count (game world +0x70) are HudHooks stubs.
* Penguin minigame base: Reset 0x003F61DC, Slot21 0x003F606C (slot 9 0x003F63D8 is TODO).

## agent2: pass 6 (sequence commands, app input, anim script, world)
* Sequence commands (gameplay/SequenceCommands3.*): LookAt (0x0042FF28..0x004302C0), MoveCamera
  (former "CameraOrbit", 0x00430A64..0x00431030; the script's attribute 0xC8FDDD9E is the look
  point, so `SequenceAddMoveCamera` gained it), HudType (binocucom conversation screen,
  0x00437F24..0x004382D8), dialog stream Execute/Update (0x00432AB4/0x00432E08). New gameplay
  hooks: EntityTransform, camera manager transform/fov, binocucom portrait/visibility/speaker.
  Still open: ArcQte/ActorQte (camera mode stack, root motion), SetPosition 0x00439348 and
  SpawnEntity 0x00439FD0 (vector placement code).
* AppPlayer::UpdateInput 0x0045B1E8 (stick as d-pad in menus with UI.KeyRepeat.Mode0..6, motion
  history, GUI pointer from the pad pointer or the stick), PadMotionHistory::Collect 0x0046426C
  (the history lives at app player +0x50; 360 samples written twice). `field_D0` is the GUI
  pointer (floats). PollSystemState's out-of-line copy is 0x0045C6AC.
* SlyGame: SetSplitScreen 0x00457328, DrawScreenQuad 0x004578F8, ShowPickup 0x004836E0 (pickup
  types Health/coins/Time/mask/Bomb/POW; the caller 0x00202180 passes definition +0x1AC/+0x1B0),
  GamePadFilter 0x0048AFC4 (GUI pad mask 0x010B7830 = `g_guiPadMask`, set by the unported game
  update; 0x00F9D1C4 = `g_menuInputBlocked`, writer unknown). `menuInput` (+0x1285CC) is the
  GuiPadInput copy.
* Spawners: OnSpawnedRemoved 0x00455F54 (slot 8), SpawnGroup::PickSpawner 0x00453A68, AI
  spawner loader 0x00455038 (levels/ai). `CharacterSpawnerEnemyKind` (AI setting class
  0x9F641DC8 and its flag 0x00F94B84) is a stub returning 0. SpawnOne 0x00452058 is still open
  (Ghidra truncates it; 4.8 KB).
* File streaming: AudioStreamFile Start/Update/Cancel (0x00446A68/0x00446590/0x00446D50).
* Not ported, depends on the voice start 0x00444610 (3 KB, positional/emitter set-up, library
  params 0xDC bytes): PlaySound2D 0x0044A374, 0x0044C474, 0x00443EC0, SoundQueue::Update
  0x00445A40 (+0x004454B4, 0x004451EC), bank filter 0x00445C94 (SoundDef +4 is its bank).

## agent2: audio voices, queue, banks (pass 7)
* `AudioVoices.*`: voice start 0x00444610 (exclusivity groups = tracked voices with priority,
  distance model of `SoundDef` +0x08..+0x28, zone occlusion through the listener's sound zone
  trigger, doppler, the 0xDC-byte library block = `LibraryVoiceParams`), mix compute 0x00442478,
  library block build 0x00441D68, PlaySound 0x0044C474 / PlaySoundWithParams 0x0044A374, voice
  hold 0x00443A78, UpdateVoiceParams 0x00443CE0 (was misread as "GetVoiceParams"), request hand-over
  0x00443EC0, SoundQueue::Update 0x00445A40 (+0x004454B4, 0x004451EC, 0x00445C94), per-frame
  `UpdateAudio` 0x0044B310, reverb zones 0x004473C0, positional update 0x00442C10.
  Azimuth/elevation/spread/doppler pitch are integers on the console (raw int stores).
  Nothing calls `UpdateAudio` yet (the game update is not ported).
* `SoundParams` fields are named now: +0x30/+0x34 exclusivity group/priority, +0x38 flags
  (`kPlay_*`), +0x3C sound volume entity (polled sound zone trigger, weight +0x1E4), +0x40
  attenuator (AmbientSoundTrigger, slot 80 0x00211DF0 returns its falloff). `SoundRequest`
  +0x68 is a VoiceId to resume (was "owner"), +0x48 is params.flags.
* `SoundEntity` +0x160 is a float volume (2D emitters), not an attachment.
* `AudioBanks.cpp`: SBKF..SVOD chunks, sound parameter records (field names from the IFF
  reader's debug strings), music state tables, `LoadSoundBankFile` 0x00446EE4, `FreeSoundBank`
  0x00449244. The "global banks" list was the registry itself. `AudioTuning.*`: "Audio.*" tunings.
* The "bus fades" of AudioControls (0x010AF09C..) are really the three multistate music
  registers (`MusicRegisters()`). `AudioMusic.cpp`: music start 0x0044A3D4, music update
  0x0044A970 (sneak level rises while the player is a character, excite while the AI manager is
  alerted; "Audio.MultistateMusic.*" thresholds), level reset 0x0044A0C0 / shutdown 0x004495D8,
  audio system start 0x00448C10 / stop 0x00449A98 (nothing calls them yet).
  `AudioFileCallbacks.cpp`: the library's file callbacks on plat::File (0x0044C10C..0x0044C374).
  Voice rate/pitch/low-pass 0x0044CB18/0x0044CC08/0x0044CCF8, group playback rate 0x0044D740.
  Still TODO: 0x0044C888/0x0044C9D0 (library sub-voice queries, caller 0x003D75A8), the FIOS
  stream callbacks 0x0044FF68..0x00450670, Havok phantom resize 0x0044DD50, the empty
  0x0044BCDC / 0x0044D9DC (called from SlyGame::Begin and the level unload).
* Spawner::SpawnOne 0x00452058 is still open (4.8 KB, setting reads through property
  descriptors). Descriptor map (value pointer = base + 0x10, stride 0x18, order of
  SpawnerSettingDef::InitParams): SpawnObjName 0x010AAFF8 .. IsSpawnField 0x010AB0E8,
  ForceUseSpawnerNameAsObjName 0x010AB190, LockToWorldY 0x010AB2C8, EntityDefName 0x010AB310,
  SettingName/Alt1/Alt2 0x010AB328/340/358. `Spawner::RandomSpawnPoint` 0x00451E80 = random point in
  the spawn field object's local bounds (ApeObj +0xD0 -> +0x10/+0x20), flattened with
  UseSpawnFieldCenterPlane, transformed by the object matrix (+0x50).

## agent2: app tick (pass 8)
* `AppTick.cpp`: AppTick 0x0045B858 (viewports on output resize, system notice popup over the
  game (`SystemOverlay` 0x010BA024.., `GuiPopupState`), frame clock start, input, pad
  disconnect pause (system flag 0x100), game update (dt 0 while suspended), GUI and audio
  updates, engine update, audio/movie pause on suspension), SlyGame::HeldFrameObject
  0x00458D6C. `UpdateAudio` is now called every frame. Not ported: the frame submission
  0x0045A9B8 (`SubmitFrame` stub), the GUI movie pause 0x004D2284 (Bink), the frame ring's
  draw list begin/end, SlyGame::Update 0x00469D98 (calls UpdateHud) and OnMessage 0x00491710
  (calls DispatchGameMessages).
* `ape::BeginClockFrame` 0x005DB6B8 takes the measured frame time from 0x010C5A64
  (`g_measuredFrameTime`, writer unknown).
* Spawner::SpawnOne 0x00452058 is still open (Ghidra gives nothing; ~1200 instructions).
## agent3, eighth pass (goals)
* GoalQteGame: configuration parser (0x0033A520) and constructor (0x00339BB0). Events, animation
  sets ("iD"), COMBO script states, prompt levels, button info, Controllable and General. The
  EVENT type name is read from "iD" like the console. 0x0033B9F8 (bad instruction data) is TODO.
* GoalSpawnerHunt: SetStatus (0x00338ABC), CollectMarkers (0x00338950), PlaceSpawned
  (0x00337690; neighbour table 0x00F64C48, game random), TypeId. HandleMessage 0x00336AE8 and
  Update 0x003379A0 are TODO (camera/HUD calls).

## agent2: game world frame, state machine, frame submission (pass 9)
* `SlyGameUpdate.cpp`: SlyGame::Update 0x00469D98 (slot 4): post effect ramps, god ray fade
  (+0x128324, `GodRayFade`), main-state transition steps (+0x32, see `UpdateTransition`),
  GUI pad mask and cursors, time source, frame-rate clamp ("Debug.Clock.ClampFreqMin/Max"),
  time scales, state machine update or (time stopped) the sign-in / no-pad notices and
  `UpdateHud(0)`, "InGame.HUD", the audio listener (`listener` = the old field_128230; its
  translation was the separate listenerPos, which overlapped it) and the cursor anchor
  (+0x1286AC). Loading screen texts 0x004A7B30/0x004A7EC0. `TimeSource` is now a small class
  (slot 4 update, transform +0x50, fov +0x90). The +0x1286A4 object is the AR server.
* `SlyGameStates.cpp` / `SlyGameFrontEnd.cpp`: SlyGame::OnMessage 0x00491710 complete:
  state entry/exit, the front end (start screens, settings load/save, logo, splash movie,
  title, continue/new/load/delete, movie lists, prompt), the movie states 2/3 and the level
  sub states (start, loading done, play, cutscene return, player down, reload, travel, dialog,
  summary, job failed/finished, modal box), then the per-frame systems (UpdateHud,
  DispatchGameMessages, entity jobs, spawner, AI, lasers, sequencer, scripts, callbacks,
  level world...). Still a TODO stub: UpdateLevelGate 0x0048CF08 (the pause menu pages'
  per-frame logic: item wheels, quick menu, save/load/settings pages, prompts) and OpenMenu
  0x00470750. Unported callees go through `GameStateHooks.*`.
* Main state 1 is the level (the old `kMain_Loading` name in SlyGameMenus.cpp is wrong).
  State data layouts shared by the shell files: `SlyGameStateData.h` (travel dialog, modal
  box = movie pages with subtitles from `MovieEntry`, movie state data).
* HUD hashes now known by use: 0x63C9F89B switch screen (= `hud::g_promptScreenName`),
  0xD25005CA / 0x436FF9AB loading screens, 0xC2AB44C8 pause screen, 0xB04A42B6 cutscene
  screen, 0x2E308698 front end title, item wheels 0xCE17199B/0xD5F9E8E5/0x87D9CFF2/0xB4ACB011.
  `HudManagerState::flagF64CC8` was the open item wheel pointer (`openWheel`).
* 0x010B8A64 is the tuning "Game.LanguageSelectEnabled" (Localization.cpp calls it
  g_forceLanguage); 0x010B8A18 is "Game.StartScreensEnabled".
* `SlyGameRender.cpp`: the frame submission 0x0045A9B8 and its passes (0x00459100-0x0045A6F8,
  `RenderPass` with double call-buffer blocks; end-of-frame flips 0x00737278 / 0x0078896C).
  `FrameBufferPair` now holds `ape::ApeCallBuffer`s (the old FrameBuffer struct was the same
  object). The frame ring (+0x1285E4) is modelled but never created (constructor missing),
  so the passes record calls but no draw-list views yet.
* `SunAnimation.cpp`: level light snapshot/restore 0x0042A480/0x0042A740 and the sun turn of
  character state 7 0x0042A8B0 (`SunLightSettings` grew colour/intensity/flags).

## agent2: level entry, players, dialog (pass 10)
* `SlyGameMenus.cpp`: SlyGame::EnterMainState 0x0047C8A0 (now takes the entered state):
  Havok level set-up, pending level -> `levelDef`/`levelWorld`, "Scripts/UI/<FrontEnd|InGame>.xml",
  stereo from the level, local player blocks, file lists (animation/skeleton/skeleton map
  files), streaming groups (shared packs unless LevelParams bit 26), the level game mode
  (mechanic kind 1..4), track player, each block's character definition and power meter, the
  front end's camera/entities, menu sounds, AR server. New hooks in `GameStateHooks.h`
  (anim streaming 0x00341A78/0x003430F8/0x003451C0/0x00348B54/0x00349EAC/0x0034A8DC, spline
  kinds 0x004A1244, track player 0x0031F6D8/0x0031FB90, water grid 0x00428F34, level pools
  0x0042ADA0, suspend distance 0x00F64734 and AI switches 0x010DDAD4..).
* `SlyGamePlayers.cpp`: SpawnPlayers 0x00486854 (companions of the tracked goal spawned as
  paused entities "PlayerNN_Controllable"), ConfigureCompanion 0x004865EC, SwapToCompanion
  0x00486FF4, UseGoalCharacters 0x00487670 (wired to `game::GameWorldUseAssociatedPlayer`),
  SwitchPlayerCharacter 0x00484BE0 (wired to `game::GameWorldSwitchPlayerCharacter` with the
  console's arguments), SetUpWindowSilhouettes 0x0046B9F8 (was "StartLevelEntities": the
  `BorrowedEntities` records are the window silhouettes: geometry, material, camera, colours,
  four hidden characters).
* CharacterDef::linkedDefs (+0x58C) hold the stream group ids of the character packs, not
  definitions; the shell casts them (`CharacterPackGroup`). The top byte of Entity::flags is
  the player slot (placement bits 21-28).
* `SlyGameDialog.cpp`: UpdateSpeakerDialog 0x0048A6B0, the freeze screen of sub state 8 (tracker
  list or text element, amount count-up with "Game.MonetaryCollect.FreezeScreen.*", coins fly
  to the coin counter). `DialogState` +0x9C/+0xA0 are HUD element pointers.
* Tuning addresses: 0x010C8054 Audio.DefaultMenuSoundBank (objects every 0x4C:
  0x010C80EC FreezeScreenMixState, 0x010C8138 crossfade, 0x010C8184 FreezeScreen.DelayTime,
  0x010C81D0 CountDuration, 0x010C821C MovementDelayTime); 0x010BC128/0x010BC178/0x010BC1C8
  Game.Player.Power.Max/Recharge/RechargeFast.
* Spawner::SpawnOne 0x00452058 is still open: it reads many more spawner setting values
  (spawn object name, scatter, speeds, angular velocities, LockToWorldY, setting names) than
  `SpawnerSettings` models, and the spawner association hook (`g_saiAssociationHooks`) is not
  connected, so the port's spawners never get real settings yet.

## agent2: menus, level gate, spawner settings, level data (pass 11)
* `SlyGameMenus.cpp`: OpenMenu 0x00470750 (page GUI table 0x00F65E70; page names options,
  options_game, ..., cloud, upload, download), helpers BeginMenuBackdrop/EndMenuBackdrop/
  PauseUnderMenu/StopWorldForMenu. `MenuMovieList g_menuMovies` and `g_darkScreenWasOn` live in
  SlyGameStateData.h.
* `SlyGameMenuGate.cpp`: UpdateLevelGate 0x0048CF08 with untagged page helpers (item wheel,
  pause close, menu movies, auto save, load, save, settings). Map screen show/hide
  (0x00386560/0x00386140) and cloud upload/download page updates (0x00475F70/0x00472470) are
  TODO stubs in `GameStateHooks`.
* `SlyGameShell.cpp`: SlyGame::Begin 0x004682C8 (trophies, Havok memory, settings, pad audio,
  GUI, save system, upgrades, awards, level list, audio, wind, state machine, start options);
  AppInit calls it. CheckPreorderUnlock 0x00467E68 and CreateGadgetViews 0x00467050 are TODO.
* `SpawnerSettingsRead.cpp`: the entity spawner, AI spawner and spawner group association
  callbacks are installed in `g_saiAssociationHooks`; settings copies are cached per Setting.
  SpawnerSettings gained spawnObjName (moved from AISpawnerSettings), forceSpawnerNameAsObjName,
  lockToWorldY and settingNames[3].
* Spawner::SpawnOne 0x00452058 is still not ported. Decoded outline: spawn point matrix, or
  RandomSpawnPoint 0x00451E80 (also open), then LockToWorldY keeps it upright; the object name
  is the spawner's own (ForceUseSpawnerNameAsObjName) or SpawnObjName; with SpawnDefName the
  definition is found and placed as an actor (0x00735604, physics placement 0x000CC4D4, random
  speed and angular velocity), otherwise a setting name is looked up (the random Alt draws are
  vestigial) and built as Sly_Teleporter (TeleporterDef/DestObj/DestLevel) or TeleporterActor
  (0x001EB478); the tail updates the spawned list, the group counters and events.
* `SplineKinds.cpp`: SplineKindOf 0x004A1244 (tag set 0x922D3BD1 "type" through the byte table
  0x00AEB576, else the second word of the name) and CreateTaggedSplineInstance 0x004A22D8.
* `SlyGameLevelParams.cpp`: ParseAnimGroup 0x0047F588; LevelParams::AnimGroup now has its
  animation list, points (two vectors, a hash, a float, seven flags), rotation quaternion
  (degrees x/y/z) and settings. Most attribute names are still hashes.
* Audio: VoiceStreamPosition 0x0044C888, VoiceStreamLoops 0x0044C9D0 (new backend virtuals),
  SetPadAudioOutput 0x0044BCDC, OnLevelAudioLeft 0x0044D9DC (end of LeaveMainState).

## agent2: spawner, cloud pages, start-up (pass 12)
* `Spawner::SpawnOne` 0x00452058 and `RandomSpawnPoint` 0x00451E80 (SpawnManager.cpp): the
  spawn point's world frame (upright with LockToWorldY), the object name (spawn point's or
  SpawnObjName), then a definition spawn (a launchable target gets a Item placement with
  speed/spin/scatter: new SpawnerSettings fields noCull, spawnSpeed(+Variance), angular
  velocity (+variance), scatterRange) or a "Sly_Teleporter" setting built as TeleporterActor; the
  tail does the auto-reset/off-screen flags, NoCull, the tracked list, the group counters and
  the spawn callback. `ownerValueA/B` are now `onSpawned/onSpawnedData` (a callback and its
  data; SetSpawnerValues takes them). NOTE: the spawner back-pointer the console writes into
  the placement (+0x74) is not kept (32-bit field). Hooks: `SpawnedListenerQuery` (listener
  slots 31/34/35) and `SpawnedDisableCulling` in WorldInterface (stubs).
* Cloud pages: `SlyGame::UpdateCloudUploadPage` 0x00475F70 / `UpdateCloudDownloadPage`
  0x00472470 (SlyGameMenuGate.cpp). The transfers `CloudUploadGame`/`CloudDownloadGame`
  (0x000AFE94/0x000AFFD0) are stubs in GameStateHooks that fail.
* `CheckPreorderUnlock` 0x00467E68 and `FindGameContentDir` 0x00467C58 (SlyGameShell.cpp): the
  key file under "/dev_hdd0/game/BCES01284/USRDIR/Preorder/UnlockKey.txt.edat" must contain
  "Sanzaru thanks you: you rock!".
* `CreateGadgetViews` 0x00467050: one 512x512 colour/depth pair, four views (512, the two 256
  halves, 128), targets Binoc_Left/Binoc_Right/WindowSilhouette. SlyGame gained
  `silhouetteView` (+0x128180) and `gadgetTextures[4]` (+0x128194). The targets' scene draw
  0x0049B008 (`DrawGadgetScene`) is in SlyGameRender.cpp with the other render-thread view draws.
* Agl: `FrameCopyImage` 0x00512940 (cached per bucket draw) and `CopyFrameToDisplayImage`
  0x00536D4C. NOTE: the console's source surface record 0x010F10C4 is taken to be the bound
  colour target.
* `CharacterHudColor` 0x004883C0 (SlyGamePlayers.cpp): "Game.Color.<name>" by name hash
  (0xDF0611F9 is "CarmelitaFox"); ComponentHooks' NamedHudColor forwards to it.
* `ape::world::SetUpdateMasks` 0x00599024 backs `SetEngineUpdateMasks`.
* Still open here: SlyGame::CollectPickup 0x00483050 (pickup effects: health slot 79, coins
  clamp, job time, mask 0x002E58C8, bombs 0x0016B5F0, abilities table 0x00AE812C, power
  0x001753C0, then the same HUD updates as ShowPickup and a statistics event), the debug stats
  page 0x0047675C, the menu pages 0x004734E0/0x00476C70/0x00479400.
