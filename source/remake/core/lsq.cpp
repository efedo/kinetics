#include "core/lsq.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "core/autodiff.hpp"

namespace kin {

double wright_omega(double u) {
    if (u < -40.0) return std::exp(u);  // w = e^(u - w), and w is negligible
    // Newton's method on f(w) = w + ln w - u, which is concave, so it climbs
    // to the root from the left.
    double w = u > 1.0 ? u - std::log(u) : std::exp(u - 1.0);
    for (int k = 0; k < 60; ++k) {
        const double step = (w + std::log(w) - u) * w / (1.0 + w);
        const double next = w - step;
        w = next > 0.0 ? next : w * 0.5;
        if (std::fabs(step) <= 1e-16 * w) break;
    }
    return w;
}

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

double weight_of(const LsqProblem& pr, int i) { return pr.weight.empty() ? 1.0 : pr.weight[static_cast<size_t>(i)]; }

// J'WJ, J'Wr and the weighted sum of squares at p; +inf if the equation
// can't be evaluated there.
double normal_equations(const LsqProblem& pr, const std::vector<double>& p, Matrix& a, std::vector<double>& g) {
    const int m = static_cast<int>(p.size());
    a = Matrix(m, m);
    g.assign(p.size(), 0.0);
    std::vector<double> d(p.size());
    double sse = 0.0;
    for (int i = 0; i < pr.points; ++i) {
        double f = 0.0;
        if (!pr.predict(i, p, f, d)) return INFINITY;
        const double w = weight_of(pr, i);
        const double r = pr.y[static_cast<size_t>(i)] - f;
        for (int j = 0; j < m; ++j) {
            const double dj = d[static_cast<size_t>(j)] * w;
            g[static_cast<size_t>(j)] += dj * r;
            for (int k = 0; k <= j; ++k) a(j, k) += dj * d[static_cast<size_t>(k)];
        }
        sse += w * r * r;
    }
    for (int j = 0; j < m; ++j)
        for (int k = 0; k < j; ++k) a(k, j) = a(j, k);
    return std::isfinite(sse) ? sse : INFINITY;
}

// The free subset of a, scaled to a unit diagonal and inverted, unscaled.
bool invert_subset(const Matrix& a, const std::vector<int>& idx, double lambda, Matrix& out) {
    const int k = static_cast<int>(idx.size());
    std::vector<double> d(idx.size());
    Matrix s(k, k);
    for (int i = 0; i < k; ++i) {
        const double v = a(idx[static_cast<size_t>(i)], idx[static_cast<size_t>(i)]);
        if (!std::isfinite(v)) return false;
        d[static_cast<size_t>(i)] = v > 0.0 ? std::sqrt(v) : 1.0;
    }
    for (int i = 0; i < k; ++i)
        for (int j = 0; j < k; ++j)
            s(i, j) = a(idx[static_cast<size_t>(i)], idx[static_cast<size_t>(j)]) /
                          (d[static_cast<size_t>(i)] * d[static_cast<size_t>(j)]) +
                      (i == j ? lambda : 0.0);
    Matrix inv;
    if (!invert(s, inv)) return false;
    out = Matrix(k, k);
    for (int i = 0; i < k; ++i)
        for (int j = 0; j < k; ++j) out(i, j) = inv(i, j) / (d[static_cast<size_t>(i)] * d[static_cast<size_t>(j)]);
    return true;
}

}  // namespace

LsqResult lsq_fit(const LsqProblem& pr, std::vector<double> p) {
    LsqResult res;
    const int m = static_cast<int>(p.size());
    for (size_t j = 0; j < p.size(); ++j) p[j] = std::clamp(p[j], pr.lower[j], pr.upper[j]);
    Matrix a;
    std::vector<double> g;
    double sse = normal_equations(pr, p, a, g);
    res.n = pr.points;
    if (!std::isfinite(sse)) {
        res.message = "The equation cannot be evaluated at the initial estimates.";
        res.p = p;
        res.sd.assign(p.size(), kNaN);
        res.atBound.assign(p.size(), false);
        res.wsse = INFINITY;
        return res;
    }
    double lambda = 1e-3;
    int small = 0;
    constexpr int kMaxIter = 300;
    while (res.iterations < kMaxIter) {
        ++res.iterations;
        // The step; a parameter at a bound it would push past is held there.
        std::vector<double> delta(p.size(), 0.0);
        std::vector<bool> held(p.size(), false);
        bool ok = false, pinned = false;
        for (;;) {
            std::vector<int> moving;
            for (int j = 0; j < m; ++j)
                if (!held[static_cast<size_t>(j)]) moving.push_back(j);
            std::fill(delta.begin(), delta.end(), 0.0);
            if (moving.empty()) {
                pinned = true;
                break;
            }
            Matrix inv;
            if (!invert_subset(a, moving, lambda, inv)) break;
            bool more = false;
            for (size_t i = 0; i < moving.size(); ++i) {
                double s = 0.0;
                for (size_t l = 0; l < moving.size(); ++l)
                    s += inv(static_cast<int>(i), static_cast<int>(l)) * g[static_cast<size_t>(moving[l])];
                const size_t j = static_cast<size_t>(moving[i]);
                delta[j] = s;
                if ((p[j] <= pr.lower[j] && s < 0.0) || (p[j] >= pr.upper[j] && s > 0.0)) {
                    held[j] = true;
                    more = true;
                }
            }
            if (!more) {
                ok = true;
                break;
            }
        }
        if (pinned) {
            res.converged = true;  // every parameter is held at a bound
            break;
        }
        if (!ok) {
            // The equations are singular at this lambda: a more cautious step.
            lambda *= 10.0;
            if (lambda > 1e12) break;
            continue;
        }
        std::vector<double> trial = p;
        double maxRel = 0.0;
        for (size_t j = 0; j < p.size(); ++j) {
            trial[j] = std::clamp(p[j] + delta[j], pr.lower[j], pr.upper[j]);
            maxRel = std::max(maxRel, std::fabs(trial[j] - p[j]) / (std::fabs(p[j]) + 1e-30));
        }
        Matrix at;
        std::vector<double> gt;
        const double tryS = normal_equations(pr, trial, at, gt);
        if (tryS < sse) {
            const double drop = (sse - tryS) / std::max(sse, 1e-300);
            p = trial;
            a = at;
            g = gt;
            sse = tryS;
            lambda = std::max(lambda * 0.1, 1e-15);
            small = (drop < 1e-15 || maxRel < 1e-12) ? small + 1 : 0;
            if (small >= 2 || sse == 0.0) {
                res.converged = true;
                break;
            }
        } else {
            lambda *= 10.0;
            if (maxRel == 0.0 || lambda > 1e10) {
                res.converged = true;  // no step improves the fit: at the minimum
                break;
            }
        }
    }
    res.p = p;
    res.wsse = sse;

    // Covariance, over the parameters not at a bound. (All of them count as
    // fitted, so a parameter the data push to its bound still costs a degree
    // of freedom.)
    res.atBound.assign(p.size(), false);
    std::vector<int> free;
    for (int j = 0; j < m; ++j) {
        const size_t u = static_cast<size_t>(j);
        const bool bound = p[u] <= pr.lower[u] || p[u] >= pr.upper[u];
        res.atBound[u] = bound;
        if (!bound) free.push_back(j);
    }
    res.nFree = m;
    res.dof = res.n - res.nFree;
    res.sd.assign(p.size(), kNaN);
    res.cov = Matrix(m, m);
    const double s2 = res.dof > 0 ? sse / res.dof : kNaN;
    Matrix inv;
    if (!free.empty() && invert_subset(a, free, 0.0, inv)) {
        for (size_t i = 0; i < free.size(); ++i)
            for (size_t k = 0; k < free.size(); ++k)
                res.cov(free[i], free[k]) = inv(static_cast<int>(i), static_cast<int>(k)) * s2;
        for (int j : free) {
            const double var = res.cov(j, j);
            res.sd[static_cast<size_t>(j)] = var >= 0.0 ? std::sqrt(var) : kNaN;
        }
    }
    if (res.message.empty())
        res.message = res.converged ? "Run has converged." : "No convergence within the iteration limit.";
    return res;
}

bool linear_lsq(const std::vector<std::vector<double>>& rows, const std::vector<double>& y,
                const std::vector<double>& weight, std::vector<double>& b) {
    if (rows.empty()) return false;
    const int m = static_cast<int>(rows.front().size());
    // Scaled columns, for the same reason as above.
    std::vector<double> d(static_cast<size_t>(m), 0.0);
    for (size_t i = 0; i < rows.size(); ++i)
        for (int j = 0; j < m; ++j) {
            const double v = rows[i][static_cast<size_t>(j)];
            d[static_cast<size_t>(j)] += weight[i] * v * v;
        }
    for (double& v : d) v = v > 0.0 ? std::sqrt(v) : 1.0;
    Matrix a(m, m);
    std::vector<double> rhs(static_cast<size_t>(m), 0.0);
    for (size_t i = 0; i < rows.size(); ++i)
        for (int j = 0; j < m; ++j) {
            const double xj = rows[i][static_cast<size_t>(j)] / d[static_cast<size_t>(j)];
            rhs[static_cast<size_t>(j)] += weight[i] * xj * y[i];
            for (int k = 0; k < m; ++k) a(j, k) += weight[i] * xj * rows[i][static_cast<size_t>(k)] / d[static_cast<size_t>(k)];
        }
    if (!solve(a, rhs)) return false;
    b.resize(static_cast<size_t>(m));
    for (int j = 0; j < m; ++j) b[static_cast<size_t>(j)] = rhs[static_cast<size_t>(j)] / d[static_cast<size_t>(j)];
    return true;
}

}  // namespace kin
