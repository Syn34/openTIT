// openTIT - Knowledge cause/result callbacks (see Knowledge.h for the table
// layout). Addresses are given in KnowledgeCauses.cpp / KnowledgeResults.cpp.
#pragma once

#include "ape/core/ApeString.h"
#include "sly/knowledge/Knowledge.h"

#include "ape/math/ApeMath.h"

namespace sly {
namespace knowledge {

// Comparison operators of CIsVar / CIsTimer (HashNameNoCase of the names).
enum KOperator : uint32_t {
    kOp_Equal       = ape::NameHash("Equal"),
    kOp_Larger      = ape::NameHash("Larger"),
    kOp_LargerEqual = ape::NameHash("LargerEqual"),
    kOp_Less        = ape::NameHash("Less"),
    kOp_LessEqual   = ape::NameHash("LessEqual"),
    kOp_NotEqual    = ape::NameHash("NotEqual"),
};

// Causes
bool CAlwaysEvaluate(KRef* ref, KnowledgeData* list);
bool CNeverEvaluate(KRef* ref, KnowledgeData* list);
bool COnEnterStateEvaluate(KRef* ref, KnowledgeData* list);
bool COnExitStateEvaluate(KRef* ref, KnowledgeData* list);
bool CEveryXSecondEvaluate(KRef* ref, KnowledgeData* list);
void CIsVarLink(KRef* ref, KnowledgeData* list);
bool CIsVarEvaluate(KRef* ref, KnowledgeData* list);
void CIsTimerLink(KRef* ref, KnowledgeData* list);
bool CIsTimerEvaluate(KRef* ref, KnowledgeData* list);

// Results
bool RDoNothingExecute(KRef*, KnowledgeData*);
bool RNachiDebugExecute(KRef*, KnowledgeData*);
bool RBreakPointExecute(KRef*, KnowledgeData*);
void RChangeStateLink(KRef*, KnowledgeData*);
bool RChangeStateExecute(KRef*, KnowledgeData*);
void RSetVarDataIntLink(KRef*, KnowledgeData*);
bool RSetVarDataIntExecute(KRef*, KnowledgeData*);
void RSetVarDataFloatLink(KRef*, KnowledgeData*);
bool RSetVarDataFloatExecute(KRef*, KnowledgeData*);
void RSetVarDataBoolLink(KRef*, KnowledgeData*);
bool RSetVarDataBoolExecute(KRef*, KnowledgeData*);
void RSetVarDataHashLink(KRef*, KnowledgeData*);
bool RSetVarDataHashExecute(KRef*, KnowledgeData*);
void RIncrementVarDataLink(KRef*, KnowledgeData*);
bool RIncrementVarDataExecute(KRef*, KnowledgeData*);
bool RDisplayDebugTextExecute(KRef*, KnowledgeData*);
void RPlaySndSFXRelease(KRef*, KnowledgeData*);
void RPlaySndSFXLink(KRef*, KnowledgeData*);
void RPlaySndSFXClone(KRef*, KnowledgeData*);
bool RPlaySndSFXExecute(KRef*, KnowledgeData*);
bool RStopSndSFXExecute(KRef*, KnowledgeData*);
void RPlayDirScriptLink(KRef*, KnowledgeData*);
bool RPlayDirScriptExecute(KRef*, KnowledgeData*);
bool RTurnOnHighlightExecute(KRef*, KnowledgeData*);
void RResetTimerClone(KRef*, KnowledgeData*);
bool RResetTimerExecute(KRef*, KnowledgeData*);
bool RSendEventExecute(KRef*, KnowledgeData*);
bool RBroadcastEventExecute(KRef*, KnowledgeData*);
bool RChangeDirectorStateExecute(KRef*, KnowledgeData*);
void RStartMeleeAttackLink(KRef*, KnowledgeData*);
void RStartMeleeAttackClone(KRef*, KnowledgeData*);
bool RStartMeleeAttackExecute(KRef*, KnowledgeData*);
void REndMeleeAttackLink(KRef*, KnowledgeData*);
bool REndMeleeAttackExecute(KRef*, KnowledgeData*);
void RFireProjectileLink(KRef*, KnowledgeData*);
void RFireProjectileClone(KRef*, KnowledgeData*);
bool RFireProjectileExecute(KRef*, KnowledgeData*);
// RFireProjectile field getters (used by Execute).
namespace fire_projectile {
const char* ProjDefName(const KRef* ref);       // field 1
float XOffset(const KRef* ref);                 // field 2
float YOffset(const KRef* ref);                 // field 3
float ZOffset(const KRef* ref);                 // field 4
bool UseHighArc(const KRef* ref);               // field 5
bool UseBoneOrient(const KRef* ref);            // field 6
bool InvertBoneOrient(const KRef* ref);         // field 7
bool PredictTargetPos(const KRef* ref);         // field 8
float DirX(const KRef* ref);                    // field 12
float DirY(const KRef* ref);                    // field 13
float DirZ(const KRef* ref);                    // field 14
ape::Vec3 TargetOffset(const KRef* ref);        // fields 15-17
} // namespace fire_projectile
void RFireWeaponLink(KRef*, KnowledgeData*);
bool RFireWeaponExecute(KRef*, KnowledgeData*);
bool RSetAnimSpeedExecute(KRef*, KnowledgeData*);
bool RCreateSoundAlertExecute(KRef*, KnowledgeData*);
bool RPlayAnimDirectExecute(KRef*, KnowledgeData*);
bool RSetAttackInvincibilityExecute(KRef*, KnowledgeData*);
bool RSetMaxRotationRateExecute(KRef*, KnowledgeData*);
bool RSetAdditiveAlphaExecute(KRef*, KnowledgeData*);
bool RMotionExTuningExecute(KRef*, KnowledgeData*);
bool RSetGravityExecute(KRef*, KnowledgeData*);
bool RCameraShakeExecute(KRef*, KnowledgeData*);
bool RControllerRumbleExecute(KRef*, KnowledgeData*);
bool RPlayFootstepExecute(KRef*, KnowledgeData*);
bool RFootIKExecute(KRef*, KnowledgeData*);
bool REnableComponentExecute(KRef*, KnowledgeData*);
bool RSetProjectileParamExecute(KRef*, KnowledgeData*);
bool RStopDirScriptExecute(KRef*, KnowledgeData*);
bool RSetPositionExecute(KRef*, KnowledgeData*);

} // namespace knowledge
} // namespace sly
