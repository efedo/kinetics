#pragma once
// A saved analysis: the runs' data, the equation, the fitting options and
// the units, in a small text file that a person can read. The results are
// not stored; they are fitted again when the file is opened, from the same
// data and settings.
//
//   Kinetics analysis
//   format = 1
//   equation = a
//   method = 1
//   estimates = 1
//   iteration limit = 0
//   x unit = uM
//   y unit =
//   parameter = Km; fixed = 0; value = 0; min = 9.9999999999999995e-07; max = 1000000
//   parameter = Vmax; fixed = 0; value = 0; min = 9.9999999999999995e-07; max = 1000000
//
// Version 4 adds, when they are set:
//
//   weights = 1/Y^2
//   enzyme = 0.02
//   rate time = minute
//   assay substrate = 10
//   assay km = 2
//   level name = [I]
//
// Each run may also include the second concentration it was measured at.
//
//   run = WT
//   level = 5
//   source number = 42
//   citation = Bell RAV, Smith JC, Storey KB (2014) ... https://doi.org/...
//   fit error = Too few observations
//
//   run = WT
//   fitted = 1
//   0.5, 0.474
//   1, 1.464
//   ...
//
// Fixed v0 and A0 parameters record "mean at zero = 0" (entered value)
// or "mean at zero = 1" (use zero measurements when available). Without
// the field, older v0 files use the mean and A0 keeps the entered value.
//
// The equation is v3.51's menu letter; method and estimates use the
// numbers of kinetics.ini. Numbers are written with 17 significant digits,
// so that they read back exactly. A point's empty cell is left empty.
//
// A file is format 2 with an equation added in version 4 (letters l to x)
// or with weights. Older
// versions refuse format 2 rather than ignore what they don't know. With
// v3.51's equations the enzyme's concentration and the assay's only add
// derived quantities, and the runs' second concentrations are not used, so
// they leave a file at format 1.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/analysis.hpp"

namespace kin {

struct ProjectRun {
    std::string name;
    std::vector<Point> points;  // as entered; NaN for an empty cell
    bool fitted = false;        // had results when saved: fit again on opening
    std::optional<double> level;  // the second concentration it was measured at
    std::optional<int> sourceNumber{};
    std::string fitError{};  // preserve a failed automatic refit across a save
    std::string citation{};  // the publication its data are from
};

struct Project {
    ModelId model = ModelId::MichaelisMenten;
    std::vector<ParamSetting> params;  // one per parameter of the equation
    Method method = Method::Marquardt;
    GuessMode guess = GuessMode::Automatic;
    int maxIterations = 0;
    Weighting weighting = Weighting::None;
    double enzyme = 0.0;
    TimeUnit rateTime = TimeUnit::Minute;
    double assaySubstrate = 0.0, assayKm = 0.0;  // for Ki from an I50
    std::string levelName;  // what the runs differ in, such as "[I]"
    std::string xUnit, yUnit;
    std::vector<ProjectRun> runs;
};

std::string format_project(const Project& project);
// Recognise the title before parsing, even if a newer version wrote the file.
bool has_project_signature(std::string_view text);

struct ProjectParse {
    std::optional<Project> project;
    std::string error;
};
// Missing settings keep their defaults. Invalid settings and parameter
// lists that do not match the equation give a line number and stop loading.
// A file without runs gets one empty run.
ProjectParse parse_project(std::string_view text);

// The web link a citation ends in: "https://", a host's name, and a path of
// printable ASCII. Empty when there is none. (A file may come from anyone.)
std::string_view citation_link(std::string_view citation);

}  // namespace kin
