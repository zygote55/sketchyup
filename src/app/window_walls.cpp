#include "app/keypad_decimal.hpp"
#include "app/unit_display.hpp"
#include "app/window.hpp"
#include "automation/measurements.hpp"
#include "core/component_glue.hpp"
#include "core/component_regeneration.hpp"
#include "core/wall_commands.hpp"
#include "core/wall_projection.hpp"
#include "core/wall_rules.hpp"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <algorithm>
#include <cmath>

namespace sketchy {
namespace {
enum class EndpointKind { Point, Join, Tee };
enum class WallEdit { Move, Detach, Slide };
enum class PlanPage { Draw, Edit, Opening, Driving };
enum class RuleAction { Fixed, Spacing, Release };

QPointF xy(Vec3 point) { return {point.x, point.y}; }
QPointF xy(WallPointNode point) { return {point.x, point.y}; }

QVariant idValue(Id id) { return QVariant::fromValue<qulonglong>(id); }
Id chosen(const QComboBox *box) { return box->currentData().toULongLong(); }

void choose(QComboBox *box, Id id) {
    const auto index = box->findData(idValue(id));
    if (index >= 0)
        box->setCurrentIndex(index);
}

QString wallLabel(Id id) { return QString("Wall %1").arg(id); }

QPointF nodePoint(const WallGraph &graph, const WallPlan &plan, Id id) {
    const auto &node = graph.nodes.at(id);
    if (const auto *point = std::get_if<WallPointNode>(&node))
        return xy(*point);
    const auto &tee = std::get<WallTeeNode>(node);
    const auto &axis = plan.axes.at(tee.carrier);
    return xy(axis.start + axis.dir * tee.station);
}

QPointF endpointPoint(const WallGraph &graph, const WallPlan &plan, const WallEndpoint &endpoint) {
    if (const auto *point = std::get_if<WallPointNode>(&endpoint))
        return xy(*point);
    if (const auto *id = std::get_if<Id>(&endpoint))
        return nodePoint(graph, plan, *id);
    const auto &tee = std::get<WallTeeNode>(endpoint);
    const auto &axis = plan.axes.at(tee.carrier);
    return xy(axis.start + axis.dir * tee.station);
}

class PlanCanvas final : public QWidget {
  public:
    explicit PlanCanvas(QWidget *parent) : QWidget(parent) {
        setObjectName("wallPlanCanvas");
        setAccessibleName("XY wall plan");
        setAccessibleDescription("Click to draw or select. Scroll to zoom, middle drag to pan.");
        setMouseTracking(true);
        setMinimumSize(200, 180);
    }

    std::function<void(QPointF)> pick, hover;
    std::function<void()> leave;
    WallPlan plan, preview;
    std::optional<WallGraph> graph;
    std::map<Id, WallOpening> openingPreviews;
    std::set<Id> removedOpenings;
    std::optional<QLineF> draft;
    std::optional<QPointF> cursorPoint;
    bool cursorSnapped{};
    Id selectedWall{}, selectedOpening{};

    void fit() {
        std::optional<QRectF> content;
        const auto include = [&](QPointF point) {
            if (!content)
                content.emplace(point, point);
            content->setLeft(std::min(content->left(), point.x()));
            content->setRight(std::max(content->right(), point.x()));
            content->setTop(std::min(content->top(), point.y()));
            content->setBottom(std::max(content->bottom(), point.y()));
        };
        for (const auto *geometry : {&plan, &preview})
            for (const auto &[id, quad] : geometry->quads)
                for (const auto point : quad)
                    include(xy(point));
        if (draft) {
            include(draft->p1());
            include(draft->p2());
        }
        const auto bounds = content.value_or(QRectF(QPointF(-1, -3), QPointF(7, 3)));
        center_ = bounds.center();
        scale_ = std::clamp(std::min((width() - 52.) / std::max(bounds.width(), 1.),
                                     (height() - 52.) / std::max(bounds.height(), 1.)), .001, 1e5);
        update();
    }

    double scale() const { return scale_; }

  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), palette().base());
        p.setRenderHint(QPainter::Antialiasing);
        const auto origin = screenPoint({0, 0});
        const auto grid = palette().mid().color();
        auto faint = grid;
        faint.setAlpha(65);
        p.setPen(faint);
        const auto step = std::pow(10., std::ceil(std::log10(24. / scale_)));
        const auto low = worldPoint(QPointF(0, height()));
        const auto high = worldPoint(QPointF(width(), 0));
        const auto firstX = std::ceil(low.x() / step) * step;
        const auto firstY = std::ceil(low.y() / step) * step;
        for (int i = 0; i <= width() / 24; ++i) {
            const auto x = firstX + i * step;
            if (x > high.x())
                break;
            const auto sx = screenPoint({x, 0}).x();
            p.drawLine(QPointF(sx, 0), QPointF(sx, height()));
        }
        for (int i = 0; i <= height() / 24; ++i) {
            const auto y = firstY + i * step;
            if (y > high.y())
                break;
            const auto sy = screenPoint({0, y}).y();
            p.drawLine(QPointF(0, sy), QPointF(width(), sy));
        }
        p.setPen(grid);
        p.drawLine(QPointF(0, origin.y()), QPointF(width(), origin.y()));
        p.drawLine(QPointF(origin.x(), 0), QPointF(origin.x(), height()));
        const auto accent = palette().highlight().color();
        const auto wallColor = palette().text().color();
        for (const auto &[id, quad] : plan.quads) {
            const auto proposed = preview.quads.find(id);
            paintWall(p, quad, id == selectedWall ? accent : wallColor,
                      proposed == preview.quads.end() || proposed->second == quad ? 58 : 24);
            const auto &axis = plan.axes.at(id);
            const auto midpoint = screenPoint(xy((axis.start + axis.end) * .5));
            p.drawText(midpoint + QPointF(5, -10), QString::number(id));
            if (id == selectedWall) {
                const auto along = QPointF(axis.dir.x, -axis.dir.y);
                const auto across = QPointF(-along.y(), along.x());
                const auto tip = midpoint + along * 8;
                p.drawLine(midpoint - along * 8, tip);
                p.drawLine(tip, tip - along * 5 + across * 4);
                p.drawLine(tip, tip - along * 5 - across * 4);
            }
        }
        if (graph) {
            for (const auto &[id, value] : graph->nodes) {
                const auto point = screenPoint(nodePoint(*graph, plan, id));
                p.setPen(wallColor);
                p.setBrush(palette().base());
                if (std::holds_alternative<WallTeeNode>(value))
                    p.drawRect(QRectF(point - QPointF(3, 3), QSizeF(6, 6)));
                else
                    p.drawEllipse(point, 3., 3.);
            }
            const auto &axes = preview.axes.empty() ? plan.axes : preview.axes;
            for (const auto &[id, opening] : graph->openings) {
                if (removedOpenings.contains(id) || openingPreviews.contains(id))
                    continue;
                paintOpening(p, axes.at(opening.wall), opening,
                             id == selectedOpening ? accent : wallColor, Qt::SolidLine);
            }
        }
        for (const auto &[id, quad] : preview.quads)
            if (!plan.quads.contains(id) || quad != plan.quads.at(id))
                paintWall(p, quad, accent, 118);
        for (const auto &[id, opening] : openingPreviews) {
            const auto &axes = preview.axes.empty() ? plan.axes : preview.axes;
            paintOpening(p, axes.at(opening.wall), opening, accent, Qt::DashLine);
        }
        if (draft) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(accent, 2, Qt::DashLine));
            p.drawLine(screenPoint(draft->p1()), screenPoint(draft->p2()));
        }
        if (cursorPoint) {
            p.setPen(QPen(accent, 2));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(screenPoint(*cursorPoint), cursorSnapped ? 7. : 3.,
                          cursorSnapped ? 7. : 3.);
        }
        p.setPen(wallColor);
        p.drawText(rect().adjusted(8, 5, -8, -5), Qt::AlignRight | Qt::AlignTop, "Y ↑   X →");
    }

    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::MiddleButton) {
            pan_ = event->position();
            setCursor(Qt::ClosedHandCursor);
        } else if (event->button() == Qt::LeftButton)
            pick(worldPoint(event->position()));
    }

    void mouseMoveEvent(QMouseEvent *event) override {
        if (pan_) {
            const auto shift = (event->position() - *pan_) / scale_;
            center_ += QPointF(-shift.x(), shift.y());
            pan_ = event->position();
            update();
        } else
            hover(worldPoint(event->position()));
    }

    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() == Qt::MiddleButton) {
            pan_.reset();
            unsetCursor();
        }
    }

    void leaveEvent(QEvent *) override { leave(); }

    void wheelEvent(QWheelEvent *event) override {
        const auto anchor = worldPoint(event->position());
        scale_ = std::clamp(scale_ * std::pow(1.15, event->angleDelta().y() / 120.), .001, 1e5);
        center_ += anchor - worldPoint(event->position());
        hover(anchor);
        update();
        event->accept();
    }

  private:
    QPointF center_{3, 0};
    double scale_{40};
    std::optional<QPointF> pan_;

    QPointF screenPoint(QPointF point) const {
        return {width() / 2. + (point.x() - center_.x()) * scale_,
                height() / 2. - (point.y() - center_.y()) * scale_};
    }

    QPointF worldPoint(QPointF point) const {
        return {center_.x() + (point.x() - width() / 2.) / scale_,
                center_.y() - (point.y() - height() / 2.) / scale_};
    }

    void paintWall(QPainter &p, const WallQuad &quad, QColor color, int alpha) const {
        QPolygonF polygon;
        for (const auto point : quad)
            polygon << screenPoint(xy(point));
        p.setPen(QPen(color, 1));
        color.setAlpha(alpha);
        p.setBrush(color);
        p.drawPolygon(polygon);
    }

    void paintOpening(QPainter &p, const WallAxis &axis, const WallOpening &opening,
                      const QColor &color, Qt::PenStyle style) const {
        const auto offset = opening.side == WallSide::Left ? axis.left : axis.right;
        const Vec3 normal{-axis.dir.y, axis.dir.x, 0};
        const auto center = axis.start + axis.dir * opening.station + normal * offset;
        const auto half = axis.dir * (opening.width / 2);
        p.setPen(QPen(color, 3, style));
        p.drawLine(screenPoint(xy(center - half)), screenPoint(xy(center + half)));
    }
};

struct EndpointFields {
    QComboBox *kind{}, *node{}, *carrier{};
    QLineEdit *x{}, *y{}, *station{};
    QFormLayout *form{};

    void showKind() const {
        const auto type = EndpointKind(kind->currentIndex());
        form->setRowVisible(x, type == EndpointKind::Point);
        form->setRowVisible(y, type == EndpointKind::Point);
        form->setRowVisible(node, type == EndpointKind::Join);
        form->setRowVisible(carrier, type == EndpointKind::Tee);
        form->setRowVisible(station, type == EndpointKind::Tee);
    }
};

QString wallError(const std::exception &error) {
    const auto message = QString::fromUtf8(error.what());
    static const std::map<QString, QString> hints{
        {"AXIS_LENGTH", "Give the wall two distinct endpoints."},
        {"WALL_THICKNESS", "Enter a positive wall thickness."},
        {"WALL_LEVEL", "Check the wall height and base elevation."},
        {"WALL_INTERSECTION", "Join the walls at an endpoint or tee before they intersect."},
        {"JOIN_INCIDENCE", "This endpoint has too many walls meeting at it."},
        {"JOIN_REACH", "The join extends too far along the wall."},
        {"TEE_CLEARANCE", "Move the tee farther from the end or the next tee."},
        {"TEE_STATION", "Enter a station strictly inside the carrier wall."},
        {"JOIN_ANGLE", "The wall meets its neighbor at too shallow an angle."},
        {"JOIN_CONTACT", "These walls overlap at their join."},
        {"OPENING_HEIGHT", "Fit the opening under the wall top. Doors start at floor level."},
        {"OPENING_END_CLEARANCE", "Move the opening farther from the wall ends."},
        {"OPENING_TEE_CLEARANCE", "Move the opening clear of the intersecting wall."},
        {"OPENING_OVERLAP", "Move or resize the opening to clear the other opening."},
        {"OPENING_SIZE", "Enter a positive opening width and height."},
        {"WALL_RULE_REFERENCE", "Choose openings and a wall that still exist."},
        {"WALL_RULE_HOST", "Use openings on the same wall for this driving dimension."},
        {"WALL_RULE_DRIVER", "Choose a different opening on this wall as the driver."},
        {"WALL_RULE_MEMBERS", "Choose at least two distinct openings in start-to-end order."},
        {"WALL_RULE_CYCLE", "These links create a cycle. Choose a driver that doesn't depend on this opening."},
        {"WALL_RULE_CONFLICT", "An opening already has a driving link. Release it before assigning a different link."},
        {"WALL_RULE_CLEARANCE", "The linked positions do not fit. Adjust the offset or margins to clear wall ends, tees and other openings."},
        {"WALL_RULE_DRIVEN", "A driving link controls this opening. Edit or release it in Driving dimensions."},
        {"WALL_RULE_RELEASE", "Release the relevant driving link in Driving dimensions."},
        {"WALL_RULE_LOCKED", "Unlock the wall or linked components before editing the driving dimension."},
        {"WALL_RULE_BUDGET", "This wall plan has reached its driving-dimension limit."},
    };
    const auto delimiter = message.indexOf(": ");
    const auto code = delimiter < 0 ? message : message.left(delimiter);
    const auto hint = hints.find(code);
    if (hint == hints.end())
        return message;
    if (delimiter >= 0 && (code == "WALL_RULE_CONFLICT" || code == "WALL_RULE_CLEARANCE" ||
                           code == "WALL_RULE_RELEASE"))
        return hint->second + " " + message.mid(delimiter + 2);
    return hint->second;
}

class WallPlanDialog final : public QDialog {
  public:
    WallPlanDialog(QWidget *parent, Document &doc, const Selection &selection, Id selected,
                   std::function<QString()> blocker, std::function<void(Id)> published)
        : QDialog(parent), doc_(doc), selection_(selection), blocker_(std::move(blocker)),
          published_(std::move(published)), stamp_(doc.saveStamp()), revision_(doc.revision()),
          locks_(selection.lockedBodies()), units_(doc.displayUnits()) {
        setObjectName("wallPlanDialog");
        setWindowTitle("Wall plan");
        auto *layout = new QVBoxLayout(this);
        auto *body = new QHBoxLayout;
        auto *drawing = new QVBoxLayout;
        canvas_ = new PlanCanvas(this);
        drawing->addWidget(canvas_, 1);
        auto *viewButtons = new QHBoxLayout;
        auto *fit = new QPushButton("Fit plan");
        fit->setAutoDefault(false);
        viewButtons->addWidget(fit);
        viewButtons->addStretch();
        drawing->addLayout(viewButtons);
        body->addLayout(drawing, 3);
        tabs_ = new QTabWidget(this);
        tabs_->setObjectName("wallPlanTabs");
        // The bar is the keyboard stop for the whole tab widget.
        tabs_->setFocusPolicy(Qt::NoFocus);
        tabs_->tabBar()->setFocusPolicy(Qt::TabFocus);
        tabs_->setAccessibleName("Wall plan tools");
        tabs_->tabBar()->setAccessibleName("Wall plan tools");
        body->addWidget(tabs_, 2);
        layout->addLayout(body, 1);

        buildDraw();
        buildEdit();
        buildOpening();
        buildDriving();
        feedback_ = new QLabel(this);
        feedback_->setObjectName("wallPlanFeedback");
        feedback_->setWordWrap(true);
        layout->addWidget(feedback_);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Close);
        apply_ = buttons->button(QDialogButtonBox::Apply);
        apply_->setText("&Apply");
        apply_->setAutoDefault(false);
        apply_->setObjectName("wallPlanApply");
        auto *close = buttons->button(QDialogButtonBox::Close);
        close->setText("&Close");
        close->setAutoDefault(false);
        layout->addWidget(buttons);

        validation_.setSingleShot(true);
        validation_.setInterval(140);
        connect(&validation_, &QTimer::timeout, this, [this] { validate(); });
        connect(apply_, &QPushButton::clicked, this, [this] { apply(); });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(fit, &QPushButton::clicked, this, [this] { canvas_->fit(); });
        connect(tabs_, &QTabWidget::currentChanged, this, [this] { schedule(); });
        canvas_->pick = [this](QPointF point) { pick(point); };
        canvas_->hover = [this](QPointF point) { hover(point); };
        canvas_->leave = [this] {
            canvas_->cursorPoint.reset();
            canvas_->draft.reset();
            canvas_->update();
        };

        reload(selected);
        if (selected && chosen(placement_) == selected && doc_.instances().contains(selected))
            tabs_->setCurrentIndex(int(PlanPage::Opening));
        else if (canvas_->graph && canvas_->graph->walls.contains(selected))
            tabs_->setCurrentIndex(int(PlanPage::Edit));
        const auto *screen = parent->screen() ? parent->screen() : QGuiApplication::primaryScreen();
        const auto available = screen ? screen->availableGeometry().size() : QSize(1024, 768);
        resize(std::clamp(available.width() - 32, 1, 940), std::clamp(available.height() - 64, 1, 620));
        QTimer::singleShot(0, this, [this] { canvas_->fit(); });
        schedule();
    }

  private:
    Document &doc_;
    const Selection &selection_;
    std::function<QString()> blocker_;
    std::function<void(Id)> published_;
    Document::SaveStamp stamp_;
    std::uint64_t revision_;
    std::set<Id> locks_;
    DisplayUnit units_;
    PlanCanvas *canvas_{};
    QTabWidget *tabs_{};
    QLabel *feedback_{}, *drawHint_{};
    QPushButton *apply_{};
    QTimer validation_;
    std::optional<Document::PreparedEdit> prepared_;
    Id result_{};
    bool fittingFields_{}, drawEndNext_{};

    EndpointFields start_, end_;
    QComboBox *justification_{};
    QLineEdit *thickness_{}, *height_{}, *elevation_{};

    QFormLayout *editForm_{};
    QComboBox *editWall_{}, *editMode_{}, *editEnd_{};
    QLineEdit *editX_{}, *editY_{}, *editStation_{}, *slide_{};

    QFormLayout *openingForm_{};
    QComboBox *placement_{}, *host_{}, *kind_{}, *side_{}, *openingMode_{};
    QLineEdit *station_{}, *sill_{}, *width_{}, *openingHeight_{};
    QLabel *openingLink_{};
    QPushButton *openDriving_{};

    QFormLayout *drivingForm_{};
    QComboBox *ruleWall_{}, *ruleAction_{}, *ruleTarget_{}, *ruleAnchor_{}, *ruleDriver_{};
    QListWidget *ruleMembers_{};
    QLineEdit *ruleOffset_{}, *ruleStartMargin_{}, *ruleEndMargin_{};
    QLabel *ruleSummary_{};
    // Restore the saved spacing group for this opening when returning to Spacing.
    Id spacingOpening_{};

    PlanPage page() const { return PlanPage(tabs_->currentIndex()); }
    WallEdit editMode() const { return WallEdit(editMode_->currentIndex()); }
    RuleAction ruleAction() const { return RuleAction(ruleAction_->currentIndex()); }
    const WallGraph &graph() const { return *canvas_->graph; }

    QFormLayout *addPage(const QString &name) {
        auto *scroll = new QScrollArea;
        scroll->setAccessibleName(QString(name).remove('&') + " settings");
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        auto *panel = new QWidget;
        auto *form = new QFormLayout(panel);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        scroll->setWidget(panel);
        tabs_->addTab(scroll, name);
        return form;
    }

    void setLength(QLineEdit *edit, double value) const {
        // Formatting, especially fractional inches, can lose precision. Preserve
        // the source value until the field actually changes.
        const auto text = displayLength(value, units_, fullDisplayPrecision);
        edit->setProperty("sourceText", text);
        edit->setProperty("sourceMetres", value);
        edit->setText(text);
    }

    double length(const QLineEdit *edit) const {
        try {
            if (edit->text() == edit->property("sourceText").toString())
                return edit->property("sourceMetres").toDouble();
            return parseLength(edit->text(), inputUnit(units_), edit->locale());
        } catch (const std::exception &) {
            throw std::runtime_error(("Enter a length for " + edit->accessibleName() + ".")
                                         .toStdString());
        }
    }

    QLineEdit *number(QFormLayout &form, const QString &name, const QString &label, double value) {
        auto *edit = new QLineEdit;
        edit->setObjectName(name);
        edit->setAccessibleName(QString(label).remove('&'));
        edit->setMaxLength(80);
        acceptKeypadDecimal(edit);
        setLength(edit, value);
        form.addRow(label, edit);
        connect(edit, &QLineEdit::textChanged, this, [this] { schedule(); });
        return edit;
    }

    QComboBox *choice(QFormLayout &form, const QString &name, const QString &label,
                      const QStringList &items = {}) {
        auto *box = new QComboBox;
        box->setObjectName(name);
        box->setAccessibleName(QString(label).remove('&'));
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(12);
        box->addItems(items);
        form.addRow(label, box);
        connect(box, &QComboBox::currentIndexChanged, this, [this] { schedule(); });
        return box;
    }

    EndpointFields endpointFields(QFormLayout &form, const QString &label, double initialX) {
        EndpointFields fields;
        fields.form = &form;
        const auto prefix = "wallPlan" + label;
        fields.kind = choice(form, prefix + "Kind", label, {"XY point", "Join endpoint", "Tee"});
        fields.x = number(form, prefix + "X", label + " X", initialX);
        fields.y = number(form, prefix + "Y", label + " Y", 0);
        fields.node = choice(form, prefix + "Node", label + " node");
        fields.carrier = choice(form, prefix + "Carrier", label + " carrier");
        fields.station = number(form, prefix + "Station", label + " tee station", 0);
        connect(fields.kind, &QComboBox::currentIndexChanged, this, [fields] { fields.showKind(); });
        fields.showKind();
        return fields;
    }

    void buildDraw() {
        auto *form = addPage("&Draw");
        drawHint_ = new QLabel("Click a start point or enter both endpoints. Click near a wall "
                               "endpoint or axis to join it.");
        drawHint_->setWordWrap(true);
        form->addRow(drawHint_);
        start_ = endpointFields(*form, "Start", 0);
        end_ = endpointFields(*form, "End", 4);
        const auto finishNumericEnd = [this] {
            if (!drawEndNext_)
                return;
            drawEndNext_ = false;
            drawHint_->setText("Apply to create the wall, or pick a new start.");
            schedule();
        };
        for (auto *box : {end_.kind, end_.node, end_.carrier})
            connect(box, &QComboBox::currentIndexChanged, this, finishNumericEnd);
        for (auto *edit : {end_.x, end_.y, end_.station})
            connect(edit, &QLineEdit::textEdited, this, finishNumericEnd);
        thickness_ = number(*form, "wallPlanThickness", "Thickness", .2);
        justification_ = choice(*form, "wallPlanJustification", "Alignment",
                                {"Centered", "Left of start → end", "Right of start → end"});
        height_ = number(*form, "wallPlanHeight", "Wall height", 3);
        elevation_ = number(*form, "wallPlanElevation", "Base elevation", 0);
    }

    void buildEdit() {
        editForm_ = addPage("&Edit wall");
        auto *hint = new QLabel("A move keeps the join. Detach and move the endpoint to clear "
                                 "its former wall. Slide moves a divider with two tee joins.");
        hint->setWordWrap(true);
        editForm_->addRow(hint);
        editWall_ = choice(*editForm_, "wallPlanEditWall", "Wall");
        editMode_ = choice(*editForm_, "wallPlanEditMode", "Action",
                           {"Move endpoint", "Detach endpoint", "Slide divider"});
        editEnd_ = choice(*editForm_, "wallPlanEditEnd", "Endpoint", {"Start", "End"});
        editX_ = number(*editForm_, "wallPlanEditX", "New X", 0);
        editY_ = number(*editForm_, "wallPlanEditY", "New Y", 0);
        editStation_ = number(*editForm_, "wallPlanEditStation", "New tee station", 0);
        slide_ = number(*editForm_, "wallPlanSlide", "Distance toward wall's left", 0);
        for (auto *box : {editWall_, editMode_, editEnd_})
            connect(box, &QComboBox::currentIndexChanged, this, [this] {
                if (!fittingFields_)
                    resetWallEdit();
            });
    }

    void buildOpening() {
        openingForm_ = addPage("&Openings");
        placement_ = choice(*openingForm_, "wallPlanPlacement", "Component");
        openingMode_ = choice(*openingForm_, "wallPlanOpeningMode", "Action",
                              {"Place or edit opening", "Detach component", "Delete component"});
        host_ = choice(*openingForm_, "wallPlanOpeningHost", "Wall");
        kind_ = choice(*openingForm_, "wallPlanOpeningKind", "Type", {"Window", "Door"});
        side_ = choice(*openingForm_, "wallPlanOpeningSide", "Side", {"Left", "Right"});
        station_ = number(*openingForm_, "wallPlanOpeningStation", "Center station from start", 0);
        sill_ = number(*openingForm_, "wallPlanOpeningSill", "Sill above wall base", .9);
        width_ = number(*openingForm_, "wallPlanOpeningWidth", "Opening width", 1);
        openingHeight_ = number(*openingForm_, "wallPlanOpeningHeight", "Opening height", 1.2);
        openingLink_ = new QLabel;
        openingLink_->setObjectName("wallPlanOpeningLink");
        openingLink_->setTextFormat(Qt::PlainText);
        openingLink_->setWordWrap(true);
        openingForm_->addRow(openingLink_);
        openDriving_ = new QPushButton("Driving d&imensions…");
        openDriving_->setObjectName("wallPlanOpenDriving");
        openDriving_->setAutoDefault(false);
        openingForm_->addRow(openDriving_);
        connect(openDriving_, &QPushButton::clicked, this, [this] {
            try {
                requireCurrent();
                if (selectedOpening()) {
                    resetDriving(chosen(placement_));
                    tabs_->setCurrentIndex(int(PlanPage::Driving));
                    ruleAction_->setFocus();
                }
            } catch (const std::exception &error) {
                rejectPreview(error);
            }
        });
        connect(placement_, &QComboBox::currentIndexChanged, this, [this] {
            if (!fittingFields_)
                resetOpening();
        });
        connect(openingMode_, &QComboBox::currentIndexChanged, this, [this] { showOpeningFields(); });
        connect(kind_, &QComboBox::currentIndexChanged, this, [this] { showOpeningFields(); });
        connect(host_, &QComboBox::currentIndexChanged, this, [this] {
            if (!fittingFields_ && chosen(host_) && !graph().openings.contains(chosen(placement_)))
                setLength(station_, canvas_->plan.axes.at(chosen(host_)).length / 2);
        });
    }

    void buildDriving() {
        drivingForm_ = addPage("Dri&ving dimensions");
        ruleWall_ = choice(*drivingForm_, "wallPlanRuleWall", "&Wall");
        ruleAction_ = choice(*drivingForm_, "wallPlanRuleAction", "Ac&tion",
                             {"Fixed offset", "Equal clear spacing", "Release link"});
        ruleTarget_ = choice(*drivingForm_, "wallPlanRuleTarget", "O&pening");
        ruleAnchor_ = choice(*drivingForm_, "wallPlanRuleAnchor", "A&nchor",
                             {"Wall start", "Wall end", "Opening center"});
        ruleDriver_ = choice(*drivingForm_, "wallPlanRuleDriver", "Drive&r opening");
        ruleOffset_ = number(*drivingForm_, "wallPlanRuleOffset", "&Signed offset toward wall end", 0);
        ruleOffset_->setAccessibleDescription("Center offset. Positive points toward the wall end.");
        drivingForm_->labelForField(ruleOffset_)->setToolTip(ruleOffset_->accessibleDescription());
        ruleMembers_ = new QListWidget;
        ruleMembers_->setObjectName("wallPlanRuleMembers");
        ruleMembers_->setAccessibleName("Openings in start-to-end order");
        ruleMembers_->setAccessibleDescription("Use Space to include or exclude each opening.");
        ruleMembers_->setMinimumHeight(100);
        drivingForm_->addRow("&Members from start to end", ruleMembers_);
        ruleStartMargin_ = number(*drivingForm_, "wallPlanRuleStartMargin", "E&xtra start margin", 0);
        ruleEndMargin_ = number(*drivingForm_, "wallPlanRuleEndMargin", "Extra end mar&gin", 0);
        ruleStartMargin_->setAccessibleDescription("Added to the common clear gap at the wall start.");
        ruleEndMargin_->setAccessibleDescription("Added to the common clear gap at the wall end.");
        ruleSummary_ = new QLabel;
        ruleSummary_->setObjectName("wallPlanRuleSummary");
        ruleSummary_->setTextFormat(Qt::PlainText);
        ruleSummary_->setWordWrap(true);
        drivingForm_->addRow(ruleSummary_);

        connect(ruleWall_, &QComboBox::currentIndexChanged, this, [this] {
            if (!fittingFields_) {
                spacingOpening_ = 0;
                populateRuleOpenings();
            }
        });
        connect(ruleAction_, &QComboBox::currentIndexChanged, this, [this] {
            if (!fittingFields_)
                populateRuleOpenings(chosen(ruleTarget_));
        });
        connect(ruleTarget_, &QComboBox::currentIndexChanged, this, [this] {
            if (!fittingFields_) {
                spacingOpening_ = chosen(ruleTarget_);
                resetFixedFields();
            }
        });
        connect(ruleAnchor_, &QComboBox::currentIndexChanged, this, [this] {
            if (!fittingFields_) {
                if (ruleAnchor_->currentIndex() != int(WallRuleAnchor::Opening)) {
                    const QSignalBlocker driverSignals(ruleDriver_);
                    choose(ruleDriver_, 0);
                }
                showRuleFields();
                setCurrentRuleOffset();
            }
        });
        connect(ruleDriver_, &QComboBox::currentIndexChanged, this, [this] {
            if (!fittingFields_)
                setCurrentRuleOffset();
        });
        connect(ruleMembers_, &QListWidget::itemChanged, this, [this] { schedule(); });
    }

    QString openingLabel(Id id) const {
        const auto body = doc_.bodies().find(id);
        const auto name = body == doc_.bodies().end() ? QString() :
                              QString::fromStdString(body->second->name);
        return name.isEmpty() ? QString("Opening %1").arg(id) : QString("%1 (%2)").arg(name).arg(id);
    }

    QString metres(double value) const { return displayLength(value, units_, fullDisplayPrecision); }

    QString fixedAnchorLabel(const WallFixedOffset &fixed) const {
        switch (fixed.anchor) {
        case WallRuleAnchor::Start: return "wall start";
        case WallRuleAnchor::End: return "wall end";
        case WallRuleAnchor::Opening: return "opening " + openingLabel(fixed.driver);
        }
        return {};
    }

    QString ruleDescription(Id opening) const {
        const auto key = wallRuleForOpening(graph(), opening);
        if (!key)
            return {};
        const auto &rule = graph().rules.at(*key);
        if (const auto *fixed = std::get_if<WallFixedOffset>(&rule))
            return QString("Fixed offset %1 from %2.").arg(metres(fixed->offset),
                                                           fixedAnchorLabel(*fixed));
        const auto &spacing = std::get<WallEqualSpacing>(rule);
        const auto member = std::ranges::find(spacing.members, opening);
        return QString("Equal clear spacing. Opening %1 of %2. Extra end margins are %3 at the start and %4 at the end.")
            .arg(1 + std::distance(spacing.members.begin(), member))
            .arg(spacing.members.size())
            .arg(metres(spacing.startMargin), metres(spacing.endMargin));
    }

    void showRuleFields() {
        const bool fixed = ruleAction() == RuleAction::Fixed;
        const bool spacing = ruleAction() == RuleAction::Spacing;
        drivingForm_->setRowVisible(ruleTarget_, !spacing);
        drivingForm_->setRowVisible(ruleAnchor_, fixed);
        drivingForm_->setRowVisible(ruleDriver_, fixed && ruleAnchor_->currentIndex() ==
                                                          int(WallRuleAnchor::Opening));
        drivingForm_->setRowVisible(ruleOffset_, fixed);
        for (auto *margin : {ruleStartMargin_, ruleEndMargin_})
            drivingForm_->setRowVisible(margin, spacing);
        drivingForm_->setRowVisible(ruleMembers_, spacing);
    }

    void setCurrentRuleOffset() {
        const Id target = chosen(ruleTarget_);
        if (!target) {
            setLength(ruleOffset_, 0);
            return;
        }
        const auto &opening = graph().openings.at(target);
        double station = 0;
        switch (WallRuleAnchor(ruleAnchor_->currentIndex())) {
        case WallRuleAnchor::Start: break;
        case WallRuleAnchor::End: station = canvas_->plan.axes.at(opening.wall).length; break;
        case WallRuleAnchor::Opening:
            if (const Id driver = chosen(ruleDriver_))
                station = graph().openings.at(driver).station;
            else {
                setLength(ruleOffset_, 0);
                return;
            }
            break;
        }
        setLength(ruleOffset_, opening.station - station);
    }

    void populateRuleDrivers() {
        const Id target = chosen(ruleTarget_);
        ruleDriver_->clear();
        ruleDriver_->addItem("Choose a driver", idValue(0));
        if (ruleAction() != RuleAction::Fixed || !target)
            return;
        for (int row = 0; row < ruleMembers_->count(); ++row) {
            const auto *item = ruleMembers_->item(row);
            const auto id = item->data(Qt::UserRole).toULongLong();
            if (id != target)
                ruleDriver_->addItem(openingLabel(id), idValue(id));
        }
    }

    void resetFixedFields() {
        const QSignalBlocker anchorSignals(ruleAnchor_), driverSignals(ruleDriver_);
        ruleAnchor_->setCurrentIndex(int(WallRuleAnchor::Start));
        populateRuleDrivers();
        if (canvas_->graph && ruleAction() == RuleAction::Fixed) {
            setCurrentRuleOffset();
            const auto record = graph().rules.find(chosen(ruleTarget_));
            if (record != graph().rules.end())
                if (const auto *fixed = std::get_if<WallFixedOffset>(&record->second)) {
                    ruleAnchor_->setCurrentIndex(int(fixed->anchor));
                    choose(ruleDriver_, fixed->driver);
                    setLength(ruleOffset_, fixed->offset);
                }
        } else {
            setLength(ruleOffset_, 0);
        }
        showRuleFields();
    }

    const WallEqualSpacing *spacingForOpening(Id opening) const {
        if (!canvas_->graph || !opening)
            return nullptr;
        const auto key = wallRuleForOpening(graph(), opening);
        return key ? std::get_if<WallEqualSpacing>(&graph().rules.at(*key)) : nullptr;
    }

    void populateRuleOpenings(Id target = 0) {
        const QSignalBlocker targetSignals(ruleTarget_), memberSignals(ruleMembers_);
        const auto *spacing = ruleAction() == RuleAction::Spacing
                                  ? spacingForOpening(spacingOpening_) : nullptr;
        ruleTarget_->clear();
        ruleTarget_->addItem("Choose an opening", idValue(0));
        ruleMembers_->clear();
        if (canvas_->graph) {
            std::vector<std::pair<double, Id>> openings;
            for (const auto &[id, opening] : graph().openings)
                if (opening.wall == chosen(ruleWall_))
                    openings.emplace_back(opening.station, id);
            std::ranges::sort(openings);
            for (const auto &[station, id] : openings) {
                const auto label = openingLabel(id);
                if (ruleAction() == RuleAction::Fixed ||
                    (ruleAction() == RuleAction::Release && wallRuleForOpening(graph(), id)))
                    ruleTarget_->addItem(label, idValue(id));
                auto *item = new QListWidgetItem(QString("%1 at %2").arg(label, metres(station)),
                                                  ruleMembers_);
                item->setData(Qt::UserRole, idValue(id));
                const bool member = spacing &&
                    std::ranges::find(spacing->members, id) != spacing->members.end();
                item->setCheckState(member ? Qt::Checked : Qt::Unchecked);
            }
        }
        setLength(ruleStartMargin_, spacing ? spacing->startMargin : 0);
        setLength(ruleEndMargin_, spacing ? spacing->endMargin : 0);
        choose(ruleTarget_, target);
        resetFixedFields();
    }

    void resetDriving(Id selected) {
        const QSignalBlocker wallSignals(ruleWall_), actionSignals(ruleAction_);
        const bool isOpening = canvas_->graph && graph().openings.contains(selected);
        const Id wall = isOpening ? graph().openings.at(selected).wall : selected;
        populateWalls(ruleWall_, canvas_->plan.axes.contains(wall) ? wall : 0);
        spacingOpening_ = isOpening ? selected : 0;
        const auto action = spacingForOpening(spacingOpening_) ? RuleAction::Spacing : RuleAction::Fixed;
        ruleAction_->setCurrentIndex(int(action));
        populateRuleOpenings(spacingOpening_);
    }

    void populateWalls(QComboBox *box, Id preferred = 0) {
        const Id previous = preferred ? preferred : chosen(box);
        box->clear();
        for (const auto &[id, axis] : canvas_->plan.axes)
            box->addItem(wallLabel(id), idValue(id));
        choose(box, previous);
    }

    void reload(Id selected) {
        fittingFields_ = true;
        canvas_->graph = doc_.wallGraph();
        canvas_->plan = canvas_->graph ? solveWallGraph(graph()) : WallPlan{};
        for (const auto &fields : {start_, end_}) {
            const auto previous = chosen(fields.node);
            fields.node->clear();
            if (canvas_->graph)
                for (const auto &[id, node] : graph().nodes)
                    if (const auto *point = std::get_if<WallPointNode>(&node))
                        fields.node->addItem(
                            QString("Node %1 (%2, %3)")
                                .arg(id)
                                .arg(displayLength(point->x, units_, fullDisplayPrecision),
                                     displayLength(point->y, units_, fullDisplayPrecision)),
                            idValue(id));
            choose(fields.node, previous);
            populateWalls(fields.carrier);
        }
        const bool haveWalls = canvas_->graph.has_value();
        const bool wallSelected = haveWalls && graph().walls.contains(selected);
        const bool openingSelected = haveWalls && graph().openings.contains(selected);
        populateWalls(editWall_, wallSelected ? selected : 0);
        populateWalls(host_, wallSelected ? selected : 0);
        const Id previousPlacement = chosen(placement_);
        placement_->clear();
        for (const auto &[root, instance] : doc_.instances()) {
            const auto &body = *doc_.bodies().at(root);
            const auto &definition = *doc_.definitions().at(instance->definition);
            if (!body.parent && definition.glue && definition.glue->cutsOpening &&
                !doc_.hostedComponents().attachments.contains(root))
                placement_->addItem(QString("%1 (%2)").arg(QString::fromStdString(body.name)).arg(root),
                                    idValue(root));
        }
        choose(placement_, openingSelected || doc_.instances().contains(selected)
                               ? selected
                               : previousPlacement);
        height_->setReadOnly(haveWalls);
        elevation_->setReadOnly(haveWalls);
        if (haveWalls) {
            setLength(height_, graph().height);
            setLength(elevation_, graph().elevation);
        }
        resetWallEdit();
        resetOpening();
        resetDriving(selected);
        fittingFields_ = false;
    }

    bool hasEditedWall() const {
        return canvas_->graph && graph().walls.contains(chosen(editWall_));
    }

    Id editedNode() const {
        const auto &wall = graph().walls.at(chosen(editWall_));
        return editEnd_->currentIndex() == 0 ? wall.start : wall.end;
    }

    void resetWallEdit() {
        const auto mode = editMode();
        const bool haveWall = hasEditedWall();
        const bool tee = haveWall && std::holds_alternative<WallTeeNode>(graph().nodes.at(editedNode()));
        const bool useStation = mode == WallEdit::Move && tee;
        editForm_->setRowVisible(editEnd_, haveWall && mode != WallEdit::Slide);
        editForm_->setRowVisible(editStation_, haveWall && useStation);
        editForm_->setRowVisible(editX_, haveWall && mode != WallEdit::Slide && !useStation);
        editForm_->setRowVisible(editY_, haveWall && mode != WallEdit::Slide && !useStation);
        editForm_->setRowVisible(slide_, haveWall && mode == WallEdit::Slide);
        if (!haveWall)
            return;
        const auto point = nodePoint(graph(), canvas_->plan, editedNode());
        setLength(editX_, point.x());
        setLength(editY_, point.y());
        setLength(slide_, 0);
        if (tee)
            setLength(editStation_, std::get<WallTeeNode>(graph().nodes.at(editedNode())).station);
    }

    const WallOpening *selectedOpening() const {
        if (canvas_->graph) {
            const auto found = graph().openings.find(chosen(placement_));
            if (found != graph().openings.end())
                return &found->second;
        }
        return nullptr;
    }

    void showOpeningFields() const {
        const auto *bound = selectedOpening();
        const Id root = chosen(placement_);
        const bool driven = bound && wallRuleForOpening(graph(), root).has_value();
        const bool editing = chosen(placement_) && (!bound || openingMode_->currentIndex() == 0);
        openingForm_->setRowVisible(openingMode_, bound != nullptr);
        for (auto *box : {host_, kind_, side_})
            openingForm_->setRowVisible(box, editing);
        for (auto *edit : {station_, sill_, width_, openingHeight_})
            openingForm_->setRowVisible(edit, editing);
        host_->setEnabled(!bound);
        kind_->setEnabled(!bound);
        station_->setReadOnly(driven);
        station_->setAccessibleDescription(driven ?
            "This center station is controlled by a driving dimension." : QString());
        QString link = driven ? ruleDescription(root) : QString();
        if (bound) {
            QString firstDependent;
            std::size_t dependents = 0;
            for (const auto &[key, rule] : graph().rules)
                if (const auto *fixed = std::get_if<WallFixedOffset>(&rule);
                    fixed && fixed->anchor == WallRuleAnchor::Opening && fixed->driver == root) {
                    if (!dependents)
                        firstDependent = openingLabel(key);
                    ++dependents;
                }
            if (dependents) {
                if (!link.isEmpty())
                    link += '\n';
                link += dependents == 1
                            ? QString("Drives %1.").arg(firstDependent)
                            : QString("Drives %1 and %2 other openings.")
                                  .arg(firstDependent).arg(dependents - 1);
            }
        }
        openingLink_->setText(link);
        openingForm_->setRowVisible(openingLink_, !link.isEmpty());
        openingForm_->setRowVisible(openDriving_, bound != nullptr);
        sill_->setReadOnly(kind_->currentIndex() == 1);
        if (sill_->isReadOnly())
            setLength(sill_, 0);
    }

    void resetOpening() {
        if (doc_.revision() != revision_ || !doc_.isCurrentSnapshot(stamp_) ||
            (chosen(placement_) && !doc_.instances().contains(chosen(placement_)))) {
            schedule();
            return;
        }
        openingMode_->setCurrentIndex(0);
        if (const auto *opening = selectedOpening()) {
            choose(host_, opening->wall);
            kind_->setCurrentIndex(opening->kind == WallOpeningKind::Door ? 1 : 0);
            side_->setCurrentIndex(int(opening->side));
            setLength(station_, opening->station);
            setLength(sill_, opening->sill);
            setLength(width_, opening->width);
            setLength(openingHeight_, opening->height);
        } else if (const Id root = chosen(placement_)) {
            const auto &definition = *doc_.definitions().at(doc_.instances().at(root)->definition);
            const bool door = definition.parameters &&
                              (!definition.parameters->assembly ||
                               definition.parameters->assembly->id != "sketchyup/casement-window") &&
                              std::ranges::any_of(definition.parameters->parameters, [](const auto &p) {
                                  return p.name == "width" && p.type == ParameterType::Length &&
                                         p.mode == ComponentParameterMode::Input;
                              });
            kind_->setCurrentIndex(door ? 1 : 0);
            side_->setCurrentIndex(0);
            setLength(station_, chosen(host_) ? canvas_->plan.axes.at(chosen(host_)).length / 2 : 0);
            setLength(sill_, door ? 0 : .9);
            setLength(width_, door ? .9 : 1.);
            setLength(openingHeight_, door ? 2.1 : 1.2);
            try {
                const auto variant = componentVariantDefinition(definition, doc_.componentVariant(root));
                const auto glue = resolveComponentGlue(variant);
                if (!glue.profile.empty()) {
                    const auto [left, right] = std::ranges::minmax_element(
                        glue.profile, {}, [&](Vec3 point) { return glue.frame.coordinates(point).x; });
                    const auto [bottom, top] = std::ranges::minmax_element(
                        glue.profile, {}, [&](Vec3 point) { return glue.frame.coordinates(point).y; });
                    setLength(width_,
                              glue.frame.coordinates(*right).x - glue.frame.coordinates(*left).x);
                    setLength(openingHeight_,
                              glue.frame.coordinates(*top).y - glue.frame.coordinates(*bottom).y);
                }
            } catch (const std::exception &) {
                // The wall command reports any incompatible profile when the opening is staged.
            }
        }
        showOpeningFields();
    }

    void requireCurrent() const {
        if (const auto block = blocker_(); !block.isEmpty())
            throw std::runtime_error(block.toStdString());
        if (doc_.revision() != revision_ || !doc_.isCurrentSnapshot(stamp_) ||
            selection_.lockedBodies() != locks_)
            throw std::runtime_error("The document or view locks changed. Reopen Wall plan.");
    }

    void requireUnlocked(Id id) const {
        if (id && selection_.locked(doc_, id))
            throw std::runtime_error("Unlock the wall or component before editing it.");
    }

    void checkViewLocks(const Document &candidate) const {
        const auto &after = *candidate.wallGraph();
        for (Id id : locks_) {
            const auto live = doc_.bodies().find(id);
            if (live == doc_.bodies().end())
                continue;
            const auto staged = candidate.bodies().find(id);
            if (staged == candidate.bodies().end() || *staged->second != *live->second ||
                candidate.worldTransform(id) != doc_.worldTransform(id))
                requireUnlocked(id);
            if (!canvas_->graph)
                continue;
            for (const auto &[root, opening] : graph().openings)
                if (root == id || opening.wall == id)
                    if (!after.openings.contains(root) || after.openings.at(root) != opening)
                        requireUnlocked(id);
            const auto wall = graph().walls.find(id);
            if (wall != graph().walls.end() &&
                (after.walls.at(id) != wall->second ||
                 after.nodes.at(wall->second.start) != graph().nodes.at(wall->second.start) ||
                 after.nodes.at(wall->second.end) != graph().nodes.at(wall->second.end)))
                requireUnlocked(id);
        }
    }

    WallEndpoint endpoint(const EndpointFields &fields) const {
        switch (EndpointKind(fields.kind->currentIndex())) {
        case EndpointKind::Join:
            if (const Id id = chosen(fields.node)) {
                for (const auto &[wall, axis] : graph().walls)
                    if (axis.start == id || axis.end == id)
                        requireUnlocked(wall);
                return id;
            }
            throw std::runtime_error("Choose an existing endpoint to join.");
        case EndpointKind::Tee:
            if (const Id carrier = chosen(fields.carrier)) {
                requireUnlocked(carrier);
                return WallTeeNode{carrier, length(fields.station)};
            }
            throw std::runtime_error("Choose an existing carrier wall for the tee.");
        case EndpointKind::Point:
            return WallPointNode{length(fields.x), length(fields.y)};
        }
        throw std::logic_error("Unknown endpoint type");
    }

    void configureEndpoint(const EndpointFields &fields, const WallEndpoint &snap) {
        if (const auto *id = std::get_if<Id>(&snap)) {
            choose(fields.node, *id);
            fields.kind->setCurrentIndex(int(EndpointKind::Join));
        } else if (const auto *tee = std::get_if<WallTeeNode>(&snap)) {
            choose(fields.carrier, tee->carrier);
            setLength(fields.station, tee->station);
            fields.kind->setCurrentIndex(int(EndpointKind::Tee));
        } else {
            const auto point = std::get<WallPointNode>(snap);
            setLength(fields.x, point.x);
            setLength(fields.y, point.y);
            fields.kind->setCurrentIndex(int(EndpointKind::Point));
        }
    }

    struct AxisHit {
        Id wall{};
        double station{};
    };

    AxisHit nearestAxis(QPointF point, double radius, bool interior = false) const {
        AxisHit hit;
        for (const auto &[id, axis] : canvas_->plan.axes) {
            const auto local = point - xy(axis.start);
            const auto along = QPointF::dotProduct(local, xy(axis.dir));
            if (interior && (along <= 4 * tolerance || along >= axis.length - 4 * tolerance))
                continue;
            const auto station = std::clamp(along, 0., axis.length);
            const auto distance = QLineF(local, xy(axis.dir) * station).length();
            if (distance < radius) {
                hit = {id, station};
                radius = distance;
            }
        }
        return hit;
    }

    WallEndpoint snapAt(QPointF point) const {
        if (canvas_->graph) {
            const double radius = 10 / canvas_->scale();
            double best = radius;
            Id node{};
            for (const auto &[id, value] : graph().nodes)
                if (const auto *candidate = std::get_if<WallPointNode>(&value)) {
                    const auto distance = QLineF(point, xy(*candidate)).length();
                    if (distance < best) {
                        best = distance;
                        node = id;
                    }
                }
            if (node)
                return node;
            if (const auto hit = nearestAxis(point, radius, true); hit.wall)
                return WallTeeNode{hit.wall, hit.station};
        }
        return WallPointNode{point.x(), point.y()};
    }

    QPointF pointOf(const WallEndpoint &end) const {
        if (const auto *point = std::get_if<WallPointNode>(&end))
            return xy(*point);
        return endpointPoint(graph(), canvas_->plan, end);
    }

    void hover(QPointF point) {
        if (page() != PlanPage::Draw)
            return;
        const auto snapped = snapAt(point);
        const auto target = pointOf(snapped);
        canvas_->cursorPoint = target;
        canvas_->cursorSnapped = !std::holds_alternative<WallPointNode>(snapped);
        if (drawEndNext_)
            try {
                canvas_->draft = QLineF(pointOf(endpoint(start_)), target);
            } catch (const std::exception &) {
                canvas_->draft.reset();
            }
        canvas_->update();
    }

    void pick(QPointF point) {
        try {
            requireCurrent();
            switch (page()) {
            case PlanPage::Draw: {
                const bool pickingEnd = drawEndNext_;
                drawEndNext_ = false;
                configureEndpoint(pickingEnd ? end_ : start_, snapAt(point));
                drawEndNext_ = !pickingEnd;
                drawHint_->setText(drawEndNext_ ? "Click an end point." :
                                                 "Apply to create the wall, or pick a new start.");
                canvas_->draft.reset();
                schedule();
                break;
            }
            case PlanPage::Edit:
                if (!hasEditedWall() || editMode() == WallEdit::Slide) {
                    if (const auto hit = nearestAxis(point, 12 / canvas_->scale()); hit.wall)
                        choose(editWall_, hit.wall);
                } else if (editMode() == WallEdit::Move &&
                           std::holds_alternative<WallTeeNode>(graph().nodes.at(editedNode()))) {
                    const auto &tee = std::get<WallTeeNode>(graph().nodes.at(editedNode()));
                    const auto &axis = canvas_->plan.axes.at(tee.carrier);
                    setLength(editStation_, QPointF::dotProduct(point - xy(axis.start), xy(axis.dir)));
                } else {
                    setLength(editX_, point.x());
                    setLength(editY_, point.y());
                }
                break;
            case PlanPage::Opening:
                if (auto hit = nearestAxis(point, 12 / canvas_->scale()); hit.wall &&
                    !station_->isReadOnly() &&
                    (!selectedOpening() || selectedOpening()->wall == hit.wall)) {
                    choose(host_, hit.wall);
                    setLength(station_, hit.station);
                }
                break;
            case PlanPage::Driving:
                if (const auto hit = nearestAxis(point, 12 / canvas_->scale()); hit.wall)
                    choose(ruleWall_, hit.wall);
                break;
            }
        } catch (const std::exception &error) {
            feedback_->setText(wallError(error));
        }
    }

    Id draw(Document &candidate) {
        if (drawEndNext_)
            throw std::runtime_error("Click an end point, or edit its numeric fields.");
        const auto a = endpoint(start_), b = endpoint(end_);
        canvas_->draft = QLineF(pointOf(a), pointOf(b));
        return createWall(candidate, a, b, length(thickness_),
                          WallJustification(justification_->currentIndex()),
                          canvas_->graph ? graph().height : length(height_),
                          canvas_->graph ? graph().elevation : length(elevation_));
    }

    void requireCarrierUnlocked(Id node) const {
        if (const auto *tee = std::get_if<WallTeeNode>(&graph().nodes.at(node)))
            requireUnlocked(tee->carrier);
    }

    Id edit(Document &candidate) const {
        if (!hasEditedWall())
            throw std::runtime_error("Draw a wall before editing endpoints.");
        const Id wall = chosen(editWall_);
        requireUnlocked(wall);
        switch (editMode()) {
        case WallEdit::Move: {
            const auto id = editedNode();
            if (const auto *tee = std::get_if<WallTeeNode>(&graph().nodes.at(id))) {
                requireUnlocked(tee->carrier);
                moveWallNode(candidate, id, WallTeeNode{tee->carrier, length(editStation_)});
            } else
                moveWallNode(candidate, id, WallPointNode{length(editX_), length(editY_)});
            break;
        }
        case WallEdit::Detach:
            requireCarrierUnlocked(editedNode());
            detachWallEnd(candidate, wall, editEnd_->currentIndex() == 0,
                          {length(editX_), length(editY_)});
            break;
        case WallEdit::Slide: {
            const auto &divider = graph().walls.at(wall);
            requireCarrierUnlocked(divider.start);
            requireCarrierUnlocked(divider.end);
            slideWall(candidate, wall, length(slide_));
            break;
        }
        }
        return wall;
    }

    Id opening(Document &candidate) {
        if (!canvas_->graph)
            throw std::runtime_error("Draw a wall before placing an opening.");
        const Id root = chosen(placement_), wall = chosen(host_);
        if (!root)
            throw std::runtime_error(
                "Add an independent window or door with a cutting glue face first.");
        requireUnlocked(root);
        requireUnlocked(wall);
        if (selectedOpening() && openingMode_->currentIndex() != 0) {
            if (wallRuleForOpening(graph(), root))
                throw std::runtime_error("WALL_RULE_DRIVEN");
            if (openingMode_->currentIndex() == 1) {
                detachWallOpening(candidate, root);
                return root;
            }
            deleteWallOpening(candidate, root);
            return wall;
        }
        const bool door = kind_->currentIndex() == 1;
        const WallOpening value{wall, WallSide(side_->currentIndex()),
                                door ? WallOpeningKind::Door : WallOpeningKind::Window,
                                length(station_), door ? 0 : length(sill_), length(width_),
                                length(openingHeight_)};
        setWallOpening(candidate, root, value);
        return root;
    }

    void requireRuleUnlocked(Id key, const WallRule &rule) const {
        if (const auto *fixed = std::get_if<WallFixedOffset>(&rule)) {
            requireUnlocked(fixed->wall);
            requireUnlocked(key);
            if (fixed->anchor == WallRuleAnchor::Opening)
                requireUnlocked(fixed->driver);
        } else {
            const auto &spacing = std::get<WallEqualSpacing>(rule);
            requireUnlocked(spacing.wall);
            for (Id member : spacing.members)
                requireUnlocked(member);
        }
    }

    Id driving(Document &candidate) {
        const Id wall = chosen(ruleWall_), target = chosen(ruleTarget_);
        if (!wall)
            throw std::runtime_error("Draw a wall and place its openings to drive their positions.");
        if (ruleAction() == RuleAction::Release) {
            const auto key = target ? wallRuleForOpening(graph(), target) : std::nullopt;
            if (!key)
                throw std::runtime_error("Choose an opening with a driving link to release.");
            requireRuleUnlocked(*key, graph().rules.at(*key));
            releaseWallRule(candidate, *key);
            return target;
        }
        if (ruleAction() == RuleAction::Spacing) {
            std::vector<Id> members;
            for (int row = 0; row < ruleMembers_->count(); ++row) {
                const auto *item = ruleMembers_->item(row);
                if (item->checkState() == Qt::Checked)
                    members.push_back(item->data(Qt::UserRole).toULongLong());
            }
            if (members.size() < 2)
                throw std::runtime_error("WALL_RULE_MEMBERS");
            const Id key = members.front();
            const WallRule rule = WallEqualSpacing{wall, std::move(members),
                                                  length(ruleStartMargin_), length(ruleEndMargin_)};
            if (const auto existing = graph().rules.find(key); existing != graph().rules.end()) {
                if (!std::holds_alternative<WallEqualSpacing>(existing->second))
                    throw std::runtime_error("WALL_RULE_CONFLICT");
                requireRuleUnlocked(key, existing->second);
            }
            requireRuleUnlocked(key, rule);
            setWallRule(candidate, key, rule);
            return key;
        }
        if (!target)
            throw std::runtime_error("Choose an opening to drive.");
        const auto anchor = WallRuleAnchor(ruleAnchor_->currentIndex());
        const Id driver = anchor == WallRuleAnchor::Opening ? chosen(ruleDriver_) : 0;
        if (anchor == WallRuleAnchor::Opening && !driver)
            throw std::runtime_error("WALL_RULE_DRIVER");
        const WallRule rule = WallFixedOffset{wall, anchor, driver, length(ruleOffset_)};
        if (const auto existing = graph().rules.find(target); existing != graph().rules.end()) {
            if (!std::holds_alternative<WallFixedOffset>(existing->second))
                throw std::runtime_error("WALL_RULE_CONFLICT");
            requireRuleUnlocked(target, existing->second);
        }
        requireRuleUnlocked(target, rule);
        setWallRule(candidate, target, rule);
        return target;
    }

    void previewOpenings(const WallGraph &after) {
        if (canvas_->graph)
            for (const auto &[id, opening] : graph().openings)
                if (!after.openings.contains(id))
                    canvas_->removedOpenings.insert(id);
        for (const auto &[id, opening] : after.openings) {
            if (!canvas_->graph) {
                canvas_->openingPreviews.emplace(id, opening);
                continue;
            }
            const auto current = graph().openings.find(id);
            if (current == graph().openings.end() || current->second != opening)
                canvas_->openingPreviews.emplace(id, opening);
        }
    }

    QString drivingPreview(const WallGraph &after) const {
        switch (ruleAction()) {
        case RuleAction::Release: {
            const auto key = wallRuleForOpening(graph(), result_);
            if (const auto *spacing = std::get_if<WallEqualSpacing>(&graph().rules.at(*key)))
                return QString("Release the spacing link for all %1 openings and keep their positions.")
                    .arg(spacing->members.size());
            return "Release the offset link and keep the current opening position.";
        }
        case RuleAction::Fixed:
            return QString("Preview center station from wall start: %1.")
                .arg(metres(after.openings.at(result_).station));
        case RuleAction::Spacing: {
            const auto &rule = std::get<WallEqualSpacing>(after.rules.at(result_));
            const auto &first = after.openings.at(rule.members[0]);
            const auto &second = after.openings.at(rule.members[1]);
            const double gap = second.station - first.station - (first.width + second.width) / 2;
            return QString("Preview clear gap between openings: %1.").arg(metres(gap));
        }
        }
        return {};
    }

    void schedule() {
        if (fittingFields_ || !apply_)
            return;
        clearPreview();
        apply_->setEnabled(false);
        canvas_->update();
        validation_.start();
    }

    void clearPreview() {
        prepared_.reset();
        canvas_->preview = {};
        canvas_->openingPreviews.clear();
        canvas_->removedOpenings.clear();
        ruleSummary_->clear();
    }

    void rejectPreview(const std::exception &error) {
        validation_.stop();
        clearPreview();
        canvas_->draft.reset();
        canvas_->cursorPoint.reset();
        apply_->setEnabled(false);
        canvas_->update();
        feedback_->setText(wallError(error));
    }

    void validate() {
        validation_.stop();
        clearPreview();
        if (!drawEndNext_ || page() != PlanPage::Draw)
            canvas_->draft.reset();
        canvas_->selectedWall = page() == PlanPage::Edit ? chosen(editWall_)
                                : page() == PlanPage::Opening ? chosen(host_)
                                : page() == PlanPage::Driving ? chosen(ruleWall_) : 0;
        canvas_->selectedOpening = page() == PlanPage::Opening ? chosen(placement_)
                                   : page() == PlanPage::Driving && ruleAction() != RuleAction::Spacing
                                       ? chosen(ruleTarget_) : 0;
        try {
            requireCurrent();
            prepared_ = doc_.prepareEdit([this](Document &candidate) {
                switch (page()) {
                case PlanPage::Draw: result_ = draw(candidate); break;
                case PlanPage::Edit: result_ = edit(candidate); break;
                case PlanPage::Opening: result_ = opening(candidate); break;
                case PlanPage::Driving: result_ = driving(candidate); break;
                }
                if (candidate.revision() == revision_)
                    throw std::runtime_error("Change a value to preview the edit.");
            });
            checkViewLocks(prepared_->snapshot());
            const auto &after = *prepared_->snapshot().wallGraph();
            canvas_->preview = solveWallGraph(after);
            previewOpenings(after);
            if (page() == PlanPage::Driving)
                ruleSummary_->setText(drivingPreview(after));
            canvas_->draft.reset();
            feedback_->setText("Preview ready. Apply to update the model.");
        } catch (const std::exception &error) {
            clearPreview();
            feedback_->setText(wallError(error));
        }
        apply_->setEnabled(prepared_.has_value());
        canvas_->update();
    }

    void apply() {
        if (!prepared_)
            return;
        try {
            requireCurrent();
            doc_.applyPrepared(*prepared_);
            stamp_ = doc_.saveStamp();
            revision_ = doc_.revision();
            validation_.stop();
            apply_->setEnabled(false);
            clearPreview();
            canvas_->draft.reset();
            canvas_->cursorPoint.reset();
            drawEndNext_ = false;
            drawHint_->setText("Click a start point or enter both endpoints. Click near a wall "
                               "endpoint or axis to join it.");
            reload(result_);
            canvas_->update();
            published_(result_);
            feedback_->setText("Edit applied.");
        } catch (const std::exception &error) {
            rejectPreview(error);
        }
    }
};
} // namespace

QString Window::wallPlanBlocker() const {
    if (workspace_ != Workspace::Model || viewport_->selectionState().context() ||
        viewport_->componentScope() || doc_.componentDraft())
        return "Open the model root to edit connected walls.";
    if (fileOperation_)
        return "Wait for the current file operation to finish.";
    if (assistantFenced_ || (assistant_ && assistant_->uncertain()))
        return "Reconcile the assistant outcome before editing the wall plan.";
    if (viewport_->hasAssistantPreview() || viewport_->inspectionBusy())
        return "Finish or cancel the current viewport edit before opening Wall plan.";
    return {};
}

void Window::wallPlanDialog() {
    if (findChild<QDialog *>("wallPlanDialog"))
        return;
    if (const auto block = wallPlanBlocker(); !block.isEmpty()) {
        status_->setText(block);
        return;
    }
    WallPlanDialog dialog(this, doc_, viewport_->selectionState(), viewport_->selectedBody(),
                          [this] { return wallPlanBlocker(); },
                          [this](Id id) { viewport_->setSelection(id); });
    dialog.exec();
}
} // namespace sketchy
