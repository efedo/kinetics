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

namespace app {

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
    bool reread = false;
    if (runsAsImported_) {
        if (runsTable_) {
            field_label("Runs are in the file's");
            int rows = runsInRows_ ? 1 : 0;
            if (ImGui::RadioButton("columns", &rows, 0) && runsInRows_) {
                runsInRows_ = false;
                reread = true;
            }
            ImGui::SetItemTooltip("The first column holds the concentrations, and each further column a run");
            ImGui::SameLine();
            if (ImGui::RadioButton("rows", &rows, 1) && !runsInRows_) {
                runsInRows_ = true;
                reread = true;
            }
            ImGui::SetItemTooltip("The first row holds the concentrations, and each further row a run");
            ImGui::SameLine();
        }
        if (ImGui::Checkbox("Treat any negative value as missing", &import_.negativeIsMissing)) {
            save_settings();
            reread = true;
        }
        item_tooltip("Version 3.51 skipped every negative value in a file. Turn this off to analyse negative "
                     "log10(v) or Y values; only exactly -1 is then treated as missing. The file is read again.");
    }

    // What the runs differ in, named here; each run's value is in the table.
    // The column and the Data section's field follow once it has a name or
    // a run has a value.
    const bool levels = levels_shown();
    if (levels || n > 1) {
        field_label("Runs differ in");
        ImGui::SetNextItemWidth(fs * 6.0f);
        const std::string hint = kin::uses_level(model_) ? std::string(kin::model_def(model_).zName) : "e.g. [I]";
        // An edit here would be lost by reading the file again.
        if (ImGui::InputTextWithHint("##levelname", hint.c_str(), &levelName_)) runsAsImported_ = false;
        item_tooltip("What changes from run to run, such as the inhibitor's concentration, [I]: its name here, and "
                     "each run's value in the table. Saved with the analysis, and read from headings such as "
                     "\"[I] = 5\" or \"5\" when runs are imported.");
    }

    ImGui::Spacing();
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
    ImGui::Spacing();

    // The runs and their results (the constants of the runs together are
    // on the Results tab).
    const auto& def = kin::model_def(model_);
    std::vector<std::string> names;
    if (!joint_)
        for (const auto& p : def.params) names.emplace_back(p.name);
    // Run, the level, Points, Status, then (unless fitted together) each
    // constant and the residual SD.
    const int cols = (joint_ ? 3 : 4) + (levels ? 1 : 0) + static_cast<int>(names.size());
    // Clicks on the list, acted on after it is drawn.
    int selectAt = -1, fitAt = -1, deleteAt = -1;
    if (ImGui::BeginTable("##runs", cols, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("Run");
        const std::string heading = level_heading();
        if (levels) ImGui::TableSetupColumn(heading.c_str());
        ImGui::TableSetupColumn("Points");
        ImGui::TableSetupColumn("Status");
        for (const auto& nm : names) ImGui::TableSetupColumn(nm.c_str());
        if (!joint_) ImGui::TableSetupColumn("Residual SD");
        ImGui::TableHeadersRow();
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
                                                 ImGuiInputTextFlags_CharsScientific)) {
                        runsAsImported_ = false;
                        level_changed();
                    }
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
            const auto* a = run_analysis(k);
            const auto& failure = runs_[static_cast<size_t>(k)].error;
            if (!a) {
                if (!failure.empty()) {
                    ImGui::TextColored(palette().bad, "failed");
                    item_tooltip(failure);
                } else {
                    ImGui::TextDisabled("not fitted");
                }
            } else if (run_stale(k)) {
                ImGui::TextColored(palette().warning, "out of date");
                ImGui::SetItemTooltip("The equation or options have changed since this run was fitted");
            } else if (joint_) {
                ImGui::TextUnformatted(run_point_count(k) > 0 ? "fitted together" : "no data");
                ImGui::SetItemTooltip("All the runs were fitted at once, each at its %s: their constants and the "
                                      "verdict are on the Results tab.",
                                      level_heading().c_str());
            } else {
                // The Results tab's verdict, in a word, with its lines in the tooltip.
                const auto verdict = fit_verdict(*a);
                switch (worst_level(verdict)) {
                case VerdictLevel::Good: ImGui::TextUnformatted("good fit"); break;
                case VerdictLevel::Caution: ImGui::TextColored(palette().warning, "check"); break;
                case VerdictLevel::Bad: ImGui::TextColored(palette().bad, "poor fit"); break;
                }
                std::string why;
                for (const auto& v : verdict) why += (why.empty() ? "" : "\n") + v.headline;
                item_tooltip(why);
            }
            const bool dim = a && run_stale(k);
            if (dim) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, kStaleAlpha);
            // The constants of a run fitted with another equation are left out.
            for (size_t j = 0; j < names.size(); ++j) {
                ImGui::TableNextColumn();
                if (!a || j >= a->fit.p.size() || a->model() != model_) continue;
                ImGui::TextUnformatted(format_value_pm(a->fit.p[j], a->fit.sd[j]).c_str());
                ImGui::SetItemTooltip("%s \xC2\xB1 %s", kin::fmt_g(a->fit.p[j]).c_str(), kin::fmt_g(a->fit.sd[j]).c_str());
            }
            if (!joint_) {
                ImGui::TableNextColumn();
                if (a) ImGui::TextUnformatted(kin::fmt_g(a->fit.stdDev, 3).c_str());
            }
            if (dim) ImGui::PopStyleVar();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (ImGui::Button("+ Add run")) add_run();
    ImGui::SetItemTooltip("A new run with an empty table, to type or paste its data into");
    ImGui::SameLine();
    ImGui::BeginDisabled(n < 2 && !have_data());
    const bool clearAll = ImGui::Button("Clear all runs");
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Remove every run and its results, leaving one empty run (Undo in the status bar). The "
                          "equation and fitting options stay.");

    // Changes to the list, after it is drawn.
    if (reread) reread_runs_file();
    else if (clearAll) clear_all_runs();
    else if (fitAt >= 0) fit_run(fitAt);
    else if (deleteAt >= 0) delete_run(deleteAt);
    else if (selectAt >= 0) select_run(selectAt);
}

}  // namespace app
