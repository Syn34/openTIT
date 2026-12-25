// openTIT - Goals that run a minigame (Bentley vs Penelope, penguin games,
// fencing, fishing, QTE, bartender).
#include "sly/game/goals/GoalTypes.h"

#include "ape/core/ApeString.h"
#include "ape/xml/ApeXml.h"
#include "sly/game/goals/GoalHooks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sly {
namespace goals {

namespace {

constexpr uint32_t kEvent_MinigameWon  = 0x0D;
constexpr uint32_t kEvent_MinigameLost = 0x0E;

enum class ParamType : uint8_t { Hash, Float, Int };

// One configuration word: the attribute it comes from and its default.
struct ConfigParam {
    int word;
    ParamType type;
    uint32_t attr;
    int32_t intDefault;   // integers only; hashes default to 0
    float floatDefault = 0.0f;
};

void ReadConfig(ape::xml::XmlElement* xml, MinigameConfig& config, const ConfigParam* params,
                size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        const ConfigParam& p = params[i];
        uint32_t& word = config.words[p.word];
        switch (p.type) {
        case ParamType::Hash:
            xml->GetHash(p.attr, &word, 0);
            break;
        case ParamType::Float: {
            float value = p.floatDefault;
            xml->GetFloat(p.attr, &value, p.floatDefault);
            std::memcpy(&word, &value, sizeof(word));
            break;
        }
        case ParamType::Int: {
            int32_t value = int32_t(word);
            xml->GetInt(p.attr, &value, p.intDefault);
            word = uint32_t(value);
            break;
        }
        }
    }
}

template <class T, size_t N>
Goal* CreatePenguinGoal(ape::xml::XmlElement* xml, const GoalDesc* desc,
                        const ConfigParam (&params)[N])
{
    MinigameConfig config;
    ReadConfig(xml, config, params, N);
    T* goal = new T(desc);
    goal->config = config;
    return goal;
}

} // namespace

// ===========================================================================
// MinigameGoal

// @func 0x003286D8 MinigameGoal::~MinigameGoal
// @func 0x003289BC MinigameGoal::~MinigameGoal (deleting)
MinigameGoal::~MinigameGoal()
{
    if (minigame && GameActiveMinigame(game) == minigame)
        GameEndActiveMinigame(game);
}

// @func 0x00328A04 MinigameGoal::Update
uint8_t MinigameGoal::Update(int player, const GameEvent& e)
{
    if (result & (kResult_Won | kResult_Lost)) {
        // Act on the result one update after the minigame reported it.
        const bool won = (result & kResult_Won) != 0;
        result &= ~(kResult_Won | kResult_Lost);
        if (won && minigame && GameActiveMinigame(game) == minigame)
            GameEndActiveMinigame(game);
        SetStatus(won ? kGoal_Complete : kGoal_Failed, false);
    } else if (status == kGoal_Active) {
        gameplay::Minigame* active = GameActiveMinigame(game);
        if (!active) {
            SetStatus(kGoal_Complete, false);
        } else if (e.type == kEvent_MinigameWon) {
            if (reinterpret_cast<gameplay::Minigame*>(e.arg0) == active)
                result |= kResult_Won;
        } else if (e.type == kEvent_MinigameLost) {
            if (reinterpret_cast<gameplay::Minigame*>(e.arg0) == active)
                result |= kResult_Lost;
        }
    }
    return Goal::Update(player, e);
}

// @func 0x00328B90 MinigameGoal::CollectMarkers
void MinigameGoal::CollectMarkers(GoalMarkerList* list)
{
    if (status != kGoal_Active)
        return;
    if (gameplay::Minigame* active = GameActiveMinigame(game))
        MinigameCollectMarkers(active, list);
}

// @func 0x00328BF0 MinigameGoal::SetStatus
void MinigameGoal::SetStatus(uint8_t newStatus, bool force)
{
    if (force || newStatus != status) {
        if (newStatus == kGoal_Active) {
            if (!GameActiveMinigame(game)) {
                InstallMinigame();
                minigame = GameActiveMinigame(game);
                if (!force)
                    MinigameStart(minigame);
            }
        } else if (newStatus != kGoal_Complete && newStatus != kGoal_Failed) {
            if (minigame && GameActiveMinigame(game) == minigame)
                GameEndActiveMinigame(game);
        }
    }
    Goal::SetStatus(newStatus, force);
}

// ===========================================================================
// Bentley vs Penelope

// @func 0x0032A328 GoalBentleyVsPenelope::~GoalBentleyVsPenelope
// @func 0x0032A354 GoalBentleyVsPenelope::~GoalBentleyVsPenelope (deleting)
GoalBentleyVsPenelope::~GoalBentleyVsPenelope() = default;

// @func 0x0032A3B4 GoalBentleyVsPenelope::Create
Goal* GoalBentleyVsPenelope::Create(ape::xml::XmlElement* xml, const GoalDesc* desc)
{
    (void)xml;
    return new GoalBentleyVsPenelope(desc);
}

// @func 0x0032A440 GoalBentleyVsPenelope::InstallMinigame
void GoalBentleyVsPenelope::InstallMinigame()
{
    GameInstallMinigame(game, CreateMinigame(MinigameKind::BentleyVsPenelope, game, nullptr, this));
}

// ===========================================================================
// Penguin games

namespace {

// Attribute tables of the penguin goals (word index, type, attribute hash,
// integer or float default).
// The balance game passes the words' initial values as defaults from word 6
// on (word 8 starts uninitialised on the console; 0 here).
constexpr ConfigParam kBalanceParams[] = {
    {0, ParamType::Hash, ape::NameHash("LifetimeScript"), 0},  {2, ParamType::Hash, ape::NameHash("Camera"), 0},
    {3, ParamType::Hash, ape::NameHash("Platform"), 0},  {4, ParamType::Float, 0x000110AD, 0},
    {5, ParamType::Float, ape::NameHash("EaseIn"), 0}, {6, ParamType::Float, ape::NameHash("MeterSpeed"), 0, 1.0f},
    {7, ParamType::Float, ape::NameHash("MeterFriction"), 0, 0.1f}, {8, ParamType::Float, ape::NameHash("PlatformHeight"), 0},
    {9, ParamType::Float, ape::NameHash("PlatformRadius"), 0, 5.0f}, {10, ParamType::Float, 0x6AEF6477, 0, 1.0f},
    {11, ParamType::Float, 0xEA445994, 0, 45.0f}, {12, ParamType::Float, 0xB45F6FDB, 0, 4.0f},
    {13, ParamType::Float, 0xB45F6EED, 0, 5.0f}, {14, ParamType::Float, 0xD791BA44, 0, 1.0f},
    {15, ParamType::Float, ape::NameHash("PenguinSpawnRadius"), 0, 10.0f}, {16, ParamType::Float, ape::NameHash("PenguinSpawnTime"), 0, 1.0f},
    {17, ParamType::Float, ape::NameHash("PenguinSpawnHeight"), 0, 4.0f}, {18, ParamType::Float, ape::NameHash("PenguinSpawnSpeed"), 0, 4.0f},
    {19, ParamType::Float, 0xFA04CC11, 0, 4.0f}, {20, ParamType::Float, 0xFA04CB23, 0, 4.0f},
    {21, ParamType::Float, 0x74C4E83D, 0, 4.0f}, {1, ParamType::Float, ape::NameHash("Duration"), 0, 20.0f},
    {22, ParamType::Int, ape::NameHash("NumPenguins"), 0x19},
};

// Word 13 is never read from the XML (zero).
constexpr ConfigParam kDodgeParams[] = {
    {0, ParamType::Hash, ape::NameHash("PlayerSpawn"), 0},  {1, ParamType::Hash, ape::NameHash("PenguinSpawn1"), 0},
    {2, ParamType::Hash, ape::NameHash("PenguinSpawn2"), 0},  {3, ParamType::Hash, ape::NameHash("PenguinSpawn3"), 0},
    {4, ParamType::Hash, ape::NameHash("PenguinSpawn4"), 0},  {5, ParamType::Hash, 0x5BCAE834, 0},
    {6, ParamType::Hash, 0x5BCAE835, 0},  {7, ParamType::Hash, 0x5BCAE836, 0},
    {8, ParamType::Hash, 0x5BCAE837, 0},  {9, ParamType::Hash, ape::NameHash("Camera"), 0},
    {10, ParamType::Float, 0x000110AD, 0}, {11, ParamType::Float, ape::NameHash("EaseIn"), 0},
    {12, ParamType::Float, ape::NameHash("PenguinSpeed"), 0}, {14, ParamType::Int, ape::NameHash("NumPenguins"), 0},
    {15, ParamType::Int, 0x0C605253, 0},  {16, ParamType::Int, 0xF2813FD9, 0},
    {17, ParamType::Int, ape::NameHash("NumMisses"), 3},
};

constexpr ConfigParam kPunchParams[] = {
    {0, ParamType::Hash, ape::NameHash("PlayerSpawn"), 0},  {1, ParamType::Hash, 0xAE38532C, 0},
    {2, ParamType::Hash, ape::NameHash("EnemySpline"), 0},  {3, ParamType::Hash, ape::NameHash("Camera"), 0},
    {4, ParamType::Float, 0x000110AD, 0}, {5, ParamType::Float, ape::NameHash("EaseIn"), 0},
    {6, ParamType::Float, ape::NameHash("PenguinSpeed"), 0}, {7, ParamType::Float, ape::NameHash("SplineTime"), 0},
    {8, ParamType::Int, ape::NameHash("NumPenguins"), 0},   {9, ParamType::Int, 0xF2813FD9, 0},
    {11, ParamType::Int, ape::NameHash("NumMisses"), 3},  {10, ParamType::Int, ape::NameHash("NumHit"), 0},
};

constexpr ConfigParam kSlingshotParams[] = {
    {0, ParamType::Hash, ape::NameHash("LifetimeScript"), 0},  {1, ParamType::Hash, ape::NameHash("Camera"), 0},
    {2, ParamType::Float, 0x000110AD, 0}, {3, ParamType::Float, ape::NameHash("EaseIn"), 0},
    {4, ParamType::Hash, ape::NameHash("PlayerSpawn"), 0},  {5, ParamType::Hash, ape::NameHash("PenguinSpawn"), 0},
    {6, ParamType::Hash, ape::NameHash("Spline1"), 0},  {7, ParamType::Hash, ape::NameHash("Spline2"), 0},
    {8, ParamType::Hash, ape::NameHash("Spline3"), 0},  {9, ParamType::Hash, ape::NameHash("Slingshot"), 0},
    {10, ParamType::Hash, ape::NameHash("SlingshotBone"), 0}, {11, ParamType::Hash, ape::NameHash("SlingshotSpawn"), 0},
    {12, ParamType::Hash, ape::NameHash("Target"), 0}, {13, ParamType::Float, ape::NameHash("PenguinSpeed"), 0},
    {14, ParamType::Int, ape::NameHash("NumHits"), 0},  {15, ParamType::Int, 0xBE36FB14, 0},
    {16, ParamType::Int, ape::NameHash("NumMisses"), 3},  {17, ParamType::Float, 0x4359F70E, 0},
};

// NOTE: word 4 (0x9E635873) is read twice on the console; kept.
constexpr ConfigParam kSumoParams[] = {
    {0, ParamType::Hash, ape::NameHash("PlayerSpawn"), 0},  {1, ParamType::Hash, ape::NameHash("OpponentSpawn"), 0},
    {4, ParamType::Hash, ape::NameHash("Platform"), 0},  {2, ParamType::Hash, ape::NameHash("LifetimeScript"), 0},
    {3, ParamType::Float, ape::NameHash("PlatformRadius"), 0}, {4, ParamType::Hash, ape::NameHash("Platform"), 0},
    {5, ParamType::Hash, ape::NameHash("Camera"), 0},  {6, ParamType::Float, 0x000110AD, 0},
    {7, ParamType::Float, ape::NameHash("EaseIn"), 0}, {8, ParamType::Float, ape::NameHash("OpponentMass"), 0},
    {9, ParamType::Float, ape::NameHash("OpponentStrength"), 0}, {10, ParamType::Float, ape::NameHash("OpponentSpeed"), 0},
    {11, ParamType::Float, 0xDA3FA842, 0}, {12, ParamType::Float, 0xDA3FA930, 0},
    {15, ParamType::Float, 0x42E92547, 0}, {16, ParamType::Float, 0x0C93BE83, 0},
    {13, ParamType::Float, 0xB6E3CD4B, 0}, {14, ParamType::Float, 0x592BFAF6, 0},
};

constexpr ConfigParam kWhackParams[] = {
    {0, ParamType::Hash, ape::NameHash("PlayerSpawn"), 0},  {1, ParamType::Hash, ape::NameHash("TriangleSpawn"), 0},
    {2, ParamType::Hash, ape::NameHash("SquareSpawn"), 0},  {3, ParamType::Hash, ape::NameHash("XSpawn"), 0},
    {4, ParamType::Hash, ape::NameHash("CircleSpawn"), 0},  {6, ParamType::Hash, ape::NameHash("Camera"), 0},
    {7, ParamType::Float, 0x000110AD, 0}, {8, ParamType::Float, ape::NameHash("EaseIn"), 0},
    {9, ParamType::Float, ape::NameHash("EnterSpeed"), 0}, {10, ParamType::Float, ape::NameHash("holdSpeed"), 0},
    {11, ParamType::Float, ape::NameHash("LeaveSpeed"), 0}, {12, ParamType::Float, ape::NameHash("Duration"), 0},
    {13, ParamType::Int, ape::NameHash("totalSpawned"), 0},  {14, ParamType::Int, ape::NameHash("NumRequired"), 0},
    {15, ParamType::Int, ape::NameHash("NumMisses"), 3},  {5, ParamType::Hash, ape::NameHash("SpawnPattern"), 0},
};

} // namespace

// @func 0x0032A4D0 GoalPenguinBalanceGame::~GoalPenguinBalanceGame
// @func 0x0032A4FC GoalPenguinBalanceGame::~GoalPenguinBalanceGame (deleting)
GoalPenguinBalanceGame::~GoalPenguinBalanceGame() = default;
// @func 0x0032A560 GoalPenguinBalanceGame::Create
Goal* GoalPenguinBalanceGame::Create(ape::xml::XmlElement* xml, const GoalDesc* desc)
{
    return CreatePenguinGoal<GoalPenguinBalanceGame>(xml, desc, kBalanceParams);
}
// @func 0x0032A9C4 GoalPenguinBalanceGame::InstallMinigame
void GoalPenguinBalanceGame::InstallMinigame()
{
    GameInstallMinigame(game, BuildMinigame());
}
// @func 0x0032AA60 GoalPenguinBalanceGame::BuildMinigame
gameplay::Minigame* GoalPenguinBalanceGame::BuildMinigame()
{
    return CreateMinigame(MinigameKind::PenguinBalance, game, &config, this);
}

// @func 0x003352C0 GoalPenguinDodgeGame::~GoalPenguinDodgeGame
// @func 0x003352EC GoalPenguinDodgeGame::~GoalPenguinDodgeGame (deleting)
GoalPenguinDodgeGame::~GoalPenguinDodgeGame() = default;
// @func 0x00335350 GoalPenguinDodgeGame::Create
Goal* GoalPenguinDodgeGame::Create(ape::xml::XmlElement* xml, const GoalDesc* desc)
{
    return CreatePenguinGoal<GoalPenguinDodgeGame>(xml, desc, kDodgeParams);
}
// @func 0x003356A8 GoalPenguinDodgeGame::InstallMinigame
void GoalPenguinDodgeGame::InstallMinigame()
{
    GameInstallMinigame(game, BuildMinigame());
}
// @func 0x00335744 GoalPenguinDodgeGame::BuildMinigame
gameplay::Minigame* GoalPenguinDodgeGame::BuildMinigame()
{
    return CreateMinigame(MinigameKind::PenguinDodge, game, &config, this);
}

// @func 0x003357C8 GoalPenguinPunchGame::~GoalPenguinPunchGame
// @func 0x003357F4 GoalPenguinPunchGame::~GoalPenguinPunchGame (deleting)
GoalPenguinPunchGame::~GoalPenguinPunchGame() = default;
// @func 0x00335858 GoalPenguinPunchGame::Create
Goal* GoalPenguinPunchGame::Create(ape::xml::XmlElement* xml, const GoalDesc* desc)
{
    return CreatePenguinGoal<GoalPenguinPunchGame>(xml, desc, kPunchParams);
}
// @func 0x00335B14 GoalPenguinPunchGame::InstallMinigame
void GoalPenguinPunchGame::InstallMinigame()
{
    GameInstallMinigame(game, BuildMinigame());
}
// @func 0x00335BB0 GoalPenguinPunchGame::BuildMinigame
gameplay::Minigame* GoalPenguinPunchGame::BuildMinigame()
{
    return CreateMinigame(MinigameKind::PenguinPunch, game, &config, this);
}

// @func 0x00335C34 GoalPenguinSlingshotGame::~GoalPenguinSlingshotGame
// @func 0x00335C60 GoalPenguinSlingshotGame::~GoalPenguinSlingshotGame (deleting)
GoalPenguinSlingshotGame::~GoalPenguinSlingshotGame() = default;
// @func 0x00335CC8 GoalPenguinSlingshotGame::Create
Goal* GoalPenguinSlingshotGame::Create(ape::xml::XmlElement* xml, const GoalDesc* desc)
{
    return CreatePenguinGoal<GoalPenguinSlingshotGame>(xml, desc, kSlingshotParams);
}
// @func 0x00336060 GoalPenguinSlingshotGame::InstallMinigame
void GoalPenguinSlingshotGame::InstallMinigame()
{
    GameInstallMinigame(game, BuildMinigame());
}
// @func 0x003360FC GoalPenguinSlingshotGame::BuildMinigame
gameplay::Minigame* GoalPenguinSlingshotGame::BuildMinigame()
{
    return CreateMinigame(MinigameKind::PenguinSlingshot, game, &config, this);
}

// @func 0x00336180 GoalPenguinSumoGame::~GoalPenguinSumoGame
// @func 0x003361AC GoalPenguinSumoGame::~GoalPenguinSumoGame (deleting)
GoalPenguinSumoGame::~GoalPenguinSumoGame() = default;
// @func 0x00336210 GoalPenguinSumoGame::Create
Goal* GoalPenguinSumoGame::Create(ape::xml::XmlElement* xml, const GoalDesc* desc)
{
    return CreatePenguinGoal<GoalPenguinSumoGame>(xml, desc, kSumoParams);
}
// @func 0x003365C4 GoalPenguinSumoGame::InstallMinigame
void GoalPenguinSumoGame::InstallMinigame()
{
    GameInstallMinigame(game, BuildMinigame());
}
// @func 0x00336660 GoalPenguinSumoGame::BuildMinigame
gameplay::Minigame* GoalPenguinSumoGame::BuildMinigame()
{
    return CreateMinigame(MinigameKind::PenguinSumo, game, &config, this);
}

// @func 0x00338D58 GoalPenguinWhackGame::~GoalPenguinWhackGame
// @func 0x00338D84 GoalPenguinWhackGame::~GoalPenguinWhackGame (deleting)
GoalPenguinWhackGame::~GoalPenguinWhackGame() = default;
// @func 0x00338DE8 GoalPenguinWhackGame::Create
Goal* GoalPenguinWhackGame::Create(ape::xml::XmlElement* xml, const GoalDesc* desc)
{
    return CreatePenguinGoal<GoalPenguinWhackGame>(xml, desc, kWhackParams);
}
// @func 0x00339128 GoalPenguinWhackGame::InstallMinigame
void GoalPenguinWhackGame::InstallMinigame()
{
    GameInstallMinigame(game, BuildMinigame());
}
// @func 0x003391C4 GoalPenguinWhackGame::BuildMinigame
gameplay::Minigame* GoalPenguinWhackGame::BuildMinigame()
{
    return CreateMinigame(MinigameKind::PenguinWhack, game, &config, this);
}

// ===========================================================================
// Fencing

// @func 0x0033070C GoalFencing::~GoalFencing
// @func 0x00330738 GoalFencing::~GoalFencing (deleting)
GoalFencing::~GoalFencing() = default;

// @func 0x00330798 GoalFencing::Create
Goal* GoalFencing::Create(ape::xml::XmlElement* xml, const GoalDesc* desc)
{
    int32_t a = 0;
    uint32_t b = 0;
    float c = 4.0f;
    xml->GetInt(ape::NameHash("Stage"), &a, 0);
    xml->GetHash(ape::NameHash("Spline"), &b, 0);
    xml->GetFloat(0x39FB22A9u, &c, 4.0f);
    GoalFencing* goal = new GoalFencing(desc);
    goal->field_A14 = a;
    goal->field_A18 = b;
    goal->field_A1C = c;
    return goal;
}

// @func 0x003308B0 GoalFencing::InstallMinigame
void GoalFencing::InstallMinigame()
{
    GameInstallMinigame(game, CreateMinigame(MinigameKind::Fencing, game, &field_A14, this));
}

// ===========================================================================
// Fishing, QTE, bartender

// @func 0x00330958 GoalFishingGame::GoalFishingGame
GoalFishingGame::GoalFishingGame(const GoalDesc* desc, const FishingConfig& parsed)
    : MinigameGoal(desc), config(parsed)
{
    minigame = nullptr;
    result = 0;
}

namespace {
constexpr uint32_t kFish_Camera = ape::NameHash("Camera");
constexpr uint32_t kFish_Fish = 0x75181ABAu;       // NOTE: element name unknown
constexpr uint32_t kFish_General = ape::NameHash("General");
constexpr uint32_t kFish_Track = ape::NameHash("Track");
constexpr uint32_t kFish_Input = ape::NameHash("Input");
constexpr uint32_t kFish_Move = 0x0020EE58u;       // NOTE: element name unknown
constexpr uint32_t kFish_Capture = 0x0001151Bu;    // NOTE: element name unknown

void ReadVec3(ape::xml::XmlElement* xml, uint32_t attribute, float out[3])
{
    const float current[3] = {out[0], out[1], out[2]};
    xml->GetVec3(attribute, out, current);
}

void ReadVec2(ape::xml::XmlElement* xml, uint32_t attribute, float out[2])
{
    const float current[2] = {out[0], out[1]};
    xml->GetVec2(attribute, out, current);
}
} // namespace

// @func 0x00330C88 GoalFishingGame::Create
Goal* GoalFishingGame::Create(ape::xml::XmlElement* xml, const GoalDesc* desc)
{
    FishingConfig config;
    for (ape::xml::XmlElement* child = xml->FirstChildElement(); child; child = child->NextSiblingElement()) {
        const uint32_t element = child->IsValid() ? child->GetNameHash() : 0;
        switch (element) {
        case kFish_Camera:
            ReadVec3(child, ape::NameHash("offset"), config.cameraOffset);
            ReadVec3(child, ape::NameHash("TargetedOffset"), config.camera_84427283);
            child->GetHash(ape::NameHash("STARTdef"), &config.cameraStartDef, 0);
            child->GetFloat(ape::NameHash("EaseInTime"), &config.easeInTime, 1.0f);
            child->GetFloat(ape::NameHash("EaseOutTime"), &config.easeOutTime, 0.25f);
            child->GetFloat(ape::NameHash("PanInterp"), &config.panInterp, 0.15f);
            child->GetFloat(0x000110ADu, &config.fov, 50.0f);
            child->GetFloat(ape::NameHash("FOVInterp"), &config.fovInterp, 0.4f);
            child->GetFloat(ape::NameHash("TargetedFOV"), &config.camera_0460BCBD, 25.0f);
            break;
        case kFish_Fish:
            child->GetHash(ape::NameHash("EntityDef"), &config.entityDef, 0);
            child->GetFloat(ape::NameHash("Speedthreshold"), &config.speedThreshold, 10.0f);
            child->GetHash(ape::NameHash("DetectPart"), &config.detectPart, 0);
            child->GetFloat(ape::NameHash("VisualYOffset"), &config.visualYOffset, 0.0f);
            child->GetHash(0xBC0FA89Fu, &config.fish_BC0FA89F, 0);
            child->GetHash(0x708ACE28u, &config.fish_708ACE28, 0);
            break;
        case kFish_General:
            child->GetHash(0x9D597CD8u, &config.general_9D597CD8, 0);
            child->GetHash(ape::NameHash("LifetimeScript"), &config.lifetimeScript, 0);
            child->GetBool(ape::NameHash("AutoCollectFish"), &config.general_60FC5D53, false);
            child->GetInt(0xE2AB5482u, &config.general_E2AB5482, 0);
            break;
        case kFish_Track:
            child->GetFloat(ape::NameHash("MaxTrackTime"), &config.track_E965B9B4, 0.0f);
            for (ape::xml::XmlElement* band = child->FirstChildElement(); band; band = band->NextSiblingElement()) {
                const uint32_t name = band->IsValid() ? band->GetNameHash() : 0;
                int index = -1;
                if (name == ape::NameHash("low"))
                    index = 0;
                else if (name == ape::NameHash("med"))  // NOTE: "med"?
                    index = 1;
                else if (name == ape::NameHash("high"))
                    index = 2;
                if (index < 0)
                    continue;
                float& value = config.trackThresholds[index];
                band->GetFloat(ape::NameHash("thresholdpercent"), &value, value);
                value = value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
            }
            break;
        case kFish_Input:
            ReadVec2(child, ape::NameHash("inputRangeMin"), config.inputRangeMin);
            ReadVec2(child, ape::NameHash("InputRangeMax"), config.inputRangeMax);
            ReadVec2(child, 0x2443DEE4u, config.input_2443DEE4);
            child->GetFloat(0x4343FBECu, &config.input_4343FBEC, 2.0f);
            child->GetBool(0xD671941Cu, &config.input_D671941C, false);
            break;
        case kFish_Move:
            ReadVec3(child, 0x9B49D0E5u, config.move_9B49D0E5);
            ReadVec3(child, ape::NameHash("TrackDistOffset"), config.move_C629C924);
            if (child->GetFloat(ape::NameHash("TrackDist"), &config.trackDistSq, config.trackDistSq) == 0)
                config.trackDistSq *= config.trackDistSq;
            child->GetFloat(ape::NameHash("MOVEYOffset"), &config.moveYOffset, 0.0f);
            child->GetFloat(ape::NameHash("TrackSpeedScale"), &config.trackSpeedScale, 1.0f);
            child->GetFloat(ape::NameHash("TrackSpeedScaleInterp"), &config.move_810AA162, 0.1f);
            child->GetFloat(0xAE23BF2Fu, &config.move_AE23BF2F, 0.0f);
            child->GetFloat(ape::NameHash("MaxStunTime"), &config.maxStunTime, 0.0f);
            child->GetFloat(0xA4C44A18u, &config.move_A4C44A18, 0.0f);
            child->GetHash(ape::NameHash("IdleAnim"), &config.idleAnim, 0);
            child->GetHash(0x72BEA0EFu, &config.move_72BEA0EF, 0);
            break;
        case kFish_Capture:
            child->GetHash(0xB908B96Bu, &config.capture_B908B96B, 0);
            child->GetHash(0x521131D6u, &config.capture_521131D6, 0);
            if (const char* capture = child->GetString("captureStr")) {
                if (*capture) {
                    std::strncpy(config.captureStr, capture, 0x40);
                    config.captureStr[0x40] = '\0';
                }
            }
            break;
        default:
            break;
        }
    }
    return new GoalFishingGame(desc, config);
}

// @func 0x00330BF4 GoalFishingGame::~GoalFishingGame
// @func 0x00330C20 GoalFishingGame::~GoalFishingGame (deleting)
GoalFishingGame::~GoalFishingGame() = default;

// @func 0x00331590 GoalFishingGame::InstallMinigame
void GoalFishingGame::InstallMinigame()
{
    GameInstallMinigame(game, CreateMinigame(MinigameKind::Fishing, game, &config, this));
}

// @func 0x0033A308 GoalQteGame::~GoalQteGame
// @func 0x0033A4C4 GoalQteGame::~GoalQteGame (deleting)
GoalQteGame::~GoalQteGame() = default;

// @func 0x0033B91C GoalQteGame::InstallMinigame
void GoalQteGame::InstallMinigame()
{
    GameInstallMinigame(game, CreateMinigame(MinigameKind::Qte, game, &config, this));
}

// @func 0x00328D24 GoalBartenderGame::GoalBartenderGame
GoalBartenderGame::GoalBartenderGame(const GoalDesc* desc, const Config& parsed,
                                     const ape::ApeTArray<Entry>& slots)
    : MinigameGoal(desc), config(parsed), entries(16)
{
    minigame = nullptr;
    result &= ~(kResult_Won | kResult_Lost);
    for (uint32_t i = 0; i < slots.Count(); ++i)
        entries.PushBack(slots[i]);
}

// @func 0x003291DC GoalBartenderGame::~GoalBartenderGame
// @func 0x00329240 GoalBartenderGame::~GoalBartenderGame (deleting)
GoalBartenderGame::~GoalBartenderGame() = default;

namespace {
constexpr uint32_t kBar_General = ape::NameHash("General");
constexpr uint32_t kBar_Player = ape::NameHash("Player");
constexpr uint32_t kBar_Camera = ape::NameHash("Camera");
constexpr uint32_t kBar_Input = ape::NameHash("Input");
constexpr uint32_t kBar_Beer = ape::NameHash("Beer");
constexpr uint32_t kBar_Hud = ape::NameHash("hud");
constexpr uint32_t kBar_Slot = ape::NameHash("SLOT");
constexpr uint32_t kBar_StartDef = ape::NameHash("StartDef");
constexpr uint32_t kBar_MaxSlots = 16;
constexpr float kDegToRad = 0.017453292f;

// Difficulty block of a <threshold...> element, -1 if the name is not one.
int ThresholdIndex(uint32_t name)
{
    switch (name) {
    case ape::NameHash("thresholdTutorial"): return 0;
    case ape::NameHash("thresholdEasy"): return 1;
    case ape::NameHash("thresholdMed"): return 2;
    case ape::NameHash("thresholdHard"): return 3;
    case ape::NameHash("thresholdInsane"): return 4;
    default: return -1;
    }
}

// Customer block of an <Enemy...> element, -1 if the name is not one.
int CustomerIndex(uint32_t name)
{
    switch (name) {
    case ape::NameHash("EnemySmall"): return 0;
    case ape::NameHash("EnemyMed"): return 1;
    case ape::NameHash("EnemyLarge"): return 2;
    default: return -1;
    }
}

void ReadHash(ape::xml::XmlElement* xml, uint32_t attribute, uint32_t& value)
{
    xml->GetHash(attribute, &value, value);
}

void ReadFloat(ape::xml::XmlElement* xml, uint32_t attribute, float& value)
{
    xml->GetFloat(attribute, &value, value);
}

void ReadInt(ape::xml::XmlElement* xml, uint32_t attribute, int32_t& value)
{
    xml->GetInt(attribute, &value, value);
}

// Reads a vector attribute in place; true if the attribute was there.
bool ReadVec3InPlace(ape::xml::XmlElement* xml, uint32_t attribute, ape::Vec3& value)
{
    float v[3] = {value.x, value.y, value.z};
    const bool found = xml->GetVec3(attribute, v, v) == ape::xml::kQuery_Ok;
    value.x = v[0];
    value.y = v[1];
    value.z = v[2];
    return found;
}

void ReadAngles(ape::xml::XmlElement* xml, uint32_t attribute, ape::Vec3& value)
{
    if (ReadVec3InPlace(xml, attribute, value)) {
        value.x *= kDegToRad;
        value.y *= kDegToRad;
        value.z *= kDegToRad;
    }
}
} // namespace

// @func 0x003292C8 GoalBartenderGame::Create
Goal* GoalBartenderGame::Create(ape::xml::XmlElement* xml, const GoalDesc* desc)
{
    Config config;
    ape::ApeTArray<Entry> slots(16);

    for (ape::xml::XmlElement* child = xml->FirstChildElement(); child; child = child->NextSiblingElement()) {
        const uint32_t element = child->IsValid() ? child->GetNameHash() : 0;

        if (int index = ThresholdIndex(element); index >= 0) {
            Config::Threshold& t = config.thresholds[index];
            ReadFloat(child, 0x3FBAC754u, t.valueMin);
            ReadFloat(child, 0x3FBAC666u, t.valueMax);
            ReadInt(child, 0x5D241D8Fu, t.field_08);
            ReadInt(child, 0xEE981F14u, t.field_0C);
            continue;
        }
        if (int index = CustomerIndex(element); index >= 0) {
            Config::Customer& c = config.customers[index];
            ReadVec3InPlace(child, 0xC2ABB83Eu, c.position);
            ReadHash(child, kBar_StartDef, c.startDef);
            ReadHash(child, ape::NameHash("AttachBeerPart"), c.attachBeerPart);
            ReadHash(child, 0x474E5E89u, c.field_18);
            ReadFloat(child, 0x6E89F748u, c.field_1C);
            ReadHash(child, 0x41074EEFu, c.field_20);
            ReadHash(child, ape::NameHash("IdleAnim"), c.idleAnim);
            ReadHash(child, 0x2449B426u, c.field_28);
            ReadHash(child, ape::NameHash("OutroAnim"), c.outroAnim);
            ReadFloat(child, ape::NameHash("OutroAnimBlend"), c.outroAnimBlend);
            ReadHash(child, ape::NameHash("IntroAnim"), c.introAnim);
            ReadFloat(child, ape::NameHash("IntroAnimBlend"), c.introAnimBlend);
            ReadFloat(child, ape::NameHash("IntroTime"), c.introTime);
            ReadFloat(child, ape::NameHash("OutroTime"), c.outroTime);
            ReadFloat(child, 0x4756EF45u, c.field_44);
            ReadInt(child, 0x71782B46u, c.countMin);
            ReadInt(child, 0x71782A58u, c.countMax);
            ReadFloat(child, 0x1CA14B34u, c.delayMin);
            ReadFloat(child, 0x1CA14A46u, c.delayMax);
            continue;
        }

        switch (element) {
        case kBar_General: {
            const char* text = child->GetString("globalImpatienceStr");
            if (text && *text) {
                std::strncpy(config.globalImpatienceStr, text, sizeof(config.globalImpatienceStr) - 1);
                config.globalImpatienceStr[sizeof(config.globalImpatienceStr) - 1] = '\0';
            }
            ReadHash(child, ape::NameHash("LifetimeScript"), config.lifetimeScript);
            ReadFloat(child, 0xE879F570u, config.general_E879F570);
            ReadInt(child, 0x251D3437u, config.general_251D3437);
            ReadInt(child, 0x1051D289u, config.general_1051D289);
            ReadFloat(child, 0xCDBE582Du, config.general_CDBE582D);
            child->GetBool(ape::NameHash("StartDisabled"), &config.general_CD9D94BE, config.general_CD9D94BE);
            break;
        }
        case kBar_Player:
            ReadHash(child, kBar_StartDef, config.playerStartDef);
            ReadFloat(child, ape::NameHash("MoveSpeed"), config.player_E6DF8EF6);
            ReadHash(child, ape::NameHash("IdleAnim"), config.playerIdleAnim);
            ReadHash(child, 0xDF38C969u, config.player_DF38C969);
            ReadHash(child, 0x4271AD5Cu, config.player_4271AD5C);
            ReadFloat(child, 0xE3997805u, config.player_E3997805);
            ReadHash(child, ape::NameHash("ThrowAnim"), config.player_5B3F95D7);
            ReadFloat(child, 0x89CE80B0u, config.player_89CE80B0);
            ReadHash(child, ape::NameHash("AdditiveLayer"), config.player_5533B0E5);
            if (config.player_E6DF8EF6 < 0.0f)
                config.player_E6DF8EF6 = 0.0f;
            break;
        case kBar_Camera:
            ReadHash(child, kBar_StartDef, config.cameraStartDef);
            ReadFloat(child, 0x000110ADu, config.cameraFov);
            break;
        case kBar_Input:
            ReadFloat(child, 0x59317222u, config.input[0]);
            ReadFloat(child, 0xD8159D71u, config.input[1]);
            ReadFloat(child, 0x3AE281B8u, config.input[2]);
            ReadFloat(child, 0x6F8C1771u, config.input[3]);
            break;
        case kBar_Beer:
            ReadVec3InPlace(child, ape::NameHash("ThrowOffset"), config.beer_A1235AD9);
            ReadVec3InPlace(child, 0x4036DEFBu, config.beer_4036DEFB);
            ReadAngles(child, 0x8E871BCFu, config.beerAngleMin);
            ReadAngles(child, 0x8E871AE1u, config.beerAngleMax);
            ReadHash(child, kBar_StartDef, config.beerStartDef);
            ReadHash(child, ape::NameHash("AttachPart"), config.beer_A7E293B8);
            ReadFloat(child, ape::NameHash("Speed"), config.beer_04B70827);
            break;
        case kBar_Hud: {
            static const uint32_t kHudAttributes[10] = {
                0xD022E3C4u, 0xC0FBF301u, 0x5A3AC546u, 0x8A6C8565u, 0x42C471A7u,
                0xFCD882C9u, 0x3C21F2EEu, 0xBD2FAFC8u, 0x4B0999AEu, 0x2D4954B6u,
            };
            for (int i = 0; i < 10; ++i)
                ReadHash(child, kHudAttributes[i], config.hud[i]);
            for (int i = 0; i < 3; ++i) {
                char name[32];
                std::snprintf(name, sizeof(name), "thoughtBubbleBeerPart%i", i + 1);
                ReadHash(child, ape::HashNameNoCase(name), config.thoughtBubbleBeerPart[i]);
            }
            break;
        }
        case kBar_Slot: {
            if (slots.Count() >= kBar_MaxSlots)
                break;
            Entry entry{0, 0, 0};
            child->GetHash(0x1D8E76ACu, &entry.a, 0);
            child->GetHash(0xB68383F7u, &entry.b, entry.b);
            if (entry.a == 0 || entry.b == 0)
                break;
            child->GetHash(0xDC0E416Eu, &entry.c, 0);
            bool isDefault = false;
            child->GetBool(0x6CE66A2Du, &isDefault, false);
            if (isDefault)
                config.defaultSlot = slots.Count();
            slots.PushBack(entry);
            break;
        }
        default:
            break;
        }
    }
    return new GoalBartenderGame(desc, config, slots);
}

// @func 0x0032A27C GoalBartenderGame::InstallMinigame
void GoalBartenderGame::InstallMinigame()
{
    // CreateMinigame takes the <SLOT> list (`entries`) from the goal.
    GameInstallMinigame(game, CreateMinigame(MinigameKind::Bartender, game, &config, this));
}

} // namespace goals
} // namespace sly

namespace sly {
namespace goals {

// ===========================================================================
// Penguin montage

bool GoalPenguinMontageGame::s_roundLost = false;

// @func 0x00339248 GoalPenguinMontageGame::~GoalPenguinMontageGame
// @func 0x003392D0 GoalPenguinMontageGame::~GoalPenguinMontageGame (deleting)
GoalPenguinMontageGame::~GoalPenguinMontageGame() = default;

// @func 0x00339388 GoalPenguinMontageGame::ParseRound
void GoalPenguinMontageGame::ParseRound(ape::xml::XmlElement* first, Round& round, const GoalDesc* desc)
{
    for (ape::xml::XmlElement* child = first; child; child = child->NextSiblingElement()) {
        if (!child->IsValid())
            continue;
        Goal* goal = nullptr;
        switch (child->GetNameHash()) {
        case 0x618B173Du: goal = GoalPenguinWhackGame::Create(child, desc); break;
        case ape::NameHash("GoalPenguinPunchGame"): goal = GoalPenguinPunchGame::Create(child, desc); break;
        case ape::NameHash("GoalPenguinSumoGame"): goal = GoalPenguinSumoGame::Create(child, desc); break;
        case ape::NameHash("GoalPenguinSlingshotGame"): goal = GoalPenguinSlingshotGame::Create(child, desc); break;
        case ape::NameHash("GoalPenguinDodgeGame"): goal = GoalPenguinDodgeGame::Create(child, desc); break;
        case ape::NameHash("GoalPenguinBalanceGame"): goal = GoalPenguinBalanceGame::Create(child, desc); break;
        case 0x001F9B50u: {
            RoundEntry entry;
            child->GetHash(ape::NameHash("Name"), &entry.name, 0);
            child->GetFloat(ape::NameHash("Weight"), &entry.weight, 0.0f);
            round.entries.PushBack(entry);
            continue;
        }
        default:
            continue;
        }
        if (!goal)
            continue;
        SubGame* game = new SubGame();
        game->goal = goal;
        child->GetHash(ape::NameHash("StartScript"), &game->startScript, 0);
        child->GetHash(ape::NameHash("EndScript"), &game->endScript, 0);
        // NOTE: the console does not bound the count; six fit.
        if (round.gameCount < kMaxSubGames)
            round.games[round.gameCount++] = game;
        else
            delete game;
    }
}

// @func 0x003396A8 GoalPenguinMontageGame::Create
Goal* GoalPenguinMontageGame::Create(ape::xml::XmlElement* xml, const GoalDesc* desc)
{
    uint32_t lifetimeScript = 0;
    xml->GetHash(ape::NameHash("LifetimeScript"), &lifetimeScript, 0);
    GoalPenguinMontageGame* goal = new GoalPenguinMontageGame(desc);
    goal->minigame = nullptr;
    goal->result &= ~(kResult_Won | kResult_Lost);
    goal->field_A14 = lifetimeScript;
    for (ape::xml::XmlElement* child = xml->FirstChildElement(ape::NameHash("MontageSequence")); child;
         child = child->NextSiblingElement(ape::NameHash("MontageSequence"))) {
        // NOTE: the console does not bound the round count either.
        if (goal->roundCount >= kRoundCount)
            break;
        Round& round = goal->rounds[goal->roundCount];
        child->GetFloat(ape::NameHash("TimeScale"), &round.timeScale, 1.0f);
        child->GetInt(0x00012F66u, &round.field_38, 0);
        ParseRound(child->FirstChildElement(), round, desc);
        ++goal->roundCount;
    }
    return goal;
}

// @func 0x00339998 GoalPenguinMontageGame::SetStatus
void GoalPenguinMontageGame::SetStatus(uint8_t newStatus, bool force)
{
    if (newStatus == kGoal_Active)
        s_roundLost = false;
    if (newStatus == kGoal_Complete && !s_roundLost)
        GoalAwardTrophy(kTrophy_NoLoss);
    // Same minigame handling as MinigameGoal::SetStatus (inlined on the
    // console), then the base status change.
    if (force || newStatus != status) {
        if (newStatus == kGoal_Active) {
            if (!GameActiveMinigame(game)) {
                InstallMinigame();
                minigame = GameActiveMinigame(game);
                if (!force)
                    MinigameStart(minigame);
            }
        } else if (newStatus != kGoal_Complete && newStatus != kGoal_Failed) {
            if (minigame && GameActiveMinigame(game) == minigame)
                GameEndActiveMinigame(game);
        }
    }
    Goal::SetStatus(newStatus, force);
}

// @func 0x00339B14 GoalPenguinMontageGame::InstallMinigame
void GoalPenguinMontageGame::InstallMinigame()
{
    GameInstallMinigame(game, CreateMinigame(MinigameKind::PenguinMontage, game, &field_A14, this));
}

// @func 0x00339BB0 GoalQteGame::GoalQteGame
GoalQteGame::GoalQteGame(const GoalDesc* desc, Config& parsed) : MinigameGoal(desc)
{
    minigame = nullptr;
    result &= ~(kResult_Won | kResult_Lost);
    // The maps move over (the console copies the entries and the goal frees
    // the records); everything else is copied.
    config.animSets = std::move(parsed.animSets);
    config.comboStates = std::move(parsed.comboStates);
    for (uint32_t i = 0; i < parsed.events.Count(); ++i)
        config.events.PushBack(parsed.events[i]);
    std::copy(parsed.prompts, parsed.prompts + 3, config.prompts);
    std::copy(parsed.buttons, parsed.buttons + 4, config.buttons);
    config.bgMusic = parsed.bgMusic;
    config.field_A4 = parsed.field_A4;
    std::memcpy(config.guiParentFrame, parsed.guiParentFrame, sizeof(config.guiParentFrame));
    config.field_D0 = parsed.field_D0;
    config.field_E0 = parsed.field_E0;
    config.field_E4 = parsed.field_E4;
    config.field_E8 = parsed.field_E8;
    config.field_EC = parsed.field_EC;
    config.field_F0 = parsed.field_F0;
    config.lifetimeScript = parsed.lifetimeScript;
    config.seqScript = parsed.seqScript;
    config.field_FC = parsed.field_FC;
    config.field_100 = parsed.field_100;
    config.pressWindow = parsed.pressWindow;
    config.pressTolerance = parsed.pressTolerance;
    config.field_10C = parsed.field_10C;
    config.timeOffset = parsed.timeOffset;
    config.endDelayTime = parsed.endDelayTime;
    config.fadeOutTime = parsed.fadeOutTime;
    config.controllableDef = parsed.controllableDef;
}

namespace {

// QTE file elements and attributes.
constexpr uint32_t kQte_Event = ape::NameHash("EVENT");
constexpr uint32_t kQte_Combo = ape::NameHash("COMBO");
constexpr uint32_t kQte_Prompt = 0x002432F7u;         // NOTE: name unknown (HUD prompt levels)
constexpr uint32_t kQte_AnimSet = 0xEB697AB0u;        // NOTE: name unknown
constexpr uint32_t kQte_ButtonInfo = ape::NameHash("ButtonInfo");
constexpr uint32_t kQte_Controllable = ape::NameHash("Controllable");
constexpr uint32_t kQte_General = ape::NameHash("General");
constexpr uint32_t kQte_Offset = 0x1050BF9Au;         // NOTE: name unknown (time offset)
constexpr uint32_t kQte_Id = ape::NameHash("iD");
constexpr uint32_t kQte_ButtonId = ape::NameHash("ButtonID");
constexpr uint32_t kQte_SuccessAnim = ape::NameHash("SuccessAnim");
constexpr uint32_t kQte_FailAnim = ape::NameHash("FailAnim");
constexpr uint32_t kQte_Threshold = ape::NameHash("threshold");
constexpr uint32_t kQte_Name = ape::NameHash("Name");

int QteEventType(uint32_t name)
{
    switch (name) {
    case ape::NameHash("BUTTON"): return GoalQteGame::kEvent_Button;
    case ape::NameHash("SHAKE"): return GoalQteGame::kEvent_Shake;
    case ape::NameHash("Sequence"): return GoalQteGame::kEvent_Sequence;
    case ape::NameHash("Script"): return GoalQteGame::kEvent_Script;
    case ape::NameHash("ChangeState"): return GoalQteGame::kEvent_ChangeState;
    case ape::NameHash("ShowHud"): return GoalQteGame::kEvent_ShowHud;
    case ape::NameHash("EnableInput"): return GoalQteGame::kEvent_EnableInput;
    default: return -1;
    }
}

int QteButton(uint32_t name)
{
    switch (name) {
    case ape::NameHash("TRIANGLE"): return GoalQteGame::kButton_Triangle;
    case ape::NameHash("Cross"): return GoalQteGame::kButton_Cross;
    case ape::NameHash("Circle"): return GoalQteGame::kButton_Circle;
    case ape::NameHash("SQUARE"): return GoalQteGame::kButton_Square;
    default: return -1;
    }
}

int QtePromptLevel(uint32_t name)
{
    switch (name) {
    case ape::NameHash("low"): return 0;
    case ape::NameHash("Med"): return 1;
    case ape::NameHash("high"): return 2;
    default: return -1;
    }
}

float Clamp01(float value)
{
    return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
}

template <class T>
T* FindKey(std::vector<std::pair<int32_t, std::unique_ptr<T>>>& map, int32_t key)
{
    for (auto& entry : map) {
        if (entry.first == key)
            return entry.second.get();
    }
    return nullptr;
}

template <class T>
void SortByKey(std::vector<std::pair<int32_t, std::unique_ptr<T>>>& map)
{
    std::stable_sort(map.begin(), map.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
}

// Fills the per-type part of an event; false drops the event.
bool ReadQteEventData(ape::xml::XmlElement* child, GoalQteGame::Event& event, float offset)
{
    uint32_t* d = event.data;
    auto readHash = [child](uint32_t attribute, uint32_t& word) { child->GetHash(attribute, &word, word); };
    auto readFloat = [child](uint32_t attribute, uint32_t& word) {
        float value;
        std::memcpy(&value, &word, sizeof(value));
        child->GetFloat(attribute, &value, value);
        std::memcpy(&word, &value, sizeof(value));
    };
    auto floatOf = [](uint32_t word) {
        float value;
        std::memcpy(&value, &word, sizeof(value));
        return value;
    };
    switch (event.type) {
    case GoalQteGame::kEvent_Button: {
        uint32_t buttonName = 0;
        child->GetHash(kQte_ButtonId, &buttonName, 0);
        const int button = QteButton(buttonName);
        if (button < 0)
            return false;
        d[0] = uint32_t(button);
        readHash(kQte_SuccessAnim, d[1]);
        readHash(kQte_FailAnim, d[2]);
        return true;
    }
    case GoalQteGame::kEvent_Shake: {
        readFloat(ape::NameHash("EndTime"), d[9]);
        const float endTime = floatOf(d[9]) + offset;
        std::memcpy(&d[9], &endTime, sizeof(endTime));
        readHash(ape::NameHash("ShakeAnim"), d[0]);
        readHash(ape::NameHash("ShakeAnimIntro"), d[1]);
        readHash(ape::NameHash("ShakeCameraAnimIntro"), d[2]);
        readHash(ape::NameHash("ShakeCameraAnim"), d[3]);
        readHash(ape::NameHash("ShakeCameraAnimOutro"), d[4]);
        readHash(kQte_SuccessAnim, d[5]);
        readHash(kQte_FailAnim, d[6]);
        readFloat(0x65B86615u, d[10]);  // duration
        readFloat(ape::NameHash("ShakeTolerance"), d[11]);
        readFloat(ape::NameHash("ShakeThreshold"), d[12]);
        readFloat(ape::NameHash("AnimSpeedStart"), d[13]);
        readFloat(ape::NameHash("AnimSpeedEnd"), d[14]);
        return true;
    }
    case GoalQteGame::kEvent_Sequence: {
        readHash(0x3B526AF9u, d[1]);
        readHash(0xEC8D68E5u, d[2]);
        readFloat(0xB16C2A48u, d[3]);
        readFloat(kQte_Threshold, d[0]);
        const float threshold = Clamp01(floatOf(d[0]));
        std::memcpy(&d[0], &threshold, sizeof(threshold));
        // NOTE: the console tests the second hash as a float, so a hash
        // of 0x80000000 also counts as missing.
        return d[1] != 0 || floatOf(d[2]) != 0.0f;
    }
    case GoalQteGame::kEvent_Script:
    case GoalQteGame::kEvent_ChangeState:
        readHash(kQte_Name, d[0]);
        return floatOf(d[0]) != 0.0f;   // NOTE: tested as a float, like the console
    case GoalQteGame::kEvent_EnableInput: {
        bool enable = false;
        child->GetBool(ape::NameHash("Enable"), &enable, enable);
        d[0] = enable ? 1u : 0u;
        return true;
    }
    default:
        return true;
    }
}

} // namespace

// @func 0x0033A520 GoalQteGame::Create
Goal* GoalQteGame::Create(ape::xml::XmlElement* xml, const GoalDesc* desc)
{
    Config config;
    float offset = 0.0f;

    for (ape::xml::XmlElement* child = xml->FirstChildElement(); child; child = child->NextSiblingElement()) {
        const uint32_t element = child->IsValid() ? child->GetNameHash() : 0;
        switch (element) {
        case kQte_Event: {
            uint32_t typeName = 0;
            child->GetHash(kQte_Id, &typeName, 0);   // NOTE: the type name is read from "iD"
            const int type = QteEventType(typeName);
            if (type < 0)
                break;
            Event event;
            event.type = type;
            child->GetFloat(ape::NameHash("StartTime"), &event.startTime, 0.0f);
            event.startTime += offset;
            if (child->GetInt(0xB6F597CBu, &event.animSet, event.animSet) == ape::xml::kQuery_Ok &&
                event.animSet >= 0) {
                if (AnimSet* set = FindKey(config.animSets, event.animSet))
                    ++set->useCount;
            }
            child->GetInt(0xB4A2D71Cu, &event.skippedBySet, event.skippedBySet);
            if (ReadQteEventData(child, event, offset))
                config.events.PushBack(event);
            break;
        }
        case kQte_Combo: {
            int32_t count = -1;
            if (child->GetInt(ape::NameHash("NumSuccess"), &count, -1) != ape::xml::kQuery_Ok || count < 0)
                break;
            if (FindKey(config.comboStates, count) != nullptr)
                break;
            auto state = std::make_unique<uint32_t>(0);
            child->GetHash(ape::NameHash("ScriptState"), state.get(), *state);
            config.comboStates.emplace_back(count, std::move(state));
            break;
        }
        case kQte_Prompt: {
            uint32_t levelName = 0;
            child->GetHash(0x87E35A52u, &levelName, 0);
            const int level = QtePromptLevel(levelName);
            if (level < 0)
                break;
            Prompt prompt;
            child->GetHash(ape::NameHash("IdleAnim"), &prompt.idleAnim, 0);
            child->GetFloat(kQte_Threshold, &prompt.threshold, prompt.threshold);
            prompt.threshold = Clamp01(prompt.threshold);
            config.prompts[level] = prompt;
            break;
        }
        case kQte_AnimSet: {
            int32_t id = -1;
            if (child->GetInt(kQte_Id, &id, -1) != ape::xml::kQuery_Ok || id < 0)
                break;
            if (FindKey(config.animSets, id) != nullptr)
                break;
            auto set = std::make_unique<AnimSet>();
            child->GetHash(kQte_SuccessAnim, &set->successAnim, set->successAnim);
            child->GetHash(kQte_FailAnim, &set->failAnim, set->failAnim);
            config.animSets.emplace_back(id, std::move(set));
            break;
        }
        case kQte_ButtonInfo: {
            uint32_t buttonName = 0;
            child->GetHash(kQte_ButtonId, &buttonName, 0);
            const int button = QteButton(buttonName);
            if (button < 0)
                break;
            ButtonInfo info;
            child->GetHash(0x410D6DE1u, &info.instance, 0);
            child->GetHash(0x07A59A04u, &info.field_04, info.field_04);
            child->GetHash(0xDB054A33u, &info.field_08, info.field_08);
            child->GetHash(ape::NameHash("AnimLayer"), &info.animLayer, info.animLayer);
            config.buttons[button] = info;
            break;
        }
        case kQte_Controllable:
            child->GetHash(ape::NameHash("controllableDef"), &config.controllableDef, config.controllableDef);  // "def"
            break;
        case kQte_General: {
            ReadFloat(child, 0x000101BFu, config.field_A4);
            ReadVec3InPlace(child, 0xED3AF649u, config.field_D0);
            ReadHash(child, 0xCBE0D9A8u, config.field_E0);
            ReadHash(child, 0x03626781u, config.field_E4);
            ReadHash(child, 0xC0590936u, config.field_E8);
            ReadHash(child, 0xC97074AEu, config.field_EC);
            ReadHash(child, 0xDE167B50u, config.field_F0);
            ReadHash(child, ape::NameHash("LifetimeScript"), config.lifetimeScript);
            ReadHash(child, ape::NameHash("SEQScript"), config.seqScript);
            ReadFloat(child, 0x07D1DDF0u, config.field_FC);
            ReadFloat(child, 0x30F444C4u, config.field_100);
            ReadFloat(child, ape::NameHash("PreInputDuration"), config.pressWindow);
            ReadFloat(child, 0xEC216027u, config.pressTolerance);
            ReadFloat(child, 0xE4BDDB03u, config.field_10C);
            ReadFloat(child, 0x5E29E81Fu, config.timeOffset);
            ReadFloat(child, ape::NameHash("FadeOutTime"), config.fadeOutTime);
            ReadFloat(child, ape::NameHash("EndDelayTime"), config.endDelayTime);
            config.pressWindow = std::max(config.pressWindow, 0.0f);
            config.pressTolerance = std::fabs(config.pressTolerance);
            config.field_10C = std::max(config.field_10C, 0.0f);
            ReadHash(child, ape::NameHash("BGMusic"), config.bgMusic);
            const char* frame = child->GetString("guiParentFrame");
            if (frame && *frame) {
                std::strncpy(config.guiParentFrame, frame, 0x20);
                config.guiParentFrame[0x20] = '\0';
            }
            break;
        }
        case kQte_Offset: {
            // "SetOffset" replaces the running offset, "AddOffset" moves it.
            ReadFloat(child, ape::NameHash("SetOffset"), offset);
            float add = 0.0f;
            child->GetFloat(ape::NameHash("AddOffset"), &add, 0.0f);
            offset += add;
            break;
        }
        default:
            break;
        }
    }

    // Every event moves by the global offset; presses get their window,
    // shakes the window before their end.
    for (uint32_t i = 0; i < config.events.Count(); ++i) {
        Event& event = config.events[i];
        event.startTime += config.timeOffset;
        float* f = reinterpret_cast<float*>(event.data);   // NOTE: the timing words are floats
        if (event.type == kEvent_Button) {
            f[3] = event.startTime - config.pressWindow;
            f[4] = event.startTime - config.pressTolerance;
            f[5] = event.startTime + config.pressTolerance;
        } else if (event.type == kEvent_Shake) {
            f[8] = event.startTime + f[10];
            f[7] = f[8] - config.pressWindow;
        }
    }
    SortByKey(config.animSets);
    SortByKey(config.comboStates);
    return new GoalQteGame(desc, config);
}

} // namespace goals
} // namespace sly
