#include "core/guess.hpp"

#include <algorithm>
#include <cmath>

#include "core/lsq.hpp"
#include "core/stats.hpp"

namespace kin {
namespace {

struct Range {
    double yMin = 0.0;
    double yMax = 0.0;
};

// data must not be empty.
Range y_range(std::span<const Point> data) {
    Range r{data.front().y, data.front().y};
    for (const auto& pt : data) {
        r.yMin = std::min(r.yMin, pt.y);
        r.yMax = std::max(r.yMax, pt.y);
    }
    return r;
}

// Half-saturation estimate for Michaelis-Menten-like curves with a known
// plateau: the X where the data (sorted by x) first cross the half-way level,
// rising or falling; the last X if they never do.
double crossing_x(std::span<const Point> data, double level, bool rising) {
    for (size_t i = 0; i < data.size(); ++i) {
        const bool crossed = rising ? data[i].y > level : data[i].y < level;
        if (crossed) return i == 0 ? data[0].x : 0.5 * (data[i - 1].x + data[i].x);
    }
    return data.back().x;
}

double typical_x(std::span<const Point> data) {
    // Middle of the positive X values (fallback when no estimate is possible);
    // the median only because the data are sorted by x.
    std::vector<double> xs;
    for (const auto& pt : data)
        if (pt.x > 0.0) xs.push_back(pt.x);
    if (xs.empty()) return 1.0;
    return xs[xs.size() / 2];
}

}  // namespace

namespace {

// Free parameters that could not be estimated become 1; all free ones are
// then clamped to their bounds.
std::vector<double> clamp_to_bounds(std::vector<double> p, const std::vector<ParamSetting>& settings) {
    for (size_t j = 0; j < p.size(); ++j) {
        if (settings[j].fixed) continue;
        if (!std::isfinite(p[j])) p[j] = 1.0;
        p[j] = std::clamp(p[j], settings[j].min, settings[j].max);
    }
    return p;
}

// Version 4's equations. The rational ones are linear in their
// coefficients written as [S]/v (or [A][B]/v), so a straight fit, weighted
// for the error that taking reciprocals brings, starts close.
std::vector<double> version4_guess(ModelId model, std::span<const Point> data, std::span<const double> z,
                                   const std::vector<ParamSetting>& settings) {
    // Typical scales: the medians of the positive x and z, and the highest y.
    // The runs' data need not be sorted here.
    auto level = [&](size_t i) { return i < z.size() ? z[i] : 0.0; };
    std::vector<double> xs, zs;
    double yMax = 0.0;
    for (size_t i = 0; i < data.size(); ++i) {
        if (data[i].x > 0.0) xs.push_back(data[i].x);
        if (level(i) > 0.0) zs.push_back(level(i));
        yMax = std::max(yMax, data[i].y);
    }
    if (yMax <= 0.0) yMax = 1.0;
    auto middle = [](std::vector<double> v) {
        if (v.empty()) return 1.0;
        std::sort(v.begin(), v.end());
        return v[v.size() / 2];
    };
    const double xMid = middle(xs), zMid = middle(zs);
    const bool two = model == ModelId::PingPong || model == ModelId::Sequential;

    // Fits top/y = sum b_k f_k(x, z), top being x (or x z for two substrates),
    // with terms 0: 1, 1: x, 2: z, 3: x z. Weights y^4/top^2 undo the error
    // that dividing by y brings. Uses only points with y > 0 and top > 0.
    auto linear = [&](std::initializer_list<int> terms, std::vector<double>& b) {
        std::vector<std::vector<double>> rows;
        std::vector<double> y, w;
        for (size_t i = 0; i < data.size(); ++i) {
            const double x = data[i].x, zz = level(i), top = two ? x * zz : x;
            if (data[i].y <= 0.0 || top <= 0.0) continue;
            std::vector<double> row;
            for (int t : terms) row.push_back(t == 0 ? 1.0 : t == 1 ? x : t == 2 ? zz : x * zz);
            rows.push_back(std::move(row));
            y.push_back(top / data[i].y);
            w.push_back(std::pow(data[i].y, 4) / (top * top));
        }
        return rows.size() >= terms.size() && linear_lsq(rows, y, w, b);
    };
    // A coefficient that came out negative, or not at all, gives way to a
    // typical value.
    auto ratio = [](double a, double b, double fallback) {
        const double r = a / b;
        return std::isfinite(r) && r > 0.0 ? r : fallback;
    };
    std::vector<double> b;
    switch (model) {
    case ModelId::Competitive:
    case ModelId::Uncompetitive:
    case ModelId::Noncompetitive:
    case ModelId::MixedInhibition: {
        // [S]/v = Km/Vmax + [S]/Vmax + Km [I]/(Vmax Kic) + [S][I]/(Vmax Kiu), so
        // Vmax = 1/b1, Km = b0/b1, Kic = b0/b2, Kiu = b1/b3.
        // Without a fit, typical values on the data's scale (Vmax = 1.5 yMax).
        const double s = 1.0 / (1.5 * yMax);
        if (!linear({0, 1, 2, 3}, b)) b = {xMid * s, s, xMid / zMid * s, s / zMid};
        const double v = ratio(1.0, b[1], 1.5 * yMax), km = ratio(b[0], b[1], xMid);
        const double kic = ratio(b[0], b[2], zMid), kiu = ratio(b[1], b[3], zMid);
        if (model == ModelId::Competitive) return {km, kic, v};
        if (model == ModelId::Uncompetitive) return {km, kiu, v};
        if (model == ModelId::Noncompetitive) return {km, std::sqrt(kic * kiu), v};
        return {km, kic, kiu, v};
    }
    case ModelId::PingPong:
        // [A][B]/v = (KmB [A] + KmA [B] + [A][B]) / Vmax
        if (!linear({1, 2, 3}, b)) b = {zMid / (2.0 * yMax), xMid / (2.0 * yMax), 1.0 / (2.0 * yMax)};
        return {ratio(b[1], b[2], xMid), ratio(b[0], b[2], zMid), ratio(1.0, b[2], 2.0 * yMax)};
    case ModelId::Sequential:
        // [A][B]/v = (KiA KmB + KmB [A] + KmA [B] + [A][B]) / Vmax
        if (!linear({0, 1, 2, 3}, b)) {
            const double s = 1.0 / (2.0 * yMax);  // Vmax = 2 yMax
            b = {xMid * zMid * s, zMid * s, xMid * s, s};
        }
        return {ratio(b[0], b[1], xMid), ratio(b[2], b[3], xMid), ratio(b[1], b[3], zMid), ratio(1.0, b[3], 2.0 * yMax)};
    case ModelId::TightBinding: {
        // The [I] that halves the highest rate, less half the enzyme (Morrison:
        // IC50 = Ki,app + [E]t/2). [E]t is its setting's value.
        double half = xMid, best = INFINITY;
        for (const auto& pt : data)
            if (pt.x > 0.0 && std::fabs(pt.y - 0.5 * yMax) < best) {
                best = std::fabs(pt.y - 0.5 * yMax);
                half = pt.x;
            }
        const double e = settings.size() > 2 ? settings[2].value : 0.0;
        return {std::max(half - 0.5 * e, 0.05 * half), yMax, e};
    }
    case ModelId::PhBell:
    case ModelId::PhAcidLimb:
    case ModelId::PhAlkalineLimb: {
        // Half way from each end of the data to the highest rate.
        double top = xMid, best = -INFINITY, lo = INFINITY, hi = -INFINITY;
        for (const auto& pt : data) {
            if (pt.y > best) {
                best = pt.y;
                top = pt.x;
            }
            lo = std::min(lo, pt.x);
            hi = std::max(hi, pt.x);
        }
        const double acid = 0.5 * (lo + top), alkaline = 0.5 * (top + hi);
        if (model == ModelId::PhAcidLimb) return {acid, yMax};
        if (model == ModelId::PhAlkalineLimb) return {alkaline, yMax};
        return {acid, alkaline, 1.2 * yMax};
    }
    case ModelId::Inactivation: {
        // The fastest decline seen, relative to the highest activity: an
        // observed rate, below kinact, so raised by half.
        double k = 0.0;
        for (const auto& pt : data)
            if (pt.x > 0.0 && pt.y > 0.0) k = std::max(k, std::log(yMax / pt.y) / pt.x);
        return {k > 0.0 ? 1.5 * k : 1.0, zMid, yMax};
    }
    case ModelId::ProgressCurve: {
        // Km half the typical [S]0; Vmax above the fastest average rate P/t.
        double rate = 0.0;
        for (const auto& pt : data)
            if (pt.x > 0.0) rate = std::max(rate, pt.y / pt.x);
        return {0.5 * zMid, 1.5 * (rate > 0.0 ? rate : 1.0)};
    }
    default: break;  // GCOV_EXCL_LINE: v3.51's equations and substrate inhibition have their own
    }
    return std::vector<double>(settings.size(), 1.0);  // GCOV_EXCL_LINE: every version 4 equation is above
}

}  // namespace

// v3.51's equations and substrate inhibition go to the overload below; it
// sends the others back here, with no z.
std::vector<double> automatic_guess(ModelId model, std::span<const Point> data, std::span<const double> z,
                                    const std::vector<ParamSetting>& settings) {
    if (!uses_level(model) && static_cast<int>(model) <= static_cast<int>(ModelId::SubstrateInhibition))
        return automatic_guess(model, data, settings);
    auto p = data.empty() ? std::vector<double>(settings.size(), 1.0) : version4_guess(model, data, z, settings);
    // Fixed parameters take their settings' values.
    for (size_t j = 0; j < p.size() && j < settings.size(); ++j)
        if (settings[j].fixed) p[j] = settings[j].value;
    return clamp_to_bounds(p, settings);
}

std::vector<double> automatic_guess(ModelId model, std::span<const Point> data,
                                    const std::vector<ParamSetting>& settings) {
    if (static_cast<int>(model) > static_cast<int>(ModelId::SubstrateInhibition))
        return automatic_guess(model, data, std::span<const double>(), settings);
    const auto& def = model_def(model);
    const size_t np = def.params.size();
    std::vector<double> p(np, 0.0);
    for (size_t j = 0; j < np; ++j)
        if (settings[j].fixed) p[j] = settings[j].value;
    if (data.empty()) return clamp_to_bounds(p, settings);

    // Helpers over optional parameter indices: setFree writes only free ones.
    auto idx = [&](Role r) { return param_index(model, r); };
    auto isFree = [&](std::optional<int> i) { return i && !settings[static_cast<size_t>(*i)].fixed; };
    auto setFree = [&](std::optional<int> i, double v) {
        if (isFree(i)) p[static_cast<size_t>(*i)] = v;
    };
    auto get = [&](std::optional<int> i) { return i ? p[static_cast<size_t>(*i)] : 0.0; };

    const auto iK = idx(Role::HalfSat), ih = idx(Role::HillCoeff), iV = idx(Role::Vmax),
               iV0 = idx(Role::V0), iVmin = idx(Role::Vmin);
    const Range yr = y_range(data);
    const Family fam = def.family;

    // v0: velocity without effector.
    if (fam == Family::Inhibition) setFree(iV0, yr.yMax);
    else if (fam == Family::Activation) setFree(iV0, yr.yMin != 0.0 ? yr.yMin : yr.yMax / 100.0);

    // Vmax for the Hill and activator equations (h free).
    if ((fam == Family::Hill || fam == Family::Activation) && model != ModelId::ActivatorEq1)
        setFree(iV, yr.yMax * 1.1);

    // vmin for the non-linear inhibition equations.
    if (iVmin) setFree(iVmin, yr.yMin != 0.0 ? yr.yMin * 0.99 : yr.yMax / 100.0);

    switch (model) {
        case ModelId::MichaelisMenten:
        case ModelId::ActivatorEq1: {
            const double base = (model == ModelId::ActivatorEq1) ? get(iV0) : 0.0;
            if (isFree(iV)) {
                // Weighted linearisation used by v3.51: least squares of
                // 1/b = (Km/(Vmax - base))/x + 1/(Vmax - base), b = v - base, with
                // weights b^4. Its 2x2 normal equations, in the sums a1..a5, give
                // Km = (a5 a2 - a3 a4)/a6 and Vmax - base = (a1 a2 - a3^2)/a6.
                double a1 = 0, a2 = 0, a3 = 0, a4 = 0, a5 = 0;
                for (const auto& pt : data) {
                    if (pt.x == 0.0) continue;
                    const double b = pt.y - base;
                    const double b3 = b * b * b, b4 = b3 * b;
                    a1 += b4 / (pt.x * pt.x);
                    a2 += b4;
                    a3 += b4 / pt.x;
                    a4 += b3;
                    a5 += b3 / pt.x;
                }
                const double a6 = a1 * a4 - a3 * a5;
                if (a6 != 0.0 && std::isfinite(a6)) {
                    setFree(iK, (a5 * a2 - a3 * a4) / a6);
                    setFree(iV, base + (a1 * a2 - a3 * a3) / a6);
                } else {
                    setFree(iK, typical_x(data));
                    setFree(iV, yr.yMax * 1.05);
                }
            } else {
                // Vmax fixed: Km where the data cross half way up.
                const double level = base + 0.5 * (get(iV) - base);
                setFree(iK, crossing_x(data, level, true));
            }
            break;
        }
        case ModelId::InhibitionLinear:
            setFree(iK, crossing_x(data, 0.5 * get(iV0), false));
            break;
        case ModelId::Arrhenius: {
            // log10(v) is linear in 1/T, so a straight-line fit gives the
            // answer directly (v3.51 took logs of the already-logged data).
            std::vector<Point> lin;
            for (const auto& pt : data)
                if (pt.x + kKelvinOffset > 0.0) lin.push_back({1.0 / (pt.x + kKelvinOffset), pt.y});
            const auto lr = linear_regression(lin);
            if (lr.ok) {
                p[0] = lr.intercept;
                p[1] = -lr.slope * kLn10 * kGasConstantKcal;
            } else {
                p[0] = 10.0;
                p[1] = 20.0;
            }
            break;
        }
        case ModelId::Linear:
            break;
        case ModelId::SubstrateInhibition: {
            // [S]/v = Km/Vmax + [S]/Vmax + [S]^2/(Vmax Ksi) is a straight
            // fit in 1, [S] and [S]^2, weighted for a constant error in v.
            std::vector<std::vector<double>> rows;
            std::vector<double> y, w, b;
            for (const auto& pt : data) {
                if (pt.x <= 0.0 || pt.y <= 0.0) continue;
                rows.push_back({1.0, pt.x, pt.x * pt.x});
                y.push_back(pt.x / pt.y);
                w.push_back(std::pow(pt.y, 4) / (pt.x * pt.x));
            }
            double km = typical_x(data), ksi = 10.0 * data.back().x, vmax = 1.5 * yr.yMax;
            if (rows.size() >= 3 && linear_lsq(rows, y, w, b) && b[1] > 0.0) {
                vmax = 1.0 / b[1];
                if (b[0] > 0.0) km = b[0] / b[1];
                if (b[2] > 0.0) ksi = b[1] / b[2];
            }
            setFree(iK, km);
            setFree(idx(Role::SubstrateKi), ksi);
            setFree(iV, vmax);
            break;
        }
        default: {
            // Hill-type: log10((v - bottom)/(top - v)) against log10(x) has
            // slope h and intercept -h*log10(K). For inhibition top is vmin and
            // bottom v0, so the ratio is (v0 - v)/(v - vmin); the I50 equation's
            // ratio is (x/K)^h / z5, hence its correction.
            const bool inhibition = fam == Family::Inhibition;
            const double top = inhibition ? get(iVmin) : get(iV);
            const double bottom = (fam == Family::Hill) ? 0.0 : get(iV0);
            std::vector<Point> lin;
            for (const auto& pt : data) {
                if (pt.x <= 0.0 || top == pt.y) continue;
                const double ratio = (pt.y - bottom) / (top - pt.y);
                if (ratio <= 0.0 || !std::isfinite(ratio)) continue;
                lin.push_back({std::log10(pt.x), std::log10(ratio)});
            }
            const auto lr = linear_regression(lin);
            double h = 1.0, K = typical_x(data);
            if (lr.ok && lr.slope != 0.0 && std::isfinite(lr.slope)) {
                h = lr.slope;
                K = std::pow(10.0, -lr.intercept / h);
                if (model == ModelId::InhibitionI50) {
                    const double z5 = 1.0 - 2.0 * get(iVmin) / get(iV0);
                    if (z5 > 0.0) K /= std::pow(z5, 1.0 / h);
                }
            }
            if (!std::isfinite(K) || K <= 0.0) K = typical_x(data);
            setFree(ih, h);
            setFree(iK, K);
            break;
        }
    }

    return clamp_to_bounds(p, settings);
}

}  // namespace kin
