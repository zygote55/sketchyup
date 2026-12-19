#pragma once
// R101.a (ADR 0175 §1–§4): the report engine. A report is a pure function of its request and the
// materialized document at one revision; it never mutates the document and keeps no state.
#include "core/model.hpp"
#include "core/wall_rooms.hpp"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace sketchy {

enum class ReportGroup { None, Kind, Tag, Material, Definition };
enum class ReportVisibility { All, Visible };

// Architectural quantities describe the authored plan. General body filters and grouping apply
// to the legacy metrics only. An omitted binding includes all records of that kind.
struct ReportArchitectureRequest {
    std::optional<std::set<std::string>> rooms;
    std::optional<std::set<Id>> walls, openings;
};

// The request object of ADR 0175 §1. `volumes` also emits the invalid table (§1, §6.1).
struct ReportRequest {
    bool counts{true}, areas{true}, volumes{true};
    ReportGroup groupBy{ReportGroup::None};
    ReportVisibility visibility{ReportVisibility::All};
    // Tag IDs (a folder includes every descendant tag), material IDs (areas rows only) and
    // definition IDs. Each ID must exist; the caller checks that.
    std::set<Id> tags, materials, definitions;
    // The session's current selection. Applied only when runReport receives its bodies.
    bool selection{};
    // Decimal places for the output (§3): empty means the document's displayPrecision.
    std::optional<int> precision;
    std::optional<ReportArchitectureRequest> architecture;
};

// Every group row has a `key` (the decimal ID for a tag, material or definition group, or a fixed
// label such as All, a kind or untagged) and a `name` (the display name, which is the key for a
// label group). ADR 0175 §6.1 puts the name in the CSV group column.
struct ReportCountRow {
    std::string key, name;
    std::size_t contexts{}, instances{}, definitions{};
};

// Areas in square metres (the internal unit; §3 converts at output). Material 0 is "no material".
struct ReportAreaRow {
    std::string key, name;
    Id material{};
    double area{};
};

// Volumes in cubic metres: known volume only (§2.4). `unvalidated` counts the contexts of the group
// that are not known volumes.
struct ReportVolumeRow {
    std::string key, name;
    double volume{};
    std::size_t unvalidated{};
};

// R101.e1 (UX_DESIGN §19.4, owner choice 3): the bodies behind each status, so the panel can select
// them. At most this many body IDs per status, the lowest IDs first.
inline constexpr std::size_t reportInvalidBodyLimit = 64;

struct ReportInvalidRow {
    std::string status;
    std::size_t contexts{};
    std::vector<Id> bodies; // The first reportInvalidBodyLimit bodies with this status, by ID.
    bool truncated{};       // More bodies have this status than `bodies` lists.
};

struct ReportTerrainRow {
    Id terrain{};
    std::string name;
    std::size_t contexts{}, triangles{};
    double area{};
};

// Lengths, areas and volumes use internal metre-based units.
struct ReportRoomRow {
    std::string id, name;
    double level{}, netArea{};
    std::set<Id> wallIds, openingIds;
};

struct ReportWallRow {
    Id id{};
    std::string name;
    double axisLength{}, netVolume{};
    std::size_t openingCount{};
};

struct ReportOpeningRow {
    Id id{}, wall{};
    WallOpeningKind kind{};
    WallSide side{};
    double width{}, height{}, sill{}, station{};
    std::vector<std::string> roomIds;
};

enum class ReportBindingKind { Room, Wall, Opening };

struct ReportBindingWarning {
    ReportBindingKind kind{};
    std::string id;
};

struct ReportArchitecture {
    std::vector<ReportRoomRow> rooms;
    std::vector<ReportWallRow> walls;
    std::vector<ReportOpeningRow> openings;
    std::vector<ReportBindingWarning> warnings;
    std::vector<WallRoomDiagnostic> roomDiagnostics;
};

// The four tables of §1 and the terrain table of §2.5, plus the stamp (§4) and the applied request.
struct ReportResult {
    std::string documentId;
    std::uint64_t revision{};
    ReportRequest request;
    int precision{};
    std::vector<ReportCountRow> counts;
    std::vector<ReportAreaRow> areas;
    std::vector<ReportVolumeRow> volumes;
    std::vector<ReportInvalidRow> invalid;
    std::vector<ReportTerrainRow> terrain;
    std::size_t sheets{}, views{}, items{};
    std::optional<ReportArchitecture> architecture;
};

// R101.e1 (ADR 0175 §5, §12): the optional progress and cancel of a run. A run with no hooks is the
// same pass, with the same result.
struct ReportHooks {
    // Set from another thread to stop the run. Checked before each body record and once more at the
    // end, including after architecture quantities; a set flag throws ReportCancelled and no
    // result is returned.
    const std::atomic<bool> *cancel{};
    // Called on the calling thread after each body record: the records visited so far and the
    // document's record count.
    std::function<void(std::size_t done, std::size_t total)> progress;
};

// Thrown by runReport when ReportHooks::cancel was set during the run.
class ReportCancelled : public std::runtime_error {
  public:
    ReportCancelled() : std::runtime_error("The report was cancelled") {}
};

// `selectedBodies` is the session's selection expanded to bodies; it is required when
// request.selection is set and ignored otherwise. Throws std::invalid_argument for a request the
// caller must not have made (no metric, or a selection without editor state).
ReportResult runReport(const Document &doc, const ReportRequest &request,
                       const std::set<Id> *selectedBodies = nullptr, const ReportHooks &hooks = {});

} // namespace sketchy
