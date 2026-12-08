// openTIT - Knowledge lists behind animation events (see AIAnimEventKnowledge.cpp).
#pragma once

#include <cstdint>

namespace ape::anim { class AnimSet; struct AnimClipDef; }
namespace ape::xml { class XmlElement; }

namespace sly {
namespace levels {
namespace ai {

// The anim clip manager callbacks the AI manager installs (0x000650B0,
// 0x00065290, 0x000653CC).
int32_t AnimEventKnowledgeUserData(ape::xml::XmlElement* element, ape::anim::AnimSet* set,
                                   ape::anim::AnimClipDef* clip);
void AnimEventKnowledgeAcquireSlot(uint32_t* outUserData, uint32_t setData, uint32_t user);
// The slot's copy of the list goes back to the knowledge library.
void AnimEventKnowledgeReleaseSlot(uint32_t userData);
// The holder's empty fourth callback (0x0006528C).
void AnimEventKnowledgeUnusedCallback();
// The pose callback an enemy installs on its character (user data: the
// EnemyAI) (0x00065404).
void EnemyPoseCallback(void* enemy);

} // namespace ai
} // namespace levels
} // namespace sly
