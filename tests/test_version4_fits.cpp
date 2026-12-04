// Version 4's equations beyond v3.51's single curves: the kinds of
// inhibition and the two-substrate equations, fitted to runs at several
// levels of a second concentration; tight binding, pH profiles, inactivation
// and progress curves; the comparison of rival equations; and the derived
// quantities, plots, reports and saved analyses that go with them.
//
// Reference fits come from tests/reference/version4_numpy.py, which shares
// no code with the library (the equations typed again from textbook forms,
// derivatives from complex steps, its own fitter, and the progress curve
// solved from its implicit form).

#include <algorithm>
#include <cmath>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "core/analysis.hpp"
#include "core/autodiff.hpp"
#include "core/guess.hpp"
#include "core/import.hpp"
#include "core/plots.hpp"
#include "core/project.hpp"
#include "core/report.hpp"
#include "core/stats.hpp"

#include "check.hpp"
#include "helpers.hpp"
#include "version4_reference.hpp"

using namespace kin;

namespace {

using M = ModelId;

// The equations added in version 4 after substrate inhibition.
std::vector<ModelId> new_models() {
    std::vector<ModelId> out;
    for (const auto& def : all_models())
        if (static_cast<int>(def.id) > static_cast<int>(M::SubstrateInhibition)) out.push_back(def.id);
    return out;
}

// Typical constants for each equation.
std::vector<double> typical(ModelId id) {
    switch (id) {
    case M::Competitive:
    case M::Uncompetitive:
    case M::Noncompetitive: return {2.0, 3.0, 10.0};
    case M::MixedInhibition: return {2.0, 3.0, 5.0, 10.0};
    case M::PingPong: return {1.5, 3.0, 10.0};
    case M::Sequential: return {2.0, 1.5, 3.0, 10.0};
    case M::TightBinding: return {3.0, 10.0, 40.0};
    case M::PhBell: return {6.0, 8.0, 10.0};
    case M::PhAcidLimb: return {6.0, 10.0};
    case M::PhAlkalineLimb: return {8.0, 10.0};
    case M::Inactivation: return {0.25, 6.0, 100.0};
    case M::ProgressCurve: return {4.0, 1.5};
    default: break;
    }
    return {};
}

// A reference case's data as a request for `m`, each point at its level;
// tight binding's [E]t is the case's constant.
AnalysisRequest case_request(ModelId m, const reference::Case& c, Weighting w) {
    AnalysisRequest r;
    r.model = m;
    for (size_t i = 0; i < c.x.size(); ++i) r.data.push_back({c.x[i], c.y[i]});
    if (uses_level(m)) r.z = c.z;
    r.params = default_param_settings(m);
    r.weighting = w;
    r.enzyme = c.constant;
    return r;
}

ReportOptions report_options(ReportFormat format) {
    ReportOptions o;
    o.format = format;
    return o;
}

const reference::Case& reference_case(ModelId truth) {
    for (const auto& c : reference::cases())
        if (c.truth == truth && c.weighting == Weighting::None) return c;
    std::abort();
}

// The more general equations that `truth` is a special case of.
std::vector<ModelId> more_general(ModelId truth) {
    switch (truth) {
    case M::MichaelisMenten: return {M::SubstrateInhibition, M::HillGt0};
    case M::Competitive:
    case M::Uncompetitive:
    case M::Noncompetitive: return {M::MixedInhibition};
    case M::PingPong: return {M::Sequential};
    case M::PhAcidLimb:
    case M::PhAlkalineLimb: return {M::PhBell};
    default: break;
    }
    return {};
}

const EquationComparison::Row* row_of(const EquationComparison& cmp, ModelId m) {
    for (const auto& r : cmp.rows)
        if (r.model == m) return &r;
    return nullptr;
}

std::optional<ParamRow> derived(const Analysis& a, const std::string& name) {
    for (const auto& r : a.derived_quantities())
        if (r.name == name) return r;
    return std::nullopt;
}

// A table of runs from an example file, each point with its run's level
// read from the heading.
AnalysisRequest example_runs(ModelId m, const char* file) {
    AnalysisRequest r = test::request(m, {});
    const auto text = read_text_file(test::kExamples / file);
    CHECK(text.has_value());
    if (!text) return r;
    const auto parsed = parse_run_table(*text, false);
    CHECK(parsed.file.has_value());
    if (!parsed.file) return r;
    for (const auto& run : parsed.file->runs) {
        const auto level = level_from_heading(run.name);
        CHECK(level.has_value());
        for (const auto& p : parsed.file->points(run, true)) {
            r.data.push_back(p);
            r.z.push_back(level ? level->value : NAN);
        }
    }
    return r;
}

AnalysisRequest example_table(ModelId m, const char* file) {
    const auto text = read_text_file(test::kExamples / file);
    CHECK(text.has_value());
    return test::request(m, text ? parse_xy_table(*text) : std::vector<Point>{});
}

}  // namespace

// ---------------------------------------------------------------------------
// The equations

TEST_CASE(v4f_table, "version 4 fits: the new equations, their second variable and their families") {
    const auto ids = new_models();
    CHECK(ids.size() == 12);
    for (ModelId id : ids) {
        CHECK(!in_v351(id));
        CHECK(param_count(id) == static_cast<int>(typical(id).size()));
        CHECK(param_count(id) <= kMaxDualParams);
    }
    for (ModelId id : {M::Competitive, M::Uncompetitive, M::Noncompetitive, M::MixedInhibition, M::Inactivation})
        CHECK(model_def(id).zName == "[I]");
    CHECK(model_def(M::PingPong).zName == "[B]" && model_def(M::Sequential).xName == "[A]");
    CHECK(model_def(M::ProgressCurve).zName == "[S]0" && model_def(M::ProgressCurve).xName == "t");
    for (ModelId id : {M::TightBinding, M::PhBell, M::PhAcidLimb, M::PhAlkalineLimb, M::MichaelisMenten})
        CHECK(!uses_level(id));
    CHECK(uses_level(M::Sequential) && uses_level(M::ProgressCurve));
    // Tight binding's [E]t is known, not fitted, unless asked.
    const auto s = default_param_settings(M::TightBinding);
    CHECK(s[2].fixed && !s[0].fixed && !s[1].fixed);
}

TEST_CASE(v4f_derivatives, "version 4 fits: exact derivatives match differences of the values") {
    for (ModelId id : new_models()) {
        const auto p = typical(id);
        const bool pH = model_def(id).family == Family::PhProfile;
        for (double x : pH ? std::vector<double>{5.0, 6.5, 7.0, 8.2, 9.5} : std::vector<double>{0.3, 1.0, 4.5, 7.0, 12.0})
            for (double z : {0.4, 2.0, 9.0}) {
                std::vector<double> g(p.size());
                gradient(id, x, z, p, g);
                const double v = evaluate(id, x, z, p);
                CHECK(std::isfinite(v));
                for (size_t j = 0; j < p.size(); ++j) {
                    const double h = 1e-5 * p[j];
                    auto lo = p, hi = p;
                    lo[j] -= h;
                    hi[j] += h;
                    const double d = (evaluate(id, x, z, hi) - evaluate(id, x, z, lo)) / (2.0 * h);
                    CHECK_NEAR(g[j], d, 1e-6 * (std::fabs(g[j]) + std::fabs(v) / p[j]));
                }
            }
    }
    // The equations of one variable ignore z.
    CHECK(evaluate(M::TightBinding, 5.0, 7.0, typical(M::TightBinding)) ==
          evaluate(M::TightBinding, 5.0, typical(M::TightBinding)));
}

TEST_CASE(v4f_limits, "version 4 fits: special cases and limits of the equations") {
    // Mixed inhibition with one constant infinite, or both equal.
    const std::vector<double> three = {2.0, 3.0, 10.0};
    CHECK_REL(evaluate(M::MixedInhibition, 4.0, 5.0, std::vector<double>{2.0, 3.0, 1e12, 10.0}),
              evaluate(M::Competitive, 4.0, 5.0, three), 1e-11);
    CHECK_REL(evaluate(M::MixedInhibition, 4.0, 5.0, std::vector<double>{2.0, 1e12, 3.0, 10.0}),
              evaluate(M::Uncompetitive, 4.0, 5.0, three), 1e-11);
    CHECK_REL(evaluate(M::MixedInhibition, 4.0, 5.0, std::vector<double>{2.0, 3.0, 3.0, 10.0}),
              evaluate(M::Noncompetitive, 4.0, 5.0, three), 1e-14);
    // Without inhibitor every kind is Michaelis-Menten.
    for (ModelId id : {M::Competitive, M::Uncompetitive, M::Noncompetitive})
        CHECK_REL(evaluate(id, 4.0, 0.0, three), 10.0 * 4.0 / 6.0, 1e-14);
    // Ping-pong double-reciprocal lines are parallel: 1/v against 1/[A] has
    // slope KmA/Vmax at every [B]; sequential ones are not.
    auto slope = [](ModelId id, const std::vector<double>& p, double b) {
        return (1.0 / evaluate(id, 1.0, b, p) - 1.0 / evaluate(id, 2.0, b, p)) / (1.0 - 0.5);
    };
    const std::vector<double> pp = {2.0, 3.0, 10.0};
    CHECK_REL(slope(M::PingPong, pp, 0.5), 0.2, 1e-12);
    CHECK_REL(slope(M::PingPong, pp, 50.0), 0.2, 1e-12);
    const std::vector<double> seq = {4.0, 2.0, 3.0, 10.0};  // KiA, KmA, KmB, Vmax
    CHECK_REL(slope(M::Sequential, seq, 0.5), 0.2 * (1.0 + 4.0 * 3.0 / (2.0 * 0.5)), 1e-12);
    // Sequential with KiA = 0 is ping-pong.
    CHECK_REL(evaluate(M::Sequential, 2.0, 5.0, std::vector<double>{0.0, 2.0, 3.0, 10.0}),
              evaluate(M::PingPong, 2.0, 5.0, pp), 1e-14);
    // Morrison: half the rate is left at IC50 = Ki,app + [E]t/2, and it is
    // ordinary inhibition when Ki,app is far above [E]t.
    CHECK_REL(evaluate(M::TightBinding, 23.0, std::vector<double>{3.0, 10.0, 40.0}), 5.0, 1e-12);
    CHECK_REL(evaluate(M::TightBinding, 5e5, std::vector<double>{1e6, 10.0, 1e-3}),
              evaluate(M::InhibitionLinear, 5e5, std::vector<double>{1e6, 10.0}), 1e-8);
    CHECK(evaluate(M::TightBinding, 0.0, std::vector<double>{3.0, 10.0, 40.0}) == 10.0);
    // The bell's top, halfway between its pKas, and its limbs.
    CHECK_REL(evaluate(M::PhBell, 7.0, std::vector<double>{6.0, 8.0, 12.0}), 12.0 / 1.2, 1e-12);
    CHECK_REL(evaluate(M::PhAcidLimb, 6.0, std::vector<double>{6.0, 12.0}), 6.0, 1e-12);
    CHECK_REL(evaluate(M::PhAlkalineLimb, 8.0, std::vector<double>{8.0, 12.0}), 6.0, 1e-12);
    CHECK_REL(evaluate(M::PhBell, 3.0, std::vector<double>{6.0, 20.0, 12.0}),
              evaluate(M::PhAcidLimb, 3.0, std::vector<double>{6.0, 12.0}), 1e-12);
    // Inactivation: first order at each [I], with kobs = kinact [I]/(KI + [I]).
    const std::vector<double> ina = {0.25, 6.0, 100.0};
    CHECK(evaluate(M::Inactivation, 10.0, 0.0, ina) == 100.0);
    CHECK_REL(evaluate(M::Inactivation, 4.0, 6.0, ina), 100.0 * std::exp(-0.125 * 4.0), 1e-14);
    // A progress curve satisfies Vmax t = P + Km ln([S]0 / ([S]0 - P)), and
    // goes on to completion far above Km without overflowing.
    const std::vector<double> prog = {4.0, 1.5};
    for (double t : {0.5, 3.0, 10.0}) {
        const double v = evaluate(M::ProgressCurve, t, 20.0, prog);
        CHECK_REL(v + 4.0 * std::log(20.0 / (20.0 - v)), 1.5 * t, 1e-12);
    }
    CHECK_NEAR(evaluate(M::ProgressCurve, 0.0, 20.0, prog), 0.0, 1e-13);
    const std::vector<double> far = {1e-3, 1.0};
    double v = evaluate(M::ProgressCurve, 10.0, 5000.0, far);
    CHECK_REL(v + 1e-3 * std::log(5000.0 / (5000.0 - v)), 10.0, 1e-9);
    v = evaluate(M::ProgressCurve, 6000.0, 5000.0, far);
    CHECK_REL(v, 5000.0, 1e-9);
    // The omega function behind it.
    for (double u : {-100.0, -39.0, -5.0, -1.0, 0.0, 1.0, 2.5, 40.0, 1e6}) {
        const double w = wright_omega(u);
        CHECK_NEAR(w + std::log(w), u, 1e-12 * std::max(1.0, std::fabs(u)));
    }
    CHECK_REL(wright_omega(1.0), 1.0, 1e-15);
    CHECK_REL(wright_omega(0.0), 0.5671432904097838, 1e-14);  // W(1)
}

TEST_CASE(v4f_inverse, "version 4 fits: X read off the curves of one variable") {
    const std::vector<double> tb = {3.0, 10.0, 40.0};
    for (double i : {0.5, 10.0, 23.0, 80.0}) CHECK_REL(*inverse(M::TightBinding, evaluate(M::TightBinding, i, tb), tb), i, 1e-9);
    CHECK(!inverse(M::TightBinding, 11.0, tb).has_value());
    const std::vector<double> acid = {6.0, 10.0}, alk = {8.0, 10.0}, bell = {6.0, 8.0, 10.0};
    CHECK_REL(*inverse(M::PhAcidLimb, evaluate(M::PhAcidLimb, 5.3, acid), acid), 5.3, 1e-12);
    CHECK_REL(*inverse(M::PhAlkalineLimb, evaluate(M::PhAlkalineLimb, 8.7, alk), alk), 8.7, 1e-12);
    // The bell's acid side.
    CHECK_REL(*inverse(M::PhBell, evaluate(M::PhBell, 5.5, bell), bell), 5.5, 1e-9);
    CHECK(!inverse(M::PhAcidLimb, 12.0, acid).has_value());
    // Equations of two variables have no X for a Y alone.
    CHECK(!inverse(M::MixedInhibition, 3.0, typical(M::MixedInhibition)).has_value());
}

// ---------------------------------------------------------------------------
// Fits

TEST_CASE(v4f_numpy, "version 4 fits: every equation's fit matches numpy's") {
    for (const auto& c : reference::cases()) {
        if (c.truth == M::MichaelisMenten) continue;  // test_version4.cpp
        for (const auto& ref : c.fits) {
            const auto out = analyse(case_request(ref.id, c, c.weighting));
            CHECK(out.analysis.has_value());
            if (!out.analysis) continue;
            const auto& f = out.analysis->fit;
            CHECK(f.status == FitStatus::Converged);
            CHECK_REL(f.sse, ref.wsse, 1e-8);
            for (size_t j = 0; j < ref.p.size(); ++j) {
                CHECK_NEAR(f.p[j], ref.p[j], 1e-4 * ref.sd[j]);
                CHECK_REL(f.sd[j], ref.sd[j], 1e-4);
            }
        }
    }
}

TEST_CASE(v4f_guesses, "version 4 fits: automatic estimates start near the answer") {
    for (const auto& c : reference::cases()) {
        if (static_cast<int>(c.truth) <= static_cast<int>(M::SubstrateInhibition)) continue;
        const auto req = case_request(c.truth, c, Weighting::None);
        auto params = req.params;
        if (c.truth == M::TightBinding) params[2].value = c.constant;
        const auto p = automatic_guess(c.truth, req.data, req.z, params);
        std::vector<double> truth;
        for (const auto& f : c.fits)
            if (f.id == c.truth) truth = f.p;
        CHECK(truth.size() == p.size() || (c.truth == M::TightBinding && truth.size() == 2));
        for (size_t j = 0; j < truth.size(); ++j) {
            if (model_def(c.truth).params[j].role == Role::Pka) CHECK_NEAR(p[j], truth[j], 1.0);
            else CHECK(p[j] > truth[j] / 5.0 && p[j] < truth[j] * 5.0);
        }
    }
    // An equation of one variable needs no levels.
    const auto& bell = reference_case(M::PhBell);
    std::vector<Point> pts;
    for (size_t i = 0; i < bell.x.size(); ++i) pts.push_back({bell.x[i], bell.y[i]});
    const auto q = automatic_guess(M::PhBell, pts, default_param_settings(M::PhBell));
    CHECK(q.size() == 3 && std::fabs(q[0] - 5.8) < 1.0 && std::fabs(q[1] - 8.6) < 1.0);
    // No data: typical values, within the bounds.
    const auto p = automatic_guess(M::MixedInhibition, std::vector<Point>{}, std::vector<double>{},
                                   default_param_settings(M::MixedInhibition));
    CHECK(p.size() == 4);
    for (double v : p) CHECK(v > 0.0);
}

TEST_CASE(v4f_compare, "version 4 fits: the data rule out wrong equations, and not the true one") {
    for (const auto& c : reference::cases()) {
        if (c.weighting != Weighting::None || c.x.size() < 10) continue;
        const auto cmp = compare_equations(case_request(c.truth, c, Weighting::None));
        CHECK(cmp.rows.size() == rival_equations(c.truth).size());
        CHECK(cmp.rows.front().deltaAicc == 0.0);
        double sum = 0.0;
        for (const auto& r : cmp.rows) sum += std::isfinite(r.akaikeWeight) ? r.akaikeWeight : 0.0;
        CHECK_NEAR(sum, 1.0, 1e-12);
        const auto* truth = row_of(cmp, c.truth);
        CHECK(truth && truth->analysis);
        if (!truth || !truth->analysis) continue;
        // The true equation may lose to a more general one by chance (AICc
        // takes it about one time in ten), but not by much.
        for (const auto& t : truth->tests) CHECK(t.p > 0.001);
        const auto general = more_general(c.truth);
        for (const auto& r : cmp.rows) {
            const bool isGeneral = r.model == c.truth || std::find(general.begin(), general.end(), r.model) != general.end();
            if (!isGeneral && c.truth != M::MichaelisMenten) CHECK(r.deltaAicc > truth->deltaAicc + 10.0);
        }
    }
    // An equation without rivals is compared with nothing.
    CHECK(rival_equations(M::Inactivation).size() == 1 && rival_equations(M::Inactivation)[0] == M::Inactivation);
    const auto& c = reference_case(M::Inactivation);
    CHECK(compare_equations(case_request(M::Inactivation, c, Weighting::None)).rows.size() == 1);
}

TEST_CASE(v4f_f_test, "version 4 fits: the extra sum of squares F test") {
    const auto& c = reference_case(M::Competitive);
    const auto cmp = compare_equations(case_request(M::Competitive, c, Weighting::None));
    const auto *comp = row_of(cmp, M::Competitive), *mixed = row_of(cmp, M::MixedInhibition),
               *unc = row_of(cmp, M::Uncompetitive), *non = row_of(cmp, M::Noncompetitive);
    CHECK(comp && mixed && unc && non);
    if (!comp || !mixed || !unc || !non) return;
    CHECK(comp->tests.size() == 1 && comp->tests[0].against == M::MixedInhibition && comp->tests[0].edge);
    const auto &s = comp->analysis->fit, &g = mixed->analysis->fit;
    const double f = (s.sse - g.sse) / (g.sse / g.dof);
    CHECK_REL(comp->tests[0].f, f, 1e-12);
    CHECK(comp->tests[0].dfn == 1 && comp->tests[0].dfd == 20);
    CHECK_REL(comp->tests[0].p, f_upper_p(f, 1, 20), 1e-12);
    CHECK(comp->tests[0].p > 0.05);  // competitive is enough
    CHECK(unc->tests[0].p < 1e-6);   // uncompetitive is not
    CHECK(!non->tests[0].edge);      // Kic = Kiu is inside mixed's range
    CHECK(mixed->tests.empty());
    // Akaike weights from the AICc differences.
    double sum = 0.0;
    for (const auto& r : cmp.rows) sum += std::exp(-0.5 * r.deltaAicc);
    for (const auto& r : cmp.rows) CHECK_REL(r.akaikeWeight, std::exp(-0.5 * r.deltaAicc) / sum, 1e-12);
    // The rivals start from automatic estimates whatever the request's.
    auto manual = case_request(M::Competitive, c, Weighting::None);
    manual.guess = GuessMode::Manual;
    manual.params[0].value = 2.0;
    manual.params[1].value = 3.0;
    manual.params[2].value = 10.0;
    const auto again = compare_equations(manual);
    CHECK_REL(row_of(again, M::MixedInhibition)->analysis->fit.sse, g.sse, 1e-9);
}

TEST_CASE(v4f_calibration, "version 4 fits: 95% intervals and the F test hold up over many experiments") {
    // 120 simulated ping-pong experiments, 1.5% noise. Over 1000 the
    // intervals covered the truth about 95% of the time and the F test
    // rejected it about 3% of the time; the limits here leave room for chance.
    std::mt19937 rng(7);
    auto gauss = [&rng]() {
        const double u = (static_cast<double>(rng()) + 1.0) / 4294967297.0;
        const double v = (static_cast<double>(rng()) + 1.0) / 4294967297.0;
        return std::sqrt(-2.0 * std::log(u)) * std::cos(6.283185307179586 * v);
    };
    const std::vector<double> truth = {1.5, 3.0, 10.0};
    AnalysisRequest exact = test::request(M::PingPong, {});
    double top = 0.0;
    for (double b : {1.0, 2.0, 5.0, 10.0})
        for (double a : {0.5, 1.0, 2.0, 4.0, 8.0}) {
            exact.data.push_back({a, evaluate(M::PingPong, a, b, truth)});
            exact.z.push_back(b);
            top = std::max(top, exact.data.back().y);
        }
    int covered = 0, intervals = 0, rejected = 0;
    const int sims = 120;
    for (int s = 0; s < sims; ++s) {
        auto req = exact;
        for (auto& p : req.data) p.y += 0.015 * top * gauss();
        const auto cmp = compare_equations(req);
        const auto* pp = row_of(cmp, M::PingPong);
        if (!pp || !pp->analysis) continue;
        const auto rows = pp->analysis->parameter_rows();
        for (size_t j = 0; j < truth.size(); ++j) {
            ++intervals;
            if (rows[j].lo <= truth[j] && truth[j] <= rows[j].hi) ++covered;
        }
        if (!pp->tests.empty() && pp->tests[0].p < 0.05) ++rejected;
    }
    CHECK(intervals == 3 * sims);
    const double cover = static_cast<double>(covered) / intervals;
    CHECK(cover > 0.89 && cover < 0.99);
    CHECK(rejected <= 13);  // expected 3 to 6 of 120
}

TEST_CASE(v4f_undetermined, "version 4 fits: a constant the data do not limit is reported, not given a value") {
    // The mixed equation on uncompetitive data, and the sequential one on
    // ping-pong data: the extra constant runs to its bound, the fit is no
    // better than the true equation's, and the F test says so.
    for (ModelId truth : {M::Uncompetitive, M::PingPong}) {
        const auto& c = reference_case(truth);
        const ModelId general = truth == M::Uncompetitive ? M::MixedInhibition : M::Sequential;
        const Analysis simple = test::must_analyse(case_request(truth, c, Weighting::None));
        const Analysis wide = test::must_analyse(case_request(general, c, Weighting::None));
        const int extra = truth == M::Uncompetitive ? 1 : 0;  // Kic; KiA
        bool flagged = std::isnan(wide.fit.sd[static_cast<size_t>(extra)]);
        for (const auto& h : wide.parameters_at_bounds()) flagged = flagged || h.index == extra;
        CHECK(flagged);
        CHECK_REL(wide.fit.sse, simple.fit.sse, 1e-4);  // the bound is large, not infinite
        const size_t v = static_cast<size_t>(*param_index(general, Role::Vmax));
        CHECK_REL(wide.fit.p[v], simple.fit.p[static_cast<size_t>(*param_index(truth, Role::Vmax))], 1e-3);
        const auto cmp = compare_equations(case_request(truth, c, Weighting::None));
        CHECK(row_of(cmp, truth)->tests[0].p > 0.5);
        // The constant at its bound stands for the true equation.
        for (const auto& h : wide.parameters_at_bounds())
            if (h.index == extra) CHECK(special_case_at_bound(general, h.index, h.upper) == truth);
    }
    CHECK(special_case_at_bound(M::MixedInhibition, 2, true) == M::Competitive);
    CHECK(special_case_at_bound(M::SubstrateInhibition, 1, true) == M::MichaelisMenten);
    CHECK(special_case_at_bound(M::PhBell, 0, false) == M::PhAlkalineLimb);
    CHECK(special_case_at_bound(M::PhBell, 1, true) == M::PhAcidLimb);
    CHECK(!special_case_at_bound(M::PhBell, 1, false));
    CHECK(!special_case_at_bound(M::HillGt0, 1, false));
}

TEST_CASE(v4f_runaway, "version 4 fits: constants that grow without limit together are reported") {
    // Sequential data (hexokinase-like constants, on the design of renz's
    // hk data set), fitted with the ping-pong equation and 1/Y^2 weights:
    // Vmax and both Km grow together while their ratios settle. The fit
    // says the data do not determine them: a constant at its bound, or with
    // no SD, or one larger than itself (which the Results tab reports as
    // "not determined by these data").
    const std::vector<double> p = {0.329, 0.420, 0.067, 8.32};
    AnalysisRequest req = test::request(M::PingPong, {});
    for (double b : {0.033, 0.04, 0.05, 0.067, 0.1})
        for (double a : {0.1, 0.15, 0.2, 0.33, 1.0}) {
            const double v = evaluate(M::Sequential, a, b, p);
            req.data.push_back({a, v * (1.0 + 0.01 * (static_cast<int>(a * 100 + b * 1000) % 3 - 1))});
            req.z.push_back(b);
        }
    req.weighting = Weighting::InverseY2;
    const Analysis a = test::must_analyse(req);
    bool flagged = !a.parameters_at_bounds().empty();
    for (size_t j = 0; j < a.fit.p.size(); ++j)
        flagged = flagged || !std::isfinite(a.fit.sd[j]) || a.fit.sd[j] > std::fabs(a.fit.p[j]);
    CHECK(flagged);
    // Every reference fit: a constant without a finite SD is at a bound.
    for (const auto& c : reference::cases())
        for (const auto w : {Weighting::None, Weighting::InverseY2}) {
            if (static_cast<int>(c.truth) <= static_cast<int>(M::SubstrateInhibition)) continue;
            if (w != Weighting::None && c.truth == M::ProgressCurve) continue;  // P = 0 at t = 0
            for (ModelId id : rival_equations(c.truth)) {
                const auto out = analyse(case_request(id, c, w));
                if (!out.analysis) continue;
                std::vector<bool> bound(out.analysis->fit.p.size(), false);
                for (const auto& h : out.analysis->parameters_at_bounds()) bound[static_cast<size_t>(h.index)] = true;
                for (size_t j = 0; j < bound.size(); ++j)
                    CHECK(std::isfinite(out.analysis->fit.sd[j]) || bound[j]);
            }
        }
}

TEST_CASE(v4f_errors, "version 4 fits: what can't be fitted says why") {
    const std::vector<Point> d = {{1, 9}, {2, 8}, {5, 6}, {10, 4}, {20, 2}};
    // No levels, or only one.
    auto req = test::request(M::Competitive, d);
    auto out = analyse(req);
    CHECK(!out.analysis && out.error.find("[I]") != std::string::npos);
    req.z = std::vector<double>(d.size(), 2.0);
    out = analyse(req);
    CHECK(!out.analysis && out.error.find("two or more") != std::string::npos);
    // A level that is not a number leaves its point out.
    req.z = {1.0, 2.0, NAN, 1.0, 2.0};
    out = analyse(req);
    CHECK(out.analysis && out.analysis->data.size() == 4);
    // A progress curve needs its [S]0, above 0.
    req = test::request(M::ProgressCurve, {{1, 1}, {2, 1.9}, {5, 4.2}, {10, 7}, {20, 9.5}});
    req.z = std::vector<double>(5, 0.0);
    out = analyse(req);
    CHECK(!out.analysis && out.error.find("[S]0") != std::string::npos);
    req.z = std::vector<double>(5, 12.0);  // one curve is enough
    CHECK(analyse(req).analysis.has_value());
    // Tight binding needs [E]t: from the request, or fixed in its settings.
    req = test::request(M::TightBinding, d);
    out = analyse(req);
    CHECK(!out.analysis && out.error.find("[E]t") != std::string::npos);
    req.enzyme = 4.0;
    out = analyse(req);
    CHECK(out.analysis && out.analysis->fit.p[2] == 4.0);
    req.enzyme = 0.0;
    req.params[2].value = 3.0;
    out = analyse(req);
    CHECK(out.analysis && out.analysis->fit.p[2] == 3.0);
    // ... and without it the comparison has linear inhibition only.
    const auto cmp = compare_equations(test::request(M::TightBinding, d));
    CHECK(cmp.rows.size() == 2 && cmp.rows.front().analysis && !cmp.rows.back().analysis &&
          !cmp.rows.back().error.empty());
    CHECK(std::isnan(cmp.rows.back().deltaAicc));
}

// ---------------------------------------------------------------------------
// Derived quantities

TEST_CASE(v4f_derived, "version 4 fits: derived quantities with their SDs from the covariance") {
    // kcat over each Km, for the kinds of inhibition and two substrates.
    {
        auto req = case_request(M::Sequential, reference_case(M::Sequential), Weighting::None);
        req.enzyme = 0.5;
        req.rateTime = TimeUnit::Second;
        const Analysis a = test::must_analyse(req);
        const auto ka = derived(a, "kcat/KmA");
        const auto kb = derived(a, "kcat/KmB");
        CHECK(derived(a, "kcat").has_value() && ka && kb && !derived(a, "kcat/KiA"));
        if (ka) CHECK_REL(ka->value, a.fit.p[3] / (a.fit.p[1] * 0.5), 1e-12);
        if (kb) {
            const double v = a.fit.p[3], k = a.fit.p[2], value = v / (k * 0.5);
            const double rel = a.fit.cov(3, 3) / (v * v) + a.fit.cov(2, 2) / (k * k) - 2.0 * a.fit.cov(2, 3) / (v * k);
            CHECK_REL(kb->sd, value * std::sqrt(rel), 1e-12);
            CHECK(kb->unit == "1/s per unit of [B]");
        }
        auto mixed = case_request(M::MixedInhibition, reference_case(M::MixedInhibition), Weighting::None);
        mixed.enzyme = 0.5;
        const Analysis m = test::must_analyse(mixed);
        CHECK(derived(m, "kcat/Km").has_value() && !derived(m, "kcat/Kic"));
        CHECK(test::must_analyse(case_request(M::Sequential, reference_case(M::Sequential), Weighting::None))
                  .derived_quantities()
                  .empty());
    }
    // Tight binding: IC50 = Ki,app + [E]t/2, its SD from Ki,app's alone
    // when [E]t is fixed.
    {
        const Analysis a = test::must_analyse(case_request(M::TightBinding, reference_case(M::TightBinding), Weighting::None));
        const auto ic50 = derived(a, "IC50");
        CHECK(ic50.has_value());
        if (ic50) {
            CHECK_REL(ic50->value, a.fit.p[0] + 20.0, 1e-12);
            CHECK_REL(ic50->sd, a.fit.sd[0], 1e-12);
            CHECK(ic50->unit == "{x}");
        }
    }
    // The pH optimum, halfway between the pKas.
    {
        const Analysis a = test::must_analyse(case_request(M::PhBell, reference_case(M::PhBell), Weighting::None));
        const auto opt = derived(a, "pH optimum");
        CHECK(opt.has_value());
        if (opt) {
            CHECK_REL(opt->value, 0.5 * (a.fit.p[0] + a.fit.p[1]), 1e-12);
            CHECK_REL(opt->sd, 0.5 * std::sqrt(a.fit.cov(0, 0) + a.fit.cov(1, 1) + 2.0 * a.fit.cov(0, 1)), 1e-12);
        }
        CHECK(a.interpretation().empty());
    }
    // kinact/KI.
    {
        const Analysis a = test::must_analyse(case_request(M::Inactivation, reference_case(M::Inactivation), Weighting::None));
        const auto k = derived(a, "kinact/KI");
        CHECK(k.has_value());
        if (k) CHECK_REL(k->value, a.fit.p[0] / a.fit.p[1], 1e-12);
    }
    // Each progress curve's initial rate, Vmax [S]0 / (Km + [S]0): the rate
    // a straight line through the start of the curve reads low.
    {
        const Analysis a = test::must_analyse(case_request(M::ProgressCurve, reference_case(M::ProgressCurve), Weighting::None));
        const auto rows = a.derived_quantities();
        CHECK(rows.size() == 3);
        const double s0[] = {2.0, 5.0, 20.0};
        for (size_t i = 0; i < rows.size() && i < 3; ++i) {
            CHECK(rows[i].name == "v0 at [S]0 = " + fmt_g(s0[i]));
            CHECK_REL(rows[i].value, a.fit.p[1] * s0[i] / (a.fit.p[0] + s0[i]), 1e-12);
            CHECK(rows[i].sd > 0.0 && rows[i].sd < 0.05 * rows[i].value);
        }
    }
}

TEST_CASE(v4f_cheng_prusoff, "version 4 fits: Ki from an I50, given the assay's [S] and Km") {
    // The I50 of each kind of inhibitor, found from its own equation, gives
    // back its Ki.
    const double km = 2.0, ki = 3.0, s = 5.0;
    const std::vector<double> p = {km, ki, 10.0};
    auto i50_of = [&](ModelId id) {
        const double v0 = evaluate(id, s, 0.0, p);
        double lo = 0.0, hi = 1e4;
        for (int k = 0; k < 200; ++k) {
            const double mid = 0.5 * (lo + hi);
            (evaluate(id, s, mid, p) > 0.5 * v0 ? lo : hi) = mid;
        }
        return lo;
    };
    // Linear inhibition data with that I50, analysed with the assay's [S] and Km.
    for (ModelId kind : {M::Competitive, M::Uncompetitive}) {
        const double i50 = i50_of(kind);
        std::vector<Point> d;
        for (double i : {0.0, 1.0, 2.0, 5.0, 10.0, 20.0, 50.0}) d.push_back({i, 10.0 * i50 / (i50 + i) * (1.0 + 1e-3 * std::sin(i))});
        auto req = test::request(M::InhibitionLinear, d);
        req.assaySubstrate = s;
        req.assayKm = km;
        const Analysis a = test::must_analyse(req);
        const auto r = derived(a, kind == M::Competitive ? "Ki if competitive" : "Ki if uncompetitive");
        CHECK(r.has_value());
        if (!r) continue;
        CHECK_REL(r->value, ki * a.fit.p[0] / i50, 1e-12);
        CHECK_REL(r->value, ki, 2e-3);
        CHECK(r->unit == "{x}");
        // In the report once asked for; without the assay's values, v3.51's.
        const auto text = format_report(a, report_options(ReportFormat::Long), ReportContext{});
        CHECK(text.find("Ki if competitive") != std::string::npos);
        req.assayKm = 0.0;
        const Analysis plain = test::must_analyse(req);
        CHECK(plain.derived_quantities().empty());
        CHECK(format_report(plain, report_options(ReportFormat::Long), ReportContext{}).find("Ki if") ==
              std::string::npos);
    }
    // A noncompetitive inhibitor's I50 is its Ki.
    CHECK_REL(i50_of(M::Noncompetitive), ki, 1e-9);
}

// ---------------------------------------------------------------------------
// Example files

TEST_CASE(v4f_examples, "version 4 fits: the example files give back the constants they were simulated with") {
    // The true equation fits best, or is not rejected by the F test, and its
    // constants are within 3 SD of the truth.
    auto check = [](AnalysisRequest req, ModelId truth, std::vector<double> p, size_t points) {
        CHECK(req.data.size() == points);
        req.model = truth;
        req.params = default_param_settings(truth);
        const auto cmp = compare_equations(req);
        const auto* r = row_of(cmp, truth);
        CHECK(r && r->analysis);
        if (!r || !r->analysis) return;
        CHECK(r->deltaAicc < 2.0);
        for (const auto& t : r->tests) CHECK(t.p > 0.01);
        for (size_t j = 0; j < p.size(); ++j) CHECK_NEAR(r->analysis->fit.p[j], p[j], 3.0 * r->analysis->fit.sd[j]);
    };
    check(example_runs(M::MixedInhibition, "inhibition_runs.csv"), M::MixedInhibition, {2, 3, 9, 10}, 24);
    check(example_runs(M::Sequential, "two_substrate_runs.csv"), M::PingPong, {1.5, 3, 10}, 20);
    auto tight = example_table(M::TightBinding, "tight_binding.csv");
    tight.enzyme = 40.0;
    check(tight, M::TightBinding, {3, 10}, 11);
    check(example_table(M::PhBell, "ph_profile.csv"), M::PhBell, {5.8, 8.6, 10}, 13);
    check(example_runs(M::Inactivation, "inactivation_runs.csv"), M::Inactivation, {0.25, 6, 100}, 40);
    check(example_runs(M::ProgressCurve, "progress_curves.csv"), M::ProgressCurve, {4, 1.5}, 36);
}

// ---------------------------------------------------------------------------
// Plots, reports and saved analyses

TEST_CASE(v4f_plots, "version 4 fits: plots of runs at several levels") {
    using P = PlotType;
    const std::vector<P> reciprocal = {P::Normal, P::LineweaverBurk, P::Residual}, plain = {P::Normal, P::Residual};
    CHECK(available_plots(M::MixedInhibition) == reciprocal);
    CHECK(available_plots(M::PingPong) == reciprocal);
    CHECK(available_plots(M::PhBell) == plain);
    CHECK(available_plots(M::ProgressCurve) == plain);
    CHECK(available_plots(M::TightBinding) == available_plots(M::InhibitionLinear));
    // pH: no origin; time courses start at 0.
    auto o = default_plot_options(P::Normal, M::PhBell);
    CHECK(!o.includeOrigin && !o.extendToYAxis && !o.extendToXIntercept);
    o = default_plot_options(P::Normal, M::Inactivation);
    CHECK(o.includeOrigin && o.extendToYAxis && !o.extendToXIntercept);

    const Analysis a = test::must_analyse(case_request(M::MixedInhibition, reference_case(M::MixedInhibition), Weighting::None));
    const auto pd = make_plot(a, P::Normal, default_plot_options(P::Normal, M::MixedInhibition));
    CHECK(pd.pz == a.z && pd.px.size() == a.data.size());
    CHECK(pd.cx.empty() && pd.curves.size() == 4);  // [I] = 0, 2, 5 and 10
    for (const auto& c : pd.curves)
        for (size_t k = 0; k < c.x.size(); k += 50)
            if (std::isfinite(c.x[k])) CHECK_REL(c.y[k], evaluate(M::MixedInhibition, c.x[k], c.z, a.fit.p), 1e-12);
    CHECK(!pd.xIntercept.has_value());
    // The double-reciprocal lines run left to where they cross Y = 0, so
    // that one sees where they meet: -1/Km at [I] = 0.
    const auto lb = make_plot(a, P::LineweaverBurk, default_plot_options(P::LineweaverBurk, M::MixedInhibition));
    CHECK(lb.xmin < -1.0 / a.fit.p[0]);
    auto off = default_plot_options(P::LineweaverBurk, M::MixedInhibition);
    off.extendToXIntercept = false;
    off.extendToYAxis = false;
    off.includeOrigin = false;
    CHECK(make_plot(a, P::LineweaverBurk, off).xmin > lb.xmin);
    // Residuals against the fitted values, each point once.
    const auto res = make_plot(a, P::Residual, default_plot_options(P::Residual, M::MixedInhibition));
    CHECK(res.curves.empty() && res.px.size() == a.data.size());
}

TEST_CASE(v4f_reports, "version 4 fits: reports give each point's level, and the derived quantities") {
    const Analysis a = test::must_analyse(case_request(M::PingPong, reference_case(M::PingPong), Weighting::None));
    ReportContext ctx;
    ctx.firstInFile = true;
    const auto lng = format_report(a, report_options(ReportFormat::Long), ctx);
    CHECK(lng.find("[B]") != std::string::npos);
    const auto med = format_report(a, report_options(ReportFormat::Medium), ctx);
    CHECK(med.find("[A]") != std::string::npos && med.find("[B]") != std::string::npos);
    auto csv = report_options(ReportFormat::Medium);
    csv.layout = ReportLayout::Csv;
    const auto c = format_report(a, csv, ctx);
    CHECK(c.find("\"[A]\",\"[B]\",\"v\"") != std::string::npos);
    // Each row: x, then its level.
    CHECK(c.find("," + fmt_g(a.data[0].x, 8) + "," + fmt_g(a.z[0], 8) + ",") != std::string::npos);
    // The derived quantities of a version 4 equation are reported without
    // [E]t: there is no v3.51 report to keep to.
    const Analysis ph = test::must_analyse(case_request(M::PhBell, reference_case(M::PhBell), Weighting::None));
    CHECK(format_report(ph, report_options(ReportFormat::Long), ctx).find("pH optimum") != std::string::npos);
}

TEST_CASE(v4f_project, "version 4 fits: saved analyses keep the assay's [S] and Km") {
    Project p;
    p.model = M::InhibitionLinear;
    p.params = default_param_settings(p.model);
    p.assaySubstrate = 5.0;
    p.assayKm = 2.5;
    p.runs.push_back(ProjectRun{"Run 1", {{0, 10}, {1, 8}}, false, std::nullopt});
    const auto text = format_project(p);
    CHECK(text.find("format = 1") != std::string::npos);  // v3.51's equation: only derived values added
    CHECK(text.find("assay substrate = 5") != std::string::npos && text.find("assay km = 2.5") != std::string::npos);
    const auto back = parse_project(text);
    CHECK(back.project && back.project->assaySubstrate == 5.0 && back.project->assayKm == 2.5);
    // The new equations need format 2.
    p.model = M::Inactivation;
    p.params = default_param_settings(p.model);
    p.assaySubstrate = p.assayKm = 0.0;
    const auto two = format_project(p);
    CHECK(two.find("format = 2") != std::string::npos && two.find("equation = w") != std::string::npos);
    CHECK(two.find("assay") == std::string::npos);
    const auto again = parse_project(two);
    CHECK(again.project && again.project->model == M::Inactivation);
}
