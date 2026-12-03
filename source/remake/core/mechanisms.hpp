#pragma once
// Enzyme mechanisms beyond v3.51's eleven equations: substrate inhibition,
// the kinds of inhibition, two-substrate reactions, tight binding, pH
// profiles, time-dependent inactivation and progress curves. Each is fitted
// to all the runs of an analysis at once (a run is one level of the second
// variable, such as [I] or [B]), by weighted least squares, and the
// equations for a study are compared with one another.
//
// PROTOTYPE: the modern interface's Mechanisms tab. v3.51's equations, their
// fits and reports are untouched.

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/fit.hpp"
#include "core/lsq.hpp"

namespace kin {

// One measurement: x is [S], [A], [I], pH or time; z the second variable.
struct Obs {
    double x = 0.0;
    double z = 0.0;
    double y = 0.0;
    bool operator==(const Obs&) const = default;
};

enum class Study { SingleCurve, Inhibition, TwoSubstrates, TightBinding, PhProfile, Inactivation, Progress };
inline constexpr Study kStudies[] = {Study::SingleCurve, Study::Inhibition,   Study::TwoSubstrates, Study::TightBinding,
                                     Study::PhProfile,   Study::Inactivation, Study::Progress};

struct StudyDef {
    Study id;
    std::string_view name;   // "Inhibition"
    std::string_view about;  // what the data are
    std::string_view xName;  // "[S]"
    std::string_view zName;  // "[I]", or empty without a second variable
    std::string_view yName;  // "v"
    std::string_view constantName;  // "[E]t", or empty: a known constant the equations need
};
const StudyDef& study_def(Study s);

enum class MechId {
    MichaelisMenten,
    SubstrateInhibition,
    Hill,
    Competitive,
    Uncompetitive,
    Noncompetitive,
    Mixed,
    PingPong,
    Sequential,
    SimpleBinding,
    Morrison,
    PhAcidLimb,
    PhAlkalineLimb,
    PhBell,
    Inactivation,
    Progress,
};

struct MechParam {
    std::string_view name;
    double min, max;
};

struct MechDef {
    MechId id;
    Study study;
    std::string_view name;
    std::string_view equation;
    std::vector<MechParam> params;
    // The more general equations this one is a special case of, for the
    // extra sum of squares F test. `edge`: the special case is on the edge
    // of the general equation's range (a parameter zero or infinite), where
    // the F test's P is conservative.
    struct Within {
        MechId id;
        bool edge;
    };
    std::vector<Within> within;
};
const MechDef& mech_def(MechId id);
std::span<const MechDef> all_mechanisms();
std::vector<MechId> mechanisms_of(Study s);

// The equation at (x, z); `constant` is the study's known constant. With
// `grad`, also its derivatives by the parameters. Returns false where it
// can't be evaluated.
bool mech_evaluate(MechId id, double x, double z, double constant, std::span<const double> p, double& value,
                   std::span<double> grad = {});

// Weights (fit.hpp's), with replicates grouped by (x, z), scaled to average
// 1. `error` says why they can't be made.
std::vector<double> make_weights(std::span<const Obs> data, Weighting w, std::string* error = nullptr);

struct MechParamResult {
    std::string name;
    double value = 0.0, sd = 0.0;
    double lo = 0.0, hi = 0.0;  // 95% confidence interval, value +/- t SD
    // Not determined by the data: the fit ran to the end of its range, or
    // towards it with no finite SD (a ratio of constants can be determined
    // while each of them grows without limit).
    bool atBound = false;
};

struct MechFit {
    MechId id = MechId::MichaelisMenten;
    bool ok = false;
    std::string message;
    std::vector<MechParamResult> params;
    LsqResult lsq;
    double residualSd = 0.0;  // weighted
    double r2 = 0.0;          // weighted
    double aicc = 0.0;
    std::vector<double> yhat;  // per observation
};
MechFit fit_mechanism(MechId id, std::span<const Obs> data, Weighting weighting, double constant = 0.0);

// A model selection: every equation of a study fitted to the same data with
// the same weights.
struct MechComparison {
    struct Row {
        MechFit fit;
        double deltaAicc = 0.0;
        double akaikeWeight = 0.0;  // the probability it is the best of these
        // Extra sum of squares F tests against more general equations: a
        // small P means this simpler one does not fit as well.
        struct FTest {
            MechId against;
            double f = 0.0, p = 1.0;
            int dfn = 0, dfd = 0;
            bool edge = false;
        };
        std::vector<FTest> tests;
    };
    std::vector<Row> rows;  // best (lowest AICc) first
    std::string error;
};
MechComparison compare_mechanisms(Study study, std::span<const Obs> data, Weighting weighting, double constant = 0.0);

// A value with its standard deviation, derived from a fit's parameters by
// the delta method (the parameters' covariance included).
struct Derived {
    std::string name;
    double value = 0.0, sd = 0.0;
};
// kcat = Vmax/[E]t and kcat/Km, from a fit with Vmax and Km; empty without
// them, or with no enzyme concentration.
std::vector<Derived> turnover(const MechFit& fit, double enzyme);

// Ki from an IC50 (Cheng & Prusoff 1973), for the kinds of inhibition, at
// substrate concentration s.
double cheng_prusoff(MechId kind, double ic50, double s, double km);

// Activation parameters (Eyring, transmission coefficient 1) from rate
// constants k (per second) at temperatures in degrees Celsius: a straight
// line of ln(k/T) against 1/T.
struct Eyring {
    bool ok = false;
    std::string error;
    double dH = 0.0, sdDH = 0.0;    // kJ/mol
    double dS = 0.0, sdDS = 0.0;    // J/(mol K)
    double dG = 0.0, sdDG = 0.0;    // kJ/mol at atC
    double ea = 0.0;                // kJ/mol, dH + RT at atC
    double q10 = 0.0;               // rate ratio from atC to atC + 10
    double atC = 25.0;
};
Eyring eyring(std::span<const Obs> k, double atC);

// The initial rate of a progress curve (x time, y signal): the slope of the
// longest starting stretch of at least five points that a parabola does not
// fit better than a line (F test, P >= 0.05), divided by the absorptivity
// times the path length (epsilon l). On a curve that bends it reads low, by
// more than its SD shows (4 to 9% in simulations): not for use as it is.
struct InitialRate {
    bool ok = false;
    std::string error;
    double rate = 0.0, sd = 0.0;
    int points = 0;  // in the stretch
};
InitialRate initial_rate(std::span<const Obs> curve, double epsilonPath = 1.0);

}  // namespace kin
