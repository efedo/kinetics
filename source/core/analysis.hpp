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

// Initial estimates: from the data (guess.hpp), or the settings' values.
enum class GuessMode { Automatic = 1, Manual = 2 };

// The time unit of the rates, for turnover numbers and activation
// parameters, which are given per second.
enum class TimeUnit { Second = 1, Minute = 2, Hour = 3 };
double seconds_per(TimeUnit u);
const char* time_unit_name(TimeUnit u);  // "second"

// The temperature that activation parameters and Q10 are given at, in
// degrees Celsius (Q10 from it to 10 degrees above).
inline constexpr double kActivationAtC = 25.0;

// What to analyse and how: the input to analyse().
struct AnalysisRequest {
    ModelId model = ModelId::MichaelisMenten;
    std::vector<Point> data;  // any order; rows with a non-finite coordinate are ignored
    // One per parameter of `model`; a list of another length is replaced by the defaults.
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

// The same observations supply both the fixed-value preview and the fit.
std::optional<double> mean_at_zero(const std::vector<Point>& data);

// A row of the parameter table: a fitted constant, or a quantity derived from them.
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
    bool atBound = false;  // this parameter or an input to this derived quantity is at a limit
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

// The result of analyse(): the data as used, the fit, and its statistics.
// yhat, resid, largeResidual and weights are parallel to data.
struct Analysis {
    AnalysisRequest request;      // parameters as actually used
    std::vector<Point> data;      // valid points sorted by x, then y (by z, then x, with z)
    std::vector<double> z;        // each point's second variable, with an equation that has one
    double xMin = 0, xMax = 0, yMin = 0, yMax = 0;
    FitResult fit;                // for linear regression: filled from `linear`, without cov
    std::optional<LinearRegression> linear;
    std::vector<double> yhat;
    std::vector<double> resid;
    std::vector<bool> largeResidual;  // sqrt(weight) |resid| >= 2 residual SDs (never when the SD is 0)
    ResidualTests residualTests;
    std::vector<std::string> notes;
    std::string description;      // e.g. "Michaelis-Menten/VARIABLE Vmax"
    std::vector<double> weights;  // one per point, scaled to average 1, when weighted
    // Goodness of fit (weighted, with weights): R squared about the mean
    // (with a fixed intercept too), and AICc (k = free parameters + 1) for
    // comparing equations fitted to the same data. NaN when not defined.
    double r2 = std::numeric_limits<double>::quiet_NaN();
    double aicc = std::numeric_limits<double>::quiet_NaN();

    ModelId model() const { return request.model; }
    // Fitted values keep a straight line's centred coordinates throughout.
    double predict(double x, double zLevel = 0.0) const;
    std::optional<double> predict_x(double y) const;
    // The signed value used for the two-SD flag. With unit weights this is the raw residual.
    double weighted_residual(size_t i) const;
    // v3.51's rows (with Ea in kJ/mol for the Arrhenius equation), and
    // their 95% confidence intervals.
    std::vector<ParamRow> parameter_rows() const;
    // Version 4's quantities derived from the fit, with SDs from the
    // parameters' covariance (delta method): kcat (and kcat/Km) once the
    // enzyme's concentration is given; Ki from an I50 (Cheng-Prusoff) given
    // the assays' [S] and Km; tight binding's IC50, the pH optimum, kinact/KI
    // and each progress curve's initial rate; for the Arrhenius equation, the
    // activation enthalpy and Q10, and with the enzyme's concentration the
    // activation entropy and free energy.
    std::vector<ParamRow> derived_quantities() const;
    // Title of the result block, e.g. "MARQUARDT-LEVENBERG minimization".
    std::string method_title() const;
    // Interpretation lines from v3.51: substrate and velocity range relative
    // to the fitted constants, fold activation, Hill-coefficient test, and
    // for linear regression the t and F tests. Rounded, their figures have
    // only the digits the data support (core/figures.hpp); otherwise v3.51's.
    std::vector<std::string> interpretation(bool rounded = false) const;
    std::vector<std::string> residual_test_lines(bool rounded = false) const;
    // Free parameters that ended at (within a relative 1e-9 of) a bound: the
    // the usual two-sided interval is unreliable for them and their derived quantities.
    std::vector<BoundHit> parameters_at_bounds() const;
    bool hill_test_constrained(size_t index) const;
    bool reportable(bool stale) const { return !stale && fit.status == FitStatus::Converged; }
};

// Either an analysis, or the reason there is none.
struct AnalysisOutcome {
    std::optional<Analysis> analysis;
    std::string error;
};

// Validates the data and settings, fits (from several starts for version 4's
// equations from m on), and fills in every statistic.
AnalysisOutcome analyse(const AnalysisRequest& request);

// Rival equations fitted to the same data, with the same weights: how well
// each fits for its number of constants (AICc and Akaike weights), and the
// extra sum of squares F test of each against the more general ones it is a
// special case of.
struct EquationComparison {
    struct FTest {
        ModelId against;
        // F = ((SSspecial - SSgeneral) / dfn) / (SSgeneral / dfd): dfn is the
        // general equation's extra free constants, dfd its residual dof.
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
        bool converged() const;
        bool rankable() const;
        // Leave both blank unless at least two fits can be ranked.
        double deltaAicc = std::numeric_limits<double>::quiet_NaN();
        double akaikeWeight = std::numeric_limits<double>::quiet_NaN();
        std::vector<FTest> tests;  // against each more general rival that was fitted
    };
    std::vector<Row> rows;  // best (lowest AICc) first; failed fits last
    enum class Ranking { Insufficient, Unclear, Clear };
    Ranking ranking() const;
};
// The equations an equation is compared with, itself included (for
// example the four kinds of inhibition); just itself when there are none.
std::vector<ModelId> rival_equations(ModelId model);
// `request` with each rival in turn as its equation, with its default
// settings (the chosen one keeps the request's).
EquationComparison compare_equations(const AnalysisRequest& request);
// A simpler equation to compare in this direction, e.g. competitive
// inhibition as Kiu tends to infinity. A finite bound need not approximate it.
std::optional<ModelId> special_case_at_bound(ModelId model, int param, bool upper);

// Valid points sorted by x then y.
std::vector<Point> clean_data(const std::vector<Point>& data);

// Parameters not fixed; settings missing from `params` count as free.
int free_param_count(ModelId model, const std::vector<ParamSetting>& params);

// v3.51 warned when #points <= #free parameters + 1.
bool too_few_points(ModelId model, const std::vector<ParamSetting>& params, size_t points);

// The report's equation line in v3.51's wording: the equation's short name
// with its Vmax/vmin/v0 status, then the half-saturation constant, Ksi or h
// when fixed. Other version 4 constants are not listed.
std::string model_description(ModelId model, const std::vector<ParamSetting>& params);

// "%g"-style number formatting used throughout the reports.
std::string fmt_g(double v, int precision = 6);

}  // namespace kin
