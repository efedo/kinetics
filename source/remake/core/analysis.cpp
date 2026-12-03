#include "core/analysis.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/guess.hpp"

namespace kin {
namespace {

std::string format(const char* fmt, double a) {
    char buf[256];
    std::snprintf(buf, sizeof buf, fmt, a);
    return buf;
}

std::string format(const char* fmt, double a, double b) {
    char buf[256];
    std::snprintf(buf, sizeof buf, fmt, a, b);
    return buf;
}

// "significantly different from X at the P<bin level" in v3.51's wording,
// followed by the statistic and the exact probability.
std::string significance(std::string_view subject, std::string_view versus, double t, int df,
                         double p) {
    const double bin = p_bin(p);
    std::string s(subject);
    if (bin >= 1.0) s += " is NOT significantly different from " + std::string(versus);
    else s += " is significantly different from " + std::string(versus) + " at the P<" + fmt_g(bin) + " level";
    s += " (t = " + fmt_g(t, 4) + ", df = " + std::to_string(df) + ", P = " + fmt_g(p, 3) + ").";
    return s;
}

// Constants for the activation parameters: the gas constant is the
// Arrhenius equation's own (in J), so that they agree with its curve.
constexpr double kGasConstantJ = kGasConstantKcal * kKjPerKcal * 1000.0;  // J/(mol K)
constexpr double kBoltzmannOverPlanck = 2.0836619123327573e10;  // 1/(s K)

ParamRow make_row(std::string name, double value, double sd, bool fixed, bool derived) {
    ParamRow r;
    r.name = std::move(name);
    r.value = value;
    r.sd = sd;
    r.fixed = fixed;
    r.derived = derived;
    return r;
}

// The 95% confidence interval from the SD.
void set_interval(ParamRow& r, int dof) {
    const double t = t_critical(0.95, dof);
    if (r.fixed || !std::isfinite(r.sd) || !std::isfinite(t)) return;
    r.lo = r.value - t * r.sd;
    r.hi = r.value + t * r.sd;
}

}  // namespace

double seconds_per(TimeUnit u) {
    switch (u) {
    case TimeUnit::Second: return 1.0;
    case TimeUnit::Minute: return 60.0;
    case TimeUnit::Hour: return 3600.0;
    }
    return 60.0;  // GCOV_EXCL_LINE: every unit is handled above
}

const char* time_unit_name(TimeUnit u) {
    switch (u) {
    case TimeUnit::Second: return "second";
    case TimeUnit::Minute: return "minute";
    case TimeUnit::Hour: return "hour";
    }
    return "minute";  // GCOV_EXCL_LINE: every unit is handled above
}

std::string fill_x_unit(const std::string& unit, const std::string& xUnit, std::string_view xName) {
    const size_t at = unit.find("{x}");
    if (at == std::string::npos) return unit;
    const std::string x = xUnit.empty() ? "unit of " + std::string(xName) : xUnit;
    return unit.substr(0, at) + x + unit.substr(at + 3);
}

std::string fmt_g(double v, int precision) {
    if (std::isnan(v)) return "n/a";
    if (std::isinf(v)) return v > 0 ? "inf" : "-inf";
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*g", precision, v);
    return buf;
}

std::vector<Point> clean_data(const std::vector<Point>& data) {
    std::vector<Point> out;
    for (const auto& pt : data)
        if (std::isfinite(pt.x) && std::isfinite(pt.y)) out.push_back(pt);
    std::sort(out.begin(), out.end(), [](const Point& a, const Point& b) {
        return a.x < b.x || (a.x == b.x && a.y < b.y);
    });
    return out;
}

int free_param_count(ModelId model, const std::vector<ParamSetting>& params) {
    int n = 0;
    for (int j = 0; j < param_count(model); ++j)
        if (j >= static_cast<int>(params.size()) || !params[static_cast<size_t>(j)].fixed) ++n;
    return n;
}

bool too_few_points(ModelId model, const std::vector<ParamSetting>& params, size_t points) {
    return static_cast<int>(points) <= free_param_count(model, params) + 1;
}

std::string model_description(ModelId model, const std::vector<ParamSetting>& params) {
    const auto& def = model_def(model);
    std::string s(def.shortName);
    auto status = [&](Role role) -> std::string {
        const auto i = param_index(model, role);
        if (!i) return {};
        const bool fixed = static_cast<size_t>(*i) < params.size() && params[static_cast<size_t>(*i)].fixed;
        return std::string(fixed ? "/FIXED " : "/VARIABLE ") + std::string(def.params[static_cast<size_t>(*i)].name);
    };
    if (def.family == Family::Linear) {
        if (!params.empty() && params[0].fixed) s += "/FIXED intercept";
        return s;
    }
    if (def.family == Family::MichaelisMenten || def.family == Family::Hill || def.family == Family::Activation)
        s += status(Role::Vmax);
    if (def.family == Family::Inhibition) s += status(Role::Vmin);
    if (def.family == Family::Activation || def.family == Family::Inhibition) s += status(Role::V0);
    // Parameters v3.51 could not fix, listed only when fixed.
    for (Role r : {Role::HalfSat, Role::SubstrateKi, Role::HillCoeff}) {
        const auto i = param_index(model, r);
        if (i && static_cast<size_t>(*i) < params.size() && params[static_cast<size_t>(*i)].fixed)
            s += "/FIXED " + std::string(def.params[static_cast<size_t>(*i)].name);
    }
    return s;
}

AnalysisOutcome analyse(const AnalysisRequest& request) {
    AnalysisOutcome out;
    Analysis a;
    a.request = request;
    const ModelId model = request.model;
    const auto& def = model_def(model);
    if (a.request.params.size() != def.params.size()) a.request.params = default_param_settings(model);
    auto& params = a.request.params;

    a.data = clean_data(request.data);
    if (a.data.empty()) {
        out.error = "No data entered.";
        return out;
    }
    a.xMin = a.data.front().x;
    a.xMax = a.data.back().x;
    a.yMin = a.yMax = a.data.front().y;
    for (const auto& pt : a.data) {
        a.yMin = std::min(a.yMin, pt.y);
        a.yMax = std::max(a.yMax, pt.y);
    }

    // A fixed v0 is taken from the velocity measured without effector when
    // the data include [A] = 0 or [I] = 0 (as in v3.51).
    if (const auto iv0 = param_index(model, Role::V0); iv0 && params[static_cast<size_t>(*iv0)].fixed) {
        double sum = 0.0;
        int count = 0;
        for (const auto& pt : a.data)
            if (pt.x == 0.0) {
                sum += pt.y;
                ++count;
            }
        if (count > 0) {
            params[static_cast<size_t>(*iv0)].value = sum / count;
            a.notes.push_back("v0 was fixed at the mean velocity measured at " + std::string(def.xName) +
                              " = 0 (" + fmt_g(sum / count) + ").");
        }
    }

    const int nFree = free_param_count(model, params);
    const int n = static_cast<int>(a.data.size());

    // Weights (not for linear regression, which v3.51 solved directly).
    if (request.weighting != Weighting::None && def.family != Family::Linear) {
        a.weights = point_weights(a.data, request.weighting, &out.error);
        if (a.weights.empty()) return out;
    }

    if (def.family == Family::Linear) {
        const bool fixedIntercept = params[0].fixed;
        auto lr = fixedIntercept ? regression_through_point(a.data, params[0].value) : linear_regression(a.data);
        if (!lr.ok) {
            out.error = lr.error;
            return out;
        }
        FitResult& f = a.fit;
        f.status = FitStatus::Converged;
        f.message.clear();
        f.p = {lr.intercept, lr.slope};
        f.initial = f.p;
        f.sd = {lr.sdIntercept, lr.sdSlope};
        f.fixed = {fixedIntercept, false};
        f.n = n;
        f.nFree = fixedIntercept ? 1 : 2;
        f.dof = n - f.nFree;
        double sse = 0.0;
        for (const auto& pt : a.data) sse += std::pow(pt.y - (lr.intercept + lr.slope * pt.x), 2);
        f.sse = sse;
        // Residual SD for flagging large residuals (v3.51 reused a stale
        // value from the last non-linear fit here).
        f.stdDev = f.dof > 0 ? std::sqrt(sse / f.dof) : NAN;
        a.linear = lr;
    } else {
        if (n < nFree) {
            out.error = std::to_string(n) + " data points cannot determine " + std::to_string(nFree) +
                        " parameters.";
            return out;
        }
        std::vector<double> start;
        if (request.guess == GuessMode::Automatic) {
            start = automatic_guess(model, a.data, params);
        } else {
            for (const auto& s : params) start.push_back(std::clamp(s.value, s.min, s.max));
        }
        for (size_t j = 0; j < params.size(); ++j)
            if (params[j].fixed) start[j] = params[j].value;
        SolverOptions so;
        so.method = request.method;
        so.maxIterations = request.maxIterations;
        so.weights = a.weights;
        a.fit = fit_nonlinear(model, a.data, start, params, so);
        if (a.fit.status == FitStatus::Failed) {
            out.error = a.fit.message;
            return out;
        }
    }

    // Residuals.
    a.yhat.resize(a.data.size());
    a.resid.resize(a.data.size());
    a.largeResidual.resize(a.data.size());
    for (size_t i = 0; i < a.data.size(); ++i) {
        a.yhat[i] = evaluate(model, a.data[i].x, a.fit.p);
        a.resid[i] = a.data[i].y - a.yhat[i];
        // A perfect fit (SD 0) has no outliers; v3.51 flagged every point.
        // With weights, the residual counts in proportion to sqrt(weight).
        const double w = a.weights.empty() ? 1.0 : a.weights[i];
        a.largeResidual[i] = std::isfinite(a.fit.stdDev) && a.fit.stdDev > 0.0 &&
                             std::sqrt(w) * std::fabs(a.resid[i]) >= 2.0 * a.fit.stdDev;
    }
    // R squared and AICc, weighted alike.
    {
        double sw = 0.0, swy = 0.0;
        for (size_t i = 0; i < a.data.size(); ++i) {
            const double w = a.weights.empty() ? 1.0 : a.weights[i];
            sw += w;
            swy += w * a.data[i].y;
        }
        double total = 0.0;
        for (size_t i = 0; i < a.data.size(); ++i) {
            const double w = a.weights.empty() ? 1.0 : a.weights[i];
            total += w * (a.data[i].y - swy / sw) * (a.data[i].y - swy / sw);
        }
        if (total > 0.0) a.r2 = 1.0 - a.fit.sse / total;
        const int k = a.fit.nFree + 1;  // the parameters fitted, and the variance
        if (n - k - 1 > 0)
            a.aicc = n * std::log(std::max(a.fit.sse, 1e-300) / n) + 2.0 * k + 2.0 * k * (k + 1) / (n - k - 1);
    }
    a.residualTests = residual_tests(model, a.data, a.fit.p);
    a.description = model_description(model, params);

    if (!a.weights.empty())
        a.notes.push_back(std::string("Fitted with weights ") + weighting_name(request.weighting) +
                          ": the standard deviation is of the weighted residuals.");
    else if (request.weighting != Weighting::None)
        a.notes.push_back("Linear regression is not weighted: the weights were not used.");
    if (too_few_points(model, params, a.data.size()))
        a.notes.push_back("Only " + std::to_string(n) + " points for " + std::to_string(nFree) +
                          " free parameters: a reliable fit needs more points than parameters + 1.");
    if (a.fit.status == FitStatus::MaxIterations || a.fit.status == FitStatus::NoImprovement)
        a.notes.push_back(a.fit.message);
    for (size_t j = 0; j < a.fit.sd.size(); ++j)
        if (!a.fit.fixed[j] && std::isnan(a.fit.sd[j])) {
            a.notes.push_back("Some standard deviations could not be estimated (too few points, or the "
                              "parameters are not identifiable from these data).");
            break;
        }

    out.analysis = std::move(a);
    return out;
}

std::vector<ParamRow> Analysis::parameter_rows() const {
    std::vector<ParamRow> rows;
    const auto& def = model_def(model());
    for (size_t j = 0; j < def.params.size(); ++j)
        rows.push_back(make_row(std::string(def.params[j].name), fit.p[j], fit.sd[j], fit.fixed[j], false));
    if (model() == ModelId::Arrhenius)
        rows.push_back(make_row("Ea (kJ/mol)", fit.p[1] * kKjPerKcal, fit.sd[1] * kKjPerKcal, false, true));
    for (auto& r : rows) set_interval(r, fit.dof);
    return rows;
}

std::vector<ParamRow> Analysis::derived_quantities() const {
    std::vector<ParamRow> rows;
    const ModelId m = model();
    const auto& p = fit.p;
    auto variance = [&](int j, int k) { return fit.cov.rows() > std::max(j, k) ? fit.cov(j, k) : 0.0; };
    auto add = [&](std::string name, double value, double var, std::string unit, std::string about) {
        auto r = make_row(std::move(name), value, var >= 0.0 ? std::sqrt(var) : NAN, false, true);
        r.unit = std::move(unit);
        r.about = std::move(about);
        set_interval(r, fit.dof);
        rows.push_back(std::move(r));
    };
    const double e = request.enzyme;
    const double perSecond = 1.0 / seconds_per(request.rateTime);
    const std::string per = std::string(" (rates per ") + time_unit_name(request.rateTime) + ")";

    if (m == ModelId::Arrhenius) {
        // Transition-state theory for a reaction in solution: Ea = dH + RT
        // and A = (e kB T / h) exp(dS/R), at kActivationAtC.
        const double t = kActivationAtC + kKelvinOffset;
        const double rt = kGasConstantJ * t / 1000.0;           // kJ/mol
        const double ea = p[1] * kKjPerKcal;                   // kJ/mol
        const double varEa = variance(1, 1) * kKjPerKcal * kKjPerKcal;
        add("\u0394H\u2021", ea - rt, varEa, "kJ/mol", "Ea - RT at 25 \u00B0C");
        const double c = 1000.0 / kGasConstantJ * (1.0 / t - 1.0 / (t + 10.0));  // d ln Q10 / d Ea
        const double q10 = std::exp(ea * c);
        add("Q10", q10, q10 * q10 * c * c * varEa, "", "The rate's ratio from 25 to 35 \u00B0C");
        if (e > 0.0) {
            // ln of A as a rate constant per second.
            const double lnA = kLn10 * p[0] - std::log(e * seconds_per(request.rateTime));
            const double ds = kGasConstantJ * (lnA - std::log(kBoltzmannOverPlanck * t) - 1.0);
            const double varLogA = variance(0, 0), covEaLogA = variance(0, 1) * kKjPerKcal;
            add("\u0394S\u2021", ds, kGasConstantJ * kGasConstantJ * kLn10 * kLn10 * varLogA, "J/(mol K)",
                "From log10(A) and [E]t" + per);
            const double g = t * kGasConstantJ * kLn10 / 1000.0;  // d dG / d log10(A), kJ/mol
            add("\u0394G\u2021", ea - rt - t * ds / 1000.0, varEa + g * g * varLogA - 2.0 * g * covEaLogA, "kJ/mol",
                "dH - T dS at 25 \u00B0C");
        }
        return rows;
    }
    const auto iV = param_index(m, Role::Vmax);
    if (!(e > 0.0) || !iV) return rows;
    const int v = *iV;
    const double vmax = p[static_cast<size_t>(v)];
    add("kcat", vmax / e * perSecond, variance(v, v) * std::pow(perSecond / e, 2), "1/s", "Vmax / [E]t" + per);
    // kcat/Km, the specificity constant, where Km is one.
    if (m != ModelId::MichaelisMenten && m != ModelId::SubstrateInhibition) return rows;
    const int k = *param_index(m, Role::HalfSat);
    const double km = p[static_cast<size_t>(k)];
    const double value = vmax / (km * e) * perSecond;
    const double rel = variance(v, v) / (vmax * vmax) + variance(k, k) / (km * km) - 2.0 * variance(v, k) / (vmax * km);
    add("kcat/Km", value, value * value * rel, "1/s per {x}", "Vmax / (Km [E]t)" + per);
    return rows;
}

std::vector<BoundHit> Analysis::parameters_at_bounds() const {
    std::vector<BoundHit> out;
    if (linear) return out;  // solved directly, without bounds
    const auto& s = request.params;
    for (size_t j = 0; j < fit.p.size() && j < s.size() && j < fit.fixed.size(); ++j) {
        if (fit.fixed[j]) continue;
        const double v = fit.p[j];
        // The solver clamps to the bound, so a pinned parameter equals it.
        auto at = [v](double b) { return std::fabs(v - b) <= 1e-9 * std::max(std::fabs(b), std::fabs(v)); };
        if (at(s[j].min)) out.push_back({static_cast<int>(j), false, s[j].min});
        else if (at(s[j].max)) out.push_back({static_cast<int>(j), true, s[j].max});
    }
    return out;
}

std::string Analysis::method_title() const {
    if (linear) return "LINEAR REGRESSION";
    return fit.method == Method::GaussNewton ? "GAUSS-NEWTON minimization" : "MARQUARDT-LEVENBERG minimization";
}

std::vector<std::string> Analysis::interpretation() const {
    std::vector<std::string> out;
    const ModelId m = model();
    const auto& def = model_def(m);
    const auto& p = fit.p;

    if (linear) {
        const auto& lr = *linear;
        out.push_back("Correlation coeff. = " + fmt_g(lr.r) + " +/- " + fmt_g(lr.sdR));
        out.push_back("Degrees of freedom = " + std::to_string(lr.df));
        out.push_back(significance("The SLOPE", "0", lr.tSlopeVs0, lr.df, lr.pSlopeVs0));
        out.push_back(significance("The SLOPE", "1", lr.tSlopeVs1, lr.df, lr.pSlopeVs1));
        if (!lr.interceptFixed) out.push_back(significance("The INTERCEPT", "0", lr.tIntercept, lr.df, lr.pIntercept));
        out.push_back("Regression F = " + fmt_g(lr.fRegression, 4) + " (df 1, " + std::to_string(lr.df) +
                      "), P = " + fmt_g(lr.pRegression, 3) + ".");
        if (lr.replicates && lr.dfDeviation > 0 && lr.ssPureError > 0.0) {
            out.push_back("Replicated X values: lack-of-fit F = " + fmt_g(lr.fLackOfFit, 4) + " (df " +
                          std::to_string(lr.dfDeviation) + ", " + std::to_string(lr.dfPureError) +
                          "), P = " + fmt_g(lr.pLackOfFit, 3) + ".");
        }
        return out;
    }
    if (def.family == Family::Arrhenius) return out;

    const auto iK = param_index(m, Role::HalfSat);
    const auto iV = param_index(m, Role::Vmax);
    const auto iV0 = param_index(m, Role::V0);
    const auto ih = param_index(m, Role::HillCoeff);
    const bool inhibition = def.family == Family::Inhibition;
    const std::string xName(def.xName);

    if (iK) {
        const double K = p[static_cast<size_t>(*iK)];
        out.push_back(xName + " varies from " + format("%.2f", xMin / K) + " to " + format("%.2f", xMax / K) +
                      " of " + std::string(def.params[static_cast<size_t>(*iK)].name) + " value.");
    }
    if (!inhibition && iV) {
        const double V = p[static_cast<size_t>(*iV)];
        out.push_back(format("v varies from %.2f to %.2f of Vmax value.", yMin / V, yMax / V));
    } else if (inhibition && iV0) {
        const double v0 = p[static_cast<size_t>(*iV0)];
        out.push_back(format("v varies from %.2f to %.2f of v0 value.", yMax / v0, yMin / v0));
    }
    if (def.family == Family::Activation && iV && iV0) {
        const double v0 = p[static_cast<size_t>(*iV0)];
        out.push_back("Fold activation: " + (v0 != 0.0 ? fmt_g(p[static_cast<size_t>(*iV)] / v0) : std::string("infinite")));
    }
    if (ih) {
        const size_t j = static_cast<size_t>(*ih);
        if (fit.fixed[j]) {
            out.push_back("The Hill coefficient was fixed, so it was not tested against 1.");
        } else if (std::isfinite(fit.sd[j]) && fit.sd[j] > 0.0 && fit.dof > 0) {
            const double t = std::fabs(p[j] - 1.0) / fit.sd[j];
            out.push_back(significance("Hill coeff.", "1", t, fit.dof, t_two_tailed_p(t, fit.dof)));
        }
    }
    return out;
}

std::vector<std::string> Analysis::residual_test_lines() const {
    std::vector<std::string> out;
    const auto& rt = residualTests;
    out.push_back("Sequence of residuals = " + rt.sequence);
    if (!rt.runsTestable) out.push_back("Too few data points to test sequence randomness.");
    else
        out.push_back(std::string("The sequence of residuals is ") + (rt.runsRandom ? "" : "NOT ") +
                      "random at the P < 0.05 level (" + std::to_string(rt.runs) + " runs, P = " +
                      fmt_g(rt.runsP, 3) + ").");
    out.push_back(std::string("The # of +ve and -ve residuals is ") + (rt.signsRandom ? "" : "NOT ") +
                  "random at the P < 0.05 level (" + std::to_string(rt.positives) + " +, " +
                  std::to_string(rt.negatives) + " -, P = " + fmt_g(rt.signP, 3) + ").");
    return out;
}

}  // namespace kin
