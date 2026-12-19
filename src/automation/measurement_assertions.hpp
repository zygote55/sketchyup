#pragma once
#include "automation/inspection.hpp"
#include <QJsonArray>
namespace sketchy {
inline constexpr size_t maxMeasurementAssertions = 32;
inline constexpr size_t maxAssertionTargets = 16;
inline constexpr size_t maxAssertionRecords = 256;
inline constexpr size_t maxAssertionVertices = 20000;
inline constexpr size_t maxAssertionEdges = 40000;
inline constexpr size_t maxAssertionFaces = 2000;
inline constexpr size_t maxAssertionCorners = 64000;
inline constexpr auto clearanceAssertionCommand = "assert.clearance";
QJsonObject measurementAssertionCapabilities();
// Expose the original assertion and typed values to hosts that report structured step failures.
class MeasurementAssertionError : public InspectionError {
  public:
    MeasurementAssertionError(std::string code, const QString &message, qsizetype index,
                              QString field, QJsonObject measurements = {})
        : InspectionError(std::move(code), message.toStdString()), index_(index),
          field_(std::move(field)), measurements_(std::move(measurements)) {}
    qsizetype index() const { return index_; }
    const QString &field() const { return field_; }
    const QJsonObject &measurements() const { return measurements_; }

  private:
    qsizetype index_;
    QString field_;
    QJsonObject measurements_;
};
// Read-only postconditions over the final private batch candidate. Throws before
// publication on mismatches, unavailable measurements or bounded-work rejection.
QJsonArray evaluateMeasurementAssertions(const Document &candidate, const QJsonArray &assertions);
} // namespace sketchy
