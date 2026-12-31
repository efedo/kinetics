#include "core/analysis.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>

#include "core/figures.hpp"
#include "core/guess.hpp"
#include "core/multistart.hpp"

namespace kin {
namespace {

std::string two_decimals(double v) {
    char buf[400];  // room for any double
    std::snprintf(buf, sizeof buf, "%.2f", v);
    return buf;
}

// A probability, on the same side of 0.05 as p itself when rounded.
std::string p_figure(double p, bool rounded) { return rounded ? to_digits_beside(p, 0.05) : fmt_g(p, 3); }

// "significantly different from X at the P<bin level" in v3.51's wording,
// followed by the statistic and the exact probability.
std::string significance(std::string_view subject, std::string_view versus, double t, int df,
                         double p, bool rounded) {
    const double bin = p_bin(p);
    std::string s(subject);
    if (bin >= 1.0) s += " is NOT significantly different from " + std::string(versus);
    else s += " is significantly different from " + std::string(versus) + " at the P<" + fmt_g(bin) + " level";
    s += " (t = " + (rounded ? to_digits(t) : fmt_g(t, 4)) + ", df = " + std::to_string(df) + ", P = " +
         p_figure(p, rounded) + ").";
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

// The 95% confidence interval, value +/- t(0.975, dof) SD; none for a fixed
// row, an active bound, a non-finite SD or dof <= 0.
void set_interval(ParamRow& r, int dof) {
    const double t = t_critical(0.95, dof);
    if (r.fixed || r.atBound || !std::isfinite(r.sd) || !std::isfinite(t)) return;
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

std::optional<double> mean_at_zero(const std::vector<Point>& data) {
    double sum = 0.0;
    size_t n = 0;
    for (const auto& pt : data)
        if (pt.x == 0.0 && std::isfinite(pt.y)) {
            sum += pt.y;
            ++n;
        }
    if (!n) return std::nullopt;
    return sum / static_cast<double>(n);
}

AnalysisOutcome analyse(const AnalysisRequest& request) {
    AnalysisOutcome out;
    Analysis a;
    a.request = request;
    const ModelId model = request.model;
    const auto& def = model_def(model);
    // Settings of the wrong length (say, another equation's) give way to the defaults.
    if (a.request.params.size() != def.params.size()) a.request.params = default_param_settings(model);
    // Edited below (v0 and [E]t), so that a.request records the values used.
    auto& params = a.request.params;
    // Bounds the wrong way round (or not numbers) would make std::clamp undefined.
    for (size_t j = 0; j < params.size(); ++j)
        if (!(params[j].min <= params[j].max)) {
            out.error = "The lower bound of " + std::string(def.params[j].name) + " is above its upper bound.";
            return out;
        }

    if (def.family == Family::Linear) {
        for (size_t j = 0; j < params.size(); ++j)
            if (params[j].min != def.params[j].min || params[j].max != def.params[j].max) {
                out.error = "Linear regression does not support parameter bounds.";
                return out;
            }
    }
    const bool levels = uses_level(model);
    if (levels) {
        // Each point with its run's level, in order of level, then x.
        struct P3 {
            double x, y, z;
        };
        std::vector<P3> pts;
        for (size_t i = 0; i < request.data.size(); ++i) {
            const double z = i < request.z.size() ? request.z[i] : NAN;
            if (!std::isfinite(request.data[i].x) || !std::isfinite(request.data[i].y)) continue;
            if (!std::isfinite(z)) {
                out.error = "Each run with data needs its " + std::string(def.zName) + " (Runs tab).";
                return out;
            }
            if (z < 0) {
                out.error = std::string(def.zName) + " must be a nonnegative concentration.";
                return out;
            }
            pts.push_back({request.data[i].x, request.data[i].y, z});
        }
        std::sort(pts.begin(), pts.end(), [](const P3& p, const P3& q) {
            return p.z < q.z || (p.z == q.z && (p.x < q.x || (p.x == q.x && p.y < q.y)));
        });
        for (const auto& p : pts) {
            a.data.push_back({p.x, p.y});
            a.z.push_back(p.z);
        }
    } else {
        a.data = clean_data(request.data);
    }
    if (a.data.empty()) {
        out.error = levels ? "No data with " + std::string(def.zName) + " entered: give each run its " +
                                 std::string(def.zName) + " (Runs tab)."
                           : "No data entered.";
        return out;
    }
    a.xMin = a.xMax = a.data.front().x;
    a.yMin = a.yMax = a.data.front().y;
    for (const auto& pt : a.data) {
        a.xMin = std::min(a.xMin, pt.x);
        a.xMax = std::max(a.xMax, pt.x);
        a.yMin = std::min(a.yMin, pt.y);
        a.yMax = std::max(a.yMax, pt.y);
    }
    if (levels) {
        // How many runs (levels) the equation needs to tell its constants apart.
        std::vector<double> distinct(a.z);
        std::sort(distinct.begin(), distinct.end());
        distinct.erase(std::unique(distinct.begin(), distinct.end()), distinct.end());
        const size_t need = model == ModelId::ProgressCurve ? 1 : 2;
        if (distinct.size() < need) {
            out.error = def.shortName.data() + std::string(" needs runs at two or more ") + std::string(def.zName) +
                        ": give each run its " + std::string(def.zName) + " (Runs tab).";
            return out;
        }
        if (model == ModelId::ProgressCurve && distinct.front() <= 0.0) {
            out.error = "Every progress curve needs its starting [S]0, above 0 (Runs tab).";
            return out;
        }
    }

    // An entered fixed value always wins unless the measured mean was requested.
    if (const auto iv0 = param_index(model, Role::V0)) {
        auto& baseline = params[static_cast<size_t>(*iv0)];
        if (baseline.fixed && baseline.meanAtZero) {
            if (const auto mean = mean_at_zero(a.data)) {
                baseline.value = *mean;
                const bool activity = model == ModelId::Inactivation;
                a.notes.push_back(std::string(activity ? "A0 was fixed at the mean activity measured at "
                                                       : "v0 was fixed at the mean velocity measured at ") +
                                  std::string(def.xName) + " = 0 (" + entered_text(*mean, data_digits(a)) + ").");
            } else {
                a.notes.push_back("No measurement at " + std::string(def.xName) +
                                  " = 0. The entered fixed value was used.");
            }
        }
    }

    // Tight binding needs the enzyme's concentration: its fixed [E]t, or
    // the one given under the equation.
    if (const auto ie = param_index(model, Role::EnzymeConc)) {
        auto& e = params[static_cast<size_t>(*ie)];
        if (e.fixed && !(e.value > 0.0) && request.enzyme > 0.0) e.value = request.enzyme;
        if (e.fixed && !(e.value > 0.0)) {
            out.error = "Tight-binding inhibition needs the enzyme's concentration, in the units of [I]: enter "
                        "[E]t under the equation.";
            return out;
        }
    }

    const int nFree = free_param_count(model, params);
    const int n = static_cast<int>(a.data.size());

    // Weights (not for linear regression, which v3.51 solved directly).
    if (request.weighting != Weighting::None && def.family != Family::Linear) {
        a.weights = point_weights(a.data, request.weighting, &out.error, a.z);
        if (a.weights.empty()) return out;
    }

    // Linear regression is solved directly (stats.cpp); its result is copied
    // into a FitResult so that what follows serves both kinds.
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
        f.sse = lr.ssResidual;
        f.stdDev = std::sqrt(lr.msError);
        a.linear = lr;
    } else {
        if (n < nFree) {
            out.error = std::to_string(n) + " data points cannot determine " + std::to_string(nFree) +
                        " parameters.";
            return out;
        }
        std::vector<double> start;
        const bool automatic = request.guess == GuessMode::Automatic;
        if (automatic) {
            start = automatic_guess(model, a.data, a.z, params);
        } else {
            // Manual estimates, moved into the bounds (std::clamp needs min <= max).
            for (const auto& s : params) start.push_back(std::clamp(s.value, s.min, s.max));
        }
        for (size_t j = 0; j < params.size(); ++j)
            if (params[j].fixed) start[j] = params[j].value;
        SolverOptions so;
        so.method = request.method;
        so.maxIterations = request.maxIterations;
        so.weights = a.weights;
        so.z = a.z;
        const auto solve = [&](const std::vector<double>& s) {
            return fit_nonlinear(model, a.data, s, params, so);
        };
        // Only automatic estimates for equations m through x use the grid.
        if (automatic && static_cast<int>(model) > static_cast<int>(ModelId::SubstrateInhibition))
            a.fit = detail::fit_from_starts(def, params, start, solve);
        else
            a.fit = solve(start);
        if (a.fit.status == FitStatus::Failed) {
            out.error = a.fit.message;
            return out;
        }
    }

    // Replicates add precision but no new independent design rows.
    if (!a.linear && a.fit.nFree > 1) {
        int distinct = 1;
        for (size_t i = 1; i < a.data.size(); ++i)
            if (a.data[i].x != a.data[i - 1].x || (levels && a.z[i] != a.z[i - 1])) ++distinct;
        if (distinct < a.fit.nFree) a.fit.identifiable = false;
    }

    // Residuals.
    a.yhat.resize(a.data.size());
    a.resid.resize(a.data.size());
    a.largeResidual.resize(a.data.size());
    for (size_t i = 0; i < a.data.size(); ++i) {
        a.yhat[i] = a.predict(a.data[i].x, levels ? a.z[i] : 0.0);
        a.resid[i] = a.linear ? a.linear->residual(a.data[i]) : a.data[i].y - a.yhat[i];
        // A perfect fit (SD 0) has no outliers; v3.51 flagged every point.
        // With weights, the residual counts in proportion to sqrt(weight).
        a.largeResidual[i] = std::isfinite(a.fit.stdDev) && a.fit.stdDev > 0.0 &&
                             std::fabs(a.weighted_residual(i)) >= 2.0 * a.fit.stdDev;
    }
    // R squared about the weighted mean (about the fixed intercept for a line
    // through it, as R and Excel do, so that R squared = r squared), and the
    // least-squares AICc, n ln(SSE/n) + 2k + 2k(k + 1)/(n - k - 1), weighted alike.
    {
        double total = 0.0;
        if (a.linear) {
            total = a.linear->ssTotal;
        } else {
            // Accumulate deviations from a sample value. Constant responses
            // then have exactly zero variation, including decimal inputs.
            const double origin = a.data.front().y;
            double sw = 0.0, swy = 0.0;
            for (size_t i = 0; i < a.data.size(); ++i) {
                const double w = a.weights.empty() ? 1.0 : a.weights[i];
                sw += w;
                swy += w * (a.data[i].y - origin);
            }
            const double centre = swy / sw;
            for (size_t i = 0; i < a.data.size(); ++i) {
                const double w = a.weights.empty() ? 1.0 : a.weights[i];
                const double dy = (a.data[i].y - origin) - centre;
                total += w * dy * dy;
            }
        }
        if (total > 0.0) a.r2 = 1.0 - a.fit.sse / total;
        const int k = a.fit.nFree + 1;  // the parameters fitted, and the variance
        if (n - k - 1 > 0 && a.fit.identifiable && a.fit.sse > 0.0)
            a.aicc = n * (std::log(a.fit.sse) - std::log(n)) + 2.0 * k + 2.0 * k * (k + 1) / (n - k - 1);
    }
    if (levels || a.linear) {
        // Average replicate residuals at each X (and level, where used).
        // The line's centred residuals retain precision at large offsets.
        std::vector<double> r;
        for (size_t i = 0; i < a.data.size();) {
            size_t j = i;
            double sum = 0.0;
            while (j < a.data.size() && a.data[j].x == a.data[i].x && (!levels || a.z[j] == a.z[i]))
                sum += a.resid[j++];
            r.push_back(sum / static_cast<double>(j - i));
            i = j;
        }
        a.residualTests = residual_tests(r);
    } else {
        // One sign per distinct x, replicates averaged.
        a.residualTests = residual_tests(model, a.data, a.fit.p);
    }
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

double Analysis::weighted_residual(size_t i) const {
    return weights.empty() ? resid[i] : std::sqrt(weights[i]) * resid[i];
}

double Analysis::predict(double x, double zLevel) const {
    if (!linear) return evaluate(model(), x, zLevel, fit.p);
    const auto& lr = *linear;
    return lr.origin.y + std::fma(lr.slope, (x - lr.origin.x) - lr.meanOffset.x, lr.meanOffset.y);
}

std::optional<double> Analysis::predict_x(double y) const {
    if (!linear) return inverse(model(), y, fit.p);
    const auto& lr = *linear;
    if (lr.slope == 0.0) return std::nullopt;
    return lr.origin.x + (((y - lr.origin.y) - lr.meanOffset.y) / lr.slope + lr.meanOffset.x);
}

std::vector<ParamRow> Analysis::parameter_rows() const {
    std::vector<ParamRow> rows;
    const auto& def = model_def(model());
    for (size_t j = 0; j < def.params.size(); ++j)
        rows.push_back(make_row(std::string(def.params[j].name), fit.p[j], fit.sd[j], fit.fixed[j], false));
    if (model() == ModelId::Arrhenius)
        rows.push_back(make_row("Ea (kJ/mol)", fit.p[1] * kKjPerKcal, fit.sd[1] * kKjPerKcal, false, true));
    for (const auto& h : parameters_at_bounds()) rows[static_cast<size_t>(h.index)].atBound = true;
    if (model() == ModelId::Arrhenius) rows.back().atBound = rows[1].atBound;
    for (auto& r : rows) set_interval(r, fit.dof);
    return rows;
}

std::vector<ParamRow> Analysis::derived_quantities() const {
    std::vector<ParamRow> rows;
    const ModelId m = model();
    const auto& p = fit.p;
    // Covariance of parameters j and k (0 for fixed ones; NaN if not
    // estimable); 0 without a matrix, as after linear regression.
    auto variance = [&](int j, int k) { return fit.cov.rows() > std::max(j, k) ? fit.cov(j, k) : 0.0; };
    // Appends a derived row with SD sqrt(var) (NaN for a negative or NaN var) and its interval.
    const auto bounds = parameters_at_bounds();
    auto add = [&](std::initializer_list<int> inputs, std::string name, double value, double var,
                   std::string unit, std::string about) {
        auto r = make_row(std::move(name), value, var >= 0.0 ? std::sqrt(var) : NAN, false, true);
        r.unit = std::move(unit);
        r.about = std::move(about);
        r.atBound = std::any_of(bounds.begin(), bounds.end(), [&](const BoundHit& h) {
            return std::find(inputs.begin(), inputs.end(), h.index) != inputs.end();
        });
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
        add({1}, "\u0394H\u2021", ea - rt, varEa, "kJ/mol", "Ea - RT at 25 \u00B0C");
        const double c = 1000.0 / kGasConstantJ * (1.0 / t - 1.0 / (t + 10.0));  // d ln Q10 / d Ea
        const double q10 = std::exp(ea * c);
        add({1}, "Q10", q10, q10 * q10 * c * c * varEa, "", "The rate's ratio from 25 to 35 \u00B0C");
        if (e > 0.0) {
            // ln of A as a rate constant per second (A / [E]t, per time unit, to per second).
            const double lnA = kLn10 * p[0] - std::log(e * seconds_per(request.rateTime));
            // dS = R (ln A - ln(kB T / h) - 1), J/(mol K): it depends on log10(A) alone.
            const double ds = kGasConstantJ * (lnA - std::log(kBoltzmannOverPlanck * t) - 1.0);
            const double varLogA = variance(0, 0), covEaLogA = variance(0, 1) * kKjPerKcal;
            add({0}, "\u0394S\u2021", ds, kGasConstantJ * kGasConstantJ * kLn10 * kLn10 * varLogA, "J/(mol K)",
                "From log10(A) and [E]t" + per);
            // dG = Ea - RT - T dS: d/dEa = 1 and d/dlog10(A) = -g, hence the covariance term.
            const double g = t * kGasConstantJ * kLn10 / 1000.0;  // -d dG / d log10(A), kJ/mol
            add({0, 1}, "\u0394G\u2021", ea - rt - t * ds / 1000.0, varEa + g * g * varLogA - 2.0 * g * covEaLogA, "kJ/mol",
                "dH - T dS at 25 \u00B0C");
        }
        return rows;
    }
    // A ratio a/b of two constants (times scale), with its SD by the delta
    // method: relative variance var(a)/a^2 + var(b)/b^2 - 2 cov(a, b)/(ab).
    auto ratio_row = [&](const std::string& name, int i, int j, double scale, const std::string& unit,
                         const std::string& about) {
        const double a = p[static_cast<size_t>(i)], b = p[static_cast<size_t>(j)], value = a / b * scale;
        const double rel = variance(i, i) / (a * a) + variance(j, j) / (b * b) - 2.0 * variance(i, j) / (a * b);
        add({i, j}, name, value, value * value * rel, unit, about);
    };
    // Ki from the I50 (or the apparent Ki of tight binding), given the
    // assays' [S] and Km: Cheng-Prusoff.
    const bool i50 = m == ModelId::InhibitionLinear || m == ModelId::InhibitionI50 || m == ModelId::TightBinding;
    if (i50 && request.assaySubstrate > 0.0 && request.assayKm > 0.0) {
        const int k = *param_index(m, Role::HalfSat);
        const std::string name(model_def(m).params[static_cast<size_t>(k)].name);
        const double r = request.assaySubstrate / request.assayKm, k0 = p[static_cast<size_t>(k)];
        add({k}, "Ki if competitive", k0 / (1.0 + r), variance(k, k) / ((1.0 + r) * (1.0 + r)), "{x}",
            name + " / (1 + [S]/Km), Cheng-Prusoff: for a competitive inhibitor");
        add({k}, "Ki if uncompetitive", k0 / (1.0 + 1.0 / r), variance(k, k) / ((1.0 + 1.0 / r) * (1.0 + 1.0 / r)), "{x}",
            name + " / (1 + Km/[S]): for an uncompetitive inhibitor (a noncompetitive one's Ki is the " + name + ")");
    }
    switch (m) {
    case ModelId::TightBinding:
        // Half the rate is left at [I] = Ki,app + [E]t/2 (cov term: 2 * 1 * 0.5).
        add({0, 2}, "IC50", p[0] + 0.5 * p[2], variance(0, 0) + 0.25 * variance(2, 2) + variance(0, 2), "{x}",
            "Ki,app + [E]t/2: the [I] that halves the rate");
        break;
    case ModelId::PhBell:
        add({0, 1}, "pH optimum", 0.5 * (p[0] + p[1]), 0.25 * (variance(0, 0) + variance(1, 1) + 2.0 * variance(0, 1)), "",
            "(pKa1 + pKa2)/2, where the rate is highest");
        break;
    case ModelId::Inactivation:
        ratio_row("kinact/KI", 0, 1, 1.0, "", "The second-order rate constant of inactivation");
        break;
    case ModelId::ProgressCurve: {
        // The initial rate of each curve: Vmax [S]0 / (Km + [S]0), with
        // gradient (gk, gv) in (Km, Vmax).
        std::vector<double> starts(z);
        std::sort(starts.begin(), starts.end());
        starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
        for (double s0 : starts) {
            const double d = p[0] + s0, v0 = p[1] * s0 / d;
            const double gk = -p[1] * s0 / (d * d), gv = s0 / d;
            add({0, 1}, "v0 at [S]0 = " + fmt_g(s0), v0,
                gk * gk * variance(0, 0) + gv * gv * variance(1, 1) + 2.0 * gk * gv * variance(0, 1), "",
                "The initial rate, Vmax [S]0 / (Km + [S]0)");
        }
        break;
    }
    default: break;
    }

    const auto iV = param_index(m, Role::Vmax);
    if (!(e > 0.0) || !iV) return rows;
    // kcat = Vmax / [E]t, converted to per second.
    const int v = *iV;
    const double vmax = p[static_cast<size_t>(v)];
    add({v}, "kcat", vmax / e * perSecond, variance(v, v) * std::pow(perSecond / e, 2), "1/s", "Vmax / [E]t" + per);
    // kcat over each Km: the specificity constants. Not for equations whose
    // half-saturation constant is no Km (Hill's K0.5, an activator's Ka).
    const auto& def = model_def(m);
    const bool hasKm = m == ModelId::MichaelisMenten || m == ModelId::SubstrateInhibition ||
                       def.family == Family::InhibitionMechanism || def.family == Family::TwoSubstrates ||
                       m == ModelId::ProgressCurve;
    if (!hasKm) return rows;
    for (size_t k = 0; k < def.params.size(); ++k) {
        const Role r = def.params[k].role;
        if (r != Role::HalfSat && r != Role::SecondHalfSat) continue;
        const std::string km(def.params[k].name);
        ratio_row("kcat/" + km, v, static_cast<int>(k), perSecond / e,
                  // (A progress curve's Km is a concentration of P, not of its X, time.)
                  m == ModelId::ProgressCurve ? "1/s per unit of " + std::string(def.yName)
                  : r == Role::HalfSat        ? "1/s per {x}"
                                              : "1/s per unit of " + std::string(def.zName),
                  "Vmax / (" + km + " [E]t)" + per);
    }
    return rows;
}

namespace {

// The equations compared with one another.
const std::vector<std::vector<ModelId>>& rival_groups() {
    using M = ModelId;
    static const std::vector<std::vector<ModelId>> groups = {
        {M::MichaelisMenten, M::SubstrateInhibition, M::HillGt0},
        {M::Competitive, M::Uncompetitive, M::Noncompetitive, M::MixedInhibition},
        {M::PingPong, M::Sequential},
        {M::InhibitionLinear, M::TightBinding},
        {M::PhBell, M::PhAcidLimb, M::PhAlkalineLimb},
    };
    return groups;
}

// Special cases of more general equations, for the F test: (special,
// general, on the edge of the general one's range, and if so the general
// one's constant that is at the edge, and whether at its upper end).
// `param` indexes the general equation's parameters (models.cpp order).
struct Nesting {
    ModelId special, general;
    bool edge;
    int param = -1;
    bool upper = false;
};
constexpr Nesting kNestings[] = {
    {ModelId::MichaelisMenten, ModelId::SubstrateInhibition, true, 1, true},  // Ksi infinite
    {ModelId::MichaelisMenten, ModelId::HillGt0, false},                      // h = 1
    {ModelId::Competitive, ModelId::MixedInhibition, true, 2, true},          // Kiu infinite
    {ModelId::Uncompetitive, ModelId::MixedInhibition, true, 1, true},        // Kic infinite
    {ModelId::Noncompetitive, ModelId::MixedInhibition, false},               // Kic = Kiu
    {ModelId::PingPong, ModelId::Sequential, true, 0, false},                 // KiA = 0
    {ModelId::PhAcidLimb, ModelId::PhBell, true, 1, true},                    // pKa2 infinite
    {ModelId::PhAlkalineLimb, ModelId::PhBell, true, 0, false},               // pKa1 minus infinity
};

}  // namespace

std::optional<ModelId> special_case_at_bound(ModelId model, int param, bool upper) {
    for (const auto& n : kNestings)
        if (n.edge && n.general == model && n.param == param && n.upper == upper) return n.special;
    return std::nullopt;
}

std::vector<ModelId> rival_equations(ModelId model) {
    for (const auto& g : rival_groups())
        if (std::find(g.begin(), g.end(), model) != g.end()) return g;
    return {model};
}

bool EquationComparison::Row::converged() const {
    return analysis && analysis->fit.status == FitStatus::Converged && std::isfinite(analysis->fit.sse);
}

bool EquationComparison::Row::rankable() const {
    return converged() && std::isfinite(analysis->aicc);
}

EquationComparison::Ranking EquationComparison::ranking() const {
    if (rows.size() < 2 || !std::isfinite(rows[1].deltaAicc)) return Ranking::Insufficient;
    return rows[1].deltaAicc < 2.0 ? Ranking::Unclear : Ranking::Clear;
}

EquationComparison compare_equations(const AnalysisRequest& request) {
    EquationComparison out;
    // Same data, z and weighting for every rival, so their SSEs and AICcs are comparable.
    for (ModelId m : rival_equations(request.model)) {
        EquationComparison::Row row;
        row.model = m;
        AnalysisRequest r = request;
        r.model = m;
        if (m != request.model) {
            r.params = default_param_settings(m);
            r.guess = GuessMode::Automatic;
        }
        auto outcome = analyse(r);
        row.analysis = std::move(outcome.analysis);
        row.error = std::move(outcome.error);
        out.rows.push_back(std::move(row));
    }
    // An exact fit has no estimated residual variance. Ranking the
    // remaining noisy alternatives in isolation would be misleading.
    for (const auto& row : out.rows)
        if (row.converged() && row.analysis->fit.sse == 0.0) return out;
    // Extra sum of squares F test of each special case against each general
    // equation that was fitted. dfn is the difference in free constants, so a
    // constant fixed in the general equation can leave nothing (dfn <= 0) to test.
    for (auto& row : out.rows) {
        if (!row.converged() || !row.analysis->fit.identifiable) continue;
        for (const auto& n : kNestings) {
            if (n.special != row.model) continue;
            for (const auto& other : out.rows) {
                if (other.model != n.general || !other.converged() || !other.analysis->fit.identifiable) continue;
                // A restricted general model may no longer contain the special case.
                const auto defaults = default_param_settings(other.model);
                const auto& params = other.analysis->request.params;
                if (!std::equal(params.begin(), params.end(), defaults.begin(), [](const auto& p, const auto& d) {
                        return !p.fixed && p.min <= d.min && p.max >= d.max;
                    })) continue;
                const auto& s = row.analysis->fit;
                const auto& g = other.analysis->fit;
                EquationComparison::FTest t{n.general, 0.0, 1.0, s.dof - g.dof, g.dof, n.edge};
                if (t.dfn <= 0 || t.dfd <= 0 || !(g.sse > 0.0)) continue;
                // A finite bound only approximates a limit at zero or infinity.
                // Suppress the test when the larger model is materially worse.
                const double tolerance = n.edge ? 1e-4 : 1e-9;
                if (g.sse > s.sse * (1.0 + tolerance)) continue;
                t.f = std::max(0.0, (s.sse - g.sse) / t.dfn) / (g.sse / t.dfd);
                t.p = f_upper_p(t.f, t.dfn, t.dfd);
                row.tests.push_back(t);
            }
        }
    }
    std::stable_sort(out.rows.begin(), out.rows.end(), [](const auto& a, const auto& b) {
        if (a.rankable() != b.rankable()) return a.rankable();
        if (a.rankable()) return a.analysis->aicc < b.analysis->aicc;
        return a.analysis.has_value() && !b.analysis;
    });
    if (out.rows.size() < 2 || !out.rows[1].rankable()) return out;
    // Normalise weights over the comparable, converged fits only.
    double sum = 0.0;
    const double best = out.rows.front().analysis->aicc;
    for (auto& row : out.rows) {
        if (!row.rankable()) continue;
        row.deltaAicc = row.analysis->aicc - best;
        if (std::isfinite(row.deltaAicc)) sum += std::exp(-0.5 * row.deltaAicc);
    }
    for (auto& row : out.rows)
        if (std::isfinite(row.deltaAicc)) row.akaikeWeight = std::exp(-0.5 * row.deltaAicc) / sum;
    return out;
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

bool Analysis::hill_test_constrained(size_t index) const {
    if (index >= request.params.size()) return true;
    const auto& s = request.params[index];
    if (s.fixed || s.min >= 1.0 || s.max <= 1.0) return true;
    for (const auto& h : parameters_at_bounds())
        if (h.index == static_cast<int>(index)) return true;
    return false;
}

std::string Analysis::method_title() const {
    if (linear) return "LINEAR REGRESSION";
    return fit.method == Method::GaussNewton ? "GAUSS-NEWTON minimization" : "MARQUARDT-LEVENBERG minimization";
}

std::vector<std::string> Analysis::interpretation(bool rounded) const {
    std::vector<std::string> out;
    auto figure = [&](double v, int precision) { return rounded ? to_digits(v) : fmt_g(v, precision); };
    auto share = [&](double v) { return rounded ? to_digits(v) : two_decimals(v); };  // of a constant
    const ModelId m = model();
    const auto& def = model_def(m);
    const auto& p = fit.p;

    if (linear) {
        const auto& lr = *linear;
        const auto r = rounded ? format_value_sd(lr.r, lr.sdR, data_digits(*this)) : ValueText{fmt_g(lr.r), fmt_g(lr.sdR)};
        out.push_back("Correlation coeff. = " + r.value + " +/- " + r.sd);
        out.push_back("Degrees of freedom = " + std::to_string(lr.df));
        if (lr.msError == 0.0) {
            out.push_back("Exact line. Coefficient tests are unavailable with zero residual variance.");
            return out;
        }
        out.push_back(significance("The SLOPE", "0", lr.tSlopeVs0, lr.df, lr.pSlopeVs0, rounded));
        out.push_back(significance("The SLOPE", "1", lr.tSlopeVs1, lr.df, lr.pSlopeVs1, rounded));
        if (!lr.interceptFixed)
            out.push_back(significance("The INTERCEPT", "0", lr.tIntercept, lr.df, lr.pIntercept, rounded));
        out.push_back("Regression F = " + figure(lr.fRegression, 4) + " (df 1, " + std::to_string(lr.df) +
                      "), P = " + p_figure(lr.pRegression, rounded) + ".");
        if (lr.replicates && lr.dfDeviation > 0 && lr.ssPureError > 0.0) {
            out.push_back("Replicated X values: lack-of-fit F = " + figure(lr.fLackOfFit, 4) + " (df " +
                          std::to_string(lr.dfDeviation) + ", " + std::to_string(lr.dfPureError) +
                          "), P = " + p_figure(lr.pLackOfFit, rounded) + ".");
        }
        return out;
    }
    if (def.family == Family::Arrhenius || def.family == Family::PhProfile || def.family == Family::Inactivation ||
        def.family == Family::Progress)
        return out;

    const auto iK = param_index(m, Role::HalfSat);
    const auto iV = param_index(m, Role::Vmax);
    const auto iV0 = param_index(m, Role::V0);
    const auto ih = param_index(m, Role::HillCoeff);
    const bool inhibition = def.family == Family::Inhibition;
    const std::string xName(def.xName);

    // v3.51's range lines: the data's span relative to the half-saturation
    // constant and to Vmax (to v0 for inhibition, from the highest v down).
    if (iK && p[static_cast<size_t>(*iK)] != 0.0) {
        const double K = p[static_cast<size_t>(*iK)];
        out.push_back(xName + " varies from " + share(xMin / K) + " to " + share(xMax / K) +
                      " of " + std::string(def.params[static_cast<size_t>(*iK)].name) + " value.");
    }
    if (!inhibition && iV && p[static_cast<size_t>(*iV)] != 0.0) {
        const double V = p[static_cast<size_t>(*iV)];
        out.push_back("v varies from " + share(yMin / V) + " to " + share(yMax / V) + " of Vmax value.");
    } else if (inhibition && iV0 && p[static_cast<size_t>(*iV0)] != 0.0) {
        const double v0 = p[static_cast<size_t>(*iV0)];
        out.push_back("v varies from " + share(yMax / v0) + " to " + share(yMin / v0) + " of v0 value.");
    }
    if (def.family == Family::Activation && iV && iV0) {
        const double v0 = p[static_cast<size_t>(*iV0)];
        if (v0 != 0.0) out.push_back("Fold activation: " + figure(p[static_cast<size_t>(*iV)] / v0, 6));
        else out.push_back("Fold activation is undefined when v0 is zero.");
    }
    if (ih) {
        const size_t j = static_cast<size_t>(*ih);
        if (fit.fixed[j]) {
            out.push_back("The Hill coefficient was fixed, so it was not tested against 1.");
        } else if (hill_test_constrained(j)) {
            out.push_back("The Hill coefficient or its reference value is constrained by a limit. The two-sided test is unavailable.");
        } else if (fit.identifiable && std::isfinite(fit.sd[j]) && fit.sd[j] > 0.0 && fit.dof > 0) {
            // Two-tailed t test of h against 1 with the fit's residual dof.
            const double t = std::fabs(p[j] - 1.0) / fit.sd[j];
            out.push_back(significance("Hill coeff.", "1", t, fit.dof, t_two_tailed_p(t, fit.dof), rounded));
        }
    }
    return out;
}

std::vector<std::string> Analysis::residual_test_lines(bool rounded) const {
    std::vector<std::string> out;
    const auto& rt = residualTests;
    out.push_back("Sequence of residuals = " + rt.sequence);
    if (rt.positives == 0 && rt.negatives == 0) {
        out.push_back("Runs and sign tests are unavailable because all residuals are zero.");
        return out;
    }
    if (rt.positives == 0 || rt.negatives == 0) out.push_back("The runs test needs both positive and negative residuals.");
    else if (!rt.runsTestable) out.push_back("Too few data points to test sequence randomness.");
    else
        out.push_back(std::string("The sequence of residuals is ") + (rt.runsRandom ? "" : "NOT ") +
                      "random at the P < 0.05 level (" + std::to_string(rt.runs) + " runs, P = " +
                      p_figure(rt.runsP, rounded) + ").");
    out.push_back(std::string("The # of +ve and -ve residuals is ") + (rt.signsRandom ? "" : "NOT ") +
                  "random at the P < 0.05 level (" + std::to_string(rt.positives) + " +, " +
                  std::to_string(rt.negatives) + " -, P = " + p_figure(rt.signP, rounded) + ").");
    return out;
}

}  // namespace kin
