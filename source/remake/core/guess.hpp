#pragma once
// Automatic initial estimates (KIN_CD.CPP automatic_guess).

#include <span>
#include <vector>

#include "core/fit.hpp"
#include "core/models.hpp"

namespace kin {

// `data` must be sorted by x. Fixed parameters take their setting's value and
// are used when estimating the others (for version 4's equations, only a
// fixed [E]t is). Free ones are clamped to the bounds; one that could not be
// estimated becomes 1 first.
std::vector<double> automatic_guess(ModelId model, std::span<const Point> data,
                                    const std::vector<ParamSetting>& settings);
// For the equations with a second variable: z holds each point's.
std::vector<double> automatic_guess(ModelId model, std::span<const Point> data, std::span<const double> z,
                                    const std::vector<ParamSetting>& settings);

}  // namespace kin
