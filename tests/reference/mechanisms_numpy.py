"""Independent reference fits for tests/test_mechanisms.cpp.

Simulates a noisy experiment for each mechanism (fixed random seed, values
rounded to six digits), fits it with numpy, and writes the data with the
parameters, standard errors and weighted sums of squares to
tests/mechanism_reference.hpp.

It shares nothing with the C++ code: the equations are typed again from the
textbook forms, the derivatives come from complex steps, the progress curve
is solved from the implicit integrated equation (no Lambert W), and the
fitter is a plain damped Gauss-Newton in log parameters.

    python tests/reference/mechanisms_numpy.py
"""
import pathlib
import numpy as np

rng = np.random.default_rng(20261202)


def progress(x, z, p):
    km, v = p
    q = np.log(z) + 0j                              # q = ln S, solving
    for _ in range(200):                            # S - S0 + Km ln(S/S0) + V t = 0
        q = q - (np.exp(q) - z + km * (q - np.log(z)) + v * x) / (np.exp(q) + km)
    return z - np.exp(q)


MODELS = {
    "MichaelisMenten": lambda x, z, c, p: p[1] * x / (p[0] + x),
    "SubstrateInhibition": lambda x, z, c, p: p[2] * x / (p[0] + x + x * x / p[1]),
    "Hill": lambda x, z, c, p: p[2] * x ** p[1] / (p[0] ** p[1] + x ** p[1]),
    "Competitive": lambda x, z, c, p: p[2] * x / (p[0] + p[0] * z / p[1] + x),
    "Uncompetitive": lambda x, z, c, p: p[2] * x / (p[0] + x + x * z / p[1]),
    "Noncompetitive": lambda x, z, c, p: p[2] * x / (p[0] + x) / (1 + z / p[1]),
    "Mixed": lambda x, z, c, p: p[3] * x / (p[0] + p[0] * z / p[1] + x + x * z / p[2]),
    "PingPong": lambda x, z, c, p: p[2] / (1 + p[0] / x + p[1] / z),
    "Sequential": lambda x, z, c, p: p[3] / (1 + p[1] / x + p[2] / z + p[0] * p[2] / (x * z)),
    "SimpleBinding": lambda x, z, c, p: p[1] * p[0] / (p[0] + x),
    "Morrison": lambda x, z, c, p: p[1] / (2 * c) * (c - x - p[0] + np.sqrt((c - x - p[0]) ** 2 + 4 * c * p[0])),
    "PhAcidLimb": lambda x, z, c, p: p[1] / (1 + 10 ** -x / 10 ** -p[0]),
    "PhAlkalineLimb": lambda x, z, c, p: p[1] / (1 + 10 ** -p[0] / 10 ** -x),
    "PhBell": lambda x, z, c, p: p[2] / (1 + 10 ** -x / 10 ** -p[0] + 10 ** -p[1] / 10 ** -x),
    "Inactivation": lambda x, z, c, p: p[2] * np.exp(-p[0] * x * z / (p[1] + z)),
    "Progress": lambda x, z, c, p: progress(x, z, p),
}


def fit(name, x, z, y, c, start, w):
    f = MODELS[name]
    p = np.array(start, float)

    def jac(p):
        J = np.empty((len(x), len(p)))
        for j in range(len(p)):
            q = p.astype(complex)
            q[j] += 1e-30j * abs(p[j])
            J[:, j] = np.imag(f(x, z, c, q)) / (1e-30 * abs(p[j]))
        return J

    def sse(p):
        r = y - np.real(f(x, z, c, p.astype(complex)))
        return float(np.sum(w * r * r))

    lam, s = 1e-3, sse(p)
    for _ in range(2000):
        J = jac(p) * p                              # by log parameters
        r = y - np.real(f(x, z, c, p.astype(complex)))
        A = (J.T * w) @ J
        g = (J.T * w) @ r
        if not np.all((p > 1e-6) & (p < 1e6)):
            return None                             # a parameter runs away: the data do not limit it
        step = np.linalg.solve(A + lam * np.diag(np.diag(A)), g)
        q = p * np.exp(np.clip(step, -1, 1))
        t = sse(q)
        if t <= s:
            done = np.max(np.abs(step)) < 1e-13
            p, s, lam = q, t, lam * 0.2
            if done:
                break
        else:
            lam *= 5
            if lam > 1e14:
                break
    J = jac(p)
    slope = (J.T * w) @ (y - np.real(f(x, z, c, p.astype(complex))))
    scale = np.sqrt(np.diag((J.T * w) @ J) * s)
    assert np.all(np.abs(slope) < 1e-7 * scale), (name, slope / scale)  # it is at a minimum
    cov = np.linalg.inv((J.T * w) @ J) * s / (len(x) - len(p))
    return p, np.sqrt(np.diag(cov)), s, cov


def grid(xs, zs):
    x, z = np.meshgrid(xs, zs)
    return x.ravel().astype(float), z.ravel().astype(float)


def simulate(name, x, z, c, p, noise, relative=False):
    y = np.real(MODELS[name](x, z, c, np.array(p, complex)))
    sd = noise * y if relative else noise * np.max(y)
    y = y + sd * rng.standard_normal(len(y))
    return np.array([float(f"{v:.6g}") for v in y])


S = [0.5, 1, 2, 4, 8, 16]
T = [0, 1, 2, 4, 7, 10, 15, 20]
cases = []


def case(name, x, z, c, true, noise, weight="None", relative=False, fits=None):
    y = simulate(name, x, z, c, true, noise, relative)
    w = {"None": np.ones(len(y)), "InverseY": 1 / y, "InverseY2": 1 / y ** 2}[weight]
    w = w * len(w) / w.sum()
    rows = []
    for other, start in (fits or {name: true}).items():
        result = fit(other, x, z, y, c, start, w)
        if result is None:
            print(f"{name:20s} fitted by {other:20s} has no finite solution: left out")
            continue
        p, sd, s, cov = result
        rows.append((other, p, sd, s))
        print(f"{name:20s} fitted by {other:20s}", np.array2string(p, precision=5), f"wsse {s:.6g}")
    cases.append((name, x, z, y, c, weight, rows))


x, z = grid([0.2, 0.5, 1, 2, 4, 8, 15, 30], [0])
case("MichaelisMenten", x, z, 0, [2.5, 10], 0.05, weight="InverseY2", relative=True)
case("MichaelisMenten", x, z, 0, [2.5, 10], 0.04, weight="InverseY")
case("SubstrateInhibition", x, z, 0, [2, 12, 10], 0.015,
     fits={"MichaelisMenten": [2, 8], "SubstrateInhibition": [2, 12, 10], "Hill": [1, 1.2, 6]})
case("Hill", x, z, 0, [3, 1.8, 10], 0.02, fits={"MichaelisMenten": [3, 10], "Hill": [3, 1.8, 10]})

x, z = grid(S, [0, 2, 5, 10])
four = {"Competitive": [2, 3, 10], "Uncompetitive": [2, 8, 10], "Noncompetitive": [2, 5, 10], "Mixed": [2, 3, 30, 10]}
case("Competitive", x, z, 0, [2, 3, 10], 0.015, fits=four)
case("Uncompetitive", x, z, 0, [2, 4, 10], 0.015, fits=four)
case("Noncompetitive", x, z, 0, [2, 5, 10], 0.015, fits=four)
case("Mixed", x, z, 0, [2, 3, 9, 10], 0.015, fits=four)

x, z = grid([0.5, 1, 2, 4, 8], [1, 2, 5, 10])
two = {"PingPong": [1.5, 3, 10], "Sequential": [1, 1.5, 3, 10]}
case("PingPong", x, z, 0, [1.5, 3, 10], 0.015, fits=two)
case("Sequential", x, z, 0, [2.5, 1.5, 3, 10], 0.015, fits=two)

x, z = grid([0, 5, 10, 20, 30, 40, 50, 60, 80, 100, 150], [0])
case("Morrison", x, z, 40.0, [3, 10], 0.01, fits={"SimpleBinding": [20, 10], "Morrison": [3, 10]})

x, z = grid(np.arange(4.0, 10.6, 0.5), [0])
case("PhBell", x, z, 0, [5.8, 8.6, 10], 0.015, fits={"PhBell": [5.8, 8.6, 10]})
x, z = grid(np.arange(4.0, 8.1, 0.5), [0])
case("PhAcidLimb", x, z, 0, [6.1, 10], 0.015)
x, z = grid(np.arange(6.0, 10.6, 0.5), [0])
case("PhAlkalineLimb", x, z, 0, [8.3, 10], 0.015)

x, z = grid(T, [0, 1, 3, 10, 30])
case("Inactivation", x, z, 0, [0.25, 6, 100], 0.015)

x, z = grid([0.5, 1, 2, 3, 4, 6, 8, 10, 13, 16, 20], [2, 5, 20])
case("Progress", x, z, 0, [4, 1.5], 0.004)


def cpp(v):
    return "{" + ", ".join(repr(float(u)) for u in v) + "}"


out = ["// Written by tests/reference/mechanisms_numpy.py: simulated data, and the fits",
       "// numpy makes of them. Do not edit.", "#pragma once", "", "#include <vector>", "",
       '#include "core/mechanisms.hpp"', "", "namespace reference {", "",
       "struct Fit {", "    kin::MechId id;", "    std::vector<double> p, sd;", "    double wsse;", "};",
       "struct Case {", "    kin::MechId truth;", "    kin::Weighting weighting;", "    double constant;",
       "    std::vector<double> x, z, y;", "    std::vector<Fit> fits;", "};", "",
       "inline const std::vector<Case>& cases() {", "    static const std::vector<Case> all = {"]
for name, x, z, y, c, weight, rows in cases:
    out.append(f"        {{kin::MechId::{name}, kin::Weighting::{weight}, {float(c)!r},")
    for v in (x, z, y):
        out.append("         " + cpp(v) + ",")
    out.append("         {")
    for other, p, sd, s in rows:
        out.append(f"             {{kin::MechId::{other}, {cpp(p)}, {cpp(sd)}, {float(s)!r}}},")
    out.append("         }},")
out += ["    };", "    return all;", "}", "", "}  // namespace reference", ""]
path = pathlib.Path(__file__).resolve().parents[1] / "mechanism_reference.hpp"
path.write_text("\n".join(out), encoding="utf-8", newline="\n")
print("wrote", path.name)
