# <img src="web/icon.svg" width="40" align="top" alt=""> Kinetics

[![CI](https://img.shields.io/github/actions/workflow/status/efedo/kinetics/ci.yml?branch=main&label=CI&logo=github)](https://github.com/efedo/kinetics/actions/workflows/ci.yml)
[![Web build](https://img.shields.io/github/actions/workflow/status/efedo/kinetics/pages.yml?branch=main&label=web%20build&logo=webassembly&logoColor=white)](https://github.com/efedo/kinetics/actions/workflows/pages.yml)
[![Try it in your browser](https://img.shields.io/badge/try%20it-in%20your%20browser-brightgreen)](https://efedo.github.io/kinetics/)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white)](#building)
[![Platforms: Windows, Linux, macOS, web](https://img.shields.io/badge/platforms-Windows%20%7C%20Linux%20%7C%20macOS%20%7C%20web-blue)](#building)
[![License: MIT](https://img.shields.io/badge/license-MIT-yellow)](LICENSE)

A modern re-implementation and extension of **Steve Brooks's kinetics program** for **non-linear curve fitting of enzyme kinetics data**. The original MS-DOS program is described in:

> Brooks, S. P. (1992). A simple computer program with statistical tests for the analysis of enzyme kinetics. *BioTechniques* 13(6), 906–911. [Europe PMC](https://europepmc.org/article/med/1476744)

Kinetics is available **on the desktop** and **on the web via WebAssembly**, both built from the same C++20 code.

**Try it in your browser: <https://efedo.github.io/kinetics/>**. Nothing to install; it runs entirely in the page, and your data stays on your computer.

The original was written in 16-bit Borland C++. This version uses **SDL3** for the window and **Dear ImGui + ImPlot** for the interface and graphs. Built natively it is a Windows (or other desktop) program; built with Emscripten it is a **WebAssembly** page that runs in a browser.

![The Kinetics window after a Michaelis-Menten fit: the data table, and the verdict, the parameters with their standard deviations, the Calculate box, and the graph with a cross for the calculated value](docs/screenshot.png)

## What it does

- **Fits 24 equations** by non-linear least squares, with the Marquardt–Levenberg or Gauss–Newton method:
  - Michaelis–Menten, and substrate inhibition
  - Hill (h > 0, or h ≥ 1)
  - three activator equations
  - linear inhibition, non-linear inhibition giving I50 or K50, and tight-binding inhibition (Morrison)
  - the kinds of inhibition (competitive, uncompetitive, noncompetitive and mixed), fitted to runs at several [I] at once
  - two substrates (ping-pong and sequential), fitted to runs at several [B]
  - pH profiles: a bell, or either limb
  - time-dependent inactivation, and progress curves (the integrated Michaelis–Menten equation), fitted to runs at several [I] or [S]0
  - Arrhenius (temperature curves)
  - linear regression

  v3.51 had eleven: Michaelis–Menten, the Hill, activator and inhibition equations up to K50, Arrhenius and linear regression. The others are new in version 4.
- **Compares rival equations** fitted to the same data (the kinds of inhibition, say) by AICc, Akaike weights and the extra sum of squares F test, and says when a constant at the end of its range makes a simpler equation.
- **Reports each parameter with its standard deviation and 95% confidence interval, and tests the fit.** The residuals get a runs test and a sign test, any beyond 2 SD are flagged, and slopes and Hill coefficients are tested. R² and AICc help compare equations on the same data.
- **Weights the points** (1/Y, 1/Y², or the replicates' 1/SD²) when the errors aren't the same size everywhere.
- **Derives kcat and kcat/Km** (over each Km, for two substrates) from the enzyme's concentration; **Ki from an I50** (Cheng–Prusoff) from the assays' [S] and Km; a tight-binding inhibitor's IC50, the pH optimum, kinact/KI and each progress curve's initial rate; and **activation parameters** (ΔH‡, ΔS‡, ΔG‡) and Q10 from an Arrhenius fit. Each has its SD, from the parameters' covariance.
- **Plots the data and fitted curve ten ways:** normal, double-reciprocal (Lineweaver–Burk), Hanes–Woolf, Eadie–Hofstee, Hill, log-log, saturation, Job plot, Arrhenius and residuals. Runs fitted together get a curve each, in its own colour.
- **Uses the fitted curve as a standard curve**, reading off X for a measured Y or Y for a given X in the Calculate box, with the answer marked on the graph.
- **Fits files of many runs** saved from a spreadsheet (a table with a run in each column or row, or v3.51's print-to-file format), one run at a time or all at once. MPA microplate files are read by the classic interface.
- **Writes reports** in three lengths, as plain text or comma-separated for spreadsheets.

## Modern interface

Kinetics opens in its modern interface. It keeps the original menu structure (File, Edit, Calculate, View, Help) and its Alt-key shortcuts, in a window of two panels: the data, equation and fitting options on the left, and the runs, results and report on the right.

### How to use it

1. **Enter your data** in the Data section at the top left. Type concentration and velocity pairs into the table, or use the icons above it to paste two columns from a spreadsheet or import a CSV file. Units, such as µM, can go under the column headings. To try it out, use Try an example on the Getting started tab, or File > Open example.
2. **Choose an equation** in the Equation section below it. The list is grouped by the kind of data and says when to use each equation.
3. **Press Fit (F5)** under Fitting options. The Results tab shows everything on one screen:
   - a verdict on the fit (green, amber or red, with what would help);
   - the parameters with their standard deviations;
   - the graph in any of the plot types, with the residuals in a strip under the normal plot;
   - the randomness tests of the residuals, in a folded section below the graph.

   Hold the mouse over a point on the graph for its exact values; its row in the data table lights up.
4. **Keep the results.** Copy results, beside the graph's buttons, puts the parameters and each point's fitted value and residual on the clipboard as tables. On the Report tab, Write report (Alt+P) adds a report of every fitted run to a text file. File > Save analysis (Ctrl+S) keeps the runs, equation and options in a `.kinetics` file to open again later.

The strip under the menus shows the six steps (Run, Data, Equation, Fit, Results, Report) and how far you are; click a step to go to it. An analysis can hold several runs, all fitted with the same equation: add them with the + at the top of the Data section or on the Runs tab, or import a table of runs with File > Import data, then press Fit all runs on the Runs tab and step through them. When the runs were measured at several values of a second concentration, such as [I], give each run its value and choose one of the equations for runs at several values: Fit then fits all the runs at once, with one set of constants. The Help menu covers each step in more detail, starting with Getting started. The theme follows the system's light or dark setting unless you choose one under View > Theme (on Windows the title bar follows it too); View > Style offers other looks (Soft, Slate, Paper, and Flat, the original one), and View > Text size (Ctrl+= and Ctrl+-) makes the text larger or smaller.

To use the original 1992 interface instead, choose View > Classic interface or press Ctrl+F12 (see [Classic interface](#classic-interface)).

<p>
  <img src="docs/screenshot-double-reciprocal.png" width="49%" alt="The Kinetics window in the dark theme: the same Michaelis-Menten fit and calculated point on a double-reciprocal plot">
  <img src="docs/screenshot-file-runs.png" width="49%" alt="Four runs from a table with a run in each column, fitted with the Hill equation, on the Runs tab">
</p>

*Left: the same fit and calculated point on a double-reciprocal (Lineweaver–Burk) plot, in the dark theme. Right: four runs imported from a table with a run in each column and fitted with the Hill equation, on the Runs tab; the top of the Data section names the run shown.*

### The window

- **Step strip:** under the menus, the six steps (Run, Data, Equation, Fit, Results, Report) with the state of each: done, out of date, or needing a look. Click a step to go to its section or tab; a click never fits or writes anything.
- **Left panel:** three sections in the order of the steps, each folded or unfolded by a click on its heading. **Data** holds the run shown (a list of the runs, arrows to step through them and a + to add one), a row of icons to paste, import, save and clear its data (each named in its tooltip), and its data table; **Equation** the equation list and its formula; **Fitting options** the fit settings (the parameter table with its Fixed check boxes, values and optional bounds; the minimization method; initial estimates; weights; the iteration limit) and, below them, the Fit (F5) button. Under the equation, [E]t takes the enzyme's concentration and the rates' time unit, for kcat (and the activation entropy and free energy of an Arrhenius fit); changing them updates the results without a new fit, except for tight binding, which needs [E]t. Under the inhibition equations that give an I50, 'Assay [S]' and 'Km' give Ki (Cheng–Prusoff). Opening or pasting a table, or importing a file, opens the Data section. The equation list is grouped by purpose (substrate saturation, activators, inhibitors, kinds of inhibition, two substrates, pH, time courses, other), with a line on when to use each and the one to start with marked, and Edit > Equation lists them in the same groups; the letters a to x (a to k are v3.51's) choose an equation while it is open. The classic interface has v3.51's equations only, so it doesn't open while a version 4 equation is chosen; the status bar says why. The fit settings start folded, and open by themselves when a setting differs from the default or a fit does not converge; the Fit button stays in view when they are folded. The data table is a plain spreadsheet grid: click any cell, blank rows included, and type; Tab, Enter and the up and down arrows move between cells; right-click a row number to insert or delete a row; or paste two columns from a spreadsheet. The row under the headings takes optional units. Drag the line between the panels to widen either; the width is remembered.
- **Right panel:** tabs: Getting started, which can be closed (View > Getting started brings it back); Runs; and Results and Report once there are results. The Results tab rounds each value to the precision of its standard deviation (Km = 2.71 ± 0.14) and shows all the digits in a tooltip; reports keep every digit. Beside each value are its relative SD and 95% confidence interval; derived quantities (kcat, kcat/Km, activation parameters and the like) follow the constants, and the line under the notes gives R² and AICc. Where there are rival equations, Compare equations, under the graph, fits each to the same data and lists them best first, with a button to use another. On a wide window the parameters sit beside the graph. The Calculate box beside or under them reads values off the fitted curve (formerly the Standard curve tab): like a unit converter, it has a field for X and one for Y, and typing in either fills in the other. When the data change, the results are cleared at once; when the equation or fit settings change, they are greyed out under a note until you fit again.
- **Verdict:** the Results tab opens with a coloured verdict: green when every constant is determined to within 10%, amber or red for a parameter that is poorly determined, held at one of its bounds, or extrapolated beyond the data, for residuals with a pattern, or for a fit that did not converge, each with what would help. The Runs tab gives it in a word per run. Reports keep v3.51's text.
- **Graph:** the plot list puts Normal and Residuals first and the linear transforms after them; the Display list holds the options that apply to the plot shown. The graph is at least a third as high as it is wide, and the residual strip a quarter (the tab scrolls if need be). Holding the mouse over a point shows its values and highlights its row in the data table; an orange cross marks the Calculate box's point.
- **Runs tab:** every run of the analysis with its points, verdict and constants. Fit all runs (Alt+A) fits them all; Fit (F5) fits the run shown. With an equation for runs at several values, both fit all the runs together, and the tab marks each run "fitted together"; the constants are on the Results tab. Click a run to show it; right-click it to fit it alone, rename it or delete it (with Undo). + Add run adds an empty run, and Clear all runs leaves one empty run in their place (with Undo). When the runs differ in a second concentration, such as an inhibitor's, "Runs differ in" names it and a column lists each run's value, which is set under the Run line of the Data section or by right-clicking the run; headings such as `5` or `[I] = 5` fill them in on import, and analyses save them. Just after an import, the tab can read the file again with its runs in rows, or with negative values kept.
- **Files:** File > New, Open and Save analysis (Ctrl+N, Ctrl+O, Ctrl+S) work on `.kinetics` files: the runs, equation, fitting options and units as text; opening one fits again the runs that had results. File > Import data (also the folder icon above the table) reads a data file by what it holds: two columns go into the run shown, and a table of several runs (a run in each column or row) or v3.51's print-to-file format replaces the runs. Replacing the runs asks first when there is data, as it cannot be undone. File > Export runs to CSV writes every run to a CSV file, a run in each column, and Edit > Save data to a file (the disk icon) writes the run shown as a two-column table.
- **Report tab:** the report of every fitted run, with Write report, Copy to clipboard, the Report options (Alt+O) and a preview. Units given under the table's headings appear in reports; without them, reports keep v3.51's text exactly.
- **Status bar and messages:** the bar at the bottom names the data. Errors and confirmations appear there instead of in a dialog. Pasting, reading a file into the table and Clear can be undone from it.
- **Help:** the Help menu, like the help window, lists the topics in groups (Data, Fitting, Results). Help > Getting started walks through the example; the (?) beside a section opens its topic.
- **Labels and shortcuts:** labels come before the fields they name, and keyboard shortcuts are listed in the menus and in each button's tooltip rather than on the buttons. Fit (F5) with an empty table puts the cursor in the table with a note saying what to enter.

### Keyboard shortcuts

| Key | Action | Key | Action |
|---|---|---|---|
| F5 / Alt+R | Fit the run shown | Alt+L | Results |
| Alt+A | Fit all runs | Alt+G | Graph (on the Results tab) |
| Alt+W | Runs tab | Alt+I | Residuals and randomness tests |
| Alt+T | Equation list | Alt+X / Alt+Y | Calculate: X for a Y / Y for an X |
| Alt+D | Data table | Alt+O | Report options |
| Ctrl+N | New analysis | Alt+P | Write report |
| Ctrl+O / Ctrl+S | Open / save the analysis | Alt+H / F1 | Help |
| | | Alt+Q | Quit (desktop) |
| Ctrl+= / Ctrl+- | Larger / smaller text | Ctrl+0 | Normal text size |

## Classic interface

![Two Kinetics windows in the classic interface: v3.51's fit results, and its plot](docs/screenshot-classic.png)

Kinetics can also show the original v3.51 interface, reproduced exactly: its text-mode screens, menus, colours, wording and keys, and its plots in VGA graphics. It runs in the same window on the desktop and in the browser, and doesn't use ImGui.

- **Switching.** Choose View > Classic interface, or press Ctrl+F12. To come back, click *Modern interface* in the bar under the screen, or press Ctrl+F12 again. To start in it, use `--classic` (or `?classic` in the web address).
- **One session.** Both interfaces work on the same equation, settings, results and report options, and the classic data table is the modern interface's run shown, so switching shows the same work and changes made in one appear in the other. Files of runs and MPA files imported in the classic interface, and the runs it fits from them, stay in the classic interface, as in v3.51. The classic interface reopens at its main menu each time.
- **Same calculations.** The classic screens use the same corrected core as the modern interface, so their results are identical. They show them in v3.51's formats. The plots draw the core's points and curves, so a fitted curve can sit a pixel away from v3.51's, and the core's fixes show (for example, the log-log extrapolation).
- **Differences from the original.** The screens and keys are otherwise unchanged.
  - The data grid holds up to 500 pairs (v3.51: 50).
  - There is no printer. Output sent to PRINTER is appended to `PRINTOUT.PRN` in the report folder, or downloaded in the browser.
  - In the browser, the file list shows the page's own files, including the examples, plus an *Upload from your computer* entry.
  - Alt+Q quits on the desktop, as it did in DOS. In the browser it restarts the program.
  - Behaviour that would crash or lose data is fixed. For example, Esc at "Overwrite existing file ?" now cancels instead of overwriting, and Esc in the data grid's *KEEP/START* window now keeps the data (v3.51 emptied the table).
  - Odd but harmless behaviour is kept. For example, the Calculate menu reads "-atlY".
- **How it works.** `source/remake/classic` emulates the PC that v3.51 ran on: 80×25 text-mode video memory, the Borland console functions, the keyboard as `getch()` saw it, and the subset of Borland's BGI graphics the plots used (VGA, 640×480, as the program drew them on a VGA PC). The program is ported from the original source file by file. C++20 coroutines stand in for its blocking keyboard reads, so the same code runs in the desktop event loop and in the browser.
- **Checked against the original.** The screens were compared with the original v3.51 executable running in DOSBox, driven by the same keys. The plots' axes, labels and text match it pixel for pixel. The menus, results, help pages, residual table and file list match its layout, colours and scrolling keys.
- **Fonts.** The screens use the IBM VGA 9×16 and BIOS 8×8 fonts from VileR's [Ultimate Oldschool PC Font Pack](https://int10h.org/oldschool-pc-fonts/), under CC BY-SA 4.0 (see [the font notice](source/remake/classic/fonts/LICENSE.md)). Plot text uses Borland's BGI font as the drivers draw it: their own glyphs for A–z, taken from Borland's `CGA.BGI` driver, and the BIOS font for the rest.

## Examples, files and the command line

**Example data.** File > Open example has 33 examples in ten groups, at least one for every equation and for each of the program's other functions. Each opens with the equation and settings to try, and says in the menu what it shows. The files, with the constants they were simulated with or the papers they come from, are listed in [`examples/`](examples/).

| Group | Examples |
|---|---|
| Substrate saturation | Michaelis–Menten; kcat of a wild type and two mutants (a saved analysis, with units and [E]t); the Puromycin data of Bates & Watts; replicates with weights; four Hill runs; substrate inhibition |
| Activators | Cooperative, and not |
| Inhibitors | I50 with Ki from it; a steep curve; partial inhibition; a tight-binding inhibitor |
| Kinds of inhibition | Competitive, uncompetitive, noncompetitive and mixed: runs at four [I] |
| Two substrates | Sequential and ping-pong: runs at four [B] |
| pH and temperature | A pH bell and either limb; Arrhenius with activation parameters; ground squirrel GAPDH (measured) |
| Time courses | Inactivation at five [I]; progress curves from three [S] |
| Straight lines | A standard curve with an unknown to read off; NIST's Norris data |
| Fits that need a second look | Every [S] below Km; one wrong point; the wrong equation |
| File formats | Runs in rows; v3.51's spreadsheet print file; an MPA plate file, in the classic interface |

**File formats.**
- *Data tables:* two columns, separated by commas, semicolons, tabs or spaces; heading lines are skipped. File > Import data reads them into the run shown.
- *Files of runs:* read by File > Import data, which tells them from a two-column table: a table saved as CSV or text, with the concentrations in the first column and a run in each further column (or in rows, found by themselves when they start with names, or chosen on the Runs tab), or v3.51's spreadsheet print format; MPA files in the classic interface. Help > Runs and files describes them.
- *Analyses:* `.kinetics` text files holding the runs (with each run's second concentration), the equation, the fitting options, the enzyme's concentration and the units. An analysis with a version 4 equation or weights is saved as format 2, which earlier versions refuse rather than fit differently; any other is format 1, as before.
- *Reports:* text files, appended run after run. SHORT and MEDIUM reports can be comma-separated for spreadsheets.

**Preferences** (report options, method, units, theme, style, text size, panel width, last folder) are saved in `kinetics.ini` in the per-user application data folder (`%APPDATA%\Kinetics` on Windows). Preferences saved by earlier versions in `%APPDATA%\SB\Kinetics` are moved there on the first start. This file replaces `INPUT.DAT` and `OUTPUT.DAT`.

**Command line (desktop).** All options are optional. They are useful for scripting and for producing screenshots. The web build accepts the same options as URL parameters.

```bash
Kinetics --model b --import examples/substrate/hill_runs.csv --analyse-all --report results.txt
```

- `--open <file>`: read a data file as File > Import data does (two columns into the run shown, a table of several runs in place of the runs), or open a saved analysis (`.kinetics`)
- `--import <file>`, `--import-mpa <file>`: import a file of runs (even one of two columns), or an MPA file (for the classic interface)
- `--model <a-x>`: choose the equation by its letter (a to k are v3.51's menu; l to x are version 4's)
- `--example <name>`: open an example by the name listed in [`examples/`](examples/), such as `kcat` or `ping-pong`
- `--weights none|1/y|1/y2|sd`: weights for the fit (sd: 1/SD² of the replicates)
- `--enzyme <c>[,second|minute|hour]`: the enzyme's concentration, and the rates' time unit (minute by default), for kcat (and for tight binding)
- `--fit`: fit the table data (or every run together, with an equation for runs at several values)
- `--analyse-all`: fit every run
- `--report <file>`: after `--fit` or `--analyse-all`, append the report of every fitted run to the file
- `--tab start|runs|results|graph|residuals|standard|report`, `--plot <1-10>`, `--show help|about|report-options|fit-options`: choose the view (graph, residuals and standard, the Calculate box, are parts of the Results tab)
- `--theme system|dark|light`: colour theme (also under View > Theme; by default the same as the system)
- `--style default|soft|slate|paper|flat`: the look (also under View > Style)
- `--text-size <80-150>`: text size in percent (also under View > Text size; 100 by default)
- `--predict-x <y>`, `--predict-y <x>`: fill the Calculate box: type this Y to read X off the curve, or this X to read Y (one at a time; `--predict-y` wins)
- `--classic`: start in the classic interface; `--classic-keys "alt+g,n"` also types those keys into it (for screenshots: text and key names such as `enter`, `esc`, `up`, `f1`, `alt+x`)
- `--size <W>x<H>`: window size
- `--screenshot <file.bmp>`: render off-screen, save the image and exit

## Status

| | |
|---|---|
| **Functionality** | Everything the DOS program did is ported: all 11 equations; Marquardt–Levenberg and Gauss–Newton fitting with bounds and fixed parameters; automatic or manual initial estimates; the statistics and residual tests; all 10 plot types; spreadsheet and MPA file import; fitting every run of a file; using the curve as a standard curve; SHORT/MEDIUM/LONG reports; and the help text, rewritten for the new interface. |
| **Defects** | The 12 defects found in v3.51, plus several found while porting, are fixed (see [Changes from v3.51](#changes-from-v351)). |
| **Tests** | `kinetics_tests`: 252 test cases and about 37,700 checks, one file per core module plus a validation file. They cover every equation's values, derivatives and inverses, both fitting methods with bounds and fixed parameters, the statistics against exact values, every plot transform, file parsing, batch analysis and reports, and a regression test for each defect fixed. The tests reach **100% of the core library's lines and 92% of its branches** (see [Test coverage](#test-coverage)). They also refit published datasets (see [Validation](#validation-against-published-analyses)). All pass natively and compiled to WebAssembly under Node.js. |
| **Verified (desktop)** | Built with MSVC 19.51 (Visual Studio 2026) at `/W4` with no warnings. Each tab and dialog was rendered with `--screenshot` and checked, and report files were written through the app. |
| **Verified (web)** | Built with Emscripten 6.0.13 and driven in headless Microsoft Edge with real mouse and keyboard events. Typing data into the table, fitting with F5, writing a report (downloaded as `results.txt`), the File menu, and opening a file through the browser's file picker all work, with the same results as the desktop build. |
| **Verified (Linux)** | Built with GCC 15 on Ubuntu, with X11 and Wayland support; the tests pass, also under AddressSanitizer and UndefinedBehaviorSanitizer. [Continuous integration](#continuous-integration) builds and tests every push on Linux, Windows and macOS. |
| **Not yet verified** | Hand use of the native desktop file dialogs. In the browser: pasting from the system clipboard, and browsers other than Edge/Chromium. Using the desktop program on Linux and macOS: it is built and tested there, but its windows have only been checked on Windows. |

## Building

You need CMake 3.24 or later and a C++20 compiler. The first configure downloads SDL 3.4.18, Dear ImGui 1.92.8 and ImPlot 1.0 (pinned by SHA-256), so it needs internet access.

```bash
cmake --preset x64-release
cmake --build --preset x64-release
ctest --preset x64-release
```

On Windows, run these from a *Developer PowerShell for VS* prompt, or open the folder in Visual Studio, which picks up `CMakePresets.json`. The result is `out/build/x64-release/Kinetics.exe`. SDL is linked statically, so it is a single executable, with an `examples/` folder copied next to it.

To build and test only the core library, without SDL or ImGui (no download needed):

```bash
cmake --preset core-only
cmake --build --preset core-only
ctest --preset core-only
```

### WebAssembly build

You need the [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html) (built and tested with 6.0.13) and Ninja. Load the SDK's environment first, so that `EMSDK` is set; `ctest` runs the core tests under the SDK's Node.js.

```bash
emsdk_env
cmake --preset wasm-release
cmake --build --preset wasm-release
ctest --preset wasm-release
```

### Test coverage

Line and branch coverage of the core library comes from an instrumented WebAssembly build of the tests (gcov format, read with the `llvm-cov` that comes with the Emscripten SDK). MSVC has no equivalent, so this is how coverage is measured on Windows too.

```bash
cmake --preset wasm-coverage
cmake --build --preset wasm-coverage
python tools/coverage.py --run --details
```

`--run` clears old counters and runs the tests; `--details` lists every uncovered line and untaken branch. To build only some test files while working on them, configure with, for example, `-DKINETICS_TEST_GLOBS="tests/main.cpp;tests/test_fit.cpp"`.

On Windows, `emsdk_env` is `emsdk_env.bat` in the SDK folder. Ninja comes with Visual Studio's CMake tools, or install it separately. The result is three files in `out/build/wasm-release`: `index.html`, `index.js` and `index.wasm` (about 2.2 MB in total; the example data and fonts are embedded). Serve that folder from any static web server, for example:

```bash
python -m http.server 8765 --directory out/build/wasm-release
```

Then open <http://localhost:8765>. Browsers will not load WebAssembly from a `file://` URL, so it must be served.

**GitHub Pages.** Every push to `main` builds the web version with the same Emscripten version, runs the core tests under Node.js, and publishes the page at <https://efedo.github.io/kinetics/> ([.github/workflows/pages.yml](.github/workflows/pages.yml)). It can also be run by hand from the Actions tab.

**Differences in the browser.**
- **Files:** files are opened with the browser's file picker. Saved tables and reports are downloaded; each time a report is written, the whole report file collected so far is downloaded again. Nothing but the preferences is kept after the page closes. Preferences are stored in the browser's local storage.
- **Clipboard:** "Paste data" asks the browser for clipboard access. Ctrl+V inside a cell pastes text copied in the app, or text from the clipboard once access has been granted.
- **Shortcuts:** F5, Ctrl+N, Ctrl+O and Ctrl+S go to the app rather than the browser. Some Alt shortcuts may be taken by the browser while a text field is being edited, for example Alt+D in Chrome and Edge.
- **Quit:** there is no Quit item; close the tab.
- **URL parameters:** these act like the desktop command line. For example, `index.html?example=michaelis-menten&fit&tab=graph&plot=2` opens the Michaelis–Menten example, fits it and shows the Lineweaver–Burk plot.

### Continuous integration

Every push to `main` and every pull request is built and tested by [.github/workflows/ci.yml](.github/workflows/ci.yml). The badges at the top of this page show the latest result on `main`: green when it passed, red when it failed.

| Job | What it does |
|---|---|
| Linux (GCC) | builds the program and the tests with the `x64-release` preset, and runs the tests |
| Windows (MSVC) | the same, in the Visual Studio developer environment |
| macOS (Apple Clang) | the same |
| Core tests with sanitizers | builds the core library and its tests with the `core-only` preset under AddressSanitizer and UndefinedBehaviorSanitizer, and runs the tests |

The web build and its tests run in the GitHub Pages workflow, shown by the *web build* badge. A newer push to the same branch cancels a check still running. In a private copy of the repository the macOS job is skipped, because macOS minutes cost ten times as much there.

## Project layout

```
CMakeLists.txt, CMakePresets.json   build (cmake/Dependencies.cmake fetches SDL3, ImGui, ImPlot)
.github/workflows/      continuous integration (ci.yml), and the web build and GitHub Pages (pages.yml)
source/remake/core/     fitting library, no GUI dependencies
  models                the 24 equations: values, derivatives (analytic, or from autodiff for version 4's), inverses, bounds
  fit, linalg           Marquardt-Levenberg and Gauss-Newton with bounds, fixed parameters, weights and covariance
  guess, lsq            automatic initial estimates
  stats                 t and F probabilities, linear regression with lack of fit, runs and sign tests
  analysis              one complete analysis: validation, fit, statistics, derived quantities, interpretation
                        text, and the comparison of rival equations
  batch                 fitting every run of an imported file
  plots                 the 10 plot transforms and the fitted curve in plot coordinates
  import                spreadsheet, MPA and two-column table files; runs saved as a spreadsheet
  project               saved analyses (.kinetics files)
  examples              the example data: what each file holds and how to open it
  report                SHORT / MEDIUM / LONG reports
  settings              kinetics.ini
source/remake/app/      SDL3 + Dear ImGui application (main loop, panels, dialogs, help text)
source/remake/classic/  the classic interface: an emulated text-mode PC and BGI graphics,
                        and the original program ported onto it (edit, cd, file, view)
  platform              what differs between desktop and browser: file dialogs, downloads,
                        clipboard, stored preferences
web/shell.html          the page that hosts the WebAssembly build
tests/                  core library tests (check.hpp harness, one file per module)
tools/coverage.py       line and branch coverage summary for the core library
tools/make_examples.py  the simulated example data
tools/make_icon.py      the program icon, the favicon and the social preview
examples/               example data files, in the groups of File > Open example
docs/                   screenshots, and the repository's social preview
```

## Validation against published analyses

`tests/test_validation.cpp` refits published datasets and compares the results with the published numbers, to the precision they were printed with.

| Dataset | Equation | Result |
|---|---|---|
| Puromycin, treated and untreated (Treloar 1974; Bates & Watts 1988, the standard non-linear regression example) | Michaelis–Menten | Vmax, Km, their standard errors and the residual SD match to every printed digit, with both fitting methods. |
| NIST StRD non-linear "Misra1d" (y = b1·b2·x / (1 + b2·x), so Vmax = b1 and Km = 1/b2; the data reach only 23% of Km) | Michaelis–Menten | From the program's own estimates and from NIST's two starting points, Marquardt–Levenberg matches every certified value (Vmax, Km, their SDs, the residual SS and SD) to all 11 digits; Gauss–Newton, which stops sooner, to about 9. |
| NIST StRD "NoInt1" and "NoInt2" | Linear regression through the origin | Slope, its SD and the residual SD match the certified values to 12 significant digits. |
| NIST StRD "Norris" | Linear regression | The intercept, slope, their SDs, the residual SD, R² and the ANOVA match the certified values to 9 digits or better. |
| Bell, Smith & Storey 2014, *PeerJ* 2:e634: GAPDH from hibernating ground squirrels (Storey lab, which used this program) | Arrhenius | Long-torpor enzyme: fitting each preparation in the paper's supplementary data gives a mean Ea of 53.99 kJ/mol; the paper reports 54 ± 2. |

- **Bell et al. controls.** For the euthermic-control GAPDH, the paper's Ea of 28 ± 2 kJ/mol can't be reproduced from its own supplementary rates: any straightforward fit gives about 33.6. The test checks only that the fits agree with an independent calculation.
- **Citing papers.** The original paper (Brooks 1992) has about 220 citing papers. The open-access ones, and those whose full text could be read, report only the fitted parameters (Km, I50 and so on, as mean ± SEM), with the curves shown in figures. None prints the raw data in a table, so none could be re-run except Bell et al., whose raw rates are in a supplementary spreadsheet.

## Changes from v3.51

**Defects fixed.** These 12 were found by reading the v3.51 source.

| # | Fix |
|---|---|
| 1 | Analysing all runs no longer skips every other run when reports use sequential numbering. Report numbering has its own counter. |
| 2 | Every fit uses its own data's velocity range, including a single run fitted from a file. |
| 3 | "Starting # for numbering" is used. |
| 4 | The slope is tested against 0 (what v3.51 computed) and against 1 (what its message said), and both are reported. The regression F test and, with replicated X, the lack-of-fit F test are also shown. |
| 5 | Marquardt–Levenberg stops on a relative change in χ² or a negligible step, and has an iteration limit (200 by default). |
| 6 | Gauss–Newton clamps the correct parameter at its bound. |
| 7, 8 | Preferences are a text file; no `FILE*` pointers are stored or reused. |
| 9 | Labels are built per equation, never by editing string literals. |
| 10 | Memory is managed by standard containers. |
| 11 | The Arrhenius initial estimate is a straight-line fit of log10(v) against 1/T. v3.51 took logarithms of data that were already log10(v). |
| 12 | Menu and help wording corrected; unused declarations dropped. |

**Other defects found while porting.**
- The Arrhenius derivative used 2.3036 instead of ln 10, and the gas constant differed between routines.
- Gauss–Newton reported the line-search count of its last iteration as "# of iterations".
- The Hill and log-log plot extrapolations transformed the intercept twice.
- The runs test gave wrong probabilities for some sequences (n choose r with r > n was not 0).
- Two distinct X values with replicates used an arbitrary residual mean square of 1e5.
- Linear regression flagged "> 2 S.D." residuals using a stale SD from the last non-linear fit.
- The derivatives substituted a tiny X for X ≤ 0 for every equation, which distorted Arrhenius fits below 0 °C.

**Defects found by the test suite.** Each now has a regression test.
- When a parameter reached one of its bounds, both fitting methods clamped the whole step, so a fit could stop short of the true constrained minimum. A Hill fit with h ≥ 1 on data that want h < 1 is an example. v3.51 clamped the same way. Now a parameter at a bound is held there while the others keep moving.
- The normal equations are now scaled to a unit diagonal before solving, as in Marquardt's own formulation. Without this, parameters in very different units, such as Km = 10⁻⁴ M with Vmax = 10⁴, looked singular.
- A perfect fit (residual SD 0) flagged every point as beyond 2 SD, as v3.51 did.
- A slope or intercept of exactly 0 with an SD of 0 was reported as significant, because 0/0 was treated as an infinite t.
- The Arrhenius standard curve returned a temperature below absolute zero for rates above log10(A).
- Smaller cases:
  - a matrix inverse that overflowed was reported as valid
  - a huge column count or run number in a spreadsheet file overflowed
  - automatic estimates for empty data ignored the parameter bounds

**Deliberate changes.**
- *Linear regression with replicated X values:* the standard deviations and the t and F tests use the ordinary residual mean square (df = n − 2), as NIST's certified values and statistics packages do. When X values were repeated, v3.51 used the deviations-from-regression mean square instead: the scatter of the group means about the line, df = groups − 2, after Sokal & Rohlf. That gives different SDs, about 1.4% larger for the NIST Norris data. The lack-of-fit F test, which compares that scatter with the scatter within groups, is still reported.
- *Precision and constants:* calculations are in double precision. Temperatures use 273.15 K, and R = 1.98720 cal mol⁻¹ K⁻¹. The log10(A) bounds allow negative values. Gauss–Newton tests convergence for each parameter.
- *Estimates and fixed parameters:*
  - A fixed v0 is the *mean* velocity at [A] = 0 or [I] = 0.
  - The automatic estimate for the non-linear I50 equation accounts for its (1 − 2·vmin/v0) factor.
  - Any parameter except the Arrhenius ones and the linear slope can be fixed.
  - Bounds are editable.
- *Data and files:*
  - There is no 50-point limit, and the limits of 20 MPA datasets and 30 velocities are gone.
  - In spreadsheet files, treating every negative value as missing can be switched off, so that only −1 counts as missing.
- *Reports:*
  - SHORT and MEDIUM list only the equation's parameters (plus Ea in kJ/mol for Arrhenius). With the enzyme's concentration (or the assays' [S] and Km) given, all three add the derived quantities (kcat, kcat/Km, Ki, or the activation parameters); without them, they are as v3.51 wrote them. Version 4's equations always add theirs, and reports of runs fitted together give each point's second concentration.
  - LONG adds the convergence message and iteration count.
  - Reports go to files with normal line endings instead of LPT1. Form feeds are replaced by a separator line.
- *Interface:*
  - The DOS file browser is replaced by native dialogs, and `DATE.DAT` by the system date.
  - Automatic preview is replaced by stepping through the results of all runs.
  - The fit's iteration history is shown.

**Not ported.** These routines in v3.51 were never called by the program:
- Runge–Kutta integration
- the cubic and quadratic solvers
- the non-linear system solver and numerical derivative matrix
- the random number generator
- the Tukey and Dunnett table readers (`qtable.dat` / `qptable.dat`)

## AI assistance

This re-implementation was built with substantial help from an AI model, **Claude Opus 5.5** by Anthropic, working in Claude Code. Eric Fedosejevs directed the work and made the decisions on scope, design and the interface.

Claude:
- read the original v3.51 source and listed the defects it found;
- migrated the code from 16-bit Borland C++ to C++20 with SDL3, Dear ImGui and ImPlot, fixing those defects on the way;
- built the interface, including the dark and light themes, the program icon and the toolbar icons, and added the WebAssembly build;
- built the classic interface: the emulated PC and the port of the original screens onto it;
- wrote the test suite in [`tests/`](tests/), which covers every line of the core library, and the coverage tooling; searched the papers citing the original for data to re-run, and validated the fits against published analyses; fixed the defects the tests found;
- did the testing: running the tests natively and under Node.js, rendering every screen, and driving the web build in a headless browser.

From 6 November to 15 December 2026, Eric directed the work in **116 prompts on 19 days, 2,316 words in all**, with 14 screenshots attached to show what needed changing. Most were short: the median prompt is 7 words, and 49 were five words or fewer, such as "Commit and publish"; the longest, lists of changes, ran to about 250 words. These counts come from the Claude Code session logs. They count the prompts as typed, not the one pasted CI log (329 words) or the messages the app adds by itself.

The fitting code is checked against known values in the tests. Even so, AI-written code can contain mistakes that the tests miss, so check results that matter against another method.

## License

Kinetics is released under the [MIT License](LICENSE). The original *SB's Kinetics Program* 3.51 is copyright Steve Brooks. The font data in [`source/remake/classic/fonts/`](source/remake/classic/fonts/) is VileR's, under CC BY-SA 4.0.
