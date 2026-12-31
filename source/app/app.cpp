#include "app/app.hpp"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <tuple>
#include <utility>

#include "app/help_text.hpp"
#include "app/theme.hpp"
#include "app/ui_common.hpp"
#include "core/project.hpp"

namespace app {

// ===========================================================================
// Setup and settings
// ===========================================================================

void App::init(const std::filesystem::path& prefDir, const std::filesystem::path& exeDir,
               std::optional<kin::ModelId> initialModel) {
    prefDir_ = prefDir;
    exeDir_ = exeDir;
    rows_.assign(1, DataRow{});
    load_settings();
    // A command-line choice is part of the initial state, before any edits.
    set_model(initialModel.value_or(model_));
    stale_ = false;
    // Show the fit settings folded only when they hold nothing unusual.
    fitOpen_ = !fit_settings_are_default();
    requestedTab_ = Tab::Data;
    remember_analysis();
}

void App::shutdown() { save_settings(); }

// The enums are stored as numbers (fit.method and fit.guess with v3.51's
// 1 and 2), clamped to their ranges on reading.
void App::load_settings() {
    if (prefDir_.empty()) return;
    settings_.load(prefDir_ / "kinetics.ini");
    const auto& s = settings_;
    method_ = s.get_int("fit.method", 1) == 2 ? kin::Method::GaussNewton : kin::Method::Marquardt;
    guess_ = s.get_int("fit.guess", 1) == 2 ? kin::GuessMode::Manual : kin::GuessMode::Automatic;
    maxIterations_ = std::max(0, s.get_int("fit.maxIterations", 0));
    weighting_ = static_cast<kin::Weighting>(std::clamp(s.get_int("fit.weights", 0), 0, 3));
    const auto letter = s.get("model", "a");
    if (auto m = kin::model_from_letter(letter.empty() ? 'a' : letter[0])) model_ = *m;
    auto& o = report_.options;
    o.format = static_cast<kin::ReportFormat>(std::clamp(s.get_int("report.format", 2), 0, 2));
    o.layout = static_cast<kin::ReportLayout>(std::clamp(s.get_int("report.layout", 0), 0, 1));
    o.header = s.get("report.header");
    o.experimentDate = s.get("report.date");
    o.numbering = static_cast<kin::Numbering>(std::clamp(s.get_int("report.numbering", 1), 0, 2));
    o.startNumber = s.get_int("report.start", 1);
    // Paths in the ini file are UTF-8 (save_settings writes path_to_utf8).
    set_report_file(path_from_utf8(s.get("report.file")));
    numberPoints_ = s.get_bool("plot.numberPoints", true);
    residualStrip_ = s.get_bool("plot.residualStrip", true);
    import_.negativeIsMissing = s.get_bool("import.negativeIsMissing", true);
    import_.mpaCount = std::max(1, s.get_int("import.mpaCount", 8));
    if (auto st = style_from_name(s.get("view.style", "default"))) set_style(*st);
    if (auto t = theme_from_name(s.get("view.theme", "system"))) set_theme(*t);
    set_text_scale(s.get_int("view.textSize", 100));
    // In tenths of a font height; draw_panels clamps it.
    leftWidthEm_ = static_cast<float>(s.get_int("view.leftWidth", 260)) / 10.0f;
    startAtLaunch_ = s.get_bool("view.gettingStarted", true);
}

void App::save_settings() const {
    if (prefDir_.empty()) return;
    // A copy, so that keys App does not own (lastDir) are kept.
    kin::Settings s = settings_;
    s.set_int("fit.method", static_cast<int>(method_));
    s.set_int("fit.guess", static_cast<int>(guess_));
    s.set_int("fit.maxIterations", maxIterations_);
    s.set_int("fit.weights", static_cast<int>(weighting_));
    s.set("model", std::string(1, kin::model_def(model_).letter));
    const auto& o = report_.options;
    s.set_int("report.format", static_cast<int>(o.format));
    s.set_int("report.layout", static_cast<int>(o.layout));
    s.set("report.header", o.header);
    s.set("report.date", o.experimentDate);
    s.set_int("report.numbering", static_cast<int>(o.numbering));
    s.set_int("report.start", o.startNumber);
    s.set("report.file", path_to_utf8(kIsWeb ? report_.file.filename() : report_.file));
    s.set_bool("plot.numberPoints", numberPoints_);
    s.set_bool("plot.residualStrip", residualStrip_);
    s.set_bool("import.negativeIsMissing", import_.negativeIsMissing);
    s.set_int("import.mpaCount", import_.mpaCount);
    s.set("view.style", style_name(style_choice()));
    s.set("view.theme", theme_name(theme_choice()));
    s.set_int("view.textSize", textScale_);
    s.set_int("view.leftWidth", static_cast<int>(std::lround(leftWidthEm_ * 10.0f)));
    s.set_bool("view.gettingStarted", startAtLaunch_);
    std::error_code ec;
    std::filesystem::create_directories(prefDir_, ec);
    if (s.save(prefDir_ / "kinetics.ini")) persist_file(prefDir_ / "kinetics.ini");  // web: to localStorage
}

// UTF-8, as the SDL dialogs take it (lastDir is stored as UTF-8).
std::string App::default_dir() const {
    std::error_code ec;  // the non-throwing overloads: a folder that cannot be checked is skipped
    const auto last = settings_.get("lastDir");
    if (!last.empty() && std::filesystem::is_directory(path_from_utf8(last), ec)) return last + "/";
    const auto ex = exeDir_ / "examples";
    if (std::filesystem::is_directory(ex, ec)) return path_to_utf8(ex) + "/";
    return {};
}

void App::show_window(const std::string& name) {
    viewAsked_ = true;
    if (name == "help") showHelp_ = true;
    else if (name == "start") openStart_ = true;
    else if (name == "about") openAbout_ = true;
    else if (name == "report-options") openReportOptions_ = true;
    else if (name == "fit-options") fitOpen_ = true;
    else if (name == "graph") {
        requestedTab_ = Tab::Results;
        scrollToPlot_ = true;
    } else if (name == "residuals") {
        requestedTab_ = Tab::Results;
        openResiduals_ = true;
    }
}

// ===========================================================================
// Model and data
// ===========================================================================

void App::set_model(kin::ModelId id) {
    model_ = id;
    params_ = kin::default_param_settings(id);
    const auto plots = kin::available_plots(id);
    if (std::find(plots.begin(), plots.end(), plotType_) == plots.end()) plotType_ = kin::PlotType::Normal;
    plotOptions_ = kin::default_plot_options(plotType_, id);
    refitPlot_ = true;
    mark_stale();
}

void App::set_plot_type(kin::PlotType t) {
    plotType_ = t;
    plotOptions_ = kin::default_plot_options(t, analysis_ ? analysis_->model() : model_);
    refitPlot_ = true;
}

std::string App::report_file_tooltip() const {
    std::string s = "Add this report to the report file (Alt+P). ";
    if (kIsWeb) return s + "Each download includes the reports in this file. Start a new file in Report options.";
    if (report_.file.empty()) return s + "You will be asked for a file.";
    return s + (report_.newFile ? "Starts " : "Appends to ") + path_to_utf8(report_.file.filename()) + ".";
}

void App::set_text_scale(int percent) {
    textScale_ = std::clamp(percent, kTextScales.front(), kTextScales.back());
    ImGui::GetStyle().FontScaleMain = static_cast<float>(textScale_) / 100.0f;
}

void App::step_text_scale(int direction) {
    // The next listed size up or down from the current one.
    int next = textScale_;
    if (direction > 0) {
        for (int pct : kTextScales)
            if (pct > textScale_) {
                next = pct;
                break;
            }
    } else {
        for (int pct : kTextScales)
            if (pct < textScale_) next = pct;
    }
    if (next == textScale_) return;
    set_text_scale(next);
    save_settings();
}

std::string plain_model_label(kin::ModelId model, const std::vector<kin::ParamSetting>& params) {
    const auto& def = kin::model_def(model);
    std::string fixed;
    for (size_t j = 0; j < params.size() && j < def.params.size(); ++j)
        if (params[j].fixed) fixed += (fixed.empty() ? "" : ", ") + std::string(def.params[j].name);
    std::string s(def.menuName);
    if (!fixed.empty()) s += " (" + fixed + " fixed)";
    return s;
}

bool App::fit_settings_are_default() const {
    if (method_ != kin::Method::Marquardt || guess_ != kin::GuessMode::Automatic || maxIterations_ != 0 ||
        weighting_ != kin::Weighting::None)
        return false;
    const auto defaults = kin::default_param_settings(model_);
    for (size_t j = 0; j < params_.size() && j < defaults.size(); ++j)
        // (Tight binding's [E]t is fixed by default, at the one given above it.)
        if (params_[j].fixed != defaults[j].fixed || (params_[j].fixed && params_[j].value != defaults[j].value) ||
            params_[j].min != defaults[j].min || params_[j].max != defaults[j].max)
            return false;
    return true;
}

namespace {

std::vector<kin::Point> points_of(const std::vector<DataRow>& rows, int* invalidCells = nullptr) {
    int invalid = 0;
    std::vector<kin::Point> pts;
    for (const auto& r : rows) {
        double x = NAN, y = NAN;
        const auto cx = parse_cell(r.x, x);
        const auto cy = parse_cell(r.y, y);
        invalid += (cx == CellState::Invalid) + (cy == CellState::Invalid);
        if (cx == CellState::Blank && cy == CellState::Blank) continue;
        pts.push_back({cx == CellState::Number ? x : NAN, cy == CellState::Number ? y : NAN});
    }
    if (invalidCells) *invalidCells = invalid;
    return pts;
}

}  // namespace

std::vector<kin::Point> App::table_points(int* invalidCells) const { return points_of(rows_, invalidCells); }

void App::set_table(const std::vector<kin::Point>& pts) {
    dataOpen_ = true;
    // The same points again (the classic interface's data editor closed
    // without a change, a table already in order sorted): the results still
    // describe them, so they stay.
    int invalid = 0;
    const auto now = table_points(&invalid);
    const auto same = [](double a, double b) { return a == b || (std::isnan(a) && std::isnan(b)); };
    if (!invalid && now.size() == pts.size() &&
        std::equal(now.begin(), now.end(), pts.begin(),
                   [&](const kin::Point& a, const kin::Point& b) { return same(a.x, b.x) && same(a.y, b.y); }))
        return;
    rows_.clear();
    for (const auto& p : pts) rows_.push_back({number_text(p.x), number_text(p.y)});
    rows_.push_back({});
    mark_table_changed();
}

void App::sort_table() {
    // The rows themselves, by their numbers, so that a cell that is not a
    // number keeps its text: by X, then Y, with a blank or unreadable cell
    // after every number (a strict weak order, as std::stable_sort needs).
    auto key = [](const std::string& s) {
        double v = 0.0;
        return parse_cell(s, v) == CellState::Number ? v : NAN;
    };
    auto less = [](double a, double b) { return std::isnan(a) ? false : std::isnan(b) || a < b; };
    std::vector<DataRow> rows;
    for (const auto& r : rows_)
        if (!r.x.empty() || !r.y.empty()) rows.push_back(r);
    auto sorted = rows;
    std::stable_sort(sorted.begin(), sorted.end(), [&](const DataRow& a, const DataRow& b) {
        const double ax = key(a.x), bx = key(b.x);
        if (less(ax, bx) || less(bx, ax)) return less(ax, bx);
        return less(key(a.y), key(b.y));
    });
    const bool same = std::equal(rows.begin(), rows.end(), sorted.begin(),
                                 [](const DataRow& a, const DataRow& b) { return a.x == b.x && a.y == b.y; });
    if (same) return;  // already in order: the results stay
    rows_ = std::move(sorted);
    rows_.push_back({});
    mark_table_changed();
}

void App::cite(int k, std::string citation) {
    auto& r = runs_[static_cast<size_t>(k)];
    r.citation = std::move(citation);
    r.cited = kin::clean_data(k == current_ ? table_points() : points_of(r.rows));
    double level = 0.0;
    r.citedLevel = parse_cell(r.level, level) == CellState::Number ? std::optional(level) : std::nullopt;
}

std::string App::citation(int k) const {
    const auto& r = runs_[static_cast<size_t>(k)];
    if (r.citation.empty()) return {};
    double level = 0.0;
    const bool hasLevel = parse_cell(r.level, level) == CellState::Number;
    if (hasLevel != r.citedLevel.has_value() || (hasLevel && level != *r.citedLevel)) return {};
    const auto now = kin::clean_data(k == current_ ? table_points() : points_of(r.rows));
    const bool same = std::equal(now.begin(), now.end(), r.cited.begin(), r.cited.end(),
                                 [](const kin::Point& a, const kin::Point& b) { return a.x == b.x && a.y == b.y; });
    return same ? r.citation : std::string();
}

App::TableSnapshot App::snapshot_table() const {
    TableSnapshot s;
    s.rows = rows_;
    while (!s.rows.empty() && s.rows.back().x.empty() && s.rows.back().y.empty()) s.rows.pop_back();
    s.source = dataSource_;
    s.run = dataRun_;
    const auto& r = runs_[static_cast<size_t>(current_)];
    s.sourceNumber = r.sourceNumber;
    s.name = r.name;
    s.level = r.level;
    s.levelName = levelName_;
    s.fitError = r.error;
    s.analysis = analysis_;
    s.analysisRun = analysisRun_;
    s.stale = stale_;
    s.joint = joint_;
    return s;
}

void App::restore_table(TableSnapshot s) {
    rows_ = std::move(s.rows);
    rows_.push_back({});
    mark_table_changed();  // also closes the message
    dataSource_ = std::move(s.source);
    dataRun_ = s.run;
    auto& r = runs_[static_cast<size_t>(current_)];
    r.sourceNumber = s.sourceNumber;
    r.name = std::move(s.name);
    r.level = std::move(s.level);
    r.error = std::move(s.fitError);
    levelName_ = std::move(s.levelName);
    // The same data and results as before, so they are as current as they were.
    analysis_ = std::move(s.analysis);
    analysisRun_ = s.analysisRun;
    stale_ = s.stale;
    joint_ = s.joint && analysis_.has_value();
    reportWritten_ = false;
    refitPlot_ = true;
}

void App::paste_table_from_clipboard() {
    // In the browser the text arrives later, through handle_file_results().
    if (auto text = request_clipboard_text()) apply_pasted_text(*text);
}

void App::apply_pasted_text(const std::string& text) {
    if (text.empty()) {
        error(kIsWeb ? "Allow clipboard access and copy data to paste." : "The clipboard is empty.");
        return;
    }
    import_text(text, {}, true, true);
}

void App::open_table_file(const std::filesystem::path& path) {
    const auto text = kin::read_text_file(path);
    if (!text) {
        error("Can't open " + path_to_utf8(path.filename()) + ".", path_to_utf8(path));
        return;
    }
    const auto parsed = kin::parse_run_table(*text);
    if (!parsed.file) error(parsed.error, path_to_utf8(path));
    else read_into_run(path, parsed.file->table_rows());
}

void App::read_into_run(const std::filesystem::path& path, const std::vector<kin::Point>& pts,
                        const kin::SpreadsheetFile* exported) {
    if (pts.empty()) {
        error(path_to_utf8(path.filename()) + " does not contain two columns of numbers.", path_to_utf8(path));
        return;
    }
    if (exported && runs_.size() > 1 && exported->runs.front().level &&
        exported->levelName != level_heading()) {
        error("The imported level uses a different quantity or unit. Match the levels before combining runs.");
        return;
    }
    // The run's table as it was can be put back from the status bar.
    auto before = snapshot_table();
    set_table(pts);
    tablePath_ = path;
    dataSource_ = path.empty() ? "Clipboard" : path_to_utf8(path.filename());
    auto& run = runs_[static_cast<size_t>(current_)];
    run.sourceNumber.reset();
    if (exported) {
        const auto& original = exported->runs.front();
        run.name = original.name;
        run.sourceNumber = original.sourceNumber;
        run.level = original.level ? number_text(*original.level) : "";
        if (runs_.size() == 1) levelName_ = exported->levelName;
        level_changed();
    }
    dataRun_ = run.sourceNumber;
    const size_t count = kin::clean_data(pts).size();
    Notice n;
    n.text = dataSource_ + " read into " + run_label(current_) + ". " + std::to_string(count) + " complete pairs, " +
             std::to_string(pts.size() - count) + " incomplete.";
    if (!before.rows.empty()) {
        n.undo = [this, before = std::move(before)]() mutable { restore_table(std::move(before)); };
        n.undoTooltip = "Put back the data the run had";
    }
    notice_ = std::move(n);
}

void App::import_data_file(const std::filesystem::path& path, bool ask) {
    auto text = kin::read_text_file(path);
    if (!text) error("Can't open " + path_to_utf8(path.filename()) + ".", path_to_utf8(path));
    else import_text(std::move(*text), path, ask, true);
}

void App::open_example(const kin::Example& e) {
    // An example is a new analysis, in place of the data there is. The
    // reference is safe to keep: e is in core/examples.cpp's static table.
    confirm_replace("Opening the example", [this, &e]() { load_example(e); });
}

void App::load_example(const kin::Example& e) {
    using Kind = kin::ExampleKind;
    const auto path = exeDir_ / "examples" / path_from_utf8(std::string(e.file));
    if (e.kind == Kind::Analysis) {
        open_analysis_file(path, false);  // with its own equation and settings
    } else {
        // The example's settings, with none left over from the analysis
        // before: an [E]t of another enzyme would give a wrong kcat. (The
        // fitting method is kept.)
        auto text_of = [](double v) { return v > 0.0 ? number_text(v) : std::string(); };
        guess_ = kin::GuessMode::Automatic;
        maxIterations_ = 0;
        weighting_ = e.weighting;
        enzymeText_ = text_of(e.enzyme);
        rateTime_ = kin::TimeUnit::Minute;
        assaySubstrateText_ = text_of(e.assaySubstrate);
        assayKmText_ = text_of(e.assayKm);
        xUnit_ = std::string(e.xUnit);
        yUnit_ = std::string(e.yUnit);
        if (e.kind == Kind::Runs || e.kind == Kind::RunsInRows) {
            import_runs_file(path, false, e.model);
        } else {
            replace_runs({});
            set_model(e.model);
            if (e.kind == Kind::Plate) {
                // The plate has the velocities only, and the classic interface
                // keeps the table's [I] for each dataset: the first one's
                // velocities go beside them. (mpaCount is a saved setting:
                // the example leaves it at 8.)
                import_mpa(path);
                if (!notice_ || !notice_->isError) {  // else mpaText is still the last file's
                    const std::vector<double> conc = {0.0, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0};
                    import_.mpaCount = static_cast<int>(conc.size());
                    const auto first = kin::parse_mpa_dataset(import_.mpaText, 1, import_.mpaCount);
                    std::vector<kin::Point> pts;
                    for (size_t i = 0; i < conc.size() && i < first.y.size(); ++i)
                        pts.push_back({conc[i], first.y[i]});
                    set_table(pts);
                    dataSource_ = path_to_utf8(path.filename()) + ", dataset 1";
                    classicRequested_ = true;
                }
            } else {
                open_table_file(path);
            }
            requestedTab_ = Tab::Data;
        }
        calcInput_ = std::string(e.calculate);
        calcInputIsX_ = false;
        fitOpen_ = !fit_settings_are_default();
    }
    if (!notice_ || !notice_->isError)
        for (int k = 0; k < static_cast<int>(runs_.size()); ++k) cite(k, std::string(e.citation));
    // Saving asks for a file, and leaves the example as it is.
    analysisPath_.clear();
    tablePath_.clear();
    // The example's description, unless opening it failed.
    if (!notice_ || !notice_->isError) info(std::string(e.title) + ". " + std::string(e.about));
    commit_run();
    if (!has_error()) remember_analysis();
}

App::AnalysisSettings App::analysis_settings() const {
    return {model_, params_, method_, guess_, maxIterations_, weighting_, rateTime_,
            enzymeText_, assaySubstrateText_, assayKmText_, levelName_, xUnit_, yUnit_};
}

// The exact same flag is used for change detection and for refitting on open.
bool App::fitted_for_save(int k) const {
    const auto* fit = run_analysis(k);
    if (!fit || run_stale(k) || fit->fit.status != kin::FitStatus::Converged) return false;
    if (!joint_) return true;
    const auto& r = runs_[static_cast<size_t>(k)];
    double value = 0.0;
    if (parse_cell(r.level, value) != CellState::Number) return false;
    const auto& rows = k == current_ ? rows_ : r.rows;
    return std::any_of(rows.begin(), rows.end(), [&](const auto& row) {
        return parse_cell(row.x, value) == CellState::Number && parse_cell(row.y, value) == CellState::Number;
    });
}

// Ignore the grid's spare rows. Keep invalid text and partial rows so even
// an unfinished edit is protected, and undoing a change can restore clean state.
static size_t entered_rows(const std::vector<DataRow>& rows) {
    size_t n = rows.size();
    while (n && rows[n - 1].x.empty() && rows[n - 1].y.empty()) --n;
    return n;
}

void App::remember_analysis() {
    savedSettings_ = analysis_settings();
    savedRuns_.clear();
    for (int k = 0; k < static_cast<int>(runs_.size()); ++k) {
        const auto& r = runs_[static_cast<size_t>(k)];
        const auto& rows = k == current_ ? rows_ : r.rows;
        savedRuns_.push_back({r.name, r.level, rows, fitted_for_save(k), r.sourceNumber, r.error, citation(k)});
        savedRuns_.back().rows.resize(entered_rows(rows));
    }
}

bool App::has_unsaved_changes() const {
    if (savedRuns_.size() != runs_.size() || savedSettings_ != analysis_settings()) return true;
    for (size_t k = 0; k < runs_.size(); ++k) {
        const auto& saved = savedRuns_[k];
        const auto& r = runs_[k];
        const auto& rows = static_cast<int>(k) == current_ ? rows_ : r.rows;
        if (r.sourceNumber != saved.sourceNumber || r.error != saved.fitError ||
            citation(static_cast<int>(k)) != saved.citation ||
            r.name != saved.name || r.level != saved.level || saved.fitted != fitted_for_save(static_cast<int>(k)) ||
            saved.rows.size() != entered_rows(rows) || !std::equal(saved.rows.begin(), saved.rows.end(), rows.begin()))
            return true;
    }
    return false;
}

// True for a known name, even when the example waits for the user to agree.
bool App::open_example_named(const std::string& name) {
    const auto* e = kin::example_named(name);
    if (e) open_example(*e);
    return e != nullptr;
}

void App::save_table(const std::filesystem::path& path) {
    if (!validate_cells(false)) return;
    const auto& def = kin::model_def(model_);
    if (!kin::write_text_file(path, kin::format_xy_table(table_points(), def.xName, def.yName), false)) {
        error("Can't write " + path_to_utf8(path.filename()) + ".", path_to_utf8(path));
        return;
    }
    tablePath_ = path;
    dataSource_ = path_to_utf8(path.filename());
    file_written(path);
}

// ===========================================================================
// Units
// ===========================================================================

std::string App::unit_of(kin::Role role, kin::ModelId model) const {
    return kin::parameter_unit(model, role, xUnit_, yUnit_);
}

std::string App::x_heading(kin::ModelId model) const {
    const auto& def = kin::model_def(model);
    const bool fixedUnit = def.family == kin::Family::Arrhenius;  // T (°C)
    return std::string(def.xName) + (xUnit_.empty() || fixedUnit ? std::string() : " (" + xUnit_ + ")");
}

std::string App::y_heading(kin::ModelId model) const {
    const auto& def = kin::model_def(model);
    const bool log = def.family == kin::Family::Arrhenius;  // log10(v)
    return std::string(def.yName) + (yUnit_.empty() || log ? std::string() : " (" + yUnit_ + ")");
}

// ===========================================================================
// Fitting
// ===========================================================================

kin::AnalysisRequest App::make_request(std::vector<kin::Point> data) const {
    kin::AnalysisRequest r;
    r.model = model_;
    r.data = std::move(data);
    r.params = params_;
    r.method = method_;
    r.guess = guess_;
    r.maxIterations = maxIterations_;
    r.weighting = weighting_;
    r.enzyme = enzyme();
    r.rateTime = rateTime_;
    r.assaySubstrate = assay_substrate();
    r.assayKm = assay_km();
    return r;
}

namespace {

// A typed concentration: 0, meaning none, unless it is a positive number.
double positive_or_zero(const std::string& text) {
    double v = 0.0;
    return parse_cell(text, v) == CellState::Number && v > 0.0 ? v : 0.0;
}

}  // namespace

double App::enzyme() const { return positive_or_zero(enzymeText_); }
double App::assay_substrate() const { return positive_or_zero(assaySubstrateText_); }
double App::assay_km() const { return positive_or_zero(assayKmText_); }

void App::enzyme_changed() {
    invalidate_outputs();
    // Only derived quantities depend on them (tight binding's [E]t aside,
    // which is fitted with): every run's results take the new values at once.
    auto update = [this](kin::Analysis& a) {
        a.request.enzyme = enzyme();
        a.request.rateTime = rateTime_;
        a.request.assaySubstrate = assay_substrate();
        a.request.assayKm = assay_km();
    };
    // Copies held for Undo, in notice_, are not updated, so the notice goes:
    // its Undo would bring back results for the old values.
    notice_.reset();
    for (auto& r : runs_)
        if (r.analysis) update(*r.analysis);
    if (analysis_) update(*analysis_);
    // Tight binding's results were fitted with [E]t: no longer, once it
    // changes (or the time unit or assay values, which it does not use).
    if (kin::param_index(model_, kin::Role::EnzymeConc)) mark_stale();
}

bool App::set_batch_enzyme(const std::string& text, kin::TimeUnit unit) {
    if (const auto index = kin::param_index(model_, kin::Role::EnzymeConc)) {
        const auto& e = params_[static_cast<size_t>(*index)];
        double value = 0;
        if (e.fixed && e.value > 0 && (parse_cell(text, value) != CellState::Number || value != e.value)) {
            error("--enzyme conflicts with the project's fixed [E]t of " + number_text(e.value) +
                  ". Clear the fixed override first or supply the same concentration.");
            return false;
        }
    }
    set_enzyme(text, unit);
    return true;
}

std::string App::assay_problem() const {
    for (const auto* field : {&enzymeText_, &assaySubstrateText_, &assayKmText_}) {
        double value = 0;
        if (parse_cell(*field, value) == CellState::Invalid || value < 0) {
            const char* name = field == &enzymeText_ ? "enzyme concentration" :
                               field == &assaySubstrateText_ ? "assay substrate concentration" : "assay Km";
            return std::string("Correct the ") + name + ". Enter a nonnegative number or leave it blank.";
        }
    }
    return {};
}

bool App::prepare_for_classic() {
    cancel_table_paste();
    classicRequested_ = false;
    if (!validate_analysis(false)) return false;
    commit_run();
    // The classic data grid holds 500 pairs (classic MAX_VALUES): with more,
    // it would load the first 500 and write only those back.
    constexpr size_t kClassicMaxPairs = 500;
    size_t pairs = 0;
    for (const auto& p : table_points()) pairs += std::isfinite(p.x) && std::isfinite(p.y);
    if (pairs > kClassicMaxPairs) {
        error("The classic interface's data grid holds 500 pairs, and this run has " + std::to_string(pairs) +
              ". Show a run with fewer to use it.");
        return false;
    }
    // Both the equation chosen and that of the results shown must be v3.51's.
    const auto shown = analysis_ ? analysis_->model() : model_;
    if (kin::in_v351(model_) && kin::in_v351(shown)) return true;
    const auto added = kin::in_v351(model_) ? shown : model_;
    error(std::string("The classic interface has v3.51's equations only (a to k). Choose one of them, and fit, to use "
                      "it; ") +
          equation_name(added) + " was added in version 4.");
    return false;
}

bool App::validate_analysis(bool allRuns, bool checkLevels) {
    if (const auto problem = assay_problem(); !problem.empty()) {
        error(problem);
        return false;
    }
    return validate_cells(allRuns, checkLevels);
}

bool App::validate_cells(bool allRuns, bool checkLevels) {
    for (int k = 0; k < static_cast<int>(runs_.size()); ++k) {
        if (!allRuns && k != current_) continue;
        const auto& run = runs_[static_cast<size_t>(k)];
        double value = 0.0;
        if (checkLevels && parse_cell(run.level, value) == CellState::Invalid) {
            error(run_label(k) + " has an invalid level. Correct it on the Runs tab.");
            requestedTab_ = Tab::Runs;
            return false;
        }
        const auto& rows = k == current_ ? rows_ : run.rows;
        for (size_t i = 0; i < rows.size(); ++i) {
            const bool badX = parse_cell(rows[i].x, value) == CellState::Invalid;
            if (!badX && parse_cell(rows[i].y, value) != CellState::Invalid) continue;
            select_run(k);
            dataOpen_ = true;
            nextCell_ = {static_cast<int>(i), badX ? 0 : 1};
            auto& failure = runs_[static_cast<size_t>(k)].error;
            failure = run_label(k) + ", row " + std::to_string(i + 1) + ", column " + (badX ? "1" : "2") +
                      " is not a number. Correct the value or clear the cell.";
            error(failure);
            return false;
        }
    }
    return true;
}

kin::AnalysisRequest App::joint_request(int* missingRun) const {
    auto request = make_request({});
    if (missingRun) *missingRun = -1;
    for (int k = 0; k < static_cast<int>(runs_.size()); ++k) {
        const auto& r = runs_[static_cast<size_t>(k)];
        // The run shown's rows are live in rows_; levels are always in runs_.
        const auto pts = kin::clean_data(points_of(k == current_ ? rows_ : r.rows));
        if (pts.empty()) continue;
        double level = 0.0;
        if (parse_cell(r.level, level) != CellState::Number) {
            if (missingRun) *missingRun = k;
            return make_request({});
        }
        for (const auto& p : pts) {
            request.data.push_back(p);
            request.z.push_back(level);
        }
    }
    return request;
}

bool App::request_fit(bool allowFew) {
    const bool together = kin::uses_level(model_);
    if (!validate_analysis(together, together)) return false;
    int missing = -1;
    auto request = together ? joint_request(&missing) : make_request(table_points());
    if (missing >= 0) {
        const std::string z(kin::model_def(model_).zName);
        error(run_label(missing) + " needs its " + z + " to fit all runs together. Enter it on the Runs tab.");
        requestedTab_ = Tab::Runs;
        return false;
    }
    const auto count = together ? request.data.size() : kin::clean_data(request.data).size();
    if (count == 0) {
        showEmptyHint_ = true;
        focusTable_ = true;
        return false;
    }
    if (!allowFew && kin::too_few_points(model_, params_, count)) {
        openFewPoints_ = true;
        return false;
    }
    auto outcome = kin::analyse(request);
    const bool fitted = outcome.analysis && outcome.analysis->fit.status == kin::FitStatus::Converged;
    apply_analysis(std::move(outcome), together ? std::nullopt : dataRun_, together);
    return fitted;
}

// A level change also invalidates any Undo that could restore a joint fit.
void App::level_changed() {
    runsAsImported_ = false;  // rereading the file would lose the entered level
    invalidate_outputs();
    if (kin::uses_level(model_) && notice_ && notice_->undo) notice_.reset();
    if (!joint_) return;
    notice_.reset();  // its Undo would bring back the joint results
    // The results of the runs together no longer describe them.
    analysis_.reset();
    joint_ = false;
    stale_ = false;
    reportWritten_ = false;
    refitPlot_ = true;
}

void App::apply_analysis(kin::AnalysisOutcome outcome, std::optional<int> runNumber, bool together) {
    auto& run = runs_[static_cast<size_t>(current_)];
    invalidate_outputs();
    if (!outcome.analysis) {
        if (analysis_) stale_ = true;
        run.error = outcome.error;
        error(outcome.error);
        return;
    }
    // A fit of the runs together replaces every run's results; a fit of one
    // run replaces those of the runs together, which no other run has then.
    if (together)
        for (auto& r : runs_) {
            r.analysis.reset();
            r.stale = false;
            r.error.clear();
        }
    joint_ = together;
    run.error.clear();
    analysis_ = std::move(outcome.analysis);
    analysisRun_ = runNumber;
    stale_ = false;
    reportWritten_ = false;
    refitPlot_ = true;
    notice_.reset();
    const auto plots = kin::available_plots(analysis_->model());
    if (std::find(plots.begin(), plots.end(), plotType_) == plots.end()) set_plot_type(kin::PlotType::Normal);
    // A fit that did not converge may need other options: show them.
    if (!analysis_->linear && analysis_->fit.status != kin::FitStatus::Converged) fitOpen_ = true;
    requestedTab_ = Tab::Results;  // fit_run stays on the Runs tab
}

// ===========================================================================
// Runs
// ===========================================================================

namespace {

// Table rows for points (NaN as a blank cell), and a blank row to type into.
std::vector<DataRow> rows_of(const std::vector<kin::Point>& pts) {
    std::vector<DataRow> rows;
    for (const auto& p : pts) rows.push_back({number_text(p.x), number_text(p.y)});
    rows.push_back({});
    return rows;
}

Run new_run(int number) { return Run{"Run " + std::to_string(number), {DataRow{}}, "Entered by hand", {}, false, {}, {}}; }

}  // namespace

void App::commit_run() {
    auto& r = runs_[static_cast<size_t>(current_)];
    r.rows = rows_;
    r.source = dataSource_;
    // The results of the runs together stay in analysis_, for every run.
    r.analysis = joint_ ? std::nullopt : analysis_;
    r.stale = !joint_ && stale_;
}

void App::load_run(int k) {
    invalidate_outputs();
    current_ = std::clamp(k, 0, static_cast<int>(runs_.size()) - 1);
    const auto& r = runs_[static_cast<size_t>(current_)];
    rows_ = r.rows;
    if (rows_.empty() || !rows_.back().x.empty() || !rows_.back().y.empty()) rows_.push_back({});
    dataSource_ = r.source;
    if (!joint_) {
        analysis_ = r.analysis;
        stale_ = r.stale;
    }
    dataRun_ = r.sourceNumber;
    analysisRun_ = analysis_ && !joint_ ? r.sourceNumber : std::nullopt;
    reportWritten_ = false;
    refitPlot_ = true;
    hoveredPoint_ = hoverNext_ = -1;
}

// A fit sorts the complete points. Match the nth equal observation in input
// order, including runs at the same level and skipped rows within a run.
std::optional<std::pair<int, int>> App::point_source(int point) const {
    if (point < 0 || !analysis_ || static_cast<size_t>(point) >= analysis_->data.size()) return {};
    const auto& a = *analysis_;
    const auto i = static_cast<size_t>(point);
    const auto& target = a.data[i];
    int nth = 0;
    for (size_t j = 0; j < i; ++j)
        if (a.data[j].x == target.x && a.data[j].y == target.y && (a.z.empty() || a.z[j] == a.z[i])) ++nth;

    for (int k = 0; k < static_cast<int>(runs_.size()); ++k) {
        if (!joint_ && k != current_) continue;
        const auto& run = runs_[static_cast<size_t>(k)];
        double level = 0.0;
        if (!a.z.empty() && (parse_cell(run.level, level) != CellState::Number || level != a.z[i])) continue;
        const auto& rows = k == current_ ? rows_ : run.rows;
        for (size_t r = 0; r < rows.size(); ++r) {
            double x = 0.0, y = 0.0;
            if (parse_cell(rows[r].x, x) == CellState::Number && x == target.x &&
                parse_cell(rows[r].y, y) == CellState::Number && y == target.y && nth-- == 0)
                return std::pair{k, static_cast<int>(r)};
        }
    }
    return {};
}

void App::select_run(int k) {
    if (k < 0 || k >= static_cast<int>(runs_.size())) return;
    if (k == current_) return;
    commit_run();
    load_run(k);
    notice_.reset();  // its Undo would act on the run left
    if (analysis_) {
        const auto plots = kin::available_plots(analysis_->model());
        if (std::find(plots.begin(), plots.end(), plotType_) == plots.end()) set_plot_type(kin::PlotType::Normal);
    }
}

void App::add_run() {
    commit_run();
    runs_.push_back(new_run(static_cast<int>(runs_.size()) + 1));
    load_run(static_cast<int>(runs_.size()) - 1);
    runsAsImported_ = false;  // reading the file again would lose the run
    notice_.reset();
    dataOpen_ = true;
    focusTable_ = true;
    gotoSection_ = Section::Data;
}

void App::delete_run(int k) {
    if (runs_.size() < 2 || k < 0 || k >= static_cast<int>(runs_.size())) return;
    commit_run();
    // The results of the runs together no longer describe them.
    if (joint_) {
        analysis_.reset();
        joint_ = false;
    }
    const int shown = current_;
    const std::string label = run_label(k);
    Run removed = runs_[static_cast<size_t>(k)];  // committed, so with its results
    runs_.erase(runs_.begin() + k);
    runsAsImported_ = false;
    // The run shown stays shown, unless it is the one deleted.
    load_run(k < shown ? shown - 1 : std::min(shown, static_cast<int>(runs_.size()) - 1));
    Notice n;
    n.text = "Deleted " + label + ".";
    n.undoTooltip = "Put the run back";
    // Selecting or adding a run dismisses the notice, so `shown` is still the
    // index to show. The joint results and runsAsImported_ are not put back.
    n.undo = [this, k, shown, removed]() {
        commit_run();
        runs_.insert(runs_.begin() + std::min(k, static_cast<int>(runs_.size())), removed);
        load_run(shown);
    };
    notice_ = std::move(n);
}

void App::clear_all_runs() {
    commit_run();
    const size_t count = runs_.size();
    // Everything the runs bring with them, for Undo.
    struct Saved {
        std::vector<Run> runs;
        int shown;
        std::filesystem::path file;
        std::string text;
        bool table, inRows, asImported;
        std::string calcInput;
        bool calcInputIsX;
        std::string levelName;
        std::optional<kin::Analysis> joint;  // the results of the runs together
        bool jointStale;
    };
    auto before = std::make_shared<Saved>(Saved{runs_, current_, runsFile_, runsText_, runsTable_, runsInRows_,
                                                runsAsImported_, calcInput_, calcInputIsX_, levelName_,
                                                joint_ ? analysis_ : std::nullopt, stale_});
    replace_runs({});
    requestedTab_ = Tab::Runs;
    Notice n;
    n.text = "Cleared " + std::string(count == 1 ? "the run" : "all " + std::to_string(count) + " runs") + ".";
    n.undoTooltip = count == 1 ? "Put the run back" : "Put the runs back";
    // Shared, not moved: std::function needs a copyable closure.
    n.undo = [this, before]() {
        runs_ = before->runs;
        runsFile_ = before->file;
        runsText_ = before->text;
        runsTable_ = before->table;
        runsInRows_ = before->inRows;
        runsAsImported_ = before->asImported;
        calcInput_ = before->calcInput;
        calcInputIsX_ = before->calcInputIsX;
        levelName_ = before->levelName;
        joint_ = before->joint.has_value();
        analysis_ = before->joint;
        stale_ = before->jointStale;
        load_run(before->shown);  // which keeps analysis_ when joint_, else takes the run's
    };
    notice_ = std::move(n);  // after replace_runs, which dismisses messages
}

void App::fit_run(int k) {
    // From the Runs tab, which stays in view (unless the too-few-points
    // question is asked: fitting after it goes to the Results tab).
    select_run(k);
    request_fit();
    if (requestedTab_ == Tab::Results) requestedTab_ = Tab::Runs;
}

bool App::fit_all_runs(bool requireSampleSize) {
    if (kin::uses_level(model_)) return request_fit();
    if (!validate_analysis(true)) return false;
    commit_run();
    if (joint_) {
        analysis_.reset();
        joint_ = false;
    }
    // Every run is fitted from runs_ (just committed), without the
    // too-few-points question; load_run then shows the run shown's results.
    const auto tmpl = make_request({});
    int fitted = 0, failed = 0, unfinished = 0, empty = 0;
    for (auto& r : runs_) {
        auto pts = points_of(r.rows);
        const auto count = kin::clean_data(pts).size();
        if (count == 0) {
            ++empty;
            continue;
        }
        if (requireSampleSize && kin::too_few_points(model_, params_, count)) {
            r.analysis.reset();
            r.error = "Too few points for a reliable fit.";
            ++failed;
            continue;
        }
        auto request = tmpl;
        request.data = std::move(pts);
        auto outcome = kin::analyse(request);
        if (outcome.analysis) {
            r.analysis = std::move(outcome.analysis);
            r.stale = false;
            r.error.clear();
            if (r.analysis->fit.status == kin::FitStatus::Converged) ++fitted;
            else ++unfinished;
        } else {
            // Its earlier results no longer describe it: the Runs tab then
            // says "failed", with the reason, rather than "out of date".
            r.analysis.reset();
            r.stale = false;
            r.error = outcome.error;
            ++failed;
        }
    }
    load_run(current_);
    std::string s = "Fitted " + std::to_string(fitted) + " run" + (fitted == 1 ? "" : "s");
    if (failed > 0) s += "; " + std::to_string(failed) + " could not be fitted (see the Runs tab)";
    if (unfinished > 0) s += "; " + std::to_string(unfinished) + " did not converge";
    if (empty > 0) s += "; " + std::to_string(empty) + " without data";
    info(s + ".");
    if (failed > 0 || unfinished > 0) notice_->isError = true;
    if (analysis_) {
        const auto plots = kin::available_plots(analysis_->model());
        if (std::find(plots.begin(), plots.end(), plotType_) == plots.end()) set_plot_type(kin::PlotType::Normal);
    }
    return fitted > 0 && failed == 0 && unfinished == 0;
}

// A batch has no confirmation dialogs and must account for every run it
// was asked to fit. Never write a report for a partial set of results.
App::BatchResult App::fit_batch(bool all) {
    BatchResult result;
    const bool together = kin::uses_level(model_);
    result.requested = all || together ? static_cast<int>(runs_.size()) : 1;
    if (has_error()) {
        result.problem = error_message();
        return result;
    }
    if (kin::model_def(model_).family == kin::Family::Linear && weighting_ != kin::Weighting::None) {
        result.problem = "Linear regression does not support --weights.";
        return result;
    }
    const bool ok = all ? fit_all_runs(true) : request_fit();
    auto identified = [&](int k) {
        const auto* a = run_analysis(k);
        if (!a) return false;
        if (a->fit.identifiable) return true;
        if (result.problem.empty()) result.problem = run_label(k) + " cannot determine all free parameters independently.";
        return false;
    };
    if (all && !together) {
        for (int k = 0; k < result.requested; ++k) {
            if (fitted_for_save(k) && run_point_count(k) > 0 && identified(k)) ++result.fitted;
            else if (result.problem.empty()) {
                const auto& reason = runs_[static_cast<size_t>(k)].error;
                result.problem = run_label(k) + (reason.empty() ? " has no data or did not converge." : ". " + reason);
            }
        }
    } else if (ok && identified(current_)) {
        if (together) {
            for (int k = 0; k < result.requested; ++k)
                if (run_point_count(k) > 0) ++result.fitted;
            if (result.fitted != result.requested) result.problem = "Some runs have no data for the joint fit.";
        } else result.fitted = 1;
    }
    if (!ok || result.fitted != result.requested) {
        if (result.problem.empty()) {
            if (has_error()) result.problem = error_message();
            else if (openFewPoints_) result.problem = "Too few points for a reliable fit.";
            else result.problem = "No data or the fit did not converge.";
        }
        return result;
    }
    if (report_.file.empty()) return result;

    // A joint fit has one report. A single fit of an opened project must
    // not also append other runs that happened to have saved results.
    const int count = together ? 1 : result.requested;
    for (int i = 0; i < count; ++i) {
        const int k = all ? i : current_;
        if (!append_report(*run_analysis(k), together ? std::nullopt : report_run_number(k), i == 0)) {
            result.problem = error_message();
            break;
        }
        ++result.written;
    }
    return result;
}

std::string App::run_own_name(int k) const {
    if (k < 0 || k >= static_cast<int>(runs_.size())) return {};
    const auto& name = runs_[static_cast<size_t>(k)].name;
    // A plain number, or "Run" and a number ("Run 4", "run #4"), is a run
    // number rather than a name: runs are numbered by their place.
    std::string rest;
    for (char c : name) rest += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (rest.rfind("run", 0) == 0) rest.erase(0, 3);
    rest.erase(0, rest.find_first_not_of(" #"));
    const bool number = !rest.empty() && rest.find_first_not_of("0123456789") == std::string::npos;
    if (name.empty() || number) return {};
    return name;
}

std::string App::run_label(int k) const {
    const std::string own = run_own_name(k);
    const int id = k >= 0 && k < static_cast<int>(runs_.size()) ?
                       runs_[static_cast<size_t>(k)].sourceNumber.value_or(k + 1) : k + 1;
    return "Run " + std::to_string(id) + (own.empty() ? "" : ": " + own);
}

// k is a valid index in the functions below (run_own_name checks).
int App::run_point_count(int k) const {
    const auto& rows = k == current_ ? rows_ : runs_[static_cast<size_t>(k)].rows;
    return static_cast<int>(kin::clean_data(points_of(rows)).size());
}

const kin::Analysis* App::run_analysis(int k) const {
    if (k == current_ || joint_) return analysis_ ? &*analysis_ : nullptr;
    const auto& a = runs_[static_cast<size_t>(k)].analysis;
    return a ? &*a : nullptr;
}

bool App::run_stale(int k) const {
    return k == current_ || joint_ ? stale_ : runs_[static_cast<size_t>(k)].stale;
}

bool App::any_results() const {
    for (int k = 0; k < static_cast<int>(runs_.size()); ++k)
        if (run_analysis(k)) return true;
    return false;
}

bool App::have_data() const {
    for (int k = 0; k < static_cast<int>(runs_.size()); ++k) {
        const auto& rows = k == current_ ? rows_ : runs_[static_cast<size_t>(k)].rows;
        for (const auto& row : rows)
            if (!row.x.empty() || !row.y.empty()) return true;
    }
    return false;
}

std::optional<int> App::report_run_number(int k) const {
    if (const auto id = runs_[static_cast<size_t>(k)].sourceNumber) return id;
    if (runs_.size() > 1) return k + 1;
    return analysisRun_;
}

void App::replace_runs(std::vector<Run> runs) {
    if (runs.empty()) runs.push_back(new_run(1));
    runs_ = std::move(runs);
    levelName_.clear();  // what replaces them says, if anything
    joint_ = false;
    analysis_.reset();
    load_run(0);
    runsFile_.clear();
    runsText_.clear();
    runsAsImported_ = false;
    tablePath_.clear();  // Save data then suggests no file of the analysis before
    notice_.reset();
    dataOpen_ = true;
    calcInput_.clear();
    compareOpen_.reset();
}

void App::confirm_replace(const std::string& what, std::function<void()> action, std::string details) {
    if (pendingReplace_ || afterSave_) return;
    if (!has_unsaved_changes()) {
        action();
        return;
    }
    replaceWhat_ = what;
    replaceDetails_ = std::move(details);
    pendingReplace_ = std::move(action);
    openReplace_ = true;
}

bool App::request_quit() {
    confirm_replace({}, [this]() { quit_ = true; });
    return quit_;
}

void App::resolve_replace(Decision decision) {
    openReplace_ = false;
    auto action = std::exchange(pendingReplace_, {});
    if (!action || decision == Decision::Cancel) return;
    if (decision == Decision::Discard) {
        action();
    } else {
        afterSave_ = std::move(action);
        save_analysis_or_ask();
    }
}

void App::finish_save(const std::filesystem::path& path) {
    // Consume the continuation even when the user cancels or the write fails.
    // A later Ctrl+S must never trigger a previously requested close.
    auto action = std::exchange(afterSave_, {});
    if (!path.empty() && save_analysis(path) && action) action();
}

void App::reset_assay() {
    enzymeText_.clear();
    assaySubstrateText_.clear();
    assayKmText_.clear();
    rateTime_ = kin::TimeUnit::Minute;
    xUnit_.clear();
    yUnit_.clear();
    guess_ = kin::GuessMode::Automatic;
    set_model(model_);  // drop fixed values, starting values and bounds
}

void App::new_analysis() {
    cancel_table_paste();
    confirm_replace("A new analysis", [this]() {
        replace_runs({});
        analysisPath_.clear();
        reset_assay();
        remember_analysis();
        requestedTab_ = Tab::Data;
    });
}

// Runs from a parsed file of runs. Headings such as "5" or "[I] = 5" give
// each run its second concentration, and `levelName` the name they share
// (empty when the levels are unnamed).
static std::vector<Run> runs_from(const kin::SpreadsheetFile& f, kin::MissingValues missing, const std::string& source,
                                  std::string& levelName) {
    std::vector<Run> runs;
    levelName = f.levelName;
    for (const auto& r : f.runs) {
        Run run;
        run.sourceNumber = r.sourceNumber;
        const int number = r.sourceNumber.value_or(static_cast<int>(runs.size()) + 1);
        run.name = r.name.empty() ? "Run " + std::to_string(number) : r.name;
        run.rows = rows_of(f.points(r, missing));
        run.source = source;
        if (r.level) run.level = number_text(*r.level);
        runs.push_back(std::move(run));
    }
    return runs;
}

void App::import_runs_file(const std::filesystem::path& path, bool ask, std::optional<kin::ModelId> model) {
    auto text = kin::read_text_file(path);
    if (!text) error("Can't open " + path_to_utf8(path.filename()) + ".", path_to_utf8(path));
    else import_text(std::move(*text), path, ask, false, model);
}

void App::import_text(std::string text, const std::filesystem::path& path, bool ask, bool intoCurrent,
                      std::optional<kin::ModelId> model) {
    const bool paste = path.empty();
    const std::string name = paste ? "Clipboard" : path_to_utf8(path.filename());
    auto extension = path_to_utf8(path.extension());
    for (char& c : extension) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (extension == ".kinetics" || kin::has_project_signature(text)) {
        open_analysis_text(text, path, ask);
        return;
    }
    const bool table = !kin::is_v351_spreadsheet(text);
    auto parsed = table ? kin::parse_run_table(text) : kin::parse_spreadsheet(text);
    const bool inRows = parsed.tryRows;
    if (inRows) parsed = kin::parse_run_table(text, true);
    if (!parsed.file) {
        error(name + ": " + parsed.error, path_to_utf8(path));
        return;
    }
    if (intoCurrent && table && !inRows && parsed.file->runs.size() == 1) {
        read_into_run(path, parsed.file->table_rows(), parsed.file->explicitLevels ? &*parsed.file : nullptr);
        return;
    }
    const auto missing = table ? kin::MissingValues::Blanks
                               : import_.negativeIsMissing ? kin::MissingValues::Negative : kin::MissingValues::MinusOne;
    std::string levelName;
    auto runs = runs_from(*parsed.file, missing, name, levelName);
    const auto cells = runs.size() * parsed.file->x.size();
    size_t accepted = 0;
    std::string details;
    for (const auto& run : runs) {
        const auto count = kin::clean_data(points_of(run.rows)).size();
        accepted += count;
        if (ask) details += run.name + "   " + std::to_string(count) + " complete, " +
                            std::to_string(parsed.file->x.size() - count) + " missing\n";
    }
    const auto summary = std::to_string(runs.size()) + (runs.size() == 1 ? " run, " : " runs, ") +
                         std::to_string(accepted) + " complete pairs, " +
                         std::to_string(cells - accepted) + " missing";
    if (ask && !model) details += "\nReplacing all runs resets assay inputs, units and parameter settings.";
    auto apply = [this, path, text = std::move(text), table, inRows, missing, runs = std::move(runs),
                  levelName, model, summary]() mutable {
        replace_runs(std::move(runs));
        levelName_ = levelName;
        if (model) set_model(*model);  // bundled examples supply their own assay
        else reset_assay();
        runsFile_ = path;
        runsText_ = std::move(text);
        runsTable_ = table;
        runsInRows_ = inRows;
        runsMissing_ = missing;
        runsAsImported_ = true;
        analysisPath_.clear();
        requestedTab_ = Tab::Runs;
        info("Imported " + summary + ".");
    };
    if (ask) confirm_replace((paste ? "Pasting " : "Importing " + name + " with ") + summary,
                             std::move(apply), std::move(details));
    else apply();
}

void App::reread_runs_file(bool inRows, kin::MissingValues missing) {
    if (!runsAsImported_ || runsText_.empty()) return;
    const std::string name = runsFile_.empty() ? "Clipboard" : path_to_utf8(runsFile_.filename());
    const auto parsed = runsTable_ ? kin::parse_run_table(runsText_, inRows) : kin::parse_spreadsheet(runsText_);
    if (!parsed.file) {
        error(name + ": " + parsed.error, path_to_utf8(runsFile_));
        return;
    }
    std::string levelName;
    auto runs = runs_from(*parsed.file, missing, name, levelName);
    auto apply = [this, runs = std::move(runs), levelName, inRows, missing]() mutable {
        const auto file = runsFile_;
        auto text = std::move(runsText_);
        const auto source = runs_.front().citation;  // of the whole file, however it is read
        replace_runs(std::move(runs));
        levelName_ = levelName;
        for (int k = 0; k < static_cast<int>(runs_.size()); ++k) cite(k, source);
        runsFile_ = file;
        runsText_ = std::move(text);
        runsInRows_ = inRows;
        runsMissing_ = missing;
        runsAsImported_ = true;
    };
    // Editing the rows, names or levels disables rereading altogether.
    // Changing the interpretation after a fit discards that fit.
    if (any_results()) confirm_replace("Rereading " + name, std::move(apply));
    else apply();
}

void App::open_analysis_file(const std::filesystem::path& path, bool ask) {
    const auto text = kin::read_text_file(path);
    if (!text) error("Can't open " + path_to_utf8(path.filename()) + ".", path_to_utf8(path));
    else open_analysis_text(*text, path, ask);
}

void App::open_analysis_text(std::string_view text, const std::filesystem::path& path, bool ask) {
    const auto name = path.empty() ? "Clipboard" : path_to_utf8(path.filename());
    auto parsed = kin::parse_project(text);
    if (!parsed.project) {
        error(name + ": " + parsed.error, path_to_utf8(path));
        return;
    }
    // The pending save (including Save As) can change this same file,
    // even through another spelling of its path. Re-read after the decision.
    if (ask && !path.empty() && has_unsaved_changes()) {
        confirm_replace("Opening " + name, [this, path]() { open_analysis_file(path, false); });
        return;
    }
    auto apply = [this, path, name, p = std::move(*parsed.project)]() {
        std::vector<Run> runs;
        std::vector<bool> fitted;  // parallel to runs_ below: parse_project gives at least one run
        for (const auto& r : p.runs) {
            Run run;
            run.name = r.name;
            run.rows = rows_of(r.points);
            run.source = name;
            run.sourceNumber = r.sourceNumber;
            if (!batchInput_) run.error = r.fitError;
            if (r.level) run.level = number_text(*r.level);
            runs.push_back(std::move(run));
            fitted.push_back(!batchInput_ && r.fitted);
        }
        replace_runs(std::move(runs));
        for (size_t k = 0; k < p.runs.size(); ++k) cite(static_cast<int>(k), p.runs[k].citation);
        levelName_ = p.levelName;
        set_model(p.model);
        params_ = p.params;  // parse_project gives one per parameter of p.model
        method_ = p.method;
        guess_ = p.guess;
        maxIterations_ = p.maxIterations;
        weighting_ = p.weighting;
        enzymeText_ = p.enzyme > 0.0 ? number_text(p.enzyme) : std::string();
        rateTime_ = p.rateTime;
        assaySubstrateText_ = p.assaySubstrate > 0.0 ? number_text(p.assaySubstrate) : std::string();
        assayKmText_ = p.assayKm > 0.0 ? number_text(p.assayKm) : std::string();
        xUnit_ = p.xUnit;
        yUnit_ = p.yUnit;
        fitOpen_ = !fit_settings_are_default();
        // Only current results are marked for refitting by save_analysis().
        const bool together = kin::uses_level(model_);
        const auto tmpl = make_request({});
        for (size_t k = 0; k < runs_.size() && !together; ++k) {
            if (!fitted[k]) continue;
            auto request = tmpl;
            request.data = points_of(runs_[k].rows);
            auto outcome = kin::analyse(request);
            if (!outcome.analysis) runs_[k].error = outcome.error;
            else {
                runs_[k].error = outcome.analysis->fit.status == kin::FitStatus::Converged ?
                                 std::string() : outcome.analysis->fit.message;
                runs_[k].analysis = std::move(outcome.analysis);
            }
        }
        load_run(0);
        if (together && std::find(fitted.begin(), fitted.end(), true) != fitted.end())
            request_fit(true);  // revalidate all levels even in older projects
        if (!together) {
            std::string failures;
            for (size_t k = 0; k < runs_.size(); ++k)
                if (!runs_[k].error.empty())
                    failures += run_label(static_cast<int>(k)) + " — " + runs_[k].error + "\n";
            if (!failures.empty()) {
                requestedTab_ = Tab::Runs;
                error("Opened " + name + " with failed fits. Review the Runs tab before reporting.", failures);
            }
        }
        analysisPath_ = path;
        if (!path.empty()) remember_analysis();  // a pasted analysis still needs saving
        if (!has_error()) requestedTab_ = any_results() ? Tab::Results : Tab::Data;
        save_settings();  // the file's equation and fitting options become the preferences
        // Unless the joint fit above failed: its error stays in the status bar.
        if (!has_error()) info(path.empty() ? "Pasted the analysis." : "Opened " + name + ".", path_to_utf8(path));
    };
    if (ask) confirm_replace("Opening " + name, std::move(apply));
    else apply();
}

bool App::save_analysis(const std::filesystem::path& path) {
    if (!validate_analysis(true, true)) return false;
    commit_run();
    kin::Project p;
    p.model = model_;
    p.params = params_;
    p.method = method_;
    p.guess = guess_;
    p.maxIterations = maxIterations_;
    p.weighting = weighting_;
    p.enzyme = enzyme();
    p.rateTime = rateTime_;
    p.assaySubstrate = assay_substrate();
    p.assayKm = assay_km();
    p.levelName = levelName_;
    p.xUnit = xUnit_;
    p.yUnit = yUnit_;
    for (int k = 0; k < static_cast<int>(runs_.size()); ++k) {
        const auto& r = runs_[static_cast<size_t>(k)];
        double level = 0.0;
        const bool hasLevel = parse_cell(r.level, level) == CellState::Number;
        p.runs.push_back(kin::ProjectRun{r.name, points_of(r.rows), fitted_for_save(k),
                                         hasLevel ? std::optional<double>(level) : std::nullopt,
                                         r.sourceNumber, r.error, citation(k)});
    }
    const auto text = kin::format_project(p);
    if (const auto check = kin::parse_project(text); !check.project) {
        error("Cannot save the analysis. " + check.error);
        return false;
    }
    if (!kin::write_text_file(path, text, false)) {
        error("Can't write " + path_to_utf8(path.filename()) + ".", path_to_utf8(path));
        return false;
    }
    analysisPath_ = path;
    file_written(path);
    remember_analysis();
    info("Saved the analysis as " + path_to_utf8(path.filename()) + ".", path_to_utf8(path));
    return true;
}

// Suggests the analysis's file name, else the imported file's as .kinetics.
void App::ask_analysis_file() {
    const std::string name = !analysisPath_.empty() ? path_to_utf8(analysisPath_.filename())
                             : !runsFile_.empty()   ? path_to_utf8(runsFile_.stem()) + ".kinetics"
                                                    : std::string("analysis.kinetics");
    show_save_dialog(FilePurpose::SaveAnalysis, default_dir() + name);
}

void App::save_analysis_or_ask() {
    // In the browser every save is a download, named each time.
    if (analysisPath_.empty() || kIsWeb) ask_analysis_file();
    else finish_save(analysisPath_);
}

void App::export_runs(const std::filesystem::path& path) {
    if (!validate_cells(true, true)) return;
    commit_run();
    std::vector<kin::NamedPoints> runs;
    for (int k = 0; k < static_cast<int>(runs_.size()); ++k) {
        const auto& r = runs_[static_cast<size_t>(k)];
        for (const auto& row : r.rows) {
            double value = 0;
            const bool x = parse_cell(row.x, value) == CellState::Number;
            const bool y = parse_cell(row.y, value) == CellState::Number;
            if (x != y) {
                error(run_label(k) + " has an incomplete pair. Complete it or save the analysis to keep partial rows.");
                return;
            }
        }
        double level = 0.0;
        const bool given = parse_cell(r.level, level) == CellState::Number;
        runs.push_back({r.name.empty() ? "Run " + std::to_string(k + 1) : r.name, points_of(r.rows),
                        given ? std::optional<double>(level) : std::nullopt, r.sourceNumber});
    }
    if (!kin::write_text_file(path, kin::format_run_table(runs, x_heading(model_), level_heading()), false)) {
        error("Can't write " + path_to_utf8(path.filename()) + ".", path_to_utf8(path));
        return;
    }
    file_written(path);
    info("Saved " + std::to_string(runs.size()) + " run" + (runs.size() == 1 ? "" : "s") + " as " +
             path_to_utf8(path.filename()) + ", a table with a run in each column.",
         path_to_utf8(path));
}

// ===========================================================================
// The classic interface's file of runs
// ===========================================================================

void App::import_spreadsheet(const std::filesystem::path& path) {
    const auto text = kin::read_text_file(path);
    if (!text) {
        error("Can't open " + path_to_utf8(path.filename()) + ".", path_to_utf8(path));
        return;
    }
    // v3.51's print-to-file format, or a table with a run in each column
    // (not in rows, unlike import_runs_file).
    const bool table = !kin::is_v351_spreadsheet(*text);
    auto parsed = table ? kin::parse_run_table(*text, false) : kin::parse_spreadsheet(*text);
    if (!parsed.file) {
        error(path_to_utf8(path.filename()) + ": " + parsed.error, path_to_utf8(path));
        return;
    }
    // A new file: the classic interface's batch results of the last one go.
    import_.type = ImportType::Spreadsheet;
    import_.path = path;
    import_.sheet = std::move(parsed.file);
    import_.table = table;
    import_.runsInRows = false;
    import_.tableText = table ? *text : std::string();
    import_.mpaText.clear();
    import_.selectedRun = import_.sheet->runs.front().number;  // a parsed file has at least one run
    batch_ = BatchState{};
    batch_.firstRun = import_.selectedRun;
}

// The file is not checked here: each dataset is parsed when the classic
// interface reads it.
void App::import_mpa(const std::filesystem::path& path) {
    const auto text = kin::read_text_file(path);
    if (!text) {
        error("Can't open " + path_to_utf8(path.filename()) + ".", path_to_utf8(path));
        return;
    }
    import_.type = ImportType::Mpa;
    import_.path = path;
    import_.sheet.reset();
    import_.mpaText = *text;
    import_.selectedRun = 1;
    batch_ = BatchState{};
}

// ===========================================================================
// Reports
// ===========================================================================

// The numbering, date and units of the next report.
kin::ReportContext App::report_context(std::optional<int> runNumber, bool firstInFile) const {
    kin::ReportContext ctx;
    ctx.sequenceNumber = report_.nextNumber;
    ctx.runNumber = runNumber;
    ctx.today = kin::today_string();
    ctx.firstInFile = firstInFile;
    ctx.xUnit = xUnit_;
    ctx.yUnit = yUnit_;
    ctx.rounded = true;
    return ctx;
}

// A combined report must not silently include an old fit or skip a failed one.
std::string App::report_problem() const {
    if (const auto problem = assay_problem(); !problem.empty()) return problem;
    for (int k = 0; k < static_cast<int>(runs_.size()); ++k) {
        if (!runs_[static_cast<size_t>(k)].error.empty())
            return run_label(k) + " could not be fitted. Correct the problem and fit again before reporting.";
        const auto* a = run_analysis(k);
        if (!a) continue;
        if (a->reportable(run_stale(k))) continue;
        if (run_stale(k)) return "Some results are out of date. Fit again before reporting.";
        return run_label(k) + " did not converge. Check the fit before reporting.";
    }
    return {};
}

// The report of every run that has results, one after another (one line
// each in the short format), numbered as write_report would number them.
std::string App::current_report_text(bool forFile) const {
    if (!report_problem().empty()) return {};
    // (The error_code overloads: a file that cannot be checked counts as new, rather than throwing.)
    std::error_code ec;
    const bool first = forFile ? (report_.newFile || !std::filesystem::exists(report_.file, ec) ||
                                  std::filesystem::file_size(report_.file, ec) == 0)
                               : true;
    std::string text;
    int n = 0;
    // The results of the runs together are one report.
    for (int k = 0; k < (joint_ ? 1 : static_cast<int>(runs_.size())); ++k) {
        const auto* a = run_analysis(k);
        if (!a) continue;
        auto ctx = report_context(joint_ ? std::nullopt : report_run_number(k), first && n == 0);
        ctx.sequenceNumber = report_.nextNumber + n;
        text += kin::format_report(*a, report_.options, ctx);
        ++n;
    }
    return text;
}

void App::choose_report_file() {
    show_save_dialog(FilePurpose::ReportFile,
                     report_.file.empty() ? default_dir() + "results.txt" : path_to_utf8(report_.file));
}

bool App::append_report(const kin::Analysis& a, std::optional<int> runNumber, bool first) {
    std::error_code ec;
    // (file_size gives -1, not 0, on an error.)
    const bool empty = !std::filesystem::exists(report_.file, ec) || std::filesystem::file_size(report_.file, ec) == 0;
    const auto ctx = report_context(runNumber, first && (report_.newFile || empty));
    if (!ctx.firstInFile) {
        std::ifstream file(report_.file, std::ios::binary);
        if (!kin::compatible_report(file, a, report_.options, ctx)) {
            error("Can't append to this report. Check the format, columns and units or start a new file in Report options.",
                  path_to_utf8(report_.file));
            return false;
        }
    }
    const auto text = kin::format_report(a, report_.options, ctx);
    if (ec || (report_.exclusiveCreate ? !kin::create_text_file(report_.file, text)
                                      : !kin::write_text_file(report_.file, text, !report_.newFile))) {
        error(report_.exclusiveCreate ? "Could not create the report. Check whether the file already exists."
                                      : "Can't write " + path_to_utf8(report_.file.filename()) + ".",
              path_to_utf8(report_.file));
        return false;
    }
    report_.exclusiveCreate = false;
    report_.newFile = false;
    ++report_.nextNumber;
    return true;
}

void App::write_report() {
    if (const auto problem = report_problem(); !problem.empty()) {
        error(problem);
        return;
    }
    if (!any_results()) {
        error("There are no results to report yet: fit the data first (F5).");
        return;
    }
    if (report_.file.empty()) {
        // handle_file_results writes it once a file is chosen.
        pendingReport_ = PendingReport::Current;
        choose_report_file();
        return;
    }
    // Every run with results, in order; or the one result of the runs together.
    // A failure stops the write, after the reports already appended.
    int written = 0;
    for (int k = 0; k < (joint_ ? 1 : static_cast<int>(runs_.size())); ++k) {
        const auto* a = run_analysis(k);
        if (!a) continue;
        if (!append_report(*a, joint_ ? std::nullopt : report_run_number(k), written == 0)) return;
        ++written;
    }
    report_.status = (written == 1 ? std::string("Report") : std::to_string(written) + " reports") + " written to " +
                     path_to_utf8(report_.file.filename()) + ".";
    file_written(report_.file);  // web: downloads the whole report file
    reportWritten_ = true;
    info(report_.status, path_to_utf8(report_.file));  // seen from any tab (Alt+P)
}

void App::copy_report() {
    if (const auto problem = report_problem(); !problem.empty()) {
        error(problem);
        return;
    }
    const auto text = current_report_text(false);
    if (text.empty()) {
        error("There are no results to report yet: fit the data first (F5).");
        return;
    }
    ImGui::SetClipboardText(text.c_str());
    report_.status = "Report copied to the clipboard.";
    info(report_.status);
}

std::string App::current_results_text(char separator) const {
    if (!assay_problem().empty()) return {};
    if (!analysis_ || !analysis_->reportable(stale_)) return {};
    const auto& a = *analysis_;
    const auto& def = kin::model_def(a.model());
    const bool levels = !a.z.empty();
    const std::string rateUnit = def.family == kin::Family::Arrhenius ? "" : yUnit_;

    std::string text;
    auto row = [&](const std::vector<std::string>& fields) { append_row(text, separator, fields); };
    row({"Equation", plain_model_label(a.model(), a.request.params)});
    row({"Fit status", a.fit.nFree == 0 ? "Fixed curve evaluated" :
                       a.fit.identifiable ? "Converged" : "Converged with unidentifiable parameters"});
    row({"Weighting", kin::weighting_name(a.linear ? kin::Weighting::None : a.request.weighting)});
    row({"Points", std::to_string(a.fit.n)});
    row({"Run", joint_ ? "All runs fitted together" : run_label(current_)});
    row({});
    row({"Parameter", "Value", "SD", "Relative SD (%)", "Unit", "95% lower", "95% upper",
         "Lower bound", "Upper bound", "Status"});
    auto rows = a.parameter_rows();
    const size_t own = rows.size();
    for (auto& r : a.derived_quantities()) rows.push_back(std::move(r));
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i];
        std::string unit, lower, upper;
        if (i < def.params.size()) {
            unit = unit_of(def.params[i].role, a.model());
            if (!r.fixed && !a.linear) {
                lower = number_text(a.request.params[i].min);
                upper = number_text(a.request.params[i].max);
            }
        } else if (i >= own) unit = kin::fill_x_unit(r.unit, xUnit_, def.xName);
        const auto* status = r.fixed ? "Fixed" : r.derived ? (r.atBound ? "Derived (input at limit)" : "Derived")
                                                            : r.atBound ? "At limit" : "Fitted";
        row({r.name, number_text(r.value), r.fixed ? "" : number_text(r.sd),
             !r.fixed && r.value != 0.0 ? number_text(std::fabs(r.sd * 100.0 / r.value)) : "",
             unit, number_text(r.lo), number_text(r.hi), lower, upper, status});
    }
    row({a.weights.empty() ? "Residual SD" : "Weighted residual SD", number_text(a.fit.stdDev), "", "", rateUnit});
    if (!a.weights.empty()) row({"2 weighted residual SDs", number_text(2 * a.fit.stdDev), "", "", rateUnit});
    row({});

    // Joint fits sort the observations by level, X and Y. Even identical
    // observations at a shared level must retain their separate run numbers.
    std::map<std::tuple<double, double, double>, std::vector<int>> sources;
    if (levels) {
        for (int k = static_cast<int>(runs_.size()) - 1; k >= 0; --k) {
            const auto& run = runs_[static_cast<size_t>(k)];
            double z = 0;
            if (parse_cell(run.level, z) != CellState::Number) continue;
            for (const auto& p : kin::clean_data(points_of(k == current_ ? rows_ : run.rows)))
                sources[{z, p.x, p.y}].push_back(k);
        }
    }
    const auto y = y_heading(a.model());
    std::vector<std::string> headings{"Point", x_heading(a.model())};
    if (levels) headings.emplace_back(def.zName);
    headings.insert(headings.end(), {y, "Fitted " + y, "Residual", "Run number", "Run name", "Weight"});
    if (!a.weights.empty()) headings.insert(headings.end(), {"Weighted residual", "Flagged (absolute >= 2 SD)"});
    row(headings);
    for (size_t i = 0; i < a.data.size(); ++i) {
        const auto& p = a.data[i];
        std::vector<std::string> fields{std::to_string(i + 1), number_text(p.x)};
        int run = current_;
        if (levels) {
            fields.push_back(number_text(a.z[i]));
            auto& matches = sources[{a.z[i], p.x, p.y}];
            if (matches.empty()) return {};  // the grid no longer describes this fit
            run = matches.back();
            matches.pop_back();
        }
        fields.insert(fields.end(), {number_text(p.y),
                                     i < a.yhat.size() ? number_text(a.yhat[i]) : "",
                                     i < a.resid.size() ? number_text(a.resid[i]) : "",
                                     std::to_string(report_run_number(run).value_or(run + 1)),
                                     runs_[static_cast<size_t>(run)].name,
                                     a.weights.empty() ? "1" : number_text(a.weights[i])});
        if (!a.weights.empty()) {
            fields.push_back(number_text(a.weighted_residual(i)));
            fields.push_back(a.largeResidual[i] ? "Yes" : "No");
        }
        row(fields);
    }
    return text;
}

bool App::export_results(const std::filesystem::path& path) {
    const auto text = current_results_text(',');
    if (text.empty()) {
        error("Fit the current data before exporting results.");
        return false;
    }
    if (!kin::write_text_file(path, text, false)) {
        error("Can't write the results file.", path_to_utf8(path));
        return false;
    }
    file_written(path);
    info("Exported results to " + path_to_utf8(path.filename()) + ".");
    return true;
}

void App::copy_results() {
    const auto t = current_results_text();
    if (t.empty()) return;
    ImGui::SetClipboardText(t.c_str());
    info("Results copied to the clipboard, as tables for a spreadsheet.");
}

void App::clear_table() {
    auto before = snapshot_table();
    if (before.rows.empty()) return;  // nothing to clear
    const size_t count = before.rows.size();  // rows, including blank ones among the data
    set_table({});
    dataSource_ = "Entered by hand";
    dataRun_.reset();
    runs_[static_cast<size_t>(current_)].sourceNumber.reset();
    Notice n;
    n.text = "Cleared the table (" + std::to_string(count) + " row" + (count == 1 ? "" : "s") + ").";
    n.undo = [this, before = std::move(before)]() mutable { restore_table(std::move(before)); };
    n.undoTooltip = "Put the cleared rows back";
    notice_ = std::move(n);  // after set_table, which dismisses messages
}

// ===========================================================================
// Dialog results, messages
// ===========================================================================

void App::error(const std::string& message, const std::string& detail) {
    notice_ = Notice{};
    notice_->isError = true;
    notice_->text = message;
    notice_->detail = detail;
}

void App::info(const std::string& message, const std::string& detail) {
    notice_ = Notice{};
    notice_->text = message;
    notice_->detail = detail;
}

void App::handle_file_results() {
    if (auto text = take_clipboard_text()) apply_pasted_text(*text);  // web only
    for (const auto& r : take_file_dialog_results()) {
        const std::filesystem::path path = path_from_utf8(r.path);  // dialogs give UTF-8
        if (path.empty()) {
            if (r.upload) error("Could not read the selected file. Choose the file again.");
            if (r.purpose == FilePurpose::SaveAnalysis) finish_save({});
            continue;
        }
        // Kept in the native narrow encoding (see default_dir). On Windows,
        // path::string() throws for a character outside the ANSI code page.
        if (!kIsWeb) settings_.set("lastDir", path_to_utf8(path.parent_path()));
        switch (r.purpose) {
            case FilePurpose::SaveTable: save_table(path); break;
            case FilePurpose::ImportSpreadsheet: import_spreadsheet(path); break;
            case FilePurpose::ImportMpa: import_mpa(path); break;
            case FilePurpose::ImportData: import_data_file(path); break;
            case FilePurpose::ExportRuns: export_runs(path); break;
            case FilePurpose::ExportResults: export_results(path); break;
            case FilePurpose::OpenAnalysis: open_analysis_file(path); break;
            case FilePurpose::SaveAnalysis: finish_save(path); break;
            case FilePurpose::ReportFile: {
                set_report_file(path);
                save_settings();  // at once: a browser tab may be closed without a save
                const auto pending = pendingReport_;
                pendingReport_ = PendingReport::None;
                if (pending == PendingReport::Current) write_report();
                break;
            }
        }
    }
}

}  // namespace app
