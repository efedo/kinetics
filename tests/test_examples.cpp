// The example data (core/examples.hpp): every file in examples/ is in the
// table and reads as it says, fitting it gives back the constants it was
// simulated with or the published ones, and between them the examples cover
// every equation and setting.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <numeric>
#include <set>
#include <string>
#include <vector>

#include "core/examples.hpp"
#include "core/import.hpp"
#include "core/project.hpp"

#include "check.hpp"
#include "helpers.hpp"

// CHECK, saying which example it was about.
#define CHECK_MSG(c, msg) ::test::check((c), #c, __FILE__, __LINE__, (msg))

using namespace kin;
namespace fs = std::filesystem;

namespace {

using K = ExampleKind;
using M = ModelId;

std::string text_of(const Example& e) {
    const auto text = read_text_file(test::kExamples / std::string(e.file));
    CHECK_MSG(text.has_value(), std::string(e.file));
    return text.value_or("");
}

struct Run {
    std::string name;
    std::vector<Point> points;
};

// An example's runs, read as the program reads them (a plate's velocities
// have their [I] in the program's table).
std::vector<Run> runs_of(const Example& e) {
    const auto text = text_of(e);
    std::vector<Run> out;
    if (e.kind == K::Table) {
        out.push_back({"", parse_xy_table(text)});
    } else if (e.kind == K::Analysis) {
        const auto p = parse_project(text);
        CHECK_MSG(p.project.has_value(), p.error);
        if (p.project)
            for (const auto& r : p.project->runs) out.push_back({r.name, r.points});
    } else if (e.kind == K::Plate) {
        const double conc[] = {0, 0.5, 1, 2, 4, 8, 16, 32};
        for (int d : {1, 2}) {
            const auto ds = parse_mpa_dataset(text, d, 8);
            CHECK_MSG(ds.error.empty() && ds.y.size() == 8, ds.error);
            Run r;
            for (size_t i = 0; i < ds.y.size() && i < 8; ++i) r.points.push_back({conc[i], ds.y[i]});
            out.push_back(std::move(r));
        }
    } else {
        const bool legacy = is_v351_spreadsheet(text);
        const auto p = legacy ? parse_spreadsheet(text) : parse_run_table(text, e.kind == K::RunsInRows);
        const auto missing = legacy ? MissingValues::Negative : MissingValues::Blanks;
        CHECK_MSG(p.file.has_value(), p.error);
        if (p.file)
            for (const auto& r : p.file->runs) out.push_back({r.name, p.file->points(r, missing)});
    }
    return out;
}

// The request the program makes for the example with equation `m`: every
// run together when the equation has a second variable, else run `k`.
AnalysisRequest request_of(const Example& e, M m, size_t k = 0) {
    const auto runs = runs_of(e);
    AnalysisRequest r = test::request(m, {});
    if (uses_level(m)) {
        for (const auto& run : runs) {
            const auto level = level_from_heading(run.name);
            CHECK_MSG(level.has_value(), run.name);
            for (const auto& p : run.points) {
                r.data.push_back(p);
                r.z.push_back(level ? level->value : NAN);
            }
        }
    } else if (k < runs.size()) {
        r.data = runs[k].points;
    }
    r.weighting = e.weighting;
    r.enzyme = e.enzyme;
    r.assaySubstrate = e.assaySubstrate;
    r.assayKm = e.assayKm;
    return r;
}

const Example& named(const char* name) {
    const auto* e = example_named(name);
    if (!e) {
        std::printf("no example named %s\n", name);
        std::abort();
    }
    return *e;
}

}  // namespace

TEST_CASE(examples_table, "examples: names are unique, and each group's are together") {
    std::set<std::string_view> names, groups;
    std::string_view group;
    for (const auto& e : examples()) {
        CHECK_MSG(names.insert(e.name).second, std::string(e.name));
        if (!e.alias.empty()) CHECK_MSG(names.insert(e.alias).second, std::string(e.alias));
        CHECK(!e.title.empty() && !e.about.empty());
        if (e.group != group) CHECK_MSG(groups.insert(e.group).second, std::string(e.group));
        group = e.group;
        CHECK(e.constants.empty() || static_cast<int>(e.constants.size()) == param_count(e.truth));
    }
    CHECK(example_named("ping-pong") == example_named("two-substrates"));  // its name before
    CHECK(example_named("ping-pong") != nullptr);
    CHECK(example_named("") == nullptr && example_named("no-such") == nullptr);
}

TEST_CASE(examples_files, "examples: every file is in the table and in examples/README.md") {
    std::set<std::string> listed;
    for (const auto& e : examples()) CHECK_MSG(listed.insert(std::string(e.file)).second, std::string(e.file));
    std::set<std::string> there;
    for (const auto& f : fs::recursive_directory_iterator(test::kExamples))
        if (f.is_regular_file()) there.insert(f.path().lexically_relative(test::kExamples).generic_string());
    CHECK(there.erase("README.md") == 1);
    CHECK(there == listed);
    const auto readme = read_text_file(test::kExamples / "README.md").value_or("");
    for (const auto& f : listed) CHECK_MSG(readme.find("(" + f + ")") != std::string::npos, f);
}

TEST_CASE(examples_citations, "examples: measured data cite the right source, as examples/README.md does") {
    const struct {
        const char *name, *author, *readme, *link;
    } sources[] = {
        {"puromycin", "Treloar MA (1974)", "**Puromycin:**", "https://doi.org/10.1002/9780470316757"},
        {"gapdh", "Bell RAV, Smith JC, Storey KB (2014)", "**Ground squirrel GAPDH:**", "https://doi.org/10.7717/peerj.634"},
        {"norris", "Norris J, ", "**Norris:**", "https://www.itl.nist.gov/div898/strd/lls/data/Norris.shtml"},
    };
    const auto readme = read_text_file(test::kExamples / "README.md").value_or("");
    for (const auto& source : sources) {
        const auto& e = named(source.name);
        CHECK_MSG(e.citation.starts_with(source.author), source.name);
        CHECK_MSG(citation_link(e.citation) == source.link, source.name);
        const auto at = readme.find(source.readme);
        CHECK_MSG(at != std::string::npos, source.name);
        if (at == std::string::npos) continue;
        const auto entry = readme.substr(at, readme.find('\n', at) - at);
        CHECK_MSG(entry.find(source.link) != std::string::npos, source.name);
        const std::string author = source.author;
        CHECK_MSG(entry.find(author.substr(0, author.find(' '))) != std::string::npos, source.name);  // the surname
    }
    for (const auto& e : examples())
        CHECK_MSG((e.title.find("(measured)") != std::string_view::npos) == !e.citation.empty(), std::string(e.name));
}

TEST_CASE(examples_fit, "examples: each opens with an equation that fits every run") {
    for (const auto& e : examples()) {
        const size_t n = uses_level(e.model) ? 1 : runs_of(e).size();
        CHECK(n > 0);
        for (size_t k = 0; k < n; ++k) {
            const auto out = analyse(request_of(e, e.model, k));
            CHECK_MSG(out.analysis.has_value(), std::string(e.name) + ": " + out.error);
            if (out.analysis) CHECK_MSG(out.analysis->linear || out.analysis->fit.status == FitStatus::Converged,
                                        std::string(e.name));
        }
    }
}

TEST_CASE(examples_constants, "examples: the data give back the constants they were simulated with") {
    for (const auto& e : examples()) {
        if (e.constants.empty()) continue;
        const auto a = test::must_analyse(request_of(e, e.truth));
        const auto rows = a.parameter_rows();
        for (size_t j = 0; j < e.constants.size(); ++j) {
            if (rows[j].fixed) CHECK(rows[j].value == e.constants[j]);
            else CHECK_MSG(std::fabs(rows[j].value - e.constants[j]) <= 3.0 * rows[j].sd,
                           std::string(e.name) + ": " + rows[j].name);
        }
        // Among its rivals the true equation is best, or no worse than one
        // it is a special case of.
        if (rival_equations(e.truth).size() < 2) continue;
        const auto comparison = compare_equations(request_of(e, e.truth));
        for (const auto& r : comparison.rows) {
            if (r.model != e.truth) continue;
            if (e.truth == M::InhibitionLinear) {
                // The example supplies no enzyme concentration for tight binding.
                CHECK(r.rankable() && std::isnan(r.deltaAicc));
                CHECK(comparison.ranking() == EquationComparison::Ranking::Insufficient);
            } else CHECK_MSG(r.deltaAicc < 2.0, std::string(e.name));
            for (const auto& t : r.tests) CHECK_MSG(t.p > 0.01, std::string(e.name));
        }
    }
    // The wild type and the two mutants: Km, and kcat from [E]t.
    const auto& mutants = named("kcat");
    const auto p = *parse_project(text_of(mutants)).project;
    CHECK(p.enzyme == 0.01 && p.rateTime == TimeUnit::Minute && p.xUnit == "µM" && p.yUnit == "µM/min");
    const double km[] = {20, 160, 22}, kcat[] = {50, 45, 2.5};
    CHECK(p.runs.size() == 3);
    for (size_t k = 0; k < p.runs.size() && k < 3; ++k) {
        auto r = test::request(p.model, p.runs[k].points);
        r.params = p.params;
        r.enzyme = p.enzyme;
        r.rateTime = p.rateTime;
        const auto a = test::must_analyse(r);
        CHECK_NEAR(a.fit.p[0], km[k], 3.0 * a.fit.sd[0]);
        const auto d = a.derived_quantities();
        CHECK(d.size() == 2 && d[0].name == "kcat");
        CHECK_NEAR(d[0].value, kcat[k], 3.0 * d[0].sd);
    }
}

TEST_CASE(examples_measured, "examples: the measured data give the published results") {
    // Puromycin (Bates & Watts 1988): see test_validation.cpp.
    const auto& puro = named("puromycin");
    auto a = test::must_analyse(request_of(puro, M::MichaelisMenten, 0));
    CHECK(a.data.size() == 12);
    CHECK_NEAR(a.fit.p[0], 0.0641213, 1e-7);
    CHECK_NEAR(a.fit.p[1], 212.684, 1e-3);
    a = test::must_analyse(request_of(puro, M::MichaelisMenten, 1));
    CHECK(a.data.size() == 11);
    CHECK_NEAR(a.fit.p[0], 0.04771, 5e-6);
    CHECK_NEAR(a.fit.p[1], 160.3, 0.05);
    // NIST's Norris, certified.
    a = test::must_analyse(request_of(named("norris"), M::Linear));
    CHECK(a.data.size() == 36);
    CHECK_REL(a.linear->intercept, -0.262323073774029, 1e-9);
    CHECK_REL(a.linear->slope, 1.00211681802045, 1e-9);
    // GAPDH in torpor (Bell et al. 2014): Ea 54 kJ/mol, the mean of five.
    const auto& gapdh = named("gapdh");
    const size_t n = runs_of(gapdh).size();
    CHECK(n == 5);
    double sum = 0.0;
    for (size_t k = 0; k < n; ++k) sum += test::must_analyse(request_of(gapdh, M::Arrhenius, k)).fit.p[1] * 4.184;
    CHECK_NEAR(sum / static_cast<double>(n), 53.99, 0.01);
}

TEST_CASE(examples_second_look, "examples: the fits that need a second look show why") {
    // Every [S] below Km: neither constant is known to 20%.
    auto a = test::must_analyse(request_of(named("low-substrate"), M::MichaelisMenten));
    CHECK(a.xMax < 0.5 * a.fit.p[0]);
    CHECK(a.fit.sd[0] > 0.2 * a.fit.p[0] && a.fit.sd[1] > 0.2 * a.fit.p[1]);
    CHECK_NEAR(a.fit.p[0], 15.0, 2.0 * a.fit.sd[0]);
    // One wrong point: the eighth alone is flagged, and without it the
    // constants come back.
    auto req = request_of(named("outlier"), M::MichaelisMenten);
    a = test::must_analyse(req);
    CHECK(std::count(a.largeResidual.begin(), a.largeResidual.end(), true) == 1 && a.largeResidual[7]);
    const double sd = a.fit.sd[0];
    req.data.erase(req.data.begin() + 7);
    a = test::must_analyse(req);
    CHECK_NEAR(a.fit.p[0], 2.5, 3.0 * a.fit.sd[0]);
    CHECK_NEAR(a.fit.p[1], 12.0, 3.0 * a.fit.sd[1]);
    CHECK(a.fit.sd[0] < 0.25 * sd);
    // The wrong equation: the residuals show a pattern, and the comparison
    // finds the right one.
    req = request_of(named("wrong-equation"), M::MichaelisMenten);
    a = test::must_analyse(req);
    CHECK(a.residualTests.runsTestable && !a.residualTests.runsRandom);
    const auto cmp = compare_equations(req);
    CHECK(cmp.rows.front().model == M::HillGt0 && cmp.rows[1].deltaAicc > 10.0);
}

TEST_CASE(examples_formats, "examples: the same runs in three file formats") {
    const auto columns = runs_of(named("hill-runs"));
    CHECK(columns.size() == 4);
    for (const char* other : {"runs-in-rows", "print-file"}) {
        const auto runs = runs_of(named(other));
        CHECK(runs.size() == columns.size());
        for (size_t k = 0; k < runs.size() && k < columns.size(); ++k) {
            CHECK(runs[k].points.size() == columns[k].points.size());
            for (size_t i = 0; i < runs[k].points.size() && i < columns[k].points.size(); ++i)
                CHECK(runs[k].points[i].x == columns[k].points[i].x && runs[k].points[i].y == columns[k].points[i].y);
        }
    }
    CHECK(columns[2].points.size() == 7);  // run 3 misses a value
    // Read the other way round, a table whose rows start with names has no
    // concentrations: the program then tries it in rows.
    CHECK(!parse_run_table(text_of(named("runs-in-rows")), false).file);
}

TEST_CASE(examples_coverage, "examples: between them they cover every equation and setting") {
    std::set<M> followed;
    std::set<K> kinds;
    bool units = false, enzyme = false, assay = false, weights = false, calculate = false, questioned = false;
    for (const auto& e : examples()) {
        followed.insert(e.truth);
        kinds.insert(e.kind);
        units = units || !e.xUnit.empty();
        enzyme = enzyme || e.enzyme > 0.0;
        assay = assay || (e.assaySubstrate > 0.0 && e.assayKm > 0.0);
        weights = weights || e.weighting != Weighting::None;
        calculate = calculate || !e.calculate.empty();
        questioned = questioned || (e.model != e.truth && !uses_level(e.truth));
    }
    CHECK(kinds.size() == 5);
    CHECK(units && enzyme && assay && weights && calculate && questioned);
    for (const auto& def : all_models()) {
        // The forms with h >= 1 are for the same data as those with h > 0.
        M m = def.id;
        if (m == M::HillGe1) m = M::HillGt0;
        if (m == M::ActivatorGe1) m = M::ActivatorGt0;
        CHECK_MSG(followed.count(m) == 1, std::string(def.shortName));
    }
    for (const auto& [name, m] : {std::pair("hill-runs", M::HillGe1), std::pair("activator", M::ActivatorGe1)}) {
        const auto a = test::must_analyse(request_of(named(name), m));
        CHECK(a.fit.status == FitStatus::Converged && a.parameters_at_bounds().empty());
    }
}
