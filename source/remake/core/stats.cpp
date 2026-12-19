#include "core/stats.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace kin {
namespace {

// Continued fraction for the incomplete beta function (modified Lentz, as
// Numerical Recipes' betacf); converges fast for x < (a + 1)/(a + b + 2).
double beta_cf(double a, double b, double x) {
    constexpr int kMaxIter = 300;
    constexpr double kEps = 3e-16;
    constexpr double kFpMin = 1e-300;
    const double qab = a + b, qap = a + 1.0, qam = a - 1.0;
    double c = 1.0;
    double d = 1.0 - qab * x / qap;
    if (std::fabs(d) < kFpMin) d = kFpMin;
    d = 1.0 / d;
    double h = d;
    for (int m = 1; m <= kMaxIter; ++m) {
        const int m2 = 2 * m;
        double aa = m * (b - m) * x / ((qam + m2) * (a + m2));
        d = 1.0 + aa * d;
        if (std::fabs(d) < kFpMin) d = kFpMin;
        c = 1.0 + aa / c;
        if (std::fabs(c) < kFpMin) c = kFpMin;
        d = 1.0 / d;
        h *= d * c;
        aa = -(a + m) * (qab + m) * x / ((a + m2) * (qap + m2));
        d = 1.0 + aa * d;
        if (std::fabs(d) < kFpMin) d = kFpMin;
        c = 1.0 + aa / c;
        if (std::fabs(c) < kFpMin) c = kFpMin;
        d = 1.0 / d;
        const double del = d * c;
        h *= del;
        if (std::fabs(del - 1.0) < kEps) break;
    }
    return h;
}

struct Group {
    double x;
    double meanY;
    int count;
};

// Each run of equal x in data sorted by x, with its mean y and count.
std::vector<Group> group_by_x(std::span<const Point> sorted) {
    std::vector<Group> out;
    for (size_t i = 0; i < sorted.size();) {
        size_t j = i;
        double sum = 0.0;
        while (j < sorted.size() && sorted[j].x == sorted[i].x) sum += sorted[j++].y;
        const int n = static_cast<int>(j - i);
        out.push_back({sorted[i].x, sum / n, n});
        i = j;
    }
    return out;
}

std::vector<Point> sorted_copy(std::span<const Point> data) {
    std::vector<Point> v(data.begin(), data.end());
    std::sort(v.begin(), v.end(), [](const Point& a, const Point& b) {
        return a.x < b.x || (a.x == b.x && a.y < b.y);
    });
    return v;
}

// Regression F. With no residual variance the line is exact: F is infinite
// if it explains anything, and 0 (P = 1) if Y is constant.
double regression_f(const LinearRegression& lr) {
    if (lr.msError > 0.0) return lr.ssRegression / lr.msError;
    return lr.ssRegression > 0.0 ? INFINITY : 0.0;
}

void fill_t_tests(LinearRegression& lr) {
    // With a zero SD the estimate is exact: a non-zero difference is as
    // significant as it gets, but a difference of exactly 0 is no evidence
    // at all (0/0), so t = 0 and P = 1.
    // A NaN SD (no residual variance estimate) gives a NaN t, so P = 1.
    auto t = [](double num, double sd) {
        if (std::isnan(sd)) return std::numeric_limits<double>::quiet_NaN();
        return sd > 0.0 ? std::fabs(num) / sd : (num != 0.0 ? 1e6 : 0.0);
    };
    lr.tSlopeVs0 = t(lr.slope, lr.sdSlope);
    lr.tSlopeVs1 = t(lr.slope - 1.0, lr.sdSlope);
    lr.pSlopeVs0 = t_two_tailed_p(lr.tSlopeVs0, lr.df);
    lr.pSlopeVs1 = t_two_tailed_p(lr.tSlopeVs1, lr.df);
    if (!lr.interceptFixed) {
        lr.tIntercept = t(lr.intercept, lr.sdIntercept);
        lr.pIntercept = t_two_tailed_p(lr.tIntercept, lr.df);
    }
}

// log C(n, r); -inf where C(n, r) = 0. The tests sum ratios of these, which
// overflow as plain doubles beyond about 1030 residuals.
double log_combinations(int n, int r) {
    if (r < 0 || n < 0 || r > n) return -INFINITY;
    return std::lgamma(n + 1.0) - std::lgamma(r + 1.0) - std::lgamma(n - r + 1.0);
}

}  // namespace

double incomplete_beta(double a, double b, double x) {
    if (x <= 0.0) return 0.0;
    if (x >= 1.0) return 1.0;
    // x^a (1-x)^b / B(a, b); the fraction is used directly below the
    // switch-over, and through I_x(a, b) = 1 - I_{1-x}(b, a) above it.
    const double lbt = std::lgamma(a + b) - std::lgamma(a) - std::lgamma(b) + a * std::log(x) +
                       b * std::log(1.0 - x);
    const double bt = std::exp(lbt);
    if (x < (a + 1.0) / (a + b + 2.0)) return bt * beta_cf(a, b, x) / a;
    return 1.0 - bt * beta_cf(b, a, 1.0 - x) / b;
}

// P(|T| >= t) = I_{df/(df + t^2)}(df/2, 1/2); infinite t gives 0, NaN gives 1.
double t_two_tailed_p(double t, int df) {
    if (df <= 0 || !std::isfinite(t)) return std::isinf(t) ? 0.0 : 1.0;
    const double v = df;
    return incomplete_beta(v / 2.0, 0.5, v / (v + t * t));
}

// Bisection on the two-tailed p, once hi is doubled past the root (to 1e6 at most).
double t_critical(double confidence, int df) {
    if (df <= 0) return NAN;
    const double p = 1.0 - confidence;
    double lo = 0.0, hi = 2.0;
    while (t_two_tailed_p(hi, df) > p && hi < 1e6) hi *= 2.0;
    for (int k = 0; k < 200 && hi - lo > 1e-14 * hi; ++k) {
        const double mid = 0.5 * (lo + hi);
        (t_two_tailed_p(mid, df) > p ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

// P(F >= f) = I_{dfd/(dfd + dfn f)}(dfd/2, dfn/2); negative or NaN f gives 1.
double f_upper_p(double f, int dfn, int dfd) {
    if (dfn <= 0 || dfd <= 0 || !(f >= 0.0)) return 1.0;
    if (std::isinf(f)) return 0.0;
    const double v1 = dfn, v2 = dfd;
    return incomplete_beta(v2 / 2.0, v1 / 2.0, v2 / (v2 + v1 * f));
}

double p_bin(double p) {
    for (double bin : {0.001, 0.005, 0.01, 0.025, 0.05, 0.1})
        if (p < bin) return bin;
    return 1.0;
}

double combinations(int n, int r) {
    if (r < 0 || n < 0 || r > n) return 0.0;
    r = std::min(r, n - r);
    // Each partial product is the integer C(n - r + i, i), so it is exact while c (n - r + i) < 2^53.
    double c = 1.0;
    for (int i = 1; i <= r; ++i) c = c * (n - r + i) / i;
    return c;
}

namespace {

// Both regressions use these sums. For a fixed intercept, the origin is
// (0, intercept) and the mean offsets stay zero.
bool fit_line(LinearRegression& lr, std::span<const Point> data) {
    auto invalid = [&] {
        lr.error = "Linear regression lost precision. Check the data and rescale X or Y.";
        return false;
    };
    if (!lr.interceptFixed) {
        lr.origin = data.front();
        for (const auto& pt : data) {
            lr.meanOffset.x += pt.x - lr.origin.x;
            lr.meanOffset.y += pt.y - lr.origin.y;
        }
        lr.meanOffset.x /= lr.n;
        lr.meanOffset.y /= lr.n;
    }
    double sxx = 0, syy = 0, sxy = 0;
    for (const auto& pt : data) {
        const double x = (pt.x - lr.origin.x) - lr.meanOffset.x;
        const double y = (pt.y - lr.origin.y) - lr.meanOffset.y;
        sxx += x * x;
        syy += y * y;
        sxy += x * y;
    }
    if (sxx == 0 && lr.interceptFixed) {
        lr.error = "All X values are zero.";
        return false;
    }
    if (!(sxx > 0) || !std::isfinite(sxx) || !std::isfinite(syy) || !std::isfinite(sxy)) return invalid();
    lr.slope = sxy / sxx;
    lr.intercept = std::fma(-lr.slope, lr.origin.x, lr.origin.y) +
                   std::fma(-lr.slope, lr.meanOffset.x, lr.meanOffset.y);
    lr.ssTotal = syy;
    lr.ssRegression = lr.slope * sxy;
    // Summing actual residuals avoids subtracting nearly equal sums of squares.
    for (const auto& pt : data) {
        const double e = lr.residual(pt);
        lr.ssResidual += e * e;
    }
    lr.dfTotal = lr.n - (lr.interceptFixed ? 0 : 1);
    lr.df = lr.dfTotal - 1;
    lr.msError = lr.ssResidual / lr.df;
    lr.sdSlope = std::sqrt(lr.msError / sxx);
    if (!lr.interceptFixed)
        lr.sdIntercept = std::hypot(std::sqrt(lr.msError / lr.n), (lr.origin.x + lr.meanOffset.x) * lr.sdSlope);
    const double r2 = syy > 0.0 ? lr.ssRegression / syy : 0.0;
    if (!std::isfinite(lr.slope) || !std::isfinite(lr.intercept) || !std::isfinite(lr.ssResidual) ||
        !std::isfinite(lr.sdSlope) || !std::isfinite(lr.sdIntercept) || !std::isfinite(r2) || r2 > 1.0 + 1e-10)
        return invalid();
    lr.r = std::copysign(std::sqrt(std::min(1.0, r2)), sxy);
    // n - 2 as in v3.51, even for a fixed intercept.
    lr.sdR = lr.n > 2 ? std::sqrt((1.0 - lr.r * lr.r) / (lr.n - 2.0)) : NAN;
    lr.fRegression = regression_f(lr);
    lr.pRegression = f_upper_p(lr.fRegression, 1, lr.df);
    fill_t_tests(lr);
    return true;
}

}  // namespace

LinearRegression linear_regression(std::span<const Point> data) {
    LinearRegression lr;
    lr.n = static_cast<int>(data.size());
    if (lr.n <= 2) {
        lr.error = "Linear regression needs at least 3 data pairs.";
        return lr;
    }
    if (std::any_of(data.begin(), data.end(), [](Point p) { return !std::isfinite(p.x) || !std::isfinite(p.y); })) {
        lr.error = "Linear regression needs finite X and Y values.";
        return lr;
    }
    const auto sorted = sorted_copy(data);
    const auto groups = group_by_x(sorted);
    lr.groups = static_cast<int>(groups.size());
    if (lr.groups < 2) {
        lr.error = "Linear regression needs at least 2 different X values.";
        return lr;
    }

    if (!fit_line(lr, data)) return lr;
    lr.replicates = lr.groups < lr.n;
    if (!lr.replicates) {
        lr.ssDeviation = lr.ssResidual;
        lr.dfDeviation = lr.n - 2;
    } else {
        // Sokal & Rohlf: split the residual into deviations of the group
        // means from the line (lack of fit) and variation within groups,
        // and test the first against the second.
        //
        // The pure error is summed within each group, from each Y's distance
        // to the group's first Y, so identical replicates give exactly 0.
        // Taking it as total minus between-groups SS instead subtracts two
        // large numbers: with Y in the hundreds (NIST's Norris data) that
        // loses about 1e-9 of a pure error of 0.045.
        double ssPure = 0.0;
        size_t i = 0;
        for (const auto& g : groups) {
            const double y0 = sorted[i].y;
            double sd = 0.0, sd2 = 0.0;
            for (int k = 0; k < g.count; ++k, ++i) {
                const double d = sorted[i].y - y0;
                sd += d;
                sd2 += d * d;
            }
            ssPure += sd2 - sd * sd / g.count;
        }
        lr.ssPureError = std::max(0.0, ssPure);
        lr.ssGroups = lr.ssTotal - lr.ssPureError;
        lr.ssDeviation = std::max(0.0, lr.ssResidual - lr.ssPureError);
        lr.dfGroups = lr.groups - 1;
        lr.dfDeviation = lr.groups - 2;
        lr.dfPureError = lr.n - lr.groups;
        if (lr.dfDeviation > 0 && lr.ssPureError > 0.0) {
            lr.fLackOfFit = (lr.ssDeviation / lr.dfDeviation) / (lr.ssPureError / lr.dfPureError);
            lr.pLackOfFit = f_upper_p(lr.fLackOfFit, lr.dfDeviation, lr.dfPureError);
        }
    }

    lr.ok = true;
    return lr;
}

LinearRegression regression_through_point(std::span<const Point> data, double intercept) {
    LinearRegression lr;
    lr.interceptFixed = true;
    lr.n = static_cast<int>(data.size());
    if (lr.n < 2) {
        lr.error = "Regression with a fixed intercept needs at least 2 data pairs.";
        return lr;
    }
    lr.origin = {0.0, intercept};
    if (!fit_line(lr, data)) return lr;
    lr.groups = static_cast<int>(group_by_x(sorted_copy(data)).size());
    lr.dfDeviation = lr.df;
    lr.ssDeviation = lr.ssResidual;
    lr.ok = true;
    return lr;
}

ResidualTests residual_tests(ModelId model, std::span<const Point> data, std::span<const double> p) {
    std::vector<double> r;
    for (const auto& g : group_by_x(data)) r.push_back(g.meanY - evaluate(model, g.x, p));
    return residual_tests(r);
}

// Signs and runs; zero residuals are shown but count in neither test.
ResidualTests residual_tests(std::span<const double> residuals) {
    ResidualTests rt;
    char last = ' ';
    for (const double z : residuals) {
        if (z > 0.0) {
            ++rt.positives;
            rt.sequence += '+';
            if (last != '+') ++rt.runs;
            last = '+';
        } else if (z < 0.0) {
            ++rt.negatives;
            rt.sequence += '-';
            if (last != '-') ++rt.runs;
            last = '-';
        } else {
            rt.sequence += '0';
        }
    }

    // Sign test: are + and - residuals equally likely? P = 2 P(X >= larger
    // count), X ~ Binomial(total, 1/2), capped at 1. Each term is computed in
    // log space, so any number of residuals works.
    const int total = rt.positives + rt.negatives;
    const int k = std::max(rt.positives, rt.negatives);
    const double logHalfPow = -total * std::log(2.0);  // log 0.5^total
    double tail = 0.0;
    for (int i = k; i <= total; ++i) tail += std::exp(log_combinations(total, i) + logHalfPow);
    rt.signP = total > 0 ? std::min(1.0, 2.0 * tail) : 1.0;
    rt.signsRandom = rt.signP >= 0.05;

    // Runs test (exact): probability of this few runs or fewer, given m and
    // n. Of the C(m + n, m) orders, 2k runs arise in 2 C(m-1, k-1) C(n-1, k-1)
    // and 2k + 1 runs in C(m-1, k) C(n-1, k-1) + C(m-1, k-1) C(n-1, k). Each
    // count is divided by C(m + n, m) in log space.
    rt.runsTestable = total >= 8;
    if (rt.runsTestable) {
        const int m = std::min(rt.positives, rt.negatives);
        const int n = std::max(rt.positives, rt.negatives);
        const double logOrders = log_combinations(m + n, m);
        auto share = [&](double logCount) { return std::exp(logCount - logOrders); };
        double prob = 0.0;
        // With one sign only (m = 0) P stays 0: a single run fails the test.
        if (m >= 1) {
            for (int u = 2; u <= rt.runs; ++u) {
                if (u % 2 == 0) {
                    const int kk = u / 2;
                    prob += share(std::log(2.0) + log_combinations(m - 1, kk - 1) + log_combinations(n - 1, kk - 1));
                } else {
                    const int kk = (u - 1) / 2;
                    prob += share(log_combinations(m - 1, kk) + log_combinations(n - 1, kk - 1)) +
                            share(log_combinations(m - 1, kk - 1) + log_combinations(n - 1, kk));
                }
            }
            prob = std::min(1.0, prob);
        }
        rt.runsP = prob;
        rt.runsRandom = prob > 0.05;
    }
    return rt;
}

}  // namespace kin
