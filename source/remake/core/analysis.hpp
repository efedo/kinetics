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
    std::vector<Point> data;      // valid points sorted by x, then y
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

// Valid points sorted by x then y.
std::vector<Point> clean_data(const std::vector<Point>& data);

int free_param_count(ModelId model, const std::vector<ParamSetting>& params);

// v3.51 warned when #points <= #free parameters + 1.
bool too_few_points(ModelId model, const std::vector<ParamSetting>& params, size_t points);

std::string model_description(ModelId model, const std::vector<ParamSetting>& params);

// "%g"-style number formatting used throughout the reports.
std::string fmt_g(double v, int precision = 6);

}  // namespace kin
