// Tests for core/import: spreadsheet ("S=n" print-to-file) and MPA files,
// the two-column data table, and the file helpers. Every file is written by
// hand here, including malformed ones, so the expected values are known.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

#include "core/import.hpp"
#include "core/models.hpp"

#include "check.hpp"
#include "helpers.hpp"

namespace {

using namespace kin;

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

const std::string kBadFormat =
    "Incorrect file format: expected 'S=<number of columns>' followed by '#' and the substrate values.";

std::string spreadsheet_error(const std::string& text) {
    const auto p = parse_spreadsheet(text);
    return p.file ? std::string("(parsed)") : p.error;
}

bool same(double a, double b) { return (std::isnan(a) && std::isnan(b)) || a == b; }

bool same_points(const std::vector<Point>& got, const std::vector<Point>& want) {
    if (got.size() != want.size()) return false;
    for (size_t i = 0; i < got.size(); ++i)
        if (!same(got[i].x, want[i].x) || !same(got[i].y, want[i].y)) return false;
    return true;
}

// Scratch folder relative to the working directory (the build folder under
// ctest); removed again by each test that uses it.
const std::filesystem::path kTmp = std::filesystem::path("test_tmp") / "import_c";

void clean_tmp() {
    std::error_code ec;
    std::filesystem::remove_all(kTmp, ec);
    // Remove test_tmp too if nothing else is in it (remove_all, because a
    // plain remove of a directory fails under Node.js on Windows).
    if (std::filesystem::is_empty(kTmp.parent_path(), ec) && !ec) std::filesystem::remove_all(kTmp.parent_path(), ec);
}

// Three header lines, then "cell, slope" records.
const std::string kMpa =
    "MicroPlate Analysis\r\n"
    "Plate 7\r\n"
    "cell, slope\r\n"
    "1, 10.5\r\n"
    "2, 9.25\r\n"
    "3,8\r\n"
    "4,\t7.125 mOD/min\r\n"
    "5, 6.5\r\n"
    "6, .75\r\n"
    "7, 5\r\n";

}  // namespace

// ---------------------------------------------------------------------------
// Spreadsheet files

TEST_CASE(import_spreadsheet_layout, "import: spreadsheet with quotes, commas, tabs, CRLF and letters") {
    const std::string text =
        "\"Kinetics export\"\r\n"
        "\"S=3\"\r\n"
        "\"#\",0.5,\t1,2\r\n"
        "RN7\t.5, 0.8 ,9e-1\r\n"
        "\"run 8\",-1,1.25,-0.5\r\n"
        "#\r\n"
        "99 1 2 3\r\n";  // after the closing '#': ignored
    const auto p = parse_spreadsheet(text);
    CHECK(p.file.has_value() && p.error.empty());
    if (!p.file) return;
    const auto& f = *p.file;
    CHECK(f.x == std::vector<double>({0.5, 1, 2}));
    CHECK(f.runs.size() == 2);
    if (f.runs.size() != 2) return;
    CHECK(f.runs[0].number == 7 && f.runs[0].y == std::vector<double>({0.5, 0.8, 0.9}));
    CHECK(f.runs[1].number == 8 && f.runs[1].y == std::vector<double>({-1, 1.25, -0.5}));
    CHECK(f.find_run(7) == &f.runs[0]);
    CHECK(f.find_run(8) == &f.runs[1]);
    CHECK(f.find_run(99) == nullptr);
    // v3.51: any negative value is missing; otherwise only -1 is.
    CHECK(same_points(f.points(f.runs[1], true), {{1, 1.25}}));
    CHECK(same_points(f.points(f.runs[1], false), {{1, 1.25}, {2, -0.5}}));
    CHECK(same_points(f.points(f.runs[0], true), {{0.5, 0.5}, {1, 0.8}, {2, 0.9}}));
}

TEST_CASE(import_spreadsheet_hash_ends_number, "import: spreadsheet numbers end at '#'") {
    const auto p = parse_spreadsheet("s=2\n#1 2\n9 0.1 0.2#");
    CHECK(p.file && p.file->x == std::vector<double>({1, 2}));
    CHECK(p.file && p.file->runs.size() == 1 && p.file->runs[0].number == 9 &&
          p.file->runs[0].y == std::vector<double>({0.1, 0.2}));
}

TEST_CASE(import_spreadsheet_example, "import: the spreadsheet example file") {
    const auto text = read_text_file(test::kExamples / "file_formats/spreadsheet_runs.txt");
    CHECK(text.has_value());
    if (!text) return;
    const auto p = parse_spreadsheet(*text);
    CHECK(p.file.has_value());
    if (!p.file) return;
    CHECK(p.file->x == std::vector<double>({0.5, 1, 2, 3, 4, 6, 8, 12}));
    CHECK(p.file->runs.size() == 4);
    if (p.file->runs.size() != 4) return;
    for (int i = 0; i < 4; ++i) CHECK(p.file->runs[static_cast<size_t>(i)].number == i + 1);
    CHECK(p.file->runs[0].y == std::vector<double>({0.474, 1.464, 3.862, 5.902, 7.492, 9.122, 10.080, 11.354}));
    CHECK(p.file->runs[3].y.back() == 10.031);
    const auto run3 = p.file->points(*p.file->find_run(3), true);
    CHECK(run3.size() == 7 && run3[1].x == 1 && run3[2].x == 3 && run3[2].y == 5.913);
}

TEST_CASE(import_spreadsheet_errors, "import: spreadsheet format errors") {
    CHECK(spreadsheet_error("") == kBadFormat);
    CHECK(spreadsheet_error("no header here") == kBadFormat);      // no 's'
    CHECK(spreadsheet_error("Results 3\n# 1 2 3\n") == kBadFormat);  // 's' but no '='
    CHECK(spreadsheet_error("S=") == kBadFormat);                  // no column count
    CHECK(spreadsheet_error("S=#\n1 2") == kBadFormat);
    CHECK(spreadsheet_error("S=0\n#\n1\n#") == kBadFormat);
    CHECK(spreadsheet_error("S=-2\n# 1 2\n1 3 4\n#") == kBadFormat);
    CHECK(spreadsheet_error("S=2\n1 2\n3 4 5\n") == kBadFormat);  // no '#'
    CHECK(spreadsheet_error("S=3\n# 1 2\n") == "The file declares S=3 but lists only 2 substrate values.");
    CHECK(spreadsheet_error("S=3\n# 1 # 2 3\n") == "The file declares S=3 but lists only 1 substrate values.");
    CHECK(spreadsheet_error("S=2\n# 1 2\n#\n") == "The file contains no runs.");
    CHECK(spreadsheet_error("S=2\n# 1 2\n") == "The file contains no runs.");
    CHECK(spreadsheet_error("S=3\n# 1 2 3\n7 0.5 0.6\n") == "Run #7 has fewer than 3 values.");
    CHECK(spreadsheet_error("S=3\n# 1 2 3\n7 0.5 0.6 0.7\n8 0.5 #\n") == "Run #8 has fewer than 3 values.");
}

TEST_CASE(import_spreadsheet_points, "import: run points stop at the shorter of the X and Y lists") {
    SpreadsheetFile f;
    f.x = {1, 2, 3};
    SpreadsheetRun shortRun{1, {0.5, -1}, {}};
    SpreadsheetRun longRun{2, {0.5, 0.6, 0.7, 0.8}, {}};
    CHECK(same_points(f.points(shortRun, false), {{1, 0.5}}));
    CHECK(same_points(f.points(longRun, true), {{1, 0.5}, {2, 0.6}, {3, 0.7}}));
    CHECK(f.find_run(1) == nullptr);  // runs not added to the file
}

// ---------------------------------------------------------------------------
// MPA files

TEST_CASE(import_mpa_datasets, "import: MPA datasets are consecutive blocks of records") {
    CHECK(mpa_dataset_count(kMpa, 3) == 2);  // 7 records: two full blocks of 3
    CHECK(mpa_dataset_count(kMpa, 7) == 1);
    CHECK(mpa_dataset_count(kMpa, 8) == 0);
    CHECK(mpa_dataset_count(kMpa, 1) == 7);
    CHECK(mpa_dataset_count(kMpa, 0) == 0);
    CHECK(mpa_dataset_count("a\nb\nc\n", 1) == 0);  // header only
    CHECK(mpa_dataset_count("a\nb\n", 1) == 0);
    CHECK(mpa_dataset_count("", 1) == 0);
    // A missing final line break does not change the count; a blank last line is dropped.
    CHECK(mpa_dataset_count("a\nb\nc\n1, 2\n2, 3", 1) == 2);
    CHECK(mpa_dataset_count("a\nb\nc\n1, 2\n2, 3\n", 1) == 2);

    const auto d1 = parse_mpa_dataset(kMpa, 1, 3);
    CHECK(d1.error.empty() && d1.y == std::vector<double>({10.5, 9.25, 8}));
    const auto d2 = parse_mpa_dataset(kMpa, 2, 3);
    CHECK(d2.error.empty() && d2.y == std::vector<double>({7.125, 6.5, 0.75}));
    const auto all = parse_mpa_dataset(kMpa, 1, 7);
    CHECK(all.error.empty() && all.y.size() == 7 && all.y[6] == 5);
}

TEST_CASE(import_mpa_errors, "import: MPA errors name the line and the count read") {
    CHECK(parse_mpa_dataset(kMpa, 0, 3).error == "The dataset number and the number of velocities must be at least 1.");
    CHECK(parse_mpa_dataset(kMpa, 1, 0).error == "The dataset number and the number of velocities must be at least 1.");
    auto e3 = parse_mpa_dataset(kMpa, 3, 3);
    CHECK(e3.error == "End of file: dataset 3 has only 1 of 3 velocities." && e3.y.empty());
    CHECK(parse_mpa_dataset(kMpa, 4, 3).error == "End of file: dataset 4 has only 0 of 3 velocities.");

    const std::string head = "h1\nh2\nh3\n1, 4\n";
    const std::string tail = "3, 2\n";
    // Line 5 (the second record) in several broken forms.
    for (const char* bad : {"2 3.5\n", "2, n/a\n", "2, #\n", "2, -0.5\n", "\n"}) {
        const auto r = parse_mpa_dataset(head + bad + tail, 1, 3);
        CHECK(r.error == "Line 5 has no 'cell, velocity' record: dataset 1 has only 1 of 3 velocities.");
        CHECK(r.y.empty());
    }
    // Zero is a valid velocity.
    const auto zero = parse_mpa_dataset(head + "2, 0\n" + tail, 1, 3);
    CHECK(zero.error.empty() && zero.y == std::vector<double>({4, 0, 2}));
}

TEST_CASE(import_mpa_example, "import: the MPA example file") {
    const auto text = read_text_file(test::kExamples / "file_formats/mpa_plate.txt");
    CHECK(text.has_value());
    if (!text) return;
    CHECK(mpa_dataset_count(*text, 8) == 2);
    const auto d1 = parse_mpa_dataset(*text, 1, 8);
    CHECK(d1.error.empty() &&
          d1.y == std::vector<double>({19.901, 17.738, 15.116, 13.420, 9.748, 6.761, 4.364, 2.220}));
    const auto d2 = parse_mpa_dataset(*text, 2, 8);
    CHECK(d2.error.empty() && d2.y.size() == 8 && d2.y[7] == 2.836);
}

// ---------------------------------------------------------------------------
// Two-column tables

TEST_CASE(import_xy_table, "import: two-column table separators, headings and blank cells") {
    const std::string text =
        "\"[S]\",\"v\"\r\n"  // heading
        "1,2\r\n"
        "\"3\" , \"4.5\"\n"   // quoted, spaces around
        "5;6\n"
        "7\t8\n"
        "9 10\n"
        "  11   12  \n"       // runs of spaces
        "13,\n"               // missing v
        ",14\n"               // missing [S]
        ",\n"                 // both missing: skipped
        "\"\",15\n"           // quoted blank [S]
        "  ;15.5\n"            // blank (spaces) [S]
        "22,23\n"
        "2.5e-1,-0.5\n"
        "\n"
        "   \n";
    const std::vector<Point> want = {{1, 2},       {3, 4.5},    {5, 6},  {7, 8},  {9, 10},   {11, 12},
                                     {13, kNaN},  {kNaN, 14},  {kNaN, 15}, {kNaN, 15.5}, {22, 23}, {0.25, -0.5}};
    const auto rows = parse_xy_table(text);
    CHECK(same_points(rows, want));
    CHECK(parse_xy_table("").empty());
    CHECK(parse_xy_table("x y\nnone here\n").empty());
}

TEST_CASE(import_checked, "import: invalid cells reject the table with the original row and column") {
    for (const auto* bad : {"2,4.4805?", "2,xyz", "1e400,19", "20.5abc,21", "abc,17", "oops,text"}) {
        const std::string text = std::string("X,Y\n1,1\n\n") + bad + "\n3,6\n";
        const auto result = parse_run_table(text);
        CHECK(!result.file && !result.tryRows && result.error.find("row 4, column") != std::string::npos);
        CHECK(parse_xy_table(text).empty());
    }
    const auto first = parse_run_table("X,Y\noops,5\n2,6\n");
    CHECK(!first.file && !first.tryRows && first.error.find("row 2, column 1") != std::string::npos);
    const auto across = parse_run_table(",1,2,3\nA,4,5,6\nB,7,8,9\n");
    CHECK(!across.file && across.tryRows);
    CHECK(!parse_run_table("Run,1,2,3\n").file);
    const auto rows = parse_run_table("Run,1,2,3\n\nA,3,4?,5\nB,1,2,3\n", true);
    CHECK(!rows.file && rows.error.find("row 3, column 3") != std::string::npos);
    CHECK(parse_xy_table("X,A,B\n1,2,3\n").empty());
    const auto data = parse_run_table("X,A,B\n0,-2,3\n1,-1,4\n2,0,\n");
    CHECK(data.file.has_value());
    if (!data.file) return;
    const auto& f = *data.file;
    CHECK(same_points(f.points(f.runs[0]), {{0,-2}, {1,-1}, {2,0}}));
    CHECK(same_points(f.points(f.runs[0], MissingValues::MinusOne), {{0,-2}, {2,0}}));
    CHECK(same_points(f.points(f.runs[0], MissingValues::Negative), {{2,0}}));
}

TEST_CASE(import_xy_format, "import: format_xy_table writes quoted headings, every digit and blank cells") {
    const std::vector<Point> rows = {{1, 2}, {0.1, kNaN}, {kNaN, 3}, {1.23456789012345, -4e-7}, {kInf, 5}, {kNaN, kNaN}};
    const std::string text = format_xy_table(rows, "[S]", "v");
    CHECK(text == "\"[S]\",\"v\"\n1,2\n0.1,\n,3\n1.23456789012345,-4e-07\n,5\n,\n");
    // Reading it back gives the same values; the all-blank row is dropped.
    CHECK(same_points(parse_xy_table(text), {{1, 2}, {0.1, kNaN}, {kNaN, 3}, {1.23456789012345, -4e-7}, {kNaN, 5}}));
    CHECK(format_xy_table({}, "X", "Y") == "\"X\",\"Y\"\n");
}

// ---------------------------------------------------------------------------
// File helpers

TEST_CASE(import_temp_collision, "import: exclusive creation retries a busy name without touching it") {
    clean_tmp();
    std::filesystem::create_directories(kTmp);
    const auto busy = kTmp / ".kinetics-42-0.tmp";
    const auto target = kTmp / "analysis.kinetics";
    CHECK(write_text_file(busy, "in progress", false));
    CHECK(detail::replace_text_file(target, "saved", 42));
    CHECK(read_text_file(busy) == "in progress");
    CHECK(read_text_file(target) == "saved");
    CHECK(!std::filesystem::exists(kTmp / ".kinetics-42-1.tmp"));
    clean_tmp();
}

TEST_CASE(import_save_sibling, "import: replacement and failure preserve unrelated temporary files") {
    clean_tmp();
    std::filesystem::create_directories(kTmp);
    const auto file = kTmp / "results.txt";
    const auto other = kTmp / "results.txt.tmp";
    CHECK(write_text_file(other, "unrelated", false));
    CHECK(create_text_file(file, "first"));
    CHECK(!create_text_file(file, "unexpected replacement"));
    CHECK(read_text_file(file) == "first");
    CHECK(write_text_file(file, "second", false));
    CHECK(read_text_file(file) == "second");
    CHECK(read_text_file(other) == "unrelated");

    // Renaming a regular file over a directory must fail and only clean
    // up the file created by this invocation.
    std::filesystem::create_directory(kTmp / "folder");
    CHECK(write_text_file(kTmp / "folder.tmp", "keep", false));
    CHECK(!write_text_file(kTmp / "folder", "data", false));
    CHECK(read_text_file(kTmp / "folder.tmp") == "keep");
    CHECK(std::distance(std::filesystem::directory_iterator(kTmp), std::filesystem::directory_iterator()) == 4);
    clean_tmp();
}

TEST_CASE(import_file_helpers, "import: reading, writing and appending text files") {
    clean_tmp();
    std::error_code ec;
    std::filesystem::create_directories(kTmp, ec);
    CHECK(!ec);
    const auto file = kTmp / "data.txt";
    CHECK(!read_text_file(file).has_value());  // not there yet

    CHECK(write_text_file(file, "line 1\r\nline 2\n", false));
    CHECK(read_text_file(file) == std::optional<std::string>("line 1\r\nline 2\n"));  // bytes kept
    CHECK(write_text_file(file, "more", true));
    CHECK(read_text_file(file) == std::optional<std::string>("line 1\r\nline 2\nmore"));
    CHECK(write_text_file(file, "new", false));
    CHECK(read_text_file(file) == std::optional<std::string>("new"));
    CHECK(write_text_file(file, "", false));
    CHECK(read_text_file(file) == std::optional<std::string>(""));

    CHECK(!write_text_file(kTmp / "missing_folder" / "x.txt", "x", false));
    CHECK(!read_text_file(kTmp / "missing_folder" / "x.txt").has_value());

    // A table written and read back through the file helpers.
    const std::vector<Point> rows = {{0.5, 1.25}, {2, kNaN}};
    CHECK(write_text_file(kTmp / "table.csv", format_xy_table(rows, "X", "Y"), false));
    const auto back = read_text_file(kTmp / "table.csv");
    CHECK(back && same_points(parse_xy_table(*back), rows));
    clean_tmp();
    CHECK(!std::filesystem::exists(kTmp, ec));
}

// Numbers too large for an int used to be cast regardless (undefined
// behaviour, found while writing these tests; now rejected).
TEST_CASE(import_spreadsheet_huge_numbers, "import: spreadsheet column count or run number too large") {
    CHECK(spreadsheet_error("S=1e10\n# 1 2\n1 0.1 0.2\n#") == kBadFormat);
    CHECK(spreadsheet_error("S=nan\n# 1 2\n1 0.1 0.2\n#") == kBadFormat);
    CHECK(spreadsheet_error("S=2\n# 1 2\n1e10 0.1 0.2\n#") == "A run number in the file is too large.");
    CHECK(spreadsheet_error("S=2\n# 1 2\n-1e10 0.1 0.2\n#") == "A run number in the file is too large.");
    // The largest accepted run numbers still parse.
    const auto ok = parse_spreadsheet("S=2\n# 1 2\n999999999 0.1 0.2\n#");
    CHECK(ok.error.empty() && ok.file && ok.file->runs.size() == 1 && ok.file->runs[0].number == 999999999);
}

TEST_CASE(import_run_table_columns, "import: table of runs, one per column, with headings and gaps") {
    const auto p = parse_run_table("\"[S]\",\"WT\",\"Mutant\",\n0.5,1.0,0.5,\n1,1.5,,\n2,1.8,n/a,\n\nnotes,here\n");
    CHECK(p.file.has_value());
    if (!p.file) return;
    CHECK(p.file->x == std::vector<double>({0.5, 1, 2}));
    CHECK(p.file->runs.size() == 2);  // the empty last column is left out
    if (p.file->runs.size() != 2) return;
    CHECK(p.file->runs[0].number == 1 && p.file->runs[0].name == "WT");
    CHECK(p.file->runs[1].number == 2 && p.file->runs[1].name == "Mutant");
    CHECK(p.file->runs[0].y == std::vector<double>({1.0, 1.5, 1.8}));
    // Blank cells and explicit N/A markers are missing.
    const auto mutant = p.file->points(p.file->runs[1], true);
    CHECK(mutant.size() == 1 && mutant[0].x == 0.5 && mutant[0].y == 0.5);
    CHECK(p.file->points(p.file->runs[1], false).size() == 1);
}

TEST_CASE(import_run_table_rows, "import: table of runs read across the rows") {
    // The same runs as the spreadsheet example, a run per row, without names.
    const auto p = parse_run_table("0.5 1 2\n0.47 1.46 3.86\n0.73 1.87 -1\n", true);
    CHECK(p.file.has_value());
    if (!p.file) return;
    CHECK(p.file->x == std::vector<double>({0.5, 1, 2}));
    CHECK(p.file->runs.size() == 2);
    if (p.file->runs.size() != 2) return;
    CHECK(p.file->runs[0].name.empty() && p.file->runs[1].y == std::vector<double>({0.73, 1.87, -1}));
    CHECK(p.file->points(p.file->runs[1], true).size() == 2);  // -1 is missing
    // Names in the first cell of each row.
    const auto named = parse_run_table("run,0.5,1\nA,1,2\nB,3,4\n", true);
    CHECK(named.file && named.file->runs.size() == 2 && named.file->runs[1].name == "B" &&
          named.file->runs[1].y == std::vector<double>({3, 4}));
}

TEST_CASE(import_run_table_errors, "import: table of runs without concentrations or runs") {
    CHECK(parse_run_table("").error ==
          "No concentrations found: the first column should hold the concentrations, and each further column a run.");
    CHECK(parse_run_table("a,b\nc,d\n").error ==
          "No concentrations found: the first column should hold the concentrations, and each further column a run.");
    CHECK(parse_run_table("[S]\n1\n2\n").error ==
          "No runs found: the first column should hold the concentrations, and each further column a run.");
    CHECK(parse_run_table("x,y\n1,a\n2,b\n").error.find("row 2, column 2") != std::string::npos);
    CHECK(parse_run_table("0.5,1\n", true).error ==
          "No runs found: the first row should hold the concentrations, and each further row a run.");
}

TEST_CASE(import_run_table_example, "import: the runs-in-columns example matches the spreadsheet example") {
    const auto cols = read_text_file(test::kExamples / "substrate/hill_runs.csv");
    const auto sheet = read_text_file(test::kExamples / "file_formats/spreadsheet_runs.txt");
    CHECK(cols && sheet);
    if (!cols || !sheet) return;
    CHECK(!is_v351_spreadsheet(*cols) && is_v351_spreadsheet(*sheet));
    const auto a = parse_run_table(*cols);
    const auto b = parse_spreadsheet(*sheet);
    CHECK(a.file && b.file);
    if (!a.file || !b.file) return;
    CHECK(a.file->x == b.file->x && a.file->runs.size() == b.file->runs.size());
    for (size_t r = 0; r < a.file->runs.size() && r < b.file->runs.size(); ++r) {
        CHECK(a.file->runs[r].name == "Run " + std::to_string(r + 1));
        // The empty cell of run 3 and the file's -1 give the same points.
        CHECK(same_points(a.file->points(a.file->runs[r], true), b.file->points(b.file->runs[r], true)));
    }
}

TEST_CASE(import_v351_detection, "import: v3.51's spreadsheet format is recognised by its S= line") {
    CHECK(is_v351_spreadsheet("S=2\n#1 2\n1 0.1 0.2\n#"));
    CHECK(is_v351_spreadsheet("title\n  \"s = 3\"\n"));
    CHECK(!is_v351_spreadsheet("[S],v\n1,2\n"));
    CHECK(!is_v351_spreadsheet("substrate=1\n"));
    CHECK(!is_v351_spreadsheet(""));
}

// Quoted cells keep their delimiters, one delimiter is used per line, a
// European file (";" with decimal commas) reads as numbers, and a UTF-8
// byte order mark is not part of the first cell.
TEST_CASE(import_cells_quotes_and_locales, "import: quoted headings, decimal commas and a byte order mark") {
    // Quoted headings with commas name the right runs, with their levels.
    const auto quoted = parse_run_table("\"[S], mM\",\"[I] = 0\",\"[I] = 5\"\n1,2,3\n2,4,6\n");
    CHECK(quoted.file && quoted.file->runs.size() == 2);
    CHECK(quoted.file->runs[0].name == "[I] = 0" && quoted.file->runs[1].name == "[I] = 5");
    // Semicolons with decimal commas.
    const auto euro = parse_run_table("[S];v\n0,5;1,25\n2;3,5\n");
    CHECK(euro.file && euro.file->runs.size() == 1);
    CHECK(euro.file->x == std::vector<double>({0.5, 2.0}) && euro.file->runs[0].y == std::vector<double>({1.25, 3.5}));
    CHECK(same_points(parse_xy_table("0,5;1,25\n"), {{0.5, 1.25}}));
    // A comma-separated line keeps the comma as its delimiter.
    CHECK(same_points(parse_xy_table("0.5,1.25\n"), {{0.5, 1.25}}));
    // A byte order mark is dropped on reading.
    clean_tmp();
    std::error_code ec;
    std::filesystem::create_directories(kTmp, ec);
    CHECK(write_text_file(kTmp / "bom.csv", "\xEF\xBB\xBF" "0.5,1.0,0.8\n1,2,1.6\n", false));
    const auto text = read_text_file(kTmp / "bom.csv");
    CHECK(text && text->rfind("0.5,", 0) == 0);
    const auto runs = parse_run_table(*text);
    CHECK(runs.file && runs.file->x.size() == 2 && runs.file->runs.size() == 2);
    // A failed write leaves no temporary file, and a new file is complete.
    CHECK(!write_text_file(kTmp, "x", false));  // a folder
    CHECK(!std::filesystem::exists(kTmp.string() + ".tmp", ec));
    clean_tmp();
}

// Exported runs keep every digit, so that importing them gives the same numbers.
TEST_CASE(import_run_table_exact, "import: a table of runs is written with every digit") {
    const double v = 0.1 + 0.2;  // 0.30000000000000004
    const auto text = format_run_table({{"Run 1", {{1.0 / 3.0, v}}}}, "[S]");
    const auto back = parse_run_table(text);
    CHECK(back.file && back.file->x[0] == 1.0 / 3.0 && back.file->runs[0].y[0] == v);
}

TEST_CASE(import_run_replicates, "export: sparse runs keep blank cells and the input order of replicates") {
    const std::vector<NamedPoints> runs{
        {"A,B", {{3, 9}, {1, 4}, {3, 7}, {2, kNaN}}},
        {"Empty", {}},
        {"C", {{2, 8}, {3, 6}, {1, 5}, {2, 1}, {kInf, 2}}},
        {"D", {{3, 2}, {4, kInf}, {3, 1}, {3, 0}}}};
    CHECK(format_run_table(runs, "X") ==
          "X,\"A,B\",Empty,C,D\n1,4,,5,\n2,,,8,\n2,,,1,\n3,9,,6,2\n3,7,,,1\n3,,,,0\n");
    CHECK(format_run_table({}, "X") == "X\n");
}

TEST_CASE(import_run_many_x, "export: large tables with distinct X values scale with the output") {
    auto measure = [](int n) {
        std::vector<NamedPoints> runs{{"Y", {}}};
        std::string expected = "X,Y\n";
        for (int i = n; i > 0; --i) {
            runs[0].points.push_back({double(i), double(i + 1)});
            expected += std::to_string(n + 1 - i) + "," + std::to_string(n + 2 - i) + "\n";
        }
        using Clock = std::chrono::steady_clock;
        double best = kInf;
        for (int trial = 0; trial < 3; ++trial) {
            const auto start = Clock::now();
            const auto csv = format_run_table(runs, "X");
            best = std::min(best, std::chrono::duration<double>(Clock::now() - start).count());
            CHECK(csv == expected);
        }
        return best;
    };
    const double small = measure(4000), large = measure(32000);
#if defined(NDEBUG) && !defined(__EMSCRIPTEN__)
    // Allow ample scheduling noise. Rescanning each point for every X grows 64-fold.
    std::printf("CSV export (4000 and 32000 distinct X): %.3f and %.3f ms\n", small * 1000, large * 1000);
    CHECK(large < 32 * small + 0.1);
#else
    (void)small;
    (void)large;
#endif
}
