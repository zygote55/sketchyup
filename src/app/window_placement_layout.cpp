#include "app/window.hpp"
#include "app/settled_dialog.hpp"
#include "core/placement_layout.hpp"
#include <QAction>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QMenu>
#include <QPushButton>

namespace sketchy {
void Window::addPlacementLayoutActions(QMenu *menu) {
    auto *align = action("layout.align", "Align placements…", {},
                         [this] { placementLayoutDialog(false); }, ShortcutScope::Model);
    auto *distribute = action("layout.distribute", "Distribute equal gaps…", {},
                              [this] { placementLayoutDialog(true); }, ShortcutScope::Model);
    for (auto *entry : {align, distribute}) {
        entry->setProperty("command", entry->objectName());
        entry->setProperty("requiresSelection", true);
        menu->addAction(entry);
    }
    align->setProperty("form", QStringList{"frame", "axis", "alignment", "anchor"});
    distribute->setProperty("form", QStringList{"frame", "axis", "start", "end"});
}

void Window::placementLayoutDialog(bool distribute) {
    const auto selection = viewport_->selectionState().entities();
    const auto context = viewport_->selectionState().context();
    if (selection.size() > maxLayoutPlacements)
        throw std::runtime_error("Layout accepts at most " + std::to_string(maxLayoutPlacements) +
                                 " placements");
    if (selection.size() < (distribute ? 3 : 2) || viewport_->componentScope())
        throw std::runtime_error("Select whole placements outside component edit mode");
    const auto stamp = doc_.saveStamp();

    Settled<QDialog> dialog(this);
    dialog.setObjectName("placementLayoutDialog");
    dialog.setWindowTitle(distribute ? "Distribute equal gaps" : "Align placements");
    auto *form = new QFormLayout(&dialog);
    auto combo = [&](const char *label, const char *name) {
        auto *box = new QComboBox(&dialog);
        box->setObjectName(QLatin1String(name));
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(24);
        form->addRow(QLatin1String(label), box);
        return box;
    };
    const auto placementName = [&](Id id) {
        return QString("%1 (#%2)").arg(QString::fromStdString(doc_.bodies().at(id)->name)).arg(id);
    };
    auto *frame = combo("&Frame", "layoutFrame");
    for (auto id = context; id; id = doc_.bodies().at(id)->parent)
        frame->addItem(placementName(id), QString::number(id));
    frame->addItem("World axes", QString("0"));

    auto *axis = combo("A&xis", "layoutAxis");
    for (const auto *name : {"X", "Y", "Z"})
        axis->addItem(QLatin1String(name), QString::fromLatin1(name).toLower());

    QComboBox *alignment = nullptr;
    if (!distribute) {
        alignment = combo("&Align", "layoutAlignment");
        alignment->addItem("Minimum edge", QString("minimum"));
        alignment->addItem("Center", QString("center"));
        alignment->addItem("Maximum edge", QString("maximum"));
    }
    auto placementChoice = [&](const char *label, const char *name) {
        auto *box = combo(label, name);
        box->addItem("Choose a placement");
        for (const auto &entity : selection) {
            if (entity.kind != SelectionKind::Body)
                throw std::runtime_error("Select whole placements");
            box->addItem(placementName(entity.body), QString::number(entity.body));
        }
        return box;
    };
    auto *first = distribute ? placementChoice("&Start (low end)", "layoutStart")
                             : placementChoice("An&chor", "layoutAnchor");
    auto *end = distribute ? placementChoice("&End (high end)", "layoutEnd") : nullptr;

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    auto *apply = buttons->button(QDialogButtonBox::Ok);
    apply->setText(distribute ? "Distribute" : "Align");
    form->addRow(buttons);
    const int contextFrames = frame->count();
    const auto updateApply = [=] {
        const auto previous = frame->currentData();
        while (frame->count() > contextFrames)
            frame->removeItem(contextFrames);
        for (auto *fixed : {first, end})
            if (fixed && fixed->currentIndex() > 0 && frame->findData(fixed->currentData()) < 0)
                frame->addItem(fixed->currentText(), fixed->currentData());
        frame->setCurrentIndex(std::max(0, frame->findData(previous)));
        apply->setEnabled(first->currentIndex() > 0 &&
                          (!end || (end->currentIndex() > 0 &&
                                    first->currentIndex() != end->currentIndex())));
    };
    connect(first, &QComboBox::currentIndexChanged, &dialog, updateApply);
    if (end)
        connect(end, &QComboBox::currentIndexChanged, &dialog, updateApply);
    updateApply();
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    if (!doc_.isCurrentSnapshot(stamp) || selection != viewport_->selectionState().entities() ||
        context != viewport_->selectionState().context() || assistantFenced_)
        throw std::runtime_error("The model or selection changed. Reopen the layout dialog.");

    QJsonObject command{{"command", distribute ? "layout.distribute" : "layout.align"},
                        {"frame", frame->currentData().toString()},
                        {"axis", axis->currentData().toString()}};
    if (distribute) {
        command["start"] = first->currentData().toString();
        command["end"] = end->currentData().toString();
    } else {
        command["anchor"] = first->currentData().toString();
        command["alignment"] = alignment->currentData().toString();
    }
    viewport_->layoutPlacements(command);
    focusWorkspace();
}
} // namespace sketchy
