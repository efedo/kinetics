# <img src="web/icon.svg" width="40" align="top" alt=""> Kinetics

[![CI](https://img.shields.io/github/actions/workflow/status/efedo/kinetics/ci.yml?branch=main&label=CI&logo=github)](https://github.com/efedo/kinetics/actions/workflows/ci.yml)
[![Web build](https://img.shields.io/github/actions/workflow/status/efedo/kinetics/pages.yml?branch=main&label=web%20build&logo=webassembly&logoColor=white)](https://github.com/efedo/kinetics/actions/workflows/pages.yml)
[![Try it in your browser](https://img.shields.io/badge/try%20it-in%20your%20browser-brightgreen)](https://efedo.github.io/kinetics/)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white)](#building)
[![Platforms: Windows, Linux, macOS, web](https://img.shields.io/badge/platforms-Windows%20%7C%20Linux%20%7C%20macOS%20%7C%20web-blue)](#building)
[![License: MIT](https://img.shields.io/badge/license-MIT-yellow)](LICENSE)

A modern re-implementation and extension of **Steve Brooks's kinetics program** for **non-linear curve fitting of enzyme kinetics data**. The original MS-DOS program is described in:

> Brooks, S. P. (1992). A simple computer program with statistical tests for the analysis of enzyme kinetics. *BioTechniques* 13(6), 906–911. [Europe PMC](https://europepmc.org/article/med/1476744)

**Try it in your browser: <https://efedo.github.io/kinetics/>**. Nothing to install, and your data stays on your computer. The same C++20 code builds as a desktop program for Windows, Linux and macOS.

![The Kinetics window after a Michaelis-Menten fit: the data table, and the verdict, the parameters with their standard deviations, the Calculate box, and the graph with a cross for the calculated value](docs/screenshot.png)

## What it does

- **Fits 24 equations** by non-linear least squares (Marquardt–Levenberg or Gauss–Newton), 11 of them from the original:
  - Michaelis–Menten, substrate inhibition, Hill, and three activator equations
  - inhibition: linear, non-linear (I50 or K50) and tight-binding (Morrison)
  - fitted to several runs at once: competitive, uncompetitive, noncompetitive and mixed inhibition (runs at several [I]); ping-pong and sequential mechanisms (several [B]); time-dependent inactivation; progress curves (the integrated Michaelis–Menten equation)
  - pH profiles (a bell or either limb), Arrhenius, and linear regression
- **Gives each constant with its SD and 95% confidence interval**, tests the residuals (runs and sign tests, points beyond 2 SD), and reports R² and AICc. A coloured verdict says whether the constants are well determined, and what would help if not.
- **Compares rival equations** fitted to the same data by AICc, Akaike weights and extra-sum-of-squares F tests.
- **Weights the points** by 1/Y, 1/Y² or the replicates' 1/SD².
- **Derives** kcat and kcat/Km, Ki from an I50 (Cheng–Prusoff), a tight-binding inhibitor's IC50, the pH optimum, kinact/KI, progress curves' initial rates, and activation parameters (ΔH‡, ΔS‡, ΔG‡, Q10) from an Arrhenius fit, each with its SD.
- **Plots** the data and curve ten ways, including Lineweaver–Burk, Hanes–Woolf, Eadie–Hofstee and Hill plots, with the residuals.
- **Reads values off the fitted curve**, as a standard curve.
- **Fits many runs** from a spreadsheet saved as CSV, one at a time or together.
- **Writes reports** as text or CSV, and saves analyses to reopen.

## Modern interface

1. **Enter your data** in the table at the top left: type it, paste two columns from a spreadsheet, or use File > Import data. To try the program first, choose File > Open example.
2. **Choose an equation.** The list is grouped by the kind of experiment and says when to use each one.
3. **Press Fit (F5).** The Results tab shows the verdict, the constants and the graph.
4. **Keep the results** with Copy results (for a spreadsheet), Write report (Alt+P), or File > Save analysis (Ctrl+S).

An analysis can hold several runs: add them with the + beside the Run list, or import a table with a run in each column. For the equations fitted to runs at several [I], [B] or [S]0, give each run its value; Fit then fits them all at once. The Help menu explains each step.

<p>
  <img src="docs/screenshot-double-reciprocal.png" width="49%" alt="The Kinetics window in the dark theme: the same Michaelis-Menten fit and calculated point on a double-reciprocal plot">
  <img src="docs/screenshot-file-runs.png" width="49%" alt="Four runs from a table with a run in each column, fitted with the Hill equation, on the Runs tab">
</p>

*Left: a double-reciprocal plot, in the dark theme. Right: four runs imported from one table and fitted with the Hill equation.*

| Key | Action | Key | Action |
|---|---|---|---|
| F5 | Fit | Alt+A | Fit all runs |
| Ctrl+N / O / S | New, open, save analysis | Alt+P | Write report |
| Alt+D / Alt+T | Data table / equation list | Alt+L / Alt+G | Results / graph |
| Alt+X / Alt+Y | Read X or Y off the curve | F1 | Help |

**In the browser**, files open through the browser's file picker and saved files are downloaded; only your preferences are kept once the tab is closed. Paste asks for clipboard access. URL parameters work like the command line, for example `?example=michaelis-menten&fit&plot=2`.

## Classic interface

![Two Kinetics windows in the classic interface: v3.51's fit results, and its plot](docs/screenshot-classic.png)

View > Classic interface (Ctrl+F12) shows the original v3.51 program as it was: its text-mode screens, menus, keys and VGA plots, on the desktop and in the browser. Both interfaces share the same data, settings and results, and use the same corrected calculations, so their numbers agree. The classic interface has v3.51's 11 equations only.

- **Differences:** the data grid holds 500 pairs instead of 50, printer output goes to `PRINTOUT.PRN` (or a download), and behaviour that crashed or lost data is fixed. Harmless oddities are kept.
- **How it works:** `source/remake/classic` emulates the PC that v3.51 ran on (80×25 text video, Borland's console functions and BGI graphics) and runs the original program, ported file by file, on it. C++20 coroutines stand in for its blocking keyboard reads. The screens were compared with the original running in DOSBox; the plots match it pixel for pixel.
- **Fonts:** VileR's [Ultimate Oldschool PC Font Pack](https://int10h.org/oldschool-pc-fonts/), under CC BY-SA 4.0 ([notice](source/remake/classic/fonts/LICENSE.md)); plot text uses the glyphs of Borland's `CGA.BGI` driver.

## Examples

File > Open example has 33 examples in ten groups, covering every equation and feature, each opening with the equation and settings to try. [`examples/`](examples/) lists the files and where they come from.

| Group | Examples |
|---|---|
| Substrate saturation | Michaelis–Menten; kcat of a wild type and two mutants; the Puromycin data of Bates & Watts; replicates with weights; four Hill runs; substrate inhibition |
| Activators | Cooperative, and not |
| Inhibitors | I50 with Ki from it; a steep curve; partial inhibition; a tight-binding inhibitor |
| Kinds of inhibition | Competitive, uncompetitive, noncompetitive and mixed, each with runs at four [I] |
| Two substrates | Sequential and ping-pong, with runs at four [B] |
| pH and temperature | A pH bell and either limb; Arrhenius; ground squirrel GAPDH (measured) |
| Time courses | Inactivation at five [I]; progress curves from three [S] |
| Straight lines | A standard curve with an unknown to read off; NIST's Norris data |
| Fits that need a second look | Every [S] below Km; one wrong point; the wrong equation |
| File formats | Runs in rows; v3.51's spreadsheet print file; an MPA plate file |

## Files and command line

- **Data:** CSV or text, separated by commas, tabs or semicolons (a semicolon file may use decimal commas). Two columns go into the run shown; a table with a run in each column (or row) gives several runs, named by its heading row. v3.51's spreadsheet print files are read too, and MPA plate-reader files by the classic interface.
- **Analyses** (`.kinetics`) are text files holding the runs, equation, options and units.
- **Reports** are text files, appended run after run; SHORT and MEDIUM reports can be CSV.
- **Preferences** are kept in `kinetics.ini` in the user's application data folder (`%APPDATA%\Kinetics` on Windows).

On the desktop, every option is optional; the web page takes the same options as URL parameters.

```bash
Kinetics --model b --import examples/substrate/hill_runs.csv --analyse-all --report results.txt
```

- `--open <file>`: read a data file as File > Import data does, or open a saved analysis
- `--import <file>`, `--import-mpa <file>`: read a file of runs, or an MPA file for the classic interface
- `--example <name>`: open an example by its name in [`examples/`](examples/), such as `kcat`
- `--model <a-x>`: choose the equation by its letter (a to k are v3.51's)
- `--weights none|1/y|1/y2|sd`; `--enzyme <c>[,second|minute|hour]`: weights; [E]t and the rates' time unit, for kcat
- `--fit`, `--analyse-all`, `--report <file>`: fit the run shown (or all runs together, where the equation needs them), fit every run, append the report to a file
- `--tab start|runs|results|graph|residuals|standard|report`, `--plot <1-10>`, `--predict-x <y>`, `--predict-y <x>`: what to show
- `--theme system|dark|light`, `--style default|soft|slate|paper|flat`, `--text-size <80-150>`, `--size <W>x<H>`: the look
- `--classic`, `--classic-keys "alt+g,n"`, `--screenshot <file.bmp>`: start in the classic interface, type keys into it, save a screenshot and exit

## Validation against published analyses

`tests/test_validation.cpp` refits published datasets and compares the results with the published values, to the precision printed.

| Dataset | Equation | Result |
|---|---|---|
| Puromycin, treated and untreated (Treloar 1974; Bates & Watts 1988) | Michaelis–Menten | Vmax, Km, their standard errors and the residual SD match every printed digit, with both fitting methods. |
| NIST StRD "Misra1d" (data reaching only 23% of Km) | Michaelis–Menten | Every certified value matches to 11 digits with Marquardt–Levenberg, from NIST's starting points and from the program's own; to about 9 with Gauss–Newton. |
| NIST StRD "NoInt1" and "NoInt2" | Linear regression through the origin | Slope, its SD and the residual SD match to 12 digits. |
| NIST StRD "Norris" | Linear regression | Intercept, slope, their SDs, the residual SD, R² and the ANOVA match to 9 digits or better. |
| Bell, Smith & Storey 2014, *PeerJ* 2:e634: GAPDH from hibernating ground squirrels | Arrhenius | Fitting each long-torpor preparation in the supplementary data gives a mean Ea of 53.99 kJ/mol; the paper reports 54 ± 2. |

The paper's Ea for the euthermic controls (28 ± 2 kJ/mol) can't be reproduced from its own supplementary rates, which give about 33.6. Of the roughly 220 papers citing Brooks (1992), Bell et al. is the only one found whose raw data are published.

## Testing

`kinetics_tests` has 267 test cases (about 37,800 checks). They cover every equation's values, derivatives and inverses, both fitting methods with bounds and fixed parameters, the statistics against exact values, the plot transforms, the file formats and the reports, with a regression test for every defect fixed. They reach 100% of the core library's lines and 92% of its branches. [CI](.github/workflows/ci.yml) builds and tests every push on Linux (GCC), Windows (MSVC) and macOS (Apple Clang), and the core library under AddressSanitizer and UndefinedBehaviorSanitizer; the web build's tests run under Node.js before each deployment. The desktop program's windows have been checked by hand on Windows only, and the web page in Chromium-based browsers only.

## Building

You need CMake 3.24 or later and a C++20 compiler. The first configure downloads SDL 3.4.18, Dear ImGui 1.92.8 and ImPlot 1.0 (pinned by SHA-256).

```bash
cmake --preset x64-release
cmake --build --preset x64-release
ctest --preset x64-release
```

On Windows, run these from a *Developer PowerShell for VS*, or open the folder in Visual Studio. The result is a single executable, `out/build/x64-release/Kinetics.exe`, with the `examples/` folder beside it. The `core-only` preset builds and tests the fitting library alone, without SDL or ImGui.

**WebAssembly.** You need the [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html) (tested with 6.0.13) and Ninja. With the SDK's environment loaded (`emsdk_env`):

```bash
cmake --preset wasm-release
cmake --build --preset wasm-release
ctest --preset wasm-release
python -m http.server 8765 --directory out/build/wasm-release
```

Then open <http://localhost:8765>; browsers won't load WebAssembly from a `file://` URL. Every push to `main` publishes this build to GitHub Pages.

**Test coverage** comes from an instrumented WebAssembly build of the tests, read with the SDK's `llvm-cov`:

```bash
cmake --preset wasm-coverage
cmake --build --preset wasm-coverage
python tools/coverage.py --run --details
```

## Project layout

```
source/remake/core/     fitting library, no GUI dependencies
  models                the 24 equations: values, derivatives, inverses, bounds
  fit, linalg           Marquardt-Levenberg and Gauss-Newton with bounds, fixed parameters and weights
  guess, lsq            automatic initial estimates
  stats                 t and F distributions, linear regression, runs and sign tests
  analysis              one complete analysis: fit, statistics, derived values, verdict, rival equations
  plots, report         plot transforms; SHORT, MEDIUM and LONG reports
  import, project       data files; saved analyses
source/remake/app/      the modern interface (SDL3, Dear ImGui, ImPlot)
source/remake/classic/  the classic interface: an emulated PC and the original program ported onto it
tests/                  core library tests, one file per module
examples/               example data, in the groups of File > Open example
tools/                  coverage summary, example and icon generators
web/shell.html          the page that hosts the WebAssembly build
```

## Changes from v3.51

**Defects fixed.** These 12 were found by reading the v3.51 source.

| # | Fix |
|---|---|
| 1 | Analysing all runs no longer skips every other run when reports use sequential numbering. |
| 2 | Every fit uses its own data's velocity range, including a single run fitted from a file. |
| 3 | "Starting # for numbering" is used. |
| 4 | The slope is tested against 0 (what v3.51 computed) and against 1 (what its message said). The regression F test and, with replicated X, the lack-of-fit F test are also shown. |
| 5 | Marquardt–Levenberg stops on a relative change in χ² or a negligible step, with an iteration limit (200 by default). |
| 6 | Gauss–Newton clamps the correct parameter at its bound. |
| 7, 8 | Preferences are a text file; no `FILE*` pointers are stored or reused. |
| 9 | Labels are built per equation, never by editing string literals. |
| 10 | Memory is managed by standard containers. |
| 11 | The Arrhenius initial estimate fits log10(v) against 1/T; v3.51 took logarithms of data that were already log10(v). |
| 12 | Menu and help wording corrected. |

**Other defects fixed**, found while porting or by the tests:
- The Arrhenius derivative used 2.3036 instead of ln 10, and the gas constant differed between routines. The derivatives also replaced X ≤ 0 by a tiny X, which distorted Arrhenius fits below 0 °C.
- At a bound, both fitting methods clamped the whole step, so a fit could stop short of the constrained minimum (a Hill fit with h ≥ 1 on data that want h < 1, for example). Now only that parameter is held.
- The normal equations are scaled to a unit diagonal, as in Marquardt's formulation; without this, parameters of very different sizes (Km = 10⁻⁴ M with Vmax = 10⁴) looked singular.
- The runs test gave wrong probabilities for some sequences, the Hill and log-log plot extrapolations transformed the intercept twice, and the Arrhenius standard curve could return a temperature below absolute zero.
- Gauss–Newton reported the wrong iteration count; linear regression flagged residuals beyond 2 SD using the SD of the last non-linear fit; two X values with replicates used an arbitrary residual mean square of 1e5; a perfect fit flagged every point; and a parameter of exactly 0 with an SD of 0 was reported as significant.

**Deliberate changes.**
- *Linear regression with replicated X:* SDs and tests use the ordinary residual mean square (df = n − 2), as NIST and statistics packages do. v3.51 used the scatter of the group means about the line (df = groups − 2, after Sokal & Rohlf), which gives SDs about 1.4% larger for the Norris data. The lack-of-fit F test is still reported.
- *Calculations* are in double precision, with 273.15 K and R = 1.98720 cal mol⁻¹ K⁻¹. A fixed v0 is the *mean* velocity at [A] = 0 or [I] = 0. Bounds are editable, and any parameter but the Arrhenius ones and the linear slope can be fixed.
- *Limits:* no 50-point limit, and none on MPA datasets. Treating every negative value in a spreadsheet file as missing can be switched off.
- *Reports* add derived values (kcat, Ki, activation parameters) when the data for them are given; otherwise SHORT and MEDIUM are as v3.51 wrote them. Reports go to files instead of LPT1.
- Routines v3.51 never called (Runge–Kutta, polynomial and non-linear solvers, the random number generator, the Tukey and Dunnett tables) are not ported.

## AI assistance

This re-implementation was built with substantial help from an AI model, **Claude Opus 5.5** by Anthropic, working in Claude Code. Eric Fedosejevs directed the work and made the decisions on scope, design and the interface. Claude read the original source and listed its defects; ported it to C++20 with SDL3, Dear ImGui and ImPlot, fixing them; built the modern and classic interfaces and the WebAssembly build; wrote the tests and validated the fits against published analyses; did the testing, natively, under Node.js and in a headless browser; and reviewed every line of the code for defects.

From 6 November to 15 December 2026, Eric directed the work in **119 prompts on 19 days, 2,396 words in all**, with 14 screenshots attached to show what needed changing. The median prompt is 7 words, and 50 were five words or fewer, such as "Commit and publish"; the longest, lists of changes, ran to about 250 words. These counts come from the Claude Code session logs, and leave out pasted text and the messages the app adds by itself.

The tests check the fitting code against known values, but AI-written code can contain mistakes the tests miss: check results that matter against another method.

## License

Kinetics is released under the [MIT License](LICENSE). The original *SB's Kinetics Program* 3.51 is copyright Steve Brooks. The font data in [`source/remake/classic/fonts/`](source/remake/classic/fonts/) is VileR's, under CC BY-SA 4.0.
