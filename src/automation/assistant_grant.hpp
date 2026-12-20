#pragma once
#include <QJsonObject>
#include <exception>

namespace sketchy::assistant_detail {
// LIMIT_EXCEEDED can precede staging or follow a successful append with a
// large receipt. Release the one-override grant only on positive evidence.
template <class Dispatch>
bool appendMayHaveAdvanced(const QJsonObject &append, Dispatch dispatch) {
    try {
        const QJsonObject read{{"apiVersion", 1}, {"operation", "transaction.describe"},
                               {"documentId", append["documentId"]},
                               {"transactionId", append["transactionId"]}};
        const auto state = dispatch(read);
        return state.value("transactionId") != append["transactionId"] ||
               state.value("currentVersion") != append["expectedVersion"];
    } catch (const std::exception &) {
        return true;
    }
}
} // namespace sketchy::assistant_detail
