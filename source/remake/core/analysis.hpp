#pragma once
// One complete analysis: validate the data, build initial estimates, fit,
// and compute the statistics shown on screen and in reports
// (KIN_CD.CPP calculate_parameters and the print_*_results routines).

#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/fit.hpp"
#include "core/models.hpp"
#include "core/stats.hpp"

namespace kin {

enum class GuessMode { Automatic = 1, Manual = 2 };

// The time unit of the rates, for turnover numbers and activation
// parameters, which are given per second.
enum class TimeUnit { Second = 1, Minute = 2, Hour = 3 };
double seconds_per(TimeUnit u);
const char* time_unit_name(TimeUnit u);  // "second"

// The temperature that activation parameters and Q10 are given at, in
// degrees Celsius (Q10 from it to 10 degrees above).
inline constexpr double kActivationAtC = 25.0;

struct AnalysisRequest {
    ModelId model = ModelId::MichaelisMenten;
    std::vector<Point> data;  // any order; rows with a NaN coordinate are ignored
    std::vector<ParamSetting> params;
    Method method = Method::Marquardt;
    GuessMode guess = GuessMode::Automatic;
    int maxIterations = 0;    // 0: method default
    // Version 4. Weights for the non-linear equations (linear regression
    // is not weighted).
    Weighting weighting = Weighting::None;
    // The enzyme's total concentration, in the concentration unit of the
    // rates, for kcat; 0 for none. And the time unit of the rates.
    double enzyme = 0.0;
    TimeUnit rateTime = TimeUnit::Minute;
    // For Ki from an inhibitor's I50 (Cheng-Prusoff): the substrate's
    // concentration in the assays and its Km, in the units of [I]; 0 for none.
    double assaySubstrate = 0.0, assayKm = 0.0;
    // For the equations with a second variable: each point's (the run's
    // level), one per entry of data.
    std::vector<double> z;
};

struct ParamRow {
    std::string name;
    double value = 0.0;
    double sd = 0.0;
    bool fixed = false;
    bool derived = false;  // e.g. Ea in kJ/mol, computed from Ea in kcal/mol
    // 95% confidence interval, value +/- t SD; NaN without one.
    double lo = std::numeric_limits<double>::quiet_NaN();
    double hi = std::numeric_limits<double>::quiet_NaN();
    // Derived quantities: their unit ("{x}" stands for the unit of X, see
    // fill_x_unit) and how they were found.
    std::string unit;
    std::string about;
};

// A derived quantity's unit with the unit of X in place of {x} ("1/s per
// uM"), or, without one, "1/s per unit of [S]".
std::string fill_x_unit(const std::string& unit, const std::string& xUnit, std::string_view xName);

// A free parameter that ended the fit at one of its bounds.
struct BoundHit {
    int index = 0;      // into the model's parameters
    bool upper = false;
    double bound = 0.0;
};

struct Analysis {
    AnalysisRequest request;      // parameters as actually used
    std::vector<Point> data;      // valid points sorted by x, then y (by z, then x, with z)
    std::vector<double> z;        // each point's second variable, with an equation that has one
    double xMin = 0, xMax = 0, yMin = 0, yMax = 0;
    FitResult fit;                // for linear regression: filled from `linear`
    std::optional<LinearRegression> linear;
    std::vector<double> yhat;
    std::vector<double> resid;
    std::vector<bool> largeResidual;  // |resid| >= 2 standard deviations
    ResidualTests residualTests;
    std::vector<std::string> notes;
    std::string description;      // e.g. "Michaelis-Menten/VARIABLE Vmax"
    std::vector<double> weights;  // one per point, when weighted
    // Goodness of fit (weighted, with weights): R squared, and AICc for
    // comparing equations fitted to the same data. NaN when not defined.
    double r2 = std::numeric_limits<double>::quiet_NaN();
    double aicc = std::numeric_limits<double>::quiet_NaN();

    ModelId model() const { return request.model; }
    // v3.51's rows (with Ea in kJ/mol for the Arrhenius equation), and
    // their 95% confidence intervals.
    std::vector<ParamRow> parameter_rows() const;
    // Version 4's quantities derived from the fit, with SDs from the
    // parameters' covariance: kcat (and kcat/Km) once the enzyme's
    // concentration is given; for the Arrhenius equation, the activation
    // enthalpy and Q10, and with the enzyme's concentration the activation
    // entropy and free energy.
    std::vector<ParamRow> derived_quantities() const;
    // Title of the result block, e.g. "MARQUARDT-LEVENBERG minimization".
    std::string method_title() const;
    // Interpretation lines from v3.51: substrate and velocity range relative
    // to the fitted constants, fold activation, Hill-coefficient test, and
    // for linear regression the t and F tests.
    std::vector<std::string> interpretation() const;
    std::vector<std::string> residual_test_lines() const;
    // Free parameters that ended at (within a relative 1e-9 of) a bound: the
    // data did not determine them. v3.51 did not report this, so the reports
    // leave it out; the modern interface shows it.
    std::vector<BoundHit> parameters_at_bounds() const;
};

struct AnalysisOutcome {
    std::optional<Analysis> analysis;
    std::string error;
};

AnalysisOutcome analyse(const AnalysisRequest& request);

// Rival equations fitted to the same data, with the same weights: how well
// each fits for its number of constants (AICc and Akaike weights), and the
// extra sum of squares F test of each against the more general ones it is a
// special case of.
struct EquationComparison {
    struct FTest {
        ModelId against;
        double f = 0.0, p = 1.0;
        int dfn = 0, dfd = 0;
        // The special case is on the edge of the general equation's range
        // (a constant zero or infinite), where P is conservative.
        bool edge = false;
    };
    struct Row {
        ModelId model;
        std::optional<Analysis> analysis;  // none if the fit failed
        std::string error;
        double deltaAicc = std::numeric_limits<double>::quiet_NaN();
        double akaikeWeight = std::numeric_limits<double>::quiet_NaN();
        std::vector<FTest> tests;
    };
    std::vector<Row> rows;  // best (lowest AICc) first; failed fits last
};
// The equations an equation is compared with, itself included (for
// example the four kinds of inhibition); just itself when there are none.
std::vector<ModelId> rival_equations(ModelId model);
// `request` with each rival in turn as its equation, with its default
// settings (the chosen one keeps the request's).
EquationComparison compare_equations(const AnalysisRequest& request);
// The special case of `model` that its constant `param` at the upper (or
// lower) bound of its range stands for: Kiu at its upper bound is
// competitive inhibition, say. None if there is none.
std::optional<ModelId> special_case_at_bound(ModelId model, int param, bool upper);

// Valid points sorted by x then y.
std::vector<Point> clean_data(const std::vector<Point>& data);

int free_param_count(ModelId model, const std::vector<ParamSetting>& params);

// v3.51 warned when #points <= #free parameters + 1.
bool too_few_points(ModelId model, const std::vector<ParamSetting>& params, size_t points);

std::string model_description(ModelId model, const std::vector<ParamSetting>& params);

// "%g"-style number formatting used throughout the reports.
std::string fmt_g(double v, int precision = 6);

}  // namespace kin
