#pragma once
// The example data in examples/: what each file holds, and how to open it.
// File > Open example lists them by group, --example opens one by name, and
// the tests fit every one and compare the result with the constants here.

#include <span>
#include <string_view>
#include <vector>

#include "core/analysis.hpp"

namespace kin {

enum class ExampleKind {
    Table,       // one run: two columns
    Runs,        // a run in each column
    RunsInRows,  // a run in each row
    Analysis,    // a saved analysis (.kinetics), with its own equation and settings
    Plate,       // an MPA plate file, for the classic interface
};

struct Example {
    std::string_view name;   // for --example
    std::string_view alias;  // a name it had before, or ""
    std::string_view group;  // the submenu; the examples of a group are together
    std::string_view title;  // the menu's text
    std::string_view about;  // what the data are, and where they are from
    std::string_view file;   // under examples/
    ExampleKind kind = ExampleKind::Table;
    ModelId model = ModelId::MichaelisMenten;  // the equation it opens with
    ModelId truth = ModelId::MichaelisMenten;  // the equation the data follow
    // The constants the data were simulated with, in the order of `truth`'s
    // parameters; empty for measured data, and where they are not on record.
    std::vector<double> constants = {};
    std::string_view xUnit = "", yUnit = "";
    double enzyme = 0.0;  // [E]t, 0 for none
    double assaySubstrate = 0.0, assayKm = 0.0;
    Weighting weighting = Weighting::None;
    std::string_view calculate = "";  // a Y typed in the Calculate box, to read X off the curve
    // For measured data, the publication they are from, ending in its link.
    std::string_view citation = "";
};

std::span<const Example> examples();

// The example of that name (or former name); null when there is none.
const Example* example_named(std::string_view name);

}  // namespace kin
