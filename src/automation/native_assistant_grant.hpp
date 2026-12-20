#pragma once

#include "automation/assistant.hpp"
#include "automation/assistant_grant.hpp"
#include "automation/inspection.hpp"
#include "core/selection.hpp"

namespace sketchy::assistant_detail {

class NativeAssistantGrant {
  public:
    NativeAssistantGrant(const AssistantTask::Options &options, const Document &document,
                         const Selection *selection)
        : options_(options) {
        if (options.reportSelectionBound && selection && selection->belongsTo(document))
            reportSelection_ = *selection;
    }

    static void authorizeQuery(const NativeAssistantGrant *grant, const QJsonObject &request,
                               bool privateDraft) {
        const auto name = request["query"].toString();
        const bool allowed = grant && grant->compact()
                                 ? compactQueryAllowed(grant->options_, name) &&
                                       !request.contains("snapshotId")
                                 : name != clearanceInspectionQuery && !name.startsWith("catalog.") &&
                                       !name.startsWith("report.") &&
                                       !name.startsWith("component_parameters.");
        if (!allowed)
            throw InspectionError("UNSUPPORTED_CAPABILITY",
                                  "Inspection is outside the native assistant grant");
        if (name != "report.run")
            return;
        const auto report = request["request"].toObject();
        if (report.contains("architecture") || report["metrics"].toArray().contains("architecture"))
            throw InspectionError("UNSUPPORTED_CAPABILITY",
                                  "Architecture quantities are outside the native assistant grant");
        if (report["filters"].toObject()["selection"] == true &&
            (privateDraft || !grant->reportSelection_))
            throw InspectionError("UNSUPPORTED_CAPABILITY",
                                  "Quantities require a bound selection for this filter");
    }

    static const Selection *querySelection(const NativeAssistantGrant *grant,
                                           const QJsonObject &request, const Selection *live) {
        if (grant && grant->reportSelection_ && request["query"] == "report.run")
            return &*grant->reportSelection_;
        return live;
    }

    template <class Dispatch>
    static QJsonObject apply(NativeAssistantGrant *grant, const QJsonObject &request,
                             Dispatch dispatch) {
        const auto commands = request["commands"].toArray();
        const auto count = authorizeCommands(grant, commands);
        if (count == 0)
            return dispatch(request);
        if (count > 1 || (!grant->overrideAppend_.isEmpty() && request != grant->overrideAppend_))
            throw InspectionError("UNSUPPORTED_CAPABILITY",
                                  "A native assistant task may stage one placement override");
        try {
            auto result = dispatch(request);
            grant->overrideAppend_ = request;
            grant->overrideConfirmed_ = true;
            return result;
        } catch (const InspectionError &error) {
            if (error.code() == "LIMIT_EXCEEDED" && appendMayHaveAdvanced(request, dispatch))
                grant->overrideAppend_ = request;
            throw;
        } catch (const std::exception &) {
            if (appendMayHaveAdvanced(request, dispatch))
                grant->overrideAppend_ = request;
            throw;
        }
    }

    void releaseOverride(const QString &draft) {
        if (overrideConfirmed_ && overrideAppend_["transactionId"] == draft) {
            overrideAppend_ = {};
            overrideConfirmed_ = false;
        }
    }

    bool compact() const { return options_.toolMode == AssistantTask::ToolMode::CompactV1; }

  private:
    static int authorizeCommands(const NativeAssistantGrant *grant, const QJsonArray &commands,
                                 bool nested = false) {
        int overrides = 0;
        for (const auto &value : commands) {
            const auto command = value.toObject();
            const auto name = command["command"].toString();
            if (name.startsWith("catalog.") || name.startsWith("report.") ||
                (grant && !grant->options_.allowedCommands.contains(name)))
                throw InspectionError("UNSUPPORTED_CAPABILITY",
                                      "Modeling command is outside the native assistant grant");
            if (name.startsWith("component_parameter.")) {
                if (name != "component_parameter.override" || nested || !grant ||
                    !grant->compact() || !grant->options_.allowPlacementParameterOverrides)
                    throw InspectionError("UNSUPPORTED_CAPABILITY",
                                          "Placement override is outside the native assistant grant");
                ++overrides;
            }
            if (command.contains("commands"))
                overrides += authorizeCommands(grant, command["commands"].toArray(), true);
        }
        return overrides;
    }

    const AssistantTask::Options options_;
    std::optional<Selection> reportSelection_;
    QJsonObject overrideAppend_;
    bool overrideConfirmed_{};
};

inline InspectionError retiredNativeDraft(const InspectionError &error, const QString &draft,
                                         bool unsealed) {
    auto details = error.details();
    details["draftRetired"] = true;
    details["transactionId"] = draft;
    details["unsealedDraft"] = unsealed;
    return InspectionError(error.code(), error.what(), details);
}

} // namespace sketchy::assistant_detail
