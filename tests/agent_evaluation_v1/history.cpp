#include "automation/transaction_coordinator.hpp"
#include "io/document_io.hpp"
#include <QCoreApplication>
#include <iostream>
#include <stdexcept>

int main(int argc, char **argv) {
    const QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() != 5)
        return 2;
    try {
        auto base = sketchy::loadDocument(args[1]);
        sketchy::TransactionCoordinator::Options options;
        options.mode = sketchy::TransactionCoordinator::OpenMode::RecoverLatest;
        sketchy::TransactionCoordinator coordinator(std::move(base), args[2], options);
        coordinator.edit([&](sketchy::Document &doc) {
            const auto history = doc.history();
            if (history.total != 1 || history.position != 1)
                throw std::runtime_error("Expected exactly one recovered undo entry");
            const auto revision = doc.revision();
            doc.navigateHistory(0, revision);
            if (doc.revision() != revision + 1 || doc.history().position != 0)
                throw std::runtime_error("Undo did not move exactly one entry");
            sketchy::saveDocument(doc, args[3]);
            doc.navigateHistory(1, revision + 1);
            if (doc.revision() != revision + 2 || doc.history().position != 1)
                throw std::runtime_error("Redo did not move exactly one entry");
            sketchy::saveDocument(doc, args[4]);
        });
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
