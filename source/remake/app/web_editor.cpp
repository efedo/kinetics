// Native HTML controls share the selected run, fit and report writer with ImGui.
#include "app/app.hpp"

#include <emscripten/bind.h>
#include <emscripten.h>

#include "app/ui_common.hpp"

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
        sheet.set("reportProblem", app.report_problem());
        sheet.set("summary", app::plain_model_label(a.model(), a.request.params) + ", " +
                             std::to_string(a.fit.n) + " points. " +
                             (a.weights.empty() ? "Residual SD " + kin::fmt_g(a.fit.stdDev) + "."
                                                : "Weighted residual SD " + kin::fmt_g(a.fit.stdDev) +
                                                  ". Flag at an absolute weighted residual of " +
                                                  kin::fmt_g(2 * a.fit.stdDev) + " or more."));
        auto verdict = val::array();
        for (const auto& v : app.current_verdict())
            verdict.call<void>("push", v.headline + (v.advice.empty() ? "" : " " + v.advice));
        for (const auto& note : a.notes) verdict.call<void>("push", note);
        sheet.set("verdict", verdict);

        auto parameters = val::array();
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
                std::isfinite(r.lo) && std::isfinite(r.hi) ? number_text(r.lo) + " to " + number_text(r.hi) :
                "Unavailable";
            const auto line = val::array();
            line.call<void>("push", r.name + (r.derived ? " (derived)" : ""), number_text(r.value),
                            r.fixed ? std::string() : number_text(r.sd), unit, interval);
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
                           i < a.yhat.size() ? number_text(a.yhat[i]) : std::string(),
                           i < a.resid.size() ? number_text(a.resid[i]) : std::string());
            if (!a.weights.empty())
                row.call<void>("push", number_text(a.weighted_residual(i)), std::string(a.largeResidual[i] ? "Yes" : "No"));
            points.call<void>("push", row);
        }
        sheet.set("points", points);
        return sheet;
    }

    static val fit(const std::string& text, const std::string& letter, bool allowFew) {
        auto failure = val::object();
        auto& app = *session;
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
        if (*model != app.model_) app.set_model(*model);
        app.set_table(points);
        if (app.request_fit(allowFew)) return snapshot();
        // The data are now in the editor even if the fit could not finish.
        failure = snapshot();
        failure.set("applied", true);
        if (std::exchange(app.openFewPoints_, false)) {
            failure.set("few", true);
            failure.set("message", std::string("Too few points for a reliable fit. Add data or choose Fit anyway."));
        } else {
            failure.set("message", app.has_error() ? app.notice_->text : std::string("The fit did not converge."));
        }
        return failure;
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
        model.set("axes", std::string(def.xName) + " and " + std::string(def.yName) +
                          (def.zName.empty() ? "" : ". All runs are fitted together using their " +
                                                     std::string(def.zName) + " levels."));
        models.call<void>("push", model);
    }
    val::module_property("installTableView")(models);
}
}  // namespace app
