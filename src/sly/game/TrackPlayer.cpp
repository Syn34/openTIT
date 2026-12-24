// openTIT - The level's track player (see TrackPlayer.h).
#include "sly/game/TrackPlayer.h"

#include "sly/entity/ActorHooks.h"
#include "sly/game/GameMath.h"
#include "sly/game/GameStateHooks.h"
#include "sly/game/SlyGame.h"
#include "sly/levels/LevelServices.h"
#include "sly/objects/ObjectsHooks.h"
#include "sly/objects/TriggerDeath.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace sly {

namespace {
// @func 0x0032120C StaticInit_TrackPlayer
// Compiler-generated initialiser of this file: only the file-local zero
// vector pulled in from a shared header (0x0106B250).
ape::world::ApeObj* FindPoint(uint32_t name)
{
    return name ? ape::world::FindObject(name, ape::world::kObjType_PointInstance) : nullptr;
}

ape::Matrix34 FrameAt(const TrackItem& item, float distance)
{
    ape::Matrix34 frame = item.frame;
    frame.translation = {frame.translation.x + item.direction.x * distance,
                         frame.translation.y + item.direction.y * distance,
                         frame.translation.z + item.direction.z * distance, 0.0f};
    return frame;
}

// Where a run would start behind the runs of a batch: the smallest of
// their distances less half their group's length.
float BehindBatch(const TrackLane::Batch* batch)
{
    float behind = FLT_MAX;
    if (!batch)
        return behind;
    for (const TrackRun* run : *batch)
        behind = std::min(behind, run->distance - run->item->def->spacing * 0.5f);
    return behind;
}

void SetTriggerActive(objects::DeathTrigger* trigger, bool active)
{
    if (!trigger)
        return;
    if (objects::TriggerVolume* volume = trigger->Volume()) {
        const bool inWorld = objects::VolumeIsInWorld(volume);
        if (active && !inWorld)
            objects::VolumeAddToWorld(volume);
        else if (!active && inWorld)
            objects::VolumeRemoveFromWorld(volume);
    }
    trigger->SetEnabled(active);
}
} // namespace

// ===========================================================================
// Copies and runs

// @func 0x0031D4A4 TrackCopy::Place
void TrackCopy::Place(const ape::Matrix34& frame)
{
    for (ape::world::ApeObj* object : objects) {
        if (!object)
            continue;
        object->m_local.translation = {frame.translation.x, frame.translation.y, frame.translation.z,
                                       object->m_local.translation.pad};
        object->MarkDirty();
    }
    for (const Trigger& record : triggers) {
        if (!record.trigger)
            continue;
        ape::Matrix34 at = frame;
        const ape::Vec3& o = record.offset;
        at.translation = {frame.xAxis.x * o.x + frame.yAxis.x * o.y + frame.zAxis.x * o.z + frame.translation.x,
                          frame.xAxis.y * o.x + frame.yAxis.y * o.y + frame.zAxis.y * o.z + frame.translation.y,
                          frame.xAxis.z * o.x + frame.yAxis.z * o.y + frame.zAxis.z * o.z + frame.translation.z,
                          0.0f};
        record.trigger->SetTransform(at);
    }
}

void TrackRun::SetAlpha(uint8_t alpha)
{
    for (TrackCopy* copy : copies)
        if (copy)
            for (ape::world::ApeObj* object : copy->objects)
                if (object)
                    object->VirtualSlot13(alpha, true);
}

// @func 0x0031D740 TrackRun::Start
void TrackRun::Start(float behind, TrackItem* owner, TrackLane* way, bool atStart, bool instant)
{
    item = owner;
    lane = way;
    fadeTime = item->def->fadeTime;
    if (instant || fadeTime <= 0.0f) {
        fade = kShown;
        SetAlpha(0xFF);
    } else {
        fadeTimer = fadeTime;
        fade = kFadingIn;
        SetAlpha(0);
    }
    for (TrackCopy* copy : copies)
        if (copy)
            for (ape::world::ApeObj* object : copy->objects)
                if (object)
                    object->SetVisible(true, true);

    if (atStart) {
        distance = item->def->startingDist != 0.0f ? item->def->startingDist : item->length;
    } else {
        distance = behind - item->def->spacing * 0.5f;
    }
    const ape::Matrix34 frame = FrameAt(*item, distance);
    for (TrackCopy* copy : copies)
        if (copy)
            copy->Place(frame);
}

// @func 0x0031DB24 TrackRun::Stop
void TrackRun::Stop()
{
    for (TrackCopy* copy : copies) {
        if (!copy)
            continue;
        for (ape::world::ApeObj* object : copy->objects)
            if (object)
                object->SetVisible(false, true);
        for (const TrackCopy::Trigger& record : copy->triggers)
            SetTriggerActive(record.trigger, false);
    }
    copies.Clear();
    distance = 0.0f;
    fadeTime = 0.0f;
    fadeTimer = 0.0f;
    fade = kShown;
}

// @func 0x0031DCC0 TrackRun::Update
bool TrackRun::Update(float dt)
{
    distance += lane->def->speed * dt;
    const ape::Matrix34 frame = FrameAt(*item, distance);
    for (TrackCopy* copy : copies)
        if (copy)
            copy->Place(frame);

    switch (fade) {
    case kGone:
        return false;
    case kFadingIn:
    case kFadingOut: {
        fadeTimer = std::max(fadeTimer - dt, 0.0f);
        const float left = fadeTime > 0.0f ? fadeTimer / fadeTime : 0.0f;
        const float alpha = fade == kFadingIn ? 1.0f - left : left;
        SetAlpha(uint8_t(int(alpha * 255.0f) & 0xFF));
        if (fadeTimer <= 0.0f) {
            if (fade == kFadingOut) {
                fade = kGone;
            } else {
                fadeTimer = 0.0f;
                fade = kShown;
            }
        }
        break;
    }
    default:
        // Past the end point: fade out (or go).
        if (item->length < distance) {
            if (fadeTime > 0.0f) {
                fadeTimer = fadeTime;
                fade = kFadingOut;
            } else {
                fade = kGone;
            }
        }
        break;
    }
    return fade != kGone;
}

// ===========================================================================
// Items

TrackItem::TrackItem(const LevelParams::AnimGroup* groupDef, TrackLane* way)
    : copies(uint32_t(std::max(way->def->count, 0))), def(groupDef), lane(way)
{
    pool.capacity = uint32_t(std::max(way->def->count, 0));
    frame = ape::world::kWorldIdentity;
}

// @func 0x0031E1D8 TrackItem::Build
void TrackItem::Build()
{
    if (!lane)
        return;
    ape::world::ApeObj* start = FindPoint(def->startPoint);
    ape::world::ApeObj* end = FindPoint(def->endPoint);
    if (start && end) {
        // The track runs from the start point to the end point.
        const ape::Vec3& a = start->GetWorld().translation;
        const ape::Vec3& b = end->GetWorld().translation;
        direction = {b.x - a.x, b.y - a.y, b.z - a.z, 0.0f};
        length = direction.x * direction.x + direction.y * direction.y + direction.z * direction.z;
        if (length > 1.0e-5f) {
            length = std::sqrt(length);
            direction = {direction.x / length, direction.y / length, direction.z / length, 0.0f};
        }
        if (!(direction.x == 0.0f && direction.y == 0.0f && direction.z == 0.0f)) {
            OrientAlong(direction, frame);
            ape::Matrix34NormalizeAxes(frame);
            frame.translation = {a.x, a.y, a.z, 0.0f};
        }
    }

    // The copies start at the track's frame, turned by the group's rotation.
    ape::Matrix34 rotation;
    ape::Matrix34FromQuat(rotation, def->rotation, {0.0f, 0.0f, 0.0f, 0.0f});
    ape::Matrix34 copyFrame = frame;
    ape::Matrix34PreMultiply(copyFrame, rotation);
    ape::Matrix34NormalizeAxes(copyFrame);

    for (uint32_t name : def->anims) {
        if (name == 0)
            continue;
        ape::world::ApeObj* geometry = ape::world::FindGeomInstance(name);
        if (!geometry)
            continue;
        geometry->SetVisible(false, true);
        for (int32_t n = 0; n < def->field_34; ++n) {
            TrackCopy* copy;
            if (uint32_t(n) < copies.Count()) {
                copy = copies[size_t(n)];
            } else {
                copy = new TrackCopy(uint32_t(def->anims.size()));
                copies.PushBack(copy);
                copy->item = this;
                pool.PushBack(copy);
            }
            if (ape::world::ApeObj* clone = geometry->Clone(5)) {
                clone->SetName("DummyScrollGroupName", true);
                clone->SetVisible(false, true);
                clone->m_local = copyFrame;
                clone->MarkDirty();
                copy->objects.PushBack(clone);
            }
        }
    }
}

// @func 0x0031E890 TrackItem::Destroy
void TrackItem::Destroy()
{
    pool.items.clear();
    for (TrackCopy* copy : copies) {
        if (!copy)
            continue;
        for (ape::world::ApeObj* object : copy->objects)
            if (object)
                object->Release();
        delete copy;
    }
    copies.Clear();
}

// @func 0x0031EA3C TrackItem::Reset
void TrackItem::Reset(bool dropTriggers)
{
    pool.items.clear();
    for (TrackCopy* copy : copies) {
        if (!copy)
            continue;
        for (ape::world::ApeObj* object : copy->objects)
            if (object)
                object->SetVisible(false, true);
        if (dropTriggers)
            copy->triggers.Clear();
        pool.PushBack(copy);
    }
}

TrackCopy* TrackItem::TakeCopy()
{
    if (pool.items.empty())
        return nullptr;
    TrackCopy* copy = pool.items.front();
    pool.items.pop_front();
    pool.items.push_back(copy);
    return copy;
}

// @func 0x0031EC38 TrackItem::CreateTriggers
void TrackItem::CreateTriggers()
{
    for (TrackCopy* copy : copies) {
        copy->triggers.Clear();
        for (const LevelParams::AnimGroupPoint& point : def->points) {
            // The volume: a box of the point's size, axis aligned or not.
            const ape::Vec3& half = point.position;
            objects::TriggerVolume* volume = nullptr;
            if (point.flags[0]) {
                ape::Aabb box;
                box.min = {-half.x, -half.y, -half.z, 0.0f};
                box.max = {half.x, half.y, half.z, 0.0f};
                volume = entity::CreateAabbTriggerVolume(box);
            } else {
                volume = entity::CreateBoxTriggerVolume(half, ape::world::kWorldIdentity);
            }
            objects::DeathTriggerInstanceDesc desc("", nullptr);
            desc.typeBits[0] |= 0x10400000u;
            desc.volume = volume;
            desc.aabbVolume = point.flags[0];
            desc.ownsVolume = false;
            desc.startEnabled = false;
            desc.playersOnly = false;
            desc.allEvents = false;
            desc.navObstacle = false;
            desc.deathType = point.deathType;
            desc.physicsState = -1;
            desc.damage = point.damageAmount;
            desc.flags[0] = point.flags[1];
            desc.flags[1] = point.flags[2];
            desc.flags[2] = point.flags[3];
            desc.flags[3] = point.flags[4];
            desc.flags[4] = point.flags[6];
            if (point.flags[5] && volume)
                objects::VolumeAddProperty(volume, objects::kVolumeProp_ColFlags, 3);
            auto* trigger = new objects::DeathTrigger(desc);
            trigger->OnSpawn();
            trigger->SetEnabled(false);
            copy->triggers.PushBack({point.field_10, trigger});
        }
    }
}

// ===========================================================================
// Lanes and SETs

TrackLane::TrackLane(const LevelParams::AnimLayer* layerDef) : def(layerDef)
{
    batches.capacity = uint32_t(std::max(def->count, 0));
    running = def->flag0C;
}

// @func 0x0031E040 TrackLane::Clear
void TrackLane::Clear()
{
    for (Batch* batch : batches.items) {
        for (TrackRun* run : *batch)
            delete run;
        delete batch;
    }
    batches.items.clear();
    running = def->flag0C;
}

// @func 0x0031F44C TrackGroup::Build
void TrackGroup::Build(TrackPlayer& player)
{
    for (const LevelParams::AnimGroup& group : def->groups) {
        if (group.field_34 == 0)
            continue;
        TrackLane* lane = player.FindLane(group.name);
        if (!lane)
            continue;
        auto* item = new TrackItem(&group, lane);
        items.PushBack(item);
        item->Build();
    }
}

// ===========================================================================
// Player

// @func 0x0031F6D8 TrackPlayer::TrackPlayer
TrackPlayer::TrackPlayer(const LevelParams::AnimSets& animSets)
    : lanes(uint16_t(animSets.layers.size())), groups(uint16_t(animSets.sets.size())), sets(&animSets)
{
}

TrackPlayer::~TrackPlayer() { Destroy(); }

TrackLane* TrackPlayer::FindLane(uint32_t name)
{
    TrackLane** found = lanes.Find(name);
    return found ? *found : nullptr;
}

TrackGroup* TrackPlayer::FindGroup(uint32_t name)
{
    TrackGroup** found = groups.Find(name);
    return found ? *found : nullptr;
}

// @func 0x0031FB90 TrackPlayer::Start
void TrackPlayer::Start()
{
    for (const LevelParams::AnimLayer& layer : sets->layers) {
        if (FindLane(layer.name))
            continue;   // the same name twice is reported and skipped
        lanes.Add(layer.name, new TrackLane(&layer));
    }
    for (const LevelParams::AnimSet& set : sets->sets) {
        if (FindGroup(set.name))
            continue;
        auto* group = new TrackGroup(&set);
        groups.Add(set.name, group);
        group->Build(*this);
    }
    Reset(false, 0);
}

// @func 0x003200B4 TrackPlayer::LevelStart
void TrackPlayer::LevelStart()
{
    for (uint32_t i = 0; i < groups.Count(); ++i)
        if (TrackGroup* group = groups.Data()[i].value)
            for (TrackItem* item : group->items)
                if (item)
                    item->CreateTriggers();
}

// @func 0x0031FEE8 TrackPlayer::Destroy
void TrackPlayer::Destroy()
{
    for (uint32_t i = 0; i < groups.Count(); ++i) {
        TrackGroup* group = groups.Data()[i].value;
        if (!group)
            continue;
        for (TrackItem* item : group->items) {
            item->Destroy();
            delete item;
        }
        group->items.Clear();
        delete group;
    }
    groups.Clear();
    for (uint32_t i = 0; i < lanes.Count(); ++i) {
        if (TrackLane* lane = lanes.Data()[i].value) {
            lane->Clear();
            delete lane;
        }
    }
    lanes.Clear();
}

// @func 0x0031F8EC TrackPlayer::FindSequence
uint32_t TrackPlayer::FindSequence(uint32_t name) const
{
    if (name != 0)
        for (uint32_t i = 0; i < sets->sequences.size(); ++i)
            if (sets->sequences[i].name == name)
                return i;
    return 0;
}

// @func 0x0031F8AC TrackPlayer::StepDuration
float TrackPlayer::StepDuration(uint32_t index) const
{
    if (sequence >= sets->sequences.size())
        return 0.0f;
    const auto& steps = sets->sequences[sequence].steps;
    return index < steps.size() ? steps[index].duration : 0.0f;
}

const LevelParams::SequenceStep* TrackPlayer::CurrentStep() const
{
    if (sequence >= sets->sequences.size())
        return nullptr;
    const auto& steps = sets->sequences[sequence].steps;
    return step < steps.size() ? &steps[step] : nullptr;
}

// @func 0x0031F968 TrackPlayer::Reset
void TrackPlayer::Reset(bool dropTriggers, uint32_t name)
{
    for (uint32_t i = 0; i < groups.Count(); ++i)
        if (TrackGroup* group = groups.Data()[i].value)
            for (TrackItem* item : group->items)
                if (item)
                    item->Reset(dropTriggers);
    for (uint32_t i = 0; i < lanes.Count(); ++i)
        if (TrackLane* lane = lanes.Data()[i].value)
            lane->Clear();
    speed = 1.0f;
    flags |= kFlag_ForceUpdate;
    sequence = FindSequence(name != 0 ? name : sets->startSequence);
    step = 0;
    stepTimer = StepDuration(0);
    flags = (flags & ~kFlag_SpawnPending) | (stepTimer == 0.0f ? kFlag_SpawnPending : 0u) | kFlag_ForceUpdate |
            kFlag_Fade;
}

void TrackPlayer::SelectSequence(uint32_t name)
{
    sequence = FindSequence(name);
    step = 0;
    stepTimer = StepDuration(0);
    flags = (flags & ~(kFlag_SpawnPending | kFlag_Fade)) | (stepTimer == 0.0f ? kFlag_SpawnPending : 0u);
}

TrackRun* TrackPlayer::NewRun(TrackItem* item, TrackLane* lane, float behind, bool atStart, bool instant)
{
    auto* run = new TrackRun;
    if (TrackCopy* copy = item->TakeCopy()) {
        for (const TrackCopy::Trigger& record : copy->triggers)
            SetTriggerActive(record.trigger, true);
        run->copies.PushBack(copy);
    }
    run->Start(behind, item, lane, atStart, instant);
    return run;
}

// @func 0x00320190 TrackPlayer::SpawnStep
void TrackPlayer::SpawnStep(bool instant)
{
    const LevelParams::SequenceStep* current = CurrentStep();
    TrackGroup* group = current ? FindGroup(current->set) : nullptr;
    for (uint32_t i = 0; i < lanes.Count(); ++i) {
        TrackLane* lane = lanes.Data()[i].value;
        if (!lane)
            continue;
        // New runs join the lane's last batch, behind its runs.
        TrackLane::Batch* batch = lane->batches.items.empty() ? nullptr : lane->batches.items.back();
        const float behind = BehindBatch(batch);
        if (!group)
            continue;
        for (TrackItem* item : group->items) {
            if (!item || item->lane != lane)
                continue;
            TrackRun* run = NewRun(item, lane, behind, batch == nullptr, instant);
            if (!batch) {
                if (lane->batches.Full()) {
                    delete run;
                    return;   // the lane is full (reported)
                }
                batch = new TrackLane::Batch(4);
                lane->batches.PushBack(batch);
                lane->running = true;
            }
            batch->PushBack(run);
        }
    }
}

// @func 0x003208B0 TrackPlayer::Refill
void TrackPlayer::Refill(TrackLane* lane, int count, bool instant)
{
    if (count <= 0 || !lane)
        return;
    const LevelParams::SequenceStep* current = CurrentStep();
    TrackGroup* group = current ? FindGroup(current->set) : nullptr;
    if (!group)
        return;
    for (int n = 0; n < count; ++n) {
        // Each round is a new batch behind the last one.
        const float behind =
            lane->batches.items.empty() ? FLT_MAX : BehindBatch(lane->batches.items.back());
        TrackLane::Batch* batch = nullptr;
        for (TrackItem* item : group->items) {
            if (!item || item->lane != lane)
                continue;
            TrackRun* run = NewRun(item, lane, behind, lane->batches.items.empty() && !batch, instant);
            if (!batch) {
                if (lane->batches.Full()) {
                    delete run;
                    return;
                }
                batch = new TrackLane::Batch(4);
                lane->batches.PushBack(batch);
                lane->running = true;
            }
            batch->PushBack(run);
        }
    }
}

// @func 0x00320708 TrackPlayer::AdvanceStep
void TrackPlayer::AdvanceStep(float dt, bool instant)
{
    stepTimer -= dt;
    if (stepTimer > 0.0f || sequence >= sets->sequences.size())
        return;
    const auto& steps = sets->sequences[sequence].steps;
    if (steps.empty())
        return;
    // On to the next step; steps without a duration spawn at once.
    const uint32_t first = step;
    do {
        if (++step >= steps.size())
            step = 0;
        stepTimer = steps[step].duration;
        if (stepTimer == 0.0f)
            SpawnStep(instant);
    } while (first != step && stepTimer == 0.0f);
    for (uint32_t i = 0; i < lanes.Count(); ++i)
        if (TrackLane* lane = lanes.Data()[i].value)
            lane->running = lane->def->flag0C;
}

// @func 0x00320E68 TrackPlayer::Update
void TrackPlayer::Update(float dt)
{
    if (!(speed > 0.0f) && !(flags & kFlag_ForceUpdate))
        return;
    const float scaled = speed * dt;
    flags &= ~kFlag_ForceUpdate;

    // Move every run; a batch whose runs are all gone is freed.
    // NOTE: the console frees the oldest batch whenever any batch is done.
    for (uint32_t i = 0; i < lanes.Count(); ++i) {
        TrackLane* lane = lanes.Data()[i].value;
        if (!lane)
            continue;
        auto& queue = lane->batches.items;
        for (auto it = queue.begin(); it != queue.end();) {
            bool done = true;
            for (TrackRun* run : **it)
                if (run && run->Update(scaled))
                    done = false;
            if (done) {
                for (TrackRun* run : **it) {
                    if (run) {
                        run->Stop();
                        delete run;
                    }
                }
                delete *it;
                it = queue.erase(it);
            } else {
                ++it;
            }
        }
    }

    bool instant = false;
    if (flags & kFlag_SpawnPending) {
        instant = !(flags & kFlag_Fade);
        flags &= ~(kFlag_SpawnPending | kFlag_Fade);
        SpawnStep(instant);
        AdvanceStep(0.0f, instant);
    }
    // Keep each lane full; a stopped lane ends the update here.
    for (uint32_t i = 0; i < lanes.Count(); ++i) {
        TrackLane* lane = lanes.Data()[i].value;
        if (!lane)
            continue;
        const int missing = int(lane->batches.capacity) - int(lane->batches.items.size());
        if (missing > 0)
            Refill(lane, missing, instant);
        if (!lane->running)
            return;
    }
    if (stepTimer >= 0.0f)
        AdvanceStep(scaled, instant);
}

// -- game world calls ---------------------------------------------------------------

void* CreateTrackPlayer(const void* params)
{
    const auto* level = static_cast<const LevelParams*>(params);
    return level ? new TrackPlayer(level->animSets) : nullptr;
}

void TrackPlayerStart(void* player)
{
    if (player)
        static_cast<TrackPlayer*>(player)->Start();
}

void TrackPlayerUpdate(void* player, float dt)
{
    if (player)
        static_cast<TrackPlayer*>(player)->Update(dt);
}

void TrackPlayerLevelStart(void* player)
{
    if (player)
        static_cast<TrackPlayer*>(player)->LevelStart();
}

void TrackPlayerResetAll(void* player)
{
    if (player)
        static_cast<TrackPlayer*>(player)->Reset(false, 0);
}

void TrackPlayerDestroy(void* player) { delete static_cast<TrackPlayer*>(player); }

namespace levels {
void* WorldTrackPlayer() { return g_game ? g_game->trackPlayer : nullptr; }
void TrackPlayerSelect(void* player, uint32_t track)
{
    if (player)
        static_cast<TrackPlayer*>(player)->SelectSequence(track);
}
void TrackPlayerReset(void* player, uint32_t track)
{
    if (player)
        static_cast<TrackPlayer*>(player)->Reset(false, track);
}
void TrackPlayerSetValue(void* player, float value)
{
    if (player)
        static_cast<TrackPlayer*>(player)->speed = value;
}
} // namespace levels

} // namespace sly
