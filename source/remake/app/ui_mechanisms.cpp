// Mechanisms tab (prototype; View > Mechanisms): the equations of
// core/mechanisms.hpp fitted to the runs, and compared with one another. It
// only reads the runs: the Results and Report tabs, v3.51's equations and
// saved analyses are untouched.

#include <imgui.h>
#include <imgui_stdlib.h>
#include <implot.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <random>

#include "app/app.hpp"
#include "app/theme.hpp"
#include "app/ui_common.hpp"

namespace app {
namespace {

// The tab's list: core's studies, then three calculations without a
// comparison of equations.
constexpr int kCompared = static_cast<int>(std::size(kin::kStudies));
constexpr int kTemperature = kCompared, kInitialRate = kCompared + 1, kIc50 = kCompared + 2, kEntries = kCompared + 3;

const char* entry_name(int e) {
    switch (e) {
    case kTemperature: return "Temperature (Eyring, Q10)";
    case kInitialRate: return "Initial rate of a progress curve";
    case kIc50: return "Ki from an IC50";
    default: return kin::study_def(static_cast<kin::Study>(e)).name.data();
    }
}

const char* weighting_label(kin::Weighting w) {
    switch (w) {
    case kin::Weighting::None: return "None (constant error)";
    case kin::Weighting::InverseY: return "1/Y";
    case kin::Weighting::InverseY2: return "1/Y\xC2\xB2 (constant % error)";
    case kin::Weighting::ReplicateSd: return "1/SD\xC2\xB2 of replicates";
    }
    return "";
}

std::vector<kin::Obs> observations(const std::vector<DataRow>& rows, double z) {
    std::vector<kin::Obs> out;
    for (const auto& r : rows) {
        double x = 0.0, y = 0.0;
        if (parse_cell(r.x, x) == CellState::Number && parse_cell(r.y, y) == CellState::Number) out.push_back({x, z, y});
    }
    return out;
}

// The second concentration of a run: as typed, or from a name such as "5"
// or "[I] = 5".
bool run_level(const Run& r, double& z) {
    if (parse_cell(r.level, z) == CellState::Number) return true;
    if (!r.level.empty()) return false;
    const size_t eq = r.name.rfind('=');
    return parse_cell(eq == std::string::npos ? r.name : r.name.substr(eq + 1), z) == CellState::Number;
}

std::string p_text(double p) { return p < 0.0001 ? "P < 0.0001" : "P = " + kin::fmt_g(p, 2); }

double number_or(const std::string& s, double fallback) {
    double v = 0.0;
    return parse_cell(s, v) == CellState::Number ? v : fallback;
}

void number_field(const char* label, const char* id, std::string& text, const char* tip) {
    field_label(label);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
    ImGui::InputText(id, &text, ImGuiInputTextFlags_CharsScientific);
    item_tooltip(tip);
}

}  // namespace

std::vector<kin::Obs> App::mechanism_data(std::string& why) {
    commit_run();
    const auto& def = kin::study_def(static_cast<kin::Study>(mech_.entry < kCompared ? mech_.entry : 0));
    if (mech_.entry >= kCompared || def.zName.empty()) return observations(runs_[static_cast<size_t>(current_)].rows, 0.0);
    std::vector<kin::Obs> out;
    for (size_t k = 0; k < runs_.size(); ++k) {
        double z = 0.0;
        const auto& r = runs_[k];
        if (run_point_count(static_cast<int>(k)) == 0) continue;
        if (!run_level(r, z)) {
            why = "Enter " + std::string(def.zName) + " for " + run_label(static_cast<int>(k)) + ".";
            return {};
        }
        const auto d = observations(r.rows, z);
        out.insert(out.end(), d.begin(), d.end());
    }
    return out;
}

void App::mechanism_example(int entry) {
    using M = kin::MechId;
    struct Sim {
        M truth;
        std::vector<double> p, xs, zs;
        double constant, noise;
        const char* about;
    };
    const std::vector<double> s = {0.5, 1, 2, 4, 8, 16};
    Sim sim{M::SubstrateInhibition, {2, 12, 10}, {0.25, 0.5, 1, 2, 4, 8, 16, 32}, {0}, 0, 0.015, "substrate inhibition, Km 2, Ksi 12, Vmax 10"};
    if (entry < kCompared) switch (static_cast<kin::Study>(entry)) {
        case kin::Study::SingleCurve: break;
        case kin::Study::Inhibition: sim = {M::Mixed, {2, 3, 9, 10}, s, {0, 2, 5, 10}, 0, 0.015, "mixed, Km 2, Kic 3, Kiu 9, Vmax 10"}; break;
        case kin::Study::TwoSubstrates: sim = {M::PingPong, {1.5, 3, 10}, {0.5, 1, 2, 4, 8}, {1, 2, 5, 10}, 0, 0.015, "ping-pong, KmA 1.5, KmB 3, Vmax 10"}; break;
        case kin::Study::TightBinding: sim = {M::Morrison, {3, 10}, {0, 5, 10, 20, 30, 40, 50, 60, 80, 100, 150}, {0}, 40, 0.01, "Ki,app 3, [E]t 40, v0 10"}; break;
        case kin::Study::PhProfile: sim = {M::PhBell, {5.8, 8.6, 10}, {4, 4.5, 5, 5.5, 6, 6.5, 7, 7.5, 8, 8.5, 9, 9.5, 10}, {0}, 0, 0.015, "pKa 5.8 and 8.6, Vmax 10"}; break;
        case kin::Study::Inactivation: sim = {M::Inactivation, {0.25, 6, 100}, {0, 1, 2, 4, 7, 10, 15, 20}, {0, 1, 3, 10, 30}, 0, 0.015, "kinact 0.25, KI 6"}; break;
        case kin::Study::Progress: sim = {M::Progress, {4, 1.5}, {0.5, 1, 2, 3, 4, 6, 8, 10, 13, 16, 20}, {2, 5, 20}, 0, 0.004, "Km 4, Vmax 1.5"}; break;
        }
    else if (entry == kInitialRate) sim = {M::Progress, {4, 1.5}, {0, 0.5, 1, 1.5, 2, 2.5, 3, 4, 5, 6, 7, 8, 10, 12, 14}, {10}, 0, 0.002, "initial rate 1.071"};
    const std::string about = entry == kTemperature ? "dH 50 kJ/mol, dS -40 J/(mol K)" : sim.about;

    confirm_replace("Opening the example", [this, entry, sim, about]() {
        std::mt19937 rng(11);
        auto gauss = [&rng]() {
            const double u = (static_cast<double>(rng()) + 1.0) / 4294967297.0;
            const double v = (static_cast<double>(rng()) + 1.0) / 4294967297.0;
            return std::sqrt(-2.0 * std::log(u)) * std::cos(6.283185307179586 * v);
        };
        std::vector<Run> runs;
        if (entry == kTemperature) {
            Run r{"Run 1", {}, "Simulated: " + about, {}, false, {}, {}};
            for (double c : {5.0, 12.0, 20.0, 28.0, 36.0, 44.0}) {
                const double t = c + 273.15;
                const double k = 2.0836619123327573e10 * t * std::exp((-40.0 - 50000.0 / t) / 8.314462618);
                r.rows.push_back({number_text(c), kin::fmt_g(std::log10(k * (1.0 + 0.02 * gauss())), 5)});
            }
            runs.push_back(std::move(r));
        } else {
            double top = 0.0;
            for (double z : sim.zs)
                for (double x : sim.xs) {
                    double v = 0.0;
                    kin::mech_evaluate(sim.truth, x, z, sim.constant, sim.p, v);
                    top = std::max(top, v);
                }
            for (size_t k = 0; k < sim.zs.size(); ++k) {
                const bool many = sim.zs.size() > 1;
                const auto& def = kin::study_def(static_cast<kin::Study>(entry < kCompared ? entry : 0));
                Run r{many ? std::string(def.zName) + " = " + number_text(sim.zs[k]) : std::string("Run 1"), {},
                      "Simulated: " + about, {}, false, {}, many ? number_text(sim.zs[k]) : std::string()};
                for (double x : sim.xs) {
                    double v = 0.0;
                    kin::mech_evaluate(sim.truth, x, sim.zs[k], sim.constant, sim.p, v);
                    r.rows.push_back({number_text(x), kin::fmt_g(v + sim.noise * top * gauss(), 4)});
                }
                runs.push_back(std::move(r));
            }
        }
        const bool several = runs.size() > 1;
        replace_runs(std::move(runs));
        if (several) levelName_ = std::string(kin::study_def(static_cast<kin::Study>(entry < kCompared ? entry : 0)).zName);
        analysisPath_.clear();
        mech_.result.reset();
        mech_.constant = sim.constant > 0.0 ? number_text(sim.constant) : std::string();
        mech_.example = about;
        select_tab(Tab::Mechanisms);
        if (entry < kCompared) compare_mechanisms_now();
    });
}

void App::compare_mechanisms_now() {
    std::string why;
    mech_.data = mechanism_data(why);
    mech_.fittedConstant = number_or(mech_.constant, 0.0);
    mech_.fittedWeighting = mech_.weighting;
    mech_.result = kin::compare_mechanisms(static_cast<kin::Study>(mech_.entry), mech_.data, mech_.weighting, mech_.fittedConstant);
    if (!why.empty()) mech_.result->error = why;
    else if (mech_.data.empty()) mech_.result->error = "Enter the data first.";
    mech_.selected = 0;
    mech_.refit = true;
}

void App::show_mechanisms(const std::string& study) {
    for (int e = 0; e < kEntries; ++e) {
        std::string n = entry_name(e);
        std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (!study.empty() && n.rfind(study, 0) == 0) {
            mech_.entry = e;
            if (e != kIc50) mechanism_example(e);
        }
    }
    select_tab(Tab::Mechanisms);
}

void App::draw_mechanisms_tab() {
    const float fs = ImGui::GetFontSize();
    ImGui::PushStyleColor(ImGuiCol_Text, palette().textDim);
    ImGui::TextWrapped("Prototype. These fits only read the runs; the Results and Report tabs stay as they are, and nothing "
                       "here is saved.");
    ImGui::PopStyleColor();
    ImGui::Spacing();

    field_label("Study");
    ImGui::SetNextItemWidth(fs * 16.0f);
    if (begin_combo("##study", entry_name(mech_.entry), ImGuiComboFlags_HeightLarge)) {
        for (int e = 0; e < kEntries; ++e) {
            if (e == kTemperature) ImGui::Separator();
            if (ImGui::Selectable(entry_name(e), e == mech_.entry) && e != mech_.entry) {
                mech_.entry = e;
                mech_.result.reset();
                mech_.example.clear();
            }
        }
        ImGui::EndCombo();
    }
    const bool compared = mech_.entry < kCompared;
    const auto study = static_cast<kin::Study>(compared ? mech_.entry : 0);
    const auto& def = kin::study_def(study);
    if (mech_.entry != kIc50) {
        same_line_if_fits(button_width("Simulated example"));
        if (ImGui::Button("Simulated example")) mechanism_example(mech_.entry);
        ImGui::SetItemTooltip("Replace the runs with a simulated experiment whose true constants are known");
    }
    if (!mech_.example.empty()) {
        ImGui::TextDisabled("Simulated data: %s.", mech_.example.c_str());
    }

    if (!compared) {
        draw_mechanism_calculation();
        return;
    }

    ImGui::TextDisabled("Data: %s.", def.about.data());
    ImGui::Spacing();
    field_label("Weights");
    ImGui::SetNextItemWidth(fs * 13.0f);
    if (begin_combo("##weights", weighting_label(mech_.weighting))) {
        for (auto w : {kin::Weighting::None, kin::Weighting::InverseY, kin::Weighting::InverseY2, kin::Weighting::ReplicateSd})
            if (ImGui::Selectable(weighting_label(w), w == mech_.weighting)) mech_.weighting = w;
        ImGui::EndCombo();
    }
    if (!def.constantName.empty()) {
        same_line_if_fits(fs * 10.0f);
        number_field(def.constantName.data(), "##enzyme", mech_.constant,
                     study == kin::Study::TightBinding ? "The enzyme's total concentration, in the units of [I]: the tight-binding equation needs it"
                                                       : "The enzyme's total concentration, for kcat (optional)");
    }

    // The second concentration of each run, as many to a line as fit.
    if (!def.zName.empty()) {
        for (size_t k = 0; k < runs_.size(); ++k) {
            ImGui::PushID(static_cast<int>(k));
            double z = 0.0;
            const bool known = run_level(runs_[k], z);
            const std::string label = def.zName.data() + std::string(" in run ") + std::to_string(k + 1);
            const float width = fs * 4.5f;
            if (k > 0) same_line_if_fits(ImGui::CalcTextSize(label.c_str()).x + width + ImGui::GetStyle().ItemSpacing.x);
            field_label(label);
            ImGui::SetNextItemWidth(width);
            const std::string hint = known && runs_[k].level.empty() ? number_text(z) : "enter";
            ImGui::InputTextWithHint("##level", hint.c_str(), &runs_[k].level, ImGuiInputTextFlags_CharsScientific);
            item_tooltip(run_label(static_cast<int>(k)) + ". Blank: read from the run's name, if it is a number or ends in one after =");
            ImGui::PopID();
        }
    }
    ImGui::Spacing();
    if (primary_button("Compare equations")) compare_mechanisms_now();
    if (!mech_.result) return;
    auto& cmp = *mech_.result;
    if (!cmp.error.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, palette().bad);
        ImGui::TextWrapped("%s", cmp.error.c_str());
        ImGui::PopStyleColor();
    }
    if (cmp.rows.empty()) return;
    std::string why;
    if (mechanism_data(why) != mech_.data || mech_.weighting != mech_.fittedWeighting ||
        number_or(mech_.constant, 0.0) != mech_.fittedConstant)
        warning_text("The data or settings have changed since: compare again.", "");
    draw_mechanism_results(study);
}

// The equations, best first; the one selected, with its constants; its graph.
void App::draw_mechanism_results(kin::Study study) {
    const float fs = ImGui::GetFontSize();
    auto& cmp = *mech_.result;
    ImGui::Spacing();
    if (ImGui::BeginTable("##equations", 5, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("Equation");
        ImGui::TableSetupColumn("R\xC2\xB2");
        ImGui::TableSetupColumn("\xCE\x94" "AICc");
        ImGui::TableSetupColumn("Akaike weight");
        ImGui::TableSetupColumn("F test");
        ImGui::TableHeadersRow();
        for (int i = 0; i < static_cast<int>(cmp.rows.size()); ++i) {
            const auto& row = cmp.rows[static_cast<size_t>(i)];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (ImGui::Selectable(kin::mech_def(row.fit.id).name.data(), i == mech_.selected, ImGuiSelectableFlags_SpanAllColumns))
                mech_.selected = i;
            ImGui::TableNextColumn();
            ImGui::Text("%.4f", row.fit.r2);
            ImGui::TableNextColumn();
            if (std::isfinite(row.deltaAicc)) ImGui::Text("%.1f", row.deltaAicc);
            else ImGui::TextDisabled("too few points");
            ImGui::TableNextColumn();
            if (std::isfinite(row.akaikeWeight)) ImGui::Text("%.1f%%", 100.0 * row.akaikeWeight);
            ImGui::TableNextColumn();
            std::string t;
            for (const auto& f : row.tests)
                t += (t.empty() ? "" : "; ") + std::string("against ") + std::string(kin::mech_def(f.against).name) + " " + p_text(f.p);
            ImGui::TextUnformatted(t.c_str());
        }
        ImGui::EndTable();
    }
    ImGui::PushStyleColor(ImGuiCol_Text, palette().textDim);
    ImGui::TextWrapped("The lowest AICc fits best for its number of constants; a difference under 2 is no real preference. F test: a "
                       "small P means the simpler equation does not fit as well as the more general one.");
    ImGui::PopStyleColor();

    const auto& fit = cmp.rows[static_cast<size_t>(std::clamp(mech_.selected, 0, static_cast<int>(cmp.rows.size()) - 1))].fit;
    const auto& def = kin::mech_def(fit.id);
    ImGui::Spacing();
    // In a wide panel the graph goes beside the constants.
    const bool wide = ImGui::GetContentRegionAvail().x > fs * 46.0f;
    if (wide) {
        ImGui::Columns(2, "##fit", false);
        ImGui::SetColumnWidth(0, fs * 22.0f);
    }
    section_heading(std::string(def.name));
    ImGui::PushStyleColor(ImGuiCol_Text, palette().textDim);
    ImGui::TextWrapped("%s", def.equation.data());
    ImGui::PopStyleColor();
    if (!fit.ok) warning_text(fit.message.c_str(), "");
    if (ImGui::BeginTable("##constants", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("");
        ImGui::TableSetupColumn("Value");
        ImGui::TableSetupColumn("\xC2\xB1 SD");
        ImGui::TableSetupColumn("95% interval");
        ImGui::TableHeadersRow();
        auto line = [&](const std::string& name, double v, double sd, const std::string& ci) {
            const auto t = format_value_sd(v, sd);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(name.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(t.value.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(t.sd.empty() ? "" : ("\xC2\xB1 " + t.sd).c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(ci.c_str());
        };
        for (const auto& p : fit.params) {
            if (p.atBound) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(p.name.c_str());
                ImGui::TableNextColumn();
                ImGui::TextColored(palette().warning, "%s", p.value > 1.0 ? "no upper limit" : "no lower limit");
                ImGui::SetItemTooltip("The data do not determine this constant: the fit ran towards the end of its range");
                continue;
            }
            const auto lo = format_value_sd(p.lo, p.sd), hi = format_value_sd(p.hi, p.sd);
            line(p.name, p.value, p.sd, std::isfinite(p.lo) ? lo.value + " to " + hi.value : "");
        }
        for (const auto& d : kin::turnover(fit, mech_.fittedConstant)) line(d.name, d.value, d.sd, "");
        ImGui::EndTable();
    }
    if (fit.yhat.empty()) {
        if (wide) ImGui::Columns(1);
        return;
    }
    if (wide) ImGui::NextColumn();

    // The graph: the data and the curve at each level.
    const bool rates = study == kin::Study::SingleCurve || study == kin::Study::Inhibition || study == kin::Study::TwoSubstrates;
    ImGui::Spacing();
    if (rates) {
        int r = mech_.reciprocal ? 1 : 0;
        if (ImGui::RadioButton("Rates", &r, 0)) mech_.reciprocal = false, mech_.refit = true;
        ImGui::SameLine();
        if (ImGui::RadioButton("Double reciprocal", &r, 1)) mech_.reciprocal = true, mech_.refit = true;
    }
    const bool reciprocal = rates && mech_.reciprocal;
    std::vector<double> levels;
    double xMin = INFINITY, xMax = -INFINITY, yMax = 0.0, xPos = INFINITY;
    for (const auto& o : mech_.data) {
        if (std::find(levels.begin(), levels.end(), o.z) == levels.end()) levels.push_back(o.z);
        xMin = std::min(xMin, o.x);
        xMax = std::max(xMax, o.x);
        if (o.x > 0.0) xPos = std::min(xPos, o.x);
        yMax = std::max(yMax, o.y);
    }
    const auto& sd = kin::study_def(study);
    const std::string xl = reciprocal ? "1/" + std::string(sd.xName) : std::string(sd.xName);
    const std::string yl = reciprocal ? "1/" + std::string(sd.yName) : std::string(sd.yName);
    const float h = std::max(fs * 18.0f, ImGui::GetContentRegionAvail().x * 0.4f);
    if (!ImPlot::BeginPlot("##mechplot", ImVec2(-1, h), levels.size() > 1 ? ImPlotFlags_NoTitle : ImPlotFlags_NoTitle | ImPlotFlags_NoLegend)) {
        if (wide) ImGui::Columns(1);
        return;
    }
    ImPlot::SetupAxes(xl.c_str(), yl.c_str());
    ImPlot::SetupLegend(ImPlotLocation_East, ImPlotLegendFlags_Outside);
    if (mech_.refit) {
        if (reciprocal) {
            double top = 0.0;
            for (const auto& o : mech_.data)
                if (o.x > 0.0 && o.y > 0.0) top = std::max(top, 1.0 / o.y);
            ImPlot::SetupAxesLimits(-0.35 / xPos, 1.08 / xPos, 0.0, 1.1 * top, ImPlotCond_Always);
        } else {
            const double x0 = study == kin::Study::PhProfile ? xMin - 0.3 : 0.0;
            ImPlot::SetupAxesLimits(x0, xMax + 0.04 * (xMax - x0), 0.0, 1.12 * yMax, ImPlotCond_Always);
        }
        mech_.refit = false;
    }
    for (size_t k = 0; k < levels.size(); ++k) {
        const double z = levels[k];
        std::vector<double> px, py, cx, cy;
        for (const auto& o : mech_.data) {
            if (o.z != z || (reciprocal && (o.x <= 0.0 || o.y <= 0.0))) continue;
            px.push_back(reciprocal ? 1.0 / o.x : o.x);
            py.push_back(reciprocal ? 1.0 / o.y : o.y);
        }
        const double a = reciprocal ? -0.3 / xPos : (study == kin::Study::PhProfile ? xMin : 0.0);
        const double b = reciprocal ? 1.05 / xPos : xMax;
        for (int i = 0; i <= 240; ++i) {
            const double u = a + (b - a) * i / 240.0;
            if (reciprocal && std::fabs(u) < 1e-12) continue;
            double v = 0.0;
            if (!kin::mech_evaluate(fit.id, reciprocal ? 1.0 / u : u, z, mech_.fittedConstant, fit.lsq.p, v)) continue;
            if (reciprocal && std::fabs(v) < 1e-12) continue;
            cx.push_back(u);
            cy.push_back(reciprocal ? 1.0 / v : v);
        }
        const std::string label = sd.zName.empty() ? std::string("Fit") : std::string(sd.zName) + " = " + number_text(z);
        ImPlotSpec curve;
        curve.LineColor = ImPlot::GetColormapColor(static_cast<int>(k));
        curve.LineWeight = 2.0f;
        ImPlot::PlotLine(label.c_str(), cx.data(), cy.data(), static_cast<int>(cx.size()), curve);
        ImPlotSpec pts;
        pts.Marker = ImPlotMarker_Circle;
        pts.MarkerSize = 4.5f;
        pts.LineColor = curve.LineColor;
        pts.MarkerFillColor = curve.LineColor;
        ImPlot::PlotScatter(label.c_str(), px.data(), py.data(), static_cast<int>(px.size()), pts);
    }
    ImPlot::EndPlot();
    if (wide) ImGui::Columns(1);
}

// The calculations without a comparison: temperature, initial rate, IC50.
void App::draw_mechanism_calculation() {
    std::string why;
    auto line = [](const char* name, double v, double sd, const char* unit) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(name);
        ImGui::TableNextColumn();
        ImGui::Text("%s %s", format_value_pm(v, sd).c_str(), unit);
    };
    auto failed = [](const std::string& text) {
        ImGui::PushStyleColor(ImGuiCol_Text, palette().bad);
        ImGui::TextWrapped("%s", text.c_str());
        ImGui::PopStyleColor();
    };
    ImGui::Spacing();
    if (mech_.entry == kTemperature) {
        ImGui::TextDisabled("Data: log10 of the rate constant over temperature (\xC2\xB0" "C), as for the Arrhenius equation: the run shown.");
        number_field("Activation at \xC2\xB0" "C", "##at", mech_.atC, "The temperature that \xCE\x94G and Q10 are given for");
        number_field("Multiply by", "##factor", mech_.factor,
                     "What turns the rates into rate constants per second, such as 1/[E]t. It changes \xCE\x94S and \xCE\x94G, not \xCE\x94H or Q10.");
        auto data = mechanism_data(why);
        for (auto& o : data) o.y = std::pow(10.0, o.y) * number_or(mech_.factor, 1.0);
        if (data.size() < 3) {
            ImGui::TextDisabled("Enter at least three temperatures.");
            return;
        }
        const auto e = kin::eyring(data, number_or(mech_.atC, 25.0));
        if (!e.ok) return failed(e.error);
        if (ImGui::BeginTable("##eyring", 2, ImGuiTableFlags_SizingFixedFit)) {
            line("\xCE\x94H\xE2\x80\xA1", e.dH, e.sdDH, "kJ/mol");
            line("\xCE\x94S\xE2\x80\xA1", e.dS, e.sdDS, "J/(mol K)");
            line("\xCE\x94G\xE2\x80\xA1", e.dG, e.sdDG, "kJ/mol");
            line("Ea", e.ea, e.sdDH, "kJ/mol");
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted("Q10");
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(kin::fmt_g(e.q10, 3).c_str());
            ImGui::EndTable();
        }
    } else if (mech_.entry == kInitialRate) {
        ImGui::TextDisabled("Data: signal over time: the run shown.");
        number_field("\xCE\xB5 \xC3\x97 path length", "##epsl", mech_.epsl, "Absorptivity times path length, to turn absorbance into concentration; 1 for none");
        const auto r = kin::initial_rate(mechanism_data(why), number_or(mech_.epsl, 1.0));
        if (!r.ok) return failed(r.error);
        if (ImGui::BeginTable("##rate", 2, ImGuiTableFlags_SizingFixedFit)) {
            line("Initial rate", r.rate, r.sd, "");
            ImGui::EndTable();
        }
        ImGui::TextDisabled("From the first %d points: the longest start that a straight line fits as well as a parabola.", r.points);
        warning_text("On a curve that bends, this reads low: by 4 to 9% in simulations, which its SD does not show. If [S]0 is "
                     "known, Progress curves fits the whole curve without that error.", "");
    } else {
        number_field("IC50", "##ic50", mech_.ic50, "The inhibitor concentration that halves the rate");
        number_field("[S]", "##s", mech_.s, "The substrate concentration it was measured at");
        number_field("Km", "##km", mech_.km, "The enzyme's Km for that substrate");
        const double ic50 = number_or(mech_.ic50, 0.0), s = number_or(mech_.s, 0.0), km = number_or(mech_.km, 0.0);
        if (!(ic50 > 0.0 && s > 0.0 && km > 0.0)) return;
        if (ImGui::BeginTable("##ki", 2, ImGuiTableFlags_SizingFixedFit)) {
            line("Ki, if competitive", kin::cheng_prusoff(kin::MechId::Competitive, ic50, s, km), 0.0, "");
            line("Ki, if uncompetitive", kin::cheng_prusoff(kin::MechId::Uncompetitive, ic50, s, km), 0.0, "");
            line("Ki, if noncompetitive", kin::cheng_prusoff(kin::MechId::Noncompetitive, ic50, s, km), 0.0, "");
            ImGui::EndTable();
        }
    }
}

}  // namespace app
