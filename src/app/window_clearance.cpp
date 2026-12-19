#include "app/window.hpp"
#include "app/unit_display.hpp"
#include "automation/inspection.hpp"
#include "core/clearance.hpp"
#include <QAction>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace sketchy {
namespace {
bool canCheckClearance(const SelectionSet &selection) {
    return selection.size() >= 2 && selection.size() <= clearanceBodyLimit &&
           std::all_of(selection.begin(), selection.end(),
                       [](auto entity) { return entity.kind == SelectionKind::Body; });
}

QString clearanceReason(const QString &code) {
    if (code == "unsupported_operand")
        return "Unsupported geometry";
    if (code == "pair_budget")
        return "Pair limit reached";
    if (code == "triangle_budget")
        return "Geometry work limit reached";
    if (code == "ambiguous_volume")
        return "Intersection volume could not be determined";
    auto text = code;
    text.replace('_', ' ');
    return text;
}
} // namespace

class ClearanceDialog : public QDialog {
  public:
    explicit ClearanceDialog(const Document &doc, Viewport &view, QWidget *parent)
        : QDialog(parent), doc_(doc), view_(view), stamp_(doc.saveStamp()),
          selection_(view.selectionState().entities()), context_(view.selectionState().context()) {
        setObjectName("clearanceDialog");
        setWindowTitle("Check clearance");
        setAttribute(Qt::WA_DeleteOnClose);
        resize(640, 350);

        auto *layout = new QVBoxLayout(this);
        summary_ = new QLabel(this);
        summary_->setObjectName("clearanceSummary");
        summary_->setTextFormat(Qt::PlainText);
        summary_->setWordWrap(true);
        layout->addWidget(summary_);

        findings_ = new QTreeWidget(this);
        findings_->setObjectName("clearanceFindings");
        findings_->setAccessibleName("Clearance findings");
        findings_->setHeaderLabels({"Classification", "A · First object", "B · Second object",
                                    "Distance", "Intersection volume"});
        findings_->setRootIsDecorated(false);
        findings_->setUniformRowHeights(true);
        for (int column = 1; column <= 2; ++column)
            findings_->header()->setSectionResizeMode(column, QHeaderView::Stretch);
        for (int column : {0, 3, 4})
            findings_->header()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
        layout->addWidget(findings_);

        detail_ = new QLabel(this);
        detail_->setObjectName("clearanceDetail");
        detail_->setTextFormat(Qt::PlainText);
        detail_->setWordWrap(true);
        layout->addWidget(detail_);

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
        previous_ = buttons->addButton("&Previous page", QDialogButtonBox::ActionRole);
        previous_->setObjectName("clearancePrevious");
        next_ = buttons->addButton("&Next page", QDialogButtonBox::ActionRole);
        next_->setObjectName("clearanceNext");
        buttons->button(QDialogButtonBox::Close)->setDefault(true);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(this, &QDialog::finished, &view_, [&view] { view.setClearancePair(); });
        connect(previous_, &QPushButton::clicked, this, [this] { showPage(page_ - 1); });
        connect(next_, &QPushButton::clicked, this, [this] { showPage(page_ + 1); });
        connect(findings_, &QTreeWidget::currentItemChanged, this,
                [this](QTreeWidgetItem *item) { showFinding(item); });

        QJsonArray bodies;
        for (auto entity : selection_)
            bodies.append(QString::number(entity.body));
        request_ = {{"apiVersion", 1},
                    {"query", clearanceInspectionQuery},
                    {"documentId", QString::fromStdString(doc_.identity())},
                    {"expectedRevision", QString::number(doc_.revision())},
                    {"bodies", bodies},
                    {"limit", 12}};
        showPage(0);
        findings_->setFocus();
    }

    bool checkCurrent(bool modelWorkspace = true) {
        if (valid_ && (!modelWorkspace || !view_.isEnabled() || view_.inspectionBusy() ||
                       view_.hasAssistantPreview() || !doc_.isCurrentSnapshot(stamp_) ||
                       view_.selectionState().entities() != selection_ ||
                       view_.selectionState().context() != context_))
            clearResults("The model, selection or view changed. Run Check clearance again.");
        return valid_;
    }

  private:
    struct Page {
        QString cursor;
        int offset{};
    };

    const Document &doc_;
    Viewport &view_;
    const Document::SaveStamp stamp_;
    const SelectionSet selection_;
    const Id context_;
    QJsonObject request_;
    QJsonArray items_;
    std::vector<Page> pages_{{}};
    int page_{};
    QLabel *summary_{}, *detail_{};
    QTreeWidget *findings_{};
    QPushButton *previous_{}, *next_{};
    bool valid_ = true;

    void clearResults(const QString &message) {
        valid_ = false;
        const QSignalBlocker blocked(findings_);
        findings_->clear();
        items_ = {};
        detail_->clear();
        summary_->setText(message);
        previous_->setEnabled(false);
        next_->setEnabled(false);
        view_.setClearancePair();
    }

    void showPage(int index) {
        if (!checkCurrent() || index < 0 || index >= int(pages_.size()))
            return;
        auto request = request_;
        const auto [cursor, offset] = pages_[index];
        if (!cursor.isEmpty())
            request["cursor"] = cursor;
        QJsonObject result;
        try {
            // The native editor owns this live snapshot on the GUI thread.
            result = inspectDocument(doc_, request)["data"].toObject();
        } catch (const InspectionError &error) {
            clearResults(QString::fromUtf8(error.what()));
            return;
        }

        page_ = index;
        items_ = result["items"].toArray();
        pages_.resize(index + 1);
        const auto next = result["nextCursor"].toString();
        if (!next.isEmpty())
            pages_.push_back({next, offset + int(items_.size())});
        previous_->setEnabled(index > 0);
        next_->setEnabled(!next.isEmpty());

        const auto total = result["total"].toInt();
        summary_->setText(QString("Pairs %1–%2 of %3 · %4 examined · Contact tolerance %5")
                              .arg(offset + 1)
                              .arg(offset + items_.size())
                              .arg(total)
                              .arg(result["pairsExamined"].toInt())
                              .arg(displayLength(result["contactTolerance"].toDouble(),
                                                 doc_.displayUnits(), fullDisplayPrecision)));

        const auto units = doc_.displayUnits();
        const auto precision = doc_.displayPrecision();
        {
            const QSignalBlocker blocked(findings_);
            findings_->clear();
            for (const auto &value : items_) {
                const auto item = value.toObject();
                const auto first = body(item, "first"), second = body(item, "second");
                auto classification = item["classification"].toString();
                classification[0] = classification[0].toUpper();
                const auto distance = item["distance"], volume = item["intersectionVolume"];
                auto *row = new QTreeWidgetItem(
                    findings_, {classification, bodyName(first), bodyName(second),
                                distance.isDouble() ? displayLength(distance.toDouble(), units,
                                                                    precision) : "—",
                                volume.isDouble() ? displayMeasure(volume.toDouble(), 3, units,
                                                                   precision) : "—"});
                row->setToolTip(1, row->text(1));
                row->setToolTip(2, row->text(2));
            }
        }
        findings_->setCurrentItem(findings_->topLevelItem(0));
    }

    static Id body(const QJsonObject &item, const char *field) {
        return item[field].toObject()["body"].toString().toULongLong();
    }

    QString bodyName(Id id) const {
        return QString("%1 (#%2)").arg(QString::fromStdString(doc_.bodies().at(id)->name)).arg(id);
    }

    void showFinding(QTreeWidgetItem *row) {
        if (!checkCurrent())
            return;
        if (!row) {
            detail_->clear();
            view_.setClearancePair();
            return;
        }
        const auto item = items_.at(findings_->indexOfTopLevelItem(row)).toObject();
        QStringList detail;
        if (item["classification"] == "containment") {
            if (item["firstContainsSecond"].toBool())
                detail << "A contains B";
            if (item["secondContainsFirst"].toBool())
                detail << "B contains A";
        }
        if (auto reason = item["reason"].toString(); !reason.isEmpty())
            detail << clearanceReason(reason);
        if (auto issue = item["firstIssue"].toString(); !issue.isEmpty())
            detail << QString("A: %1").arg(clearanceReason(issue));
        if (auto issue = item["secondIssue"].toString(); !issue.isEmpty())
            detail << QString("B: %1").arg(clearanceReason(issue));
        detail_->setText(detail.join(" · "));
        view_.setClearancePair(body(item, "first"), body(item, "second"));
    }
};

void Window::showClearance() {
    if (assistantFenced_ || workspace_ != Workspace::Model || viewport_->inspectionBusy() ||
        viewport_->hasAssistantPreview() ||
        !canCheckClearance(viewport_->selectionState().entities()))
        return;
    if (clearance_ && !clearance_->checkCurrent())
        clearance_->close();
    if (!clearance_ || !clearance_->isVisible())
        clearance_ = new ClearanceDialog(doc_, *viewport_, this);
    clearance_->show();
    clearance_->raise();
    clearance_->activateWindow();
}

void Window::syncClearance() {
    const bool ready = !assistantFenced_ && workspace_ == Workspace::Model &&
                       !viewport_->inspectionBusy() && !viewport_->hasAssistantPreview();
    findChild<QAction *>("geometry.clearance")
        ->setEnabled(ready && canCheckClearance(viewport_->selectionState().entities()));
    if (clearance_)
        clearance_->checkCurrent(ready);
}
} // namespace sketchy
