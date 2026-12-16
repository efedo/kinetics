"""Writes the example files in examples/ that are simulated, or copied from
published tables, so that where each number comes from is on record.

    python tools/make_examples.py

The random seed is fixed, so running it again writes the same files. The
constants behind each simulated file are in source/remake/core/examples.cpp,
whose tests check that fitting the file gives them back. Files this script
does not write (listed in KEPT) were made before it.
"""
import pathlib

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[1] / "examples"
# Checked at the end: they must still be there, since nothing here remakes them.
KEPT = """
    substrate/michaelis_menten.csv substrate/substrate_inhibition.csv substrate/hill_runs.csv
    inhibitors/tight_binding.csv inhibition_kinds/mixed.csv two_substrates/ping_pong.csv
    ph_temperature/ph_bell.csv ph_temperature/arrhenius.csv
    time_courses/inactivation.csv time_courses/progress_curves.csv
    file_formats/spreadsheet_runs.txt file_formats/mpa_plate.txt
""".split()

# One generator for every file, so the order of the calls below matters: a new
# file belongs at the end, or the files after it change.
rng = np.random.default_rng(20261213)


def number(v, digits=4):
    """Four decimals at most, without trailing zeros; '' for a missing value."""
    if v is None or np.isnan(v):
        return ""
    text = f"{v:.{digits}f}".rstrip("0").rstrip(".")
    return "0" if text in ("", "-0") else text


# Rows of cells, joined with commas, with LF line ends on every system.
def write(name, rows):
    path = ROOT / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("".join(",".join(r) + "\n" for r in rows), encoding="utf-8", newline="\n")
    print("wrote", name)


# One run: two quoted headings, then x and y.
def table(name, xname, yname, x, y, digits=4):
    write(name, [[f'"{xname}"', f'"{yname}"']] + [[number(a), number(b, digits)] for a, b in zip(x, y)])


def runs(name, xname, names, x, ys, digits=4):
    """A run in each column."""
    write(name, [[xname, *names]] + [[number(a)] + [number(y[i], digits) for y in ys] for i, a in enumerate(x)])


# Negative results are cut to 0.
def noisy(y, fraction):
    """Errors of the same size everywhere: a fraction of the highest value."""
    y = np.asarray(y, float)
    return np.maximum(y + fraction * y.max() * rng.standard_normal(y.shape), 0.0)


def mm(s, km, vmax):
    return vmax * s / (km + s)


# ---- substrate saturation -------------------------------------------------------

# Quadruplicates whose errors grow with v (8% of it), as many assays' do.
s = np.repeat([1.0, 2, 5, 10, 20, 50, 100], 4)
v = mm(s, 8, 50)
table("substrate/replicates.csv", "[S]", "v", s, v * (1 + 0.08 * rng.standard_normal(len(v))), 3)

# Puromycin: velocities of an enzyme in cells treated with puromycin, or not
# (Treloar 1974; Bates & Watts 1988, appendix A1.3).
write("substrate/puromycin.csv", [["[S]", "Treated", "Untreated"]] + [
    [x, t, u] for x, t, u in zip(
        "0.02 0.02 0.06 0.06 0.11 0.11 0.22 0.22 0.56 0.56 1.10 1.10".split(),
        "76 47 97 107 123 139 159 152 191 201 207 200".split(),
        "67 51 84 86 98 115 131 124 144 158 160".split() + [""])])

# Three enzymes assayed at [E]t 0.01: a wild type, a mutant that binds its
# substrate weakly, and one that turns it over slowly. A saved analysis.
s = np.array([2.5, 5, 10, 20, 40, 80, 160, 320])
text = """Kinetics analysis
format = 1
equation = a
method = 1
estimates = 1
iteration limit = 0
enzyme = 0.01
rate time = minute
x unit = µM
y unit = µM/min
parameter = Km; fixed = 0; value = 0; min = 1e-06; max = 1e+06
parameter = Vmax; fixed = 0; value = 0; min = 1e-06; max = 1e+06
"""
for name, km, kcat in (("Wild type", 20, 50), ("Mutant A", 160, 45), ("Mutant B", 22, 2.5)):
    # Vmax per minute: kcat per second times 60 s times [E]t.
    y = noisy(mm(s, km, kcat * 60 * 0.01), 0.012)
    text += f"\nrun = {name}\nfitted = 1\n" + "".join(f"{number(a)}, {number(b)}\n" for a, b in zip(s, y))
(ROOT / "substrate/mutants.kinetics").write_text(text, encoding="utf-8", newline="\n")
print("wrote substrate/mutants.kinetics")

# ---- activators and inhibitors --------------------------------------------------

conc = np.array([0, 0.5, 1, 2, 3, 4, 6, 8, 12, 16, 24, 40.0])


def hill(x, k, h):
    return x ** h / (k ** h + x ** h)


table("activators/activator.csv", "[A]", "v", conc, noisy(2 + 10 * hill(conc, 4, 2), 0.012))
table("activators/activator_h1.csv", "[A]", "v", conc, noisy(2 + 10 * hill(conc, 4, 1), 0.012))
table("inhibitors/linear.csv", "[I]", "v", conc, noisy(10 * 6 / (6 + conc), 0.012))
h, i50, vmin, v0 = 1.8, 4, 1.5, 20
table("inhibitors/nonlinear_i50.csv", "[I]", "v", conc,
      noisy(v0 - (v0 - vmin) * conc ** h / (conc ** h + i50 ** h * (1 - 2 * vmin / v0)), 0.01))
table("inhibitors/partial.csv", "[I]", "v", conc, noisy(20 - 12 * hill(conc, 4, 1.5), 0.01))

# ---- runs at several levels ------------------------------------------------------

s = np.array([0.5, 1, 2, 4, 8, 16])
levels = [0, 2, 5, 10]
heads = [f"[I] = {i}" for i in levels]
km, vmax = 2.0, 10.0
grid = [(s, i) for i in levels]
# Each heading "[I] = n" gives its run's level (core level_from_heading).
for name, f in (("competitive", lambda x, i: vmax * x / (km * (1 + i / 3) + x)),
                ("uncompetitive", lambda x, i: vmax * x / (km + x * (1 + i / 4))),
                ("noncompetitive", lambda x, i: vmax * x / ((km + x) * (1 + i / 5)))):
    y = noisy([f(x, i) for x, i in grid], 0.012)
    runs(f"inhibition_kinds/{name}.csv", "[S]", heads, s, y)

a = np.array([0.5, 1, 2, 4, 8])
levels = [1, 2, 5, 10]
kia, kma, kmb, vmax = 3, 1.5, 3, 10
y = noisy([vmax * a * b / (kia * kmb + kmb * a + kma * b + a * b) for b in levels], 0.012)
runs("two_substrates/sequential.csv", "[A]", [f"[B] = {b}" for b in levels], a, y)

# ---- pH and temperature -----------------------------------------------------------

ph = np.arange(5, 10.01, 0.5)
table("ph_temperature/ph_acid_limb.csv", "pH", "v", ph, noisy(10 / (1 + 10 ** (6.9 - ph)), 0.012))
ph = np.arange(6, 11.01, 0.5)
table("ph_temperature/ph_alkaline_limb.csv", "pH", "v", ph, noisy(10 / (1 + 10 ** (ph - 8.8)), 0.012))

# GAPDH from the muscle of ground squirrels in long torpor, five preparations,
# U/mg at 5 to 35 C (Bell, Smith & Storey 2014, PeerJ 2:e634, Data S1;
# CC BY), as log10(v).
gapdh = [
    [11.84061697, 18.91002571, 10.94858612, 19.40874036, 98.99742931, 70.25706941, 166.2724936],
    [12.13367609, 19.7840617, 24.07712082, 35.03856041, 86.73521851, 131.1053985, 160.2827763],
    [19.63239075, 20.2159383, 22.84832905, 29.04884319, 96.19537275, 100.848329, 91.31105398],
    [17.07712082, 16.70951157, 23.97172237, 28.07197943, 104.5758355, 121.1053985, 61.1311054],
    [19.66323907, 19.6940874, 23.89460154, 39.40874036, 110.3856041, 68.27763496, 105.2699229],
]
runs("ph_temperature/gapdh_arrhenius.csv", "T (C)", [f"Preparation {k + 1}" for k in range(5)],
     [5, 10, 15, 20, 25, 30, 35], np.log10(gapdh), 6)

# ---- straight lines ----------------------------------------------------------------

# A protein assay's standards in duplicate: absorbance against micrograms.
x = np.repeat([0.0, 2, 5, 10, 15, 20], 2)
table("straight_lines/standard_curve.csv", "X", "Y", x, 0.05 + 0.032 * x + 0.006 * rng.standard_normal(len(x)), 3)

# NIST Statistical Reference Datasets, "Norris": calibration of ozone
# monitors, a customer's readings against NIST's (public domain).
x = """0.2 337.4 118.2 884.6 10.1 226.5 666.3 996.3 448.6 777.0 558.2 0.4 0.6 775.5 666.9 338.0 447.5 11.6
       556.0 228.1 995.8 887.6 120.2 0.3 0.3 556.8 339.1 887.2 999.0 779.0 11.1 118.3 229.2 669.1 448.9 0.5""".split()
y = """0.1 338.8 118.1 888.0 9.2 228.1 668.5 998.5 449.1 778.9 559.2 0.3 0.1 778.1 668.8 339.3 448.9 10.8
       557.7 228.3 998.0 888.8 119.6 0.3 0.6 557.6 339.3 888.0 998.5 778.9 10.2 117.6 228.9 668.4 449.2 0.2""".split()
write("straight_lines/norris.csv", [['"X"', '"Y"']] + [[p, q] for p, q in zip(x, y)])

# ---- fits that need a second look ----------------------------------------------------

# Every [S] well below Km 15.
s = np.array([0.5, 1, 1.5, 2, 3, 4, 5, 6])
table("second_look/low_substrate.csv", "[S]", "v", s, noisy(mm(s, 15, 30), 0.02))
# One velocity with its digits swapped (7.29 for 9.27 or so): point 8.
s = np.array([0.5, 1, 1.5, 2, 3, 4, 6, 8, 12, 16, 24])
v = noisy(mm(s, 2.5, 12), 0.008)
v[7] -= 1.98
table("second_look/outlier.csv", "[S]", "v", s, v, 2)
# An S-shaped curve (Km 4, h 2.5, Vmax 12), opened with Michaelis-Menten.
s = np.array([0.5, 1, 1.5, 2, 2.5, 3, 4, 5, 6, 8, 12, 16, 24])
table("second_look/wrong_equation.csv", "[S]", "v", s, noisy(12 * hill(s, 4, 2.5), 0.008))

# ---- file formats ----------------------------------------------------------------------

# substrate/hill_runs.csv on its side: a run in each row. zip() stops at the
# shortest row, but every row has all its commas (an empty cell included).
rows = [line.split(",") for line in (ROOT / "substrate/hill_runs.csv").read_text(encoding="utf-8").split("\n") if line]
write("file_formats/runs_in_rows.csv", [list(r) for r in zip(*rows)])

here = {p.relative_to(ROOT).as_posix() for p in ROOT.rglob("*") if p.is_file()} - {"README.md"}
missing = set(KEPT) - here
if missing:
    raise SystemExit(f"missing: {sorted(missing)}")
