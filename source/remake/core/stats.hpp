#pragma once
// Statistics from STAT.CPP: Student t and F probabilities, linear regression
// (with a lack-of-fit split when X values are replicated), and the two
// non-parametric residual tests (runs test and sign test).

#include <span>
#include <string>
#include <vector>

#include "core/models.hpp"

namespace kin {

// Regularized incomplete beta function I_x(a, b).
double incomplete_beta(double a, double b, double x);

// Two-tailed probability of |T| >= t for Student's t with df degrees of freedom.
double t_two_tailed_p(double t, int df);

// Two-tailed critical value of Student's t: 12.71 for df 1 at 0.95; NaN for
// df <= 0.
double t_critical(double confidence, int df);

// Upper-tail probability of F >= f with (dfn, dfd) degrees of freedom.
double f_upper_p(double f, int dfn, int dfd);

// The original program reports significance in bins: P < 0.001, 0.005, 0.01,
// 0.025, 0.05, 0.1, otherwise "not significant". Returns the bin (or 1.0).
double p_bin(double p);

// n choose r (0 when r < 0 or r > n), in double: inf once it passes ~1.8e308
// (n above about 1030 with r near n/2).
double combinations(int n, int r);

// Y = intercept + slope X by least squares, unweighted, with v3.51's tests.
struct LinearRegression {
    bool ok = false;
    std::string error;
    bool interceptFixed = false;

    double intercept = 0.0, sdIntercept = 0.0;  // sdIntercept 0 when fixed
    double slope = 0.0, sdSlope = 0.0;
    // Work relative to a nearby point, keeping the small mean offsets
    // separate so residuals retain their precision even for large X or Y.
    Point origin, meanOffset;
    double residual(Point p) const {
        return ((p.y - origin.y) - meanOffset.y) - slope * ((p.x - origin.x) - meanOffset.x);
    }
    // Correlation coefficient (through a point: uncentred, of X with Y - intercept),
    // and v3.51's SD for it, sqrt((1 - r^2)/(n - 2)) in both cases.
    double r = 0.0, sdR = 0.0;
    double ssResidual = 0.0, msError = 0.0;  // residual sum and mean square
    int df = 0;                  // its degrees of freedom, n - 2 (n - 1 through a point)

    // t statistics (absolute values) and two-tailed probabilities.
    // A free coefficient with no positive standard error has NaN for both.
    double tSlopeVs0 = 0.0, pSlopeVs0 = 1.0;
    double tSlopeVs1 = 0.0, pSlopeVs1 = 1.0;
    double tIntercept = 0.0, pIntercept = 1.0;

    // Analysis of variance. Sums of squares are about the mean, or about the
    // fixed intercept (dfTotal n) through a point, which has no lack-of-fit split.
    int n = 0;
    int groups = 0;              // distinct X values
    bool replicates = false;     // some X values repeated (free intercept only)
    double ssTotal = 0.0, ssRegression = 0.0, ssDeviation = 0.0;
    double ssGroups = 0.0, ssPureError = 0.0;
    int dfTotal = 0, dfRegression = 1, dfDeviation = 0, dfGroups = 0, dfPureError = 0;
    double fRegression = 0.0, pRegression = 1.0;
    double fLackOfFit = 0.0, pLackOfFit = 1.0;  // only with replicates
};

// Needs 3 points at 2 or more X values; any order.
LinearRegression linear_regression(std::span<const Point> data);
// The slope alone, with the intercept held at `intercept`; needs 2 points, not all at X = 0.
LinearRegression regression_through_point(std::span<const Point> data, double intercept);

struct ResidualTests {
    std::string sequence;    // '+', '-' or '0' per distinct X (and level), replicates averaged
    int positives = 0;
    int negatives = 0;
    int runs = 0;
    bool runsTestable = false;  // needs both signs and at least 8 non-zero residuals
    double runsP = 1.0;         // P(R <= observed runs)
    bool runsRandom = true;     // runsP > 0.05
    double signP = 1.0;         // two-tailed sign (binomial) test
    bool signsRandom = true;    // signP >= 0.05
};

// data must be sorted by x: one residual per distinct x, its mean y less the curve.
ResidualTests residual_tests(ModelId model, std::span<const Point> data, std::span<const double> p);
// The tests on a sequence of residuals, one per group of replicates, in order.
ResidualTests residual_tests(std::span<const double> residuals);

}  // namespace kin
