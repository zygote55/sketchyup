#include "app/window.hpp"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <stdexcept>

namespace sketchy {
namespace {
QString shellArgument(QString value) {
    return "'" + value.replace("'", "'\\''") + "'";
}

QLabel *wrappedText(const QString &text) {
    auto *label = new QLabel(text);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}
} // namespace

void Window::stopMcpConnection() {
    mcpService_.reset();
    mcpDirectory_.reset();
    mcpScope_.reset();
    mcpThumbnails_ = false;
    mcpPropose_ = false;
    mcpStatus_->hide();
    mcpConnectionAction_->setText("Local &MCP Inspect or Propose…");
    if (auto *dialog = mcpDialog_.data()) {
        mcpDialog_.clear();
        dialog->reject();
    }
}

void Window::syncMcpConnection() {
    if ((mcpScope_ && !doc_.owns(*mcpScope_)) || (mcpService_ && !mcpService_->listening()))
        stopMcpConnection();
}

void Window::showMcpConnection() {
    syncMcpConnection();
    if (mcpDialog_) {
        mcpDialog_->raise();
        mcpDialog_->activateWindow();
        return;
    }

    auto *dialog = new QDialog(this);
    mcpDialog_ = dialog;
    mcpScope_ = doc_.saveStamp();
    dialog->setObjectName("mcpInspectDialog");
    dialog->setWindowTitle("Local MCP connection");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::finished, this, [this, dialog] {
        if (mcpDialog_ == dialog) {
            mcpDialog_.clear();
            if (!mcpService_)
                mcpScope_.reset();
        }
    });
    auto *layout = new QVBoxLayout(dialog);
    auto *pages = new QStackedWidget;
    layout->addWidget(pages);

    auto *consent = new QWidget;
    auto *consentLayout = new QVBoxLayout(consent);
    consentLayout->addWidget(wrappedText(
        "Grant local programs running under your Linux user account access to this window’s "
        "open model, including unsaved changes. SketchyUp opens a private socket for the client "
        "you start."));
    auto *profile = new QComboBox;
    profile->setObjectName("mcpConsentProfile");
    profile->setAccessibleName("Local MCP access");
    profile->addItems({"Inspect", "Propose"});
    consentLayout->addWidget(profile);
    auto *description = wrappedText("Inspect grants read-only model access.");
    consentLayout->addWidget(description);
    auto *images = new QCheckBox("Allow viewport &thumbnails");
    images->setObjectName("mcpInspectImages");
    images->setAccessibleDescription(
        "Share images of this model’s viewport when requested by a connected client.");
    consentLayout->addWidget(images);
    auto *error = wrappedText({});
    error->setObjectName("mcpInspectError");
    error->hide();
    consentLayout->addWidget(error);
    auto *consentButtons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto *start = consentButtons->addButton("&Start Inspect", QDialogButtonBox::ActionRole);
    start->setObjectName("mcpInspectStart");
    start->setAutoDefault(false);
    connect(profile, &QComboBox::currentIndexChanged, dialog, [description, start](int index) {
        description->setText(index == 0
            ? "Inspect grants read-only model access."
            : "Propose lets a client prepare modeling edits, including wall moves, opening changes, and placement distribution. Review "
              "each sealed proposal in the Assistant panel and choose whether to apply it.");
        start->setText(index == 0 ? "&Start Inspect" : "&Start Propose");
    });
    auto *cancel = consentButtons->button(QDialogButtonBox::Cancel);
    cancel->setDefault(true);
    consentLayout->addWidget(consentButtons);
    connect(consentButtons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    pages->addWidget(consent);

    auto *active = new QWidget;
    auto *activeLayout = new QVBoxLayout(active);
    auto *state = wrappedText({});
    state->setObjectName("mcpInspectGrant");
    activeLayout->addWidget(state);
    activeLayout->addWidget(wrappedText(
        "Use this command for your MCP client’s stdio connection. Programs running under your "
        "Linux user account can use this socket while the connection is active."));
    auto *command = new QLineEdit;
    command->setObjectName("mcpInspectCommand");
    command->setAccessibleName("MCP client bridge command");
    command->setReadOnly(true);
    activeLayout->addWidget(command);
    auto *activeButtons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *copy = activeButtons->addButton("&Copy command", QDialogButtonBox::ActionRole);
    copy->setObjectName("mcpInspectCopy");
    auto *revoke = activeButtons->addButton("&Revoke access", QDialogButtonBox::ActionRole);
    revoke->setObjectName("mcpInspectRevoke");
    revoke->setAutoDefault(false);
    auto *close = activeButtons->button(QDialogButtonBox::Close);
    activeLayout->addWidget(activeButtons);
    connect(activeButtons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(copy, &QPushButton::clicked, dialog, [command] {
        QApplication::clipboard()->setText(command->text());
    });
    connect(revoke, &QPushButton::clicked, dialog, [this] {
        stopMcpConnection();
        assistant_->refresh();
        status_->setText("Local MCP access revoked.");
    });
    pages->addWidget(active);

    const auto showActive = [this, pages, active, state, command, close] {
        state->setText((mcpPropose_ ? QString("Propose") : QString("Inspect")) +
                       (mcpThumbnails_ ? " is active. Viewport thumbnails are allowed."
                                       : " is active. Viewport thumbnails are off."));
        const QFileInfo cli(QCoreApplication::applicationDirPath() + "/sketchyup-cli");
        const auto executable = cli.isExecutable() ? shellArgument(cli.absoluteFilePath())
                                                   : QString("sketchyup-cli");
        command->setText(executable + " --mcp-connect " +
                         shellArgument(mcpDirectory_->filePath("mcp")));
        pages->setCurrentWidget(active);
        close->setDefault(true);
        close->setFocus();
    };

    connect(start, &QPushButton::clicked, dialog, [this, profile, images, error, showActive] {
        try {
            if (!mcpScope_ || !doc_.owns(*mcpScope_) || fileOperation_ ||
                replacingDocument_ || closePending_)
                throw std::runtime_error("The current model is unavailable. Try again when ready.");
            const bool propose = profile->currentIndex() == 1;
            if (propose && assistant_->uncertain())
                throw std::runtime_error("Reconcile the assistant outcome before starting Propose.");
            // Keep the generated endpoint short enough for a Linux filesystem socket even
            // when the user’s home or TMPDIR path is long. QTemporaryDir creates it privately.
            auto directory = std::make_unique<QTemporaryDir>("/tmp/sketchyup-inspect-XXXXXX");
            if (!directory->isValid())
                throw std::runtime_error("Cannot create a private directory for Local MCP.");
            const bool allowThumbnails = images->isChecked();
            auto service = propose
                ? std::make_unique<NativeMcpService>(*viewport_, directory->filePath("mcp"),
                                                    allowThumbnails, assistant_->proposalService())
                : std::make_unique<NativeMcpService>(*viewport_, directory->filePath("mcp"),
                                                    allowThumbnails);
            if (!service->listening())
                throw std::runtime_error("Cannot start the Local MCP listener.");
            if (propose) {
                service->setProposalChanged([this] {
                    if (assistant_->uncertain())
                        assistantFence(true);
                    // Socket dispatch keeps its service and client alive until the reply unwinds.
                    QTimer::singleShot(0, assistant_, &AssistantPanel::refreshProposalReview);
                });
            }
            mcpDirectory_ = std::move(directory);
            mcpService_ = std::move(service);
            mcpThumbnails_ = allowThumbnails;
            mcpPropose_ = propose;
        } catch (const std::exception &e) {
            error->setText(QString::fromUtf8(e.what()));
            error->show();
            return;
        }
        mcpStatus_->setText(mcpPropose_ ? "MCP Propose active" : "MCP Inspect active");
        mcpStatus_->show();
        mcpConnectionAction_->setText(mcpPropose_ ? "Local &MCP Propose (active)…"
                                                 : "Local &MCP Inspect (active)…");
        showActive();
    });

    dialog->resize(500, dialog->sizeHint().height());
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
    if (mcpService_)
        showActive();
    else
        cancel->setFocus();
}
} // namespace sketchy
