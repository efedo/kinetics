// The mechanism prototype: mechanisms.hpp, lsq.hpp and autodiff.hpp.
//
// Reference fits come from tests/reference/mechanisms_numpy.py, which shares
// no code with the library (other equations, derivatives and fitter). The
// published data of test_validation.cpp are fitted again here, so that the
// new fitter is held to the same numbers as the old one.

#include <algorithm>
#include <cmath>
#include <random>
#include <string>
#include <vector>

#include "core/analysis.hpp"
#include "core/autodiff.hpp"
#include "core/mechanisms.hpp"
#include "core/stats.hpp"

#include "check.hpp"
#include "mechanism_reference.hpp"

using namespace kin;

namespace {

std::vector<Obs> observations(const std::vector<double>& x, const std::vector<double>& z, const std::vector<double>& y) {
    std::vector<Obs> out;
    for (size_t i = 0; i < x.size(); ++i) out.push_back({x[i], z.empty() ? 0.0 : z[i], y[i]});
    return out;
}

std::vector<Obs> observations(const reference::Case& c) { return observations(c.x, c.z, c.y); }

// Typical parameters for each equation, and the (x, z, constant) to try them at.
std::vector<double> typical(MechId id) {
    switch (id) {
    case MechId::PhAcidLimb: return {6.0, 10.0};
    case MechId::PhAlkalineLimb: return {8.0, 10.0};
    case MechId::PhBell: return {6.0, 8.0, 10.0};
    case MechId::Hill: return {2.0, 1.7, 10.0};
    case MechId::Sequential:
    case MechId::Mixed: return {2.0, 3.0, 5.0, 10.0};
    default: break;
    }
    return mech_def(id).params.size() == 2 ? std::vector<double>{2.0, 10.0} : std::vector<double>{2.0, 3.0, 10.0};
}

const MechParamResult& param(const MechFit& f, const std::string& name) {
    for (const auto& p : f.params)
        if (p.name == name) return p;
    static const MechParamResult none;
    return none;
}

}  // namespace

TEST_CASE(mech_catalog, "mechanisms: the catalogue is in order and complete") {
    const auto all = all_mechanisms();
    CHECK(all.size() == 16);
    for (size_t i = 0; i < all.size(); ++i) {
        CHECK(static_cast<size_t>(all[i].id) == i);
        CHECK(all[i].params.size() >= 2 && all[i].params.size() <= static_cast<size_t>(kMaxMechParams));
        for (const auto& w : all[i].within) CHECK(mech_def(w.id).study == all[i].study);
    }
    size_t n = 0;
    for (Study s : kStudies) {
        CHECK(study_def(s).id == s);
        n += mechanisms_of(s).size();
    }
    CHECK(n == all.size());
}

TEST_CASE(mech_derivatives, "mechanisms: exact derivatives match differences of the values") {
    for (const auto& def : all_mechanisms()) {
        const auto p = typical(def.id);
        for (double x : {0.3, 1.0, 4.5, 7.0, 12.0})
            for (double z : {0.4, 2.0, 9.0}) {
                std::vector<double> g(p.size());
                double v = 0.0;
                CHECK(mech_evaluate(def.id, x, z, 3.0, p, v, g));
                for (size_t j = 0; j < p.size(); ++j) {
                    const double h = 1e-5 * p[j];
                    auto lo = p, hi = p;
                    lo[j] -= h;
                    hi[j] += h;
                    double a = 0.0, b = 0.0;
                    CHECK(mech_evaluate(def.id, x, z, 3.0, lo, a) && mech_evaluate(def.id, x, z, 3.0, hi, b));
                    CHECK_NEAR(g[j], (b - a) / (2.0 * h), 1e-6 * (std::fabs(g[j]) + std::fabs(v) / p[j]));
                }
            }
    }
}

TEST_CASE(mech_limits, "mechanisms: special cases and limits of the equations") {
    double v = 0.0;
    // No substrate, no rate.
    for (MechId id : {MechId::MichaelisMenten, MechId::SubstrateInhibition, MechId::Hill})
        CHECK(mech_evaluate(id, 0.0, 0.0, 0.0, typical(id), v) && v == 0.0);
    // Substrate inhibition peaks at sqrt(Km Ksi).
    const std::vector<double> sub = {2.0, 8.0, 10.0};
    double at = 0.0, below = 0.0, above = 0.0;
    mech_evaluate(MechId::SubstrateInhibition, 4.0, 0, 0, sub, at);
    mech_evaluate(MechId::SubstrateInhibition, 3.9, 0, 0, sub, below);
    mech_evaluate(MechId::SubstrateInhibition, 4.1, 0, 0, sub, above);
    CHECK(at > below && at > above);
    // Mixed inhibition with one constant infinite, or both equal.
    const std::vector<double> mixedC = {2.0, 3.0, 1e12, 10.0}, mixedU = {2.0, 1e12, 3.0, 10.0}, mixedN = {2.0, 3.0, 3.0, 10.0};
    const std::vector<double> three = {2.0, 3.0, 10.0};
    double w = 0.0;
    mech_evaluate(MechId::Mixed, 4.0, 5.0, 0, mixedC, v);
    mech_evaluate(MechId::Competitive, 4.0, 5.0, 0, three, w);
    CHECK_REL(v, w, 1e-11);
    mech_evaluate(MechId::Mixed, 4.0, 5.0, 0, mixedU, v);
    mech_evaluate(MechId::Uncompetitive, 4.0, 5.0, 0, three, w);
    CHECK_REL(v, w, 1e-11);
    mech_evaluate(MechId::Mixed, 4.0, 5.0, 0, mixedN, v);
    mech_evaluate(MechId::Noncompetitive, 4.0, 5.0, 0, three, w);
    CHECK_REL(v, w, 1e-14);
    // Ping-pong double-reciprocal lines are parallel: 1/v against 1/[A] has
    // slope KmA/Vmax at every [B]; sequential ones are not.
    auto slope = [](MechId id, const std::vector<double>& p, double b) {
        double v1 = 0.0, v2 = 0.0;
        mech_evaluate(id, 1.0, b, 0, p, v1);
        mech_evaluate(id, 2.0, b, 0, p, v2);
        return (1.0 / v1 - 1.0 / v2) / (1.0 - 0.5);
    };
    CHECK_REL(slope(MechId::PingPong, three, 0.5), 0.2, 1e-12);
    CHECK_REL(slope(MechId::PingPong, three, 50.0), 0.2, 1e-12);
    const std::vector<double> seq = {4.0, 2.0, 3.0, 10.0};
    CHECK_REL(slope(MechId::Sequential, seq, 0.5), 0.2 * (1.0 + 4.0 * 3.0 / (2.0 * 0.5)), 1e-12);
    // Morrison: half the enzyme's rate is left at IC50 = Et/2 + Ki,app, and
    // it becomes ordinary inhibition when Ki,app is far above [E]t.
    const std::vector<double> mor = {3.0, 10.0};
    mech_evaluate(MechId::Morrison, 20.0 + 3.0, 0, 40.0, mor, v);
    CHECK_REL(v, 5.0, 1e-12);
    const std::vector<double> loose = {1e6, 10.0};
    mech_evaluate(MechId::Morrison, 5e5, 0, 1e-3, loose, v);
    mech_evaluate(MechId::SimpleBinding, 5e5, 0, 0, loose, w);
    CHECK_REL(v, w, 1e-8);
    // The bell's top, and an optimum halfway between its pKas.
    const std::vector<double> bell = {6.0, 8.0, 12.0};
    mech_evaluate(MechId::PhBell, 7.0, 0, 0, bell, v);
    CHECK_REL(v, 12.0 / 1.2, 1e-12);
    // A progress curve satisfies Vmax t = P + Km ln([S]0 / ([S]0 - P)), and
    // goes on to completion far above Km without overflowing.
    const std::vector<double> prog = {4.0, 1.5};
    for (double t : {0.5, 3.0, 10.0}) {
        mech_evaluate(MechId::Progress, t, 20.0, 0, prog, v);
        CHECK_REL(v + 4.0 * std::log(20.0 / (20.0 - v)), 1.5 * t, 1e-12);
    }
    mech_evaluate(MechId::Progress, 0.0, 20.0, 0, prog, v);
    CHECK_NEAR(v, 0.0, 1e-13);
    const std::vector<double> far = {1e-3, 1.0};
    CHECK(mech_evaluate(MechId::Progress, 10.0, 5000.0, 0, far, v));
    CHECK_REL(v + 1e-3 * std::log(5000.0 / (5000.0 - v)), 10.0, 1e-9);
    CHECK(mech_evaluate(MechId::Progress, 6000.0, 5000.0, 0, far, v));
    CHECK_REL(v, 5000.0, 1e-9);
}

TEST_CASE(mech_wright_omega, "mechanisms: the omega function") {
    for (double u : {-100.0, -39.0, -5.0, -1.0, 0.0, 1.0, 2.5, 40.0, 1e6}) {
        const double w = wright_omega(u);
        if (u > -300.0) CHECK_NEAR(w + std::log(w), u, 1e-12 * std::max(1.0, std::fabs(u)));
    }
    CHECK_REL(wright_omega(1.0), 1.0, 1e-15);
    CHECK_REL(wright_omega(0.0), 0.5671432904097838, 1e-14);  // W(1)
}

TEST_CASE(mech_numpy, "mechanisms: every equation's fit matches numpy's") {
    for (const auto& c : reference::cases()) {
        const auto data = observations(c);
        for (const auto& ref : c.fits) {
            const MechFit f = fit_mechanism(ref.id, data, c.weighting, c.constant);
            CHECK(f.ok);
            CHECK(f.lsq.p.size() == ref.p.size());
            if (f.lsq.p.size() != ref.p.size()) continue;
            CHECK_REL(f.lsq.wsse, ref.wsse, 1e-9);
            for (size_t j = 0; j < ref.p.size(); ++j) {
                CHECK_NEAR(f.lsq.p[j], ref.p[j], 1e-4 * ref.sd[j]);
                CHECK_REL(f.lsq.sd[j], ref.sd[j], 1e-5);
            }
        }
    }
}

TEST_CASE(mech_published, "mechanisms: the new fitter reproduces the published Michaelis-Menten fits") {
    // Puromycin, treated (Bates & Watts 1988), and NIST StRD Misra1d with its
    // certified values: see test_validation.cpp.
    const auto puro = observations({0.02, 0.02, 0.06, 0.06, 0.11, 0.11, 0.22, 0.22, 0.56, 0.56, 1.10, 1.10}, {},
                                   {76, 47, 97, 107, 123, 139, 159, 152, 191, 201, 207, 200});
    const MechFit f = fit_mechanism(MechId::MichaelisMenten, puro, Weighting::None);
    CHECK(f.ok);
    CHECK_REL(f.lsq.p[0], 0.06412128168, 1e-6);
    CHECK_REL(f.lsq.p[1], 212.6837431, 1e-6);
    CHECK_REL(f.lsq.sd[0], 0.008280949498, 1e-6);
    CHECK_REL(f.lsq.sd[1], 6.94715516, 1e-6);
    CHECK_NEAR(f.residualSd, 10.9337, 1e-4);

    const auto misra = observations(
        {77.6, 114.9, 141.1, 190.8, 239.9, 289.0, 332.8, 378.4, 434.8, 477.3, 536.8, 593.1, 689.1, 760.0}, {},
        {10.07, 14.73, 17.94, 23.93, 29.61, 35.18, 40.02, 44.82, 50.76, 55.05, 61.01, 66.40, 75.47, 81.78});
    const MechFit m = fit_mechanism(MechId::MichaelisMenten, misra, Weighting::None);
    const double b2 = 3.0227324449e-4;
    CHECK(m.ok);
    CHECK_REL(m.lsq.p[0], 1.0 / b2, 1e-8);
    CHECK_REL(m.lsq.p[1], 4.3736970754e2, 1e-8);
    CHECK_REL(m.lsq.sd[0], 2.9334354479e-6 / (b2 * b2), 1e-7);
    CHECK_REL(m.lsq.sd[1], 3.6489174345, 1e-7);
    CHECK_REL(m.lsq.wsse, 5.6419295283e-2, 1e-9);
}

TEST_CASE(mech_selection, "mechanisms: the data rule out wrong equations, and not the true one") {
    for (const auto& c : reference::cases()) {
        const Study study = mech_def(c.truth).study;
        const auto cmp = compare_mechanisms(study, observations(c), c.weighting, c.constant);
        CHECK(cmp.rows.size() == mechanisms_of(study).size());
        CHECK(cmp.rows.front().deltaAicc == 0.0);
        double sum = 0.0;
        for (const auto& r : cmp.rows) sum += r.akaikeWeight;
        CHECK_NEAR(sum, 1.0, 1e-12);
        const MechComparison::Row* truth = nullptr;
        for (const auto& r : cmp.rows)
            if (r.fit.id == c.truth) truth = &r;
        CHECK(truth);
        if (!truth) continue;
        // The true equation may lose to a more general one by chance (AICc
        // takes it about one time in ten), but not by much.
        for (const auto& test : truth->tests) CHECK(test.p > 0.001);
        for (const auto& r : cmp.rows) {
            bool general = r.fit.id == c.truth;
            for (const auto& w : mech_def(c.truth).within) general = general || w.id == r.fit.id;
            if (!general && c.truth != MechId::MichaelisMenten) CHECK(r.deltaAicc > truth->deltaAicc + 10.0);
        }
    }
}

TEST_CASE(mech_calibration, "mechanisms: 95% intervals and the F test hold up over many experiments") {
    // 120 simulated ping-pong experiments, 1.5% noise. Over 1000 the
    // intervals covered the truth 94.9% of the time and the F test rejected
    // it 3.1% of the time; the limits here leave room for chance.
    std::mt19937 rng(7);
    auto gauss = [&rng]() {
        const double u = (static_cast<double>(rng()) + 1.0) / 4294967297.0;
        const double v = (static_cast<double>(rng()) + 1.0) / 4294967297.0;
        return std::sqrt(-2.0 * std::log(u)) * std::cos(6.283185307179586 * v);
    };
    const std::vector<double> truth = {1.5, 3.0, 10.0};
    std::vector<Obs> exact;
    double top = 0.0;
    for (double b : {1.0, 2.0, 5.0, 10.0})
        for (double a : {0.5, 1.0, 2.0, 4.0, 8.0}) {
            double v = 0.0;
            mech_evaluate(MechId::PingPong, a, b, 0.0, truth, v);
            exact.push_back({a, b, v});
            top = std::max(top, v);
        }
    int covered = 0, intervals = 0, rejected = 0;
    const int sims = 120;
    for (int s = 0; s < sims; ++s) {
        auto d = exact;
        for (auto& o : d) o.y += 0.015 * top * gauss();
        const auto cmp = compare_mechanisms(Study::TwoSubstrates, d, Weighting::None);
        for (const auto& r : cmp.rows) {
            if (r.fit.id != MechId::PingPong) continue;
            for (size_t j = 0; j < truth.size(); ++j) {
                ++intervals;
                if (r.fit.params[j].lo <= truth[j] && truth[j] <= r.fit.params[j].hi) ++covered;
            }
            if (!r.tests.empty() && r.tests[0].p < 0.05) ++rejected;
        }
    }
    CHECK(intervals == 3 * sims);
    const double cover = static_cast<double>(covered) / intervals;
    CHECK(cover > 0.89 && cover < 0.99);
    CHECK(rejected <= 13);  // expected 3 to 6 of 120
}

TEST_CASE(mech_f_test, "mechanisms: the extra sum of squares F test") {
    for (const auto& c : reference::cases()) {
        if (c.truth != MechId::Competitive) continue;
        const auto cmp = compare_mechanisms(Study::Inhibition, observations(c), c.weighting);
        const MechComparison::Row *comp = nullptr, *mixed = nullptr, *unc = nullptr;
        for (const auto& r : cmp.rows) {
            if (r.fit.id == MechId::Competitive) comp = &r;
            if (r.fit.id == MechId::Uncompetitive) unc = &r;
            if (r.fit.id == MechId::Mixed) mixed = &r;
        }
        CHECK(comp && mixed && unc);
        if (!comp || !mixed || !unc) return;
        CHECK(comp->tests.size() == 1 && comp->tests[0].against == MechId::Mixed && comp->tests[0].edge);
        const double f = (comp->fit.lsq.wsse - mixed->fit.lsq.wsse) / (mixed->fit.lsq.wsse / mixed->fit.lsq.dof);
        CHECK_REL(comp->tests[0].f, f, 1e-12);
        CHECK(comp->tests[0].dfn == 1 && comp->tests[0].dfd == 20);
        CHECK_REL(comp->tests[0].p, f_upper_p(f, 1, 20), 1e-12);
        CHECK(comp->tests[0].p > 0.05);  // competitive is enough
        CHECK(unc->tests[0].p < 1e-6);   // uncompetitive is not
        CHECK(mixed->tests.empty());
    }
}

TEST_CASE(mech_undetermined, "mechanisms: a constant the data do not limit is reported, not given a value") {
    // The mixed equation on uncompetitive data, and the sequential one on
    // ping-pong data: the extra constant runs to its bound, the fit is no
    // better than the true equation's, and the F test says so.
    for (const auto& c : reference::cases()) {
        const bool unc = c.truth == MechId::Uncompetitive, pp = c.truth == MechId::PingPong;
        if (!unc && !pp) continue;
        const auto data = observations(c);
        const MechFit simple = fit_mechanism(c.truth, data, c.weighting);
        const MechFit general = fit_mechanism(unc ? MechId::Mixed : MechId::Sequential, data, c.weighting);
        const auto& extra = param(general, unc ? "Kic" : "KiA");
        CHECK(extra.atBound);
        CHECK(std::isnan(extra.sd));
        CHECK_REL(general.lsq.wsse, simple.lsq.wsse, 1e-6);
        CHECK(general.lsq.dof == simple.lsq.dof - 1);
        for (const auto& name : {"Vmax"}) CHECK_REL(param(general, name).value, param(simple, name).value, 1e-4);
    }
}

TEST_CASE(mech_runaway, "mechanisms: constants that grow without limit together are reported") {
    // Sequential data (hexokinase-like constants, on the design of renz's
    // hk data set), fitted with the ping-pong equation and 1/Y^2 weights:
    // Vmax and both Km grow without limit while their ratios settle, so
    // none reaches its bound, and none has a finite SD.
    const std::vector<double> p = {0.329, 0.420, 0.067, 8.32};
    std::vector<Obs> d;
    for (double b : {0.033, 0.04, 0.05, 0.067, 0.1})
        for (double a : {0.1, 0.15, 0.2, 0.33, 1.0}) {
            double v = 0.0;
            mech_evaluate(MechId::Sequential, a, b, 0.0, p, v);
            d.push_back({a, b, v * (1.0 + 0.01 * (static_cast<int>(a * 100 + b * 1000) % 3 - 1))});
        }
    const MechFit f = fit_mechanism(MechId::PingPong, d, Weighting::InverseY2);
    bool flagged = false;
    for (const auto& q : f.params) {
        CHECK(std::isfinite(q.sd) || q.atBound);
        flagged = flagged || q.atBound;
    }
    CHECK(flagged);
    // Every reference fit: a constant without a finite SD is flagged.
    for (const auto& c : reference::cases())
        for (const auto& w : {Weighting::None, Weighting::InverseY2})
            for (MechId id : mechanisms_of(mech_def(c.truth).study)) {
                if (w != Weighting::None && c.truth == MechId::Progress) continue;
                for (const auto& q : fit_mechanism(id, observations(c), w, c.constant).params)
                    CHECK(std::isfinite(q.sd) || q.atBound);
            }
}

TEST_CASE(mech_weights, "mechanisms: weights") {
    const std::vector<Obs> d = {{1, 0, 2}, {1, 0, 4}, {2, 0, 10}, {2, 0, 14}};
    auto w = make_weights(d, Weighting::None);
    CHECK(w == std::vector<double>(4, 1.0));
    w = make_weights(d, Weighting::InverseY);
    CHECK_REL(w[0] / w[2], 5.0, 1e-12);
    w = make_weights(d, Weighting::InverseY2);
    CHECK_REL(w[0] / w[2], 25.0, 1e-12);
    CHECK_REL(w[0] + w[1] + w[2] + w[3], 4.0, 1e-12);
    // SDs sqrt(2) and sqrt(8): variances in the ratio 1 to 4.
    w = make_weights(d, Weighting::ReplicateSd);
    CHECK_REL(w[0] / w[2], 4.0, 1e-12);
    CHECK(w[0] == w[1]);
    std::string why;
    CHECK(make_weights(std::vector<Obs>{{1, 0, 0}, {2, 0, 1}}, Weighting::InverseY, &why).empty() && !why.empty());
    why.clear();
    CHECK(make_weights(std::vector<Obs>{{1, 0, 1}, {2, 0, 1}}, Weighting::ReplicateSd, &why).empty() && !why.empty());
    why.clear();
    CHECK(make_weights(std::vector<Obs>{{1, 0, 1}, {1, 0, 1}}, Weighting::ReplicateSd, &why).empty() && !why.empty());
    // A fit reports it.
    const std::vector<Obs> zero = {{1, 0, 0}, {2, 0, 1}, {3, 0, 2}, {4, 0, 2.5}};
    const MechFit f = fit_mechanism(MechId::MichaelisMenten, zero, Weighting::InverseY2);
    CHECK(!f.ok && f.params.empty() && !f.message.empty());
}

TEST_CASE(mech_intervals, "mechanisms: confidence intervals, AICc and R squared") {
    // Student's t table, 95% two-tailed.
    CHECK_NEAR(t_critical(0.95, 1), 12.7062, 5e-5);
    CHECK_NEAR(t_critical(0.95, 5), 2.5706, 5e-5);
    CHECK_NEAR(t_critical(0.95, 10), 2.2281, 5e-5);
    CHECK_NEAR(t_critical(0.95, 30), 2.0423, 5e-5);
    CHECK_NEAR(t_critical(0.99, 10), 3.1693, 5e-5);
    CHECK(std::isnan(t_critical(0.95, 0)));

    const auto& c = reference::cases()[3];  // Hill data
    const auto data = observations(c);
    const MechFit f = fit_mechanism(MechId::Hill, data, c.weighting);
    const double t = t_critical(0.95, f.lsq.dof);
    for (const auto& p : f.params) {
        CHECK_REL(p.hi - p.lo, 2.0 * t * p.sd, 1e-12);
        CHECK_REL(0.5 * (p.hi + p.lo), p.value, 1e-12);
    }
    // AICc = n ln(SSE/n) + 2k + 2k(k+1)/(n-k-1), k parameters and the variance.
    const double n = 8.0, k = 4.0;
    CHECK_REL(f.aicc, n * std::log(f.lsq.wsse / n) + 2 * k + 2 * k * (k + 1) / (n - k - 1), 1e-12);
    double mean = 0.0, tot = 0.0;
    for (const auto& o : data) mean += o.y / n;
    for (const auto& o : data) tot += (o.y - mean) * (o.y - mean);
    CHECK_REL(f.r2, 1.0 - f.lsq.wsse / tot, 1e-12);
    // Too few points for AICc, then too few to fit at all.
    const std::vector<Obs> few(data.begin() + 2, data.begin() + 6);
    CHECK(std::isnan(fit_mechanism(MechId::Hill, few, Weighting::None).aicc));
    CHECK(!fit_mechanism(MechId::Hill, std::vector<Obs>(few.begin(), few.begin() + 3), Weighting::None).ok);
}

TEST_CASE(mech_turnover, "mechanisms: kcat and kcat/Km, with the parameters' covariance") {
    const auto& c = reference::cases()[1];
    const auto data = observations(c);
    const MechFit f = fit_mechanism(MechId::MichaelisMenten, data, Weighting::None);
    const auto d = turnover(f, 0.02);
    CHECK(d.size() == 2);
    CHECK_REL(d[0].value, f.lsq.p[1] / 0.02, 1e-12);
    CHECK_REL(d[0].sd, f.lsq.sd[1] / 0.02, 1e-12);
    CHECK_REL(d[1].value, f.lsq.p[1] / (f.lsq.p[0] * 0.02), 1e-12);
    // kcat/Km is the same whatever the parameters: fit v = k S / (1 + S/Km)
    // by numeric search of its own standard error from the covariance.
    const double g0 = -d[1].value / f.lsq.p[0], g1 = d[1].value / f.lsq.p[1];
    const double var = g0 * g0 * f.lsq.cov(0, 0) + g1 * g1 * f.lsq.cov(1, 1) + 2 * g0 * g1 * f.lsq.cov(0, 1);
    CHECK_REL(d[1].sd, std::sqrt(var), 1e-12);
    // Km and Vmax rise and fall together, so kcat/Km is better known than
    // the errors of the two, taken as independent, would make it.
    CHECK(d[1].sd / d[1].value < std::hypot(f.lsq.sd[0] / f.lsq.p[0], f.lsq.sd[1] / f.lsq.p[1]));
    CHECK(turnover(f, 0.0).empty());
    // Two substrates: a constant for each.
    for (const auto& r : reference::cases())
        if (r.truth == MechId::PingPong) CHECK(turnover(fit_mechanism(MechId::PingPong, observations(r), r.weighting), 1.0).size() == 3);
    // No Vmax, no kcat.
    for (const auto& r : reference::cases())
        if (r.truth == MechId::Inactivation)
            CHECK(turnover(fit_mechanism(MechId::Inactivation, observations(r), r.weighting), 1.0).empty());
}

TEST_CASE(mech_cheng_prusoff, "mechanisms: Ki from an IC50") {
    // The IC50 of each kind of inhibitor, found from its own equation.
    const double km = 2.0, ki = 3.0, s = 5.0;
    const std::vector<double> p = {km, ki, 10.0};
    for (MechId id : {MechId::Competitive, MechId::Uncompetitive, MechId::Noncompetitive}) {
        double v0 = 0.0;
        mech_evaluate(id, s, 0.0, 0.0, p, v0);
        double lo = 0.0, hi = 1e4;
        for (int k = 0; k < 200; ++k) {
            const double mid = 0.5 * (lo + hi);
            double v = 0.0;
            mech_evaluate(id, s, mid, 0.0, p, v);
            (v > 0.5 * v0 ? lo : hi) = mid;
        }
        CHECK_REL(cheng_prusoff(id, lo, s, km), ki, 1e-9);
    }
    CHECK(std::isnan(cheng_prusoff(MechId::Mixed, 1.0, s, km)));
}

TEST_CASE(mech_eyring, "mechanisms: Eyring activation parameters and Q10") {
    // Exact data: k = (kB T/h) exp(dS/R) exp(-dH/RT), dH 50 kJ/mol, dS -40 J/(mol K).
    std::vector<Obs> k;
    for (double c : {5.0, 15.0, 25.0, 35.0, 45.0}) {
        const double t = c + 273.15;
        k.push_back({c, 0.0, 2.0836619123327573e10 * t * std::exp(-40.0 / 8.314462618 - 50000.0 / (8.314462618 * t))});
    }
    const Eyring e = eyring(k, 25.0);
    CHECK(e.ok);
    CHECK_REL(e.dH, 50.0, 1e-9);
    CHECK_REL(e.dS, -40.0, 1e-8);
    CHECK_REL(e.dG, 50.0 + 298.15 * 0.040, 1e-9);
    CHECK_REL(e.ea, 50.0 + 8.314462618 * 298.15 / 1000.0, 1e-9);
    CHECK_REL(e.q10, k[3].y / k[2].y, 1e-9);
    // dG near the middle of the data is far better known than dH and T dS.
    k[0].y *= 1.05;
    k[3].y *= 0.97;
    const Eyring noisy = eyring(k, 25.0);
    CHECK(noisy.sdDG < 0.1 * noisy.sdDH);
    k[0].y = 0.0;
    CHECK(!eyring(k, 25.0).ok);
    CHECK(!eyring(std::vector<Obs>(k.begin() + 1, k.begin() + 3), 25.0).ok);

    // Ea from Eyring agrees with the Arrhenius fit of the Bell et al. GAPDH
    // data to the difference of the two equations, RT, at mid-range.
    const std::vector<double> temps = {5, 10, 15, 20, 25, 30, 35};
    std::vector<Point> arr;
    std::vector<Obs> rates;
    for (double c : temps) {
        const double v = 3.0e8 * std::exp(-54000.0 / (8.314462618 * (c + 273.15)));
        arr.push_back({c, std::log10(v)});
        rates.push_back({c, 0.0, v});
    }
    AnalysisRequest req;
    req.model = ModelId::Arrhenius;
    req.data = arr;
    req.params = default_param_settings(ModelId::Arrhenius);
    const auto out = analyse(req);
    CHECK(out.analysis.has_value());
    if (out.analysis) CHECK_NEAR(eyring(rates, 20.0).ea, out.analysis->fit.p[1] * kKjPerKcal, 0.05);
}

TEST_CASE(mech_initial_rate, "mechanisms: the initial rate of a progress curve") {
    // A straight line uses every point.
    std::vector<Obs> line;
    for (int i = 0; i < 12; ++i) line.push_back({i * 0.5, 0.0, 0.1 + 0.4 * i * 0.5});
    auto r = initial_rate(line, 2.0);
    CHECK(r.ok && r.points == 12);
    CHECK_REL(r.rate, 0.2, 1e-9);
    // A curve that bends uses its start, with a slope near the true rate,
    // Vmax [S]0 / (Km + [S]0), which the whole curve's slope is far from.
    const std::vector<double> p = {4.0, 1.5};
    std::vector<Obs> curve;
    for (int i = 0; i < 60; ++i) {
        double v = 0.0;
        mech_evaluate(MechId::Progress, i * 0.25, 10.0, 0.0, p, v);
        curve.push_back({i * 0.25, 0.0, v + 0.01 * ((i * 7) % 5 - 2)});
    }
    r = initial_rate(curve);
    const double truth = 1.5 * 10.0 / 14.0;
    CHECK(r.ok && r.points >= 5 && r.points < 60);
    CHECK_NEAR(r.rate, truth, 0.05 * truth);
    CHECK(!initial_rate(std::vector<Obs>(curve.begin(), curve.begin() + 4)).ok);
    CHECK(!initial_rate(curve, 0.0).ok);
    // Every reading at one time.
    CHECK(!initial_rate(std::vector<Obs>(6, Obs{1.0, 0.0, 2.0})).ok);
}

TEST_CASE(mech_lsq_edges, "mechanisms: the fitter at its limits") {
    // y = p: nothing to fit where it can't be evaluated.
    LsqProblem pr;
    pr.points = 3;
    pr.y = {1.0, 2.0, 3.0};
    pr.lower = {0.0};
    pr.upper = {10.0};
    pr.predict = [](int, std::span<const double>, double&, std::span<double>) { return false; };
    LsqResult r = lsq_fit(pr, {1.0});
    CHECK(!r.converged && !r.message.empty() && std::isnan(r.sd[0]));
    // The mean, 2, and its standard error.
    pr.predict = [](int, std::span<const double> p, double& v, std::span<double> g) {
        v = p[0];
        g[0] = 1.0;
        return true;
    };
    r = lsq_fit(pr, {7.0});
    CHECK(r.converged && !r.atBound[0]);
    CHECK_REL(r.p[0], 2.0, 1e-9);
    CHECK_REL(r.sd[0], std::sqrt(1.0 / 3.0), 1e-12);
    // With a lower bound above the mean, it stays at the bound.
    pr.lower = {4.0};
    r = lsq_fit(pr, {5.0});
    CHECK(r.converged && r.atBound[0] && r.p[0] == 4.0 && std::isnan(r.sd[0]));
    // Derivatives too large to square: no step can be found.
    pr.lower = {0.0};
    pr.predict = [](int, std::span<const double> p, double& v, std::span<double> g) {
        v = p[0];
        g[0] = 1e200;
        return true;
    };
    r = lsq_fit(pr, {7.0});
    CHECK(!r.converged && r.p[0] == 7.0 && std::isnan(r.sd[0]));
    // Dependent columns have no linear solution; no data, neither.
    std::vector<double> b;
    CHECK(!linear_lsq({{1.0, 2.0}, {2.0, 4.0}, {3.0, 6.0}}, {1.0, 2.0, 3.0}, {1.0, 1.0, 1.0}, b));
    CHECK(!linear_lsq({}, {}, {}, b));
}

TEST_CASE(mech_errors, "mechanisms: what can't be fitted says why") {
    const std::vector<Obs> d = {{1, 0, 9}, {2, 0, 8}, {5, 0, 6}, {10, 0, 4}, {20, 0, 2}};
    MechFit f = fit_mechanism(MechId::Morrison, d, Weighting::None, 0.0);
    CHECK(!f.ok && !f.message.empty());
    f = fit_mechanism(MechId::Progress, d, Weighting::None);
    CHECK(!f.ok && !f.message.empty());
    const auto cmp = compare_mechanisms(Study::Progress, d, Weighting::None);
    CHECK(cmp.rows.empty() && !cmp.error.empty());
    CHECK(compare_mechanisms(Study::Inhibition, {}, Weighting::None).rows.empty());
}
