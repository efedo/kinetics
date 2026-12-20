// Cross-check fitted quantities against the experiment and the text a user sees.
#include <cmath>
#include <string>
#include <vector>

#include "check.hpp"
#include "core/import.hpp"
#include "core/project.hpp"
#include "core/report.hpp"
#include "helpers.hpp"

namespace {
using namespace kin;
using M = ModelId;
using std::string;

TEST_CASE(fit_releases_bound, "fit: correlated outward steps can hide a feasible descent") {
    for (auto method : {Method::Marquardt, Method::GaussNewton}) {
        auto q = test::request(M::MichaelisMenten, {}, method);
        for (double x : {1, 2, 4, 8, 16}) q.data.push_back({x, 2*x/(x+2)});
        q.guess = GuessMode::Manual;
        for (auto& p : q.params) p.value = p.max = 1;
        for (double km : {1., 0.5}) {
            q.params[0].value = km;
            const auto a = test::must_analyse(q);
            CHECK(a.fit.status == FitStatus::Converged);
            CHECK_NEAR(a.fit.p[0], 0.0774371, 1e-5);
            CHECK(a.fit.p[1] == 1);
            CHECK_NEAR(a.fit.sse, 1.1779344982, 1e-8);
        }
        q.params[0].min = q.params[0].value = 1;
        CHECK(test::must_analyse(q).fit.status == FitStatus::Converged);
    }
}

TEST_CASE(comparison_rank_deficient, "comparison: replicates at one input cannot identify two constants") {
    auto q = test::request(M::MichaelisMenten, std::vector<Point>(8, {1, 3}));
    for (int pass = 0; pass < 2; ++pass) {
        const auto a = test::must_analyse(q);
        CHECK(!a.fit.identifiable && std::isnan(a.aicc));
        const auto cmp = compare_equations(q);
        CHECK(cmp.ranking() == EquationComparison::Ranking::Insufficient);
        for (const auto& row : cmp.rows)
            CHECK(!row.rankable() && row.tests.empty() && std::isnan(row.deltaAicc));
        for (size_t i = 0; i < q.data.size(); ++i) q.data[i].y = i % 2 ? 2.5 : 3.5;
    }
    q.params[0].fixed = true;
    q.params[0].value = 1;
    CHECK(test::must_analyse(q).fit.identifiable);
}

TEST_CASE(import_level_units, "import: different units and quantities cannot define one level axis") {
    for (string heading : {"[I] = 5 mM", "[I] = 5", "Time = 5 uM", "Batch = 5"}) {
        const auto bad = parse_run_table("[S],[I] = 0 uM," + heading + "\n1,2,3\n");
        CHECK(!bad.file && bad.error.find("units") != string::npos);
    }
    const auto p = parse_run_table("[S],[I] = 0 uM,[I] = 5 uM\n1,2,3\n");
    CHECK(p.file && p.file->levelName == "[I] (uM)" && p.file->runs.back().level == 5);
}

TEST_CASE(import_ambiguous_first, "import: malformed first X is not silently taken as a label") {
    for (const auto& bad : {"bad,1000\n1,2\n2,4\n", "oops\t1000\n1\t2\n"}) {
        const auto p = parse_run_table(bad);
        CHECK(!p.file && p.error.find("row 1, column 1") != string::npos);
    }
    CHECK(parse_run_table("X,1000\n1,2\n").file.has_value());
    CHECK(parse_run_table("[S],0,5\n1,2,3\n").file.has_value());
    CHECK(!parse_run_table("bad,1,2\n1000,2,4\n", true).file);
}

TEST_CASE(hill_limits_test, "analysis: exclude the ordinary two-sided Hill test at a limit or outside the null") {
    auto q = test::request(M::HillGt0, {{1,2},{2,3},{3,3.7},{4,4},{5,4.24},{6,4.5},{8,4.8},{10,5}});
    q.params[1].max = 1.3;
    auto atLimit = test::must_analyse(q);
    atLimit.fit.p[1] = 1.3;
    CHECK(atLimit.hill_test_constrained(1));
    CHECK(!test::must_analyse(q).hill_test_constrained(1));
    for (double limit : {0.8, 1.0, 1.5}) {
        if (limit == 0.8) q.params[1].max = limit;
        else {
            q.params = default_param_settings(q.model);
            q.params[1].min = limit;
        }
        const auto s = format_report(test::must_analyse(q), {}, {});
        CHECK(s.find("two-sided test is unavailable") != string::npos);
        CHECK(s.find("significantly different from 1") == string::npos);
    }
    q.params = default_param_settings(q.model);
    CHECK(format_report(test::must_analyse(q), {}, {}).find("Hill coeff.") != string::npos);
}

TEST_CASE(project_malformed_rows, "project: misplaced and malformed data and duplicate settings have line diagnostics") {
    for (const auto* text : {"0,101\nrun=A", "run=A\n0,100=incorrect", "equation=b\nequation=k\nrun=A",
                             "run=A\nlevel=1\nlevel=2", "run=A\nfitted=0\nfitted=1"}) {
        auto p = parse_project(string("Kinetics analysis\n") + text + "\n1,2\n");
        CHECK(!p.project && p.error.find("Line ") == 0);
    }
    CHECK(parse_project("Kinetics analysis\nextension key=ok\nrun=A=B\n1,2\n").project.has_value());
}

TEST_CASE(legacy_malformed_number, "import: the legacy numeric scanner consumes the entire token") {
    for (const auto* token : {"2junk", "junk2", "bad", "-", ".", "2e", "1e400"}) {
        auto p = parse_spreadsheet(string("S=4\n# 1 2 3 4\n42 ") + token + " 4 6 8\n#");
        CHECK(!p.file && p.error.find("line 3") != string::npos);
    }
    CHECK(!parse_mpa_dataset("a\nb\nc\n1,2junk\n", 1, 1).error.empty());
}

TEST_CASE(project_linear_limits, "analysis: unsupported linear bounds fail in files and direct requests") {
    const auto p = parse_project("Kinetics analysis\nequation=k\nparameter=Intercept\nparameter=Slope; max=1\n"
                                 "run=A\n1,2\n2,4\n3,6\n4,8\n");
    CHECK(!p.project && p.error.find("bounds") != string::npos);
    auto q = test::request(M::Linear, {{1,2},{2,4},{3,6},{4,8}});
    q.params[0].min = -10;
    CHECK(!analyse(q).analysis);
}

TEST_CASE(r_squared_constant, "analysis: identical decimals have zero variance even with weights") {
    auto q = test::request(M::MichaelisMenten, {});
    for (int i = 1; i <= 8; ++i) q.data.push_back({double(i), 3.1});
    for (auto w : {Weighting::None, Weighting::InverseY, Weighting::InverseY2}) {
        q.weighting = w;
        CHECK(std::isnan(test::must_analyse(q).r2));
    }
}

TEST_CASE(exact_linear_tests, "report: an exact line has no finite coefficient tests or residual signs") {
    for (double slope : {0., 1., 2.}) {
        auto q = test::request(M::Linear, {});
        for (int i = 1; i <= 5; ++i) q.data.push_back({double(i), 1 + slope*i});
        auto a = test::must_analyse(q);
        const auto text = format_report(a, {}, {});
        CHECK(text.find("Coefficient tests are unavailable") != string::npos);
        CHECK(text.find("t = 1e+06") == string::npos);
        CHECK(text.find("all residuals are zero") != string::npos);
    }
}

TEST_CASE(exact_nonlinear_report, "report: zero errors and fixed constants are identified separately") {
    auto q = test::request(M::MichaelisMenten, {});
    for (double x : {1,2,3,5,8,9,11,14}) q.data.push_back({x, 3*x/(x+1)});
    q.guess = GuessMode::Manual;
    q.params[0].value = 1;
    q.params[1].value = 3;
    auto a = test::must_analyse(q);
    CHECK(a.fit.identifiable && a.fit.sse == 0 && std::isnan(a.aicc));
    CHECK(compare_equations(q).ranking() == EquationComparison::Ranking::Insufficient);
    const auto s = format_report(a, {}, {});
    CHECK(s.find("fits exactly") != string::npos && s.find("fixed") == string::npos);
    q.params[0].fixed = true;
    CHECK(format_report(test::must_analyse(q), {}, {}).find("(fixed)") != string::npos);
}

TEST_CASE(negative_levels, "analysis: concentration levels allow zero controls and reject negative values") {
    auto q = test::request(M::Competitive, {{1,2},{2,3},{3,4},{1,1},{2,2},{3,3}});
    q.z = {0,0,0,2,2,-0.1};
    CHECK(analyse(q).error.find("nonnegative") != string::npos);
    q.z.back() = 2;
    CHECK(analyse(q).analysis.has_value());
}

TEST_CASE(run_export_metadata, "CSV: names, level units, missing levels and original numbers are independent") {
    const std::vector<NamedPoints> runs{
        {"A, \"test\"", {{1, 4}, {2, 6}}, 10, 42},
        {" B ", {{1, 2}, {2, 3}}, 10, 77},
        {"control", {{1, 4}, {2, 7}}}
    };
    const auto text = format_run_table(runs, "[S]", "[I] (uM)");
    const auto parsed = parse_run_table(text);
    CHECK(parsed.file && parsed.file->explicitLevels && parsed.file->levelName == "[I] (uM)");
    if (!parsed.file || parsed.file->runs.size() != runs.size()) { CHECK(false); return; }
    for (size_t i = 0; i < runs.size(); ++i) {
        const auto& r = parsed.file->runs[i];
        CHECK(r.name == runs[i].name && r.level == runs[i].level && r.sourceNumber == runs[i].sourceNumber);
    }
    for (string metadata : {"#Kinetics levels [I],x", "#Kinetics levels [I],10,20",
                             "#Kinetics source runs,2.5", "#Kinetics source runs,1\n#Kinetics source runs,2"})
        CHECK(!parse_run_table("X,A\n" + metadata + "\n1,4\n").file);
    CHECK(!parse_spreadsheet("S=1\n# 1\n2.5 3\n#").file);
    CHECK(!parse_spreadsheet("S=1\n# 1\n42junk 3\n#").file);
}

TEST_CASE(project_failed_record, "project: source number and a failed fit survive without a false fitted flag") {
    const auto p = parse_project("Kinetics analysis\nrun=A\nsource number=42\nfit error=missing observations\n1,2\n");
    CHECK(p.project.has_value());
    if (!p.project) return;
    const auto back = parse_project(format_project(*p.project));
    CHECK(back.project && back.project->runs[0].sourceNumber == 42 && !back.project->runs[0].fitted &&
          back.project->runs[0].fitError == "missing observations");
    for (string bad : {"source number=1", "run=A\nsource number=bad", "fit error=X", "run=A\nfit error="})
        CHECK(!parse_project("Kinetics analysis\n" + bad).project);
}

TEST_CASE(report_fixed_zero, "report: no division by zero when all constants are supplied") {
    auto q = test::request(M::MichaelisMenten, {{1,1},{2,2},{3,3},{4,4},{5,5}});
    for (auto& parameter : q.params) {
        parameter.fixed = true;
        parameter.value = 0;
    }
    const auto report = format_report(test::must_analyse(q), {}, {});
    CHECK(report.find("Fixed curve evaluated") != string::npos);
    CHECK(report.find("varies from") == string::npos);
}
}  // namespace
