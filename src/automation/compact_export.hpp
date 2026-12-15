#pragma once

#include <QJsonObject>

#include <functional>
#include <memory>
#include <stdexcept>

namespace sketchy {

class Document;

struct CompactExportError : std::runtime_error {
    CompactExportError(const char *code, const char *message, QString path, QJsonObject details);
    QString code;
    QString path;
    QJsonObject details;
};

// Constructed only by the launcher. Copies share the same directory identity and
// bound target, including when the original directory is moved or replaced.
class CompactExportDestination {
  public:
    CompactExportDestination(QString format, QString path, const QString &savePath = {},
                             const QString &outcomesDirectory = {});
    const QString &format() const;

  private:
    struct State;
    std::shared_ptr<const State> state_;
    friend QJsonObject compactExport(const Document &, const CompactExportDestination &,
                                    const QJsonObject &, const std::function<bool()> &);
};

QJsonObject compactExportSchema(const CompactExportDestination &destination);
QJsonObject compactExportDescription(const CompactExportDestination &destination);

// Runs on the owner thread against the committed, live model. The caller owns
// authorization to use the destination and admission to the single-job slot.
QJsonObject compactExport(const Document &document, const CompactExportDestination &destination,
                          const QJsonObject &request,
                          const std::function<bool()> &canceled = {});

} // namespace sketchy
