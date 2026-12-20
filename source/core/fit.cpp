#include "core/fit.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <utility>

#include "core/linalg.hpp"

namespace kin {
namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// What the solvers share: references into fit_nonlinear's arguments.
struct Problem {
    ModelId model;
    const std::vector<Point>& data;
    const std::vector<ParamSetting>& settings;
    std::vector<int> free;  // indices of the parameters being fitted
    const std::vector<double>& weights;  // empty for none
    const std::vector<double>& z;        // empty for none
    double weight(size_t i) const { return weights.empty() ? 1.0 : weights[i]; }
    double level(size_t i) const { return z.empty() ? 0.0 : z[i]; }
};

// v within parameter j's bounds (j indexes the full parameter vector).
double clamp_param(const Problem& pr, int j, double v) {
    const auto& s = pr.settings[static_cast<size_t>(j)];
    return std::clamp(v, s.min, s.max);
}

// Weighted SSE at p, or +inf if the model can't be evaluated at some point.
double sum_of_squares(const Problem& pr, const std::vector<double>& p) {
    double sse = 0.0;
    for (size_t i = 0; i < pr.data.size(); ++i) {
        const double r = pr.data[i].y - evaluate(pr.model, pr.data[i].x, pr.level(i), p);
        if (!std::isfinite(r)) return INFINITY;
        sse += pr.weight(i) * r * r;
    }
    return sse;
}

// Normal equations over the free parameters: A = J'WJ, g = J'Wr, with
// r = y - f(p) and W the weights. Returns the sum of squares, or +inf if the
// model or any derivative (fixed parameters' too) can't be evaluated; A and g
// are then left half built (lower triangle only), so callers must check.
double normal_equations(const Problem& pr, const std::vector<double>& p, Matrix& a,
                        std::vector<double>& g) {
    const int m = static_cast<int>(pr.free.size());
    a = Matrix(m, m);
    g.assign(static_cast<size_t>(m), 0.0);
    std::vector<double> d(p.size());
    double sse = 0.0;
    for (size_t i = 0; i < pr.data.size(); ++i) {
        const auto& pt = pr.data[i];
        const double w = pr.weight(i);
        const double r = pt.y - evaluate(pr.model, pt.x, pr.level(i), p);
        if (!std::isfinite(r) || !gradient(pr.model, pt.x, pr.level(i), p, d)) return INFINITY;
        for (int j = 0; j < m; ++j) {
            const double dj = d[static_cast<size_t>(pr.free[static_cast<size_t>(j)])];
            g[static_cast<size_t>(j)] += w * r * dj;
            for (int k = 0; k <= j; ++k)
                a(j, k) += w * dj * d[static_cast<size_t>(pr.free[static_cast<size_t>(k)])];
        }
        sse += w * r * r;
    }
    for (int j = 0; j < m; ++j)
        for (int k = 0; k < j; ++k) a(k, j) = a(j, k);
    return sse;
}

// Scale factors that give A a unit diagonal (1 where a parameter has no
// effect, so its zero row is left alone).
std::vector<double> unit_diagonal_scale(const Matrix& a) {
    std::vector<double> d(static_cast<size_t>(a.rows()));
    for (int j = 0; j < a.rows(); ++j) d[static_cast<size_t>(j)] = a(j, j) > 0.0 ? std::sqrt(a(j, j)) : 1.0;
    return d;
}

bool finite_diagonal(const Matrix& a) {
    for (int j = 0; j < a.rows(); ++j)
        if (!std::isfinite(a(j, j))) return false;
    return true;
}

// D^-1 A D^-1 with D = diag(d).
Matrix scaled(const Matrix& a, const std::vector<double>& d) {
    Matrix s(a.rows(), a.cols());
    for (int j = 0; j < a.rows(); ++j)
        for (int k = 0; k < a.cols(); ++k)
            s(j, k) = a(j, k) / (d[static_cast<size_t>(j)] * d[static_cast<size_t>(k)]);
    return s;
}

// Solves (A + lambda diag(A)) x = g after scaling A to a unit diagonal, which
// is Marquardt's own formulation. Without the scaling, parameters in very
// different units (Km = 1e-4 M with Vmax = 1e4) give pivots about 1e16
// apart and the system looks singular. A parameter with no effect (zero
// diagonal) gets lambda itself on the diagonal, so Gauss-Newton (lambda 0)
// still reports it as singular. Solves for y = D x, then x = y / d.
bool solve_scaled(const Matrix& a, const std::vector<double>& g, double lambda, std::vector<double>& x) {
    if (!finite_diagonal(a)) return false;  // J'J overflowed: not representable
    const auto d = unit_diagonal_scale(a);
    Matrix s = scaled(a, d);
    for (int j = 0; j < a.rows(); ++j) s(j, j) = a(j, j) > 0.0 ? 1.0 + lambda : lambda;
    x.resize(g.size());
    for (size_t j = 0; j < g.size(); ++j) x[j] = g[j] / d[j];
    if (!solve(s, x)) return false;
    for (size_t j = 0; j < x.size(); ++j) x[j] /= d[j];
    return true;
}

// The step for the free parameters. A parameter at one of its bounds whose
// step would push it further out is held there, and the step is solved again
// for the others. v3.51 clamped the whole step instead, which stalls short
// of the constrained minimum when the parameters are correlated (for
// example a Hill coefficient held at h = 1 while Km and Vmax still move).
// A change to one bound can reverse the direction at another. Check the
// reduced gradient before accepting the held set, including an empty step.
bool constrained_step(const Problem& pr, const std::vector<double>& p, const Matrix& a,
                      const std::vector<double>& g, double lambda, std::vector<double>& delta) {
    const int m = a.rows();
    std::vector<bool> held(static_cast<size_t>(m), false);
    auto outward = [&](int j, double step) {
        const auto u = static_cast<size_t>(pr.free[static_cast<size_t>(j)]);
        const auto& s = pr.settings[u];
        return (p[u] <= s.min && step < 0) || (p[u] >= s.max && step > 0);
    };
    // Guard against cycling for degenerate systems. The damped solver
    // can retry with a larger damping factor if the subproblem fails.
    for (int pass = 0; pass <= 2 * m * m; ++pass) {
        std::vector<int> moving;
        for (int j = 0; j < m; ++j)
            if (!held[static_cast<size_t>(j)]) moving.push_back(j);
        delta.assign(static_cast<size_t>(m), 0.0);
        const int k = static_cast<int>(moving.size());
        Matrix sub(k, k);
        std::vector<double> sg(static_cast<size_t>(k)), x;
        for (int i = 0; i < k; ++i) {
            sg[static_cast<size_t>(i)] = g[static_cast<size_t>(moving[static_cast<size_t>(i)])];
            for (int l = 0; l < k; ++l) sub(i, l) = a(moving[static_cast<size_t>(i)], moving[static_cast<size_t>(l)]);
        }
        if (k && !solve_scaled(sub, sg, lambda, x)) break;
        bool changed = false;
        for (int i = 0; i < k; ++i) {
            const int j = moving[static_cast<size_t>(i)];
            const double step = x[static_cast<size_t>(i)];
            delta[static_cast<size_t>(j)] = step;
            if (outward(j, step)) {
                held[static_cast<size_t>(j)] = true;
                changed = true;
            }
        }
        if (changed) continue;
        for (int j = 0; j < m; ++j) {
            const auto u = static_cast<size_t>(j);
            if (!held[u]) continue;
            double reduced = g[u];
            for (int l : moving) reduced -= a(j, l) * delta[static_cast<size_t>(l)];
            if (reduced != 0 && !outward(j, reduced)) {
                held[u] = false;
                changed = true;
                break;
            }
        }
        if (!changed) return true;
    }
    return false;
}

// Check the potential improvement along each feasible coordinate. Scale
// by the derivative norm so a change of units does not change the test.
bool stationary(const Problem& pr, const std::vector<double>& p, const Matrix& a,
                const std::vector<double>& g, double sse) {
    for (size_t j = 0; j < pr.free.size(); ++j) {
        const auto u = static_cast<size_t>(pr.free[j]);
        const auto& s = pr.settings[u];
        if ((p[u] <= s.min && g[j] <= 0) || (p[u] >= s.max && g[j] >= 0)) continue;
        const double norm = std::sqrt(a(static_cast<int>(j), static_cast<int>(j)));
        if (std::fabs(g[j]) > 1e-5 * norm * std::sqrt(sse)) {
            // At an exact fit the residual itself can be rounding noise.
            double scale = 0.0;
            for (size_t i = 0; i < pr.data.size(); ++i)
                scale = std::max(scale, std::sqrt(pr.weight(i)) * std::fabs(pr.data[i].y));
            return std::sqrt(sse) <= 8 * std::numeric_limits<double>::epsilon() * scale * std::sqrt(pr.data.size());
        }
    }
    return true;
}

void finish_stalled_step(FitResult& res, bool atMinimum) {
    res.status = atMinimum ? FitStatus::Converged : FitStatus::NoImprovement;
    res.message = atMinimum ? "Run has converged." : "The solver stalled before reaching a constrained minimum.";
}

// Recompute the SSE and covariance for all free parameters, including
// those at a limit, at the final estimates even after a failed solve.
void finish(const Problem& pr, FitResult& res) {
    const int m = static_cast<int>(pr.free.size());
    res.n = static_cast<int>(pr.data.size());
    res.nFree = m;
    res.dof = res.n - m;
    res.sd.assign(res.p.size(), 0.0);

    Matrix a;
    std::vector<double> g;
    res.sse = m == 0 ? sum_of_squares(pr, res.p) : normal_equations(pr, res.p, a, g);
    const double s2 = (res.dof > 0 && std::isfinite(res.sse)) ? res.sse / res.dof : kNaN;
    res.stdDev = std::sqrt(s2);

    // Invert with A scaled to a unit diagonal (see solve_scaled), then undo
    // the scaling.
    Matrix inv;
    const auto d = unit_diagonal_scale(a);
    const bool invertible = m > 0 && std::isfinite(res.sse) && finite_diagonal(a) && invert(scaled(a, d), inv);
    res.identifiable = m == 0 || invertible;
    if (invertible)
        for (int j = 0; j < m; ++j)
            for (int k = 0; k < m; ++k) inv(j, k) /= d[static_cast<size_t>(j)] * d[static_cast<size_t>(k)];
    for (int j = 0; j < m; ++j) {
        const size_t idx = static_cast<size_t>(pr.free[static_cast<size_t>(j)]);
        const double var = invertible ? inv(j, j) * s2 : kNaN;
        res.sd[idx] = (var >= 0.0) ? std::sqrt(var) : kNaN;
    }
    // The covariances, over all the parameters (0 for fixed ones).
    const int np = static_cast<int>(res.p.size());
    res.cov = Matrix(np, np);
    for (int j = 0; j < m; ++j)
        for (int k = 0; k < m; ++k)
            res.cov(pr.free[static_cast<size_t>(j)], pr.free[static_cast<size_t>(k)]) = invertible ? inv(j, k) * s2 : kNaN;
}

void record(FitResult& res, int it, double sse, double lambda, bool accepted,
            const std::vector<double>& p) {
    res.history.push_back({it, sse, lambda, accepted, p});
}

// Marquardt-Levenberg. Differs from v3.51 in its stopping rule: the original
// stopped after two steps that changed chi-square by less than an absolute
// 0.1 and had no iteration limit; this uses a relative change (or negligible
// parameter steps) and a limit.
void marquardt(const Problem& pr, FitResult& res, int maxIter) {
    constexpr double kRelTol = 1e-10;
    constexpr double kStepTol = 1e-10;
    const int m = static_cast<int>(pr.free.size());

    std::vector<double> p = res.p;
    Matrix a;
    std::vector<double> g;
    double sse = normal_equations(pr, p, a, g);
    if (!std::isfinite(sse)) {
        res.status = FitStatus::Failed;
        res.message = "The equation cannot be evaluated at the initial estimates.";
        return;
    }
    record(res, 0, sse, 0.0, true, p);

    // lambda falls tenfold after each accepted step and rises tenfold after
    // each rejected one; `small` counts consecutive accepted negligible steps.
    // Rejected iterations count towards maxIter.
    double lambda = 1e-3;
    int small = 0;
    int it = 0;
    res.status = FitStatus::MaxIterations;
    while (it < maxIter) {
        ++it;
        std::vector<double> delta;
        if (!constrained_step(pr, p, a, g, lambda, delta)) {
            // Singular even with this damping: damp more.
            lambda *= 10.0;
            record(res, it, sse, lambda, false, p);
            if (lambda > 1e12) {
                res.status = FitStatus::Failed;
                res.message = "The normal equations are singular: the parameters cannot be estimated from these data.";
                break;
            }
            continue;
        }
        // The trial point, clamped into the bounds; maxRelStep is the largest
        // relative move it actually makes.
        std::vector<double> trial = p;
        double maxRelStep = 0.0;
        for (int j = 0; j < m; ++j) {
            const int idx = pr.free[static_cast<size_t>(j)];
            const size_t u = static_cast<size_t>(idx);
            trial[u] = clamp_param(pr, idx, p[u] + delta[static_cast<size_t>(j)]);
            maxRelStep = std::max(maxRelStep, std::fabs(trial[u] - p[u]) / (std::fabs(p[u]) + 1e-30));
        }
        const double sseTry = sum_of_squares(pr, trial);
        if (sseTry < sse) {
            // Downhill: accept, and converge after two negligible steps in a row.
            const double relDecrease = (sse - sseTry) / std::max(sse, 1e-300);
            p = trial;
            sse = normal_equations(pr, p, a, g);
            if (!std::isfinite(sse)) {
                // The value is finite here but a derivative is not: every later
                // trial would look downhill from an infinite SSE.
                res.status = FitStatus::Failed;
                res.message = "The equation's derivatives cannot be evaluated at these estimates.";
                break;
            }
            lambda = std::max(lambda * 0.1, 1e-15);
            record(res, it, sse, lambda, true, p);
            if (relDecrease < kRelTol || maxRelStep < kStepTol) ++small;
            else small = 0;
            if (sse == 0.0 || (small >= 2 && stationary(pr, p, a, g, sse))) {
                res.status = FitStatus::Converged;
                break;
            }
        } else {
            lambda *= 10.0;
            record(res, it, sse, lambda, false, p);
            if (maxRelStep == 0.0 || lambda > 1e10) {
                finish_stalled_step(res, stationary(pr, p, a, g, sse));
                break;
            }
        }
    }
    res.iterations = it;
    res.p = p;
    if (res.status == FitStatus::Converged) res.message = "Run has converged.";
    else if (res.status == FitStatus::MaxIterations)
        res.message = "Maximum of " + std::to_string(maxIter) + " iterations reached before convergence.";
}

// Gauss-Newton with step halving (MATHF.CPP gnmatrix / solve_gn). Fixes from
// v3.51: the bound clamp is applied to the parameter being moved (it was
// applied to the wrong index when fixing a parameter reordered the list), the
// convergence test is applied per parameter, the reported count is the
// number of iterations (not the line-search count of the last one), and the
// covariance is evaluated at the final estimates.
void gauss_newton(const Problem& pr, FitResult& res, int maxIter) {
    constexpr double kEps = 1e-5;
    constexpr double kTau = 1e-3;
    constexpr int kMaxHalvings = 21;
    const int m = static_cast<int>(pr.free.size());

    // The normal equations are rebuilt (and checked) at the top of each
    // iteration, so only the SSE is needed here.
    std::vector<double> p = res.p;
    double sse = sum_of_squares(pr, p);
    if (!std::isfinite(sse)) {
        res.status = FitStatus::Failed;
        res.message = "The equation cannot be evaluated at the initial estimates.";
        return;
    }
    record(res, 0, sse, 0.0, true, p);

    int it = 0;
    res.status = FitStatus::MaxIterations;
    while (it < maxIter) {
        ++it;
        Matrix a;
        std::vector<double> g, delta;
        if (!std::isfinite(normal_equations(pr, p, a, g)) || !constrained_step(pr, p, a, g, 0.0, delta)) {
            res.status = FitStatus::Failed;
            res.message = "The normal equations are singular: the parameters cannot be estimated from these data.";
            break;
        }
        if (std::all_of(delta.begin(), delta.end(), [](double v) { return v == 0.0; })) {
            record(res, it, sse, 0.0, false, p);
            finish_stalled_step(res, stationary(pr, p, a, g, sse));
            break;
        }
        // Line search: the full step, then halved up to 20 times (to 2^-20).
        double step = 1.0;
        bool improved = false;
        std::vector<double> trial = p;
        double sseTry = sse;
        for (int c = 0; c < kMaxHalvings; ++c) {
            for (int j = 0; j < m; ++j) {
                const int idx = pr.free[static_cast<size_t>(j)];
                const size_t u = static_cast<size_t>(idx);
                trial[u] = clamp_param(pr, idx, p[u] + step * delta[static_cast<size_t>(j)]);
            }
            sseTry = sum_of_squares(pr, trial);
            if (sseTry < sse) {
                improved = true;
                break;
            }
            step *= 0.5;
        }
        if (!improved) {
            record(res, it, sse, step, false, p);
            res.status = FitStatus::NoImprovement;
            res.message = "Local minimum found: no step reduced the sum of squares further.";
            break;
        }
        // Converged when the SSE change (phi2) and every parameter's move
        // (phi1) are within kEps relative, with kTau as an absolute floor; the
        // moves are those of the accepted, possibly halved, step. (v3.51's
        // test. The floor is loose for values far below 1, but the steps
        // shrink quadratically near the minimum, so the result is the same:
        // see the test fit_small_units.)
        const double phi2 = std::fabs(sse - sseTry) - kEps * (sse + kTau);
        double phi1 = -INFINITY;
        for (int j = 0; j < m; ++j) {
            const size_t u = static_cast<size_t>(pr.free[static_cast<size_t>(j)]);
            phi1 = std::max(phi1, std::fabs(trial[u] - p[u]) - kEps * (std::fabs(trial[u]) + kTau));
        }
        p = trial;
        sse = sseTry;
        record(res, it, sse, step, true, p);
        if (phi1 < 0.0 && phi2 < 0.0 && std::isfinite(normal_equations(pr, p, a, g)) &&
            stationary(pr, p, a, g, sse)) {
            res.status = FitStatus::Converged;
            res.message = "Run has converged.";
            break;
        }
    }
    res.iterations = it;
    res.p = p;
    if (res.status == FitStatus::MaxIterations)
        res.message = "Maximum of " + std::to_string(maxIter) + " iterations reached before convergence.";
}

}  // namespace

const char* weighting_name(Weighting w) {
    switch (w) {
    case Weighting::None: return "none";
    case Weighting::InverseY: return "1/Y";
    case Weighting::InverseY2: return "1/Y^2";
    case Weighting::ReplicateSd: return "1/SD^2";
    }
    return "none";  // GCOV_EXCL_LINE: every weighting is handled above
}

std::vector<double> point_weights(std::span<const Point> data, Weighting w, std::string* error,
                                  std::span<const double> z) {
    std::vector<double> out(data.size(), 1.0);
    auto fail = [&](const char* why) {
        if (error) *error = why;
        return std::vector<double>{};
    };
    if (w == Weighting::None || data.empty()) return out;
    if (w == Weighting::InverseY || w == Weighting::InverseY2) {
        for (size_t i = 0; i < data.size(); ++i) {
            const double y = std::fabs(data[i].y);
            if (y == 0.0) return fail("A value of 0 can't be weighted by 1/Y: remove it, or choose other weights.");
            out[i] = w == Weighting::InverseY ? 1.0 / y : 1.0 / (y * y);
        }
    } else {
        // Replicates: the points with exactly the same x (and z). Each group's
        // weight is 1 / its sample variance.
        auto key = [&](size_t i) { return std::pair(data[i].x, i < z.size() ? z[i] : 0.0); };
        std::map<std::pair<double, double>, std::vector<double>> groups;
        for (size_t i = 0; i < data.size(); ++i) groups[key(i)].push_back(data[i].y);
        std::map<std::pair<double, double>, double> weight;
        for (const auto& [where, ys] : groups) {
            if (ys.size() < 2) return fail("Weights 1/SD^2 need at least two replicates at every X.");
            // Work in offsets so identical readings have exactly zero scatter,
            // even when division by the replicate count rounds the mean.
            const double origin = ys.front();
            double mean = 0.0, ss = 0.0;
            for (double y : ys) mean += y - origin;
            mean /= static_cast<double>(ys.size());
            for (double y : ys) {
                const double deviation = (y - origin) - mean;
                ss += deviation * deviation;
            }
            if (ss <= 0.0) return fail("Some replicates are identical, so they have no SD to weight by.");
            weight[where] = static_cast<double>(ys.size() - 1) / ss;
        }
        for (size_t i = 0; i < data.size(); ++i) out[i] = weight[key(i)];
    }
    // Scale to a mean of 1.
    double sum = 0.0;
    constexpr auto rangeError = "Weights are outside the numeric range. Rescale Y or choose other weights.";
    for (double v : out) {
        if (!(v > 0.0) || !std::isfinite(v)) return fail(rangeError);
        sum += v;
    }
    if (!std::isfinite(sum)) {
        const double largest = *std::max_element(out.begin(), out.end());
        sum = 0.0;
        for (double& v : out) sum += (v /= largest);
    }
    const double mean = sum / static_cast<double>(out.size());
    for (double& v : out) {
        v /= mean;
        if (!(v > 0.0) || !std::isfinite(v)) return fail(rangeError);
    }
    return out;
}

std::vector<ParamSetting> default_param_settings(ModelId id) {
    std::vector<ParamSetting> out;
    for (const auto& def : model_def(id).params) {
        ParamSetting s;
        s.min = def.min;
        s.max = def.max;
        s.value = (def.role == Role::HillCoeff) ? 1.0 : 0.0;
        // Tight binding's [E]t is known, not fitted: the enzyme's
        // concentration given under the equation, unless set here.
        s.fixed = def.role == Role::EnzymeConc;
        out.push_back(s);
    }
    return out;
}

FitResult fit_nonlinear(ModelId model, const std::vector<Point>& data,
                        const std::vector<double>& start,
                        const std::vector<ParamSetting>& settings, const SolverOptions& options) {
    FitResult res;
    res.method = options.method;
    res.fixed.resize(settings.size());
    Problem pr{model, data, settings, {}, options.weights, options.z};
    for (size_t j = 0; j < settings.size(); ++j) {
        res.fixed[j] = settings[j].fixed;
        if (!settings[j].fixed) pr.free.push_back(static_cast<int>(j));
    }
    // Free parameters start inside their bounds; fixed ones keep their value,
    // even outside them.
    res.initial = start;
    res.p = start;
    for (int idx : pr.free) res.p[static_cast<size_t>(idx)] = clamp_param(pr, idx, res.p[static_cast<size_t>(idx)]);

    if (pr.free.empty()) {
        res.status = FitStatus::Converged;
        res.message = "All parameters are fixed; nothing to fit.";
    } else {
        int maxIter = options.maxIterations;
        if (maxIter <= 0) maxIter = (options.method == Method::Marquardt) ? 200 : 30;
        if (options.method == Method::Marquardt) marquardt(pr, res, maxIter);
        else gauss_newton(pr, res, maxIter);
    }
    finish(pr, res);
    if (res.status == FitStatus::Converged && !std::isfinite(res.sse)) {
        res.status = FitStatus::Failed;
        res.message = "The fitted equation gives an undefined prediction or nonfinite sum of squares. Check the parameter values and data.";
    }
    return res;
}

FitResult fit_statistics(ModelId model, const std::vector<Point>& data, const std::vector<double>& p,
                         const std::vector<bool>& fixed, const SolverOptions& options) {
    FitResult res;
    res.method = options.method;
    res.initial = p;
    res.p = p;
    res.fixed = fixed;
    res.fixed.resize(p.size(), false);
    const std::vector<ParamSetting> settings(p.size());  // the bounds, which finish() doesn't use
    Problem pr{model, data, settings, {}, options.weights, options.z};
    for (size_t j = 0; j < p.size(); ++j)
        if (!res.fixed[j]) pr.free.push_back(static_cast<int>(j));
    finish(pr, res);
    return res;
}

}  // namespace kin
