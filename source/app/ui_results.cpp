// Right panel: its tabs, Getting started, the Results tab (verdict,
// parameters, the Calculate box, graph, Compare equations and residuals on
// one screen; v3.51 View menu and Calculate > new X / new Y) and the Report
// tab. The graph itself is drawn in ui_plot.cpp, the Runs tab in ui_runs.cpp.

#include <imgui.h>
#include <imgui_internal.h>  // GetCurrentTabBar
#include <imgui_stdlib.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "app/app.hpp"
#include "app/theme.hpp"
#include "app/ui_common.hpp"
#include "core/stats.hpp"

namespace app {
namespace {

struct PlainLine {
    std::string text;
    bool warn = false;  // shown in amber
};

std::string p_text(double p) { return p < 0.0001 ? std::string("P < 0.0001") : "P = " + kin::fmt_g(p, 2); }

// "0.20–5.00", for the ranges of the data in units of a fitted constant.
std::string range_text(double lo, double hi) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.2f\xE2\x80\x93%.2f", lo, hi);
    return buf;
}

// "X differs significantly from 1 (P = 0.00014; t = 10.4, 5 df)."
PlainLine significance(const std::string& subject, const char* versus, double t, int df, double p) {
    const bool sig = p < 0.05;
    return {subject + (sig ? " differs significantly from " : " is not significantly different from ") + versus + " (" +
                p_text(p) + "; t = " + kin::fmt_g(t, 3) + ", " + std::to_string(df) + " df).",
            false};
}

// The v3.51 interpretation lines (Analysis::interpretation, which the
// report keeps) in plainer words for the screen.
std::vector<PlainLine> plain_interpretation(const kin::Analysis& a) {
    std::vector<PlainLine> out;
    const auto m = a.model();
    const auto& def = kin::model_def(m);
    const auto& p = a.fit.p;
    if (a.linear) {
        const auto& lr = *a.linear;
        out.push_back({"Correlation coefficient r = " + kin::fmt_g(lr.r, 4) + " \xC2\xB1 " + kin::fmt_g(lr.sdR, 2) + "."});
        if (lr.msError == 0.0) {
            out.push_back({"Exact line. Coefficient tests are unavailable with zero residual variance."});
            return out;
        }
        out.push_back(significance("The slope", "0", lr.tSlopeVs0, lr.df, lr.pSlopeVs0));
        out.push_back(significance("The slope", "1", lr.tSlopeVs1, lr.df, lr.pSlopeVs1));
        if (!lr.interceptFixed) out.push_back(significance("The intercept", "0", lr.tIntercept, lr.df, lr.pIntercept));
        out.push_back({"Regression F = " + kin::fmt_g(lr.fRegression, 4) + " (1 and " + std::to_string(lr.df) + " df), " +
                       p_text(lr.pRegression) + "."});
        if (lr.replicates && lr.dfDeviation > 0 && lr.ssPureError > 0.0)
            out.push_back({"Lack of fit, from the replicated X values: F = " + kin::fmt_g(lr.fLackOfFit, 4) + " (" +
                               std::to_string(lr.dfDeviation) + " and " + std::to_string(lr.dfPureError) + " df), " +
                               p_text(lr.pLackOfFit) + ".",
                           lr.pLackOfFit < 0.05});
        return out;
    }
    // The ranges below are of a concentration against its constant: not for
    // temperatures, pH or time.
    if (def.family == kin::Family::Arrhenius || def.family == kin::Family::PhProfile ||
        def.family == kin::Family::Inactivation || def.family == kin::Family::Progress)
        return out;

    const auto iK = kin::param_index(m, kin::Role::HalfSat);
    const auto iV = kin::param_index(m, kin::Role::Vmax);
    const auto iV0 = kin::param_index(m, kin::Role::V0);
    const auto ih = kin::param_index(m, kin::Role::HillCoeff);
    const bool inhibition = def.family == kin::Family::Inhibition;
    const std::string xName(def.xName);
    // (Tight binding's range is set by [E]t rather than by Ki,app.)
    if (iK && m != kin::ModelId::TightBinding && p[static_cast<size_t>(*iK)] != 0.0) {
        const double K = p[static_cast<size_t>(*iK)];
        const std::string k(def.params[static_cast<size_t>(*iK)].name);
        out.push_back({xName + " spans " + range_text(a.xMin / K, a.xMax / K) + " \xC3\x97 " + k +
                       "; about 0.2\xE2\x80\x93" "5 \xC3\x97 " + k + " is a good range."});
    }
    if (!inhibition && iV && p[static_cast<size_t>(*iV)] != 0.0) {
        const double V = p[static_cast<size_t>(*iV)];
        out.push_back({"v spans " + range_text(a.yMin / V, a.yMax / V) + " \xC3\x97 Vmax."});
    } else if (inhibition && iV0 && p[static_cast<size_t>(*iV0)] != 0.0) {
        const double v0 = p[static_cast<size_t>(*iV0)];
        out.push_back({"v spans " + range_text(a.yMin / v0, a.yMax / v0) + " \xC3\x97 v0."});
    }
    if (def.family == kin::Family::Activation && iV && iV0) {
        const double v0 = p[static_cast<size_t>(*iV0)];
        if (v0 != 0.0)
            out.push_back({"Fold activation (Vmax / v0): " + kin::fmt_g(p[static_cast<size_t>(*iV)] / v0, 3) + "."});
    }
    if (ih) {
        const size_t j = static_cast<size_t>(*ih);
        if (a.fit.fixed[j]) {
            out.push_back({"The Hill coefficient was fixed, so it was not tested against 1."});
        } else if (a.hill_test_constrained(j)) {
            out.push_back({"The Hill coefficient or its reference value is constrained by a limit. The two-sided test is unavailable."});
        } else if (a.fit.identifiable && std::isfinite(a.fit.sd[j]) && a.fit.sd[j] > 0.0 && a.fit.dof > 0) {
            const double t = std::fabs(p[j] - 1.0) / a.fit.sd[j];
            const double pt = kin::t_two_tailed_p(t, a.fit.dof);
            auto line = significance("The Hill coefficient", "1", t, a.fit.dof, pt);
            if (pt >= 0.05 && def.family == kin::Family::Hill)
                line.text += " The Michaelis-Menten equation may describe these data as well.";
            else if (pt >= 0.05 && def.family == kin::Family::Activation)
                line.text += " The activator equation with h = 1 may describe these data as well.";
            out.push_back(line);
        }
    }
    return out;
}

// "a, b and c".
std::string join_names(const std::vector<std::string>& names) {
    std::string s;
    for (size_t i = 0; i < names.size(); ++i)
        s += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
    return s;
}

// Whether a parameter's relative SD says how well the data determine it. An
// offset that may well be near zero (an activator's v0, vmin, the intercept,
// log10(A)) has a large relative SD however good the fit.
bool judged_by_relative_sd(kin::Role role, kin::Family family) {
    switch (role) {
    case kin::Role::Vmin:
    case kin::Role::Intercept:
    case kin::Role::LogA:
    case kin::Role::Pka: return false;  // a pKa's SD is in pH units, not a fraction of it
    case kin::Role::V0: return family == kin::Family::Inhibition;
    default: return true;
    }
}

// What data would pin a poorly determined parameter down, from where the
// data lie relative to the half-saturation constant.
std::string precision_advice(const kin::Analysis& a, kin::Role role) {
    const auto m = a.model();
    const auto& def = kin::model_def(m);
    const std::string x(def.xName);
    const auto iK = kin::param_index(m, kin::Role::HalfSat);
    const std::string generic = "More points, or replicates, would help.";
    // A progress curve's Km is a concentration, but its x is time.
    if (!iK || m == kin::ModelId::ProgressCurve) return generic;
    const double K = a.fit.p[static_cast<size_t>(*iK)];
    if (!(K > 0.0)) return generic;
    const std::string k(def.params[static_cast<size_t>(*iK)].name);
    const std::string times = " \xC3\x97 ";
    const double hi = a.xMax / K, lo = a.xMin / K;
    switch (role) {
    case kin::Role::HalfSat:
    case kin::Role::HillCoeff:
        if (hi < 2.0)
            return "The highest " + x + " is only " + kin::fmt_g(hi, 2) + times + k + ": points at higher " + x +
                   " would help.";
        if (lo > 0.5)
            return "The lowest " + x + " is already " + kin::fmt_g(lo, 2) + times + k + ": points at lower " + x +
                   " would help.";
        if (lo > 0.2 || hi < 5.0) return "More points between about 0.2 and 5" + times + k + " would help.";
        return generic;
    case kin::Role::Vmax:
        if (hi < 5.0)
            return "The highest " + x + " is " + kin::fmt_g(hi, 2) + times + k + ": points at higher " + x +
                   " (up to about 5" + times + k + ") would help.";
        return generic;
    case kin::Role::V0:
        if (lo > 0.5) return "Points at lower " + x + ", or at " + x + " = 0, would help.";
        return generic;
    default: return generic;
    }
}

}  // namespace

std::vector<VerdictLine> fit_verdict(const kin::Analysis& a) {
    std::vector<VerdictLine> bad, caution;
    const auto m = a.model();
    const auto& def = kin::model_def(m);
    const auto& f = a.fit;
    auto name = [&](size_t j) { return std::string(def.params[j].name); };

    if (f.nFree == 0)
        caution.push_back({VerdictLevel::Caution, "Fixed curve evaluated. No parameters were fitted.",
                           "Compare the predictions with the measurements and residuals."});
    if (!f.identifiable)
        bad.push_back({VerdictLevel::Bad, "These data cannot determine the free parameters independently.",
                       "Add measurements at distinct inputs or fix a known parameter."});
    if (!a.linear && f.status != kin::FitStatus::Converged)
        bad.push_back({VerdictLevel::Bad, "The fit did not converge, so these may not be the best values.",
                       f.message + " Try a higher iteration limit or other initial estimates (Fitting options)."});

    // Parameters held at a bound: the data did not determine them. They are
    // left out of the SD checks below.
    std::vector<bool> atBound(def.params.size(), false);
    for (const auto& h : a.parameters_at_bounds()) {
        const auto j = static_cast<size_t>(h.index);
        atBound[j] = true;
        const bool hillGe1 = def.params[j].role == kin::Role::HillCoeff && !h.upper && h.bound == 1.0 &&
                             (m == kin::ModelId::HillGe1 || m == kin::ModelId::ActivatorGe1);
        const auto headline = name(j) + " reached its " + (h.upper ? "upper" : "lower") +
                              " limit of " + number_text(h.bound) + ".";
        std::string advice = "The usual 95% interval is unreliable at a limit. ";
        if (hillGe1) {
            advice += std::string("Try the ") + (m == kin::ModelId::HillGe1 ? "Hill" : "activator") +
                      " equation with h > 0.";
        } else if (const auto special = kin::special_case_at_bound(m, h.index, h.upper)) {
            advice += std::string("Check the bound and compare with ") + equation_name(*special) +
                      " before interpreting the mechanism.";
        } else {
            bad.push_back({VerdictLevel::Bad, headline, advice + "Check the bound in Fitting options > Show bounds."});
            continue;
        }
        caution.push_back({VerdictLevel::Caution, headline, advice});
    }

    // Standard deviations that could not be estimated, and those too large.
    std::vector<std::string> noSd, judged, loose, loosePct;
    double worst = 0.0;
    kin::Role worstRole = kin::Role::HalfSat;
    for (size_t j = 0; j < def.params.size() && j < f.p.size(); ++j) {
        if (f.fixed[j] || atBound[j]) continue;
        if (!std::isfinite(f.sd[j])) {
            noSd.push_back(name(j));
            continue;
        }
        if (!judged_by_relative_sd(def.params[j].role, def.family)) continue;
        judged.push_back(name(j));
        // A value of zero has no relative SD: it counts as undetermined.
        const double pct = f.p[j] != 0.0 ? std::fabs(f.sd[j] * 100.0 / f.p[j]) : INFINITY;
        if (pct > 10.0) {
            loose.push_back(name(j));
            loosePct.push_back(std::isfinite(pct) ? format_percent(pct) : std::string(">1000%"));
            if (pct > worst) {
                worst = pct;
                worstRole = def.params[j].role;
            }
        }
    }
    if (!noSd.empty())
        bad.push_back({VerdictLevel::Bad, "The SD of " + join_names(noSd) + " could not be estimated.",
                       "There are too few points, or the data cannot tell the parameters apart."});
    // Check the existing observations before suggesting a new experiment.
    // A systematic pattern is evidence about the equation as a whole.
    const auto& rt = a.residualTests;
    if ((rt.runsTestable && !rt.runsRandom) || !rt.signsRandom) {
        caution.push_back({VerdictLevel::Caution, "The residuals show a pattern, so another equation may fit better.",
                           "See the residuals under the graph, and the randomness tests below it."});
    } else if ((a.linear || f.status == kin::FitStatus::Converged) &&
               std::count(a.largeResidual.begin(), a.largeResidual.end(), true) == 1) {
        const auto point = static_cast<int>(std::find(a.largeResidual.begin(), a.largeResidual.end(), true) -
                                            a.largeResidual.begin());
        caution.push_back({VerdictLevel::Caution,
                           "Check point " + std::to_string(point + 1) + " against the original record.",
                           a.weights.empty() ? "Its residual is at least 2 SDs from zero. The fit still includes this point."
                                             : "Its weighted residual is " + kin::fmt_g(a.weighted_residual(static_cast<size_t>(point))) +
                                                   ", at least 2 SDs (" + kin::fmt_g(2 * f.stdDev) +
                                                   ") from zero. The fit still includes this point.",
                           point});
    }
    if (!loose.empty()) {
        const bool many = loose.size() > 1;
        const bool none = worst > 100.0;
        VerdictLine v{none ? VerdictLevel::Bad : VerdictLevel::Caution,
                      join_names(loose) + (many ? " are" : " is") +
                          (none ? " not determined by these data" : " poorly determined") + " (relative SD " +
                          join_names(loosePct) + ").",
                      precision_advice(a, worstRole)};
        (none ? bad : caution).push_back(v);
    } else if (const auto iK = kin::param_index(m, kin::Role::HalfSat);
               iK && !atBound[static_cast<size_t>(*iK)] && !f.fixed[static_cast<size_t>(*iK)] &&
               m != kin::ModelId::ProgressCurve && m != kin::ModelId::TightBinding) {
        // Precise, but only because the curve is extrapolated beyond the data.
        // (Not for a K the user fixed, nor tight binding, whose range is set by [E]t.)
        const auto jK = static_cast<size_t>(*iK);
        const double K = f.p[jK];
        const std::string x(def.xName), k = name(jK), times = " \xC3\x97 ";
        const auto iV = kin::param_index(m, kin::Role::Vmax);
        const std::string both = (iV && !f.fixed[static_cast<size_t>(*iV)]) ? k + " and Vmax are" : k + " is";
        const std::string advice = "Points from about 0.2 to 5" + times + k + " would help.";
        if (K > 0.0 && a.xMax < K)
            caution.push_back({VerdictLevel::Caution,
                               "Every " + x + " is below " + k + " (the highest is " + kin::fmt_g(a.xMax / K, 2) + times +
                                   k + "), so " + both + " extrapolated.",
                               advice});
        else if (K > 0.0 && a.xMin > K)
            caution.push_back({VerdictLevel::Caution,
                               "Every " + x + " is above " + k + " (the lowest is " + kin::fmt_g(a.xMin / K, 2) + times +
                                   k + "), so " + k + " is extrapolated.",
                               advice});
    }

    // Too few points, and lack of fit to replicates.
    if (kin::too_few_points(m, a.request.params, a.data.size()) && noSd.empty())
        caution.push_back({VerdictLevel::Caution,
                           "Only " + std::to_string(a.data.size()) + " points for " + std::to_string(f.nFree) +
                               " parameters, so the SDs are not reliable.",
                           "A reliable fit needs at least " + std::to_string(f.nFree + 2) + " points."});
    if (a.linear && a.linear->replicates && a.linear->dfDeviation > 0 && a.linear->ssPureError > 0.0 &&
        a.linear->pLackOfFit < 0.05)
        caution.push_back({VerdictLevel::Caution,
                           "The line misses the replicated points by more than their scatter (lack of fit).", ""});

    std::vector<VerdictLine> out = std::move(bad);
    out.insert(out.end(), caution.begin(), caution.end());
    if (out.empty()) {
        if (judged.empty())
            out.push_back({VerdictLevel::Good, "Fitted. The relative SD says little about the parameters fitted here, "
                                               "which may well be near zero.",
                           ""});
        else
            out.push_back({VerdictLevel::Good,
                           "Good fit: " + join_names(judged) + (judged.size() > 1 ? " are" : " is") +
                               " determined to within 10%.",
                           ""});
    }
    return out;
}

VerdictLevel worst_level(const std::vector<VerdictLine>& lines) {
    VerdictLevel w = VerdictLevel::Good;
    for (const auto& l : lines) w = std::max(w, l.level);
    return w;
}

namespace {

ImVec4 verdict_colour(VerdictLevel level) {
    switch (level) {
    case VerdictLevel::Good: return palette().good;
    case VerdictLevel::Caution: return palette().warning;
    case VerdictLevel::Bad: return palette().bad;
    }
    return palette().text;
}

// A verdict line: a coloured dot, the headline in its colour and any advice
// in plain text after it.
void draw_verdict(const VerdictLine& v) {
    const float fs = ImGui::GetFontSize();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec4 col = verdict_colour(v.level);
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + fs * 0.35f, p.y + fs * 0.55f), fs * 0.3f,
                                                ImGui::GetColorU32(col));
    ImGui::Indent(fs);
    ImGui::PushStyleColor(ImGuiCol_Text, col);
    ImGui::TextWrapped("%s", v.headline.c_str());
    ImGui::PopStyleColor();
    if (!v.advice.empty()) ImGui::TextWrapped("%s", v.advice.c_str());
    ImGui::Unindent(fs);
}

}  // namespace

void App::draw_right_panel(bool singlePanel) {
    // Results fitted with an equation or settings that have changed since
    // are greyed out, with a note saying why. (A change to the data clears
    // the results instead.)
    const bool stale = results_stale();
    if (stale) {
        warning_text("The equation or fit settings have changed since this fit. Press Fit (F5) to update the "
                     "results.",
                     "");
        ImGui::Spacing();
    }
    if (!ImGui::BeginTabBar("##tabs", ImGuiTabBarFlags_DrawSelectedOverline)) return;
    // Consume only requests made before this bar. Fit, for example, can
    // request Results while the Data tab is being drawn.
    auto requested = std::exchange(requestedTab_, std::nullopt);
    if (!requested && ImGui::IsWindowAppearing() && any_results()) requested = Tab::Results;
    if (singlePanel && (focusModel_ || focusTable_ || gotoSection_ || nextCell_)) requested = Tab::Data;
    if (!singlePanel && requested == Tab::Data)
        requested = showGettingStarted_ ? Tab::GettingStarted : Tab::Runs;
    auto tab = [&](const char* label, Tab t, void (App::*fn)(), bool* open = nullptr) {
        const ImGuiTabItemFlags f = requested == t ? ImGuiTabItemFlags_SetSelected : 0;
        // Only the tab in front has its close button. On another, ImGui
        // would hide the button but leave a gap for it after the label.
        if (ImGui::GetCurrentTabBar()->SelectedTabId != ImGui::GetID(label)) open = nullptr;
        if (ImGui::BeginTabItem(label, open, f)) {
            const bool dim = stale && t == Tab::Results;
            if (dim) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, kStaleAlpha);
            const bool page = tab_page();
            if (ImGui::BeginChild("##tabcontent", ImVec2(0, 0),
                                  page ? ImGuiChildFlags_AlwaysUseWindowPadding : ImGuiChildFlags_None))
                (this->*fn)();
            ImGui::EndChild();
            if (dim) ImGui::PopStyleVar();
            ImGui::EndTabItem();
        }
    };
    if (singlePanel) tab("Data", Tab::Data, &App::draw_left_panel);
    if (showGettingStarted_) {
        tab(singlePanel ? "Start" : "Getting started", Tab::GettingStarted, &App::draw_getting_started,
            &showGettingStarted_);
        if (!showGettingStarted_) save_settings();  // closed: it stays closed
    }
    tab("Runs", Tab::Runs, &App::draw_runs_tab);
    if (any_results()) {
        tab("Results", Tab::Results, &App::draw_results_tab);
        tab("Report", Tab::Report, &App::draw_report_tab);
    }
    ImGui::EndTabBar();
}

void App::draw_getting_started() {
    const auto& def = kin::model_def(model_);
    const std::string xName(def.xName), yName(def.yName);
    const size_t n = kin::clean_data(table_points()).size();
    const float fs = ImGui::GetFontSize();
    const float wrapWidth = fs * 30.0f;

    ImGui::Indent(fs * 0.5f);
    ImGui::Dummy(ImVec2(0.0f, fs * 0.6f));

    // A numbered step: the number in a circle (filled once done), a title,
    // and a line under it when there is something to add.
    auto step = [&](int number, const char* title, const std::string& body, bool done) {
        const float r = fs * 0.65f;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 c(p.x + r, p.y + r);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImU32 accent = ImGui::GetColorU32(palette().accent);
        char num[4];
        std::snprintf(num, sizeof num, "%d", number);
        push_text(TextStyle::Small);
        const ImVec2 ts = ImGui::CalcTextSize(num);
        if (done) {
            dl->AddCircleFilled(c, r, accent);
            dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), ImGui::GetColorU32(ImGuiCol_WindowBg), num);
        } else {
            dl->AddCircle(c, r, accent, 0, 1.5f);
            dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), accent, num);
        }
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(r * 2.0f + fs * 0.5f, r * 2.0f));
        ImGui::SameLine();
        ImGui::BeginGroup();
        // A title alone sits level with its circle.
        if (body.empty()) ImGui::SetCursorPosY(ImGui::GetCursorPosY() + r - ImGui::GetTextLineHeight() * 0.5f);
        push_text(TextStyle::Strong);
        ImGui::TextUnformatted(title);
        ImGui::PopFont();
        if (!body.empty()) {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::min(wrapWidth, ImGui::GetContentRegionAvail().x - fs));
            ImGui::PushStyleColor(ImGuiCol_Text, palette().textDim);
            ImGui::TextUnformatted(body.c_str());
            ImGui::PopStyleColor();
            ImGui::PopTextWrapPos();
        }
        ImGui::EndGroup();
        ImGui::Dummy(ImVec2(0.0f, fs * 0.4f));
    };

    step(1, "Enter your data",
         n == 0 ? "Type or paste " + xName + " and " + yName + " values into the Data panel."
                : std::to_string(n) + " point" + (n == 1 ? "" : "s") + ".",
         n > 0);
    step(2, "Choose the equation", "Currently " + std::string(equation_name(model_)) + ".", analysis_.has_value());
    step(3, "Press Fit (F5)", "", analysis_.has_value());

    // Ways to get data in, until there is some. They go onto the next line
    // when the panel is narrow.
    if (n == 0) {
        ImGui::Dummy(ImVec2(0.0f, fs * 0.2f));
        if (primary_button("Paste from clipboard")) paste_table_from_clipboard();
        ImGui::SetItemTooltip("Paste two columns into one run or a spreadsheet with several runs");
        same_line_if_fits(button_width("Import data..."));
        if (push_button("Import data...")) show_open_dialog(FilePurpose::ImportData, default_dir());
        item_tooltip(kImportDataTip);
        same_line_if_fits(button_width("Try an example"));
        if (push_button("Try an example")) open_example_named("michaelis-menten");
        ImGui::SetItemTooltip("Ten Michaelis-Menten points. More under File > Open example.");
    }

    // Several runs, and the help, as two quiet lines of links.
    ImGui::Dummy(ImVec2(0.0f, fs * 1.2f));
    ImGui::TextDisabled("Several runs?");
    same_line_if_fits(ImGui::CalcTextSize("Import a table of runs").x);
    if (text_link("Import a table of runs")) show_open_dialog(FilePurpose::ImportData, default_dir());
    item_tooltip("A table saved as CSV or text: the concentrations in the first column and a run in each further "
                 "column (File > Import data, which also reads two columns into one run). Help > Runs and files "
                 "has the formats. Runs can also be added by hand on the Runs tab.");
    const char* example = "try an example";
    same_line_if_fits(ImGui::CalcTextSize("or try an example").x);
    ImGui::TextDisabled("or");
    ImGui::SameLine();
    if (text_link(example)) open_example_named("hill-runs");
    ImGui::SetItemTooltip("Four runs of an allosteric enzyme, fitted with the Hill equation");
    if (text_link("Help: Getting started (F1)")) open_help(HelpId::GettingStarted);
    ImGui::Unindent(fs * 0.5f);
}

void App::draw_results_tab() {
    const float fs = ImGui::GetFontSize();
    if (!analysis_) {
        focusCalcX_ = focusCalcY_ = false;  // no Calculate box to put the cursor in
        // Another run has results, but not this one: why its fit failed, or
        // how to fit it.
        const auto& failure = runs_[static_cast<size_t>(current_)].error;
        ImGui::Spacing();
        if (!failure.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, palette().bad);
            ImGui::TextWrapped("%s could not be fitted: %s", run_label(current_).c_str(), failure.c_str());
            ImGui::PopStyleColor();
        } else {
            ImGui::TextWrapped("%s has no results yet. Press Fit (F5) to fit it, or Fit all runs on the Runs tab.",
                               run_label(current_).c_str());
        }
        return;
    }
    const auto& a = *analysis_;
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float controlsH = ImGui::GetFrameHeightWithSpacing();
    // On a wide panel the numbers sit beside the graph, otherwise above it.
    // Either way the graph takes the height left over by the folded sections
    // below it (measured on the last frame), but never less than its width
    // calls for (the tab scrolls instead).
    if (avail.x >= fs * 64.0f) {
        const float summaryW = std::clamp(avail.x * 0.3f, fs * 25.0f, fs * 30.0f);
        const float plotW = avail.x - summaryW - fs;
        const float plotH = std::max(avail.y - resultsFooterHeight_ - controlsH, plot_min_height(plotW));
        if (ImGui::BeginChild("##summary", ImVec2(summaryW, plotH + controlsH))) draw_results_summary(a);
        ImGui::EndChild();
        ImGui::SameLine(0.0f, fs);
        ImGui::BeginGroup();
        if (std::exchange(scrollToPlot_, false)) ImGui::SetScrollHereY(0.0f);
        draw_plot_controls();
        draw_plot(ImVec2(ImGui::GetContentRegionAvail().x, plotH));
        ImGui::EndGroup();
    } else {
        draw_results_summary(a);
        ImGui::Dummy(ImVec2(0.0f, fs * 0.6f));  // the summary's gap between groups
        if (std::exchange(scrollToPlot_, false)) ImGui::SetScrollHereY(0.0f);
        draw_plot_controls();
        const float w = ImGui::GetContentRegionAvail().x;
        draw_plot(ImVec2(w, std::max(ImGui::GetContentRegionAvail().y - resultsFooterHeight_, plot_min_height(w))));
    }
    const float top = ImGui::GetCursorPosY();
    ImGui::Spacing();
    if (const auto choice = draw_comparison_section(a)) {
        use_compared(*choice);  // replaces both the comparison and the displayed analysis
        return;
    }
    draw_residuals_section(a);
    draw_history_section(a);
    resultsFooterHeight_ = ImGui::GetCursorPosY() - top;
}

std::vector<VerdictLine> App::current_verdict() const {
    if (!analysis_) return {};
    auto lines = fit_verdict(*analysis_);
    for (auto& v : lines) {
        if (v.point < 0) continue;
        const auto source = point_source(v.point);
        if (results_stale() || !source) {
            v.point = -1;
            continue;
        }
        const auto [run, row] = *source;
        if (joint_ || row != v.point)
            v.advice = run_label(run) + ", row " + std::to_string(row + 1) + ". " + v.advice;
    }
    return lines;
}

void App::show_point(int point, bool graph) {
    const auto source = point_source(point);
    if (!source || results_stale()) return;
    if (graph) {
        if (plotType_ != kin::PlotType::Normal) set_plot_type(kin::PlotType::Normal);
        refitPlot_ = scrollToPlot_ = true;
        select_tab(Tab::Results);
    } else {
        select_run(source->first);
        dataOpen_ = true;
        gotoSection_ = Section::Data;
        nextCell_ = {source->second, 1};
    }
    markedPoint_ = point;
}

void App::draw_results_summary(const kin::Analysis& a) {
    // The verdict first, then the numbers, with the Calculate box beside them
    // when there is room, then how the fit went, all from the same left edge.
    // The groups are set apart by the same gap throughout.
    const float fs = ImGui::GetFontSize();
    const float vgap = fs * 0.6f;
    for (const auto& v : current_verdict()) {
        draw_verdict(v);
        if (v.point < 0) continue;
        ImGui::Indent(fs);
        if (text_link("Show data row")) show_point(v.point, false);
        same_line_if_fits(ImGui::CalcTextSize("Mark on graph").x);
        if (text_link("Mark on graph")) show_point(v.point, true);
        ImGui::Unindent(fs);
    }
    ImGui::Dummy(ImVec2(0.0f, vgap * 0.5f));
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::BeginGroup();
    draw_parameter_values(a);
    ImGui::EndGroup();
    // The Calculate box, for a curve of one variable.
    if (!kin::uses_level(a.model())) {
        const float gap = fs * 2.0f, table = ImGui::GetItemRectSize().x;
        float boxW = std::min(prediction_box_width(a), width);
        if (table + gap + boxW <= width) {
            ImGui::SameLine(0.0f, gap);
        } else {
            ImGui::Dummy(ImVec2(0.0f, vgap));
            // Under the table, and as wide when they are nearly so.
            if (table > boxW && table < boxW * 1.3f) boxW = table;
        }
        draw_prediction_box(a, boxW);
    } else {
        focusCalcX_ = focusCalcY_ = false;  // Alt+X and Alt+Y have no box to go to
    }
    ImGui::Dummy(ImVec2(0.0f, vgap * 0.5f));
    draw_result_notes(a);
}

void App::draw_result_notes(const kin::Analysis& a) {
    // The notes run on as one paragraph, except the warnings, and the tests of
    // a straight line, which are results to look up: a line each.
    std::string paragraph;
    auto note = [&](const std::string& text, bool warn) {
        if (warn) {
            ImGui::PushStyleColor(ImGuiCol_Text, palette().warning);
            ImGui::TextWrapped("%s", text.c_str());
            ImGui::PopStyleColor();
        } else if (a.linear) {
            ImGui::TextWrapped("%s", text.c_str());
        } else {
            paragraph += (paragraph.empty() ? "" : "  ") + text;
        }
    };
    // The runs fitted together: how many, at how many levels.
    if (!a.z.empty()) {
        // a.z is in order of level (core/analysis.cpp), so unique() leaves each level once.
        std::vector<double> levels(a.z);
        levels.erase(std::unique(levels.begin(), levels.end()), levels.end());
        const std::string z(kin::model_def(a.model()).zName);
        note(std::string(joint_ ? "All the runs" : "The runs") + " fitted together: " + std::to_string(levels.size()) +
                 " value" + (levels.size() == 1 ? "" : "s") + " of " + z + ", each run at its own.",
             false);
    }
    for (const auto& line : plain_interpretation(a)) note(line.text, line.warn);
    // The notes the verdict above does not already cover (e.g. how a fixed
    // v0 was set); the report lists them all.
    for (const auto& n : a.notes) {
        if (n == a.fit.message || n.rfind("Only ", 0) == 0 || n.rfind("Some standard deviations", 0) == 0) continue;
        // The reports' plain "1/Y^2" as "1/Y²" on screen.
        std::string text = n;
        for (size_t at; (at = text.find("^2")) != std::string::npos;) text.replace(at, 2, "\xC2\xB2");
        note(text, false);
    }
    if (!paragraph.empty()) ImGui::TextWrapped("%s", paragraph.c_str());
    {
        const std::string sd = kin::fmt_g(a.fit.stdDev, 3);
        const char* method = a.fit.method == kin::Method::GaussNewton ? "Gauss-Newton" : "Marquardt-Levenberg";
        const int it = a.fit.iterations;
        const std::string label = plain_model_label(a.model(), a.request.params);
        const std::string unit = kin::model_def(a.model()).family == kin::Family::Arrhenius || yUnit_.empty()
                                     ? std::string()
                                     : " " + yUnit_;
        char buf[384];
        const char* weighted = a.weights.empty() ? "" : " (weighted)";
        if (a.linear)
            std::snprintf(buf, sizeof buf, "%s, %d points. Residual SD %s%s.", label.c_str(), a.fit.n, sd.c_str(),
                          unit.c_str());
        else
            std::snprintf(buf, sizeof buf, "%s. %s %d iteration%s (%s), %d points. Residual SD%s %s%s.", label.c_str(),
                          a.fit.status == kin::FitStatus::Converged ? "Converged after" : "Stopped after", it,
                          it == 1 ? "" : "s", method, a.fit.n, weighted, sd.c_str(), unit.c_str());
        // Goodness of fit, and AICc for comparing equations on the same data.
        std::string text = buf;
        if (std::isfinite(a.r2)) text += " R\xC2\xB2 " + kin::fmt_g(a.r2, 4);
        if (std::isfinite(a.aicc)) text += std::string(std::isfinite(a.r2) ? "," : "") + " AICc " + kin::fmt_g(a.aicc, 4);
        if (std::isfinite(a.r2) || std::isfinite(a.aicc)) text += ".";
        std::snprintf(buf, sizeof buf, "%s", text.c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, palette().textDim);
        ImGui::TextWrapped("%s", buf);
        ImGui::PopStyleColor();
        const int df = a.linear ? a.linear->df : a.fit.dof;
        const std::string meaning = a.weights.empty() ? "The residual SD is the typical distance from the fitted curve"
                                                      : "The SD is based on residuals multiplied by the square root of each weight";
        item_tooltip(meaning + " (" +
                     kin::fmt_g(a.fit.stdDev) + "). " + std::to_string(a.fit.nFree) + " free parameter" +
                     (a.fit.nFree == 1 ? "" : "s") + ", " + std::to_string(df) + " degrees of freedom.");
    }
}

void App::draw_parameter_values(const kin::Analysis& a) {
    // The constants are the answer, so their names and values are in the strong
    // type; the SD, the relative SD (how well the data determine it) and the
    // 95% interval follow in the normal one. Lines between the rows hold it
    // together as a table. Quantities derived from
    // the constants (kcat, activation parameters) follow them.
    const auto& def = kin::model_def(a.model());
    // The equation's parameters, then rows of their own (Arrhenius's Ea in
    // kJ/mol, its unit in its name), then from `own` on the derived quantities.
    auto rows = a.parameter_rows();
    const size_t own = rows.size();
    for (auto& r : a.derived_quantities()) rows.push_back(std::move(r));
    const float fs = ImGui::GetFontSize();

    // Each row's text, to size the columns before drawing them.
    struct Cells {
        std::string value, sd, unit, pct, ci, tag, full;
        double pctValue = NAN;
        bool judged = true;  // a relative SD over 10% is a warning, as in the verdict
    };
    std::vector<Cells> cells(rows.size());
    bool anyUnit = false, anyTag = false;
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i];
        auto& c = cells[i];
        const auto t = format_value_sd(r.value, r.fixed ? NAN : r.sd);
        c.value = t.value;
        if (!r.fixed) c.sd = t.sd.empty() ? "\xC2\xB1 n/a" : "\xC2\xB1 " + t.sd;
        if (i < def.params.size()) c.unit = unit_of(def.params[i].role, a.model());
        else if (i >= own) c.unit = kin::fill_x_unit(r.unit, xUnit_, def.xName);
        c.pctValue = r.value != 0.0 ? std::fabs(r.sd * 100.0 / r.value) : NAN;
        if (i < def.params.size()) c.judged = judged_by_relative_sd(def.params[i].role, def.family);
        if (!r.fixed && std::isfinite(c.pctValue)) c.pct = format_percent(c.pctValue);
        const bool hasCi = std::isfinite(r.lo) && std::isfinite(r.hi);
        if (hasCi) c.ci = format_value_sd(r.lo, r.sd).value + " to " + format_value_sd(r.hi, r.sd).value;
        if (r.atBound) c.ci = r.derived ? "input at limit" : "at limit";
        c.tag = r.fixed ? "fixed" : r.derived ? "derived" : "";
        c.full = r.name + " = " + (std::isfinite(r.value) ? number_text(r.value) : kin::fmt_g(r.value)) +
                 (r.fixed ? std::string(" (fixed)") : " \xC2\xB1 " + (std::isfinite(r.sd) ? number_text(r.sd) : "n/a")) +
                 (c.unit.empty() ? "" : " " + c.unit) +
                 (hasCi ? "\n95% interval: " + number_text(r.lo) + " to " + number_text(r.hi) : "") +
                 (r.atBound ? "\nThe usual 95% interval is unreliable at a limit." : "") +
                 (r.derived && !r.about.empty() ? "\nDerived: " + r.about : "");
        anyUnit = anyUnit || !c.unit.empty();
        anyTag = anyTag || !c.tag.empty();
    }

    // The columns' widths.
    const float pad = fs * 0.45f;
    // The widest of a column's heading and its rows' text(i), with the cell padding.
    auto widest = [&](auto text, const char* heading, bool strong = false) {
        float w = ImGui::CalcTextSize(heading).x;
        push_text(strong ? TextStyle::Strong : TextStyle::Body);
        for (size_t i = 0; i < rows.size(); ++i) w = std::max(w, ImGui::CalcTextSize(text(i).c_str()).x);
        ImGui::PopFont();
        return w + 2.0f * pad;
    };
    const float wName = widest([&](size_t i) { return rows[i].name; }, "", true);
    const float wValue = widest([&](size_t i) { return cells[i].value; }, "Value", true);
    const float wSd = widest([&](size_t i) { return cells[i].sd; }, "\xC2\xB1 SD");
    const float wUnit = widest([&](size_t i) { return cells[i].unit; }, "");
    const float wPct = widest([&](size_t i) { return cells[i].pct; }, "Relative SD");
    const float wCi = widest([&](size_t i) { return cells[i].ci; }, "95% interval");
    const float wTag = widest([&](size_t i) { return cells[i].tag; }, "");
    // Under the table, as wide as it: the full precision, which is also
    // available by keyboard and touch, and Copy results.
    auto details = [&](float width) {
        const float x = ImGui::GetCursorPosX();
        ImGui::AlignTextToFramePadding();
        const bool open = fold_node("Full precision");
        ImGui::SameLine();
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), x + width - button_width("Copy results")));
        ImGui::BeginDisabled(results_stale() || a.fit.status != kin::FitStatus::Converged);
        if (push_button("Copy results")) copy_results();
        ImGui::SetItemTooltip("Copy full-precision estimates, 95%% intervals, bounds, weighting and fitted points "
                              "to a spreadsheet.");
        ImGui::EndDisabled();
        if (!open) return;
        ImGui::PushTextWrapPos(x + width);
        for (const auto& c : cells) ImGui::TextWrapped("%s", c.full.c_str());
        ImGui::PopTextWrapPos();
        ImGui::TreePop();
    };
    const float width = wName + wValue + wSd + wPct + wCi + (anyTag ? wTag : 0) + (anyUnit ? wUnit : 0);
    if (width > ImGui::GetContentRegionAvail().x) {
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto& c = cells[i];
            if (i) ImGui::Separator();
            push_text(TextStyle::Strong);
            ImGui::TextWrapped("%s  %s %s %s", rows[i].name.c_str(), c.value.c_str(), c.sd.c_str(), c.unit.c_str());
            ImGui::PopFont();
            std::string info = c.tag;
            if (!c.ci.empty()) info += (info.empty() ? "" : "    ") + std::string("95% interval  ") + c.ci;
            if (!c.pct.empty()) info += (info.empty() ? "" : "    ") + std::string("Relative SD  ") + c.pct;
            if (!info.empty()) ImGui::TextWrapped("%s", info.c_str());
        }
        details(ImGui::GetContentRegionAvail().x);
        return;
    }

    // Columns only for what there is: no gap for units nobody entered.
    const int cols = 5 + (anyUnit ? 1 : 0) + (anyTag ? 1 : 0);
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(pad, std::round(fs * 0.2f)));
    // As wide as its columns, so that notes can stand beside it.
    const bool open = ImGui::BeginTable("##results", cols,
                                        ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoPadOuterX |
                                            ImGuiTableFlags_NoHostExtendX | ImGuiTableFlags_BordersInnerH);
    if (!open) {
        ImGui::PopStyleVar();
        return;
    }
    ImGui::TableSetupColumn("Parameter");
    ImGui::TableSetupColumn("Value");
    ImGui::TableSetupColumn("\xC2\xB1 SD");
    if (anyUnit) ImGui::TableSetupColumn("Unit");
    ImGui::TableSetupColumn("Relative SD");
    ImGui::TableSetupColumn("95% interval");
    if (anyTag) ImGui::TableSetupColumn("");

    // Right-aligned in its column (of the width worked out above, not the
    // cell's, which would keep a column as wide as it once was), so that the
    // decimal points of the rows roughly line up.
    auto right_aligned = [&](const char* s, float column) {
        const float w = ImGui::CalcTextSize(s).x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, column - 2.0f * pad - w));
    };
    // The headings, dim as they have no bar.
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TableNextColumn();
    right_aligned("Value", wValue);
    ImGui::TextDisabled("Value");
    ImGui::TableNextColumn();
    ImGui::TextDisabled("\xC2\xB1 SD");
    if (anyUnit) ImGui::TableNextColumn();
    ImGui::TableNextColumn();
    right_aligned("Relative SD", wPct);
    ImGui::TextDisabled("Relative SD");
    ImGui::SetItemTooltip("The SD as a percentage of the value. Under about 10%%, the parameter is well "
                          "determined by the data.");
    ImGui::TableNextColumn();
    ImGui::TextDisabled("95%% interval");
    ImGui::SetItemTooltip("The range that holds the true value with 95%% confidence, if the equation suits the "
                          "data. Uses Student's t distribution for the degrees of freedom of the fit.");

    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i];
        const auto& c = cells[i];
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        push_text(TextStyle::Strong);
        ImGui::TextUnformatted(r.name.c_str());
        ImGui::TableNextColumn();
        right_aligned(c.value.c_str(), wValue);
        ImGui::TextUnformatted(c.value.c_str());
        ImGui::PopFont();
        ImGui::SetItemTooltip("%s", c.full.c_str());
        ImGui::TableNextColumn();
        if (!c.sd.empty()) {
            ImGui::TextUnformatted(c.sd.c_str());
            ImGui::SetItemTooltip("%s", c.full.c_str());
        }
        if (anyUnit) {
            ImGui::TableNextColumn();
            if (!c.unit.empty()) ImGui::TextDisabled("%s", c.unit.c_str());
        }
        ImGui::TableNextColumn();
        if (!c.pct.empty()) {
            right_aligned(c.pct.c_str(), wPct);
            if (c.pctValue <= 10.0 || !c.judged) ImGui::TextUnformatted(c.pct.c_str());
            else ImGui::TextColored(palette().warning, "%s", c.pct.c_str());
        }
        ImGui::TableNextColumn();
        if (!c.ci.empty()) {
            ImGui::TextUnformatted(c.ci.c_str());
            ImGui::SetItemTooltip("%s", c.full.c_str());
        }
        if (anyTag) {
            ImGui::TableNextColumn();
            if (!c.tag.empty()) ImGui::TextDisabled("%s", c.tag.c_str());
            if (r.derived) ImGui::SetItemTooltip("%s", r.about.empty() ? "kcal/mol x 4.184" : r.about.c_str());
        }
    }
    ImGui::EndTable();
    ImGui::PopStyleVar();
    details(ImGui::GetItemRectSize().x);
}

void App::draw_residuals_section(const kin::Analysis& a) {
    const auto& def = kin::model_def(a.model());
    const auto& rt = a.residualTests;
    const bool pattern = (rt.runsTestable && !rt.runsRandom) || !rt.signsRandom;
    // Leave room for the help link when the full outcome will not fit.
    const char* outcome = rt.positives + rt.negatives == 0 ? "all residuals are zero" :
                          pattern ? "the residuals show a pattern" :
                          rt.runsTestable ? "the signs look random" : "the signs are balanced";
    std::string label = std::string("Residuals and randomness tests: ") + outcome;
    if (ImGui::CalcTextSize(label.c_str()).x + 4 * ImGui::GetFontSize() > ImGui::GetContentRegionAvail().x)
        label = pattern ? "Residuals show a pattern" : "Residual tests";
    label += "###residuals";
    if (openResiduals_) ImGui::SetNextItemOpen(true);
    if (pattern) ImGui::PushStyleColor(ImGuiCol_Text, palette().warning);
    const bool open = fold_header(label.c_str());
    if (pattern) ImGui::PopStyleColor();
    // Bring the opened section into view once the graph above has shrunk to
    // make room (a frame later), so the scroll is not cut short.
    if (std::exchange(openResiduals_, false) || (ImGui::IsItemToggledOpen() && open)) residualScrollFrames_ = 2;
    else if (residualScrollFrames_ > 0 && --residualScrollFrames_ == 0) ImGui::SetScrollHereY(0.0f);
    help_link(HelpId::Residuals);
    if (!open) return;

    // The two randomness tests, in plain words (the report keeps v3.51's).
    const std::string order = a.z.empty() ? std::string(def.xName)
                                          : std::string(def.zName) + ", then " + std::string(def.xName);
    ImGui::PushTextWrapPos();
    ImGui::Text("Signs of the residuals, in order of %s:  %s", order.c_str(), rt.sequence.c_str());
    item_tooltip("One sign per distinct " + std::string(def.xName) + " (replicates are averaged). A good fit scatters "
                 "the points on both sides of the curve with no pattern.");
    const std::string another = " Another equation may fit better.";
    if (!rt.runsTestable)
        ImGui::TextDisabled("Runs test needs at least 8 non-zero residuals with both signs.");
    else if (rt.runsRandom)
        ImGui::Text("Runs test: the signs look random (%d runs, %s).", rt.runs, p_text(rt.runsP).c_str());
    else
        warning_text(("Runs test: the signs follow a pattern (" + std::to_string(rt.runs) + " runs, " +
                      p_text(rt.runsP) + ")." + another).c_str(), "");
    item_tooltip("Too few runs of the same sign mean the curve misses the data systematically.");
    if (rt.positives + rt.negatives == 0)
        ImGui::TextDisabled("The sign test needs non-zero residuals.");
    else if (rt.signsRandom)
        ImGui::Text("Sign test: + and \xE2\x88\x92 residuals are balanced (%d +, %d \xE2\x88\x92, %s).", rt.positives,
                    rt.negatives, p_text(rt.signP).c_str());
    else
        warning_text(("Sign test: more " + std::string(rt.positives > rt.negatives ? "+ than \xE2\x88\x92" : "\xE2\x88\x92 than +") +
                      " residuals than chance allows (" + std::to_string(rt.positives) + " +, " +
                      std::to_string(rt.negatives) + " \xE2\x88\x92, " + p_text(rt.signP) + ")." + another).c_str(),
                     "");

    // Points far from the curve (the residual values themselves are in the
    // graph's tooltips and in Copy results).
    std::string far;
    int nFar = 0;
    for (size_t i = 0; i < a.data.size() && i < a.largeResidual.size(); ++i)
        if (a.largeResidual[i]) {
            far += (far.empty() ? "" : ", ") + std::to_string(i + 1);
            ++nFar;
        }
    const std::string twoSd = kin::fmt_g(2.0 * a.fit.stdDev);
    const bool weighted = !a.weights.empty();
    if (weighted)
        ImGui::TextWrapped("The graph shows raw residuals. Flags use each residual multiplied by the square root of its weight.");
    const std::string threshold = std::string("2 ") + (weighted ? "weighted " : "") + "residual SDs (" + twoSd + ")";
    if (!(a.fit.stdDev > 0.0) || !std::isfinite(a.fit.stdDev))
        ImGui::TextUnformatted("No points flagged. A positive, finite residual SD is needed.");
    else if (nFar == 0)
        ImGui::Text("No point reaches %s from zero.", threshold.c_str());
    else
        warning_text(((nFar == 1 ? "Point " : "Points ") + far + (nFar == 1 ? " is" : " are") + " at least " +
                      threshold + " from zero. Check " + (nFar == 1 ? "it" : "them") + " for mistakes.").c_str(),
                     "Shown in amber in the strip of residuals under the graph.");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
}

const kin::EquationComparison& App::comparison() {
    if (!comparison_) comparison_ = kin::compare_equations(analysis_->request);
    return *comparison_;
}

void App::use_compared(size_t index) {
    // Only the displayed fit can supply a rival. Changing runs, refitting
    // or editing the request discards the whole comparison.
    if (!analysis_ || stale_ || !comparison_ || index >= comparison_->rows.size()) return;
    auto& row = comparison_->rows[index];
    if (!row.analysis || row.model == model_) return;
    kin::AnalysisOutcome outcome;
    outcome.analysis = std::move(row.analysis);
    const auto& request = outcome.analysis->request;
    set_model(request.model);  // invalidates comparison_, including row
    guess_ = request.guess;
    // Rivals start with the defaults from set_model. The fitted request has
    // already resolved inherited values such as [E]t to numeric constants.
    apply_analysis(std::move(outcome), analysisRun_, joint_);
    if (analysis_->fit.status == kin::FitStatus::Converged)
        info(std::string("Now using ") + equation_name(model_) + ".");
    else error("This fit did not converge. Check the fitting options and fit again.");
}

std::optional<size_t> App::draw_comparison_section(const kin::Analysis& a) {
    if (stale_ || a.linear || kin::rival_equations(a.model()).size() < 2) return std::nullopt;
    const auto& cmp = comparison();
    using Ranking = kin::EquationComparison::Ranking;
    const auto ranking = cmp.ranking();
    const auto& best = cmp.rows.front();
    const bool other = ranking == Ranking::Clear && best.model != a.model();
    ImGui::SetNextItemOpen(true, ImGuiCond_Once);
    const bool open = fold_header("Compare equations###compare");
    help_link(HelpId::Equation);
    if (!open) return std::nullopt;

    if (other) ImGui::PushStyleColor(ImGuiCol_Text, palette().warning);
    if (ranking == Ranking::Insufficient) ImGui::TextWrapped("AICc comparison unavailable");
    else if (ranking == Ranking::Unclear) ImGui::TextWrapped("No clear preference");
    else ImGui::TextWrapped("%s fits best", equation_name(best.model));
    if (other) ImGui::PopStyleColor();
    if (ranking == Ranking::Unclear)
        warning_text(("These data cannot tell " + std::string(equation_name(best.model)) + " from " +
                      equation_name(cmp.rows[1].model) + " (AICc within 2).")
                         .c_str(),
                     "More points, a wider range of concentrations, or replicates, would help.");

    // What each equation's row says in either layout below.
    std::optional<size_t> choice;
    auto name = [&](const kin::EquationComparison::Row& r) {
        push_text(TextStyle::Strong);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(equation_name(r.model));
        ImGui::PopFont();
        ImGui::SetItemTooltip("%s", std::string(kin::model_def(r.model).equation).c_str());
    };
    // The button to choose it, or a note on the one already chosen.
    const float useW = button_width("Use");
    auto use = [&](size_t i) {
        const auto& r = cmp.rows[i];
        if (r.model == a.model()) {
            const float w = ImGui::CalcTextSize("Shown").x;
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::floor((useW - w) * 0.5f));
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("Shown");
        } else if (r.analysis) {
            if (push_button("Use")) choice = i;
            ImGui::SetItemTooltip("Choose %s, with this fit, in place of %s", equation_name(r.model),
                                  equation_name(a.model()));
        }
    };
    auto problem = [&](const kin::EquationComparison::Row& r) {
        if (!r.analysis) ImGui::TextWrapped("Could not be fitted. %s", r.error.c_str());
        else if (!r.converged()) ImGui::TextColored(palette().bad, "Did not converge");
        else if (!r.analysis->fit.identifiable) ImGui::TextWrapped("The data cannot identify all constants.");
        else if (r.analysis->fit.sse == 0.0) ImGui::TextWrapped("Exact fit. AICc comparison unavailable.");
        else if (!r.rankable()) ImGui::TextWrapped("Too few points for AICc");
    };
    auto f_outcome = [](const kin::EquationComparison::FTest& t) {
        return std::string(equation_name(t.against)) + (t.p < 0.05 ? " fits better" : " fits no better");
    };
    auto f_text = [](const kin::EquationComparison::FTest& t) {
        return "F = " + kin::fmt_g(t.f, 4) + " (" + std::to_string(t.dfn) + " and " + std::to_string(t.dfd) + " df), " +
               p_text(t.p) + (t.edge ? " *" : "");
    };

    const float fs = ImGui::GetFontSize();
    const float width = ImGui::GetContentRegionAvail().x;
    bool edge = false;  // a test at the edge of the general equation's range
    ImGui::Spacing();
    if (width >= fs * 40.0f) {
        // A row each. The last two of the numbers only when there is room.
        const bool roomy = width >= fs * 46.0f;
        if (ImGui::BeginTable("##compare", roomy ? 7 : 5,
                              ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoPadOuterX |
                                  ImGuiTableFlags_BordersInnerH)) {
            ImGui::TableSetupColumn("Equation");
            ImGui::TableSetupColumn("\xCE\x94" "AICc");
            ImGui::TableSetupColumn("Weight");
            if (roomy) {
                ImGui::TableSetupColumn("Residual SD");
                ImGui::TableSetupColumn("Constants");
            }
            ImGui::TableSetupColumn("F test", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("##use", ImGuiTableColumnFlags_WidthFixed, useW);
            table_headings(true);
            auto cell = [](const std::string& text) {
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(text.c_str());
            };
            for (size_t i = 0; i < cmp.rows.size(); ++i) {
                const auto& r = cmp.rows[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                name(r);
                cell(std::isfinite(r.deltaAicc) ? kin::fmt_g(r.deltaAicc, 3) : "");
                cell(std::isfinite(r.akaikeWeight) ? kin::fmt_g(r.akaikeWeight, 3) : "");
                if (std::isfinite(r.akaikeWeight)) ImGui::SetItemTooltip("Akaike weight");
                if (roomy) {
                    cell(r.analysis ? kin::fmt_g(r.analysis->fit.stdDev, 3) : "");
                    cell(r.analysis ? std::to_string(r.analysis->fit.nFree) : "");
                }
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, std::round(fs * 0.1f)));
                problem(r);
                for (const auto& t : r.tests) {
                    // On one line if it fits, else the numbers under the outcome.
                    const std::string outcome = f_outcome(t), numbers = f_text(t);
                    const std::string line = outcome + ": " + numbers;
                    if (ImGui::CalcTextSize(line.c_str()).x <= ImGui::GetContentRegionAvail().x) {
                        ImGui::TextUnformatted(line.c_str());
                    } else {
                        ImGui::TextWrapped("%s", outcome.c_str());
                        ImGui::TextWrapped("%s", numbers.c_str());
                    }
                    edge |= t.edge;
                }
                ImGui::PopStyleVar();
                ImGui::TableNextColumn();
                use(i);
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    } else {
        for (size_t i = 0; i < cmp.rows.size(); ++i) {
            const auto& r = cmp.rows[i];
            ImGui::PushID(static_cast<int>(i));
            if (i) ImGui::Separator();
            name(r);
            same_line_right(useW);
            use(i);
            ImGui::PopID();
            problem(r);
            if (!r.analysis) continue;
            std::string stats = std::to_string(r.analysis->fit.nFree) + " constants, residual SD " +
                                kin::fmt_g(r.analysis->fit.stdDev, 3);
            if (std::isfinite(r.deltaAicc)) stats += ", \xCE\x94" "AICc " + kin::fmt_g(r.deltaAicc, 3);
            if (std::isfinite(r.akaikeWeight)) stats += ", Akaike weight " + kin::fmt_g(r.akaikeWeight, 3);
            ImGui::TextWrapped("%s", stats.c_str());
            for (const auto& t : r.tests) {
                ImGui::TextWrapped("%s: %s", f_outcome(t).c_str(), f_text(t).c_str());
                edge |= t.edge;
            }
        }
    }

    // How to read it.
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, palette().textDim);
    if (edge) ImGui::TextWrapped("* The P value is conservative at a limit.");
    if (ranking == Ranking::Insufficient)
        ImGui::TextWrapped("Ranking needs two converged fits with a finite AICc. Each needs at least three "
                           "more points than free constants.");
    else
        ImGui::TextWrapped("Only converged fits with an AICc are ranked. Lower is better. A difference under 2 "
                           "gives no clear preference. The F test compares a general equation with a special case.");
    ImGui::PopStyleColor();
    ImGui::Spacing();
    return choice;
}

void App::draw_history_section(const kin::Analysis& a) {
    if (a.linear || !fold_header("Initial estimates and iteration history")) return;
    const auto& def = kin::model_def(a.model());
    const int np = static_cast<int>(def.params.size());
    ImGui::Text("Initial estimates (%s):", a.request.guess == kin::GuessMode::Automatic ? "automatic" : "manual");
    for (int j = 0; j < np; ++j) {
        ImGui::SameLine();
        ImGui::Text("%s = %s", std::string(def.params[static_cast<size_t>(j)].name).c_str(),
                    kin::fmt_g(a.fit.initial[static_cast<size_t>(j)]).c_str());
    }
    const bool gn = a.fit.method == kin::Method::GaussNewton;
    // Iteration, SSE, Marquardt's lambda or Gauss-Newton's step fraction, whether
    // the step was accepted, then each parameter.
    if (ImGui::BeginTable("##history", 4 + np, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollY,
                          ImVec2(0, ImGui::GetFontSize() * 16.0f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Iter.");
        ImGui::TableSetupColumn("Sum of squares");
        ImGui::TableSetupColumn(gn ? "Step" : "Lambda");
        ImGui::TableSetupColumn("Outcome");
        for (const auto& p : def.params) ImGui::TableSetupColumn(std::string(p.name).c_str());
        table_headings();
        for (const auto& h : a.fit.history) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%d", h.iteration);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(kin::fmt_g(h.sse, 8).c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(h.iteration == 0 ? "" : kin::fmt_g(h.lambdaOrStep, 3).c_str());
            ImGui::TableNextColumn();
            if (h.iteration == 0) ImGui::TextDisabled("start");
            else if (h.accepted) ImGui::TextUnformatted("accepted");
            else ImGui::TextDisabled("rejected");
            for (int j = 0; j < np; ++j) {
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(kin::fmt_g(h.p[static_cast<size_t>(j)]).c_str());
            }
        }
        ImGui::EndTable();
    }
}

std::optional<std::pair<double, double>> App::calculated_point(const kin::Analysis& a) const {
    double v = 0.0;
    // Not for runs fitted together: a curve per level, and the box is hidden.
    if (kin::uses_level(a.model()) || parse_cell(calcInput_, v) != CellState::Number) return std::nullopt;
    if (calcInputIsX_) {
        if (const double y = a.predict(v); std::isfinite(y)) return std::pair{v, y};
        return std::nullopt;
    }
    const auto x = a.predict_x(v);
    if (!x || !std::isfinite(*x)) return std::nullopt;
    // A concentration below zero is the formula's other branch, not a point
    // on the curve: v at or above Vmax, say, is never reached. (Temperatures
    // and the straight line's X can be negative.)
    const auto family = kin::model_def(a.model()).family;
    if (*x < 0.0 && family != kin::Family::Arrhenius && family != kin::Family::Linear) return std::nullopt;
    return std::pair{*x, v};
}

// The Calculate box's layout: two equal columns, each a label over a field,
// with the arrow between them.
struct CalcLayout {
    std::string xLabel, yLabel;
    float column = 0.0f;  // each column, at its full width
    float arrow = 0.0f;   // the arrow between the columns, with its margins
    float width() const { return 2.0f * column + arrow; }
};

static CalcLayout calc_layout(const kin::Analysis& a, const std::string& xUnit, const std::string& yUnit) {
    const auto& def = kin::model_def(a.model());
    const bool arrhenius = def.family == kin::Family::Arrhenius;
    auto label = [&](std::string_view name, const std::string& unit) {
        return std::string(name) + (unit.empty() || arrhenius ? std::string() : " (" + unit + ")");
    };
    const float fs = ImGui::GetFontSize();
    CalcLayout l;
    l.xLabel = label(def.xName, xUnit);
    l.yLabel = label(def.yName, yUnit);
    l.column = std::max({fs * 5.5f, ImGui::CalcTextSize(l.xLabel.c_str()).x, ImGui::CalcTextSize(l.yLabel.c_str()).x});
    l.arrow = fs * 2.6f;
    return l;
}

// The box's padding, a little tighter than a window's.
static ImVec2 calc_padding() {
    const float fs = ImGui::GetFontSize();
    return ImVec2(std::round(fs * 0.8f), std::round(fs * 0.6f));
}

float App::prediction_box_width(const kin::Analysis& a) const {
    const float fs = ImGui::GetFontSize();
    return std::max(calc_layout(a, xUnit_, yUnit_).width(), fs * 11.0f) + 2.0f * calc_padding().x;
}

void App::draw_prediction_box(const kin::Analysis& a, float width) {
    const auto& def = kin::model_def(a.model());
    const std::string xName(def.xName), yName(def.yName);
    const float fs = ImGui::GetFontSize();
    const CalcLayout layout = calc_layout(a, xUnit_, yUnit_);
    const auto pt = calculated_point(a);
    double typedValue = 0.0;
    const CellState state = parse_cell(calcInput_, typedValue);

    // A quiet box: a faint tint of the accent and a light border, or in the
    // Default style a group box, in the window's colour.
    const ImVec4 tint = palette().accent;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, style_native() ? bar_colour() : ImVec4(tint.x, tint.y, tint.z, 0.045f));
    ImGui::PushStyleColor(ImGuiCol_Border, style_native() ? ImGui::GetStyleColorVec4(ImGuiCol_Separator)
                                                          : ImVec4(tint.x, tint.y, tint.z, 0.28f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, fs * 0.4f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, calc_padding());
    const bool visible = ImGui::BeginChild("##predict", ImVec2(width, 0.0f),
                                           ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY |
                                               ImGuiChildFlags_AlwaysUseWindowPadding,
                                           ImGuiWindowFlags_NoScrollbar);
    // The child has taken its colours and padding; what is in it uses the usual ones.
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    if (visible) {
        push_text(TextStyle::Strong);
        ImGui::TextUnformatted("Calculate");
        ImGui::PopFont();
        help_link(HelpId::StandardCurve);

        // Two fields, X and Y, like a unit converter: type in either, and the
        // other shows the value read off the fitted curve, in the colour of
        // the cross that marks the point on the graph. The arrow points from
        // the value typed to the one calculated.
        const float column = std::max(fs * 3.0f, (ImGui::GetContentRegionAvail().x - layout.arrow) / 2.0f);
        const float x0 = ImGui::GetCursorPosX();
        const float x1 = x0 + column + layout.arrow;  // the second column

        ImGui::TextUnformatted(layout.xLabel.c_str());
        ImGui::SameLine(x1);
        ImGui::TextUnformatted(layout.yLabel.c_str());

        auto draw_field = [&](bool isX) {
            const std::string& name = isX ? xName : yName;
            const std::string& other = isX ? yName : xName;
            const bool typed = !calcInput_.empty() && calcInputIsX_ == isX;
            const bool answer = !typed && pt.has_value();
            const double value = answer ? (isX ? pt->first : pt->second) : NAN;
            // Made afresh each frame (ImGui keeps its own copy while the field
            // is edited); an edit makes this field the one typed in.
            std::string text = typed ? calcInput_ : answer ? kin::fmt_g(value, 4) : std::string();
            ImGui::PushID(isX ? "x" : "y");
            if (std::exchange(isX ? focusCalcX_ : focusCalcY_, false)) ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(column);
            if (answer) ImGui::PushStyleColor(ImGuiCol_Text, prediction_text_colour());
            if (ImGui::InputText("##value", &text, ImGuiInputTextFlags_CharsScientific)) {
                calcInput_ = text;
                calcInputIsX_ = isX;
            }
            if (answer) ImGui::PopStyleColor();
            item_tooltip((answer ? name + " = " + kin::fmt_g(value, 10) + ", read off the fitted curve and marked on "
                                                                         "the graph by a cross. "
                                 : std::string()) +
                         "Type " + name + " here to read " + other + " off the curve (" + (isX ? "Alt+Y" : "Alt+X") +
                         "). The data's " + name + " runs from " + kin::fmt_g(isX ? a.xMin : a.yMin) + " to " +
                         kin::fmt_g(isX ? a.xMax : a.yMax) + ".");
            ImGui::PopID();
        };

        // The arrow: from the field typed in to the other, or both ways
        // before anything is typed.
        auto draw_arrow = [&]() {
            const int dir = calcInput_.empty() ? 0 : calcInputIsX_ ? 1 : -1;
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float h = ImGui::GetFrameHeight();
            const float cy = std::round(p.y + h * 0.5f) + 0.5f;
            const float half = fs * 0.65f, head = fs * 0.28f;
            const float mid = p.x + layout.arrow * 0.5f;
            const float a0 = mid - half, a1 = mid + half;
            const ImU32 ink = ImGui::GetColorU32(dir == 0 ? palette().textDim : palette().text);
            const float thick = std::max(1.0f, fs * 0.08f);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddLine(ImVec2(a0, cy), ImVec2(a1, cy), ink, thick);
            if (dir >= 0) {
                dl->AddLine(ImVec2(a1 - head, cy - head), ImVec2(a1, cy), ink, thick);
                dl->AddLine(ImVec2(a1 - head, cy + head), ImVec2(a1, cy), ink, thick);
            }
            if (dir <= 0) {
                dl->AddLine(ImVec2(a0 + head, cy - head), ImVec2(a0, cy), ink, thick);
                dl->AddLine(ImVec2(a0 + head, cy + head), ImVec2(a0, cy), ink, thick);
            }
            ImGui::Dummy(ImVec2(layout.arrow, h));
        };

        draw_field(true);
        ImGui::SameLine(0.0f, 0.0f);
        draw_arrow();
        ImGui::SameLine(0.0f, 0.0f);
        draw_field(false);

        // A line under the fields only when something needs saying: the
        // value is out of the data's range, or cannot be read off.
        const std::string& typedName = calcInputIsX_ ? xName : yName;
        const double lo = calcInputIsX_ ? a.xMin : a.yMin, hi = calcInputIsX_ ? a.xMax : a.yMax;
        std::string note;
        ImVec4 col = palette().bad;
        if (state == CellState::Invalid) {
            note = "Not a number.";
        } else if (state == CellState::Number && !pt) {
            note = "The fitted curve does not reach " + typedName + " = " + calcInput_ + ".";
        } else if (state == CellState::Number && (typedValue < lo || typedValue > hi)) {
            note = "Extrapolated: the data's " + typedName + " runs from " + kin::fmt_g(lo) + " to " + kin::fmt_g(hi) + ".";
            col = palette().warning;
        }
        if (!note.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, col);
            ImGui::TextWrapped("%s", note.c_str());
            ImGui::PopStyleColor();
        }
    }
    ImGui::EndChild();
}

void App::draw_report_tab() {
    if (!any_results()) {
        no_results_text();
        return;
    }
    const auto problem = report_problem();
    if (!problem.empty()) warning_text(problem.c_str(), "");
    ImGui::BeginDisabled(!problem.empty());
    if (primary_button("Write report")) write_report();
    item_tooltip(report_file_tooltip());
    ImGui::SameLine();
    if (push_button("Copy to clipboard")) copy_report();
    ImGui::SetItemTooltip("Copy the report to the clipboard");
    ImGui::EndDisabled();
    if (!report_.status.empty()) {
        ImGui::TextWrapped("%s", report_.status.c_str());
    }
    if (kIsWeb) ImGui::TextWrapped("Each download includes reports appended on this page. Reloading starts a new file.");

    // The options, folded under a one-line summary (Alt+O opens them here).
    ImGui::Spacing();
    if (openReportSection_) {
        ImGui::SetNextItemOpen(true);
        openReportSection_ = false;
    }
    const bool open = fold_header("Report options");
    help_link(HelpId::Reports);
    if (open) {
        draw_report_options_form();
        ImGui::Spacing();
    } else {
        ImGui::PushStyleColor(ImGuiCol_Text, palette().textDim);
        ImGui::TextWrapped("%s", report_options_summary().c_str());
        ImGui::PopStyleColor();
    }

    ImGui::Spacing();
    // The report as it would be written, made afresh every frame and read-only.
    std::string text = current_report_text(false);
    push_text(TextStyle::Mono);
    ImGui::InputTextMultiline("##preview", &text, ImGui::GetContentRegionAvail(), ImGuiInputTextFlags_ReadOnly);
    ImGui::PopFont();
}

}  // namespace app
