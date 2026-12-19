#include "app/viewport.hpp"

namespace sketchy {
void Viewport::layoutPlacements(QJsonObject command) {
    if (componentScope())
        throw std::runtime_error("Layout operates on scene placements outside component edit mode");

    QJsonArray placements;
    for (const auto entity : selection_.entities()) {
        // Selectability also checks temporary locks and locked descendants.
        if (entity.kind != SelectionKind::Body || !selection_.selectable(doc_, entity))
            throw std::runtime_error("Select whole, unlocked placements for layout");
        placements.append(QString::number(entity.body));
    }
    command["placements"] = placements;
    cancel();
    try {
        commitCommands({command}, false, command["command"] == "layout.align"
                                             ? "Align placements" : "Distribute equal gaps");
    } catch (const std::runtime_error &error) {
        if (QLatin1String(error.what()) != "Batch has no committed changes")
            throw;
        emit message("Placements already satisfy the layout");
        return;
    }
    refresh();
    emit changed();
    emit message("Placement layout applied");
}
} // namespace sketchy
