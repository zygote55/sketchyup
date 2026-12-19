#pragma once

#include <QJsonObject>

namespace sketchy {
class Document;

inline constexpr int proposalComparisonPageLimit = 100;

// Read-only review on the document owner thread. Bind pagination to the same
// live snapshot and proposal version in the calling session. Dimensions are
// measured in metres, including geometry hidden by the model's visibility.
QJsonObject compareProposal(const Document &live, const Document &proposed, int offset = 0,
                            int limit = 25);

// Verify metadata from the two separately authorized render calls against
// the resolved snapshots and proposal version. Metadata can omit image data.
QJsonObject verifyProposalViews(const Document &live, const Document &proposed,
                               const QString &draftHandle, int stageVersion,
                               const QJsonObject &before, const QJsonObject &after);
} // namespace sketchy
