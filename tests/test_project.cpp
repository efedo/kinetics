// Tests for core/project (saved analyses) and format_run_table (runs saved
// as a spreadsheet): what is written reads back the same.

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "core/import.hpp"
#include "core/project.hpp"

#include "check.hpp"

namespace {

using namespace kin;

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

bool same(double a, double b) { return a == b || (std::isnan(a) && std::isnan(b)); }

bool same_points(const std::vector<Point>& a, const std::vector<Point>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (!same(a[i].x, b[i].x) || !same(a[i].y, b[i].y)) return false;
    return true;
}

std::vector<Point> sorted(std::vector<Point> v) {
    std::stable_sort(v.begin(), v.end(), [](const Point& a, const Point& b) { return a.x < b.x; });
    return v;
}

}  // namespace

TEST_CASE(project_round_trip, "project: an analysis reads back as it was saved") {
    Project p;
    p.model = ModelId::HillGt0;
    p.params = default_param_settings(p.model);
    p.params[1].fixed = true;
    p.params[1].value = 1.5;
    p.params[0].max = 123.456;
    p.method = Method::GaussNewton;
    p.guess = GuessMode::Manual;
    p.maxIterations = 75;
    p.xUnit = "\xC2\xB5M";
    p.yUnit = "nmol/min";
    p.runs = {{"WT", {{0.5, 0.474}, {1, 1.464}, {2, kNaN}, {kNaN, 3.0}, {0.1 + 0.2, 1.0 / 3.0}}, true, std::nullopt},
              {"Mutant, with = sign", {}, false, std::nullopt}};
    p.runs[0].citation = "Smith J (2014) A = B. https://doi.org/10.1/x=y";
    const auto text = format_project(p);
    const auto back = parse_project(text);
    CHECK(back.project.has_value());
    if (!back.project) return;
    const auto& q = *back.project;
    CHECK(q.model == ModelId::HillGt0 && q.method == Method::GaussNewton && q.guess == GuessMode::Manual);
    CHECK(q.maxIterations == 75 && q.xUnit == "\xC2\xB5M" && q.yUnit == "nmol/min");
    CHECK(q.runs.size() == 2 && q.runs[0].citation == p.runs[0].citation && q.runs[1].citation.empty());
    CHECK(q.params.size() == p.params.size());
    for (size_t j = 0; j < q.params.size() && j < p.params.size(); ++j)
        CHECK(q.params[j].fixed == p.params[j].fixed && q.params[j].value == p.params[j].value &&
              q.params[j].min == p.params[j].min && q.params[j].max == p.params[j].max);
    CHECK(q.runs.size() == 2);
    if (q.runs.size() != 2) return;
    CHECK(q.runs[0].name == "WT" && q.runs[0].fitted && same_points(q.runs[0].points, p.runs[0].points));
    CHECK(q.runs[1].name == "Mutant, with = sign" && !q.runs[1].fitted && q.runs[1].points.empty());
    CHECK(format_project(q) == text);
}

TEST_CASE(project_defaults_and_errors, "project: missing settings, other parameters and bad lines") {
    // Only the title: the defaults and one empty run.
    const auto bare = parse_project("\xEF\xBB\xBFKinetics analysis\r\n");
    CHECK(bare.project && bare.project->model == ModelId::MichaelisMenten && bare.project->runs.size() == 1 &&
          bare.project->runs[0].points.empty());
    // A supplied parameter list belongs to this equation.
    const auto other = parse_project("Kinetics analysis\nequation = a\nparameter = h; fixed = 1; value = 2\n");
    CHECK(!other.project && other.error.find("Line 3") != std::string::npos);
    CHECK(parse_project("x,y\n1,2\n").error ==
          "Not a Kinetics analysis file: it should start with the line 'Kinetics analysis'.");
    CHECK(parse_project("Kinetics analysis\nequation = z\n").error == "Line 2: unknown equation 'z'.");
    CHECK(parse_project("Kinetics analysis\nformat = 3\n").error ==
          "Line 2: this analysis was saved by a newer version of Kinetics (format 3).");
    CHECK(parse_project("Kinetics analysis\nrun = A\n1, 2\none, two\n").error ==
          "Line 4 is not a point (x, y): 'one, two'.");
    // A named extension can be skipped. A measurement must belong to a run.
    CHECK(!parse_project("Kinetics analysis\n1, 2\nrun = A\n3, 4\n").project);
    const auto loose = parse_project("Kinetics analysis\ncolour = blue\nrun = A\n3, 4\n");
    CHECK(loose.project && loose.project->runs.size() == 1 &&
          same_points(loose.project->runs[0].points, {{3, 4}}));
}

TEST_CASE(project_invalid_settings, "project: malformed settings stop loading at their physical line") {
    CHECK(has_project_signature("\xEF\xBB\xBF \r\n Kinetics analysis \r\nformat = 3"));
    CHECK(has_project_signature("Kinetics analysis"));
    CHECK(!has_project_signature("Kinetics analysis,Run A\n1,2\n"));
    for (const auto* setting : {"equation = abc", "format = 2.5", "format = 0", "method = 3", "estimates = two",
                                "iteration limit = -1", "iteration limit = 3.5", "weights = 1/y2", "enzyme = nan",
                                "assay km = -1", "assay substrate = inf", "rate time = week", "parameter = Km",
                                "parameter = Km; min = 10; max = 5", "parameter = Km; value = junk",
                                "parameter = Km; fixed = 3", "parameter = Km; max = 7; max = 9",
                                "parameter = Km; fixed = 0; fixed = 1", "parameter = Km; max = inf",
                                "parameter = Km; min = 3?", "parameter = Km; mean at zero = 1",
                                "parameter = Km; min", "parameter = Km; valu = 2"}) {
        const auto result = parse_project(std::string("Kinetics analysis\n\n# note\n") + setting + "\nrun = R\n1,2\n");
        CHECK(!result.project && result.error.starts_with("Line 4:"));
    }
    for (const auto* setting : {"level = ???", "fitted = 2", "method = 2", "weights = none", "nan, 3", "2, inf",
                                "assay substrate = 5", "x unit = mM", "parameter = Km"}) {
        const auto result = parse_project(std::string("Kinetics analysis\nrun = R\n") + setting);
        CHECK(!result.project && result.error.starts_with("Line 3"));
    }
    const auto slope = parse_project("Kinetics analysis\nequation = k\nparameter = Intercept\nparameter = Slope; fixed = 1");
    CHECK(!slope.project && slope.error.starts_with("Line 4:"));
    const auto oldActivity = parse_project("Kinetics analysis\nformat = 2\nequation = w\nparameter = kinact\n"
                                           "parameter = KI\nparameter = A0; fixed = 1; value = 95\n");
    CHECK(oldActivity.project && oldActivity.project->params[2].value == 95 &&
          !oldActivity.project->params[2].meanAtZero);
    const auto legacy = parse_project("Kinetics analysis\nequation = g\nparameter = I50\nparameter = v0; fixed = 1");
    CHECK(legacy.project && legacy.project->params[1].meanAtZero);
    if (!legacy.project) return;
    auto current = *legacy.project;
    current.params[1].meanAtZero = false;
    current.rateTime = TimeUnit::Hour;
    const auto back = parse_project(format_project(current));
    CHECK(back.project && !back.project->params[1].meanAtZero && back.project->rateTime == TimeUnit::Hour);
}

TEST_CASE(run_table_round_trip, "import: runs saved as a spreadsheet read back, replicates and gaps included") {
    const std::vector<NamedPoints> runs = {
        {"WT", {{1, 1.5}, {0.5, 1.0}, {2, 1.8}, {2, 1.9}}},  // a replicate at 2, out of order
        {"Mutant, 2", {{0.5, 0.5}, {4, 2.5}, {kNaN, 9}, {1, kNaN}}},  // other concentrations; incomplete points
    };
    const auto text = format_run_table(runs, "[S]");
    CHECK(text.rfind("[S],WT,\"Mutant, 2\"\n", 0) == 0);
    const auto back = parse_run_table(text);
    CHECK(back.file.has_value());
    if (!back.file) return;
    CHECK(back.file->runs.size() == 2);
    if (back.file->runs.size() != 2) return;
    CHECK(back.file->runs[0].name == "WT" && back.file->runs[1].name == "Mutant, 2");
    CHECK(same_points(back.file->points(back.file->runs[0], true), sorted(runs[0].points)));
    CHECK(same_points(back.file->points(back.file->runs[1], true), {{0.5, 0.5}, {4, 2.5}}));
    // Nothing to write but the headings.
    CHECK(format_run_table({}, "x") == "x\n");
}

// A hand-written parameter line that leaves fields out keeps the equation's
// defaults for them (not 0, which as a lower bound would allow Km = 0).
TEST_CASE(project_parameter_defaults, "project: fields left out of a parameter line keep the equation's defaults") {
    const auto r =
        parse_project("Kinetics analysis\nequation = a\nparameter = Km; value = 3\nparameter = Vmax; fixed = 1\n");
    CHECK(r.project.has_value());
    const auto d = default_param_settings(ModelId::MichaelisMenten);
    const auto& p = r.project->params;
    CHECK(p[0].value == 3.0 && p[0].min == d[0].min && p[0].max == d[0].max && !p[0].fixed);
    CHECK(p[1].fixed && p[1].value == d[1].value && p[1].min == d[1].min);
}

TEST_CASE(project_citation_link, "project: a citation's link is a plain web address at its end") {
    CHECK(citation_link("Smith J (2014) A. https://doi.org/10.1/x") == "https://doi.org/10.1/x");
    CHECK(citation_link("https://example.org") == "https://example.org");
    for (const char* none : {"", "Smith J (2014)", "https://doi.org/x and more", "http://doi.org/x", "javascript:alert(1)",
                             "A https://", "A https:///x", "A https://localhost/x", "A https://a..b/x", "A https://1.2.3.4/x",
                             "A https://192.0.2.0xA/", "A https://example.0x1/", "A https://example.org./x",
                             "A https://user@example.org/", "A https://example.org:99999/", "A https://example.org/\"x",
                             "A https://ex\xC3\xA4mple.org/", "A https://example.org/\xE2\x80\xAE" "x"})
        CHECK(citation_link(none).empty());
    // Text hidden after a NUL cannot come in with a file.
    std::string text = "Kinetics analysis\nequation = a\nrun = A\ncitation = Smith J https://doi.org/x";
    CHECK(parse_project(text + "\n1, 2\n").project.has_value());
    text += std::string(1, '\0') + " https://example.com/y\n1, 2\n";
    const auto hidden = parse_project(text);
    CHECK(!hidden.project && hidden.error.find("invalid citation") != std::string::npos);
}
