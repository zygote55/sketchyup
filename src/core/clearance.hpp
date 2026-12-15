#pragma once
#include "core/model.hpp"
#include <span>

namespace sketchy {
inline constexpr size_t clearanceBodyLimit = 32;
inline constexpr size_t clearancePairLimit = 128;
inline constexpr size_t clearanceTriangleWorkLimit = 1000000;
inline constexpr double clearanceContactTolerance = tolerance;
inline constexpr double clearanceVolumeFloor = tolerance * tolerance * tolerance;

enum class ClearanceClass { Separated, Contact, Interference, Containment, Indeterminate };

struct ClearanceFinding {
    Id first{}, second{};
    ClearanceClass classification = ClearanceClass::Indeterminate;
    std::optional<double> distance, intersectionVolume;
    bool firstContainsSecond{}, secondContainsFirst{};
    std::string reason;
    std::string firstIssue, secondIssue;
};

struct ClearanceLimits {
    size_t pairs = clearancePairLimit;
    size_t triangleWork = clearanceTriangleWorkLimit;
};

struct ClearanceReport {
    std::vector<ClearanceFinding> findings;
    size_t pairsExamined{};
    size_t triangleWorkUsed{};
};

enum class ClearanceValidation { Satisfied, Insufficient, Indeterminate };

// Requires a determinate separated pair and an inclusive minimum distance in metres.
ClearanceValidation validateClearance(const ClearanceFinding &finding, double minimumDistance);

// Explicit distinct live body IDs. Findings use ascending IDs and lexicographic
// pair order. Throws for invalid input. Unsupported geometry is a finding.
ClearanceReport measureClearances(const Document &doc, std::span<const Id> bodies,
                                  ClearanceLimits limits = {});
const char *clearanceClassName(ClearanceClass classification);
} // namespace sketchy
