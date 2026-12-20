#pragma once
// Data files: the two import formats of v3.51 (KIN_FILE.CPP) and a plain
// two-column file for saving and reopening the data table.

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/models.hpp"

namespace kin {

// ---- Spreadsheet file (Lotus 1-2-3 / Quattro Pro "print to file") ---------
//
//   S=NS
//   #     S1   S2   S3 ...
//   RN1   v11  v12  v13 ...
//   RN2   v21  v22  v23 ...
//   #
//
// Numeric tokens must be complete. Quoted numbers and RN/run labels are
// accepted. Values may be separated by spaces, commas or tabs. A
// velocity of -1 (any negative value in v3.51) marks a missing measurement.
struct SpreadsheetRun {
    int number = 0;         // the number on its line; in a table of runs, 1, 2, ... in order
    std::vector<double> y;  // one per substrate column; NaN for an empty cell
    std::string name;       // the run's heading in a table of runs, if any
    std::optional<double> level{};
    std::optional<int> sourceNumber{};
};

enum class MissingValues { Blanks, MinusOne, Negative };

struct SpreadsheetFile {
    std::vector<double> x;  // substrate concentrations (column headings)
    std::vector<SpreadsheetRun> runs;
    std::string levelName{};
    bool explicitLevels = false;

    // The first run with that number, or null.
    const SpreadsheetRun* find_run(int number) const;
    // Modern tables keep all signed values. The two legacy conventions
    // remain available for old spreadsheets and the classic interface.
    std::vector<Point> points(const SpreadsheetRun& run, MissingValues missing = MissingValues::Blanks) const;
    std::vector<Point> points(const SpreadsheetRun& run, bool negativeIsMissing) const {
        return points(run, negativeIsMissing ? MissingValues::Negative : MissingValues::MinusOne);
    }
    // One column of rates, preserving blank cells for the editor.
    std::vector<Point> table_rows() const;
};

struct SpreadsheetParse {
    std::optional<SpreadsheetFile> file;
    std::string error;
    bool tryRows = false;  // no X column, as in a table with named rows
};
SpreadsheetParse parse_spreadsheet(std::string_view text);

// ---- Table of runs (a spreadsheet saved as CSV or text) -------------------
//
//   [S],  Run 1,  Run 2, ...
//   0.5,  0.474,  0.727
//   1,    1.464,  1.870
//   ...
//
// One run per column: the first column holds the concentrations and each
// further column a run's velocities. With runsInRows the table is read the
// other way round: the first row holds the concentrations and each further
// row a run, its name in the first cell. Cells are separated as in
// parse_xy_table. A heading row (column) names the runs, which are numbered
// 1, 2, ... in order. A blank or NA is missing. Other invalid data cells
// stop the import with their original line and column numbers.
SpreadsheetParse parse_run_table(std::string_view text, bool runsInRows = false);

// Whether the text is in v3.51's spreadsheet format (a line "S=n"), rather
// than a table of runs.
bool is_v351_spreadsheet(std::string_view text);

// What a run's heading says it was measured at, when the runs differ in a
// second concentration (an inhibitor's, say): a number alone ("5"), or a
// name, '=' and a number ("[I] = 5", "[I]=5 uM": a unit after the number and
// a space is retained, but "5uM" is not a number). Nothing for a heading such
// as "Run 2" or "WT".
struct HeadingLevel {
    std::string name;  // "[I]"; empty for a number alone
    double value = 0.0;
    std::string unit{};
};
std::optional<HeadingLevel> level_from_heading(std::string_view heading);

// A table of runs, as parse_run_table reads it, for saving as a CSV file: a
// heading row with the runs' names, then the concentrations in the first
// column and each run's values in its own column. Runs measured at
// different concentrations, or with replicates, get as many rows for a
// concentration as the run with most points there; the other cells are
// left empty. Points without both numbers are left out.
struct NamedPoints {
    std::string name;
    std::vector<Point> points;
    std::optional<double> level{};
    std::optional<int> sourceNumber{};
};
std::string format_run_table(const std::vector<NamedPoints>& runs, std::string_view xHeading,
                             std::string_view levelName = {});

// ---- MPA file (MicroPlate Analysis program) -------------------------------
//
// Three header lines, then one "cell, slope" record per line. Dataset k
// (1-based) is the block of `count` records starting at record
// (k - 1) * count. Only velocities are read; X values come from the table.
struct MpaParse {
    std::vector<double> y;  // empty when error is set
    std::string error;
};
// A record without a number after its comma, or with a negative one, is an
// error, as is a dataset that runs past the end of the file.
MpaParse parse_mpa_dataset(std::string_view text, int dataset, int count);
// The number of whole datasets after the header (blank lines count as records).
int mpa_dataset_count(std::string_view text, int count);

// ---- Two-column data file --------------------------------------------------
// Comma, semicolon, tab or space separated. Blank cells are NaN. Returns
// no rows on bad input or multiple runs. Use parse_run_table for diagnostics.
std::vector<Point> parse_xy_table(std::string_view text);
// Quoted headings, then "x,y" lines with as many digits as read back the same
// number (10 at least); a value that is not finite is written as an empty cell.
std::string format_xy_table(const std::vector<Point>& rows, std::string_view xName,
                            std::string_view yName);

// ---- File helpers -----------------------------------------------------------
// The file's bytes as they are (binary: line ends and any BOM are kept).
std::optional<std::string> read_text_file(const std::filesystem::path& path);
// Replaces the file, or appends to it; false if it can't be opened or written.
// Create only if absent, using an exclusive open at the time of writing.
bool create_text_file(const std::filesystem::path& path, std::string_view text);
bool write_text_file(const std::filesystem::path& path, std::string_view text, bool append);

namespace detail {
// Separate the clock from the operation so collisions can be tested deterministically.
bool replace_text_file(const std::filesystem::path& path, std::string_view text, long long stamp);
}  // namespace detail

}  // namespace kin
