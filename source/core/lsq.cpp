#include "core/lsq.hpp"

#include <cmath>

#include "core/autodiff.hpp"

namespace kin {

double wright_omega(double u) {
    if (u < -40.0) return std::exp(u);  // w = e^(u - w), and w is negligible
    // Newton's method on f(w) = w + ln w - u, which is concave, so it climbs
    // to the root from the left. Both starting points are below the root
    // (f < 0 there); the halving guards against a step to w <= 0 all the same.
    double w = u > 1.0 ? u - std::log(u) : std::exp(u - 1.0);
    for (int k = 0; k < 60; ++k) {
        const double step = (w + std::log(w) - u) * w / (1.0 + w);
        const double next = w - step;
        w = next > 0.0 ? next : w * 0.5;
        if (std::fabs(step) <= 1e-16 * w) break;
    }
    return w;
}

bool linear_lsq(const std::vector<std::vector<double>>& rows, const std::vector<double>& y,
                const std::vector<double>& weight, std::vector<double>& b) {
    if (rows.empty()) return false;
    const int m = static_cast<int>(rows.front().size());
    // Columns scaled to unit length, so that their sizes do not matter.
    std::vector<double> d(static_cast<size_t>(m), 0.0);
    for (size_t i = 0; i < rows.size(); ++i)
        for (int j = 0; j < m; ++j) {
            const double v = rows[i][static_cast<size_t>(j)];
            d[static_cast<size_t>(j)] += weight[i] * v * v;
        }
    for (double& v : d) v = v > 0.0 ? std::sqrt(v) : 1.0;
    // Normal equations of the scaled columns, X'WX c = X'Wy, then b = c / d.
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
