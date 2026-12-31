#pragma once
// Session state shared by the modern interface (App) and the classic one:
// the data table, the imported file, batch results and report settings.

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/batch.hpp"
#include "core/import.hpp"
#include "core/report.hpp"

namespace app {

// One row of the data table, kept as text so that blanks and partly typed
// numbers behave naturally while editing.
struct DataRow {
    std::string x;
    std::string y;
    bool operator==(const DataRow&) const = default;
};

// One run of an analysis in the modern interface: its data table and its
// fit. An analysis holds one or more runs, one of them shown at a time.
// While a run is shown, App works on copies of its rows, source and results;
// App::commit_run() copies them back.
struct Run {
    std::string name;                       // "Run 1", or the heading it had in a file
    std::vector<DataRow> rows;
    std::string source = "Entered by hand";  // where its data came from
    std::optional<kin::Analysis> analysis;   // its results; none while the runs' joint fit is shown
    bool stale = false;                      // the equation or settings changed since the fit
    std::string error;                       // why its last fit failed
    std::string level;                       // the second concentration it was measured at, as typed
    std::optional<int> sourceNumber{};         // run number from the imported spreadsheet
    // The publication its data are from, ending in its link, and the data and
    // level as they came from it. App::citation() gives it while they are the same.
    std::string citation{};
    std::vector<kin::Point> cited{};
    std::optional<double> citedLevel{};
};

// The classic interface's imported file (v3.51's spreadsheet or MPA file,
// processed run by run). The modern interface reads files into runs.
enum class ImportType { None, Spreadsheet, Mpa };

struct ImportState {
    ImportType type = ImportType::None;
    std::filesystem::path path;
    std::optional<kin::SpreadsheetFile> sheet;  // the runs of a Spreadsheet import
    // A table of runs (a spreadsheet saved as CSV or text, rather than in
    // v3.51's print-to-file format) and its text. Set by App::import_spreadsheet
    // but not read at present: the modern interface re-reads its own copy
    // (App::runsText_).
    bool table = false;
    bool runsInRows = false;
    std::string tableText;
    std::string mpaText;       // the whole MPA file, parsed a dataset at a time
    int mpaCount = 8;          // velocities per MPA dataset (saved in the settings)
    int selectedRun = 1;       // spreadsheet run number or MPA dataset number
    // v3.51's rule that any negative value is missing; otherwise only -1 is.
    // The modern interface's imports use it too (saved in the settings).
    bool negativeIsMissing = true;
};

// The classic interface's fits of the imported file's runs, one item each.
struct BatchState {
    std::vector<kin::BatchItem> items;
    int firstRun = 1;
    bool writeReports = false;
    int selected = -1;         // item shown in the results tabs
    std::string status;        // the summary line of the last batch
};

struct ReportState {
    kin::ReportOptions options;
    std::filesystem::path file;  // output file for "Write report"
    bool exclusiveCreate = false;  // destination was absent when selected
    bool newFile = true;         // next write starts the file afresh (truncates it)
    int nextNumber = 1;          // the next report's sequential number
    std::string status;          // the last report action, shown on the Report tab
};

}  // namespace app
