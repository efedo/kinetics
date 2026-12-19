// Version 4's additions to v3.51's fits: the substrate inhibition equation,
// weights, the parameters' covariance and confidence intervals, R squared
// and AICc, kcat and kcat/Km, activation parameters from an Arrhenius fit,
// and the saved analysis and reports that carry them.
//
// The weighted and substrate-inhibition fits, and the covariance, are
// checked against numpy (tests/reference/version4_numpy.py, which shares no
// code with this library).

#include <cmath>
#include <string>
#include <vector>

#include "core/analysis.hpp"
#include "core/import.hpp"
#include "core/project.hpp"
#include "core/report.hpp"
#include "core/stats.hpp"

#include "check.hpp"
#include "helpers.hpp"
#include "version4_reference.hpp"

using namespace kin;
using namespace test;

TEST_CASE(linear_offset, "linear: translating X and Y preserves the slope, residuals and correlation") {
    std::vector<Point> line;
    for (int i = 0; i < 6; ++i) line.push_back({1e8 + i, 1.0 + 2 * i});
    const auto a = must_analyse(request(ModelId::Linear, line));
    CHECK(a.fit.p[1] == 2.0 && a.fit.p[0] == -199999999.0);
    CHECK(a.linear->r == 1.0 && a.r2 == 1.0);
    CHECK(a.fit.sse == 0 && a.fit.stdDev == 0 && a.linear->msError == 0);
    CHECK(a.residualTests.sequence == "000000");
    for (const auto r : a.resid) CHECK(r == 0.0);
    const auto report = format_report(a, {}, {});
    CHECK(report.find("Intercept: -199999999") != std::string::npos);
    CHECK(report.find("The line fits exactly") != std::string::npos);
    for (int i = 0; i < 6; ++i)
        CHECK(report.find(std::to_string(100000000 + i)) != std::string::npos);

    std::vector<Point> replicate = {{0, 1}, {1, 3}, {1, 4}, {2, 6}, {4, 10}, {5, 11}};
    const auto original = must_analyse(request(ModelId::Linear, replicate));
    for (auto& p : replicate) {
        p.x = 1e8 + p.x / 1024;
        p.y -= 1e12;
    }
    const auto shifted = must_analyse(request(ModelId::Linear, replicate));
    CHECK_NEAR(shifted.linear->slope / 1024, original.linear->slope, 1e-12);
    CHECK_NEAR(shifted.linear->r, original.linear->r, 1e-12);
    CHECK_NEAR(shifted.fit.sse, original.fit.sse, 1e-12);
    CHECK_NEAR(shifted.linear->msError * shifted.fit.dof, shifted.fit.sse, 1e-12);
    CHECK_NEAR(shifted.linear->ssPureError, original.linear->ssPureError, 1e-12);
    CHECK_NEAR(shifted.r2, original.r2, 1e-12);
    const auto shiftedReport = format_report(shifted, {}, {});
    CHECK(shiftedReport.find("-999999999999") != std::string::npos);
    CHECK(shiftedReport.find("-999999999989") != std::string::npos);
    const auto horizontal = must_analyse(request(ModelId::Linear, {{1, 2}, {2, 2}, {3, 2}}));
    CHECK(format_report(horizontal, {}, {}).find("Slope: 0") != std::string::npos);
    CHECK(!horizontal.predict_x(2));
    CHECK_NEAR(shifted.predict(1e8), original.predict(0) - 1e12, 0.0002);
    CHECK_NEAR(shifted.predict_x(-1e12 + 1).value(), 1e8 + original.predict_x(1).value() / 1024, 1e-7);
    for (size_t i = 0; i < original.resid.size(); ++i) CHECK_NEAR(shifted.resid[i], original.resid[i], 1e-12);
    CHECK(!analyse(request(ModelId::Linear, {{-1e300, 1}, {0, 2}, {1e300, 3}})).analysis);
    // The sums are finite, but the uncertainty on this scale overflows.
    CHECK(!analyse(request(ModelId::Linear, {{0, 1e100}, {1e-150, 0}, {2e-150, 1e100}})).analysis);
}

TEST_CASE(compare_eligibility, "comparison: no weights for insufficient data or unfinished fits") {
    auto req = request(ModelId::MichaelisMenten, {{1, 1}, {2, 3}, {3, 6}, {4, 7}});
    using Ranking = EquationComparison::Ranking;
    CHECK(compare_equations(req).ranking() == Ranking::Insufficient);
    for (const auto& row : compare_equations(req).rows) {
        CHECK(std::isnan(row.deltaAicc) && std::isnan(row.akaikeWeight));
    }
    req.data.push_back({5, 8});  // only Michaelis-Menten has enough points for AICc
    CHECK(compare_equations(req).ranking() == Ranking::Insufficient);
    for (const auto& row : compare_equations(req).rows)
        CHECK(std::isnan(row.deltaAicc) && std::isnan(row.akaikeWeight));
    req.data = {{0.5, 1.6583}, {1, 2.7949}, {1.5, 3.5981}, {2, 4.4805}, {3, 5.5706},
                {4, 5.8148}, {6, 6.8661}, {8, 7.6587}, {12, 8.4348}, {16, 8.8326}};
    auto comparison = compare_equations(req);
    CHECK(comparison.ranking() == Ranking::Clear);
    comparison.rows[1].deltaAicc = 0.0;
    CHECK(comparison.ranking() == Ranking::Unclear);
    comparison.rows[1].deltaAicc = 1.999;
    CHECK(comparison.ranking() == Ranking::Unclear);
    req.maxIterations = 1;
    CHECK(compare_equations(req).ranking() == Ranking::Insufficient);
    for (const auto& row : compare_equations(req).rows) {
        CHECK(std::isnan(row.deltaAicc) && std::isnan(row.akaikeWeight));
        CHECK(row.tests.empty());
    }
}

namespace {

std::vector<Point> points_of(const reference::Case& c) {
    std::vector<Point> out;
    for (size_t i = 0; i < c.x.size(); ++i) out.push_back({c.x[i], c.y[i]});
    return out;
}

// The first reference case of `truth` with weights `w` (with `points`, when given).
const reference::Case& reference_case(ModelId truth, Weighting w, size_t points = 0) {
    for (const auto& c : reference::cases())
        if (c.truth == truth && c.weighting == w && (points == 0 || c.x.size() == points)) return c;
    std::abort();
}

const reference::Fit& reference_fit(const reference::Case& c, ModelId id) {
    for (const auto& f : c.fits)
        if (f.id == id) return f;
    std::abort();
}

// Puromycin, treated (Bates & Watts 1988): duplicates at every concentration.
std::vector<Point> puromycin() {
    const std::vector<double> x = {0.02, 0.02, 0.06, 0.06, 0.11, 0.11, 0.22, 0.22, 0.56, 0.56, 1.10, 1.10};
    const std::vector<double> y = {76, 47, 97, 107, 123, 139, 159, 152, 191, 201, 207, 200};
    std::vector<Point> out;
    for (size_t i = 0; i < x.size(); ++i) out.push_back({x[i], y[i]});
    return out;
}

}  // namespace

// ---------------------------------------------------------------------------
// Substrate inhibition

TEST_CASE(v4_substrate_inhibition_equation, "version 4: substrate inhibition values, derivatives and inverse") {
    const std::vector<double> p = {2.0, 8.0, 10.0};  // Km, Ksi, Vmax
    const auto id = ModelId::SubstrateInhibition;
    CHECK(model_from_letter('l') == id);
    CHECK(!in_v351(id));
    CHECK_REL(evaluate(id, 4.0, p), 10.0 * 4.0 / (2.0 + 4.0 + 2.0), 1e-15);
    CHECK(evaluate(id, 0.0, p) == 0.0);
    CHECK(std::isnan(evaluate(id, 1.0, std::vector<double>{2.0, 0.0, 10.0})));
    CHECK(std::isnan(evaluate(id, -1.0, std::vector<double>{0.5, 2.0, 10.0})));  // a zero denominator
    // Very large Ksi: Michaelis-Menten.
    CHECK_REL(evaluate(id, 3.0, std::vector<double>{2.0, 1e15, 10.0}), evaluate(ModelId::MichaelisMenten, 3.0, std::vector<double>{2.0, 10.0}), 1e-12);
    // Derivatives against central differences.
    std::vector<double> d(3);
    for (double x : {0.5, 3.0, 20.0}) {
        CHECK(gradient(id, x, p, d));
        for (size_t j = 0; j < 3; ++j) {
            auto lo = p, hi = p;
            const double h = 1e-6 * p[j];
            lo[j] -= h;
            hi[j] += h;
            CHECK_NEAR(d[j], (evaluate(id, x, hi) - evaluate(id, x, lo)) / (2.0 * h), 1e-7 * std::fabs(d[j]) + 1e-12);
        }
    }
    // The peak is at sqrt(Km Ksi) = 4, where v = Vmax / (1 + 2 sqrt(Km/Ksi)) = 20/3.
    const double peak = 10.0 / (1.0 + 2.0 * std::sqrt(2.0 / 8.0));
    // Below it, two [S] give each rate; the inverse gives the lower one.
    for (double x : {0.3, 1.0, 3.9}) CHECK_REL(*inverse(id, evaluate(id, x, p), p), x, 1e-12);
    const double v = evaluate(id, 16.0, p);
    CHECK(*inverse(id, v, p) < 4.0);
    CHECK_REL(evaluate(id, *inverse(id, v, p), p), v, 1e-12);
    CHECK(*inverse(id, 0.0, p) == 0.0);
    CHECK(!inverse(id, peak * 1.01, p).has_value());   // above the peak
    CHECK(!inverse(id, 12.0, p).has_value());          // above Vmax
    CHECK(!inverse(id, 10.0, p).has_value());          // Vmax itself
    // Its parameters: Ksi has X's unit, and is listed when fixed.
    CHECK(parameter_unit(id, Role::SubstrateKi, "uM", "uM/min") == "uM");
    auto params = default_param_settings(id);
    params[1].fixed = true;
    CHECK(model_description(id, params) == "Substrate inhibition/VARIABLE Vmax/FIXED Ksi");
}

TEST_CASE(v4_substrate_inhibition_fit, "version 4: substrate inhibition fits as numpy does") {
    const auto& c = reference_case(ModelId::SubstrateInhibition, Weighting::None);
    const auto& ref = reference_fit(c, ModelId::SubstrateInhibition);  // Km, Ksi, Vmax
    for (Method method : {Method::Marquardt, Method::GaussNewton}) {
        const Analysis a = must_analyse(request(ModelId::SubstrateInhibition, points_of(c), method));
        CHECK(a.fit.status == FitStatus::Converged);
        for (size_t j = 0; j < 3; ++j) {
            CHECK_NEAR(a.fit.p[j], ref.p[j], 1e-4 * ref.sd[j]);
            CHECK_REL(a.fit.sd[j], ref.sd[j], 1e-4);
        }
        CHECK_REL(a.fit.sse, ref.wsse, 1e-8);
    }
    // The automatic estimates start close.
    const Analysis a = must_analyse(request(ModelId::SubstrateInhibition, points_of(c)));
    for (size_t j = 0; j < 3; ++j) CHECK_NEAR(a.fit.initial[j], ref.p[j], 0.25 * ref.p[j]);
    // With too few usable points the estimates fall back to typical values,
    // and fixed values are kept.
    auto req = request(ModelId::SubstrateInhibition, {{0.0, 0.0}, {1.0, 2.0}, {2.0, 3.0}});
    req.params[0].fixed = true;
    req.params[0].value = 1.5;
    const auto out = analyse(req);
    CHECK(out.analysis.has_value());
    if (out.analysis) CHECK(out.analysis->fit.initial[0] == 1.5);
}

// ---------------------------------------------------------------------------
// Weights

TEST_CASE(v4_weights, "version 4: weights for the points") {
    const std::vector<Point> d = {{1, 2}, {1, 4}, {2, 10}, {2, 14}};
    CHECK(point_weights(d, Weighting::None) == std::vector<double>(4, 1.0));
    auto w = point_weights(d, Weighting::InverseY);
    CHECK_REL(w[0] / w[2], 5.0, 1e-12);
    w = point_weights(d, Weighting::InverseY2);
    CHECK_REL(w[0] / w[2], 25.0, 1e-12);
    CHECK_REL(w[0] + w[1] + w[2] + w[3], 4.0, 1e-12);
    w = point_weights(d, Weighting::ReplicateSd);  // variances 2 and 8
    CHECK_REL(w[0] / w[2], 4.0, 1e-12);
    CHECK(point_weights({}, Weighting::InverseY).empty());
    std::string why;
    CHECK(point_weights(std::vector<Point>{{1, 0}, {2, 1}}, Weighting::InverseY, &why).empty() && !why.empty());
    why.clear();
    CHECK(point_weights(std::vector<Point>{{1, 1}, {2, 1}}, Weighting::ReplicateSd, &why).empty() && !why.empty());
    why.clear();
    CHECK(point_weights(std::vector<Point>{{1, 1}, {1, 1}}, Weighting::ReplicateSd, &why).empty() && !why.empty());
    CHECK(std::string(weighting_name(Weighting::None)) == "none");
    CHECK(std::string(weighting_name(Weighting::InverseY)) == "1/Y");
    CHECK(std::string(weighting_name(Weighting::InverseY2)) == "1/Y^2");
    CHECK(std::string(weighting_name(Weighting::ReplicateSd)) == "1/SD^2");
}

TEST_CASE(v4_triplicates, "weights: zero scatter is independent of the decimal representation") {
    std::string why;
    for (double y : {3.0, 3.10, 3.14}) {
        std::vector<Point> d{{1, y}, {1, y}, {1, y}, {2, 4.6}, {2, 4.8}, {2, 4.7}};
        CHECK(point_weights(d, Weighting::ReplicateSd, &why).empty());
        CHECK(why.find("identical") != std::string::npos);
        d[1].y = std::nextafter(y, 4.0);
        const auto w = point_weights(d, Weighting::ReplicateSd);
        CHECK(w.size() == d.size());
        for (double v : w) CHECK(std::isfinite(v) && v > 0);
    }
    CHECK(point_weights(std::vector<Point>{{1, 1e200}}, Weighting::InverseY2).empty());
    CHECK(point_weights(std::vector<Point>{{1, 1e-200}}, Weighting::InverseY2).empty());
    CHECK(point_weights(std::vector<Point>{{1, 1e200}, {2, 1e-200}}, Weighting::InverseY).empty());
    const auto w = point_weights(std::vector<Point>{{1, 1e-308}, {2, 1e-308}}, Weighting::InverseY);
    CHECK(w == std::vector<double>(2, 1.0));
}

TEST_CASE(v4_weighted_fits, "version 4: weighted fits match numpy's") {
    for (Weighting w : {Weighting::InverseY2, Weighting::InverseY, Weighting::ReplicateSd}) {
        const auto& c = reference_case(ModelId::MichaelisMenten, w);
        const auto& ref = reference_fit(c, ModelId::MichaelisMenten);
        for (Method method : {Method::Marquardt, Method::GaussNewton}) {
            auto req = request(ModelId::MichaelisMenten, points_of(c), method);
            req.weighting = w;
            const Analysis a = must_analyse(req);
            CHECK(a.weights.size() == c.x.size());
            for (size_t j = 0; j < 2; ++j) {
                CHECK_NEAR(a.fit.p[j], ref.p[j], 1e-4 * ref.sd[j]);
                CHECK_REL(a.fit.sd[j], ref.sd[j], 1e-4);
            }
            CHECK_REL(a.fit.sse, ref.wsse, 1e-8);
            CHECK(a.notes.front().find("weights") != std::string::npos);
        }
    }
    // 1/SD^2 from Puromycin's duplicates (the reference above).
    auto req = request(ModelId::MichaelisMenten, puromycin());
    const auto& sdCase = reference_case(ModelId::MichaelisMenten, Weighting::ReplicateSd);
    for (size_t i = 0; i < req.data.size(); ++i) CHECK(sdCase.x[i] == req.data[i].x && sdCase.y[i] == req.data[i].y);
    req.weighting = Weighting::ReplicateSd;
    const Analysis a = must_analyse(req);
    // A large residual is judged on the weighted scale.
    for (size_t i = 0; i < a.data.size(); ++i)
        CHECK(a.largeResidual[i] == (std::sqrt(a.weights[i]) * std::fabs(a.resid[i]) >= 2.0 * a.fit.stdDev));
    // Weights that can't be made stop the analysis, saying why; linear
    // regression is not weighted, and says so.
    auto zero = request(ModelId::MichaelisMenten, {{0.0, 0.0}, {1.0, 2.0}, {2.0, 3.0}, {4.0, 3.5}});
    zero.weighting = Weighting::InverseY;
    const auto out = analyse(zero);
    CHECK(!out.analysis && !out.error.empty());
    auto lin = request(ModelId::Linear, {{0, 1}, {1, 3}, {2, 5.1}, {3, 6.9}});
    lin.weighting = Weighting::InverseY2;
    const Analysis l = must_analyse(lin);
    CHECK(l.weights.empty());
    CHECK(l.notes.front() == "Linear regression is not weighted: the weights were not used.");
}

// ---------------------------------------------------------------------------
// Covariance, intervals, R squared, AICc

TEST_CASE(v4_covariance_intervals, "version 4: the covariance, 95% intervals, R squared and AICc") {
    const Analysis a = must_analyse(request(ModelId::MichaelisMenten, puromycin()));
    // The covariance matches numpy's, and its diagonal the SDs.
    const auto& ref = reference_fit(reference_case(ModelId::MichaelisMenten, Weighting::None, 12), ModelId::MichaelisMenten);
    CHECK_REL(a.fit.cov(0, 1), ref.cov[1], 1e-6);
    CHECK_REL(a.fit.cov(0, 0), ref.cov[0], 1e-6);
    CHECK_REL(a.fit.cov(1, 1), ref.cov[3], 1e-6);
    CHECK(a.fit.cov(0, 1) == a.fit.cov(1, 0));
    CHECK_REL(std::sqrt(a.fit.cov(1, 1)), a.fit.sd[1], 1e-12);
    // 95% intervals: t(0.975, 10 df) = 2.2281.
    for (const auto& r : a.parameter_rows()) {
        CHECK_NEAR(r.hi - r.value, 2.2281 * r.sd, 1e-4 * r.sd);
        CHECK_REL(r.value - r.lo, r.hi - r.value, 1e-12);
    }
    // R squared and AICc, from their definitions.
    double mean = 0.0, tot = 0.0;
    for (const auto& p : a.data) mean += p.y / 12.0;
    for (const auto& p : a.data) tot += (p.y - mean) * (p.y - mean);
    CHECK_REL(a.r2, 1.0 - a.fit.sse / tot, 1e-12);
    CHECK_REL(a.aicc, 12.0 * std::log(a.fit.sse / 12.0) + 2.0 * 3 + 2.0 * 3 * 4 / (12.0 - 3 - 1), 1e-12);
    // A fixed parameter has no interval, and no covariance.
    auto req = request(ModelId::MichaelisMenten, puromycin());
    req.params[1].fixed = true;
    req.params[1].value = 210.0;
    const Analysis f = must_analyse(req);
    CHECK(std::isnan(f.parameter_rows()[1].lo) && f.fit.cov(1, 1) == 0.0 && f.fit.cov(0, 1) == 0.0);
    // Linear regression: R squared is r squared; too few points, no AICc.
    const Analysis l = must_analyse(request(ModelId::Linear, {{0, 1}, {1, 3}, {2, 5.1}, {3, 6.9}}));
    CHECK_REL(l.r2, l.linear->r * l.linear->r, 1e-12);
    CHECK(std::isnan(l.aicc));
    // A singular fit has no covariance either.
    auto flat = request(ModelId::MichaelisMenten, {{1, 0}, {2, 0}, {3, 0}, {4, 0}});
    flat.guess = GuessMode::Manual;
    flat.params[0].value = 1.0;
    flat.params[1].value = 1.0;
    const auto out = analyse(flat);
    if (out.analysis && std::isnan(out.analysis->fit.sd[0])) CHECK(std::isnan(out.analysis->fit.cov(0, 0)));
}

TEST_CASE(v4_t_critical, "version 4: Student's t critical values") {
    CHECK_NEAR(t_critical(0.95, 1), 12.7062, 5e-5);
    CHECK_NEAR(t_critical(0.95, 10), 2.2281, 5e-5);
    CHECK_NEAR(t_critical(0.99, 10), 3.1693, 5e-5);
    CHECK(std::isnan(t_critical(0.95, 0)));
}

// ---------------------------------------------------------------------------
// kcat and activation parameters

TEST_CASE(v4_derived_limits, "intervals: only quantities using a parameter at a bound lose their interval") {
    auto req = request(ModelId::MichaelisMenten, puromycin());
    req.enzyme = 0.5;
    auto a = must_analyse(req);
    a.request.params[0].max = a.fit.p[0];
    const auto rows = a.derived_quantities();
    CHECK(!rows[0].atBound && std::isfinite(rows[0].lo) && std::isfinite(rows[0].hi));
    CHECK(rows[1].atBound && std::isnan(rows[1].lo) && std::isnan(rows[1].hi));
    a = must_analyse(request(ModelId::Arrhenius, {{10, 0.1}, {15, 0.3}, {20, 0.4}, {25, 0.5}}));
    a.request.enzyme = 1;
    a.request.params[1].min = a.fit.p[1];
    const auto ea = a.parameter_rows().back();
    CHECK(ea.atBound && std::isnan(ea.hi));
    const auto activation = a.derived_quantities();
    CHECK(activation[0].atBound && activation[1].atBound && activation[3].atBound);
    CHECK(!activation[2].atBound && std::isfinite(activation[2].hi));
}

TEST_CASE(v4_turnover, "version 4: kcat and kcat/Km from the enzyme's concentration") {
    auto req = request(ModelId::MichaelisMenten, puromycin());
    CHECK(must_analyse(req).derived_quantities().empty());  // without [E]t
    req.enzyme = 0.5;
    req.rateTime = TimeUnit::Minute;
    const Analysis a = must_analyse(req);
    const auto d = a.derived_quantities();
    CHECK(d.size() == 2);
    const double km = a.fit.p[0], v = a.fit.p[1];
    CHECK(d[0].name == "kcat" && d[0].unit == "1/s" && d[0].derived);
    CHECK_REL(d[0].value, v / 0.5 / 60.0, 1e-12);
    CHECK_REL(d[0].sd, a.fit.sd[1] / 0.5 / 60.0, 1e-12);
    CHECK(d[1].name == "kcat/Km" && d[1].unit == "1/s per {x}");
    CHECK_REL(d[1].value, v / (km * 0.5 * 60.0), 1e-12);
    // Its SD from the delta method, written out: d/dKm = -k/Km, d/dVmax = k/Vmax.
    const double g0 = -d[1].value / km, g1 = d[1].value / v;
    const double var = g0 * g0 * a.fit.cov(0, 0) + g1 * g1 * a.fit.cov(1, 1) + 2.0 * g0 * g1 * a.fit.cov(0, 1);
    CHECK_REL(d[1].sd, std::sqrt(var), 1e-10);
    CHECK_REL(d[1].hi - d[1].value, 2.2281 * d[1].sd, 1e-4);
    // Per second and per hour.
    req.rateTime = TimeUnit::Second;
    CHECK_REL(must_analyse(req).derived_quantities()[0].value, v / 0.5, 1e-12);
    req.rateTime = TimeUnit::Hour;
    CHECK_REL(must_analyse(req).derived_quantities()[0].value, v / 0.5 / 3600.0, 1e-12);
    // The Hill equation's K0.5 is not a Km: kcat only. No Vmax: nothing.
    auto hill = request(ModelId::HillGt0, wobbly_data(model_cases()[1], 0.01));
    hill.enzyme = 1.0;
    CHECK(must_analyse(hill).derived_quantities().size() == 1);
    auto inh = request(ModelId::InhibitionLinear, wobbly_data(model_cases()[6], 0.01));
    inh.enzyme = 1.0;
    CHECK(must_analyse(inh).derived_quantities().empty());
    // Units.
    CHECK(fill_x_unit("1/s per {x}", "uM", "[S]") == "1/s per uM");
    CHECK(fill_x_unit("1/s per {x}", "", "[S]") == "1/s per unit of [S]");
    CHECK(fill_x_unit("kJ/mol", "uM", "[S]") == "kJ/mol");
    CHECK(seconds_per(TimeUnit::Minute) == 60.0 && std::string(time_unit_name(TimeUnit::Hour)) == "hour");
}

TEST_CASE(v4_activation, "version 4: activation parameters and Q10 from an Arrhenius fit") {
    // Rates in nmol/min from an enzyme at 0.002 nmol, with Ea 50 kJ/mol.
    const double eaKcal = 50.0 / kKjPerKcal;
    std::vector<Point> pts;
    for (double c : {5.0, 10.0, 15.0, 20.0, 25.0, 30.0, 35.0}) {
        const double y = 12.0 - eaKcal / (kLn10 * kGasConstantKcal * (c + kKelvinOffset));
        pts.push_back({c, y * (1.0 + 0.002 * std::sin(c))});
    }
    auto req = request(ModelId::Arrhenius, pts);
    const Analysis a = must_analyse(req);
    auto d = a.derived_quantities();
    CHECK(d.size() == 2);  // dH and Q10, which need no units
    const double t = 298.15, r = kGasConstantKcal * kKjPerKcal * 1000.0;  // the program's R, in J
    const double ea = a.fit.p[1] * kKjPerKcal;
    CHECK_REL(d[0].value, ea - r * t / 1000.0, 1e-12);
    CHECK_REL(d[0].sd, a.fit.sd[1] * kKjPerKcal, 1e-12);
    // Q10 is the fitted curve's own ratio from 25 to 35 degrees.
    CHECK_REL(d[1].value, std::pow(10.0, evaluate(ModelId::Arrhenius, 35.0, a.fit.p) - evaluate(ModelId::Arrhenius, 25.0, a.fit.p)), 1e-12);

    req.enzyme = 0.002;
    req.rateTime = TimeUnit::Minute;
    const Analysis e = must_analyse(req);
    d = e.derived_quantities();
    CHECK(d.size() == 4);
    // dG at 25 degrees is -RT ln(k h / (kB T)), k the fitted rate constant
    // per second at 25 degrees; dS = (dH - dG) / T.
    const double k25 = std::pow(10.0, evaluate(ModelId::Arrhenius, 25.0, e.fit.p)) / 0.002 / 60.0;
    const double dg = -r * t * std::log(k25 / (2.0836619123327573e10 * t)) / 1000.0;
    CHECK_REL(d[3].value, dg, 1e-10);
    CHECK_REL(d[2].value, (d[0].value - dg) * 1000.0 / t, 1e-9);
    // dG's SD is that of the fitted log10(rate) at 25 degrees, times RT ln 10.
    const double f = 1.0 / (kLn10 * kGasConstantKcal * t);  // d log10(v) / d Ea
    const double varLog = e.fit.cov(0, 0) + f * f * e.fit.cov(1, 1) - 2.0 * f * e.fit.cov(0, 1);
    CHECK_REL(d[3].sd, r * t * kLn10 / 1000.0 * std::sqrt(varLog), 1e-8);
    CHECK_REL(d[2].sd, r * kLn10 * e.fit.sd[0], 1e-12);
    CHECK(d[2].unit == "J/(mol K)" && d[3].unit == "kJ/mol" && !d[3].about.empty());
}

// ---------------------------------------------------------------------------
// Saved analyses and reports

TEST_CASE(v4_project, "version 4: saved analyses keep the new settings, and say when older versions can't read them") {
    Project p;
    p.params = default_param_settings(p.model);
    p.runs.push_back({"A", {{1, 2}, {2, 3}}, true, std::nullopt});
    // Nothing new: format 1, as before.
    std::string text = format_project(p);
    CHECK(text.find("format = 1\n") != std::string::npos);
    CHECK(text.find("weights") == std::string::npos && text.find("enzyme") == std::string::npos);
    // The enzyme's concentration only adds kcat: format 1, which older
    // versions read, ignoring it.
    p.enzyme = 0.25;
    p.rateTime = TimeUnit::Second;
    text = format_project(p);
    CHECK(text.find("format = 1\n") != std::string::npos);
    auto back = parse_project(text);
    CHECK(back.project && back.project->enzyme == 0.25 && back.project->rateTime == TimeUnit::Second);
    // Weights, or a version 4 equation: format 2.
    for (auto w : {Weighting::InverseY, Weighting::InverseY2, Weighting::ReplicateSd}) {
        p.weighting = w;
        text = format_project(p);
        CHECK(text.find("format = 2\n") != std::string::npos);
        back = parse_project(text);
        CHECK(back.project && back.project->weighting == w);
        if (back.project) CHECK(format_project(*back.project) == text);
    }
    p.weighting = Weighting::None;
    p.model = ModelId::SubstrateInhibition;
    p.params = default_param_settings(p.model);
    p.params[1].fixed = true;
    p.params[1].value = 40.0;
    text = format_project(p);
    CHECK(text.find("format = 2\nequation = l\n") != std::string::npos);
    back = parse_project(text);
    CHECK(back.project && back.project->model == ModelId::SubstrateInhibition);
    if (back.project) CHECK(back.project->params[1].fixed && back.project->params[1].value == 40.0);
    // A malformed setting must not silently select the default fit.
    back = parse_project("Kinetics analysis\nweights = heavy\nenzyme = -1\nrate time = week\n");
    CHECK(!back.project && back.error.starts_with("Line 2:"));
}

TEST_CASE(v4_reports, "version 4: reports add kcat once the enzyme's concentration is given") {
    ReportOptions opt;
    ReportContext ctx;
    ctx.today = "Thursday, December 3, 2026";
    ctx.xUnit = "mM";
    auto req = request(ModelId::MichaelisMenten, puromycin());
    const std::string plain = format_report(must_analyse(req), opt, ctx);
    CHECK(plain.find("kcat") == std::string::npos);
    req.enzyme = 0.5;
    const Analysis a = must_analyse(req);
    for (auto f : {ReportFormat::Short, ReportFormat::Medium, ReportFormat::Long}) {
        opt.format = f;
        const std::string text = format_report(a, opt, ctx);
        CHECK(text.find("kcat (1/s)") != std::string::npos);
        CHECK(text.find("kcat/Km (1/s per mM)") != std::string::npos);
    }
    // Weights are noted in the long report.
    req.weighting = Weighting::InverseY2;
    opt.format = ReportFormat::Long;
    CHECK(format_report(must_analyse(req), opt, ctx).find("Note: Fitted with weights 1/Y^2") != std::string::npos);
}

// ---------------------------------------------------------------------------
// A second concentration for each run

TEST_CASE(v4_heading_levels, "version 4: a run's second concentration from its heading") {
    auto l = level_from_heading("5");
    CHECK(l && l->name.empty() && l->value == 5.0);
    l = level_from_heading("  0.25 ");
    CHECK(l && l->value == 0.25);
    l = level_from_heading("[I] = 5");
    CHECK(l && l->name == "[I]" && l->value == 5.0);
    l = level_from_heading("[I]=2.5 uM");
    CHECK(l && l->name == "[I]" && l->value == 2.5);
    l = level_from_heading("[B] = 1e-3");
    CHECK(l && l->name == "[B]" && l->value == 1e-3);
    l = level_from_heading("= 3");
    CHECK(l && l->name.empty() && l->value == 3.0);
    for (const char* none : {"Run 2", "WT", "", "[I] =", "[I] = none", "5x", "2nd", "[I] = 5x", "nan", "[I] = inf"})
        CHECK(!level_from_heading(none).has_value());
}

TEST_CASE(v4_project_levels, "version 4: saved analyses keep each run's second concentration") {
    Project p;
    p.params = default_param_settings(p.model);
    p.levelName = "[I]";
    p.runs.push_back({"[I] = 0", {{1, 2}}, false, 0.0});
    p.runs.push_back({"WT", {{1, 1.5}}, true, 2.5});
    p.runs.push_back({"No level", {{1, 1}}, false, std::nullopt});
    const std::string text = format_project(p);
    // Older versions ignore both, and fit as before: format 1.
    CHECK(text.find("format = 1\n") != std::string::npos);
    CHECK(text.find("level name = [I]\n") != std::string::npos);
    CHECK(text.find("run = WT\nfitted = 1\nlevel = 2.5\n") != std::string::npos);
    const auto back = parse_project(text);
    CHECK(back.project.has_value());
    if (!back.project) return;
    const auto& q = *back.project;
    CHECK(q.levelName == "[I]");
    CHECK(q.runs.size() == 3 && q.runs[0].level == 0.0 && q.runs[1].level == 2.5 && !q.runs[2].level);
    CHECK(format_project(q) == text);
    // A malformed level is distinct from an omitted level.
    const auto odd = parse_project("Kinetics analysis\nrun = A\nlevel = lots\n1, 2\n");
    CHECK(!odd.project && odd.error.starts_with("Line 3:"));
}
