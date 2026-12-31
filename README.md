# <img src="web/icon.svg" width="40" align="top" alt=""> Kinetics

[![CI](https://img.shields.io/github/actions/workflow/status/efedo/kinetics/ci.yml?branch=main&label=CI&logo=github)](https://github.com/efedo/kinetics/actions/workflows/ci.yml)
[![Web build](https://img.shields.io/github/actions/workflow/status/efedo/kinetics/pages.yml?branch=main&label=web%20build&logo=webassembly&logoColor=white)](https://github.com/efedo/kinetics/actions/workflows/pages.yml)
[![Try it in your browser](https://img.shields.io/badge/try%20it-in%20your%20browser-brightgreen)](https://efedo.github.io/kinetics/)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white)](#building)
[![Platforms: Windows, Linux, macOS, web](https://img.shields.io/badge/platforms-Windows%20%7C%20Linux%20%7C%20macOS%20%7C%20web-blue)](#building)
[![License: MIT](https://img.shields.io/badge/license-MIT-yellow)](LICENSE)

Kinetics is a modern program for **non-linear curve fitting of enzyme kinetics data**. It is based on **Steve Brooks's kinetics program** for MS-DOS, and adds more equations, confidence intervals, comparison of rival equations and a new interface for the desktop and browser. The original, which you can still use as the [classic interface](#classic-interface), is described in:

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
- **Compares rival equations** fitted to the same data. AICc ranking and Akaike weights require at least two converged fits with identifiable constants and finite scores. An exact fit leaves no residual variance for comparison. A difference below 2 between the leading scores gives no clear preference. Nested equations can also be compared by an extra-sum-of-squares F test.
- **Weights the points** by 1/Y, 1/Y² or the replicates' 1/SD².
- **Derives** kcat and kcat/Km, Ki from an I50 (Cheng–Prusoff), a tight-binding inhibitor's IC50, the pH optimum, kinact/KI, progress curves' initial rates, and activation parameters (ΔH‡, ΔS‡, ΔG‡, Q10) from an Arrhenius fit, each with its SD.
- **Plots** the data and curve ten ways, including Lineweaver–Burk, Hanes–Woolf, Eadie–Hofstee and Hill plots, with the residuals.
- **Reads values off the fitted curve**, as a standard curve.
- **Fits many runs** from a spreadsheet saved as CSV, one at a time or together.
- **Writes reports** as text or CSV, and saves analyses to reopen.

## Modern interface

1. **Enter your data.** The Getting started screen offers to type it, paste two columns from a spreadsheet or import a file, or to try an example; click beside it or press Esc to go straight to the window. The Data panel and the File menu have the same choices. Check how the program treats [missing and negative values](#missing-and-negative-values).
2. **Choose an equation.** The list is grouped by the kind of experiment and says when to use each one.
3. **Press Fit (F5).** The Results tab shows the verdict, the constants and the graph.
4. **Keep the results** with Copy results (for a spreadsheet), Write report (Alt+P), or File > Save analysis (Ctrl+S).

In a narrow window or with larger text, switch between Data and Results using the tabs. Fit stays at the bottom of Data as you scroll. Open **Details** under the constants for the tests and the range of the data. Figures are rounded to the digits the data support; **Copy results** gives every digit. Under **Compare equations**, choose **Use** beside a rival to adopt its fit.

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

**In the browser**, choose **Table view** for labelled controls, keyboard navigation and text versions of the verdict, estimates and plot data. Press Tab when the page opens or Alt+Shift+T in the graph, then Enter. Paste the selected run’s two columns, choose an equation and press Fit. The graph and table share the same run and fitting options. **Apply edits** keeps a draft without fitting. Switch runs with **Run**, set concentrations and the time unit under **Levels and assay settings**, and use **Fit all** before writing a multi-run report. **Save analysis** downloads the project. A failed fit or a request to confirm a small sample leaves the existing analysis intact until you apply the edits or complete the fit. Tab to the results tables and use Home or End to reach the first or last column on a small screen.

A new file selection supersedes an outstanding file read. Switching runs, editing data or opening Table view also cancels a pending read. **Write report** includes earlier reports appended to that file on the current page. Reloading starts a fresh report with the remembered filename. Save before closing or reloading the page. The browser may warn about unsaved changes, but only preferences persist. Clipboard access may require permission. In a canvas cell, Ctrl+V waits for the current clipboard and cancels if the cell changes or permission is denied. For multiple rows, use Paste data or Table view. An outstanding Paste data request is cancelled if you start another paste, edit the table, change runs, open Table view or start a new analysis. Try the [browser options](#interactive-options) with `?example=michaelis-menten&fit&plot=2`.

## Classic interface

![Two Kinetics windows in the classic interface: v3.51's fit results, and its plot](docs/screenshot-classic.png)

View > Classic interface (Ctrl+F12) shows the original v3.51 program as it was: its text-mode screens, menus, keys and VGA plots, on the desktop and in the browser. Both interfaces share the same data, settings and results, and use the same corrected calculations, so their numbers agree. The classic interface has v3.51's 11 equations only.

- **Differences:** the grid holds 500 complete pairs in double precision. Editing those pairs preserves incomplete rows in the modern table. For closely spaced values far from zero, the classic straight-line plot shows differences from a labelled reference value (dX or dY). Printer output goes to `PRINTOUT.PRN` (or a download), and behaviour that crashed or lost data is fixed. Harmless oddities are kept.
- **Mouse:** v3.51 had none. Here you can click the menus, options, data cells, lists and the names of keys on the screen, and use the wheel. A right-click is Esc, and the bar under the screen has buttons for Esc and Enter. The keys work as they did.
- **How it works:** `source/classic` emulates the PC that v3.51 ran on (80×25 text video, Borland's console functions and BGI graphics) and runs the original program, ported file by file, on it. C++20 coroutines stand in for its blocking keyboard reads. The screens were compared with the original running in DOSBox; the plots match it pixel for pixel.
- **Fonts:** VileR's [Ultimate Oldschool PC Font Pack](https://int10h.org/oldschool-pc-fonts/), under CC BY-SA 4.0 ([notice](source/classic/fonts/LICENSE.md)); plot text uses the glyphs of Borland's `CGA.BGI` driver.

## Examples

File > Open example has 33 examples in ten groups, covering every equation and feature, each opening with the equation and settings to try. [`examples/`](examples/) lists the files and where they come from.

| Group | Examples |
|---|---|
| Substrate saturation | Michaelis–Menten; kcat of a wild type and two mutants; the [Puromycin data](https://doi.org/10.1002/9780470316757) of Bates & Watts; replicates with weights; four Hill runs; substrate inhibition |
| Activators | Cooperative, and not |
| Inhibitors | I50 with Ki from it; a steep curve; partial inhibition; a tight-binding inhibitor |
| Kinds of inhibition | Competitive, uncompetitive, noncompetitive and mixed, each with runs at four [I] |
| Two substrates | Sequential and ping-pong, with runs at four [B] |
| pH and temperature | A pH bell and either limb; Arrhenius; ground squirrel GAPDH ([Bell et al. 2014](https://doi.org/10.7717/peerj.634)) |
| Time courses | Inactivation at five [I]; progress curves from three [S] |
| Straight lines | A standard curve with an unknown to read off; NIST's [Norris data](https://www.itl.nist.gov/div898/strd/lls/data/Norris.shtml) |
| Fits that need a second look | Every [S] below Km; one wrong point; the wrong equation |
| File formats | Runs in rows; v3.51's spreadsheet print file; an MPA plate file |

## Files and command line

- **Data** can be pasted or imported from CSV or text. Separate columns with commas, tabs or semicolons. Semicolon files may use decimal commas. Two columns go into the run shown. A shared X column and several Y columns give named runs. Runs in rows are also supported. Check the [missing and negative values policy](#missing-and-negative-values) before importing.
- **Analyses** (`.kinetics`) save the runs, equation, options and units. Correct invalid cells before fitting or saving. Reopening refits only results saved as current and converged. A joint fit needs a nonnegative concentration for every run with complete data pairs. Progress curves require a positive starting concentration. Use one quantity and unit throughout, such as `[I] = 0 uM` and `[I] = 5 uM`. Convert mixed units before importing. A failed refit is listed on Runs and stays with the saved analysis until corrected. Open and Import both reject unsupported versions, invalid settings and mismatched parameter lists with the offending line number.
- **Unsaved** appears in the status bar when the analysis changes, including edits to settings alone. Use Ctrl+S to save. Closing the desktop app or replacing unsaved work offers Save, Discard and Cancel. Changing import options clears fits and prompts first for unsaved fits. Editing a name, level or measurement disables rereading.
- **New analysis** (Ctrl+N) keeps the selected equation and display preferences. It clears the assay concentrations, units, fixed values and custom bounds, and resets the rate time to minutes. Importing or pasting a whole set of runs also resets these settings. Replacing only the current run keeps them. Supply the new enzyme concentration to calculate turnover. Tight binding follows the [E]t field after Compare equations unless you explicitly fix a positive [E]t in Fitting options.
- **Export runs to CSV** keeps run names, levels and original spreadsheet run numbers separate. The header contains quoted names where needed. Rows beginning with `#Kinetics levels` and `#Kinetics source runs` contain metadata. Exclude those rows from measurements in other software. Use **Save analysis** to keep incomplete pairs.
- **Full-precision results** are available as tab-separated text with Copy results and as a file with File > Export results to CSV. Table view also offers Export CSV. Both formats include the selected fit’s estimates, SDs, interval endpoints, applicable parameter bounds, units, weighting, fit status and individual observations with run identifiers. Blank endpoints mean the interval is unavailable. A fitted parameter at a limit and any quantities calculated from it omit their two-sided intervals. To preserve the numbers when importing into a spreadsheet, keep the original export and avoid saving it back with rounded cell values.
- **Reports** append results in run order. Text reports round the results to the digits the data support, as the screen does. CSV reports keep eight digits. SHORT and MEDIUM reports can be CSV. Appending requires a matching format and column headings, including units. Use Report options to choose another file or start a new one. Refit failed, unconverged or out-of-date results before writing or copying a report. Report options can show the run number, a sequential number or no number. Sequential numbering advances with each report written. Check the next number in Report options when appending to an existing file. Opening a project does not restore the report counter.
- **Preferences** are kept in `kinetics.ini` in the user's application data folder (`%APPDATA%\Kinetics` on Windows).

### Weighted fits

For 1/SD² weighting, every replicate group needs at least two readings with measurable variation. A group of identical readings has zero SD and cannot supply a weight. Choose another weighting or check the measurements.

The graph shows raw residuals. A weighted fit flags a point when the absolute residual multiplied by the square root of its weight reaches twice the weighted residual SD. The SD must be positive and finite. Hover over a point to compare both values, or use Table view, Copy results, Export results to CSV or a LONG report.

### Missing and negative values

Use `X` as the first column heading when the other headings are numbers. An unrecognized first label followed by numeric values can also be a mistyped observation. Correct it before importing. In legacy print files, each number must occupy a complete token. A suffix such as `2junk` is an error.

In modern tables, leave a cell blank or use `NA` or `N/A` for a missing value. Only complete X,Y pairs enter a fit. Negative measurements, including −1, are kept. After importing a table of runs, use **Runs > Missing rates** to omit −1 or all negative rates. Version 3.51 spreadsheet print files default to omitting all negative rates. The classic interface also reads MPA plate files.

### From CSV to a reopened fit

1. Choose **File > New analysis**, then **File > Import data** and select [michaelis_menten.csv](examples/substrate/michaelis_menten.csv). Expect one run with 10 complete pairs. The heading and the empty entry row do not count.
2. Select **Michaelis–Menten** with both parameters free and no weighting. Under the column headings enter `uM` for [S] and `uM/min` for v. These labels do not rescale the numbers.
3. Press **Fit**. Expect Km of about **2.71 uM**. Save the analysis as `example.kinetics` and open it again. The 10 pairs and both units return, and the program refits the data to give the same rounded Km.
4. To compare several runs, open the **kcat** example and choose **Runs > Fit all runs**. **Copy all runs** puts the numbered and named runs, estimates, units and SDs into a spreadsheet table. Without a positive [E]t the turnover cells stay blank.

A project stores input numbers with up to 17 significant digits, the analysis settings and which fits to repeat. It does not store a snapshot of the results. Incomplete observations stay out of the fit. Stale, failed and unfinished fits reopen as unfitted. Keep a full-precision results export for a record of the original calculation.

### Desktop batch mode

Use `--batch` for scripts. It runs without opening a window or loading or saving desktop preferences. For example, to fit all four Hill runs and append four reports, run

```bash
Kinetics --batch --model b --import examples/substrate/hill_runs.csv --analyse-all --report results.txt
```

Supply one input (`--open`, `--import` or `--example`) and one action (`--fit` or `--analyse-all`). Optional overrides are `--model`, `--weights` and `--enzyme`. Batch applies the requested model and options before fitting, even when a project had saved results. A conflicting `--enzyme` value and an explicitly fixed positive [E]t cause an error. Remove the fixed override or pass its value. Both batch actions require at least two more complete pairs than free parameters per fit and reject fits whose free parameters cannot be identified independently. Omit `--report` to check fitting alone. Batch mode rejects unknown options, missing values and display options.

The Hill example prints `requested=4 fitted=4 written=4`. The first two counts are runs and the last is reports. A joint fit of four runs writes one report. If a requested fit fails, no reports are written. A write failure can leave earlier reports in the file. Check the exit status before retrying.

| Exit code | Meaning |
|---|---|
| 0 | All requested work succeeded. Counts go to standard output. |
| 1 | Loading, fitting or writing failed. The error and counts go to standard error. |
| 2 | Invalid command arguments. The diagnostic goes to standard error. |

### Interactive options

The desktop command `Kinetics --example michaelis-menten --fit --plot 2` and the browser query `?example=michaelis-menten&fit&plot=2` open the same example and plot. For a URL, omit the leading dashes, use `=` before each value and separate options with `&`.

| Desktop and browser options | Action |
|---|---|
| `--example <name>` | Open a [bundled example](examples/) such as `kcat`. |
| `--model <a-x>` | Choose the initial equation. Examples and saved analyses can replace this choice, regardless of argument order. To override a stored equation in a script, use `--batch`. |
| `--weights none\|1/y\|1/y2\|sd`, `--enzyme <c>[,second\|minute\|hour]` | Set weights, [E]t and the time unit after loading. |
| `--fit`, `--analyse-all` | Fit the current run or every run. Equations with a second variable fit all runs together. |
| `--tab start\|runs\|results\|graph\|residuals\|standard\|report`, `--plot <1-10>` | Select a view and plot. |
| `--predict-x <y>`, `--predict-y <x>` | Calculate X from Y or Y from X. |
| `--theme system\|dark\|light`, `--style default\|soft\|slate\|paper\|flat`, `--text-size <80-150>`, `--classic` | Choose the appearance or start the classic interface. |

**Desktop files and window actions** use the following options. A browser URL cannot open a file on your computer by path. Use the browser file picker for local data and save downloads explicitly. Screenshots and batch mode require the desktop application.

| Desktop option | Action |
|---|---|
| `--open <file>`, `--import <file>`, `--import-mpa <file>` | Open an analysis or data file, import a table of runs, or read an MPA file for the classic interface. |
| `--report <file>` | Append reports to a local file after fitting. |
| `--size <W>x<H>`, `--screenshot <file.bmp>` | Set the window size or save a screenshot and exit. |
| `--classic-keys "alt+g,n"` | Send keys to the classic interface. `click:21:1` clicks at column 21 of line 1. |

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

`kinetics_tests` covers every equation's values, derivatives and inverses, both fitting methods with bounds and fixed parameters, the statistics against exact values, plot transforms, file formats and reports. The instrumented WebAssembly suite exercises 100% of the core library's lines and about 92% of its branches.

Desktop builds exercise the batch command through CTest and also run `kinetics_app_tests`. These tests exercise the modern application without opening a window. They check equation comparisons, constrained fits, fixed activity, new assays, imported data, reopening analyses, cancelled and failed saves, and reports after failed fits.

[CI](.github/workflows/ci.yml) builds and tests on Linux (GCC), Windows (MSVC) and macOS (Apple Clang), and checks the core library under AddressSanitizer and UndefinedBehaviorSanitizer. On pull requests and pushes to main, the [web workflow](.github/workflows/pages.yml) runs the core tests under Node.js and uses Chromium to exercise keyboard entry, fitting, reading results, switching views and downloading reports across a reload. The desktop windows have been checked by hand on Windows only, and the web page in Chromium-based browsers only.

## Building

The desktop presets require CMake 3.24.0 or later, Ninja and a C++20 compiler. The Linux desktop CI job builds and runs the tests with CMake 3.24.0. The first configure downloads SDL 3.4.18, Dear ImGui 1.92.8 and ImPlot 1.0 (pinned by SHA-256).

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

Open <http://localhost:8765> to use the build. Keep `index.html`, `index.js`, `index.wasm` and `editor.js` together when serving it. The public repository publishes successful builds of `main` to GitHub Pages.

To run the browser tests after building, use a Python environment with Playwright. The tests start their own local server and use a fresh browser profile for each test. Set `KINETICS_BROWSER` to the path of an existing Chromium executable to skip the browser installation.

```bash
python -m pip install -r tests/web/requirements.txt
python -m playwright install chromium
python tests/web/test_browser.py
```

**Test coverage** comes from an instrumented WebAssembly build of the tests, read with the SDK's `llvm-cov`:

```bash
cmake --preset wasm-coverage
cmake --build --preset wasm-coverage
python tools/coverage.py --run --details
```

## Project layout

```
source/core/            fitting library, no GUI dependencies
  models                the 24 equations: values, derivatives, inverses, bounds
  fit, linalg           Marquardt-Levenberg and Gauss-Newton with bounds, fixed parameters and weights
  guess, lsq            automatic initial estimates
  stats                 t and F distributions, linear regression, runs and sign tests
  analysis              one complete analysis: fit, statistics, derived values, verdict, rival equations
  plots, report         plot transforms; SHORT, MEDIUM and LONG reports
  import, project       data files; saved analyses
source/app/             the modern interface (SDL3, Dear ImGui, ImPlot)
source/classic/         the classic interface: an emulated PC and the original program ported onto it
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
- *Calculations* are in double precision, with 273.15 K and R = 1.98720 cal mol⁻¹ K⁻¹. Bounds are editable, and any parameter but the Arrhenius ones and the linear slope can be fixed. At an active bound the usual 95% interval is unreliable and is omitted. Check the bound and compare equations before interpreting the mechanism.
- *Fixed v0 and A0* use the value entered in Fitting options. Select **Use mean** to use the mean velocity at zero concentration or the mean activity at time zero when measured. The analysis file records the choice. Older files without it use the mean for fixed v0 and the entered value for fixed A0. Reopen new files in an updated build so the choice is respected.
- *Limits:* no 50-point limit, and none on MPA datasets. The missing-value convention for version 3.51 spreadsheet files can be changed.
- *Reports* add derived values (kcat, Ki, activation parameters) when the data for them are given. Otherwise SHORT and MEDIUM follow v3.51. The modern interface rounds the results in text reports to the digits the data support; the classic one keeps v3.51's digits. LONG uses extra digits for straight lines with large offsets. Reports go to files instead of LPT1.
- Routines v3.51 never called (Runge–Kutta, polynomial and non-linear solvers, the random number generator, the Tukey and Dunnett tables) are not ported.

## AI assistance

Eric Fedosejevs directed the re-implementation and made the decisions on scope, design and the interface. He worked with **Claude Opus 5.5** by Anthropic in Claude Code on the original port. Claude read the original source, listed its defects and fixed them while porting it to C++20 with SDL3, Dear ImGui and ImPlot. It built the modern and classic interfaces and the WebAssembly build, wrote the tests and validated the fits against published analyses. It ran the tests natively, under Node.js and in a headless browser, and reviewed every line of the code for defects.

From 6 November to 15 December 2026, Eric directed the work in **119 prompts on 19 days, 2,396 words in all**, with 14 screenshots attached to show what needed changing. These counts come from the Claude Code session logs, and leave out pasted text and the messages the app adds by itself.

Eric later worked with **Astra 6.3** in Codex to review the code, usability and documentation. Astra found and fixed a case where both fitting methods could report convergence even though moving a parameter away from its bound improved the fit. It also excluded unidentifiable fits from AICc rankings, prevented the program from reopening an outdated copy of a newly saved analysis and added multi-run fitting to the browser’s Table view. Astra updated the in-app Help and this README, and wrote regression tests for the fitting code, desktop interface, batch mode and browser.

The tests check the fitting code against known values, but AI-written code can contain mistakes the tests miss. Check results that matter against another method.

## License

Kinetics is released under the [MIT License](LICENSE). The original *SB's Kinetics Program* 3.51 is copyright Steve Brooks. The font data in [`source/classic/fonts/`](source/classic/fonts/) is VileR's, under CC BY-SA 4.0.
