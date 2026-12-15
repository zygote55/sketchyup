#pragma once
#include "automation/compact_steps.hpp"

namespace sketchy {
// Stack-owned by the trusted adapter during a single synchronous apply. No
// field in a transport request can select a different command interpreter.
struct CompactPreparation {
    const CompactStepBatch &batch;
    const CompactTargetResolver &resolve;
    QJsonArray resolved;
    CompactScopeCheck checkScope{};
};
} // namespace sketchy
