#include "core/mechanisms.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <utility>

#include "core/autodiff.hpp"
#include "core/stats.hpp"

namespace kin {
namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kTiny = 1e-12, kHuge = 1e12;
constexpr double kR = 8.314462618;          // J/(mol K)
constexpr double kBoltzmannOverPlanck = 2.0836619123327573e10;  // 1/(s K)
constexpr double kZeroC = 273.15;

const std::vector<StudyDef>& studies() {
    static const std::vector<StudyDef> defs = {
        {Study::SingleCurve, "Single curve", "rates at several substrate concentrations: the run shown", "[S]", "", "v",
         "[E]t"},
        {Study::Inhibition, "Inhibition", "a run of rates over [S] at each inhibitor concentration", "[S]", "[I]", "v",
         "[E]t"},
        {Study::TwoSubstrates, "Two substrates", "a run of rates over [A] at each concentration of B", "[A]", "[B]",
         "v", "[E]t"},
        {Study::TightBinding, "Tight-binding inhibitor", "rates over [I] at one [S]: the run shown", "[I]", "", "v",
         "[E]t"},
        {Study::PhProfile, "pH profile", "rates over pH: the run shown", "pH", "", "v", ""},
        {Study::Inactivation, "Inactivation",
         "a run of remaining activity over time at each inhibitor concentration", "time", "[I]", "activity", ""},
        {Study::Progress, "Progress curves", "a run of product formed over time at each starting [S]", "time", "[S]0",
         "product", "[E]t"},
    };
    return defs;
}

const std::vector<MechDef>& mechanisms() {
    using M = MechId;
    const MechParam km{"Km", kTiny, kHuge}, vmax{"Vmax", kTiny, kHuge};
    static const std::vector<MechDef> defs = {
        {M::MichaelisMenten, Study::SingleCurve, "Michaelis-Menten", "v = Vmax·[S] / (Km + [S])", {km, vmax},
         {{M::SubstrateInhibition, true}, {M::Hill, false}}},
        {M::SubstrateInhibition, Study::SingleCurve, "Substrate inhibition",
         "v = Vmax·[S] / (Km + [S]·(1 + [S]/Ksi))", {km, {"Ksi", kTiny, kHuge}, vmax}, {}},
        {M::Hill, Study::SingleCurve, "Hill", "v = Vmax·[S]^h / (K0.5^h + [S]^h)",
         {{"K0.5", kTiny, kHuge}, {"h", 0.05, 20.0}, vmax}, {}},

        {M::Competitive, Study::Inhibition, "Competitive", "v = Vmax·[S] / (Km·(1 + [I]/Kic) + [S])",
         {km, {"Kic", kTiny, kHuge}, vmax}, {{M::Mixed, true}}},
        {M::Uncompetitive, Study::Inhibition, "Uncompetitive", "v = Vmax·[S] / (Km + [S]·(1 + [I]/Kiu))",
         {km, {"Kiu", kTiny, kHuge}, vmax}, {{M::Mixed, true}}},
        {M::Noncompetitive, Study::Inhibition, "Noncompetitive", "v = Vmax·[S] / ((Km + [S])·(1 + [I]/Ki))",
         {km, {"Ki", kTiny, kHuge}, vmax}, {{M::Mixed, false}}},
        {M::Mixed, Study::Inhibition, "Mixed", "v = Vmax·[S] / (Km·(1 + [I]/Kic) + [S]·(1 + [I]/Kiu))",
         {km, {"Kic", kTiny, kHuge}, {"Kiu", kTiny, kHuge}, vmax}, {}},

        {M::PingPong, Study::TwoSubstrates, "Ping-pong", "v = Vmax·[A]·[B] / (KmB·[A] + KmA·[B] + [A]·[B])",
         {{"KmA", kTiny, kHuge}, {"KmB", kTiny, kHuge}, vmax}, {{M::Sequential, true}}},
        {M::Sequential, Study::TwoSubstrates, "Sequential",
         "v = Vmax·[A]·[B] / (KiA·KmB + KmB·[A] + KmA·[B] + [A]·[B])",
         {{"KiA", kTiny, kHuge}, {"KmA", kTiny, kHuge}, {"KmB", kTiny, kHuge}, vmax}, {}},

        {M::SimpleBinding, Study::TightBinding, "Ordinary inhibition", "v = v0 / (1 + [I]/Ki,app)",
         {{"Ki,app", kTiny, kHuge}, {"v0", kTiny, kHuge}}, {}},
        {M::Morrison, Study::TightBinding, "Tight binding (Morrison)",
         "v = v0·(1 - ((E + I + K) - sqrt((E + I + K)^2 - 4·E·I)) / (2·E)),  K = Ki,app",
         {{"Ki,app", kTiny, kHuge}, {"v0", kTiny, kHuge}}, {}},

        {M::PhAcidLimb, Study::PhProfile, "Acid limb only", "v = Vmax / (1 + 10^(pKa1 - pH))",
         {{"pKa1", -2.0, 16.0}, vmax}, {{M::PhBell, true}}},
        {M::PhAlkalineLimb, Study::PhProfile, "Alkaline limb only", "v = Vmax / (1 + 10^(pH - pKa2))",
         {{"pKa2", -2.0, 16.0}, vmax}, {{M::PhBell, true}}},
        {M::PhBell, Study::PhProfile, "Bell", "v = Vmax / (1 + 10^(pKa1 - pH) + 10^(pH - pKa2))",
         {{"pKa1", -2.0, 16.0}, {"pKa2", -2.0, 16.0}, vmax}, {}},

        {M::Inactivation, Study::Inactivation, "kinact/KI", "A = A0·exp(-kinact·[I]·t / (KI + [I]))",
         {{"kinact", kTiny, kHuge}, {"KI", kTiny, kHuge}, {"A0", kTiny, kHuge}}, {}},

        {M::Progress, Study::Progress, "Integrated Michaelis-Menten",
         "P = [S]0 - Km·W( ([S]0/Km)·exp(([S]0 - Vmax·t)/Km) )", {km, vmax}, {}},
    };
    return defs;
}

// The equations, once, on values with their derivatives.
Dual equation(MechId id, double x, double z, double c, const std::array<Dual, kMaxMechParams>& p) {
    switch (id) {
    case MechId::MichaelisMenten: return p[1] * x / (p[0] + x);
    case MechId::SubstrateInhibition: return p[2] * x / (p[0] + x * (1.0 + x / p[1]));
    case MechId::Hill: {
        if (x <= 0.0) return Dual(0.0);
        return p[2] / (1.0 + exp(p[1] * (log(p[0]) - std::log(x))));
    }
    case MechId::Competitive: return p[2] * x / (p[0] * (1.0 + z / p[1]) + x);
    case MechId::Uncompetitive: return p[2] * x / (p[0] + x * (1.0 + z / p[1]));
    case MechId::Noncompetitive: return p[2] * x / ((p[0] + x) * (1.0 + z / p[1]));
    case MechId::Mixed: return p[3] * x / (p[0] * (1.0 + z / p[1]) + x * (1.0 + z / p[2]));
    case MechId::PingPong: return p[2] * (x * z) / (p[1] * x + p[0] * z + x * z);
    case MechId::Sequential: return p[3] * (x * z) / (p[0] * p[2] + p[2] * x + p[1] * z + x * z);
    case MechId::SimpleBinding: return p[1] / (1.0 + x / p[0]);
    case MechId::Morrison: {
        const Dual s = c + x + p[0];
        // (E + I + K) - sqrt(...) loses digits when K is large; its product
        // with the sum is 4 E I, which gives the bound fraction directly.
        const Dual bound = 2.0 * x / (s + sqrt(s * s - 4.0 * c * x));
        return p[1] * (1.0 - bound);
    }
    case MechId::PhAcidLimb: return p[1] / (1.0 + exp10(p[0] - x));
    case MechId::PhAlkalineLimb: return p[1] / (1.0 + exp10(x - p[0]));
    case MechId::PhBell: return p[2] / (1.0 + exp10(p[0] - x) + exp10(x - p[1]));
    case MechId::Inactivation: return p[2] * exp(-(p[0] * (z * x) / (p[1] + z)));
    case MechId::Progress: {
        const Dual u = std::log(z) - log(p[0]) + (z - p[1] * x) / p[0];
        return z - p[0] * wright_omega(u);
    }
    }
    return Dual(kNaN);  // GCOV_EXCL_LINE: every equation has returned above
}

bool is_ph(MechId id) {
    return id == MechId::PhAcidLimb || id == MechId::PhAlkalineLimb || id == MechId::PhBell;
}

double median(std::vector<double> v) {
    if (v.empty()) return 1.0;
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

// Starting estimates. Every one of the rational rate equations is linear in
// its coefficients when written as [S]/v (or [A][B]/v), so a linear fit,
// weighted for the error that brings v to the reciprocal, starts close.
std::vector<double> start_estimates(MechId id, std::span<const Obs> data, double constant) {
    std::vector<double> xs, zs;
    double yMax = 0.0;
    for (const auto& o : data) {
        if (o.x > 0.0) xs.push_back(o.x);
        if (o.z > 0.0) zs.push_back(o.z);
        yMax = std::max(yMax, o.y);
    }
    if (yMax <= 0.0) yMax = 1.0;
    const double xMid = median(xs), zMid = median(zs);
    const bool two = id == MechId::PingPong || id == MechId::Sequential;

    using Basis = std::function<double(const Obs&)>;
    auto linear = [&](const std::vector<Basis>& basis, std::vector<double>& b) {
        std::vector<std::vector<double>> rows;
        std::vector<double> y, w;
        for (const auto& o : data) {
            const double top = two ? o.x * o.z : o.x;
            if (o.y <= 0.0 || top <= 0.0) continue;
            std::vector<double> row;
            for (const auto& f : basis) row.push_back(f(o));
            rows.push_back(std::move(row));
            y.push_back(top / o.y);
            w.push_back(std::pow(o.y, 4) / (top * top));
        }
        return rows.size() >= basis.size() && linear_lsq(rows, y, w, b);
    };
    const Basis one = [](const Obs&) { return 1.0; };
    const Basis x = [](const Obs& o) { return o.x; };
    const Basis z = [](const Obs& o) { return o.z; };
    const Basis xz = [](const Obs& o) { return o.x * o.z; };
    const Basis xx = [](const Obs& o) { return o.x * o.x; };
    // A coefficient that came out negative, or not at all, gives way to a
    // typical value.
    auto ratio = [](double a, double b, double fallback) {
        const double r = a / b;
        return std::isfinite(r) && r > 0.0 ? r : fallback;
    };
    std::vector<double> b;
    switch (id) {
    case MechId::MichaelisMenten:
        if (!linear({one, x}, b)) b = {xMid, 1.0};
        return {ratio(b[0], b[1], xMid), ratio(1.0, b[1], 1.5 * yMax)};
    case MechId::SubstrateInhibition:
        if (!linear({one, x, xx}, b)) b = {xMid, 1.0, 1.0 / xMid};
        return {ratio(b[0], b[1], xMid), ratio(b[1], b[2], 10.0 * xMid), ratio(1.0, b[1], 2.0 * yMax)};
    case MechId::Hill:
        if (!linear({one, x}, b)) b = {xMid, 1.0};
        return {ratio(b[0], b[1], xMid), 1.0, ratio(1.0, b[1], 1.5 * yMax)};
    case MechId::Competitive:
    case MechId::Uncompetitive:
    case MechId::Noncompetitive:
    case MechId::Mixed: {
        if (!linear({one, x, z, xz}, b)) b = {xMid, 1.0, xMid / zMid, 1.0 / zMid};
        const double v = ratio(1.0, b[1], 1.5 * yMax), km = ratio(b[0], b[1], xMid);
        const double kic = ratio(b[0], b[2], zMid), kiu = ratio(b[1], b[3], zMid);
        if (id == MechId::Competitive) return {km, kic, v};
        if (id == MechId::Uncompetitive) return {km, kiu, v};
        if (id == MechId::Noncompetitive) return {km, std::sqrt(kic * kiu), v};
        return {km, kic, kiu, v};
    }
    case MechId::PingPong:
        if (!linear({x, z, xz}, b)) b = {zMid, xMid, 1.0};
        return {ratio(b[1], b[2], xMid), ratio(b[0], b[2], zMid), ratio(1.0, b[2], 2.0 * yMax)};
    case MechId::Sequential: {
        if (!linear({one, x, z, xz}, b)) b = {xMid * zMid, zMid, xMid, 1.0};
        return {ratio(b[0], b[1], xMid), ratio(b[2], b[3], xMid), ratio(b[1], b[3], zMid),
                ratio(1.0, b[3], 2.0 * yMax)};
    }
    case MechId::SimpleBinding:
    case MechId::Morrison: {
        // The [I] that halves the highest rate.
        double half = xMid, best = INFINITY;
        for (const auto& o : data)
            if (o.x > 0.0 && std::fabs(o.y - 0.5 * yMax) < best) {
                best = std::fabs(o.y - 0.5 * yMax);
                half = o.x;
            }
        if (id == MechId::Morrison) half = std::max(half - 0.5 * constant, 0.05 * half);
        return {half, yMax};
    }
    case MechId::PhAcidLimb:
    case MechId::PhAlkalineLimb:
    case MechId::PhBell: {
        double top = xMid, best = -INFINITY, lo = INFINITY, hi = -INFINITY;
        for (const auto& o : data) {
            if (o.y > best) {
                best = o.y;
                top = o.x;
            }
            lo = std::min(lo, o.x);
            hi = std::max(hi, o.x);
        }
        const double a = 0.5 * (lo + top), al = 0.5 * (top + hi);
        if (id == MechId::PhAcidLimb) return {a, yMax};
        if (id == MechId::PhAlkalineLimb) return {al, yMax};
        return {a, al, 1.2 * yMax};
    }
    case MechId::Inactivation: {
        // The fastest decline seen, from the first and last points at each [I].
        double k = 0.0;
        for (const auto& o : data)
            if (o.x > 0.0 && o.y > 0.0) k = std::max(k, std::log(yMax / o.y) / o.x);
        return {k > 0.0 ? 1.5 * k : 1.0, zMid, yMax};
    }
    case MechId::Progress: {
        double rate = 0.0;
        for (const auto& o : data)
            if (o.x > 0.0) rate = std::max(rate, o.y / o.x);
        return {0.5 * zMid, 1.5 * (rate > 0.0 ? rate : 1.0)};
    }
    }
    return {};  // GCOV_EXCL_LINE: every equation has returned above
}

double aicc_of(double wsse, int n, int params) {
    const int k = params + 1;  // and the variance
    if (n - k - 1 <= 0) return kNaN;
    return n * std::log(std::max(wsse, 1e-300) / n) + 2.0 * k + 2.0 * k * (k + 1) / (n - k - 1);
}

}  // namespace

const StudyDef& study_def(Study s) { return studies()[static_cast<size_t>(s)]; }
const MechDef& mech_def(MechId id) { return mechanisms()[static_cast<size_t>(id)]; }
std::span<const MechDef> all_mechanisms() { return mechanisms(); }

std::vector<MechId> mechanisms_of(Study s) {
    std::vector<MechId> out;
    for (const auto& d : mechanisms())
        if (d.study == s) out.push_back(d.id);
    return out;
}

bool mech_evaluate(MechId id, double x, double z, double constant, std::span<const double> p, double& value,
                   std::span<double> grad) {
    std::array<Dual, kMaxMechParams> d;
    for (size_t j = 0; j < p.size() && j < d.size(); ++j) d[j] = Dual::parameter(p[j], static_cast<int>(j));
    const Dual r = equation(id, x, z, constant, d);
    value = r.v;
    if (!std::isfinite(r.v)) return false;
    for (size_t j = 0; j < grad.size(); ++j) {
        grad[j] = r.d[j];
        if (!std::isfinite(grad[j])) return false;
    }
    return true;
}

std::vector<double> make_weights(std::span<const Obs> data, Weighting w, std::string* error) {
    std::vector<double> out(data.size(), 1.0);
    auto fail = [&](const char* why) {
        if (error) *error = why;
        return std::vector<double>{};
    };
    if (w == Weighting::InverseY || w == Weighting::InverseY2) {
        for (size_t i = 0; i < data.size(); ++i) {
            const double y = std::fabs(data[i].y);
            if (y == 0.0) return fail("A measured value of 0 has no such weight: leave it out, or use no weights.");
            out[i] = w == Weighting::InverseY ? 1.0 / y : 1.0 / (y * y);
        }
    } else if (w == Weighting::ReplicateSd) {
        std::map<std::pair<double, double>, std::vector<double>> groups;
        for (const auto& o : data) groups[{o.x, o.z}].push_back(o.y);
        std::map<std::pair<double, double>, double> weight;
        for (const auto& [key, ys] : groups) {
            if (ys.size() < 2) return fail("Every condition needs at least two replicates for these weights.");
            double mean = 0.0, ss = 0.0;
            for (double y : ys) mean += y / static_cast<double>(ys.size());
            for (double y : ys) ss += (y - mean) * (y - mean);
            if (ss <= 0.0) return fail("Some replicates are identical, so they have no SD to weight by.");
            weight[key] = static_cast<double>(ys.size() - 1) / ss;
        }
        for (size_t i = 0; i < data.size(); ++i) out[i] = weight[{data[i].x, data[i].z}];
    }
    double sum = 0.0;
    for (double v : out) sum += v;
    for (double& v : out) v *= static_cast<double>(out.size()) / sum;
    return out;
}

MechFit fit_mechanism(MechId id, std::span<const Obs> data, Weighting weighting, double constant) {
    const MechDef& def = mech_def(id);
    MechFit fit;
    fit.id = id;
    const size_t m = def.params.size();
    if (data.size() <= m) {
        fit.message = "Too few points: this equation has " + std::to_string(m) + " parameters.";
        return fit;
    }
    if (id == MechId::Morrison && constant <= 0.0) {
        fit.message = "Enter the enzyme concentration, [E]t.";
        return fit;
    }
    if (id == MechId::Progress)
        for (const auto& o : data)
            if (o.z <= 0.0) {
                fit.message = "Every run needs its starting substrate concentration.";
                return fit;
            }
    const auto weights = make_weights(data, weighting, &fit.message);
    if (weights.empty()) return fit;

    LsqProblem pr;
    pr.points = static_cast<int>(data.size());
    pr.weight = weights;
    for (const auto& o : data) pr.y.push_back(o.y);
    for (const auto& q : def.params) {
        pr.lower.push_back(q.min);
        pr.upper.push_back(q.max);
    }
    pr.predict = [&](int i, std::span<const double> p, double& v, std::span<double> g) {
        const Obs& o = data[static_cast<size_t>(i)];
        return mech_evaluate(id, o.x, o.z, constant, p, v, g);
    };

    // From several starts around the estimates, so that a poor estimate or
    // a local minimum does not decide the result.
    const auto start = start_estimates(id, data, constant);
    int combos = 1;
    for (size_t j = 0; j < m; ++j) combos *= 3;
    bool first = true;
    for (int c = 0; c < combos; ++c) {
        auto s = start;
        int code = c;
        for (size_t j = 0; j < m; ++j, code /= 3) {
            const int k = (code % 3 + 1) % 3 - 1;  // the estimates themselves first
            if (is_ph(id) && j + 1 < m) s[j] += 0.8 * k;
            else s[j] *= std::pow(4.0, k);
        }
        auto r = lsq_fit(pr, s);
        if (first || (std::isfinite(r.wsse) && r.wsse < fit.lsq.wsse * (1.0 - 1e-9))) {
            fit.lsq = std::move(r);
            first = false;
        }
    }
    fit.message = fit.lsq.message;
    fit.ok = fit.lsq.converged && std::isfinite(fit.lsq.wsse);
    if (!std::isfinite(fit.lsq.wsse)) return fit;

    const double t = fit.lsq.dof > 0 ? t_critical(0.95, fit.lsq.dof) : kNaN;
    for (size_t j = 0; j < m; ++j) {
        MechParamResult r;
        r.name = std::string(def.params[j].name);
        r.value = fit.lsq.p[j];
        r.sd = fit.lsq.sd[j];
        r.lo = r.value - t * r.sd;
        r.hi = r.value + t * r.sd;
        r.atBound = fit.lsq.atBound[j] || !std::isfinite(r.sd);
        fit.params.push_back(std::move(r));
    }
    double sw = 0.0, swy = 0.0;
    for (size_t i = 0; i < data.size(); ++i) {
        sw += weights[i];
        swy += weights[i] * data[i].y;
        double v = kNaN;
        mech_evaluate(id, data[i].x, data[i].z, constant, fit.lsq.p, v);
        fit.yhat.push_back(v);
    }
    double tot = 0.0;
    for (size_t i = 0; i < data.size(); ++i) {
        const double dev = data[i].y - swy / sw;
        tot += weights[i] * dev * dev;
    }
    fit.residualSd = fit.lsq.dof > 0 ? std::sqrt(fit.lsq.wsse / fit.lsq.dof) : kNaN;
    fit.r2 = tot > 0.0 ? 1.0 - fit.lsq.wsse / tot : kNaN;
    fit.aicc = aicc_of(fit.lsq.wsse, fit.lsq.n, static_cast<int>(m));
    return fit;
}

MechComparison compare_mechanisms(Study study, std::span<const Obs> data, Weighting weighting, double constant) {
    MechComparison out;
    for (MechId id : mechanisms_of(study)) {
        MechComparison::Row row;
        row.fit = fit_mechanism(id, data, weighting, constant);
        if (row.fit.params.empty()) {
            if (out.error.empty()) out.error = row.fit.message;
            continue;
        }
        out.rows.push_back(std::move(row));
    }
    for (auto& row : out.rows)
        for (const auto& w : mech_def(row.fit.id).within)
            for (const auto& other : out.rows) {
                if (other.fit.id != w.id) continue;
                const auto& s = row.fit.lsq;
                const auto& g = other.fit.lsq;
                MechComparison::Row::FTest test{w.id, 0.0, 1.0, s.dof - g.dof, g.dof, w.edge};
                if (test.dfn > 0 && test.dfd > 0 && g.wsse > 0.0) {
                    test.f = std::max(0.0, (s.wsse - g.wsse) / test.dfn) / (g.wsse / test.dfd);
                    test.p = f_upper_p(test.f, test.dfn, test.dfd);
                    row.tests.push_back(test);
                }
            }
    // Best first; an equation whose AICc can't be computed goes last.
    std::stable_sort(out.rows.begin(), out.rows.end(), [](const auto& a, const auto& b) {
        const bool na = std::isnan(a.fit.aicc), nb = std::isnan(b.fit.aicc);
        if (na != nb) return nb;
        return !na && a.fit.aicc < b.fit.aicc;
    });
    double sum = 0.0;
    for (auto& row : out.rows) {
        row.deltaAicc = row.fit.aicc - out.rows.front().fit.aicc;
        if (!std::isnan(row.deltaAicc)) sum += std::exp(-0.5 * row.deltaAicc);
    }
    for (auto& row : out.rows)
        row.akaikeWeight = std::isnan(row.deltaAicc) ? kNaN : std::exp(-0.5 * row.deltaAicc) / sum;
    return out;
}

std::vector<Derived> turnover(const MechFit& fit, double enzyme) {
    std::vector<Derived> out;
    if (!(enzyme > 0.0) || fit.params.empty()) return out;
    const int m = static_cast<int>(fit.params.size());
    int v = -1;
    for (int j = 0; j < m; ++j)
        if (fit.params[static_cast<size_t>(j)].name == "Vmax") v = j;
    if (v < 0) return out;
    const double vmax = fit.lsq.p[static_cast<size_t>(v)];
    out.push_back({"kcat", vmax / enzyme, fit.lsq.sd[static_cast<size_t>(v)] / enzyme});
    for (int j = 0; j < m; ++j) {
        const std::string& name = fit.params[static_cast<size_t>(j)].name;
        if (name.rfind("Km", 0) != 0) continue;
        const double km = fit.lsq.p[static_cast<size_t>(j)];
        const double value = vmax / (km * enzyme);
        // (sd/value)^2 = (sV/V)^2 + (sK/K)^2 - 2 cov/(V K)
        const double rel = fit.lsq.cov(v, v) / (vmax * vmax) + fit.lsq.cov(j, j) / (km * km) -
                           2.0 * fit.lsq.cov(v, j) / (vmax * km);
        const bool known = std::isfinite(fit.lsq.sd[static_cast<size_t>(v)]) &&
                           std::isfinite(fit.lsq.sd[static_cast<size_t>(j)]);
        out.push_back({"kcat/" + name, value, known ? value * std::sqrt(std::max(rel, 0.0)) : kNaN});
    }
    return out;
}

double cheng_prusoff(MechId kind, double ic50, double s, double km) {
    switch (kind) {
    case MechId::Competitive: return ic50 / (1.0 + s / km);
    case MechId::Uncompetitive: return ic50 / (1.0 + km / s);
    case MechId::Noncompetitive: return ic50;
    default: return kNaN;  // a mixed inhibitor has two constants: fit them
    }
}

Eyring eyring(std::span<const Obs> k, double atC) {
    Eyring e;
    e.atC = atC;
    std::vector<Point> line;
    for (const auto& o : k) {
        const double t = o.x + kZeroC;
        if (t <= 0.0 || o.y <= 0.0) {
            e.error = "Every rate constant must be above 0, at a temperature above absolute zero.";
            return e;
        }
        line.push_back({1.0 / t, std::log(o.y / t)});
    }
    const auto lr = linear_regression(line);
    if (!lr.ok) {
        e.error = lr.error;
        return e;
    }
    double xbar = 0.0;
    for (const auto& pt : line) xbar += pt.x / static_cast<double>(line.size());
    const double varS = lr.sdSlope * lr.sdSlope, varI = lr.sdIntercept * lr.sdIntercept, covSI = -xbar * varS;
    const double t = atC + kZeroC;
    const double offset = lr.intercept - std::log(kBoltzmannOverPlanck);
    e.ok = true;
    e.dH = -kR * lr.slope / 1000.0;
    e.sdDH = kR * lr.sdSlope / 1000.0;
    e.dS = kR * offset;
    e.sdDS = kR * lr.sdIntercept;
    e.dG = e.dH - t * e.dS / 1000.0;
    e.sdDG = kR * std::sqrt(std::max(0.0, varS + t * t * varI + 2.0 * t * covSI)) / 1000.0;
    e.ea = e.dH + kR * t / 1000.0;
    e.q10 = (t + 10.0) / t * std::exp(lr.slope * (1.0 / (t + 10.0) - 1.0 / t));
    return e;
}

InitialRate initial_rate(std::span<const Obs> curve, double epsilonPath) {
    InitialRate out;
    std::vector<Point> pts;
    for (const auto& o : curve) pts.push_back({o.x, o.y});
    std::sort(pts.begin(), pts.end(), [](const Point& a, const Point& b) { return a.x < b.x; });
    if (pts.size() < 5) {
        out.error = "An initial rate needs at least five points.";
        return out;
    }
    if (!(epsilonPath > 0.0)) {
        out.error = "The absorptivity times the path length must be above 0.";
        return out;
    }
    auto residual_ss = [&](size_t n, int degree, bool& ok) {
        const double x0 = pts.front().x, span = pts[n - 1].x - x0;
        std::vector<std::vector<double>> rows;
        std::vector<double> y, w(n, 1.0), b;
        for (size_t i = 0; i < n; ++i) {
            const double u = span > 0.0 ? (pts[i].x - x0) / span : 0.0;
            rows.push_back(degree == 2 ? std::vector<double>{1.0, u, u * u} : std::vector<double>{1.0, u});
            y.push_back(pts[i].y);
        }
        ok = linear_lsq(rows, y, w, b);
        double ss = 0.0;
        for (size_t i = 0; ok && i < n; ++i) {
            double f = 0.0;
            for (size_t j = 0; j < b.size(); ++j) f += b[j] * rows[i][j];
            ss += (y[i] - f) * (y[i] - f);
        }
        return ss;
    };
    size_t use = 5;
    for (size_t n = pts.size(); n >= 5; --n) {
        bool ok1 = false, ok2 = false;
        const double s1 = residual_ss(n, 1, ok1), s2 = residual_ss(n, 2, ok2);
        if (!ok1 || !ok2) continue;
        double total = 0.0;
        for (size_t i = 0; i < n; ++i) total += pts[i].y * pts[i].y;
        const bool exactLine = s1 <= 1e-24 * total;
        const double f = s2 > 0.0 ? (s1 - s2) / (s2 / static_cast<double>(n - 3)) : INFINITY;
        if (exactLine || f_upper_p(std::max(f, 0.0), 1, static_cast<int>(n) - 3) >= 0.05) {
            use = n;
            break;
        }
    }
    const auto lr = linear_regression(std::span<const Point>(pts.data(), use));
    if (!lr.ok) {
        out.error = lr.error;
        return out;
    }
    out.ok = true;
    out.points = static_cast<int>(use);
    out.rate = lr.slope / epsilonPath;
    out.sd = lr.sdSlope / epsilonPath;
    return out;
}

}  // namespace kin
