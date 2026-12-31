#include "core/examples.hpp"

namespace kin {
namespace {

using M = ModelId;
using K = ExampleKind;

constexpr std::string_view kSubstrate = "Substrate saturation", kActivators = "Activators", kInhibitors = "Inhibitors",
                           kKinds = "Kinds of inhibition", kTwo = "Two substrates", kPh = "pH and temperature",
                           kTime = "Time courses", kLines = "Straight lines", kSecond = "Fits that need a second look",
                           kFiles = "File formats";

// The groups follow the Equation list's, then what is not an equation. A
// field left out keeps its default in examples.hpp (one run in two columns,
// Michaelis-Menten, no units, no [E]t). The tests (test_examples.cpp) check
// that every file in examples/ is listed here once.
const std::vector<Example>& table() {
    static const std::vector<Example> all = {
        // ---- substrate saturation --------------------------------------------
        {.name = "michaelis-menten", .alias = "", .group = kSubstrate, .title = "Michaelis-Menten",
         .about = "Ten points, simulated. The place to start.", .file = "substrate/michaelis_menten.csv"},
        {.name = "kcat", .alias = "", .group = kSubstrate, .title = "kcat: a wild type and two mutants",
         .about = "Three runs fitted one by one, with units and [E]t 0.01 µM for kcat and kcat/Km. Mutant A binds "
                  "its substrate weakly; mutant B turns it over slowly. Simulated: Km 20, 160 and 22 µM; kcat 50, "
                  "45 and 2.5 per second. A saved analysis.",
         .file = "substrate/mutants.kinetics", .kind = K::Analysis},
        {.name = "puromycin", .alias = "", .group = kSubstrate, .title = "Puromycin, treated and untreated (measured)",
         .about = "Two runs of duplicates, the standard example of Bates & Watts. Their fits: Km 0.0641 and "
                  "0.0477 ppm, Vmax 212.7 and 160.3.",
         .file = "substrate/puromycin.csv", .kind = K::Runs, .xUnit = "ppm", .yUnit = "counts/min²",
         .citation = "Treloar MA (1974) Effects of puromycin on galactosyltransferase of Golgi membranes. MSc thesis, "
                     "University of Toronto. As printed in Bates DM, Watts DG (1988) Nonlinear Regression Analysis "
                     "and Its Applications, Wiley, appendix A1.3. https://doi.org/10.1002/9780470316757"},
        {.name = "weights", .alias = "", .group = kSubstrate, .title = "Replicates with weights",
         .about = "Four replicates at each [S], whose errors grow with v, fitted with weights 1/Y² (Fitting "
                  "options). Simulated: Km 8, Vmax 50, errors of 8%.",
         .file = "substrate/replicates.csv", .constants = {8, 50}, .weighting = Weighting::InverseY2},
        {.name = "hill-runs", .alias = "", .group = kSubstrate, .title = "Hill: four runs of an allosteric enzyme",
         .about = "A run in each column, as a spreadsheet saves them; run 3 misses a value. Simulated.",
         .file = "substrate/hill_runs.csv", .kind = K::Runs, .model = M::HillGt0, .truth = M::HillGt0},
        {.name = "substrate-inhibition", .alias = "", .group = kSubstrate, .title = "Substrate inhibition",
         .about = "Rates that peak and fall at high [S]. Simulated: Km 2, Ksi 12, Vmax 10.",
         .file = "substrate/substrate_inhibition.csv", .model = M::SubstrateInhibition,
         .truth = M::SubstrateInhibition, .constants = {2, 12, 10}},

        // ---- activators ----------------------------------------------------------
        {.name = "activator", .alias = "", .group = kActivators, .title = "Cooperative activator",
         .about = "Some activity without activator, then an S-shaped rise. Simulated: Ka 4, h 2, Vmax 12, v0 2.",
         .file = "activators/activator.csv", .model = M::ActivatorGt0, .truth = M::ActivatorGt0,
         .constants = {4, 2, 12, 2}},
        {.name = "activator-h1", .alias = "", .group = kActivators, .title = "Activator without cooperativity",
         .about = "For the activator equation with h = 1; with h > 0, the test finds no difference from 1. Simulated: "
                  "Ka 4, Vmax 12, v0 2.",
         .file = "activators/activator_h1.csv", .model = M::ActivatorEq1, .truth = M::ActivatorEq1,
         .constants = {4, 12, 2}},

        // ---- inhibitors ------------------------------------------------------------
        {.name = "linear-inhibition", .alias = "", .group = kInhibitors, .title = "I50, and Ki from it",
         .about = "Linear inhibition, with the assays' [S] 10 and Km 5 for Ki (Cheng-Prusoff). Simulated: I50 6, "
                  "v0 10, so a competitive inhibitor's Ki is 2.",
         .file = "inhibitors/linear.csv", .model = M::InhibitionLinear, .truth = M::InhibitionLinear,
         .constants = {6, 10}, .assaySubstrate = 10, .assayKm = 5},
        {.name = "nonlinear-inhibition", .alias = "", .group = kInhibitors, .title = "Steep inhibition curve",
         .about = "Steeper than the linear equation allows. Simulated: I50 4, h 1.8, vmin 1.5, v0 20.",
         .file = "inhibitors/nonlinear_i50.csv", .model = M::InhibitionI50, .truth = M::InhibitionI50,
         .constants = {4, 1.8, 1.5, 20}},
        {.name = "partial-inhibition", .alias = "", .group = kInhibitors, .title = "Partial inhibition",
         .about = "The rate levels off well above zero, so K50 (the mid-point) describes it better than I50. "
                  "Simulated: K50 4, h 1.5, vmin 8, v0 20.",
         .file = "inhibitors/partial.csv", .model = M::InhibitionK50, .truth = M::InhibitionK50,
         .constants = {4, 1.5, 8, 20}},
        {.name = "tight-binding", .alias = "", .group = kInhibitors, .title = "Tight-binding inhibitor",
         .about = "[I] near [E]t, which is 40 in the units of [I]. Simulated: Ki,app 3, v0 10.",
         .file = "inhibitors/tight_binding.csv", .model = M::TightBinding, .truth = M::TightBinding,
         .constants = {3, 10, 40}, .enzyme = 40},

        // ---- kinds of inhibition -------------------------------------------------------
        // Each opens with mixed inhibition, which includes the others, for
        // Compare equations to tell which it is.
        {.name = "competitive", .alias = "", .group = kKinds, .title = "Competitive",
         .about = "Runs at four [I], opened with mixed inhibition: Compare equations, under the graph, finds the kind. "
                  "Simulated: Km 2, Kic 3, Vmax 10.",
         .file = "inhibition_kinds/competitive.csv", .kind = K::Runs, .model = M::MixedInhibition,
         .truth = M::Competitive, .constants = {2, 3, 10}},
        {.name = "uncompetitive", .alias = "", .group = kKinds, .title = "Uncompetitive",
         .about = "Runs at four [I], opened with mixed inhibition: Compare equations, under the graph, finds the kind. "
                  "Simulated: Km 2, Kiu 4, Vmax 10.",
         .file = "inhibition_kinds/uncompetitive.csv", .kind = K::Runs, .model = M::MixedInhibition,
         .truth = M::Uncompetitive, .constants = {2, 4, 10}},
        {.name = "noncompetitive", .alias = "", .group = kKinds, .title = "Noncompetitive",
         .about = "Runs at four [I], opened with mixed inhibition: Compare equations, under the graph, finds the kind. "
                  "Simulated: Km 2, Ki 5, Vmax 10.",
         .file = "inhibition_kinds/noncompetitive.csv", .kind = K::Runs, .model = M::MixedInhibition,
         .truth = M::Noncompetitive, .constants = {2, 5, 10}},
        {.name = "mixed", .alias = "inhibition", .group = kKinds, .title = "Mixed",
         .about = "Runs at four [I]. Simulated: Km 2, Kic 3, Kiu 9, Vmax 10.", .file = "inhibition_kinds/mixed.csv",
         .kind = K::Runs, .model = M::MixedInhibition, .truth = M::MixedInhibition, .constants = {2, 3, 9, 10}},

        // ---- two substrates ----------------------------------------------------------------
        {.name = "sequential", .alias = "", .group = kTwo, .title = "Sequential",
         .about = "Runs at four [B]; the double-reciprocal lines meet left of the axis. Simulated: KiA 3, KmA 1.5, "
                  "KmB 3, Vmax 10.",
         .file = "two_substrates/sequential.csv", .kind = K::Runs, .model = M::Sequential, .truth = M::Sequential,
         .constants = {3, 1.5, 3, 10}},
        {.name = "ping-pong", .alias = "two-substrates", .group = kTwo, .title = "Ping-pong",
         .about = "Runs at four [B], opened with the sequential equation: Compare equations finds that ping-pong is "
                  "enough. Its double-reciprocal lines are parallel. Simulated: KmA 1.5, KmB 3, Vmax 10.",
         .file = "two_substrates/ping_pong.csv", .kind = K::Runs, .model = M::Sequential, .truth = M::PingPong,
         .constants = {1.5, 3, 10}},

        // ---- pH and temperature ----------------------------------------------------------------
        {.name = "ph-bell", .alias = "ph", .group = kPh, .title = "pH profile: a bell",
         .about = "Two ionisations. Simulated: pKa 5.8 and 8.6, Vmax 10.", .file = "ph_temperature/ph_bell.csv",
         .model = M::PhBell, .truth = M::PhBell, .constants = {5.8, 8.6, 10}},
        {.name = "ph-acid-limb", .alias = "", .group = kPh, .title = "pH profile: acid limb",
         .about = "Activity rises to a plateau, as chymotrypsin's kcat does. Simulated: pKa 6.9, Vmax 10.",
         .file = "ph_temperature/ph_acid_limb.csv", .model = M::PhAcidLimb, .truth = M::PhAcidLimb,
         .constants = {6.9, 10}},
        {.name = "ph-alkaline-limb", .alias = "", .group = kPh, .title = "pH profile: alkaline limb",
         .about = "Activity falls from a plateau. Simulated: pKa 8.8, Vmax 10.",
         .file = "ph_temperature/ph_alkaline_limb.csv", .model = M::PhAlkalineLimb, .truth = M::PhAlkalineLimb,
         .constants = {8.8, 10}},
        {.name = "arrhenius", .alias = "", .group = kPh, .title = "Arrhenius, with activation parameters",
         .about = "log10(v) from 5 to 40 °C, with [E]t 0.01 for the activation entropy and free energy. "
                  "Simulated: Ea 12 kcal/mol, log10(A) 9.",
         .file = "ph_temperature/arrhenius.csv", .model = M::Arrhenius, .truth = M::Arrhenius, .constants = {9, 12},
         .enzyme = 0.01},
        {.name = "gapdh", .alias = "", .group = kPh, .title = "Arrhenius: ground squirrel GAPDH (measured)",
         .about = "Five muscle preparations from animals in torpor. The paper's Ea is 54 ± 2 kJ/mol; these five "
                  "average 54.0.",
         .file = "ph_temperature/gapdh_arrhenius.csv", .kind = K::Runs, .model = M::Arrhenius, .truth = M::Arrhenius,
         .citation = "Bell RAV, Smith JC, Storey KB (2014) Purification and properties of glyceraldehyde-3-phosphate "
                     "dehydrogenase from the skeletal muscle of the hibernating ground squirrel, Ictidomys "
                     "tridecemlineatus. PeerJ 2:e634, Data S1 (CC BY), as log10 of the rates. "
                     "https://doi.org/10.7717/peerj.634"},

        // ---- time courses --------------------------------------------------------------------------
        {.name = "inactivation", .alias = "", .group = kTime, .title = "Time-dependent inactivation",
         .about = "Activity left over time at five [I]. Simulated: kinact 0.25, KI 6, A0 100.",
         .file = "time_courses/inactivation.csv", .kind = K::Runs, .model = M::Inactivation, .truth = M::Inactivation,
         .constants = {0.25, 6, 100}},
        {.name = "progress", .alias = "", .group = kTime, .title = "Progress curves",
         .about = "Product over time from three starting [S], with each curve's initial rate. Simulated: Km 4, "
                  "Vmax 1.5.",
         .file = "time_courses/progress_curves.csv", .kind = K::Runs, .model = M::ProgressCurve,
         .truth = M::ProgressCurve, .constants = {4, 1.5}},

        // ---- straight lines -----------------------------------------------------------------------------
        {.name = "standard-curve", .alias = "", .group = kLines, .title = "Standard curve: read off an unknown",
         .about = "A protein assay's standards in duplicate; the Calculate box reads the amount for an absorbance of "
                  "0.4 off the line (about 11). Simulated: intercept 0.05, slope 0.032.",
         .file = "straight_lines/standard_curve.csv", .model = M::Linear, .truth = M::Linear,
         .constants = {0.05, 0.032}, .calculate = "0.4"},
        {.name = "norris", .alias = "", .group = kLines, .title = "Linear regression: NIST Norris (measured)",
         .about = "Calibration of ozone monitors, a NIST reference dataset. Certified: intercept -0.262323, slope "
                  "1.002117.",
         .file = "straight_lines/norris.csv", .model = M::Linear, .truth = M::Linear,
         .citation = "Norris J, Calibration of Ozone Monitors. NIST Statistical Reference Datasets, Norris. "
                     "https://www.itl.nist.gov/div898/strd/lls/data/Norris.shtml"},

        // ---- fits that need a second look --------------------------------------------------------------------
        {.name = "low-substrate", .alias = "", .group = kSecond, .title = "Every [S] below Km",
         .about = "The curve never bends enough to fix Km and Vmax, and the verdict says which points would help. "
                  "Simulated: Km 15, Vmax 30.",
         .file = "second_look/low_substrate.csv"},
        {.name = "outlier", .alias = "", .group = kSecond, .title = "One wrong point",
         .about = "Point 8 was entered wrong; its residual shows it in amber. Simulated: Km 2.5, Vmax 12.",
         .file = "second_look/outlier.csv"},
        {.name = "wrong-equation", .alias = "", .group = kSecond, .title = "The wrong equation",
         .about = "An S-shaped curve opened with Michaelis-Menten: the residuals show a pattern, and Compare equations "
                  "finds the Hill equation. Simulated: Km 4, h 2.5, Vmax 12.",
         .file = "second_look/wrong_equation.csv", .truth = M::HillGt0, .constants = {4, 2.5, 12}},

        // ---- file formats ----------------------------------------------------------------------------------------
        {.name = "runs-in-rows", .alias = "", .group = kFiles, .title = "Runs in rows",
         .about = "The four Hill runs with a run in each row, which the Runs tab chooses.",
         .file = "file_formats/runs_in_rows.csv", .kind = K::RunsInRows, .model = M::HillGt0, .truth = M::HillGt0},
        {.name = "print-file", .alias = "", .group = kFiles, .title = "Version 3.51's spreadsheet print file",
         .about = "The four Hill runs in the format the DOS program read.", .file = "file_formats/spreadsheet_runs.txt",
         .kind = K::Runs, .model = M::HillGt0, .truth = M::HillGt0},
        {.name = "plate", .alias = "", .group = kFiles, .title = "MPA plate file, in the classic interface",
         .about = "Two inhibition datasets from a plate reader's program, which the classic interface reads: it opens "
                  "there, with the plate's eight [I] in the table. Calculate > automatic preview (Alt+W) fits "
                  "each dataset; Ctrl+F12 comes back here.",
         .file = "file_formats/mpa_plate.txt", .kind = K::Plate, .model = M::InhibitionLinear,
         .truth = M::InhibitionLinear},
    };
    return all;
}

}  // namespace

std::span<const Example> examples() { return table(); }

const Example* example_named(std::string_view name) {
    for (const auto& e : table())
        if (!name.empty() && (name == e.name || name == e.alias)) return &e;
    return nullptr;
}

}  // namespace kin
