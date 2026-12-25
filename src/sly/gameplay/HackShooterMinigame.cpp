// The hacking shooter minigame (level mode 4, vtable 0x00B20748).
#include "sly/gameplay/MinigameClasses.h"

#include "ape/sys/ApeFrameClock.h"
#include "agl/AglDrawList.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/core/ApeString.h"
#include "agl/AglResources.h"
#include "agl/AglTexture.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/memory/ApeBucketAlloc.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "agl/AglRenderTarget.h"
#include "sly/camera/CameraModes.h"
#include "sly/entity/ActorHooks.h"
#include "sly/components/SplineFollower.h"
#include "sly/components/ComponentDescs.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/ScriptedEntity.h"
#include "ape/xml/ApeXml.h"
#include "sly/entity/EntityDef.h"
#include "sly/game/AppRuntime.h"
#include "sly/gameplay/Sequencer.h"
#include "sly/levels/GameServices.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/LevelParams.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/SlyGame.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudMeter.h"
#include "sly/game/GameEvent.h"
#include "sly/game/GameScripts.h"
#include "sly/game/goals/Goal.h"
#include "sly/tuning/GameTuning.h"
#include "sly/tuning/RemoteItemTuning.h"
#include "sly/objects/VehiclePhysics.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

namespace sly {
namespace gameplay {

namespace {
// HUD element hidden when the minigame ends. NOTE: name unknown.
constexpr uint32_t kHud_ShooterOverlay = ape::NameHash("PointCounter");
// Size of one pooled node of `nodes`.
constexpr size_t kNodeSize = 0x14;
// Ship states during which the pause menu stays closed.
constexpr int32_t kShipState_3 = 3;
constexpr int32_t kShipState_5 = 5;
// Flag word bit of the base: the minigame's alter ego is Bentley (see
// Minigame::field_105).
constexpr uint32_t kFlag_BentleyAlterEgo = 0x20u;
// The engine colour white (0x01164CA0).
constexpr ape::xml::Color8 kWhite{0xFF, 0xFF, 0xFF, 0xFF};
// HUD element of the paused overlay. NOTE: name unknown.
constexpr uint32_t kHud_PauseOverlay = ape::NameHash("ScoreMenu");
// HUD element hidden whenever the overlay opens. NOTE: name unknown.
constexpr uint32_t kHud_C0E4A7C9 = ape::NameHash("AlterEgo_BentleyPOW");

// Writes a filled disc as a triangle fan: `center` in the middle with
// `centerColor`, then the ring of HackShooterEnemy::kRingPoints points (the
// first repeated to close it) at `radii[i] + grow` along the camera's
// right (x) and up (y) axes, in `ringColor`.
void DrawDisc(agl::AglDrawList* list, agl::AglMaterial* material, const ape::Matrix34& axes, const ape::Vec3& center,
              const float* radii, float grow, const uint8_t (&centerColor)[4], const uint8_t (&ringColor)[4])
{
    list->SetMaterial(material, 0);
    list->SetWorldMatrix(ape::world::kWorldIdentity, 0);
    agl::AglDrawPrimitive prim;
    list->AllocPrimitive(&prim, 7, HackShooterEnemy::kRingPoints + 2, 0);  // NOTE: type 7 read as a triangle fan

    auto put = [](agl::AglDrawVertex& v, const ape::Vec3& p, const uint8_t (&color)[4]) {
        v.position[0] = p.x;
        v.position[1] = p.y;
        v.position[2] = p.z;
        for (int c = 0; c < 4; ++c)
            v.color[c] = color[c];
    };
    put(prim.vertices[0], center, centerColor);
    for (int i = 0; i <= HackShooterEnemy::kRingPoints; ++i) {
        const float r = radii[i % HackShooterEnemy::kRingPoints] + grow;
        const float sx = AlterEgoGame::s_ringSin[i] * r;
        const float sy = AlterEgoGame::s_ringCos[i] * r;
        const ape::Vec3 p{center.x + sx * axes.xAxis.x + sy * axes.yAxis.x,
                          center.y + sx * axes.xAxis.y + sy * axes.yAxis.y,
                          center.z + sx * axes.xAxis.z + sy * axes.yAxis.z, 0.0f};
        put(prim.vertices[i + 1], p, ringColor);
    }
    list->EndPrimitive();
}

// Draws the target marker of one enemy (0x003EDC30): three discs facing
// the camera, shaped by the enemy's ring radii. From front to back: a
// translucent grey/purple fill, a solid purple (white while the enemy is
// highlighted) edge 0.1 larger and a black outline 0.3 larger, each pushed
// a little further away from the camera. Nothing for a destroyed enemy or one
// off screen. `zBias` raises the marker above the enemy.
// @func 0x003EDC30 DrawEnemyMarker
void DrawEnemyMarker(const HackShooterFormation& /*formation*/, const HackShooterEnemy& enemy, float zBias)
{
    if (enemy.flags & HackShooterEnemy::kFlag_Destroyed)
        return;
    ape::Vec3 center = enemy.entity->Position();
    center.z += zBias;
    if (enemy.entity->IsOffScreen(0.2f))
        return;

    // Billboard axes: the camera's, the world axes without a game camera.
    ape::Matrix34 axes = ape::world::kWorldIdentity;
    if (g_game->camera)
        axes = g_game->mainView->camera;
    auto behind = [&](float distance) {
        return ape::Vec3{center.x - distance * axes.zAxis.x, center.y - distance * axes.zAxis.y,
                         center.z - distance * axes.zAxis.z, 0.0f};
    };

    if (!g_game->frameRing || !g_game->frameRing->current)
        return;
    agl::AglDrawList* list = g_game->frameRing->current;
    static const uint8_t kFillCenter[4] = {0xCF, 0xCF, 0xCF, 0x10};
    static const uint8_t kFillRing[4] = {0x40, 0x00, 0x40, 0xC0};
    DrawDisc(list, AlterEgoGame::s_materials[0], axes, center, enemy.ringRadii, 0.0f, kFillCenter, kFillRing);

    const bool highlighted = enemy.highlight > 0.0f;
    static const uint8_t kBlack[4] = {0x00, 0x00, 0x00, 0xFF};
    static const uint8_t kWhiteRgba[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    static const uint8_t kPurple[4] = {0x80, 0x00, 0x80, 0xFF};
    DrawDisc(list, AlterEgoGame::s_materials[0], axes, behind(0.1f), enemy.ringRadii, 0.1f,
             highlighted ? kWhiteRgba : kBlack, highlighted ? kWhiteRgba : kPurple);

    DrawDisc(list, AlterEgoGame::s_materials[1], axes, behind(0.2f), enemy.ringRadii, 0.3f, kBlack, kBlack);
}
} // namespace

namespace {
uint32_t RotateLeft32(uint32_t value, int bits) { return (value << bits) | (value >> (32 - bits)); }

// Steps the game's random generator and returns the new value in [0, 1).
// NOTE: unlike ape::RandomUnit this uses the value of this step.
float NextRandomFraction()
{
    ape::RandomState& rng = ape::g_gameRandom;
    const uint32_t mixed = (RotateLeft32(rng.seed, 4) + RotateLeft32(rng.seed, 16)) ^ 0x87654321u;
    rng.value = mixed & 0xFFFF;
    rng.seed = RotateLeft32(mixed, 16);
    return float(rng.value) / 65536.0f;
}
} // namespace

// @func 0x003EBE68 HackShooterFormation::Build
void HackShooterFormation::Build(const HackShooterFormationDesc& desc, HackShooterWave* wave)
{
    for (int32_t n = 0; n < desc.count; ++n) {
        entity::Entity* entity = entity::FindEntity(desc.names[n]);
        if (!entity)
            continue;
        entity->SetVisibilityDeferred(true, false);
        if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(entity->GetAnimScript()))
            script->SetActive(true);
        entity->object->SetVisible(false, true);
        entity->field_DC = static_cast<Spawner*>(wave);

        auto* enemy = new HackShooterEnemy();
        enemy->entity = entity;
        enemy->ringBase = 1.0f;
        // NOTE: shooter enemies are scripted entities (health at +0x15C).
        enemy->startHealth = static_cast<entity::ScriptedEntity*>(entity)->health;
        enemy->phase = NextRandomFraction() * 3.0f;
        enemy->field_D8 = NextRandomFraction();

        entity->object->SetVisible(false, false);
        const float step = entity->object->m_worldBounds.w * 2.1f;
        const ape::Vec3& here = entity->Position();

        // Link to the enemies one grid step away, nearly in line along x or y.
        constexpr float kLineTolerance = 0.4f;
        for (HackShooterEnemy* other : enemies) {
            const ape::Vec3& there = other->entity->Position();
            const float dx = there.x - here.x;
            const float dy = there.y - here.y;
            const float dz = there.z - here.z;
            const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (!(distance < step && distance > step * 0.5f))
                continue;
            if (std::fabs(dx) > std::fabs(dy)) {
                if (!(std::fabs(dy) < kLineTolerance))
                    continue;
                if (dx > 0.0f) {
                    enemy->right = other;
                    other->left = enemy;
                } else {
                    enemy->left = other;
                    other->right = enemy;
                }
            } else if (std::fabs(dx) < std::fabs(dy) && std::fabs(dx) < kLineTolerance) {
                if (dy > 0.0f) {
                    enemy->up = other;
                    other->down = enemy;
                } else {
                    enemy->down = other;
                    other->up = enemy;
                }
            }
        }
        enemies.PushBack(enemy);
    }

    // Diagonals through the straight links; a later route wins.
    for (HackShooterEnemy* enemy : enemies) {
        if (HackShooterEnemy* up = enemy->up) {
            if (up->left)
                enemy->upLeft = up->left;
            if (up->right)
                enemy->upRight = up->right;
        }
        if (HackShooterEnemy* down = enemy->down) {
            if (down->left)
                enemy->downLeft = down->left;
            if (down->right)
                enemy->downRight = down->right;
        }
        if (HackShooterEnemy* left = enemy->left) {
            if (left->up)
                enemy->upLeft = left->up;
            if (left->down)
                enemy->downLeft = left->down;
        }
        if (HackShooterEnemy* right = enemy->right) {
            if (right->up)
                enemy->upRight = right->up;
            if (right->down)
                enemy->downRight = right->down;
        }
    }
}

// @func 0x003EE560 HackShooterFormation::UpdateBounds
void HackShooterFormation::UpdateBounds()
{
    constexpr float kMargin = 3.0f;
    for (size_t i = 0; i < enemies.Count(); ++i) {
        const ape::Vec3& p = enemies[i]->entity->Position();
        if (i == 0) {
            boundsMin = {p.x - kMargin, p.y - kMargin, p.z, boundsMin.pad};
            boundsMax = {p.x + kMargin, p.y + kMargin, p.z, boundsMax.pad};
            continue;
        }
        boundsMin.x = std::min(boundsMin.x, p.x - kMargin);
        boundsMin.y = std::min(boundsMin.y, p.y - kMargin);
        boundsMax.x = std::max(boundsMax.x, p.x + kMargin);
        boundsMax.y = std::max(boundsMax.y, p.y + kMargin);
    }
}

namespace {
// Marks every enemy reachable from `enemy` through the straight grid links
// and flags them (field_110).
// @func 0x0077CFE4 MarkConnected
void MarkConnected(HackShooterEnemy* enemy)
{
    while (enemy && enemy->field_110 == 0) {
        enemy->field_110 = 1;
        MarkConnected(enemy->up);
        MarkConnected(enemy->down);
        MarkConnected(enemy->left);
        enemy = enemy->right;
    }
}

void RandomColor(HackShooterFormation& formation)
{
    for (uint32_t& c : formation.color)
        c = uint32_t(ape::RandomInt(ape::g_gameRandom, 0, 255));
}
} // namespace

// @func 0x003EE968 HackShooterWave::Setup
void HackShooterWave::Setup(const HackShooterWaveDesc& descIn)
{
    desc = &descIn;
    time = 0.0f;

    // The spawn schedule.
    for (int32_t i = 0; i < descIn.eventCount; ++i) {
        const HackShooterEventDesc& entry = descIn.events[i];
        if (NextRandomFraction() > entry.chance)
            continue;
        auto* first = new HackShooterSpawnEvent();
        first->desc = &entry;
        first->time = entry.time;
        events.PushBack(first);

        HackShooterSpawnEvent* previous = first;
        for (int32_t k = 1; k < entry.count; ++k) {
            auto* repeat = new HackShooterSpawnEvent();
            repeat->desc = &entry;
            if (entry.chained) {
                repeat->time = -100.0f;
                repeat->delay = entry.interval;
                events.PushBack(repeat);
                previous->next = repeat;
                previous = repeat;
            } else {
                repeat->time = entry.time + float(k) * entry.interval;
                events.PushBack(repeat);
            }
        }
    }

    for (int32_t i = 0; i < descIn.groupCount; ++i)
        groups.PushBack(new HackShooterGroup());

    for (int32_t i = 0; i < descIn.formationCount; ++i) {
        auto* formation = new HackShooterFormation();
        formation->Build(descIn.formations[i], this);
        formations.PushBack(formation);
    }

    // Split every formation into its connected parts; parts split off are
    // appended and visited in turn.
    for (size_t f = 0; f < formations.Count(); ++f) {
        HackShooterFormation* formation = formations[f];
        for (;;) {
            ape::ApeTArray<HackShooterEnemy*>& list = formation->enemies;
            if (list.Count() == 0)
                break;
            MarkConnected(list[0]);
            // Unreached enemies first, keeping the order otherwise.
            std::stable_partition(list.begin(), list.end(),
                                  [](const HackShooterEnemy* e) { return e->field_110 == 0; });
            RandomColor(*formation);

            const bool split = std::any_of(list.begin(), list.end(),
                                           [](const HackShooterEnemy* e) { return e->field_110 == 0; });
            if (!split)
                break;
            // The reached part becomes a formation of its own; the rest
            // stays and is looked at again.
            auto* part = new HackShooterFormation();
            formations.PushBack(part);
            part->field_14 = formation->field_14;
            RandomColor(*part);
            for (size_t i = 0; i < list.Count();) {
                if (list[i]->field_110 != 0) {
                    part->enemies.PushBack(list[i]);
                    list.RemoveAt(i);
                } else {
                    ++i;
                }
            }
        }
    }

    for (HackShooterFormation* formation : formations)
        formation->UpdateBounds();
}

namespace {
// The point is within half a screen of the visible area.
bool NearScreen(const ape::Vec3& position)
{
    float screen[4];
    g_game->mainView->WorldToScreen(screen, position);
    return screen[0] >= -0.5f && screen[0] <= 1.5f && screen[1] >= -0.5f && screen[1] <= 1.5f;
}
} // namespace

// @func 0x003EDB08 HackShooterFormation::AllOffScreen
bool HackShooterFormation::AllOffScreen() const
{
    for (const HackShooterEnemy* enemy : enemies) {
        if (enemy->entity && NearScreen(enemy->entity->Position()))
            return false;
    }
    return true;
}

// @func 0x003EFC28 HackShooterWave::IsFinished
bool HackShooterWave::IsFinished() const
{
    if (!active || NearScreen(position))
        return false;
    for (const HackShooterSpawnEvent* event : events) {
        if (event->live && event->spawned && NearScreen(event->spawned->Position()))
            return false;
    }
    for (const HackShooterGroup* group : groups) {
        if (group->members.Count() != 0)
            return false;
    }
    for (const HackShooterFormation* formation : formations) {
        if (!formation->AllOffScreen())
            return false;
    }
    return true;
}

// @func 0x003ECBB0 HackShooterFormation::UpdateHidden
void HackShooterFormation::UpdateHidden()
{
    hidden = false;
    float a[4];
    float b[4];
    g_game->mainView->WorldToScreen(a, ape::Vec3{boundsMin.x, boundsMax.y, 0.0f, 0.0f});
    g_game->mainView->WorldToScreen(b, ape::Vec3{boundsMax.x, boundsMin.y, 0.0f, 0.0f});
    if ((a[0] < 0.0f && b[0] < 0.0f) || (a[0] > 1.0f && b[0] > 1.0f))
        hidden = true;
    if ((a[1] < 0.0f && b[1] < 0.0f) || (a[1] > 1.0f && b[1] > 1.0f))
        hidden = true;
}

namespace {
constexpr float kHitHighlight = 0.1f;
} // namespace

// @func 0x003EC950 HackShooterFormation::HighlightConnected
void HackShooterFormation::HighlightConnected(HackShooterEnemy* enemy)
{
    while (enemy && enemy->highlight != kHitHighlight && !(enemy->flags & HackShooterEnemy::kFlag_Destroyed)) {
        enemy->highlight = kHitHighlight;
        HighlightConnected(enemy->up);
        HighlightConnected(enemy->down);
        HighlightConnected(enemy->left);
        HighlightConnected(enemy->right);
        HighlightConnected(enemy->upLeft);
        HighlightConnected(enemy->upRight);
        HighlightConnected(enemy->downLeft);
        enemy = enemy->downRight;
    }
}

// @func 0x003ECA98 HackShooterFormation::OnEnemyHit
void HackShooterFormation::OnEnemyHit(HackShooterEnemy* enemy)
{
    HighlightConnected(enemy);
    if (enemy->up && !(enemy->up->flags & HackShooterEnemy::kFlag_Destroyed))
        enemy->up->field_E0 += 0.1f;
    for (HackShooterEnemy* n : {enemy->down, enemy->left, enemy->right, enemy->upLeft, enemy->upRight,
                                enemy->downLeft, enemy->downRight}) {
        if (n)
            n->field_E0 += 0.1f;
    }
}

// @func 0x003ED8D0 HackShooterFormation::RemoveEnemy
void HackShooterFormation::RemoveEnemy(entity::Entity* entity)
{
    entity->field_DC = nullptr;
    for (size_t i = 0; i < enemies.Count(); ++i) {
        HackShooterEnemy* enemy = enemies[i];
        if (enemy->entity != entity)
            continue;
        // Each neighbour forgets the link back to the enemy.
        struct Link {
            HackShooterEnemy* HackShooterEnemy::*toNeighbour;
            HackShooterEnemy* HackShooterEnemy::*back;
        };
        static const Link kLinks[] = {
            {&HackShooterEnemy::up, &HackShooterEnemy::down},
            {&HackShooterEnemy::down, &HackShooterEnemy::up},
            {&HackShooterEnemy::left, &HackShooterEnemy::right},
            {&HackShooterEnemy::right, &HackShooterEnemy::left},
            {&HackShooterEnemy::upLeft, &HackShooterEnemy::downRight},
            {&HackShooterEnemy::upRight, &HackShooterEnemy::downLeft},
            {&HackShooterEnemy::downLeft, &HackShooterEnemy::upRight},
            {&HackShooterEnemy::downRight, &HackShooterEnemy::upLeft},
        };
        for (const Link& link : kLinks) {
            if (HackShooterEnemy* n = enemy->*link.toNeighbour) {
                n->field_E0 += 0.5f;
                n->*link.back = nullptr;
            }
        }
        enemies.RemoveAt(i);
        return;
    }
}

// @func 0x003EBD30 HackShooterSpawnEvent::IsFarOffScreen
bool HackShooterSpawnEvent::IsFarOffScreen() const
{
    if (live && despawnOffScreen && spawned && spawned->IsOffScreen(0.05f))
        return true;
    if (!live || !spawned)
        return false;
    float screen[4];
    g_game->mainView->WorldToScreen(screen, spawned->Position());
    return screen[0] < -1.0f || screen[0] > 2.0f || screen[1] < -1.0f || screen[1] > 2.0f;
}

// @func 0x003EBB20 HackShooterSpawnEvent::Attach
void HackShooterSpawnEvent::Attach(entity::Entity* entity)
{
    constexpr uint32_t kDef_SplineFollowerA = ape::NameHash("FreeMove");
    constexpr uint32_t kDef_SplineFollowerB = ape::NameHash("Spline");
    spawned = entity;
    entity->SetRenderId(AlterEgoGame::SharedId());
    if (entity::EntityComponent* skin = entity::EntitySkin(entity))
        entity::SkinSetOwnerGroup(skin, AlterEgoGame::SharedId());

    if (desc->defName == kDef_SplineFollowerA || desc->defName == kDef_SplineFollowerB) {
        // A temporary <AeSpline> template builds the follower.
        components::AeSplineComponentDesc template_(ape::HashNameNoCase("Temp"));
        template_.owner = entity;
        follower = entity->AddComponent(&template_, true);
        static_cast<components::SplineFollowerComponent*>(follower)->Configure(
            *reinterpret_cast<const components::SplineFollowerSettings*>(desc));
        entity::UnregisterComponentTemplate(template_.name);
    }
    if (notify)
        *notify = entity;
}

// @func 0x003EF2B8 HackShooterWave::Update
void HackShooterWave::Update(float dt)
{
    auto distance = [](const ape::Vec3& a, const ape::Vec3& b) {
        const float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    };

    for (size_t i = 0; dt != 0.0f && i < events.Count(); ++i) {
        HackShooterSpawnEvent* event = events[i];
        if (!event->live) {
            if (event->time < time || event->time >= time + dt)
                continue;
            const HackShooterEventDesc& entry = *event->desc;
            ape::world::ApeObj* point = levels::FindPointObject(entry.point);
            entity::EntityDef* def = entry.entity ? entity::FindEntityDef(entry.entity) : nullptr;
            if (!def || !point)
                continue;
            ape::Vec3 scale{};
            scale.x = scale.y = scale.z = 1.0f;
            entity::EntityPlacement placement(point->GetName(), def, nullptr, point->GetWorld(), scale, true, false, 0);
            // A level placement of that name is reused with this spot.
            entity::EntityPlacement* use = &placement;
            if (entity::EntityPlacement* registered = entity::FindEntityPlacement(entry.entity)) {
                registered->sourceObject = placement.sourceObject;
                registered->transform = placement.transform;
                registered->field_60 = placement.field_60;
                registered->def = def;
                use = registered;
            }
            if (entity::Entity* spawned = def->Spawn(use)) {
                event->Attach(spawned);
                event->live = true;
                spawned->field_DC = static_cast<Spawner*>(this);
            }
            continue;
        }

        // Live: the entity counts as seen once it is on screen.
        if (event->spawned && !event->spawned->IsOffScreen(0.05f))
            event->despawnOffScreen = true;
        if (g_game->cutsceneQueue.Count() != 0 || AnySequenceRunning() || !event->spawned)
            continue;

        entity::Entity* spawned = event->spawned;
        for (int s = 0; s < 2; ++s) {
            const entity::CompoundEntity* ship = AlterEgoGame::s_ships[s];
            // NOTE: the console only checks the second ship for null.
            if (!ship)
                continue;
            const float d = distance(ship->Position(), spawned->Position());
            if (!AlterEgoGame::s_targets[s]) {
                AlterEgoGame::s_targets[s] = spawned;
                AlterEgoGame::s_targetDistances[s] = d;
            } else if (d < AlterEgoGame::s_targetDistances[s] && NextRandomFraction() < 0.3f) {
                AlterEgoGame::s_targets[s] = spawned;
                AlterEgoGame::s_targetDistances[s] = d;
            }
        }

        if (!event->IsFarOffScreen())
            continue;
        spawned->field_DC = nullptr;
        if (HackShooterSpawnEvent* next = event->next)
            next->time = time + next->delay + 0.001f;
        spawned->flags2 |= entity::kEnt2_NoUpdate;
        delete event;
        events.RemoveAtSwap(i);
        --i;
    }

    // NOTE: the console walks the groups here without doing anything.
    for (HackShooterFormation* formation : formations)
        formation->Update(dt);
    time += dt;
}

// @func 0x003F0530 HackShooterEventDesc::Parse
void HackShooterEventDesc::Parse(ape::xml::XmlElement* element)
{
    constexpr uint32_t kKind_SplineA = ape::NameHash("FreeMove");
    // (0x9260C26E is the plain kind: time and chance only.)
    constexpr uint32_t kKind_SplineB = ape::NameHash("Spline");

    element->GetHash(ape::NameHash("Point"), &point, point);
    element->GetHash(ape::NameHash("Entity"), &entity, entity);
    element->GetHash(ape::NameHash("motion"), &defName, defName);

    const bool follows = defName == kKind_SplineA || defName == kKind_SplineB;
    if (defName == kKind_SplineB)
        element->GetHash(ape::NameHash("Spline"), &spline, 0);
    if (follows) {
        element->GetFloat(ape::NameHash("SpeedMin"), &speedMin, 0.0f);
        element->GetFloat(ape::NameHash("SpeedMax"), &speedMax, 0.0f);
        element->GetFloat(ape::NameHash("RotationMin"), &spinRateMin, 0.0f);
        element->GetFloat(ape::NameHash("RotationMax"), &spinRateMax, 0.0f);
        element->GetFloat(ape::NameHash("OffsetMin"), &value64Min, 0.0f);
        element->GetFloat(ape::NameHash("offsetMax"), &value64Max, 0.0f);
        element->GetBool(ape::NameHash("Directional"), &followFlag31, false);
        element->GetFloat(0xBD63705Cu, &chaseRange, 0.0f);
        element->GetFloat(0x8732C520u, &chaseSpeed, 0.0f);
        element->GetHash(ape::NameHash("PassSpline"), &splineOnAlignX, 0);
        element->GetHash(ape::NameHash("ForwardSpline"), &splineOnAlignY, 0);
        element->GetBool(ape::NameHash("relativeMotion"), &relativeMotion, false);
        element->GetBool(0x19BBB415u, &followFlag27, false);
        element->GetBool(0xF520E524u, &screenAnchored, false);
        element->GetBool(ape::NameHash("PingPong"), &followFlag23, false);
        element->GetInt(ape::NameHash("MaxSpawns"), &count, 0);
        element->GetBool(ape::NameHash("Respawn"), &chained, false);
        element->GetFloat(ape::NameHash("spawnDelay"), &interval, 0.0f);
        element->GetHash(ape::NameHash("Point"), &startInstance, 0);
        if (element->GetHash(0x8D14DBDFu, &scriptA0, 0) == ape::xml::kQuery_Ok)
            playScriptA0 = true;
        if (element->GetHash(ape::NameHash("AttackScript"), &scriptA4, 0) == ape::xml::kQuery_Ok)
            playScriptA4 = true;
    }

    element->GetFloat(ape::NameHash("Time"), &time, 0.0f);
    element->GetFloat(ape::NameHash("Percentage"), &chance, 100.0f);
    chance *= 0.01f;   // a percentage in the file
}

// @func 0x003EFE40 HackShooterWave::OnSpawnedRemoved
// @func 0x003EFFA0 HackShooterWave::OnSpawnedRemoved (slot 9 copy)
void HackShooterWave::OnSpawnedRemoved(WorldObject* object)
{
    auto* entity = reinterpret_cast<entity::Entity*>(object);
    for (size_t i = 0; i < events.Count(); ++i) {
        HackShooterSpawnEvent* event = events[i];
        if (event->spawned != entity)
            continue;
        entity->field_DC = nullptr;
        if (HackShooterSpawnEvent* next = event->next)
            next->time = time + next->delay + 0.001f;
        delete event;
        events.RemoveAtSwap(i);
        return;
    }
    for (HackShooterFormation* formation : formations)
        formation->RemoveEnemy(entity);
}

// @func 0x003EE694 HackShooterWave::~HackShooterWave
// @func 0x003EE91C HackShooterWave::~HackShooterWave (deleting)
HackShooterWave::~HackShooterWave()
{
    auto release = [](entity::Entity* entity) {
        entity->field_DC = nullptr;
        entity->flags2 |= entity::kEnt2_NoUpdate;
    };
    for (HackShooterSpawnEvent* event : events) {
        if (event->spawned)
            release(event->spawned);
        delete event;
    }
    events.Clear();
    for (HackShooterGroup* group : groups)
        delete group;
    groups.Clear();
    for (HackShooterFormation* formation : formations) {
        for (HackShooterEnemy* enemy : formation->enemies) {
            release(enemy->entity);
            // NOTE: the console leaves the enemy records allocated.
            delete enemy;
        }
        delete formation;
    }
    formations.Clear();
}

// @func 0x003EC3A0 HackShooterEnemy::UpdateRing
void HackShooterEnemy::UpdateRing()
{
    constexpr float kPi = 3.1415f;
    constexpr float kOctant = 0.785375f;   // pi / 4 as the console has it
    constexpr float kMaxValue = 3.0f;
    if (flags & kFlag_Destroyed)
        return;

    const float wobble = ape::FastCos(phase * 2.0f * kPi / 3.0f) * 0.1f + ape::FastCos(field_D8 * 2.0f * kPi) * 0.02f;
    const auto* scripted = static_cast<const entity::ScriptedEntity*>(entity);
    const float healthShare = (scripted->health - 1.0f) / (scripted->maxHealth - 1.0f);

    // The two neighbours bounding each octant, clockwise from up.
    HackShooterEnemy* const octants[8][2] = {
        {up, upRight}, {upRight, right}, {right, downRight}, {downRight, down},
        {down, downLeft}, {downLeft, left}, {left, upLeft}, {upLeft, up},
    };
    for (int i = 0; i < kRingPoints; ++i) {
        const float angle = float(i) * 6.283f / float(kRingPoints);
        float reach = ringBase;
        float weight = 1.0f;
        auto pull = [&](const HackShooterEnemy* n, float share) {
            if (n && !(n->flags & kFlag_Destroyed)) {
                reach += share * kMaxValue;
                weight += share;
            }
        };
        for (int o = 0; o < 8; ++o) {
            const float start = o == 4 ? kPi : float(o) * kOctant;
            const float end = o == 3 ? kPi : float(o + 1) * kOctant;
            if (angle < start || (o < 7 && angle >= end))
                continue;
            const float share = (kOctant - (angle - start)) / kOctant;
            pull(octants[o][0], share);
            pull(octants[o][1], 1.0f - share);
        }
        const float value = std::min(healthShare * reach / weight + field_E0 + wobble, kMaxValue);
        ringTargets[i] = value * 2.0f / kMaxValue + 1.0f;
    }
    for (int i = 0; i < kRingPoints; ++i) {
        const float prev = ringTargets[(i + kRingPoints - 1) % kRingPoints];
        const float next = ringTargets[(i + 1) % kRingPoints];
        ringRadii[i] = ((prev + next) * 0.5f + ringTargets[i]) * 0.5f;
    }
}

// @func 0x003ECD50 HackShooterFormation::Update
void HackShooterFormation::Update(float dt)
{
    UpdateHidden();
    if (hidden)
        return;

    auto distance = [](const ape::Vec3& a, const ape::Vec3& b) {
        const float dx = a.x - b.x;
        const float dy = a.y - b.y;
        const float dz = a.z - b.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    };
    auto standing = [](const HackShooterEnemy* e) { return e && !(e->flags & HackShooterEnemy::kFlag_Destroyed); };

    for (HackShooterEnemy* enemy : enemies) {
        enemy->highlight = std::max(enemy->highlight - dt, 0.0f);
        auto* ent = static_cast<entity::ScriptedEntity*>(enemy->entity);
        const bool destroyed = (enemy->flags & HackShooterEnemy::kFlag_Destroyed) != 0;

        // Each ship's target: the first standing enemy, then sometimes a
        // closer one.
        for (int s = 0; s < 2; ++s) {
            const entity::CompoundEntity* ship = AlterEgoGame::s_ships[s];
            if (!ship || destroyed)
                continue;
            const float d = distance(ent->Position(), ship->Position());
            if (!AlterEgoGame::s_targets[s]) {
                AlterEgoGame::s_targets[s] = ent;
                AlterEgoGame::s_targetDistances[s] = d;
            } else if (d < AlterEgoGame::s_targetDistances[s] && NextRandomFraction() < 0.3f) {
                AlterEgoGame::s_targets[s] = ent;
                AlterEgoGame::s_targetDistances[s] = d;
            }
        }

        if (ent->health != enemy->startHealth)
            OnEnemyHit(enemy);
        float regrown = std::min(ent->health + 0.0005f * ape::FrameShare(), ent->maxHealth);
        const bool neighbourStanding =
            standing(enemy->up) || standing(enemy->down) || standing(enemy->left) || standing(enemy->right) ||
            standing(enemy->upLeft) || standing(enemy->upRight) || standing(enemy->downLeft) ||
            standing(enemy->downRight);
        auto setHealth = [&](float value) { ent->health = std::max(std::min(value, ent->maxHealth), 0.0f); };

        if (!destroyed) {
            if (ent->health <= 1.0f) {
                enemy->flags |= HackShooterEnemy::kFlag_Destroyed;
                ent->SetFlag80(true, -1);
                setHealth(1.0f);
            } else {
                setHealth(regrown);
            }
        } else if (neighbourStanding) {
            setHealth(regrown);
        }

        if (regrown >= 1.5f && (enemy->flags & HackShooterEnemy::kFlag_Destroyed)) {
            ent->SetFlag80(false, -1);
            enemy->flags &= ~HackShooterEnemy::kFlag_Destroyed;
        }

        if (enemy->flags & HackShooterEnemy::kFlag_Destroyed) {
            regrown = std::min(regrown + 0.005f * ape::FrameShare(), ent->maxHealth);
            if (neighbourStanding)
                setHealth(regrown);
            enemy->startHealth = ent->health;
            continue;
        }

        enemy->startHealth = ent->health;
        enemy->UpdateRing();
        enemy->phase += dt;
        if (enemy->phase > 3.0f)
            enemy->phase -= 3.0f;
        enemy->field_D8 += dt;
        if (enemy->field_D8 > 1.0f)
            enemy->field_D8 -= 1.0f;

        if (enemy->field_E0 < 0.01f) {
            enemy->field_E0 = 0.01f;
            continue;
        }
        HackShooterEnemy* const around[8] = {enemy->up,     enemy->down,    enemy->left,     enemy->right,
                                             enemy->upLeft, enemy->upRight, enemy->downLeft, enemy->downRight};
        int count = 0;
        for (const HackShooterEnemy* n : around)
            count += standing(n) ? 1 : 0;
        enemy->field_E0 = std::min(enemy->field_E0 * ape::KeepPerFrame(0.95f), 2.0f);
        if (count == 0)
            continue;
        const float handedOn = enemy->field_E0 * ape::EasePerFrame(0.3f);
        const float share = handedOn / float(count);
        enemy->field_E0 -= handedOn;
        for (HackShooterEnemy* n : around) {
            if (standing(n))
                n->field_E0 = std::min(n->field_E0 + share, 1.0f);
        }
    }
}

// @func 0x003EE1F0 HackShooterFormation::DrawMarkers
void HackShooterFormation::DrawMarkers() const
{
    if (hidden)
        return;

    // The camera looks down its -Z axis; without a game camera the world Z
    // axis stands in.
    ape::Vec3 cameraZ{0.0f, 0.0f, 1.0f, 0.0f};
    if (g_game->camera)
        cameraZ = g_game->mainView->camera.zAxis;

    std::vector<std::pair<float, HackShooterEnemy*>> byDepth;
    byDepth.reserve(enemies.Count());
    for (size_t i = 0; i < enemies.Count(); ++i) {
        HackShooterEnemy* enemy = enemies[i];
        const ape::Vec3& p = enemy->entity->Position();
        const float depth = -(p.x * cameraZ.x + p.y * cameraZ.y + p.z * cameraZ.z);
        byDepth.emplace_back(depth, enemy);
    }
    std::stable_sort(byDepth.begin(), byDepth.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });

    const float count = float(enemies.Count());
    for (size_t i = 0; i < byDepth.size(); ++i)
        DrawEnemyMarker(*this, *byDepth[i].second, (1.0f - float(i) / count) * 2.0f);
}

// @func 0x003F0118 HackShooterCheckpoint::UpdateWindow
bool HackShooterCheckpoint::UpdateWindow(float now)
{
    if (!point)
        return false;
    // NOTE: the console projects the point's local translation.
    const ape::Vec3 screen = WorldToScreenPoint(point->GetLocal().translation);

    if (frozen)
        return start <= now && progress >= now;

    const bool onScreen = screen.x > 0.0f && screen.x < 1.0f && screen.y > 0.0f && screen.y < 1.0f;
    if (onScreen) {
        if (start == -1.0f)
            start = now;
        if (now > progress)
            progress = now;
        return true;
    }
    // Off screen after having been seen: the window is complete.
    if (progress > 0.0f && now > progress)
        frozen = true;
    return false;
}

// @func 0x003F0264 AlterEgoGame::ObjectPosition
ape::Vec3 AlterEgoGame::ObjectPosition(const ape::world::ApeObj* object)
{
    if (!object)
        return {0.0f, 0.0f, 0.0f, 0.0f};
    return object->GetLocal().translation;
}

// @func 0x003F11F0 AlterEgoGame::SharedId
uint32_t AlterEgoGame::SharedId()
{
    if (s_sharedId == 0)
        s_sharedId = objects::NewCollisionGroup();
    return s_sharedId;
}

entity::CompoundEntity* AlterEgoGame::s_ships[2] = {};
entity::Entity* AlterEgoGame::s_targets[2] = {};
float AlterEgoGame::s_targetDistances[2] = {};
uint32_t AlterEgoGame::s_sharedId = 0;
agl::AglMaterial* AlterEgoGame::s_materials[2] = {};
uint32_t AlterEgoGame::s_savedPartLevels[2] = {};
uint32_t AlterEgoGame::s_savedA4 = 0;
float AlterEgoGame::s_savedHudCollectLifetime = 0.0f;
uint32_t AlterEgoGame::s_scoreLevel = 0;
float AlterEgoGame::s_ringSin[HackShooterEnemy::kRingPoints + 1] = {};
float AlterEgoGame::s_ringCos[HackShooterEnemy::kRingPoints + 1] = {};

// @func 0x003F02B8 AlterEgoGame::AlterEgoGame
AlterEgoGame::AlterEgoGame(SlyGame* gameIn, const Config* configIn, void* ownerIn)
    : Minigame(gameIn, 0, 0, ownerIn), config(*configIn)
{
    flags1C |= kFlag_BentleyAlterEgo;
}

// @func 0x003F0410 AlterEgoGame::Slot11
bool AlterEgoGame::Slot11()
{
    return true;
}

// @func 0x003F2B5C AlterEgoGame::AllowsPause
bool AlterEgoGame::AllowsPause(bool /*forPrompt*/)
{
    // NOTE: only the first ship is asked.
    const entity::CompoundEntity* ship = s_ships[0];
    if (!ship)
        return true;
    return ship->propState != kShipState_3 && ship->propState != kShipState_5;
}

// @func 0x003F0418 AlterEgoGame::StoreProgress
void AlterEgoGame::StoreProgress()
{
    game::CurrentProgress().field_158 = field_105;
}

// @func 0x003F2BA0 AlterEgoGame::Reset
void AlterEgoGame::Reset()
{
    constexpr uint32_t kLevelFlag_KeepScore = 1u << 20;   // NOTE: name from use
    constexpr uint32_t kLevelFlag_Arcade = 1u << 21;
    constexpr int kTableRows = 5;
    SlyGame* sly = g_game;

    field_F0 = 0;
    field_106 = 0;
    s_savedHudCollectLifetime = g_itemCollectHudCollectLifetimeMax.Get();
    field_105 = game::CurrentProgress().field_158 != 0;
    g_itemCollectHudCollectLifetimeMax.SetFloat(0.0f);

    // The ring tables: 25 angles around the circle, the first repeated.
    for (int i = 0; i <= HackShooterEnemy::kRingPoints; ++i) {
        const int step = i < HackShooterEnemy::kRingPoints ? i : i - HackShooterEnemy::kRingPoints;
        const float angle = float(step) * 6.283f / float(HackShooterEnemy::kRingPoints);
        s_ringSin[i] = ape::FastSin(angle);
        s_ringCos[i] = ape::FastCos(angle);
    }

    CloseOverlay();
    cameraMode = nullptr;
    endHandled = 0;
    overlayShown = false;
    s_ships[0] = nullptr;
    s_ships[1] = nullptr;
    inPlay = 1;
    newHighScore = false;
    exitHandedOver = 0;
    field_FC = 0;
    checkpoint = nullptr;

    // Every local player flies a Bentley ship.
    static_assert(offsetof(Config, shipSpeedScale) == offsetof(entity::CompoundEntity::Tuning, speedScale),
                  "the config doubles as the ships' tuning record");
    for (uint32_t i = 0; i < sly->localPlayerCount; ++i) {
        GamePlayer& player = GetGame()->players[i];
        if (!player.character)
            GetGame()->SwitchPlayerCharacter(player, ape::HashNameNoCase("AlterEgo_Bentley"), nullptr, false, false,
                                             false, false, true);
        auto* ship = static_cast<entity::CompoundEntity*>(player.character);
        ship->classBits |= 1;
        s_ships[i] = ship;
        ship->buffFlags &= ~0x01000000u;

        // Facing along x, the second ship where the first one is.
        ape::Matrix34 start = ship->transform;
        start.xAxis.x = 0.0f;
        start.xAxis.y = 0.0f;
        start.xAxis.z = -1.0f;
        start.zAxis.x = 1.0f;
        start.zAxis.y = 0.0f;
        start.zAxis.z = 0.0f;
        if (i == 1) {
            const ape::Vec3& first = GetGame()->players[0].character->Position();
            start.translation.x = first.x;
            start.translation.y = first.y;
            start.translation.z = first.z;
        }
        ship->startTransform = start;
        ship->SetTransform(start);
        ship->SetTuning(reinterpret_cast<const entity::CompoundEntity::Tuning*>(&config));
        ship->shipIndex = int32_t(i);
    }

    // The formation entities stay hidden until their wave comes.
    // NOTE: the console reads the formations of the first wave description
    // for every wave (with each wave's own formation count).
    for (uint32_t w = 0; w < config.waveCount; ++w) {
        HackShooterWaveDesc& wave = config.waves[w];
        wave.used = false;
        for (int32_t f = 0; f < wave.formationCount; ++f) {
            if (f >= config.waves[0].formationCount)
                break;   // PC: past the end of the first wave's list
            const HackShooterFormationDesc& formation = config.waves[0].formations[f];
            if (formation.count <= 0)
                continue;
            for (int32_t n = 0; n < formation.count; ++n) {
                entity::Entity* entity = entity::FindEntity(formation.names[n]);
                if (!entity)
                    continue;
                entity->SetVisible(false, true, true, true);
                entity->SetVisibilityDeferred(false, false);
                // Their scripts rest until the formation is built.
                if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(entity->GetAnimScript()))
                    script->SetActive(false);
            }
        }
    }

    SharedId();
    SetState(0, 0);

    // The shooter camera along the spline, from the camera definition's view.
    if (entity::GameCamera* camera = sly->camera) {
        auto* mode = new camera::ShooterCameraMode(camera);
        cameraMode = mode;
        auto* spline = static_cast<ape::world::ApeSplineInstance*>(
            ape::world::FindObject(config.cameraSpline, ape::world::kObjType_SplineInstance));
        ape::world::ApeDef** def = ape::world::GetDefMap(ape::world::kObjType_CameraDef).Find(config.cameraTarget);
        auto* cameraDef = def ? static_cast<ape::world::ApeCameraDef*>(*def) : nullptr;
        if (spline && cameraDef) {
            mode->cameraDef = cameraDef;
            mode->spline = spline;
            mode->ComputeOffset();
            mode->progress = spline->FindClosestParam(s_ships[0]->Position(), nullptr, nullptr);
            entity::CameraView current;
            camera->GetView(current);
            camera->SetView(camera::CameraViewState(cameraDef->m_transform, cameraDef->m_fov, current.field_44), false);
        }
        camera->PushMode(-1.0f, mode, false);

        for (uint32_t i = 0; i < config.nodeCount; ++i) {
            auto* node = new (ape::BucketAlloc(kNodeSize)) HackShooterCheckpoint();
            node->start = -1.0f;
            node->field_08 = -1.0f;
            node->progress = -1.0f;
            node->point = levels::FindPointObject(config.nodeNames[i]);
            nodes.Add(node);
        }
    }

    // The marker materials: alpha blended, double sided, the second drawn
    // over everything.
    field_98 = -1.0f;
    if (agl::AglTexture* texture = agl::GetDefaultTexture(1)) {
        for (int i = 0; i < 2; ++i) {
            agl::AglMaterial* material = agl::CreateSpriteMaterial(texture);
            s_materials[i] = material;
            material->blendEnable = true;
            material->blendSrc = agl::gpu::BlendFactor::SrcAlpha;
            material->blendEquation = agl::gpu::BlendEquation::Add;
            material->blendDst = agl::gpu::BlendFactor::OneMinusSrcAlpha;
            material->cullFrontFace = 0;
            material->depthFunc = agl::gpu::CompareFunc::Less;
            material->depthTest = i == 0;
        }
    }

    // The score: arcade levels show their table and may carry the score of
    // the previous level over; otherwise it starts from nothing.
    const LevelParams* level = sly ? sly->levelParams : nullptr;
    auto* firstShip = sly ? static_cast<entity::CompoundEntity*>(sly->players[0].character) : nullptr;
    auto clearScore = [this, firstShip] {
        s_savedA4 = 0;
        score = 0;
        firstShip->score = 0;
        s_savedPartLevels[0] = 0;
        s_savedPartLevels[1] = 0;
    };
    if (level && (level->flags & kLevelFlag_Arcade)) {
        auto& table = game::CurrentProgress().arcade[level->field_15CC];
        if (hud::HudObject* board = hud::Find(kHud_PauseOverlay)) {
            for (int row = 0; row < kTableRows; ++row) {
                char shown[5] = {};
                std::memcpy(shown, table.initials[row], 4);
                hud::SetFieldText(board, ape::TempFormat("%d.", row + 1), uint32_t(4 + row * 3));
                hud::SetFieldText(board, ape::TempFormat("%d", table.scores[row]), uint32_t(5 + row * 3));
                hud::SetFieldText(board, shown, uint32_t(6 + row * 3));
            }
        }
        if ((level->flags & kLevelFlag_KeepScore) && s_scoreLevel != sly->pendingLevelHash) {
            score = s_savedA4;
            firstShip->score = int32_t(s_savedA4);
        } else {
            clearScore();
        }
        s_scoreLevel = sly->pendingLevelHash;
    } else {
        clearScore();
    }

    if (hud::HudObject* board = hud::Find(kHud_PauseOverlay)) {
        board->SetFieldText("$BUTTON_X $ArcadePlay", 0x13);
        board->SetFieldVisible(true, 0x14);
    }
}

// @func 0x003F3A98 AlterEgoGame::CleanUp
void AlterEgoGame::CleanUp()
{
    g_itemCollectHudCollectLifetimeMax.SetFloat(s_savedHudCollectLifetime);

    // The pause backdrop goes off at once.
    g_game->blur.Start(g_gamePauseScreenBlurIntensity.Get(), 0.0f, 0.0f,
                       uint32_t(g_gamePauseScreenBlurDepth.Get()), true);
    g_game->desaturation.Set(1.0f, 0.0f, 0.0f, g_gamePauseScreenDesatColor.Get(), kWhite, 2, 0, true,
                             backdropSlot);
    s_savedA4 = score;

    // Delete the waves, last first.
    while (waves.Count() != 0) {
        const size_t last = waves.Count() - 1;
        delete waves[last];
        waves.RemoveAt(last);
    }

    // Take the shooter camera mode off the game camera when it is on top.
    if (GetGame()->players[0].character) {
        entity::GameCamera* camera = GetGame()->camera;
        if (camera && camera->TopMode() && camera->TopMode() == cameraMode)
            camera->RemoveMode(-1.0f, cameraMode);
    }
    cameraMode = nullptr;

    for (agl::AglMaterial*& material : s_materials) {
        if (material)
            material->Release();
        material = nullptr;
    }

    for (uint32_t i = 0; i < config.nodeCount; ++i)
        ape::BucketFree(nodes[i], kNodeSize);
    nodes.Clear();

    // The ships' part levels carry over to the next level of the job.
    if (g_game && g_game->levelParams) {
        for (int i = 0; i < 2; ++i) {
            if (s_ships[i])
                s_savedPartLevels[i] = s_ships[i]->partLevel;
        }
    }
    s_sharedId = 0;
    s_ships[0] = nullptr;
    s_ships[1] = nullptr;
    s_savedA4 = score;
    hud::ShowByName(kHud_ShooterOverlay, false, true, false);
}

// @func 0x003F0448 AlterEgoGame::PrepareRender
void AlterEgoGame::PrepareRender()
{
    for (size_t i = 0; i < waves.Count(); ++i) {
        const HackShooterWave* wave = waves[i];
        if (!wave->active)
            continue;
        for (size_t j = 0; j < wave->formations.Count(); ++j)
            wave->formations[j]->DrawMarkers();
    }
}

// @func 0x003F22F8 AlterEgoGame::OpenOverlay
void AlterEgoGame::OpenOverlay()
{
    if (!overlayShown) {
        s_savedPartLevels[0] = 0;
        s_savedPartLevels[1] = 0;

        const float intro = g_gamePauseScreenBlurOutroDuration.Get();
        g_game->blur.Start(0.0f, g_gamePauseScreenBlurIntensity.Get(), intro,
                           uint32_t(g_gamePauseScreenBlurDepth.Get()), false);
        const int slot = g_game->desaturation.Set(0.0f, 1.0f, intro, kWhite, g_gamePauseScreenDesatColor.Get(), 2, 0,
                                                  false, -1);
        backdropSlot = uint8_t(slot);
        // NOTE: the console passes the desaturation slot as the flag.
        hud::ShowTextByName(-1.0f, kHud_PauseOverlay, nullptr, true, slot != 0);

        // Hide the shooter HUD and meter B while the overlay is up.
        auto hideVisible = [this](hud::HudObject* element) {
            if (!element || !element->object || !element->object->IsVisible())
                return;
            element->SetActive(false);
            overlayItems.PushBack(element);
        };
        if (hud::HudObject** found = hud::Hud().objects.Find(kHud_ShooterOverlay))
            hideVisible(*found);
        hideVisible(hud::Hud().meterB);
        overlayShown = true;
    }
    if (hud::HudObject** found = hud::Hud().objects.Find(kHud_C0E4A7C9))
        if (*found)
            (*found)->SetActive(false);
}

// @func 0x003F123C AlterEgoGame::EnterHighScore
bool AlterEgoGame::EnterHighScore()
{
    constexpr uint32_t kLevelFlag_Arcade = 1u << 21;
    constexpr int kRows = 5;
    // HUD text fields of table row `row`: score and initials.
    auto scoreField = [](int row) { return uint32_t(5 + row * 3); };
    auto initialsField = [](int row) { return uint32_t(6 + row * 3); };

    newHighScore = false;
    const LevelParams* level = g_game ? g_game->levelParams : nullptr;
    if (!level || (level->flags & kLevelFlag_Arcade) == 0)
        return false;

    auto& table = game::CurrentProgress().arcade[level->field_15CC];
    highScoreRank = 0;
    hud::HudObject* board = hud::Find(kHud_PauseOverlay);
    // From the bottom up, every entry the score beats moves down a row.
    for (int row = kRows - 1; row >= 0; --row) {
        if (score <= uint32_t(table.scores[row]))
            continue;
        highScoreRank = row;
        newHighScore = true;
        if (row + 1 >= kRows)
            continue;
        char shown[5] = {};
        std::memcpy(shown, table.initials[row], 4);
        if (board) {
            hud::SetFieldText(board, ape::TempFormat("%d", table.scores[row]), scoreField(row + 1));
            hud::SetFieldText(board, shown, initialsField(row + 1));
        }
        std::memcpy(table.initials[row + 1], table.initials[row], 4);
        table.scores[row + 1] = table.scores[row];
    }

    if (newHighScore) {
        game::GetJobManager()->RecordArcadeScore(level->field_15CC, highScoreRank);
        std::memset(initials, ' ', 4);
        initials[4] = '\0';
        initialsCursor = 0;
        std::memcpy(table.initials[highScoreRank], initials, 4);
        table.scores[highScoreRank] = int32_t(score);
        // The initials are shown with the first (blank) letter as a dot.
        char shown[5];
        std::memcpy(shown, initials, sizeof(shown));
        if (shown[0] == ' ')
            shown[0] = '.';
        if (board) {
            hud::SetFieldText(board, ape::TempFormat("%d", score), scoreField(highScoreRank));
            hud::SetFieldText(board, shown, initialsField(highScoreRank));
            board->FieldScale(rankFieldScale, scoreField(highScoreRank));
        }
    }
    blinkTime = 0.6f;
    stickDir = ape::Vec3{};
    return newHighScore;
}

// @func 0x003F1868 AlterEgoGame::EnterInitials
void AlterEgoGame::EnterInitials(float dt)
{
    // Pad bits of the entry. NOTE: 0x01/0x02 are the d-pad down/up bits
    // (see objects::VehiclePadButton); 0x80/0x40 are taken as confirm/back.
    constexpr uint32_t kPadNext = 0x01;
    constexpr uint32_t kPadPrevious = 0x02;
    constexpr uint32_t kPadBack = 0x40;
    constexpr uint32_t kPadConfirm = 0x80;
    constexpr uint32_t kScript_Click = ape::NameHash("HighScoreButton");
    constexpr float kRepeatDelay = 0.4f;
    constexpr float kBlinkPeriod = 0.6f;
    constexpr int kLetters = 4;

    hud::HudObject* board = hud::Find(kHud_PauseOverlay);
    const AppPlayer& pad = GetGame()->Player(0).Pad();
    auto pressed = [&pad](uint32_t bit) { return (pad.inputFlags & bit) && (pad.inputMask & bit); };
    auto click = [board] {
        if (board)
            board->SetScriptState(kScript_Click);
    };
    // The row as entered, the cursor's blank letter shown as a dot.
    auto showEntry = [this, board] {
        char shown[5];
        std::memcpy(shown, initials, sizeof(shown));
        if (shown[initialsCursor] == ' ')
            shown[initialsCursor] = '.';
        if (board) {
            hud::SetFieldText(board, ape::TempFormat("%d", score), uint32_t(5 + highScoreRank * 3));
            hud::SetFieldText(board, shown, uint32_t(6 + highScoreRank * 3));
        }
    };

    if (pressed(kPadConfirm)) {
        ++initialsCursor;
        click();
        if (initialsCursor == kLetters) {
            // Done: the ships' scores and the carried score are cleared and
            // the minigame moves to its end state.
            SlyGame* game = GetGame();
            if (entity::Entity* second = game->players[1].character)
                static_cast<entity::CompoundEntity*>(second)->score = 0;
            static_cast<entity::CompoundEntity*>(game->players[0].character)->score = 0;
            s_savedA4 = 0;
            if (GetState(0) != 7)
                SetState(0, 7);
            return;
        }
        showEntry();
    }
    if (pressed(kPadBack)) {
        click();
        if (initialsCursor != 0) {
            initials[initialsCursor] = ' ';
            --initialsCursor;
            showEntry();
        }
    }

    // The stick works as up/down with a repeat delay.
    const float stickY = pad.GetAnalog(1);
    float input = std::fabs(stickY);
    ape::Vec3 dir{};
    if (input >= 0.1f)
        dir.y = stickY > 0.0f ? -1.0f : 1.0f;
    else
        input = 0.0f;
    stickDir = dir;

    bool next = pressed(kPadNext);
    if (input > 0.0f && dir.y > 0.0f && letterRepeat <= 0.0f) {
        letterRepeat = kRepeatDelay;
        next = true;
    }
    if (next) {
        input = 1.0f;
        click();
        char& letter = initials[initialsCursor];
        letter = letter == ' ' ? 'A' : letter == 'Z' ? ' ' : char(letter + 1);
        showEntry();
    }

    bool previous = pressed(kPadPrevious);
    if (input > 0.0f && dir.y < 0.0f && letterRepeat <= 0.0f) {
        letterRepeat = kRepeatDelay;
        previous = true;
    }
    if (previous || (pad.inputFlags & kPadPrevious))
        input = 1.0f;
    letterRepeat -= dt;
    if (previous) {
        click();
        char& letter = initials[initialsCursor];
        letter = letter == ' ' ? 'Z' : letter == 'A' ? ' ' : char(letter - 1);
        showEntry();
    }

    // The row's score pulses.
    const float pulse = 1.0f + 0.2f * ape::FastSin(blinkTime * 2.0f * 3.1415f / kBlinkPeriod);
    const uint32_t scoreField = uint32_t(5 + highScoreRank * 3);
    ape::Vec3 scale{};
    scale.x = rankFieldScale[0] * pulse;
    scale.y = rankFieldScale[1] * pulse;
    scale.z = 1.0f;
    hud::SetFieldScale(board, scale, scoreField);
    hud::SetFieldText(board, ape::TempFormat("%d", score), scoreField);

    // The cursor letter blinks off for the second half of the cycle while
    // nothing is pressed.
    blinkTime -= dt;
    if (blinkTime <= 0.0f)
        blinkTime = kBlinkPeriod;
    char shown[5];
    std::memcpy(shown, initials, sizeof(shown));
    if (blinkTime <= kBlinkPeriod * 0.5f) {
        if (input == 0.0f)
            shown[initialsCursor] = ' ';
    } else if (shown[initialsCursor] == ' ') {
        shown[initialsCursor] = '.';
    }
    hud::SetFieldText(board, shown, uint32_t(6 + highScoreRank * 3));

    // The table keeps the letters as they are entered.
    const LevelParams* level = g_game->levelParams;
    std::memcpy(game::CurrentProgress().arcade[level->field_15CC].initials[highScoreRank], initials, kLetters);
}

// @func 0x003F2990 AlterEgoGame::RewindToCheckpoint
void AlterEgoGame::RewindToCheckpoint()
{
    auto* mode = static_cast<camera::ShooterCameraMode*>(cameraMode);
    const float current = mode->progress;
    int best = -1;
    if (nodes.Count() != 0) {
        best = 0;
        checkpoint = nodes[0];
    }
    ape::Vec3 here{};
    mode->spline->EvaluatePosition(current, here, false);
    float bestDistance = 100000.0f;
    for (size_t i = 0; i < nodes.Count(); ++i) {
        const float progress = nodes[i]->progress;
        if (!(progress < current && progress > -1.0f))
            continue;
        ape::Vec3 there{};
        mode->spline->EvaluatePosition(progress, there, false);
        const float dx = there.x - here.x;
        const float dy = there.y - here.y;
        const float distance = std::sqrt(dx * dx + dy * dy);
        if (distance > 10.0f && distance < bestDistance) {
            best = int(i);
            bestDistance = distance;
        }
    }
    if (best < 0)
        return;
    HackShooterCheckpoint* target = nodes[size_t(best)];
    mode->rewinding = true;
    mode->rewindStop = target->start * 0.2f + target->progress * 0.8f;
    checkpoint = target;
}

// @func 0x003F2718 AlterEgoGame::CloseOverlay
void AlterEgoGame::CloseOverlay()
{
    if (overlayShown) {
        hud::ShowByName(kHud_PauseOverlay, false, true, false);
        for (size_t i = 0; i < overlayItems.Count(); ++i)
            overlayItems[i]->SetActive(true);
        overlayItems.Clear();

        const float outro = g_gamePauseScreenBlurOutroDuration.Get();
        g_game->blur.Start(g_gamePauseScreenBlurIntensity.Get(), 0.0f, outro,
                           uint32_t(g_gamePauseScreenBlurDepth.Get()), true);
        g_game->desaturation.Set(1.0f, 0.0f, outro, g_gamePauseScreenDesatColor.Get(), kWhite, 2, 0, true,
                                 backdropSlot);
    }
    overlayShown = false;
}

// @func 0x003F3F50 AlterEgoGame::AddWave
void AlterEgoGame::AddWave(HackShooterWaveDesc& desc)
{
    desc.used = true;
    auto* wave = new HackShooterWave();
    wave->Setup(desc);
    wave->active = true;

    // The wave waits at its point of the camera spline.
    if (auto* spline = ape::world::ApeTInstanceList<ape::world::ApeSplineInstance>::Find(config.cameraSpline))
        spline->EvaluatePosition(desc.splineParam, wave->position, false);
    waves.Add(wave);

    if (desc.setsSpeed)
        field_9C = desc.speed;
}

// @func 0x003F4118 AlterEgoGame::ShipsDestroyed
bool AlterEgoGame::ShipsDestroyed()
{
    const entity::CompoundEntity* ship = s_ships[0];
    return ship && ship->health <= 0.0f;
}


namespace {

// Registered HUD element by name, whatever its type (0x0077D114). NOTE: a
// copy of the HUD module's lookup kept next to its only caller.
// @func 0x0077D114 FindHudElement
hud::HudObject* FindHudElement(uint32_t name)
{
    if (name == 0)
        return nullptr;
    hud::HudObject** found = hud::Hud().objects.Find(name);
    return found ? *found : nullptr;
}

// Turns the shooter camera towards `point` (0x0077D0D8): the point is kept
// in the mode's aim offset and the mode follows it.
// @func 0x0077D0D8 AimShooterCamera
void AimShooterCamera(camera::CameraMode* mode, const ape::Vec3& point)
{
    auto* shooter = static_cast<camera::ShooterCameraMode*>(mode);
    shooter->aimOffset.x = point.x;
    shooter->aimOffset.y = point.y;
    shooter->aimOffset.z = point.z;
    shooter->followCamera = true;
}

entity::CompoundEntity* PlayerShip(int index)
{
    return static_cast<entity::CompoundEntity*>(g_game->players[index].character);
}

bool CutsceneOrSequenceRunning()
{
    return g_game->cutsceneQueue.Count() != 0 || AnySequenceRunning();
}

// Starts the job `episode` names and plays its first goal (the arcade
// table's "next" and "quit" hashes of the level parameters).
void StartEpisode(uint32_t episode)
{
    game::JobManager* jobs = game::GetJobManager();
    const uint32_t index = jobs->EpisodeIndex(episode);
    if (index == 0xFFFFFFFFu)
        return;
    jobs->StartJob(index);
    if (goals::Goal* goal = game::PlayerGoalAt(0))
        jobs->PlayGoal(goal, true, false);
}

} // namespace

// @func 0x003F4198 AlterEgoGame::OnMessage
bool AlterEgoGame::OnMessage(const Message& message)
{
    // The tracked goal that ends the shooter. NOTE: name unknown.
    constexpr uint32_t kGoal_ShooterOver = ape::NameHash("WinAlterEgo");
    constexpr uint32_t kLevelFlag_KeepScore = 1u << 20;   // NOTE: name from use
    constexpr uint32_t kLevelFlag_Arcade = 1u << 21;
    constexpr uint32_t kCutscene_TwoShips = ape::NameHash("AlterEgoBeginMulti");
    constexpr uint32_t kCutscene_OneShip = ape::NameHash("AlterEgoBegin");
    constexpr uint32_t kScript_HighScoreJingle = ape::NameHash("AlterEgoHighScore");  // NOTE: name from use
    constexpr uint32_t kEvent_ShooterRestart = 0x08B95E45u;
    constexpr uint32_t kFx_ShipsDestroyed = ape::NameHash("Death");
    constexpr uint32_t kHud_Score = kHud_ShooterOverlay;
    constexpr uint32_t kRetryLevel_Hub = ape::NameHash("FrontEnd");  // NOTE: level hash that goes back to the front end
    constexpr uint32_t kPadBack = 0x40;
    constexpr uint32_t kPadConfirm = 0x80;
    constexpr int32_t kShip_Frozen = 1;
    constexpr int32_t kShip_Flying = 2;
    constexpr int32_t kShip_Outro = 0x11;

    if (!cameraMode || !GetGame()->players[0].character)
        return true;

    const LevelParams* level = g_game ? g_game->levelParams : nullptr;
    auto levelFlag = [level](uint32_t flag) { return level && (level->flags & flag) != 0; };
    auto shooterOverGoal = [] {
        const goals::Goal* goal = game::GetJobManager()->trackedGoal;
        return goal && goal->nameHash == kGoal_ShooterOver;
    };
    auto powMeterActive = [](bool active) {
        if (hud::HudObject* meter = hud::Hud().powMeter)
            meter->SetActive(active);
    };
    auto setShipStates = [](int32_t state) {
        if (entity::CompoundEntity* second = PlayerShip(1))
            second->SetPropState(state, 0);
        PlayerShip(0)->SetPropState(state, 0);
    };
    auto toState = [this](uint8_t state) {
        if (GetState(0) != state)
            SetState(0, state);
    };
    // The outro cutscene (one for each ship count), the ships' scores, then
    // the restart state.
    auto playOutro = [this, &setShipStates](int32_t shipScore) {
        const bool twoShips = PlayerShip(1) != nullptr;
        g_game->QueueCutscene(twoShips ? kCutscene_TwoShips : kCutscene_OneShip, 0, false, nullptr, 0, 0, nullptr,
                              false, false, false);
        setShipStates(kShip_Outro);
        if (twoShips)
            PlayerShip(1)->score = shipScore;
        PlayerShip(0)->score = shipScore;
        SetState(0, kState_Restart);
    };
    // Waves whose point of the spline the camera passed this frame come in
    // (none while the end-of-game goal is tracked).
    auto addPassedWaves = [this, &shooterOverGoal](float progress) {
        if (!(progress > field_98))
            return;
        for (uint32_t i = 0; i < config.waveCount; ++i) {
            HackShooterWaveDesc& desc = config.waves[i];
            if (desc.used || !(progress > desc.splineParam) || !(field_98 <= desc.splineParam))
                continue;
            if (!shooterOverGoal())
                AddWave(desc);
        }
    };

    // -- end of the game, checked on every message --------------------------------
    bool over = false;
    if (shooterOverGoal()) {
        over = true;
        if (s_ships[0]) {
            if (!endHandled) {
                endHandled = 1;
                if (GetState(0) != kState_Exit && level && level->field_15C8 == 0) {
                    if (EnterHighScore() && levelFlag(kLevelFlag_Arcade)) {
                        inPlay = 0;
                        initialsCursor = 0;
                        SetState(0, kState_Initials);
                    } else if (levelFlag(kLevelFlag_Arcade)) {
                        inPlay = 0;
                        toState(kState_Exit);
                    }
                }
            }
            for (entity::CompoundEntity* ship : s_ships) {
                if (!ship)
                    continue;
                ship->SetMinigameOver(true);
                AimShooterCamera(cameraMode, ship->Position());
            }
        } else if (s_ships[1]) {
            s_ships[1]->SetMinigameOver(true);
            AimShooterCamera(cameraMode, s_ships[1]->Position());
        }
    }
    if (s_ships[0] && s_ships[0]->IsMinigameOver() && !endHandled)
        AimShooterCamera(cameraMode, s_ships[0]->Position());
    else if (s_ships[1] && s_ships[1]->IsMinigameOver() && !endHandled)
        // NOTE: the console also builds a camera view (fov 55, focus 7.5)
        // from the game camera here and drops it.
        AimShooterCamera(cameraMode, s_ships[1]->Position());
    if (s_ships[1])
        if (hud::HudObject* element = FindHudElement(kHud_C0E4A7C9))
            element->SetActive(false);

    if (over || message.type != kMsg_Update)
        return true;

    auto* mode = static_cast<camera::ShooterCameraMode*>(cameraMode);
    switch (GetState(0)) {
    case kState_Intro:
        SetState(0, kState_Ready);
        powMeterActive(false);
        for (int i = 0; i < 2; ++i) {
            if (!s_ships[i])
                continue;
            s_ships[i]->SetPartLevel(s_savedPartLevels[i]);
            s_ships[i]->score = int32_t(score);
        }
        break;

    case kState_Ready:
        powMeterActive(false);
        hud::SetContextByString(nullptr, "");
        if (!(TimeInState(0) > 0.5f))
            break;
        if (levelFlag(kLevelFlag_Arcade) && !levelFlag(kLevelFlag_KeepScore)) {
            SetState(0, kState_RetryPrompt);
            s_savedA4 = 0;
        } else if (levelFlag(kLevelFlag_Arcade)) {
            playOutro(int32_t(s_savedA4));
        } else {
            s_savedA4 = 0;
            if (mode->progress < 0.05f) {
                playOutro(0);
            } else {
                SetState(0, kState_Play);
                setShipStates(kShip_Flying);
            }
        }
        break;

    case kState_Play: {
        for (size_t i = 0; i < nodes.Count(); ++i)
            if (nodes[i]->UpdateWindow(mode->progress))
                break;

        if (ShipsDestroyed()) {
            if (EnterHighScore()) {
                const uint8_t state = GetState(0);
                if (state != kState_Exit && state != kState_Initials) {
                    endHandled = 0;
                    inPlay = 0;
                    initialsCursor = 0;
                    SetState(0, kState_Initials);
                }
            } else if (levelFlag(kLevelFlag_Arcade)) {
                toState(kState_Exit);
            } else {
                SetState(0, kState_Lost);
                GetGame()->ChangeState(1, 5);
            }
            if (!s_ships[1])
                s_ships[0]->PlayPowerUpFx(kFx_ShipsDestroyed);
            return true;
        }
        if (!cameraMode)
            return true;

        // The camera speed eases towards the wave's speed; the restart
        // state holds it.
        field_A0 = field_A0 * 0.9f + field_9C * 0.1f;
        float speed = field_A0;
        if (GetState(0) == kState_Restart) {
            speed = 0.0f;
            field_A0 = 0.0f;
        }
        mode->speedScale = speed;
        if (mode->rewinding && checkpoint) {
            for (entity::CompoundEntity* ship : s_ships)
                if (ship)
                    ship->SetPosition(ObjectPosition(checkpoint->point));
        }

        // POW meter: single ship play while the camera moves.
        if (field_A0 != 0.0f && !mode->rewinding) {
            hud::HudObject* meter = hud::Hud().powMeter;
            if (!s_ships[1] && meter) {
                const bool shown = meter->object && meter->object->IsVisible();
                if (g_game->menu != 0) {
                    meter->SetActive(false);
                } else if (shown) {
                    static_cast<hud::HudPowMeter*>(meter)->SetPipCount(int(s_ships[0]->powPips));
                } else {
                    meter->SetActive(true);
                    static_cast<hud::HudPowMeter*>(meter)->Show();
                    static_cast<hud::HudPowMeter*>(meter)->SetPipCount(int(s_ships[0]->powPips));
                }
            }
        } else {
            powMeterActive(false);
        }

        // The first player's score on the HUD; the arcade flashes changes.
        for (uint32_t i = 0; i < g_game->localPlayerCount; ++i) {
            GamePlayer& player = g_game->players[i];
            auto* ship = static_cast<entity::CompoundEntity*>(player.character);
            if (!ship || !player.Pad().IsPadConnected() || i != 0)
                continue;
            if (score != uint32_t(ship->score) && levelFlag(kLevelFlag_Arcade)) {
                static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4 the engine's transparent black
                hud::ShowTextByName(-1.0f, kHud_Score, ape::TempFormat("%05d", 0), true, false, nullptr, kNoTint);
            }
            score = uint32_t(ship->score);
            if (hud::HudObject* text = hud::Find(kHud_Score))
                text->SetFieldText(ape::TempFormat("%05d", ship->score), 0);
        }

        const float progress = mode->progress;
        addPassedWaves(progress);
        s_targets[0] = nullptr;
        s_targets[1] = nullptr;
        field_98 = progress;

        // Finished waves go (the last one takes their place); the others
        // update. The ships' shared target follows.
        for (size_t i = 0; i < waves.Count();) {
            HackShooterWave* wave = waves[i];
            if (wave->IsFinished()) {
                delete wave;
                waves[i] = waves[waves.Count() - 1];
                waves.PopBack();
            } else {
                wave->Update(message.dt);
                ++i;
            }
            if (s_ships[0])
                entity::CompoundEntity::SetTarget(s_targets[0]);
            if (s_ships[1])
                entity::CompoundEntity::SetTarget(s_targets[1]);
        }
        break;
    }

    case kState_Lost:
        powMeterActive(false);
        break;

    case kState_RetryPrompt: {
        OpenOverlay();
        powMeterActive(false);
        inPlay = 0;
        mode->speedScale = 0.0f;
        const float progress = mode->progress;
        addPassedWaves(progress);
        field_98 = progress;
        hud::SetContextByString(nullptr, "");
        hud::UpdateMeterA();

        const AppPlayer& pad = g_game->Player(0).Pad();
        auto pressed = [&pad](uint32_t bit) { return (pad.inputFlags & bit) && (pad.inputMask & bit); };
        if (pressed(kPadConfirm)) {
            s_savedA4 = 0;
            playOutro(0);
            CloseOverlay();
        }
        if (pressed(kPadBack)) {
            // Leave: the level's "next" job, or its exit level.
            const uint32_t jobId = level->hashes158C[3];
            const uint32_t episode = level->hashes158C[2];
            if (jobId && episode) {
                if (game::GetJobManager()->FindJobById(jobId))
                    StartEpisode(episode);
            } else if (const uint32_t exitLevel = level->hashes158C[4]) {
                game::GetJobManager()->EndJob(false);
                GetGame()->ChangeState(1, 5);
                if (exitLevel == kRetryLevel_Hub) {
                    g_game->ChangeState(0, 0);
                    g_game->ChangeState(1, 7);
                } else {
                    g_game->RequestLevel(exitLevel, false);
                }
            }
            return true;
        }
        break;
    }

    case kState_Initials: {
        powMeterActive(false);
        if (hud::HudObject* board = hud::Find(kHud_PauseOverlay)) {
            board->SetFieldText("$STR_HIGHSCORE_PROMPT", 0x13);
            board->SetFieldVisible(false, 0x14);
        }
        if (g_game->cutsceneQueue.Count() == 0 && TimeInState(0) > 0.1f) {
            if (!overlayShown)
                StartObjectScript(kScript_HighScoreJingle, nullptr, 0, true);
            OpenOverlay();
            mode->speedScale = 0.0f;
            inPlay = 0;
            EnterInitials(message.dt);
        } else if (g_game->cutsceneQueue.Count() != 0) {
            SetTimeInState(0, 0.0f);
        }
        break;
    }

    case kState_Exit:
        powMeterActive(false);
        if (!(TimeInState(0) > 0.1f) || exitHandedOver)
            break;
        if (!CutsceneOrSequenceRunning()) {
            // The level's follow-up job: the second hash after a game over
            // that was handled, otherwise the first; none leaves the level.
            const uint32_t next = (endHandled && level->hashes158C[1]) ? level->hashes158C[1] : level->hashes158C[0];
            s_savedA4 = 0;
            if (next)
                StartEpisode(next);
            else
                GetGame()->ChangeState(1, 5);
        }
        exitHandedOver = 1;
        break;

    case kState_Restart:
        powMeterActive(false);
        if (!CutsceneOrSequenceRunning() && TimeInState(0) > 0.1f) {
            SetState(0, kState_Play);
            if (entity::Entity* second = g_game->players[1].character)
                static_cast<entity::CompoundEntity*>(second)->SetPropState(kShip_Flying, 0);
            PlayerShip(0)->SetPropState(kShip_Flying, 0);
            GameEvent event;
            InitEvent1C(event, kEvent_ShooterRestart, 0, 0);
            g_game->RecordEvent(0, event);
        } else {
            setShipStates(kShip_Frozen);
            // The ships face along x again.
            for (int i = 0; i < 2; ++i) {
                entity::CompoundEntity* ship = PlayerShip(i);
                if (!ship)
                    continue;
                ape::Matrix34 facing = ship->transform;
                ape::Matrix34SetZAxis(facing, {1.0f, 0.0f, 0.0f, 0.0f});
                ape::Vec3Copy(facing.xAxis, {0.0f, 0.0f, -1.0f, 0.0f});
                ape::Matrix34SetYAxis(facing, {0.0f, 1.0f, 0.0f, 0.0f});
                ship->SetTransform(facing);
            }
        }
        break;

    default:
        break;
    }
    return true;
}

} // namespace gameplay
} // namespace sly
