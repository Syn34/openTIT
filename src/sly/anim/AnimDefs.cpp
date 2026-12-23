// openTIT - The <Animation> block of the entity files: anim trees, blend
// maps, bone weight lists ("ChannelMap") and anim maps (0x00288728,
// 0x00347F20-0x003489F4).
#include "sly/anim/AnimController.h"
#include "sly/anim/AnimLayer.h"

#include "ape/xml/ApeXml.h"
#include "sly/entity/EntityHooks.h"
#include "sly/components/Components.h"
#include "ape/core/ApeString.h"

#include <cstring>

namespace sly {
namespace anim {

using ape::xml::XmlElement;

namespace {

constexpr uint32_t kAttr_Name = ape::NameHash("name");
constexpr uint32_t kAttr_Alpha = ape::NameHash("Alpha");
constexpr uint32_t kAttr_ChannelMap = ape::NameHash("ChannelMap");
constexpr uint32_t kAttr_HoldLastFrame = 0xEDD6EBDFu; // NOTE: name unknown
constexpr uint32_t kAttr_From = ape::NameHash("from");
constexpr uint32_t kAttr_To = ape::NameHash("to");
constexpr uint32_t kAttr_Blend = ape::NameHash("blend");
constexpr uint32_t kAttr_BlendType = ape::NameHash("BlendType");
constexpr uint32_t kAttr_Bone = ape::NameHash("bone");
constexpr uint32_t kAttr_RotAlpha = ape::NameHash("RotAlpha");
constexpr uint32_t kAttr_TransAlpha = ape::NameHash("TransAlpha");
constexpr uint32_t kAttr_Children = 0xF5897C08u;      // NOTE: name unknown

constexpr uint32_t kElem_Tree = ape::NameHash("tree");
constexpr uint32_t kElem_Map = ape::NameHash("map");
constexpr uint32_t kElem_BlendMap = ape::NameHash("BlendMap");
constexpr uint32_t kElem_ChannelMap = ape::NameHash("ChannelMap");
constexpr uint32_t kElem_Transition = ape::NameHash("transition");
constexpr uint32_t kElem_Channel = ape::NameHash("channel");

// Blend curve names, in AnimBlendTransition::Curve order (0x00ADBF44).
constexpr uint32_t kCurveNames[3] = {ape::NameHash("Smooth"), ape::NameHash("Linear"),
                                     ape::NameHash("Slow")};

uint32_t CountChildren(XmlElement* element)
{
    uint32_t count = 0;
    for (XmlElement* child = element->FirstChildElement(); child; child = child->NextSiblingElement())
        ++count;
    return count;
}

// The element name hash a compiled element carries (0 for others).
uint32_t ElementKind(XmlElement* element)
{
    return element->GetNameHash();
}

} // namespace

// @func 0x00347F20 ParseAnimTree
AnimTree* ParseAnimTree(XmlElement* root, XmlElement* element)
{
    (void)root;   // only named in compiled-out warnings
    if (!element->GetString("name"))
        return nullptr;
    uint32_t name = 0;
    element->GetHash(kAttr_Name, &name, 0);
    const uint32_t count = CountChildren(element);
    if (count == 0)
        return nullptr;
    auto* tree = new AnimTree;
    tree->count = count;
    tree->layers = new AnimTreeLayer[count];
    AnimTrees().Add(name, tree);
    AnimTreeLayer* layer = tree->layers;
    for (XmlElement* child = element->FirstChildElement(); child; child = child->NextSiblingElement(), ++layer) {
        AnimTreeLayer entry;
        entry.kind = ElementKind(child);
        child->GetHash(kAttr_Name, &entry.anim, 0);
        child->GetFloat(kAttr_Alpha, &entry.alpha, 0.0f);
        if (entry.kind == AnimTreeLayer::kKind_Blend) {
            child->GetHash(kAttr_ChannelMap, &entry.weightList, 0);
            child->GetBool(kAttr_HoldLastFrame, &entry.holdLastFrame, false);
        }
        *layer = entry;
    }
    return tree;
}

// @func 0x003482F8 ParseAnimBlendMap
AnimBlendMap* ParseAnimBlendMap(XmlElement* root, XmlElement* element)
{
    (void)root;
    if (!element->GetString("name"))
        return nullptr;
    uint32_t name = 0;
    element->GetHash(kAttr_Name, &name, 0);
    const uint32_t count = CountChildren(element);
    if (count == 0)
        return nullptr;
    auto* map = new AnimBlendMap;
    map->count = count;
    map->transitions = new AnimBlendTransition[count];
    AnimBlendMaps().Add(name, map);
    AnimBlendTransition* entry = map->transitions;
    for (XmlElement* child = element->FirstChildElement(kElem_Transition); child;
         child = child->NextSiblingElement(kElem_Transition), ++entry) {
        AnimBlendTransition transition;
        child->GetHash(kAttr_From, &transition.from, 0);
        child->GetHash(kAttr_To, &transition.to, 0);
        child->GetFloat(kAttr_Blend, &transition.blend, 0.0f);
        uint32_t curveName = 0;
        child->GetHash(kAttr_BlendType, &curveName, 0);
        for (uint32_t i = 0; i < 3; ++i) {
            if (kCurveNames[i] == curveName) {
                transition.curve = i;
                break;
            }
        }
        *entry = transition;
    }
    return map;
}

// @func 0x00348698 ParseBoneWeightList
BoneWeightList* ParseBoneWeightList(XmlElement* root, XmlElement* element)
{
    (void)root;
    if (!element->GetString("name"))
        return nullptr;
    uint32_t name = 0;
    element->GetHash(kAttr_Name, &name, 0);
    const uint32_t count = CountChildren(element);
    if (count == 0)
        return nullptr;
    auto* list = new BoneWeightList;
    list->count = count;
    list->entries = new BoneWeight[count];
    BoneWeightLists().Add(name, list);
    BoneWeight* entry = list->entries;
    for (XmlElement* child = element->FirstChildElement(kElem_Channel); child;
         child = child->NextSiblingElement(kElem_Channel), ++entry) {
        BoneWeight weight;
        child->GetHash(kAttr_Bone, &weight.bone, 0);
        child->GetFloat(kAttr_RotAlpha, &weight.weight, 0.0f);
        child->GetFloat(kAttr_TransAlpha, &weight.minWeight, 0.0f);
        child->GetBool(kAttr_Children, &weight.children, false);
        *entry = weight;
    }
    return list;
}

namespace {

constexpr uint32_t kElem_Set = ape::NameHash("set");
constexpr uint32_t kElem_Motion = ape::NameHash("motion");
constexpr uint32_t kElem_File = ape::NameHash("file");
constexpr uint32_t kAttr_Find = ape::NameHash("find");
constexpr uint32_t kAttr_Repeat = ape::NameHash("repeat");
constexpr uint32_t kAttr_Additive = ape::NameHash("additive");
constexpr uint32_t kAttr_Class = ape::NameHash("class");
constexpr uint32_t kAttr_Layer = ape::NameHash("layer");

// "find" and "repeat" values, in AnimMapMotion::Find / Repeat order
// (0x00AD4F14, 0x00AD4F1C).
constexpr uint32_t kFindNames[2] = {ape::NameHash("Sequential"), ape::NameHash("Random")};
constexpr uint32_t kRepeatNames[3] = {ape::NameHash("loop"), ape::NameHash("hold"),
                                      ape::NameHash("fail")};

template <size_t N>
int IndexOfName(const uint32_t (&names)[N], uint32_t value)
{
    for (size_t i = 0; i < N; ++i)
        if (names[i] == value)
            return static_cast<int>(i);
    return -1;
}

template <typename F>
uint32_t CountNamed(XmlElement* element, uint32_t kind, F&& each)
{
    uint32_t count = 0;
    for (XmlElement* child = element->FirstChildElement(kind); child;
         child = child->NextSiblingElement(kind), ++count)
        each(child, count);
    return count;
}

AnimMapMotion* ParseMotion(XmlElement* element)
{
    auto* motion = new AnimMapMotion;
    element->GetHash(kAttr_Name, &motion->name, 0);
    uint32_t value = 0;
    if (element->GetHash(kAttr_Find, &value, 0) == 0) {
        int index = IndexOfName(kFindNames, value);
        if (index >= 0)
            motion->find = static_cast<uint32_t>(index);
    }
    if (element->GetHash(kAttr_Repeat, &value, 0) == 0) {
        int index = IndexOfName(kRepeatNames, value);
        if (index >= 0)
            motion->repeat = static_cast<uint32_t>(index);
    }
    bool additive = false;
    element->GetBool(kAttr_Additive, &additive, false);
    motion->additive = additive ? 1 : 0;
    element->GetHash(kAttr_Class, &motion->motionClass, 0);
    element->GetHash(kAttr_Layer, &motion->layer, 0);
    element->GetHash(kAttr_ChannelMap, &motion->channelMap, 0);

    const uint32_t files = CountNamed(element, kElem_File, [](XmlElement*, uint32_t) {});
    motion->fileCount = files << 4;
    motion->files = new uint32_t[files]();
    motion->clips = new HkaAnimationBinding*[files]();
    CountNamed(element, kElem_File, [&](XmlElement* file, uint32_t i) {
        file->GetHash(kAttr_Name, &motion->files[i], 0);
    });
    return motion;
}

// @func 0x00287DE0 ResolveAnimMapClips
// Looks up every clip an anim map names and marks it additive when its
// motion is; missing clips are reported (compiled out) and stay null.
void ResolveAnimMapClips(AnimMap* map)
{
    for (uint32_t s = 0; s < map->setCount; ++s) {
        AnimMapSet* set = map->sets[s];
        for (uint32_t m = 0; m < set->motionCount; ++m) {
            AnimMapMotion* motion = set->motions[m];
            for (uint32_t f = 0; f < (motion->fileCount >> 4); ++f) {
                auto* clip = static_cast<HkaAnimationBinding*>(FindAnimClip(motion->files[f]));
                motion->clips[f] = clip;
                if (clip)
                    clip->blendHint = motion->additive ? HkaAnimationBinding::kBlend_Additive
                                                       : HkaAnimationBinding::kBlend_Normal;
            }
        }
    }
}

} // namespace

// @func 0x00287FAC ParseAnimMap
// <map name=> of <set name=> groups, each holding <motion>s with their clip
// <file>s; registered in AnimMaps() under the map's name. `scope` is unused.
static void ParseAnimMap(XmlElement* root, XmlElement* element, uint8_t scope)
{
    (void)root; (void)scope;
    const char* name = element->GetString(kAttr_Name);
    if (!name)
        return;
    auto* map = new AnimMap;
    std::strncpy(map->name, name, sizeof(map->name) - 1);
    components::AnimMaps().Add(ape::HashNameNoCase(name), map);

    map->setCount = CountNamed(element, kElem_Set, [](XmlElement*, uint32_t) {});
    map->setNames = new uint32_t[map->setCount]();
    map->sets = new AnimMapSet*[map->setCount]();
    CountNamed(element, kElem_Set, [&](XmlElement* setElement, uint32_t s) {
        auto* set = new AnimMapSet;
        map->sets[s] = set;
        setElement->GetHash(kAttr_Name, &set->name, 0);
        map->setNames[s] = set->name;
        set->motionCount = CountNamed(setElement, kElem_Motion, [](XmlElement*, uint32_t) {});
        if (set->motionCount == 0)
            return;
        set->motionNames = new uint32_t[set->motionCount]();
        set->motions = new AnimMapMotion*[set->motionCount]();
        CountNamed(setElement, kElem_Motion, [&](XmlElement* motionElement, uint32_t m) {
            set->motions[m] = ParseMotion(motionElement);
            set->motionNames[m] = set->motions[m]->name;
        });
    });
    ResolveAnimMapClips(map);
}

// @func 0x002888C4 ClearAnimMaps
// The console frees each map's single data block; the port frees the sets
// and motions the parser built one by one.
void ClearAnimMaps()
{
    ape::ApeTSortedMap<void*>& maps = components::AnimMaps();
    while (maps.Count() != 0) {
        auto* map = static_cast<AnimMap*>(maps.Data()[0].value);
        maps.Remove(maps.Data()[0].key);
        if (!map)
            continue;
        for (uint32_t s = 0; s < map->setCount; ++s) {
            AnimMapSet* set = map->sets[s];
            if (!set)
                continue;
            for (uint32_t m = 0; m < set->motionCount; ++m) {
                if (AnimMapMotion* motion = set->motions[m]) {
                    delete[] motion->files;
                    delete[] motion->clips;
                    delete motion;
                }
            }
            delete[] set->motionNames;
            delete[] set->motions;
            delete set;
        }
        delete[] map->setNames;
        delete[] map->sets;
        delete map;
    }
}

} // namespace anim

namespace entity {

// @func 0x00288728 LoadAnimationDefs
void LoadAnimationDefs(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, uint8_t scope)
{
    using namespace anim;
    for (XmlElement* e = elem->FirstChildElement(kElem_Tree); e; e = e->NextSiblingElement(kElem_Tree))
        ParseAnimTree(root, e);
    for (XmlElement* e = elem->FirstChildElement(kElem_Map); e; e = e->NextSiblingElement(kElem_Map))
        ParseAnimMap(root, e, scope);
    for (XmlElement* e = elem->FirstChildElement(kElem_BlendMap); e; e = e->NextSiblingElement(kElem_BlendMap))
        ParseAnimBlendMap(root, e);
    for (XmlElement* e = elem->FirstChildElement(kElem_ChannelMap); e; e = e->NextSiblingElement(kElem_ChannelMap))
        ParseBoneWeightList(root, e);
}

} // namespace entity
} // namespace sly
