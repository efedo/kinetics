#include "core/import.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>

namespace kin {
namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// Tokenizer with the rules of v3.51 read_in_number(): skip anything that is
// not a digit, '.', '-' or '#'; '#' is a marker; a number ends at a comma,
// space, tab, line break or '#'.
class Scanner {
public:
    explicit Scanner(std::string_view text) : t_(text) {}

    enum class Kind { Number, Hash, End };
    struct Token {
        Kind kind;
        double value;
    };

    Token next() {
        while (pos_ < t_.size()) {
            const char c = t_[pos_];
            if (c == '#') {
                ++pos_;
                return {Kind::Hash, 0.0};
            }
            if (std::isdigit(static_cast<unsigned char>(c)) || c == '.' || c == '-') break;
            ++pos_;
        }
        if (pos_ >= t_.size()) return {Kind::End, 0.0};
        const size_t start = pos_;
        while (pos_ < t_.size()) {
            const char c = t_[pos_];
            if (c == ',' || c == ' ' || c == '\r' || c == '\n' || c == '\t' || c == '#') break;
            ++pos_;
        }
        const std::string tok(t_.substr(start, pos_ - start));
        return {Kind::Number, std::strtod(tok.c_str(), nullptr)};  // like atof(): junk reads as 0
    }

    // Moves just past the next occurrence of ch (case-insensitive); false at end.
    bool find(char ch) {
        while (pos_ < t_.size()) {
            const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(t_[pos_++])));
            if (c == ch) return true;
        }
        return false;
    }

private:
    std::string_view t_;
    size_t pos_ = 0;
};

// Lines without their "\n" or "\r\n"; a lone '\r' does not end a line.
std::vector<std::string_view> split_lines(std::string_view text) {
    std::vector<std::string_view> lines;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        lines.push_back(line);
        if (end == text.size()) break;
        start = end + 1;
    }
    // A trailing newline does not start another line.
    if (!lines.empty() && lines.back().empty()) lines.pop_back();
    return lines;
}

// A whole cell as a finite number, ignoring surrounding spaces and quotes;
// nothing for a blank cell, text, or a number followed by anything else.
std::optional<double> parse_number(std::string_view s) {
    while (!s.empty() && (std::isspace(static_cast<unsigned char>(s.front())) || s.front() == '"')) s.remove_prefix(1);
    while (!s.empty() && (std::isspace(static_cast<unsigned char>(s.back())) || s.back() == '"')) s.remove_suffix(1);
    if (s.empty()) return std::nullopt;
    const std::string tmp(s);
    char* end = nullptr;
    const double v = std::strtod(tmp.c_str(), &end);
    if (end == tmp.c_str() || *end != '\0' || !std::isfinite(v)) return std::nullopt;
    return v;
}

// The cells of a line. One delimiter, found outside quotes: a tab if there is
// one, else ';', else ',', else runs of spaces (so a space-separated line
// can't hold an empty cell). A delimiter inside quotes is part of the cell
// ("[S], mM"); the quotes stay, and are trimmed from each cell afterwards.
// Where ',' is not the delimiter, a number with a decimal comma (0,5, as a
// European spreadsheet saves it with ';') is read with a point.
std::vector<std::string> split_cells(std::string_view line) {
    bool quoted = false, tab = false, semicolon = false, comma = false;
    for (char ch : line) {
        if (ch == '"') quoted = !quoted;
        else if (!quoted) {
            tab = tab || ch == '\t';
            semicolon = semicolon || ch == ';';
            comma = comma || ch == ',';
        }
    }
    const char delim = tab ? '\t' : semicolon ? ';' : comma ? ',' : ' ';
    std::vector<std::string> cells;
    auto add = [&](std::string_view cell) {
        if (delim == ' ' && cell.empty()) return;  // a run of spaces is one separator
        std::string c(cell);
        if (delim != ',' && std::count(c.begin(), c.end(), ',') == 1 && c.find('.') == std::string::npos) {
            std::string dotted = c;
            std::replace(dotted.begin(), dotted.end(), ',', '.');
            if (parse_number(dotted)) c = std::move(dotted);
        }
        cells.push_back(std::move(c));
    };
    quoted = false;
    size_t start = 0;
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '"') quoted = !quoted;
        else if (!quoted && line[i] == delim) {
            add(line.substr(start, i - start));
            start = i + 1;
        }
    }
    add(line.substr(start));
    return cells;
}

// The shortest text, from 10 significant digits up, that reads back as the
// same double, so that a file written and read again gives the same numbers.
std::string exact_number(double v) {
    char buf[40];
    for (int digits = 10; digits <= 17; ++digits) {
        std::snprintf(buf, sizeof buf, "%.*g", digits, v);
        if (std::strtod(buf, nullptr) == v) break;
    }
    return buf;
}

// A cell with nothing but spaces and quotes: missing, rather than text.
bool blank_cell(std::string_view s) {
    for (char ch : s)
        if (!std::isspace(static_cast<unsigned char>(ch)) && ch != '"') return false;
    return true;
}

// A cell's text without surrounding spaces and quotes.
std::string cell_text(std::string_view s) {
    while (!s.empty() && (std::isspace(static_cast<unsigned char>(s.front())) || s.front() == '"')) s.remove_prefix(1);
    while (!s.empty() && (std::isspace(static_cast<unsigned char>(s.back())) || s.back() == '"')) s.remove_suffix(1);
    return std::string(s);
}

}  // namespace

const SpreadsheetRun* SpreadsheetFile::find_run(int number) const {
    for (const auto& r : runs)
        if (r.number == number) return &r;
    return nullptr;
}

std::vector<Point> SpreadsheetFile::points(const SpreadsheetRun& run, MissingValues missing) const {
    std::vector<Point> pts;
    for (size_t i = 0; i < x.size() && i < run.y.size(); ++i) {
        const double v = run.y[i];
        if (!std::isfinite(v) || (missing == MissingValues::Negative && v < 0.0) ||
            (missing == MissingValues::MinusOne && v == -1.0)) continue;
        pts.push_back({x[i], v});
    }
    return pts;
}

std::vector<Point> SpreadsheetFile::table_rows() const {
    std::vector<Point> rows;
    if (runs.size() != 1) return rows;
    const auto& y = runs.front().y;
    for (size_t i = 0; i < x.size() && i < y.size(); ++i) rows.push_back({x[i], y[i]});
    return rows;
}

SpreadsheetParse parse_spreadsheet(std::string_view text) {
    SpreadsheetParse out;
    Scanner sc(text);
    auto badFormat = [&] {
        out.error = "Incorrect file format: expected 'S=<number of columns>' followed by '#' and the substrate values.";
        return out;
    };
    // As in v3.51: the first 's' anywhere in the file, then the next '=' (so
    // a '=' in a title line before "S=" misleads it).
    if (!sc.find('s') || !sc.find('=')) return badFormat();
    const auto nTok = sc.next();
    // The column count must fit an int (written so that NaN is rejected too).
    if (nTok.kind != Scanner::Kind::Number || !(nTok.value >= 1 && nTok.value <= 1e6)) return badFormat();
    const int ns = static_cast<int>(nTok.value);
    // The substrate values follow the first '#'; anything before it is skipped.
    if (!sc.find('#')) return badFormat();

    SpreadsheetFile file;
    for (int i = 0; i < ns; ++i) {
        const auto t = sc.next();
        if (t.kind != Scanner::Kind::Number) {
            out.error = "The file declares S=" + std::to_string(ns) + " but lists only " + std::to_string(i) +
                        " substrate values.";
            return out;
        }
        file.x.push_back(t.value);
    }
    // Runs up to the closing '#' (or the end): a run number, then ns values.
    // Line breaks mean nothing: tokens are read in order.
    for (;;) {
        const auto rn = sc.next();
        if (rn.kind != Scanner::Kind::Number) break;  // '#' or end of file
        if (!(std::fabs(rn.value) < 1e9)) {
            out.error = "A run number in the file is too large.";
            return out;
        }
        SpreadsheetRun run;
        run.number = static_cast<int>(rn.value);
        for (int i = 0; i < ns; ++i) {
            const auto t = sc.next();
            if (t.kind != Scanner::Kind::Number) {
                out.error = "Run #" + std::to_string(run.number) + " has fewer than " + std::to_string(ns) +
                            " values.";
                return out;
            }
            run.y.push_back(t.value);
        }
        file.runs.push_back(std::move(run));
    }
    if (file.runs.empty()) {
        out.error = "The file contains no runs.";
        return out;
    }
    out.file = std::move(file);
    return out;
}

SpreadsheetParse parse_run_table(std::string_view text, bool runsInRows) {
    SpreadsheetParse out;
    // The table's cells, without blank lines.
    std::vector<std::vector<std::string>> grid;
    std::vector<size_t> lines;
    size_t lineNumber = 0;
    for (auto line : split_lines(text)) {
        ++lineNumber;
        auto cells = split_cells(line);
        bool any = false;
        for (const auto& c : cells) any = any || !blank_cell(c);
        if (any) {
            grid.push_back(std::move(cells));
            lines.push_back(lineNumber);
        }
    }
    // A table with a run in each row is read as its transpose.
    if (runsInRows) {
        size_t w = 0;
        for (const auto& r : grid) w = std::max(w, r.size());
        std::vector<std::vector<std::string>> t(w);
        for (size_t c = 0; c < w; ++c)
            for (const auto& r : grid) t[c].push_back(c < r.size() ? r[c] : std::string());
        grid = std::move(t);
    }

    // Report physical coordinates, even after removing blank lines and
    // transposing. Never retry a broken data column as a different layout.
    auto invalid = [&](size_t r, size_t c) {
        const size_t row = runsInRows ? lines[c] : lines[r];
        const size_t col = (runsInRows ? r : c) + 1;
        out.error = "Invalid number at row " + std::to_string(row) + ", column " + std::to_string(col) +
                    ". Correct it or leave the cell blank.";
    };
    const auto missing = [](const std::string& cell) {
        if (blank_cell(cell)) return true;
        auto name = cell_text(cell);
        for (char& ch : name) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return name == "na" || name == "n/a";
    };
    auto hasRates = [](const auto& r) {
        return r.size() > 1 && std::any_of(r.begin() + 1, r.end(), [](const auto& c) { return parse_number(c); });
    };
    const std::string layout = runsInRows ? "the first row should hold the concentrations, and each further row a run"
                                          : "the first column should hold the concentrations, and each further column a "
                                            "run";
    const bool hasX = std::any_of(grid.begin(), grid.end(), [](const auto& r) { return parse_number(r.front()); });
    if (!hasX && std::none_of(grid.begin(), grid.end(), hasRates)) {
        out.error = "No concentrations found: " + layout + ".";
        return out;
    }
    // A first row of concentrations followed by named runs can have a
    // blank top-left cell. Detect it before interpreting that cell as a
    // missing X. A column containing numeric X values is never transposed.
    if (!runsInRows && !hasX && grid.size() > 1 && hasRates(grid.front()) &&
        std::any_of(grid.begin() + 1, grid.end(), [&](const auto& r) { return !missing(r.front()); })) {
        out.tryRows = true;
        out.error = "No concentrations found in the first column. Try reading the runs in rows.";
        return out;
    }
    const std::vector<std::string>* heading = nullptr;
    std::vector<size_t> rows;
    size_t width = 0;
    for (size_t i = 0; i < grid.size(); ++i) {
        const auto& r = grid[i];
        if (r.empty()) continue;
        if (!parse_number(r[0]) && !(missing(r[0]) && (i > 0 || hasRates(r)))) {
            const auto first = cell_text(r[0]);
            if (i == 0 && first.find_first_of("0123456789+-.") != 0) {
                heading = &r;
                width = r.size();
                continue;
            }
            // Allow a trailing text note separated from the table by a blank line.
            if (!runsInRows && i > 0 && i + 1 == grid.size() && lines[i] > lines[i - 1] + 1 &&
                !hasRates(r) && first.find_first_of("0123456789+-.") != 0) continue;
            invalid(i, 0);
            return out;
        }
        rows.push_back(i);
        width = std::max(width, r.size());
    }
    if (rows.empty()) {
        out.error = "No concentrations found: " + layout + ".";
        return out;
    }

    SpreadsheetFile file;
    for (const auto i : rows) file.x.push_back(parse_number(grid[i][0]).value_or(kNaN));
    // Each further column is a run. Numbers count the runs kept, but the name
    // comes from the heading's cell in the same column c.
    for (size_t c = 1; c < width; ++c) {
        SpreadsheetRun run;
        bool any = false;
        for (const auto i : rows) {
            const auto& r = grid[i];
            const auto v = c < r.size() ? parse_number(r[c]) : std::nullopt;
            if (!v && c < r.size() && !missing(r[c])) {
                invalid(i, c);
                return out;
            }
            run.y.push_back(v.value_or(kNaN));
            any = any || v.has_value();
        }
        if (!any && (!heading || c >= heading->size() || blank_cell((*heading)[c]))) continue;
        run.number = static_cast<int>(file.runs.size()) + 1;
        if (heading && c < heading->size()) run.name = cell_text((*heading)[c]);
        file.runs.push_back(std::move(run));
    }
    if (file.runs.empty()) {
        out.error = "No runs found: " + layout + ".";
        return out;
    }
    out.file = std::move(file);
    return out;
}

std::optional<HeadingLevel> level_from_heading(std::string_view heading) {
    auto trim = [](std::string_view s) {
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
        return s;
    };
    heading = trim(heading);
    HeadingLevel out;
    std::string_view number = heading;
    bool unitAllowed = false;
    if (const size_t eq = heading.find('='); eq != std::string_view::npos) {
        out.name = std::string(trim(heading.substr(0, eq)));
        number = trim(heading.substr(eq + 1));
        unitAllowed = true;
    }
    if (number.empty()) return std::nullopt;
    const std::string text(number);
    char* end = nullptr;
    out.value = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || !std::isfinite(out.value)) return std::nullopt;
    // A unit may follow the number after '=' ("5 uM"); a number alone must
    // be all there is, so that "2nd" or "5x" is a name, not a value.
    const std::string_view rest = trim(std::string_view(end));
    if (!rest.empty() && (!unitAllowed || !std::isspace(static_cast<unsigned char>(*end)))) return std::nullopt;
    return out;
}

// Some line starts (after spaces, tabs or quotes) with 's' or 'S', then
// optional spaces and '='.
bool is_v351_spreadsheet(std::string_view text) {
    for (auto line : split_lines(text)) {
        size_t i = 0;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '"')) ++i;
        if (i >= line.size() || std::tolower(static_cast<unsigned char>(line[i])) != 's') continue;
        ++i;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        if (i < line.size() && line[i] == '=') return true;
    }
    return false;
}

std::string format_run_table(const std::vector<NamedPoints>& runs, std::string_view xHeading) {
    // Cells hold no separators or quotes, so that the file reads back as written.
    const auto cell = [](std::string_view s) {
        std::string out;
        for (char c : s) out += (c == ',' || c == ';' || c == '\t' || c == '"' || c == '\n' || c == '\r') ? ' ' : c;
        return out;
    };
    const auto num = [](double v) { return exact_number(v); };
    std::string s = cell(xHeading);
    for (const auto& r : runs) s += "," + cell(r.name);
    s += "\n";
    // Runs arrive in column order. Store only occupied columns at each X,
    // keeping each column's replicates in their original input order.
    struct Column {
        size_t run;
        std::vector<double> values;
    };
    struct Group {
        std::vector<Column> columns;
        size_t rows = 0;
    };
    std::map<double, Group> groups;
    for (size_t r = 0; r < runs.size(); ++r) {
        for (const auto& p : runs[r].points) {
            if (!std::isfinite(p.x) || !std::isfinite(p.y)) continue;
            auto& group = groups[p.x];
            if (group.columns.empty() || group.columns.back().run != r) group.columns.push_back({r, {}});
            auto& values = group.columns.back().values;
            values.push_back(p.y);
            group.rows = std::max(group.rows, values.size());
        }
    }
    for (const auto& [x, group] : groups) {
        const auto heading = num(x);
        for (size_t j = 0; j < group.rows; ++j) {
            s += heading;
            size_t next = 0;
            for (const auto& col : group.columns) {
                s.append(col.run + 1 - next, ',');
                if (j < col.values.size()) s += num(col.values[j]);
                next = col.run + 1;
            }
            s.append(runs.size() - next, ',');
            s += '\n';
        }
    }
    return s;
}

MpaParse parse_mpa_dataset(std::string_view text, int dataset, int count) {
    MpaParse out;
    if (dataset < 1 || count < 1) {
        out.error = "The dataset number and the number of velocities must be at least 1.";
        return out;
    }
    const auto lines = split_lines(text);
    // Records start after the three header lines, one per line.
    const size_t first = 3 + static_cast<size_t>(dataset - 1) * static_cast<size_t>(count);
    for (int i = 0; i < count; ++i) {
        const size_t li = first + static_cast<size_t>(i);
        if (li >= lines.size()) {
            out.error = "End of file: dataset " + std::to_string(dataset) + " has only " + std::to_string(i) +
                        " of " + std::to_string(count) + " velocities.";
            out.y.clear();
            return out;
        }
        const auto line = lines[li];
        // The velocity is the first number after the first comma, read with
        // v3.51's tokenizer: text before it is skipped, and a lone '-' reads as 0.
        const size_t comma = line.find(',');
        std::optional<double> v;
        if (comma != std::string_view::npos) {
            Scanner sc(line.substr(comma + 1));
            const auto t = sc.next();
            if (t.kind == Scanner::Kind::Number) v = t.value;
        }
        if (!v || *v < 0.0) {
            out.error = "Line " + std::to_string(li + 1) + " has no 'cell, velocity' record: dataset " +
                        std::to_string(dataset) + " has only " + std::to_string(i) + " of " +
                        std::to_string(count) + " velocities.";
            out.y.clear();
            return out;
        }
        out.y.push_back(*v);
    }
    return out;
}

int mpa_dataset_count(std::string_view text, int count) {
    if (count < 1) return 0;
    const auto lines = split_lines(text);
    if (lines.size() <= 3) return 0;
    return static_cast<int>((lines.size() - 3) / static_cast<size_t>(count));
}

std::vector<Point> parse_xy_table(std::string_view text) {
    const auto parsed = parse_run_table(text);
    return parsed.file ? parsed.file->table_rows() : std::vector<Point>{};
}

std::string format_xy_table(const std::vector<Point>& rows, std::string_view xName, std::string_view yName) {
    std::ostringstream os;
    os << '"' << xName << "\",\"" << yName << "\"\n";
    for (const auto& r : rows) {
        if (std::isfinite(r.x)) os << exact_number(r.x);
        os << ',';
        if (std::isfinite(r.y)) os << exact_number(r.y);
        os << '\n';
    }
    return os.str();
}

std::optional<std::string> read_text_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream ss;
    ss << in.rdbuf();
    std::string text = ss.str();
    // A UTF-8 byte order mark (Excel's "CSV UTF-8") is not part of the first cell.
    if (text.starts_with("\xEF\xBB\xBF")) text.erase(0, 3);
    return text;
}

bool write_text_file(const std::filesystem::path& path, std::string_view text, bool append) {
    if (append) {
        std::ofstream out(path, std::ios::binary | std::ios::app);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.close();
        return out.good();
    }

    return detail::replace_text_file(path, text, std::chrono::steady_clock::now().time_since_epoch().count());
}

bool detail::replace_text_file(const std::filesystem::path& path, std::string_view text, long long stamp) {
    // Only an exclusive open gives us ownership of a temporary file. A
    // concurrent writer or a leftover file must survive even a failed save.
    const auto prefix = ".kinetics-" + std::to_string(stamp) + "-";
    std::FILE* file = nullptr;
    std::filesystem::path temp;
    for (int i = 0; i < 64; ++i) {
        temp = path.parent_path() / (prefix + std::to_string(i) + ".tmp");
        if (temp == path) continue;
#ifdef _WIN32
        const int error = _wfopen_s(&file, temp.c_str(), L"wbx");
#else
        file = std::fopen(temp.c_str(), "wbx");
        const int error = errno;
#endif
        if (file || error != EEXIST) break;
    }
    if (!file) return false;

    const bool written = text.empty() || std::fwrite(text.data(), 1, text.size(), file) == text.size();
    std::error_code ec;
    if (std::fclose(file) == 0 && written) {
        std::filesystem::rename(temp, path, ec);
        if (!ec) return true;
    }
    std::filesystem::remove(temp, ec);
    return false;
}

}  // namespace kin
