# Example data

Every example is in **File > Open example**, in the groups below, and opens with the equation and settings to try; then press Fit (F5). Holding the mouse over one in the menu says what it shows. On the command line, or in the web address, `--example <name>` (`?example=<name>`) opens one.

The simulated data have random errors of 1 to 2% of the highest value unless it says otherwise, so a fit gives back the constants quoted to within their standard deviations. `tools/make_examples.py` writes most of the files, with a fixed random seed, and `tests/test_examples.cpp` fits them all.

## Substrate saturation

| Example | Name | What it is |
|---|---|---|
| [Michaelis-Menten](substrate/michaelis_menten.csv) | `michaelis-menten` | Ten points, simulated. The place to start. |
| [kcat: a wild type and two mutants](substrate/mutants.kinetics) | `kcat` | Three runs fitted one by one, with units and [E]t 0.01 µM for kcat and kcat/Km. Mutant A binds its substrate weakly; mutant B turns it over slowly. Simulated: Km 20, 160 and 22 µM; kcat 50, 45 and 2.5 per second. A saved analysis. |
| [Puromycin, treated and untreated (measured)](substrate/puromycin.csv) | `puromycin` | Two runs of duplicates, the standard example of Bates & Watts. Their fits: Km 0.0641 and 0.0477 ppm, Vmax 212.7 and 160.3. [Source](#sources-of-the-measured-data) |
| [Replicates with weights](substrate/replicates.csv) | `weights` | Four replicates at each [S], whose errors grow with v, fitted with weights 1/Y² (Fitting options). Simulated: Km 8, Vmax 50, errors of 8%. |
| [Hill: four runs of an allosteric enzyme](substrate/hill_runs.csv) | `hill-runs` | A run in each column, as a spreadsheet saves them; run 3 misses a value. Simulated. |
| [Substrate inhibition](substrate/substrate_inhibition.csv) | `substrate-inhibition` | Rates that peak and fall at high [S]. Simulated: Km 2, Ksi 12, Vmax 10. |

## Activators

| Example | Name | What it is |
|---|---|---|
| [Cooperative activator](activators/activator.csv) | `activator` | Some activity without activator, then an S-shaped rise. Simulated: Ka 4, h 2, Vmax 12, v0 2. |
| [Activator without cooperativity](activators/activator_h1.csv) | `activator-h1` | For the activator equation with h = 1; with h > 0, the test finds no difference from 1. Simulated: Ka 4, Vmax 12, v0 2. |

## Inhibitors

| Example | Name | What it is |
|---|---|---|
| [I50, and Ki from it](inhibitors/linear.csv) | `linear-inhibition` | Linear inhibition, with the assays' [S] 10 and Km 5 for Ki (Cheng-Prusoff). Simulated: I50 6, v0 10, so a competitive inhibitor's Ki is 2. |
| [Steep inhibition curve](inhibitors/nonlinear_i50.csv) | `nonlinear-inhibition` | Steeper than the linear equation allows. Simulated: I50 4, h 1.8, vmin 1.5, v0 20. |
| [Partial inhibition](inhibitors/partial.csv) | `partial-inhibition` | The rate levels off well above zero, so K50 (the mid-point) describes it better than I50. Simulated: K50 4, h 1.5, vmin 8, v0 20. |
| [Tight-binding inhibitor](inhibitors/tight_binding.csv) | `tight-binding` | [I] near [E]t, which is 40 in the units of [I]. Simulated: Ki,app 3, v0 10. |

## Kinds of inhibition

| Example | Name | What it is |
|---|---|---|
| [Competitive](inhibition_kinds/competitive.csv) | `competitive` | Runs at four [I], opened with mixed inhibition: Compare equations, under the graph, finds the kind. Simulated: Km 2, Kic 3, Vmax 10. |
| [Uncompetitive](inhibition_kinds/uncompetitive.csv) | `uncompetitive` | Runs at four [I], opened with mixed inhibition: Compare equations, under the graph, finds the kind. Simulated: Km 2, Kiu 4, Vmax 10. |
| [Noncompetitive](inhibition_kinds/noncompetitive.csv) | `noncompetitive` | Runs at four [I], opened with mixed inhibition: Compare equations, under the graph, finds the kind. Simulated: Km 2, Ki 5, Vmax 10. |
| [Mixed](inhibition_kinds/mixed.csv) | `mixed` | Runs at four [I]. Simulated: Km 2, Kic 3, Kiu 9, Vmax 10. |

## Two substrates

| Example | Name | What it is |
|---|---|---|
| [Sequential](two_substrates/sequential.csv) | `sequential` | Runs at four [B]; the double-reciprocal lines meet left of the axis. Simulated: KiA 3, KmA 1.5, KmB 3, Vmax 10. |
| [Ping-pong](two_substrates/ping_pong.csv) | `ping-pong` | Runs at four [B], opened with the sequential equation: Compare equations finds that ping-pong is enough. Its double-reciprocal lines are parallel. Simulated: KmA 1.5, KmB 3, Vmax 10. |

## pH and temperature

| Example | Name | What it is |
|---|---|---|
| [pH profile: a bell](ph_temperature/ph_bell.csv) | `ph-bell` | Two ionisations. Simulated: pKa 5.8 and 8.6, Vmax 10. |
| [pH profile: acid limb](ph_temperature/ph_acid_limb.csv) | `ph-acid-limb` | Activity rises to a plateau, as chymotrypsin's kcat does. Simulated: pKa 6.9, Vmax 10. |
| [pH profile: alkaline limb](ph_temperature/ph_alkaline_limb.csv) | `ph-alkaline-limb` | Activity falls from a plateau. Simulated: pKa 8.8, Vmax 10. |
| [Arrhenius, with activation parameters](ph_temperature/arrhenius.csv) | `arrhenius` | log10(v) from 5 to 40 °C, with [E]t 0.01 for the activation entropy and free energy. Simulated: Ea 12 kcal/mol, log10(A) 9. |
| [Arrhenius: ground squirrel GAPDH (measured)](ph_temperature/gapdh_arrhenius.csv) | `gapdh` | Five muscle preparations from animals in torpor. The paper's Ea is 54 ± 2 kJ/mol; these five average 54.0. [Source](#sources-of-the-measured-data) |

## Time courses

| Example | Name | What it is |
|---|---|---|
| [Time-dependent inactivation](time_courses/inactivation.csv) | `inactivation` | Activity left over time at five [I]. Simulated: kinact 0.25, KI 6, A0 100. |
| [Progress curves](time_courses/progress_curves.csv) | `progress` | Product over time from three starting [S], with each curve's initial rate. Simulated: Km 4, Vmax 1.5. |

## Straight lines

| Example | Name | What it is |
|---|---|---|
| [Standard curve: read off an unknown](straight_lines/standard_curve.csv) | `standard-curve` | A protein assay's standards in duplicate; the Calculate box reads the amount for an absorbance of 0.4 off the line (about 11). Simulated: intercept 0.05, slope 0.032. |
| [Linear regression: NIST Norris (measured)](straight_lines/norris.csv) | `norris` | Calibration of ozone monitors, a NIST reference dataset. Certified: intercept -0.262323, slope 1.002117. [Source](#sources-of-the-measured-data) |

## Fits that need a second look

| Example | Name | What it is |
|---|---|---|
| [Every [S] below Km](second_look/low_substrate.csv) | `low-substrate` | The curve never bends enough to fix Km and Vmax, and the verdict says which points would help. Simulated: Km 15, Vmax 30. |
| [One wrong point](second_look/outlier.csv) | `outlier` | Point 8 was entered wrong; its residual shows it in amber. Simulated: Km 2.5, Vmax 12. |
| [The wrong equation](second_look/wrong_equation.csv) | `wrong-equation` | An S-shaped curve opened with Michaelis-Menten: the residuals show a pattern, and Compare equations finds the Hill equation. Simulated: Km 4, h 2.5, Vmax 12. |

## File formats

| Example | Name | What it is |
|---|---|---|
| [Runs in rows](file_formats/runs_in_rows.csv) | `runs-in-rows` | The four Hill runs with a run in each row, which the Runs tab chooses. |
| [Version 3.51's spreadsheet print file](file_formats/spreadsheet_runs.txt) | `print-file` | The four Hill runs in the format the DOS program read. |
| [MPA plate file, in the classic interface](file_formats/mpa_plate.txt) | `plate` | Two inhibition datasets from a plate reader's program, which the classic interface reads: it opens there, with the plate's eight [I] in the table. Calculate > automatic preview (Alt+W) fits each dataset; Ctrl+F12 comes back here. |

## Sources of the measured data

The program shows these too: in the example's tooltip in the menu, and as **Source** above the data table once it is open. A saved analysis keeps the source. It is shown while a run's data are the published ones, in any order.

- **Puromycin:** M. A. Treloar, "Effects of puromycin on galactosyltransferase of Golgi membranes", MSc thesis, University of Toronto, 1974, as printed in D. M. Bates and D. G. Watts, *Nonlinear Regression Analysis and Its Applications*, Wiley, 1988, appendix A1.3, [doi:10.1002/9780470316757](https://doi.org/10.1002/9780470316757).
- **Ground squirrel GAPDH:** R. A. V. Bell, J. C. Smith and K. B. Storey, "Purification and properties of glyceraldehyde-3-phosphate dehydrogenase from the skeletal muscle of the hibernating ground squirrel, *Ictidomys tridecemlineatus*", *PeerJ* 2:e634, 2014, [doi:10.7717/peerj.634](https://doi.org/10.7717/peerj.634), supplementary Data S1, published under the Creative Commons Attribution licence (CC BY). The file holds the base-10 logarithms of the published rates.
- **Norris:** J. Norris, NIST, "Calibration of Ozone Monitors", in the NIST Statistical Reference Datasets: [Norris](https://www.itl.nist.gov/div898/strd/lls/data/Norris.shtml).
