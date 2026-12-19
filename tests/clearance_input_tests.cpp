#include "app/window.hpp"
#include "app/assistant_panel.hpp"
#include "io/document_io.hpp"
#include <QAction>
#include <QDialog>
#include <QTest>
#include <QTreeWidget>

using namespace sketchy;

namespace {
void require(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}

Id box(Document &doc, const char *name, Vec3 corner, double side = 1) {
    const auto body = doc.addFace({{corner, corner + Vec3{side, 0, 0},
                                    corner + Vec3{side, side, 0}, corner + Vec3{0, side, 0}}},
                                  name);
    doc.extrude(body, doc.bodies().at(body)->surface.faces.begin()->first, side);
    return body;
}
} // namespace

void testClearanceInput() {
    Window window;
    window.resize(1280, 800);
    auto &doc = window.document();
    auto &view = *window.viewport();
    const auto a = box(doc, "First box", {});
    const auto b = box(doc, "Gap box", {1.25, 0, 0});
    const auto c = box(doc, "Contact box", {1, 0, 0});
    const auto d = box(doc, "Overlapping box", {.5, 0, 0});
    const auto e = box(doc, "Contained box", {.25, .25, .25}, .25);
    const auto f = doc.addFace({{{3, 0, 0}, {4, 0, 0}, {3, 1, 0}}}, "Open shell");
    const auto g = box(doc, "Last box", {5, 0, 0});
    doc.setDisplayUnits(DisplayUnit::Millimeters, 1);
    doc.markSaved();

    window.show();
    require(QTest::qWaitForWindowExposed(&window), "Clearance window must be exposed");
    require(QTest::qWaitFor([&] { return view.rendererReady(); }), "Clearance renderer must start");
    auto *action = window.findChild<QAction *>("geometry.clearance");
    require(action && !action->isEnabled(), "Clearance requires a selection");
    view.selectEntities({{a, SelectionKind::Body, 0},
                         {b, SelectionKind::Face, doc.bodies().at(b)->surface.faces.begin()->first}});
    require(!action->isEnabled(), "Clearance requires whole objects");

    SelectionSet selected;
    for (auto id : {a, b, c, d, e, f, g})
        selected.insert({id, SelectionKind::Body, 0});
    view.selectEntities(selected);
    view.fit();
    require(action->isEnabled(), "Clearance action must be enabled for whole objects");
    const auto document = encodeContainer(doc);
    const auto revision = doc.saveStamp();
    const auto before = view.grabFramebuffer();
    action->trigger();
    auto *dialog = window.findChild<QDialog *>("clearanceDialog");
    require(dialog && dialog->isVisible(), "Native clearance action must open the findings");
    auto *findings = dialog->findChild<QTreeWidget *>("clearanceFindings");
    auto *summary = dialog->findChild<QLabel *>("clearanceSummary");
    auto *detail = dialog->findChild<QLabel *>("clearanceDetail");
    auto *next = dialog->findChild<QPushButton *>("clearanceNext");
    auto *previous = dialog->findChild<QPushButton *>("clearancePrevious");
    require(findings && summary && detail && next && previous, "Missing clearance controls");
    require(findings->topLevelItemCount() == 12 && summary->text().contains("of 21") &&
                next->isEnabled() && !previous->isEnabled(),
            "First page must be bounded with a continuation");

    const auto row = [&](int index) { return findings->topLevelItem(index); };
    const auto firstPair = row(0)->text(1) + row(0)->text(2);
    require(row(0)->text(0) == "Separated" && row(0)->text(3) == "250.0 mm" &&
                row(1)->text(0) == "Contact" && row(2)->text(0) == "Interference" &&
                row(2)->text(4) == "500000000.0 mm³" && row(3)->text(0) == "Containment" &&
                row(4)->text(0) == "Indeterminate" && row(4)->text(3) == "—",
            "Rows must show the kernel classification and document units");
    const auto firstHighlight = view.grabFramebuffer();
    require(!firstHighlight.isNull() && firstHighlight != before,
            "A finding must draw a viewport pair highlight");
    findings->setFocus();
    QTest::keyClick(findings, Qt::Key_Down);
    require(findings->currentItem() == row(1) && view.grabFramebuffer() != firstHighlight,
            "Keyboard navigation must highlight the new pair");

    findings->setCurrentItem(row(3));
    require(detail->text() == "A contains B", "Containment must name the containing object");
    findings->setCurrentItem(row(4));
    require(detail->text().contains("Unsupported geometry") && detail->text().contains("B:"),
            "Indeterminate findings must name their reason and operand");
    next->click();
    require(findings->topLevelItemCount() == 9 && summary->text().startsWith("Pairs 13–21") &&
                !next->isEnabled() && previous->isEnabled() &&
                row(0)->text(1) + row(0)->text(2) != firstPair,
            "Next page must contain the remaining distinct pairs");
    previous->click();
    require(findings->topLevelItemCount() == 12 &&
                row(0)->text(1) + row(0)->text(2) == firstPair,
            "Previous page must restore the first page");
    require(doc.isCurrentSnapshot(revision) && encodeContainer(doc) == document && !doc.dirty() &&
                view.selectionState().entities() == selected,
            "Browsing clearance must preserve the model, history and selection");

    selected.erase({g, SelectionKind::Body, 0});
    view.selectEntities(selected);
    require(findings->topLevelItemCount() == 0 && !next->isEnabled() &&
                summary->text().contains("changed"),
            "Changing the selection must invalidate the findings and paging");
    action->trigger();
    dialog = nullptr;
    for (auto *candidate : window.findChildren<QDialog *>("clearanceDialog"))
        if (candidate->isVisible())
            dialog = candidate;
    require(dialog, "Clearance must reopen for the new selection");
    findings = dialog->findChild<QTreeWidget *>("clearanceFindings");
    require(findings->topLevelItemCount() == 12, "New selection must have fresh results");
    auto reopen = [&] {
        require(action->isEnabled(), "Clearance is available again after review");
        action->trigger();
        for (auto *candidate : window.findChildren<QDialog *>("clearanceDialog"))
            if (candidate->isVisible())
                dialog = candidate;
        findings = dialog->findChild<QTreeWidget *>("clearanceFindings");
        require(findings->topLevelItemCount() == 12, "Clearance rereads the live model");
    };
    view.setAssistantPreview(std::make_shared<const Document::PreparedEdit>(
        doc.prepareEdit([](Document &draft) {
            draft.addFace({{{0, 0, 3}, {1, 0, 3}, {1, 1, 3}}});
        })));
    require(!action->isEnabled() && !findings->topLevelItemCount(),
            "A preview must clear live results without changing the document revision");
    view.setAssistantPreview({});
    reopen();
    emit window.assistantPanel()->fenceChanged(true);
    require(!action->isEnabled() && !findings->topLevelItemCount() &&
                !dialog->findChild<QPushButton *>("clearanceNext")->isEnabled(),
            "Uncertain publication must block existing clearance results and paging");
    emit window.assistantPanel()->fenceChanged(false);
    reopen();
    window.findChild<QAction *>("edit.undo")->trigger();
    require(findings->topLevelItemCount() == 0 && view.selectionState().entities() == selected,
            "Undo must invalidate findings even when the selection is unchanged");
    dialog->close();
    doc.markSaved();
}
