// hkStepInfo: the stretch of time a step (or a part of one) covers.
#pragma once

namespace hk {

struct StepInfo {
    float startTime = 0.0f;
    float endTime = 0.0f;
    float deltaTime = 0.0f;
    float invDeltaTime = 0.0f;
};

} // namespace hk
