#pragma once
// Application state and the UI panels. The original menu structure (File,
// Edit, Calculate, View, Help) and its Alt-key shortcuts are kept; the
// screens become panels and tabs of one window.
//
// The window, top to bottom: the menus, a strip with the six steps of the
// work (Run, Data, Equation, Fit, Results, Report), the left panel (the
// Data of the run shown, the Equation and the Fitting options) beside the
// right one (Runs, Results and Report tabs), and a status bar naming the
// data, or with the latest message.
//
// An analysis is a list of runs (state.hpp), all fitted with the same
// equation and options: each run alone, or, with an equation that has a
// second variable (the runs' levels, such as [I]), all of them at once. It
// can be saved to a file and opened again (core/project.hpp).

#include <array>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/help_text.hpp"
#include "app/platform.hpp"
#include "app/state.hpp"
#include "core/analysis.hpp"
#include "core/batch.hpp"
#include "core/examples.hpp"
#include "core/import.hpp"
#include "core/plots.hpp"
#include "core/report.hpp"
#include "core/settings.hpp"

struct ImVec2;

namespace classic {
class Session;
}

namespace app {

// The right panel's tabs. Results and Report appear once there are results
// (the Results tab holds the parameters, the graph and the residuals).
enum class Tab { Data, Runs, Results, Report };

struct VerdictLine;

class App {
    friend class AppClassicSession;
    friend struct AppTest;
    friend struct WebEditor;

public:
    // Reads the preferences in prefDir (none when it is empty, as for
    // screenshots); the examples are in exeDir/examples. Needs ImGui's context.
    void init(const std::filesystem::path& prefDir, const std::filesystem::path& exeDir,
              std::optional<kin::ModelId> initialModel = {});
    void shutdown();  // saves the preferences
    bool has_unsaved_changes() const;
    bool request_quit();  // true if the application can exit immediately

    // Builds one frame of UI. Returns false when the user quits.
    bool frame();

    // Command line / test helpers.
    bool has_error() const { return notice_ && notice_->isError; }
    std::string error_message() const { return has_error() ? notice_->text : std::string(); }
    kin::ModelId model() const { return model_; }

    struct BatchResult {
        int requested = 0, fitted = 0, written = 0;
        std::string problem;
    };
    BatchResult fit_batch(bool all);
    // File > Import data, and the Data section's Open: whatever the file
    // holds. Two columns go into the run shown, as open_table_file; a table
    // of several runs, or v3.51's print-to-file format, replaces the runs, as
    // import_runs_file (asking first with `ask`).
    void import_data_file(const std::filesystem::path& path, bool ask = true);
    // A two-column data table into the run shown (Undo in the status bar).
    void open_table_file(const std::filesystem::path& path);
    // These points, read from `path`, into the run shown, with Undo.
    void read_into_run(const std::filesystem::path& path, const std::vector<kin::Point>& pts,
                       const kin::SpreadsheetFile* exported = nullptr);
    // A spreadsheet file of runs, or a saved analysis, in place of every run:
    // with `ask`, once the user agrees to lose the data there is. `model`, an
    // example's equation, is chosen with them.
    void import_runs_file(const std::filesystem::path& path, bool ask = true,
                          std::optional<kin::ModelId> model = std::nullopt);
    // A saved analysis (.kinetics) in place of every run, with its equation
    // and settings; the runs saved with results are fitted again.
    void open_analysis_file(const std::filesystem::path& path, bool ask = true);
    // The classic interface's file imports (v3.51's file of runs or MPA file),
    // into import_ (and an empty batch_); the runs are not touched.
    void import_spreadsheet(const std::filesystem::path& path);
    void import_mpa(const std::filesystem::path& path);
    // The equation, with its default parameter settings: every fit is then stale.
    void set_model(kin::ModelId id);
    void set_weighting(kin::Weighting w) {
        weighting_ = w;
        mark_stale();
    }
    void set_enzyme(const std::string& text, kin::TimeUnit unit) {
        enzymeText_ = text;
        rateTime_ = unit;
        enzyme_changed();
    }
    // False on failure or while waiting for the too-few-points confirmation.
    bool request_fit(bool allowFew = false);
    // Fits every run alone, or, with an equation that has a second variable,
    // all of them together (as request_fit).
    bool fit_all_runs(bool requireSampleSize = false);
    void begin_batch_input() { batchInput_ = true; }
    bool set_batch_enzyme(const std::string& text, kin::TimeUnit unit);
    void write_current_report() { write_report(); }
    // Reports go to `path`: Write report adds the report of every fitted run.
    void set_report_file(const std::filesystem::path& path) {
        report_.file = path;
        if (kIsWeb) {
            const auto name = path.filename();
            report_.file = std::filesystem::path("/downloads") /
                           (name.empty() || name == "." || name == ".." ? "results.txt" : name);
        }
        std::error_code ec;
        report_.newFile = !std::filesystem::exists(report_.file, ec);
        report_.exclusiveCreate = report_.newFile || static_cast<bool>(ec);
        report_.nextNumber = report_.options.startNumber;
    }
    // start | help | about | report-options | fit-options | graph | residuals
    void show_window(const std::string& name);
    void select_tab(Tab t) {
        requestedTab_ = t;
        viewAsked_ = true;
    }
    // The Calculate box: a value typed into its X field (isX) or its Y field;
    // the other field shows the value read off the fitted curve.
    void set_calculation(const std::string& value, bool isX) {
        calcInput_ = value;
        calcInputIsX_ = isX;
    }
    void set_plot_type(kin::PlotType t);
    // File > Open example, by its name in core/examples.cpp. False for an
    // unknown name.
    bool open_example_named(const std::string& name);
    // View > Text size: a percentage of the normal size, clamped to kTextScales.
    static constexpr std::array<int, 6> kTextScales{80, 90, 100, 115, 130, 150};
    void set_text_scale(int percent);
    // To kinetics.ini in prefDir (and, on the web, to browser storage).
    void save_settings() const;
    // True once after View > Classic interface was chosen.
    bool take_classic_request() { return std::exchange(classicRequested_, false); }
    // The classic interface works on the data table: the run shown here.
    // It knows v3.51's equations only: with another, it is not opened, and
    // the status bar says why.
    bool prepare_for_classic();

private:
    // ---- actions --------------------------------------------------------
    // Reject malformed entries before converting the grid to numeric rows.
    bool batchInput_ = false;  // batch applies overrides before fitting any saved run
    std::string assay_problem() const;
    bool validate_cells(bool allRuns, bool checkLevels = false);
    bool validate_analysis(bool allRuns, bool checkLevels = false);
    // The results of a fit, shown; `together` for a fit of all the runs at
    // once. A failed fit invalidates the previous result.
    void apply_analysis(kin::AnalysisOutcome outcome, std::optional<int> runNumber, bool together = false);
    // Every run's points, each with its run's level, for a fit of them all
    // together. No partial request is returned if a level is missing.
    kin::AnalysisRequest joint_request(int* missingRun = nullptr) const;
    // The comparison and report status belong only to the displayed fit.
    void invalidate_outputs() {
        cancel_table_paste();
        cancel_file_read();
        markedPoint_ = -1;
        comparison_.reset();
        reportWritten_ = false;
        report_.status.clear();
    }
    // A run's level changed: results fitted with it no longer describe the data.
    void level_changed();
    // A setting changed: every run's fit is out of date. (stale_ is set even
    // without results: results_stale() checks both.)
    void mark_stale() {
        invalidate_outputs();
        stale_ = true;
        for (auto& r : runs_)
            if (r.analysis) r.stale = true;
        notice_.reset();  // a change dismisses the message
    }
    // The table changed. Its fit no longer describes it, so the results go
    // at once, and the report and predictions made from them with it. The
    // Data section opens to show the table.
    void mark_table_changed() {
        analysis_.reset();
        joint_ = false;
        analysisRun_.reset();
        stale_ = false;
        runs_[static_cast<size_t>(current_)].error.clear();
        invalidate_outputs();
        refitPlot_ = true;
        runsAsImported_ = false;  // the file can no longer be read again in its place
        notice_.reset();
        dataOpen_ = true;
    }
    // The run shown's rows as points, NaN for a blank or unreadable cell;
    // rows blank in both cells are left out. `invalidCells` counts the
    // unreadable cells.
    std::vector<kin::Point> table_points(int* invalidCells = nullptr) const;
    // The table becomes pts (and a blank row to type into); the same points
    // again keep the results.
    void set_table(const std::vector<kin::Point>& pts);
    // Edit > Sort data: by X, then Y, retaining the original text.
    void sort_table();
    // The publication run k's data are from; empty when there is none, or its
    // complete pairs or level are no longer those that came from it.
    std::string citation(int k) const;
    void cite(int k, std::string citation);  // the run's data, as they are, are from there

    // ---- runs -------------------------------------------------------------
    // The run shown, runs_[current_], is worked on in rows_, analysis_,
    // stale_ and dataSource_; its entry in runs_ is brought up to date by
    // commit_run(), which everything that reads all the runs calls first.
    void commit_run();
    // Shows run k (clamped): its table, and its results unless the runs'
    // joint results are shown, which stay. Does not commit the run left.
    void load_run(int k);
    void select_run(int k);  // commits the run shown, then loads run k
    void add_run();
    void delete_run(int k);  // with Undo in the status bar
    void clear_all_runs();  // one empty run in their place, with Undo
    void fit_run(int k);  // run k alone, from the Runs tab, which stays in view
    // "Run 2", or "Run 2: WT" when the run has a name of its own.
    std::string run_label(int k) const;
    // A run's name unless it only repeats its number ("2", "Run 2").
    std::string run_own_name(int k) const;
    int run_point_count(int k) const;  // points with both coordinates
    // Run k's results and whether they are out of date: for the run shown,
    // and for every run while the runs' joint results are shown, analysis_.
    const kin::Analysis* run_analysis(int k) const;
    bool run_stale(int k) const;
    bool any_results() const;
    // Whether any run contains entered text.
    bool have_data() const;
    // What the runs differ in (levelName_) and each run's value of it: shown
    // once it has a name or a run has a value. The heading is its name, or
    // "Level" without one.
    bool levels_shown() const;
    std::string level_heading() const;
    void draw_level_row();
    // The run number a report gives: the run's when there are several.
    std::optional<int> report_run_number(int k) const;
    // Every run replaced (one empty run for none), without asking: the
    // results, the level name, the imported file and the Calculate box go.
    // The analysis file (analysisPath_) is left to the caller.
    void replace_runs(std::vector<Run> runs);
    // Changes to the analysis are independent of stale fits and preferences.
    void remember_analysis();
    bool fitted_for_save(int k) const;
    // The action must own what it uses. It may run after an asynchronous save.
    void confirm_replace(const std::string& what, std::function<void()> action, std::string details = {});
    enum class Decision { Cancel, Discard, Save };
    void resolve_replace(Decision decision);
    void finish_save(const std::filesystem::path& path);
    // File > New analysis: a new experiment with the selected equation.
    void reset_assay();
    void new_analysis();
    bool save_analysis(const std::filesystem::path& path);
    // File > Save analysis: to its file, or asking for one the first time.
    void save_analysis_or_ask();
    void ask_analysis_file();
    // File > Export runs to CSV: a run in each column, headed by its name.
    void export_runs(const std::filesystem::path& path);
    // The runs just imported, read again from the file with other options
    // (runs in rows; negative values missing), until they are edited.
    void reread_runs_file(bool inRows, kin::MissingValues missing);
    // One checked reader for files and pasted tables. An empty path means paste.
    void import_text(std::string text, const std::filesystem::path& path, bool ask, bool intoCurrent,
                     std::optional<kin::ModelId> model = std::nullopt);
    void open_analysis_text(std::string_view text, const std::filesystem::path& path, bool ask);

    // Write report (Alt+P): every result, appended to the report file; the
    // file is asked for first when there is none (pendingReport_).
    void write_report();
    std::string report_problem() const;
    // One report onto report_.file; `first` is the first of this write, which
    // carries the file's heading when it starts the file. False on failure.
    bool append_report(const kin::Analysis& a, std::optional<int> runNumber, bool first);
    void choose_report_file();
    void copy_report();
    // The reports write_report would add, for the preview and the clipboard.
    // (forFile, the heading only where the file starts, is not used yet.)
    std::string current_report_text(bool forFile) const;
    kin::ReportContext report_context(std::optional<int> runNumber, bool firstInFile) const;
    // Save data: the run shown as a two-column table.
    void save_table(const std::filesystem::path& path);
    // Each frame, on the UI thread: the file dialogs' answers and, on the
    // web, the clipboard's text, queued by platform.cpp.
    void handle_file_results();
    void paste_table_from_clipboard();
    // Two pasted columns replace the current table. More columns import runs.
    void apply_pasted_text(const std::string& text);
    // Messages go to the status bar, which shows them until they are closed
    // or the next change; modal dialogs are kept for decisions.
    // `detail` is shown when the mouse is over the message (a file's full path).
    void error(const std::string& message, const std::string& detail = {});
    void info(const std::string& message, const std::string& detail = {});
    // Empties the table; the status bar offers Undo.
    void clear_table();
    // Current fit, with round-trip numbers, as tab-separated tables or CSV.
    std::string current_results_text(char separator = '\t') const;
    bool export_results(const std::filesystem::path& path);
    void copy_results();
    // File > Report options (Alt+O): on the Report tab once there are
    // results, otherwise in a dialog.
    void show_report_options() {
        if (any_results()) {
            requestedTab_ = Tab::Report;
            openReportSection_ = true;
        } else {
            openReportOptions_ = true;
        }
    }
    // File > Open example (core/examples.hpp): a new analysis, in place of the
    // data there is, with the example's equation and settings.
    // e lives in core/examples.cpp's static table, so the confirmation can
    // keep a reference to it.
    void open_example(const kin::Example& e);
    void load_example(const kin::Example& e);  // open_example's work, once agreed
    void draw_example_menu();  // ui_frame.cpp
    // Edit > Equation: the equations in the Equation list's groups (ui_data.cpp).
    void draw_equation_menu();
    // Whether all the fit settings (Fitting options) are at their defaults.
    bool fit_settings_are_default() const;
    // The results shown were fitted with an equation or settings that have
    // changed since.
    bool results_stale() const { return analysis_ && stale_; }
    std::string report_file_tooltip() const;
    // The next size in kTextScales, up (direction > 0) or down; saved at once.
    void step_text_scale(int direction);
    void load_settings();
    // Where the file dialogs start, ending in '/': the last folder used, else
    // the examples; empty when neither exists.
    std::string default_dir() const;
    // A fit of `data` with the equation and settings of the moment.
    kin::AnalysisRequest make_request(std::vector<kin::Point> data) const;
    void open_help(HelpId id) {
        showHelp_ = true;
        helpTopic_ = static_cast<int>(id);
    }

    // Units of the X and Y columns, typed under the table's headings. Blank
    // by default; reports then keep v3.51's text.
    std::string unit_of(kin::Role role, kin::ModelId model) const;
    // "[S] (µM)", or the name alone without a unit.
    std::string x_heading(kin::ModelId model) const;
    std::string y_heading(kin::ModelId model) const;

    // ---- UI: the window frame (ui_frame.cpp) ----------------------------
    void draw_menu_bar();
    void handle_shortcuts();
    void draw_step_strip();
    void draw_panels(const ImVec2& size);
    void draw_status_bar(float height);
    // A "(?)" at the right of the current line that opens a help topic.
    void help_link(HelpId id);

    // ---- UI: left panel (ui_data.cpp) -----------------------------------
    void draw_left_panel();
    // The run shown, at the top of the Data section, with buttons to step
    // through the runs and add one.
    bool draw_run_row(float tools);
    // The left panel's three sections, in the order of the steps; each folds.
    enum class Section { Data, Equation, Fit };
    // A section's heading. It opens the section, and scrolls it into view,
    // when it is clicked open or asked for (gotoSection_).
    void section_fold_heading(Section s, const char* title, bool& open, bool first = false);
    void draw_model_section();
    // [E]t and the rates' time unit, under the equation (for kcat, and the
    // activation parameters of an Arrhenius fit; tight binding needs [E]t).
    void draw_enzyme_row();
    // The assays' [S] and the substrate's Km, under an inhibition equation
    // that gives an I50, for Ki (Cheng-Prusoff).
    void draw_assay_row();
    void draw_parameter_table();
    void draw_fit_button();
    void draw_fit_section();
    void draw_fit_settings();
    void draw_data_table();
    void draw_citation();  // a link to the publication the run's data are from

    // ---- UI: right panel (ui_results.cpp, ui_plot.cpp, ui_runs.cpp) ------
    void draw_right_panel(bool singlePanel = false);
    void draw_results_tab();
    std::optional<std::pair<int, int>> point_source(int point) const;  // zero-based run and grid row
    std::vector<VerdictLine> current_verdict() const;
    void show_point(int point, bool graph);
    void draw_results_summary(const kin::Analysis& a);
    void draw_fit_facts(const kin::Analysis& a);    // R², the residual SD and so on, in a line
    void draw_fit_details(const kin::Analysis& a);  // the rest, while Details is open
    struct ParameterCells;
    std::vector<ParameterCells> parameter_cells(const kin::Analysis& a) const;
    void draw_parameter_values(const kin::Analysis& a);
    void draw_residuals_section(const kin::Analysis& a);
    // The rival equations fitted to the same data (the kinds of inhibition,
    // say), best first, each with a button to use it.
    std::optional<size_t> draw_comparison_section(const kin::Analysis& a);
    const kin::EquationComparison& comparison();
    void use_compared(size_t index);
    void draw_history_section(const kin::Analysis& a);
    void draw_plot_controls();
    // The height the graph needs at this width: at least a third of its
    // width, and the residual strip under it a quarter.
    float plot_min_height(float width) const;
    void draw_plot(const ImVec2& size);
    // The exact values of results data point i, in a tooltip.
    void point_tooltip(const kin::Analysis& a, int i);
    // Values read off the fitted curve (formerly the Standard curve tab).
    void draw_prediction_box(const kin::Analysis& a, float width);
    float prediction_box_width(const kin::Analysis& a) const;
    // The Calculate box's point on the curve, (X, Y) in the data's units: the
    // value typed and the one read off for it. None until one is typed.
    std::optional<std::pair<double, double>> calculated_point(const kin::Analysis& a) const;
    struct RunComparison;
    RunComparison run_comparison() const;
    std::string all_runs_text() const;
    void draw_runs_tab();
    void draw_report_tab();

    // ---- UI: dialogs (ui_dialogs.cpp) -----------------------------------
    void draw_dialogs();
    void draw_start_overlay();
    void close_start_for_shortcut();
    void draw_report_options_dialog();
    // The report options, on the Report tab and in the dialog.
    void draw_report_options_form();
    std::string report_options_summary() const;
    void draw_help_window();
    void draw_about_dialog();
    void draw_replace_dialog();

    // ---- state ----------------------------------------------------------
    std::filesystem::path prefDir_;  // empty: preferences are neither read nor saved
    std::filesystem::path exeDir_;
    // kinetics.ini as read, with keys App doesn't own (lastDir); save_settings
    // writes a copy with App's values over it.
    kin::Settings settings_;

    kin::ModelId model_ = kin::ModelId::MichaelisMenten;
    std::vector<kin::ParamSetting> params_;  // one per parameter of model_
    kin::Method method_ = kin::Method::Marquardt;
    kin::GuessMode guess_ = kin::GuessMode::Automatic;
    int maxIterations_ = 0;  // 0: the method's default
    kin::Weighting weighting_ = kin::Weighting::None;
    // The enzyme's concentration as typed (blank for none), and the rates'
    // time unit. They only add derived quantities, so a change updates the
    // results in place rather than calling for a new fit.
    std::string enzymeText_;
    kin::TimeUnit rateTime_ = kin::TimeUnit::Minute;
    double enzyme() const;
    // For Ki from an I50: the assays' [S] and Km, as typed (blank for none).
    std::string assaySubstrateText_, assayKmText_;
    double assay_substrate() const;
    double assay_km() const;
    // [E]t, the rates' time unit, or the assays' [S] or Km changed.
    void enzyme_changed();
    bool showBounds_ = false;
    bool dataOpen_ = true;            // the left panel's sections: unfolded?
    bool equationOpen_ = true;
    bool fitOpen_ = false;            // the fit settings: open when one is not the default
    std::optional<Section> gotoSection_;  // open it and bring it into view on the next frame
    float leftFooterHeight_ = 0.0f;   // Equation and Fit, below the data table (last frame)
    bool showEmptyHint_ = false;      // Fit was asked for with an empty table
    int textScale_ = 100;             // View > Text size, in percent
    float leftWidthEm_ = 26.0f;       // the left panel's width, in font heights (saved)
    bool firstFrame_ = true;

    // The runs; the one shown is worked on in the members below.
    // A baseline for New, Open, Save and examples. Keep the entered text,
    // including incomplete edits, but never duplicate the numerical results.
    struct AnalysisSettings {
        kin::ModelId model;
        std::vector<kin::ParamSetting> params;
        kin::Method method;
        kin::GuessMode guess;
        int maxIterations;
        kin::Weighting weighting;
        kin::TimeUnit rateTime;
        std::string enzyme, substrate, km, levelName, xUnit, yUnit;
        bool operator==(const AnalysisSettings&) const = default;
    };
    AnalysisSettings analysis_settings() const;
    struct SavedRun {
        std::string name, level;
        std::vector<DataRow> rows;
        bool fitted;
        std::optional<int> sourceNumber;
        std::string fitError, citation;
    };
    AnalysisSettings savedSettings_{};
    std::vector<SavedRun> savedRuns_;
    std::vector<Run> runs_ = std::vector<Run>(1, Run{"Run 1", {}, "Entered by hand", {}, false, {}, {}});
    int current_ = 0;  // the run shown; always a valid index into runs_
    std::filesystem::path analysisPath_;  // the analysis file, once saved or opened
    // What the runs differ in, such as "[I]" (each run's value is Run::level).
    std::string levelName_;
    // The file the runs were read from, with what is needed to read it again
    // differently while the runs are as read (runsAsImported_).
    std::filesystem::path runsFile_;
    std::string runsText_;
    bool runsTable_ = false;  // a table of runs, rather than v3.51's format
    bool runsInRows_ = false;
    kin::MissingValues runsMissing_ = kin::MissingValues::Blanks;
    // The runs are as read from runsFile_: the Runs tab offers to read it
    // again. Cleared by table edits and by adding or deleting a run.
    bool runsAsImported_ = false;

    // The run shown (rows_ always ends with a blank row to type into).
    std::vector<DataRow> rows_;
    std::string dataSource_ = "Entered by hand";
    std::optional<int> dataRun_;   // the classic interface's file run, when it loaded one
    // The two-column file last read into or saved from a table: Save data's
    // suggestion. One for all the runs; kept across runs and analyses.
    std::filesystem::path tablePath_;
    std::string xUnit_, yUnit_;  // shared by every run and saved with the analysis

    std::optional<kin::Analysis> analysis_;  // the results shown
    std::optional<int> analysisRun_;  // the classic interface's file run, when it fitted one
    bool stale_ = false;       // the equation or settings changed since the fit
    // The results shown are of all the runs fitted together, and are shown
    // for every run; no run then has results of its own.
    bool joint_ = false;
    // Made lazily and discarded whenever the current analysis changes.
    std::optional<kin::EquationComparison> comparison_;
    bool reportWritten_ = false;  // a report of the results was written

    // A pending close or replacement proceeds only on Discard or a successful save.
    std::function<void()> pendingReplace_;
    std::function<void()> afterSave_;
    std::string replaceWhat_;
    std::string replaceDetails_;
    bool openReplace_ = false;
    int renameRun_ = -1;  // not used: the Runs tab renames a run in its context menu

    kin::PlotType plotType_ = kin::PlotType::Normal;
    kin::PlotOptions plotOptions_;
    bool numberPoints_ = true;
    bool refitPlot_ = true;  // fit the graph's axes to the data the next time it is drawn
    bool residualStrip_ = true;     // residuals in a strip under the Normal plot
    bool runsScroll_ = false;  // the Runs tab's list is wider than the tab (last frame)
    float resultsFooterHeight_ = 0.0f;  // Residuals and history headers, below the plot (last frame)
    bool scrollToPlot_ = false;
    bool detailsOpen_ = false;         // Results: the constants' Details are unfolded
    std::optional<bool> compareOpen_;  // Compare equations, once folded, unfolded or used in this analysis
    bool openResiduals_ = false;
    int residualScrollFrames_ = 0;  // scroll to the opened residuals once the layout has settled

    ImportState import_;  // the classic interface's imported file
    BatchState batch_;    // and its results
    ReportState report_;
    // The Calculate box's value, as typed into its X field (calcInputIsX_)
    // or its Y field. Blank for none.
    std::string calcInput_;
    bool calcInputIsX_ = true;
    // The data point under the mouse on the graph (an index into the
    // results' data), highlighted in the table on the next frame.
    int hoveredPoint_ = -1;
    int markedPoint_ = -1;  // zero-based index in the fit, independent of mouse hover
    int hoverNext_ = -1;

    std::optional<Tab> requestedTab_;
    // Getting started, over the window: shown when the program starts with no
    // data, unless switched off (kept in the settings).
    bool startAtLaunch_ = true;
    bool openStart_ = false;
    bool startOpen_ = false;     // it is on screen (last frame)
    bool startOnEmpty_ = false;  // it opened with no data, so data arriving closes it
    bool viewAsked_ = false;     // a tab or window was asked for by name: it is not opened over that
    // The table, data source and results before a change that can be undone.
    // Rows are kept without the blank rows at the end.
    struct TableSnapshot {
        std::vector<DataRow> rows;
        std::string source;
        std::optional<int> run, sourceNumber;
        std::string name, level, levelName, fitError;
        std::optional<kin::Analysis> analysis;
        std::optional<int> analysisRun;
        bool stale = false;
        bool joint = false;
    };
    TableSnapshot snapshot_table() const;
    // Puts back a snapshot of the run shown, with its results as current as
    // they were.
    void restore_table(TableSnapshot s);
    struct Notice {
        bool isError = false;
        std::string text;
        std::string detail;  // a tooltip, e.g. the full path of a file named in the text
        // Puts back what the action changed. It captures `this` and assumes
        // the state the action left, so another run shown, a table or
        // equation change, or a new fit dismisses the notice.
        std::function<void()> undo;
        std::string undoTooltip;
    };
    std::optional<Notice> notice_;
    bool openFewPoints_ = false;
    bool openReportSection_ = false;  // expand the Report tab's options on the next frame
    bool openReportOptions_ = false;
    bool openAbout_ = false;
    bool showHelp_ = false;
    int helpTopic_ = 0;
    // Write report asked for a report file: write once it is chosen.
    enum class PendingReport { None, Current };
    PendingReport pendingReport_ = PendingReport::None;
    bool focusModel_ = false;
    bool focusTable_ = false;
    // The data table's cell (row, column) to go to on the next frame: Enter
    // and the up and down arrows move as in a spreadsheet.
    std::optional<std::pair<int, int>> nextCell_;
    bool focusCalcX_ = false;  // Calculate box: the cursor to its X field
    bool focusCalcY_ = false;  // and to its Y field
    bool quit_ = false;
    bool classicRequested_ = false;  // main.cpp switches after the frame (take_classic_request)
};

// The classic interface's view of this App's session (classic_session.cpp).
std::unique_ptr<classic::Session> make_classic_session(App& app);

// The equation's name for the screen, with any fixed parameters:
// "Michaelis-Menten equation (Vmax fixed)". Reports keep v3.51's
// kin::model_description().
std::string plain_model_label(kin::ModelId model, const std::vector<kin::ParamSetting>& params);

// A short name for the equation, without v3.51's menu letter: "Hill (h > 0)"
// (ui_data.cpp, with the equation list).
const char* equation_name(kin::ModelId id);

// A plain judgement of a fit for the screen (ui_results.cpp): whether the
// constants are well determined, and what would help if not. Bad and Caution
// lines come first; a fit with neither gets one Good line. The reports keep
// v3.51's text.
enum class VerdictLevel { Good, Caution, Bad };
struct VerdictLine {
    VerdictLevel level = VerdictLevel::Good;
    std::string headline;
    std::string advice;  // may be empty
    int point = -1;  // index in the fitted data, if the advice concerns a single observation
};
std::vector<VerdictLine> fit_verdict(const kin::Analysis& a);
VerdictLevel worst_level(const std::vector<VerdictLine>& lines);

}  // namespace app
