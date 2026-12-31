// Native HTML controls share the selected run, fit and report writer with ImGui.
#include "app/app.hpp"

#include <emscripten/bind.h>
#include <emscripten.h>

#include "app/ui_common.hpp"
#include "core/figures.hpp"
#include "core/project.hpp"

namespace app {
namespace {
using emscripten::val;
App* session = nullptr;  // lives for the duration of the web main loop

std::string axis(std::string_view name, const std::string& unit) {
    return std::string(name) + (unit.empty() ? "" : " (" + unit + ")");
}
}  // namespace

struct WebEditor {
    static val snapshot() {
        const App& app = *session;
        auto sheet = val::object();
        const auto& def = kin::model_def(app.model_);
        sheet.set("run", app.run_label(app.current_));
        const auto citation = app.citation(app.current_);
        sheet.set("citation", citation);
        sheet.set("citationLink", std::string(kin::citation_link(citation)));
        sheet.set("index", app.current_);
        auto runs = val::array();
        for (int k = 0; k < static_cast<int>(app.runs_.size()); ++k) {
            auto r = val::object();
            const auto& run = app.runs_[static_cast<size_t>(k)];
            r.set("name", app.run_label(k));
            r.set("level", run.level);
            r.set("status", !run.error.empty() ? run.error :
                            app.run_stale(k) ? std::string("Fit again") :
                            app.fitted_for_save(k) ? std::string("Fitted") : std::string("Unfitted"));
            runs.call<void>("push", r);
        }
        sheet.set("runs", runs);
        sheet.set("enzyme", app.enzymeText_);
        sheet.set("substrate", app.assaySubstrateText_);
        sheet.set("km", app.assayKmText_);
        sheet.set("time", std::to_string(static_cast<int>(app.rateTime_)));
        sheet.set("levelName", app.levelName_);
        sheet.set("model", std::string(1, def.letter));
        std::string text;
        for (const auto& row : app.rows_)
            if (!row.x.empty() || !row.y.empty()) text += row.x + "\t" + row.y + "\n";
        sheet.set("data", text);
        sheet.set("unsaved", app.has_unsaved_changes());
        sheet.set("message", app.has_error() ? app.notice_->text : std::string());
        const auto tsv = app.current_results_text();
        if (tsv.empty()) return sheet;
        const auto& a = *app.analysis_;
        sheet.set("tsv", tsv);
        auto problem = app.report_problem();
        if (!problem.empty() && app.runs_.size() > 1)
            problem += " Choose Fit all to update the other runs.";
        sheet.set("reportProblem", problem);
        sheet.set("summary", app::plain_model_label(a.model(), a.request.params) + ", " +
                             std::to_string(a.fit.n) + " points. " +
                             (a.weights.empty() ? "Residual SD " + kin::to_digits(a.fit.stdDev) + "."
                                                : "Weighted residual SD " + kin::to_digits(a.fit.stdDev) +
                                                  ". Flag at an absolute weighted residual of " +
                                                  kin::to_digits(2 * a.fit.stdDev) + " or more."));
        auto verdict = val::array();
        for (const auto& v : app.current_verdict())
            verdict.call<void>("push", v.headline + (v.advice.empty() ? "" : " " + v.advice));
        for (const auto& note : a.notes) verdict.call<void>("push", note);
        sheet.set("verdict", verdict);

        auto parameters = val::array();
        // As on screen: every digit is in what Copy results and Export CSV give.
        const int digits = kin::data_digits(a);
        const double sd = a.fit.stdDev;
        auto rows = a.parameter_rows();
        const size_t own = rows.size();
        for (auto& r : a.derived_quantities()) rows.push_back(std::move(r));
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto& r = rows[i];
            std::string unit;
            if (i < def.params.size()) unit = app.unit_of(def.params[i].role, a.model());
            else if (i >= own) unit = kin::fill_x_unit(r.unit, app.xUnit_, def.xName);
            const std::string interval =
                r.atBound && r.derived ? "Input at limit. No reliable interval." :
                r.atBound ? "At limit. No reliable interval." :
                r.fixed ? "Fixed" :
                std::isfinite(r.lo) && std::isfinite(r.hi)
                    ? kin::format_value_sd(r.lo, r.sd, digits).value + " to " + kin::format_value_sd(r.hi, r.sd, digits).value
                    : "Unavailable";
            const auto t = kin::format_value_sd(r.value, r.sd, digits);
            const auto line = val::array();
            line.call<void>("push", r.name + (r.derived ? " (derived)" : ""),
                            r.fixed ? kin::entered_text(r.value, digits) : t.value, r.fixed ? std::string() : t.sd, unit,
                            interval);
            parameters.call<void>("push", line);
        }
        sheet.set("parameters", parameters);
        auto headings = val::array();
        headings.call<void>("push", std::string("Point"), app.x_heading(a.model()));
        if (!a.z.empty()) headings.call<void>("push", std::string(def.zName));
        headings.call<void>("push", app.y_heading(a.model()), axis("Fitted", app.yUnit_), axis("Residual", app.yUnit_));
        if (!a.weights.empty()) headings.call<void>("push", std::string("Weighted residual"), std::string("Flagged"));
        sheet.set("headings", headings);
        auto points = val::array();
        for (size_t i = 0; i < a.data.size(); ++i) {
            auto row = val::array();
            row.call<void>("push", std::to_string(i + 1), number_text(a.data[i].x));
            if (!a.z.empty()) row.call<void>("push", number_text(a.z[i]));
            row.call<void>("push", number_text(a.data[i].y),
                           i < a.yhat.size() ? kin::format_value_sd(a.yhat[i], sd, digits).value : std::string(),
                           i < a.resid.size() ? kin::format_value_sd(a.resid[i], sd, 2).value : std::string());
            if (!a.weights.empty())
                row.call<void>("push", kin::format_value_sd(a.weighted_residual(i), sd, 2).value,
                               std::string(a.largeResidual[i] ? "Yes" : "No"));
            points.call<void>("push", row);
        }
        sheet.set("points", points);
        return sheet;
    }

    static val select_run(int index) {
        if (index == -1) session->add_run();
        else session->select_run(index);
        return snapshot();
    }

    static val save() {
        session->save_analysis("/downloads/analysis.kinetics");
        return snapshot();
    }

    // A failed trial or a request for confirmation must leave every run
    // untouched, including its model, results and project dirty flag.
    static val submit(const std::string& text, const std::string& letter, bool allowFew,
                      const std::string& action, const val& fields) {
        auto failure = val::object();
        const auto model = kin::model_from_letter(letter.empty() ? 0 : letter.front());
        const auto parsed = kin::parse_run_table(text);
        if (!model || !parsed.file || parsed.file->runs.size() != 1) {
            failure.set("message", parsed.error.empty() ? "Enter two columns of data for this run." : parsed.error);
            return failure;
        }
        const auto points = parsed.file->table_rows();
        if (kin::clean_data(points).empty()) {
            failure.set("message", std::string("Enter at least one complete data pair."));
            return failure;
        }
        App draft = *session;
        draft.openFewPoints_ = false;
        if (*model != draft.model_) draft.set_model(*model);
        draft.set_table(points);
        if (!fields.isUndefined()) {
            for (size_t i = 0; i < draft.runs_.size(); ++i) {
                auto level = fields["levels"][static_cast<unsigned>(i)].as<std::string>();
                if (draft.runs_[i].level != level) {
                    draft.runs_[i].level = std::move(level);
                    draft.level_changed();
                }
            }
            const auto time = static_cast<kin::TimeUnit>(fields["time"].as<int>());
            const auto enzyme = fields["enzyme"].as<std::string>();
            const auto substrate = fields["substrate"].as<std::string>();
            const auto km = fields["km"].as<std::string>();
            if (draft.rateTime_ != time || draft.enzymeText_ != enzyme ||
                draft.assaySubstrateText_ != substrate || draft.assayKmText_ != km) {
                draft.assaySubstrateText_ = substrate;
                draft.assayKmText_ = km;
                draft.set_enzyme(enzyme, time);
            }
        }
        bool ok = true;
        if (action == "apply") ok = draft.validate_analysis(false, true);
        else {
            if (action == "all" && !kin::uses_level(*model)) {
                for (int k = 0; k < static_cast<int>(draft.runs_.size()); ++k) {
                    const int count = draft.run_point_count(k);
                    if (!count) {
                        draft.error(draft.run_label(k) + " needs data before fitting all runs.");
                        ok = false;
                        break;
                    }
                    if (!allowFew && kin::too_few_points(*model, draft.params_, static_cast<size_t>(count))) {
                        draft.openFewPoints_ = true;
                        ok = false;
                        break;
                    }
                }
                if (ok) ok = draft.fit_all_runs();
            } else ok = draft.request_fit(allowFew);
        }
        if (ok) {
            *session = std::move(draft);
            return snapshot();
        }
        if (draft.openFewPoints_) {
            failure.set("few", true);
            failure.set("message", std::string("Too few points for a reliable fit. Add data or confirm the fit."));
        } else {
            auto message = draft.has_error() ? draft.notice_->text : std::string("The fit did not converge.");
            if (action == "all") {
                for (size_t i = 0; i < draft.runs_.size(); ++i) {
                    if (!draft.runs_[i].error.empty())
                        message += " " + draft.run_label(static_cast<int>(i)) + " — " + draft.runs_[i].error;
                }
            }
            failure.set("message", message);
        }
        return failure;
    }

    static val fit(const std::string& text, const std::string& letter, bool allowFew) {
        return submit(text, letter, allowFew, "fit", val::undefined());
    }

    static std::string results_csv() {
        session->export_results("/downloads/fit-results.csv");
        return session->notice_->text;
    }

    static std::string report() {
        session->write_report();
        return session->notice_ ? session->notice_->text : session->report_.status;
    }
};

EMSCRIPTEN_BINDINGS(table_view) {
    emscripten::function("cancelTablePaste", &app::cancel_table_paste);
    emscripten::function("cancelFileRead", &app::cancel_file_read);
    emscripten::function("selectSheetRun", &WebEditor::select_run);
    emscripten::function("saveSheet", &WebEditor::save);
    emscripten::function("submitSheet", &WebEditor::submit);
    emscripten::function("readSheet", &WebEditor::snapshot);
    emscripten::function("fitSheet", &WebEditor::fit);
    emscripten::function("writeSheetReport", &WebEditor::report);
    emscripten::function("exportSheetResults", &WebEditor::results_csv);
}

void install_web_editor(App& app) {
    session = &app;
    auto models = val::array();
    for (const auto& def : kin::all_models()) {
        auto model = val::object();
        model.set("letter", std::string(1, def.letter));
        model.set("name", std::string(equation_name(def.id)));
        model.set("level", std::string(def.zName));
        model.set("axes", std::string(def.xName) + " and " + std::string(def.yName) +
                          (def.zName.empty() ? "" : ". All runs are fitted together using their " +
                                                     std::string(def.zName) + " levels."));
        models.call<void>("push", model);
    }
    val::module_property("installTableView")(models);
}
}  // namespace app
