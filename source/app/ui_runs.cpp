// Runs tab: the analysis's runs, all fitted with the same equation and
// options (v3.51's file of runs, Calculate > file data, without its run at a
// time through the table). Click a run to show it in both panels; right-click
// it to fit it alone, rename it, set its level or delete it. A run is added by
// hand, or a whole table of runs imported with File > Import data; Clear all
// runs leaves one empty run.

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cfloat>

#include "app/app.hpp"
#include "app/theme.hpp"
#include "app/ui_common.hpp"
#include "core/figures.hpp"

namespace app {

// Keep runs aligned even when only some have a current fit. A blank cell
// never inherits an estimate or SD from an earlier fit.
struct App::RunComparison {
    struct Row {
        std::string status, detail;
        VerdictLevel severity = VerdictLevel::Good;
    };
    struct Value {
        double estimate = NAN, sd = NAN;
        std::string shown = {};  // both, to the digits the data support
    };
    struct Column {
        std::string heading;
        std::vector<Value> cells;
        bool withSD;
    };
    std::vector<Row> rows;
    std::vector<Column> columns;
    std::string note;
    bool hasFit = false;
};

App::RunComparison App::run_comparison() const {
    RunComparison table;
    table.rows.resize(runs_.size());
    std::vector<const kin::Analysis*> fits(runs_.size());
    const auto& def = kin::model_def(model_);
    auto column = [&](std::string name, const std::string& unit, bool withSD = true) -> auto& {
        if (!unit.empty()) name += " (" + unit + ")";
        for (auto& c : table.columns)
            if (c.heading == name) return c.cells;
        auto& c = table.columns.emplace_back();
        c.heading = std::move(name);
        c.cells.resize(runs_.size());
        c.withSD = withSD;
        return c.cells;
    };
    for (size_t i = 0; i < runs_.size(); ++i) {
        const int k = static_cast<int>(i);
        const auto* a = run_analysis(k);
        auto& row = table.rows[i];
        if (!runs_[i].error.empty()) {
            row = {"failed", runs_[i].error, VerdictLevel::Bad};
        } else if (!a) {
            row.status = "not fitted";
        } else if (run_stale(k) || a->model() != model_) {
            row = {"out of date", "Fit again with the current settings.", VerdictLevel::Caution};
        } else if (a->fit.status != kin::FitStatus::Converged) {
            row = {"did not converge", a->fit.message, VerdictLevel::Bad};
        } else if (joint_) {
            row.status = run_point_count(k) > 0 ? "fitted together" : "no data";
            row.detail = "One fit for all the runs. See the shared constants on Results.";
        } else {
            const auto verdict = fit_verdict(*a);
            row.severity = worst_level(verdict);
            row.status = row.severity == VerdictLevel::Good ? "good fit" :
                         row.severity == VerdictLevel::Caution ? "check" : "poor fit";
            for (const auto& v : verdict) row.detail += (row.detail.empty() ? "" : "\n") + v.headline;
            table.hasFit = true;
            fits[i] = a;
            // Put the derived values first, so turnover is visible on smaller screens.
            for (const auto& r : a->derived_quantities()) {
                auto& cell = column(r.name, kin::fill_x_unit(r.unit, xUnit_, def.xName))[i];
                if (std::isfinite(r.value)) cell = {r.value, r.sd, kin::value_text(r, kin::data_digits(*a))};
                else row.detail += "\n" + r.name + " is undefined for this fit.";
            }
        }
    }
    if (!table.hasFit) return table;
    if (kin::param_index(model_, kin::Role::Vmax) && !(enzyme() > 0)) {
        column("kcat", "1/s");
        if (model_ == kin::ModelId::MichaelisMenten || model_ == kin::ModelId::SubstrateInhibition)
            column("kcat/Km", kin::fill_x_unit("1/s per {x}", xUnit_, def.xName));
        table.note = "Turnover is blank. Enter a positive enzyme concentration [E]t and check the rate time unit.";
    }
    for (size_t i = 0; i < runs_.size(); ++i) {
        const auto* a = fits[i];
        if (!a) continue;
        const auto params = a->parameter_rows();
        const int digits = kin::data_digits(*a);
        for (size_t j = 0; j < params.size(); ++j) {
            const auto& r = params[j];
            const auto unit = j < def.params.size() ? unit_of(def.params[j].role, model_) : r.unit;
            column(r.name, unit)[i] = {r.value, r.fixed ? NAN : r.sd, kin::value_text(r, digits)};
        }
        column("Residual SD", def.family == kin::Family::Arrhenius ? "" : yUnit_, false)[i] = {
            a->fit.stdDev, NAN, kin::to_digits(a->fit.stdDev)};
    }
    return table;
}

std::string App::all_runs_text() const {
    const auto table = run_comparison();
    if (!table.hasFit) return {};
    std::vector<std::string> header{"Run number", "Run name"};
    const bool levels = levels_shown();
    if (levels) header.push_back(level_heading());
    header.insert(header.end(), {"Points", "Status"});
    for (const auto& c : table.columns) {
        header.push_back(c.heading);
        if (c.withSD) header.push_back(c.heading + " SD");
    }
    header.push_back("Note");
    std::string text;
    append_row(text, '\t', header);
    for (size_t i = 0; i < runs_.size(); ++i) {
        const int k = static_cast<int>(i);
        std::vector<std::string> fields{std::to_string(report_run_number(k).value_or(k + 1)), runs_[i].name};
        if (levels) fields.push_back(runs_[i].level);
        fields.push_back(std::to_string(run_point_count(k)));
        fields.push_back(table.rows[i].status);
        for (const auto& c : table.columns) {
            fields.push_back(number_text(c.cells[i].estimate));
            if (c.withSD) fields.push_back(number_text(c.cells[i].sd));
        }
        fields.push_back(table.note);
        append_row(text, '\t', fields);
    }
    return text;
}

void App::draw_runs_tab() {
    const int n = static_cast<int>(runs_.size());
    const float fs = ImGui::GetFontSize();

    // Where the runs came from.
    ImGui::AlignTextToFramePadding();
    const std::string count = std::to_string(n) + " run" + (n == 1 ? "" : "s");
    if (!runsFile_.empty()) {
        ImGui::Text("%s: %s", path_to_utf8(runsFile_.filename()).c_str(), count.c_str());
        item_tooltip(path_to_utf8(runsFile_));
    } else {
        ImGui::TextUnformatted(count.c_str());
    }
    help_link(HelpId::FileData);

    // Until the runs are edited, the file can be read again another way.
    // reread_runs_file() replaces every run at once, so it waits until the
    // list below, drawn with n runs, is done.
    // The settings are a form: their labels in one column, the fields in the next.
    bool reread = false;
    const bool levels = levels_shown();
    const bool form = (runsAsImported_ || levels || n > 1) &&
                      ImGui::BeginTable("##runform", 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoPadOuterX);
    int rows = runsInRows_ ? 1 : 0;
    int policy = static_cast<int>(runsMissing_);
    if (form && runsAsImported_) {
        if (runsTable_) {
            form_row("Runs are in the file's");
            if (radio_button("columns", &rows, 0) && runsInRows_) reread = true;
            ImGui::SetItemTooltip("The first column holds the concentrations, and each further column a run");
            next_choice();
            if (radio_button("rows", &rows, 1) && !runsInRows_) reread = true;
            ImGui::SetItemTooltip("The first row holds the concentrations, and each further row a run");
        }
        form_row("Missing rates");
        ImGui::SetNextItemWidth(fs * 15.0f);
        const char* choices[] = {"Blank cells only", "Blanks and -1", "Blanks and all negatives"};
        if (begin_combo("##missing", choices[policy])) {
            for (int i = 0; i < IM_ARRAYSIZE(choices); ++i)
                if (ImGui::Selectable(choices[i], i == policy) && i != policy) {
                    policy = i;
                    reread = true;
                }
            ImGui::EndCombo();
        }
        item_tooltip("Changing this reads the runs again. CSV and pasted tables keep signed rates by default. "
                     "NA and N/A also count as blank. Version 3.51 skipped all negative rates.");
    }

    // What the runs differ in, named here; each run's value is in the table.
    // The column and the Data section's field follow once it has a name or
    // a run has a value.
    if (form && (levels || n > 1)) {
        form_row("Runs differ in");
        ImGui::SetNextItemWidth(fs * 6.0f);
        const std::string hint = kin::uses_level(model_) ? std::string(kin::model_def(model_).zName) : "e.g. [I]";
        // An edit here would be lost by reading the file again.
        if (ImGui::InputTextWithHint("##levelname", hint.c_str(), &levelName_)) runsAsImported_ = false;
        item_tooltip("What changes from run to run, such as the inhibitor's concentration, [I]: its name here, and "
                     "each run's value in the table. Saved with the analysis, and read from headings such as "
                     "\"[I] = 5\" or \"5\" when runs are imported.");
    }
    if (form) ImGui::EndTable();

    ImGui::Spacing();
    // All the commands in one row above the list: on the results at the left,
    // on the list itself at the right.
    // An equation with a second variable fits the runs together, each at
    // its level: one set of constants for them all.
    const bool together = kin::uses_level(model_);
    if (primary_button(together ? "Fit all runs together" : "Fit all runs")) fit_all_runs();
    if (together)
        ImGui::SetItemTooltip("Fit the equation on the left to every run at once, each at its %s (Alt+A, or Fit, "
                              "F5): one set of constants, on the Results tab.",
                              level_heading().c_str());
    else
        ImGui::SetItemTooltip("Fit every run with the equation and options on the left (Alt+A). To fit one run, "
                              "right-click it, or show it and press Fit (F5).");

    const auto table = run_comparison();
    if (table.hasFit) {
        same_line_if_fits(button_width("Copy all runs"));
        if (push_button("Copy all runs")) {
            ImGui::SetClipboardText(all_runs_text().c_str());
            info("Runs and their estimates copied to the clipboard.");
        }
        ImGui::SetItemTooltip("Copy run numbers, names, units, estimates and SDs as a table for a spreadsheet.");
    }
    const float listW = button_width("+ Add run") + ImGui::GetStyle().ItemSpacing.x + button_width("Clear all runs");
    if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + listW <=
        ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
        same_line_right(listW);
    const bool add = push_button("+ Add run");
    ImGui::SetItemTooltip("A new run with an empty table, to type or paste its data into");
    ImGui::SameLine();
    ImGui::BeginDisabled(n < 2 && !have_data());
    const bool clearAll = push_button("Clear all runs");
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Remove every run and its results, leaving one empty run (Undo in the status bar). The "
                          "equation and fitting options stay.");
    // Keep the run name and headings in view when the comparison scrolls.
    const int cols = 3 + (levels ? 1 : 0) + static_cast<int>(table.columns.size());
    int selectAt = -1, fitAt = -1, deleteAt = -1;
    const auto& style = ImGui::GetStyle();
    const float rowHeight = ImGui::GetTextLineHeight() + 2 * style.CellPadding.y;
    const float height = rowHeight * static_cast<float>(std::min(n, 12) + 1) +
                         (runsScroll_ ? style.ScrollbarSize : 0.0f) + 2.0f;
    constexpr auto flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollX |
                           ImGuiTableFlags_PadOuterX |
                           ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable;
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(0.8f * style.CellPadding.x, style.CellPadding.y));
    if (ImGui::BeginTable("##runs", cols, flags, ImVec2(0, height))) {
        ImGui::TableSetupScrollFreeze(1, 1);
        ImGui::TableSetupColumn("Run");
        const std::string heading = level_heading();
        if (levels) ImGui::TableSetupColumn(heading.c_str());
        ImGui::TableSetupColumn("Points");
        ImGui::TableSetupColumn("Status");
        for (const auto& c : table.columns) ImGui::TableSetupColumn(c.heading.c_str());
        table_headings();
        for (int k = 0; k < n; ++k) {
            ImGui::PushID(k);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (ImGui::Selectable(run_label(k).c_str(), k == current_, ImGuiSelectableFlags_SpanAllColumns))
                selectAt = k;
            if (levels)
                ImGui::SetItemTooltip("Click to show this run; right-click to fit, rename, set its %s or delete it",
                                      heading.c_str());
            else
                ImGui::SetItemTooltip("Click to show this run; right-click to fit, rename or delete it");
            if (ImGui::BeginPopupContextItem("##runmenu")) {
                if (!together) {
                    if (ImGui::MenuItem("Fit this run")) fitAt = k;
                    ImGui::Separator();
                }
                field_label("Name");
                ImGui::SetNextItemWidth(fs * 12.0f);
                if (ImGui::InputText("##name", &runs_[static_cast<size_t>(k)].name)) runsAsImported_ = false;
                // Its second concentration, edited like its name (a field in
                // the row itself would sit over the row's click, which a
                // touchscreen then misses).
                if (levels) {
                    field_label(heading);
                    ImGui::SetNextItemWidth(fs * 6.0f);
                    if (ImGui::InputTextWithHint("##level", "none", &runs_[static_cast<size_t>(k)].level,
                                                 ImGuiInputTextFlags_CharsScientific))
                        level_changed();
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Delete this run", nullptr, false, n > 1)) deleteAt = k;
                if (n < 2) ImGui::SetItemTooltip("An analysis keeps at least one run");
                ImGui::EndPopup();
            }

            if (levels) {
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(runs_[static_cast<size_t>(k)].level.c_str());
            }

            ImGui::TableNextColumn();
            ImGui::Text("%d", run_point_count(k));

            ImGui::TableNextColumn();
            const auto i = static_cast<size_t>(k);
            const auto& row = table.rows[i];
            const auto color = row.severity == VerdictLevel::Bad ? palette().bad :
                               row.severity == VerdictLevel::Caution ? palette().warning : palette().text;
            ImGui::TextColored(color, "%s", row.status.c_str());
            if (!row.detail.empty()) item_tooltip(row.detail);
            for (const auto& c : table.columns) {
                if (!ImGui::TableNextColumn()) continue;
                if (std::isfinite(c.cells[i].estimate)) ImGui::TextUnformatted(c.cells[i].shown.c_str());
            }
            ImGui::PopID();
        }
        runsScroll_ = ImGui::GetScrollMaxX() > 0.0f;
        ImGui::EndTable();
    }
    ImGui::PopStyleVar();
    if (table.hasFit) {
        ImGui::PushStyleColor(ImGuiCol_Text, palette().textDim);
        ImGui::TextWrapped("Estimates \xC2\xB1 SD. A value alone means it was fixed or its SD could not be estimated.");
        ImGui::PopStyleColor();
        if (!table.note.empty()) ImGui::TextWrapped("%s", table.note.c_str());
    } else if (!have_data()) {
        ImGui::TextDisabled("No data yet.");
        ImGui::SameLine();
        if (text_link("Getting started")) openStart_ = true;
    }

    // Changes to the list, after it is drawn.
    if (reread) reread_runs_file(rows != 0, static_cast<kin::MissingValues>(policy));
    else if (add) add_run();
    else if (clearAll) clear_all_runs();
    else if (fitAt >= 0) fit_run(fitAt);
    else if (deleteAt >= 0) delete_run(deleteAt);
    else if (selectAt >= 0) select_run(selectAt);
}

}  // namespace app
