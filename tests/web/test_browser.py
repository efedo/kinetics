"""Regression tests for a built web page. Run with python tests/web/test_browser.py."""

import csv
from functools import partial
from io import StringIO
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
import re
from threading import Thread
import unittest

from playwright.sync_api import expect, sync_playwright


SITE = Path(__file__).resolve().parents[2] / "out/build/wasm-release"

# Where the canvas's controls are at 390 x 844 CSS pixels, in the default
# style. The canvas embeds its own fonts, so these are the same everywhere.
DATA_TAB = (33, 48)
NEXT_RUN = (206, 114)
PASTE_ICON = (270, 114)
CELL_X1, CELL_Y1, CELL_Y2 = (105, 195), (230, 195), (230, 220)
FIRST_USE = (313, 401)  # of the competitive example, scrolled to the bottom
TRY_EXAMPLE, SHOW_AT_STARTUP = (89, 538), (39, 586)  # on Getting started


class Handler(SimpleHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_GET(self):
        if self.path.split("?")[0] not in ("/index.html", "/index.js", "/index.wasm", "/editor.js"):
            self.send_error(404)
            return
        super().do_GET()


class BrowserTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = ThreadingHTTPServer(("127.0.0.1", 0), partial(Handler, directory=str(SITE)))
        cls.addClassCleanup(cls.server.server_close)
        cls.addClassCleanup(cls.server.shutdown)
        Thread(target=cls.server.serve_forever, daemon=True).start()
        cls.base = f"http://127.0.0.1:{cls.server.server_port}/index.html"
        pw = sync_playwright().start()
        cls.addClassCleanup(pw.stop)
        cls.browser = pw.chromium.launch(executable_path=os.environ.get("KINETICS_BROWSER"),
                                         args=["--enable-unsafe-swiftshader"])
        cls.addClassCleanup(cls.browser.close)

    def setUp(self):
        ctx = self.browser.new_context(permissions=["clipboard-read", "clipboard-write"])
        self.addCleanup(ctx.close)
        self.page = ctx.new_page()
        self.page.set_default_timeout(8000)
        self.errors = []
        self.page.on("pageerror", lambda e: self.errors.append(str(e)))

    def tearDown(self):
        self.assertFalse(self.errors)

    def ready(self, start=False):
        """Waits for the program, and closes Getting started, which it opens
        with no data, unless `start`."""
        self.page.wait_for_selector("#status", state="hidden")
        self.page.locator("#canvas").focus()
        self.frames()
        self.frames()
        if not start and "example=" not in self.page.url:
            self.page.keyboard.press("Escape")
            self.frames()
            self.frames()

    def frames(self):
        self.page.evaluate("() => new Promise(r => requestAnimationFrame(() => requestAnimationFrame(() => r())))")

    def key_download(self, key):
        with self.page.expect_download() as download:
            self.page.keyboard.press(key)
        self.assertIsNone(download.value.failure())
        return download.value.suggested_filename, download.value.path().read_text(encoding="utf-8")

    def test_invalid_weighting_shows_a_diagnostic(self):
        self.page.goto(self.base + "?example=michaelis-menten&fit&weights=unknown")
        expect(self.page.locator("#status")).to_contain_text("Invalid --weights", timeout=15000)
        expect(self.page.locator("#status")).to_be_visible()

    def test_example_sets_the_equation_and_announces_the_point_to_check(self):
        self.page.goto(self.base + "?model=k&example=outlier&fit")
        self.ready()
        self.page.get_by_role("button", name="Table view").click()
        expect(self.page.locator("#equation")).to_have_value("a")
        expect(self.page.locator("#verdict li").first).to_contain_text("Check point 8 against the original record")
        expect(self.page.locator("#sheet-status")).to_contain_text("Check point 8")

    def test_report_after_reload(self):
        self.page.goto(self.base + "?example=michaelis-menten&fit&tab=report")
        self.ready()
        name, first = self.key_download("Alt+p")
        self.assertEqual(name, "results.txt")
        self.assertIn("Km", first)
        self.assertIn("Vmax", first)
        _, both = self.key_download("Alt+p")
        self.assertGreater(both.count("Vmax"), first.count("Vmax"))
        self.page.reload()
        self.ready()
        name, second = self.key_download("Alt+p")
        self.assertEqual(name, "results.txt")
        self.assertEqual(second, first)
        prefs = self.page.evaluate("localStorage.getItem('kinetics:kinetics.ini')")
        self.assertIn("report.file = results.txt", prefs)
        self.assertNotIn("/downloads/", prefs)

    def test_file_reads_are_bound_to_the_latest_open(self):
        page = self.page
        # Keep interception active between one-shot expect_file_chooser calls.
        # Otherwise headless Chromium can process Ctrl+O and cancel the picker
        # before Playwright has re-enabled interception.
        choosers = []
        page.on("filechooser", lambda chooser: choosers.append(chooser))
        page.add_init_script("""window.fileReads = [];
          const original = File.prototype.arrayBuffer;
          File.prototype.arrayBuffer = function() {
            return new Promise((resolve, reject) => fileReads.push(ok =>
              ok ? original.call(this).then(resolve, reject) : reject(new Error('read failed'))));
          };""")
        page.goto(self.base)
        self.ready(start=True)  # Ctrl+O works over Getting started

        def choose(i):
            with page.expect_file_chooser() as chooser:
                page.keyboard.press("Control+o")
            text = f"Kinetics analysis\nequation=k\nrun=chosen-{i}\n1,1\n2,{i}\n3,5\n4,7\n"
            chooser.value.set_files({"name": "sample.kinetics", "mimeType": "text/plain", "buffer": text.encode()})
            page.wait_for_function("n => fileReads.length === n", arg=i)
            self.frames()

        choose(1)
        choose(2)
        page.evaluate("fileReads[1](true)")
        page.wait_for_function("() => Module.readSheet().run.includes('chosen-2')")
        page.evaluate("fileReads[0](true)")
        for _ in range(4):
            self.frames()
        self.assertIn("chosen-2", page.evaluate("Module.readSheet().run"))
        choose(3)
        page.evaluate("fileReads[2](false)")
        page.wait_for_function("() => Module.readSheet().message.includes('Could not read')")
        self.assertIn("chosen-2", page.evaluate("Module.readSheet().run"))
        with page.expect_file_chooser() as chooser:
            page.keyboard.press("Control+o")
        chooser.value.element.dispatch_event("cancel")
        expect(page.locator('input[type=file]')).to_have_count(0)
        self.frames()
        choose(4)
        page.get_by_role("button", name="Table view").click()
        page.evaluate("fileReads[3](true)")
        self.frames()
        self.assertIn("chosen-2", page.evaluate("Module.readSheet().run"))
        expect(page.locator('input[type=file]')).to_have_count(0)
        self.assertEqual(len(choosers), 5)

    def test_multi_run_table_view(self):
        page = self.page
        page.set_viewport_size({"width": 390, "height": 844})
        page.goto(self.base + "?example=kcat&analyse-all")
        self.ready()
        page.get_by_role("button", name="Table view").click()
        run = page.get_by_role("combobox", name="Run", exact=True)
        run.select_option("1")
        expect(page.locator("#sheet-run")).to_contain_text("Run 2")
        page.get_by_role("combobox", name="Equation").select_option("k")
        page.get_by_role("button", name="Fit", exact=True).click()
        report = page.get_by_role("button", name="Write report")
        expect(report).to_be_disabled()
        page.get_by_role("button", name="Fit all", exact=True).focus()
        page.keyboard.press("Enter")
        expect(report).to_be_enabled()
        with page.expect_download() as download:
            report.click()
        self.assertGreaterEqual(download.value.path().read_text().count("RESULTS of"), 2)
        page.get_by_text("Levels and assay settings").click()
        page.get_by_label("Enzyme [E]t").fill("0.002")
        page.get_by_label("Rate per").select_option("1")
        page.get_by_role("button", name="Apply edits").click()
        with page.expect_download() as download:
            page.get_by_role("button", name="Save analysis").click()
        saved = download.value.path().read_text()
        self.assertIn("enzyme = 0.002", saved)
        self.assertIn("rate time = second", saved)
        self.assertGreaterEqual(saved.count("run = "), 2)
        self.assertTrue(page.locator("#sheet").evaluate("el => el.scrollWidth === el.clientWidth"))

    def test_table_joint_levels(self):
        page = self.page
        page.goto(self.base + "?example=competitive&fit")
        self.ready()
        page.get_by_role("button", name="Table view").click()
        page.get_by_text("Levels and assay settings").click()
        level = page.locator("#level-1")
        level.fill("-1")
        page.get_by_role("button", name="Fit all", exact=True).click()
        expect(page.get_by_role("status")).to_contain_text("nonnegative")
        level.fill("2")
        page.get_by_role("button", name="Fit all", exact=True).click()
        expect(page.get_by_role("status")).to_contain_text("24 points")
        expect(page.get_by_role("button", name="Write report")).to_be_enabled()

    def test_fit_confirmation_does_not_commit_draft(self):
        page = self.page
        page.goto(self.base + "?example=kcat&analyse-all")
        self.ready()
        page.get_by_role("button", name="Table view").click()
        before = page.evaluate("Module.readSheet()")
        pairs = page.get_by_role("textbox", name="Data pairs")
        page.get_by_role("combobox", name="Equation").select_option("k")
        pairs.fill("oops\t1000\n1\t2\n2\t4\n3\t6\n4\t8")
        page.get_by_role("button", name="Fit", exact=True).click()
        expect(page.get_by_role("status")).to_contain_text("row 1")
        self.assertEqual(before, page.evaluate("Module.readSheet()"))
        # A valid table with a singular regression must also leave the fit untouched.
        pairs.fill("1\t2\n1\t4\n1\t6\n1\t8")
        page.get_by_role("button", name="Fit", exact=True).click()
        self.assertEqual(before, page.evaluate("Module.readSheet()"))
        pairs.fill("1\t2\n2\t4\n3\t6")
        page.get_by_role("button", name="Fit", exact=True).click()
        expect(page.get_by_role("button", name="Fit anyway")).to_be_visible()
        self.assertTrue(page.evaluate("Module.tableDraft"))
        self.assertEqual(before, page.evaluate("Module.readSheet()"))
        page.get_by_role("button", name="Discard edits and return").click()
        self.assertEqual(before, page.evaluate("Module.readSheet()"))
        page.get_by_role("button", name="Table view").click()
        page.get_by_role("combobox", name="Equation").select_option("k")
        pairs.fill("1\t2\n2\t4\n3\t6")
        page.get_by_role("button", name="Fit", exact=True).click()
        page.get_by_role("button", name="Fit anyway").click()
        expect(page.get_by_role("status")).to_contain_text("3 points")
        self.assertFalse(page.evaluate("Module.tableDraft"))

    def test_phone_view_shares_canvas_results(self):
        page = self.page
        page.set_viewport_size({"width": 390, "height": 844})
        page.goto(self.base + "?example=competitive&fit")
        self.ready()
        page.keyboard.press("Alt+Shift+t")
        page.keyboard.press("Enter")
        dialog = page.get_by_role("dialog", name="Kinetics table view")
        expect(dialog).to_be_visible()
        expect(dialog.get_by_role("status")).to_contain_text("24 points")
        expect(dialog.get_by_role("row", name="Kiu")).to_contain_text("At limit")
        expect(dialog.get_by_role("table", name="Plot data").get_by_role("row")).to_have_count(25)
        self.assertIn('heading "Fit verdict"', dialog.aria_snapshot())
        self.assertTrue(dialog.evaluate("el => el.scrollWidth === el.clientWidth"))
        for _ in range(7):
            page.keyboard.press("Tab")
        region = dialog.get_by_role("region", name="Estimates and intervals")
        expect(region).to_be_focused()
        page.keyboard.press("End")
        expect(dialog.get_by_role("columnheader", name="95% interval")).to_be_in_viewport()
        page.keyboard.press("Escape")
        expect(page.locator("#canvas")).to_be_focused()
        # Scroll to the bottom and tap the first Use button.
        page.mouse.move(42, 680)
        page.mouse.wheel(0, 1600)
        self.frames()
        page.mouse.click(*FIRST_USE)
        self.frames()
        page.get_by_role("button", name="Table view").click()
        expect(dialog.get_by_role("combobox", name="Equation")).to_have_value("m")
        expect(dialog.get_by_role("row", name="Kiu")).to_have_count(0)
        expect(dialog.get_by_role("status")).to_contain_text("24 points")

    def test_canvas_paste_waits_for_the_current_clipboard(self):
        page = self.page
        page.set_viewport_size({"width": 390, "height": 844})
        # Control the asynchronous reads, including a refusal and a late
        # reply after moving to another field. Never use the system clipboard.
        page.add_init_script("""
            window.clip = "";
            navigator.clipboard.writeText = async s => { window.clip = s; };
            navigator.clipboard.readText = () => new Promise((resolve, reject) => {
                window.answer = ok => {
                    delete window.answer;
                    if (ok) resolve(window.clip); else reject(new Error("denied"));
                };
            });
        """)
        page.goto(self.base + "?example=michaelis-menten")
        self.ready()

        def cell(at):
            page.mouse.click(*at)
            self.frames()
            page.keyboard.press("Control+a")
            self.frames()

        def paste(value, ok=True, move=False):
            page.evaluate("value => window.clip = value", value)
            page.keyboard.press("Control+v")
            page.wait_for_function("() => !!window.answer")
            if move:
                cell(CELL_Y2)
            page.evaluate("ok => window.answer(ok)", ok)
            self.frames()
            self.frames()

        cell(CELL_X1)
        page.keyboard.press("Control+c")
        page.wait_for_function("() => window.clip === '0.5'")
        cell(CELL_Y1)
        paste("127.25")
        cell(CELL_Y2)
        paste("99", ok=False)
        cell(CELL_Y1)
        paste("88", move=True)
        page.keyboard.press("Enter")
        self.frames()
        page.get_by_role("button", name="Table view").click()
        rows = page.get_by_role("textbox", name="Data pairs").input_value().splitlines()
        self.assertEqual(rows[:2], ["0.5\t127.25", "1\t2.7949"])

    def test_late_table_clipboard_replies_are_discarded(self):
        page = self.page
        page.set_viewport_size({"width": 390, "height": 844})
        page.add_init_script("""
            window.reads = [];
            navigator.clipboard.readText = () => new Promise((resolve, reject) => {
                window.reads.push({resolve, reject});
            });
        """)
        page.goto(self.base)
        self.ready()

        def request():
            n = page.evaluate("reads.length")
            page.mouse.click(*PASTE_ICON, delay=100)
            page.wait_for_function("n => reads.length > n", arg=n)
            self.frames()
            return n

        def deliver(i, value):
            page.evaluate("([i, v]) => v ? reads[i].resolve(v) : reads[i].reject()", [i, value])
            self.frames()
            self.frames()

        old = "1\t3\n2\t5\n3\t7\n"
        new = "1\t10\n2\t20\n3\t30\n"
        i = request()
        page.keyboard.press("Control+n")
        self.frames()
        deliver(i, old)
        self.assertEqual(page.evaluate("Module.readSheet().data"), "")

        first, denied, latest = request(), request(), request()
        deliver(latest, new)
        self.assertEqual(page.evaluate("Module.readSheet().data"), new)
        deliver(first, old)
        deliver(denied, None)
        self.assertEqual(page.evaluate("Module.readSheet().data"), new)
        self.assertEqual(page.evaluate("Module.readSheet().message"), "")

        i = request()
        page.evaluate("s => Module.fitSheet(s, 'a', true)", old)
        deliver(i, new)
        self.assertEqual(page.evaluate("Module.readSheet().data"), old)

        page.goto(self.base + "?example=kcat")
        self.ready()
        page.mouse.move(*DATA_TAB)
        self.frames()
        page.mouse.click(*DATA_TAB, delay=140)
        for _ in range(5):
            self.frames()
        i = request()
        run = page.evaluate("Module.readSheet().run")
        page.mouse.click(*NEXT_RUN, delay=140)
        page.wait_for_function("s => Module.readSheet().run !== s", arg=run)
        target = page.evaluate("Module.readSheet().data")
        deliver(i, old)
        self.assertEqual(page.evaluate("Module.readSheet().data"), target)

        i = request()
        page.get_by_role("button", name="Table view").click()
        page.get_by_role("textbox", name="Data pairs").fill(new)
        deliver(i, new)
        self.assertEqual(page.evaluate("Module.readSheet().data"), target)
        self.assertEqual(page.evaluate("Module.readSheet().message"), "")

    def test_canvas_paste_data_still_imports_two_columns(self):
        page = self.page
        page.set_viewport_size({"width": 390, "height": 844})
        page.goto(self.base)
        self.ready()
        page.evaluate("() => navigator.clipboard.writeText('1\\t3\\n2\\t5\\n3\\t7')")
        page.mouse.click(*PASTE_ICON)
        page.wait_for_function("() => Module.readSheet().data.startsWith('1\\t3')")
        page.get_by_role("button", name="Table view").click()
        expect(page.get_by_role("textbox", name="Data pairs")).to_have_value("1\t3\n2\t5\n3\t7\n")

    def test_table_view_marks_quantities_derived_from_a_capped_vmax(self):
        page = self.page
        page.set_viewport_size({"width": 390, "height": 844})
        path = Path(__file__).resolve().parents[2] / "examples/substrate/mutants.kinetics"
        data = path.read_text(encoding="utf-8").replace(
            "parameter = Vmax; fixed = 0; value = 0; min = 1e-06; max = 1e+06", "parameter = Vmax; max = 25")
        page.goto(self.base)
        self.ready()
        page.evaluate("s => navigator.clipboard.writeText(s)", data)
        page.mouse.click(*PASTE_ICON, delay=100)
        page.wait_for_function("() => Module.readSheet().tsv")
        page.get_by_role("button", name="Table view").click()
        table = page.get_by_role("table", name="Parameter estimates")
        expect(table.get_by_role("row").filter(has_text="kcat (derived)")).to_contain_text(
            "Input at limit. No reliable interval.")
        expect(table.get_by_role("row").filter(has_text="Km (derived)")).to_contain_text(
            "Input at limit. No reliable interval.")

    def test_table_view_reports_the_weighted_values_used_for_flags(self):
        page = self.page
        page.goto(self.base + "?example=weights&fit")
        self.ready()
        page.get_by_role("button", name="Table view").click()
        table = page.get_by_role("table", name="Plot data")
        expect(table.get_by_role("columnheader", name="Weighted residual")).to_be_visible()
        for point, value, flag in [(4, 2.27755, "Yes"), (21, -1.08027, "No")]:
            cells = table.get_by_role("row").nth(point).get_by_role("cell").all_text_contents()
            self.assertAlmostEqual(float(cells[-2]), value, places=5)
            self.assertEqual(cells[-1], flag)

    def test_full_precision_results_download(self):
        page = self.page
        page.goto(self.base + "?example=michaelis-menten&fit")
        self.ready()
        page.get_by_role("button", name="Table view").click()
        page.get_by_role("button", name="Copy results").click()
        expect(page.get_by_role("status")).to_contain_text("copied")
        copied = page.evaluate("navigator.clipboard.readText()")
        page.get_by_role("button", name="Export CSV").focus()
        name, contents = self.key_download("Enter")
        self.assertEqual(name, "fit-results.csv")
        rows = list(csv.reader(StringIO(contents)))
        self.assertEqual(rows, list(csv.reader(StringIO(copied), delimiter="\t")))
        km = next(row for row in rows if row and row[0] == "Km")
        self.assertAlmostEqual(float(km[1]), 2.71376106597407, places=10)
        self.assertLess(float(km[5]), float(km[1]))
        self.assertGreater(float(km[6]), float(km[1]))
        self.assertIn(["Fit status", "Converged"], rows)
        self.assertIn(["Weighting", "none"], rows)

    def test_getting_started(self):
        page = self.page
        page.set_viewport_size({"width": 390, "height": 844})
        page.add_init_script("""window.reads = 0;
          navigator.clipboard.readText = async () => { ++window.reads; return "1\\t3\\n2\\t5\\n3\\t7"; };""")
        page.goto(self.base)
        self.ready(start=True)

        def click(at):
            page.mouse.click(*at, delay=60)
            for _ in range(3):
                self.frames()

        # A click beside it only closes it; the next one reaches the window.
        click(PASTE_ICON)
        self.assertEqual(page.evaluate("reads"), 0)
        self.assertEqual(page.evaluate("Module.readSheet().data"), "")
        click(PASTE_ICON)
        self.assertEqual(page.evaluate("reads"), 1)
        page.wait_for_function("() => Module.readSheet().data.startsWith('1\\t3')")
        # It opens the next time too, with an example to try...
        page.reload()
        self.ready(start=True)
        click(TRY_EXAMPLE)
        page.wait_for_function("() => Module.readSheet().data.startsWith('0.5\\t')")
        # ...until it is switched off.
        page.reload()
        self.ready(start=True)
        click(SHOW_AT_STARTUP)
        prefs = page.evaluate("localStorage.getItem('kinetics:kinetics.ini')")
        self.assertRegex(prefs, r"view\.gettingStarted = (0|false)")
        page.reload()
        self.ready(start=True)
        click(PASTE_ICON)
        self.assertEqual(page.evaluate("reads"), 1)

    def test_table_view_cites_published_data(self):
        page = self.page
        page.set_viewport_size({"width": 390, "height": 844})
        page.goto(self.base + "?example=puromycin")
        self.ready()
        page.get_by_role("button", name="Table view").click()
        source = page.locator("#sheet-source")
        text = page.get_by_role("textbox", name="Data pairs")
        expect(source).to_contain_text("Source: Treloar MA (1974)")
        expect(source.get_by_role("link")).to_have_attribute("href", "https://doi.org/10.1002/9780470316757")
        expect(text).to_have_accessible_description(re.compile("^Source: Treloar"))
        # Values of one's own are not the published ones, from the first edit.
        published = text.input_value()
        text.fill("1\t3\n2\t5\n3\t7\n4\t8")
        expect(source).to_be_hidden()
        expect(text).not_to_have_accessible_description(re.compile("Treloar"))
        rows = published.strip().split("\n")
        text.fill("\n".join(reversed(rows)))  # the same data in another order
        expect(source).to_be_visible()
        text.fill(published)
        expect(source).to_be_visible()
        # Nor is another level.
        page.locator("#sheet-settings summary").click()
        page.locator("#level-0").fill("50")
        expect(source).to_be_hidden()
        page.locator("#level-0").fill("")
        expect(source).to_be_visible()
        text.fill("1\t3\n2\t5\n3\t7\n4\t8")
        page.get_by_role("button", name="Fit", exact=True).click()
        expect(source).to_be_hidden()
        # A long one, as a file may have, wraps.
        page.keyboard.press("Escape")
        page.evaluate("""() => { const read = Module.readSheet;
          const url = 'https://example.org/' + 'x'.repeat(400);
          Module.readSheet = () => ({...read(), citation: url, citationLink: url}); }""")
        page.get_by_role("button", name="Table view").click()
        expect(source).to_be_visible()
        self.assertTrue(page.get_by_role("dialog").evaluate("el => el.scrollWidth === el.clientWidth"))

    def test_classic_toggle(self):
        page = self.page
        page.goto(self.base + "?example=michaelis-menten")
        self.ready()
        page.keyboard.press("Control+F12")
        expect(page.get_by_role("button", name="Table view")).to_be_hidden()
        page.keyboard.press("Control+F12")
        expect(page.get_by_role("button", name="Table view")).to_be_visible()

    def test_classic_mouse(self):
        # The classic screen is 80 x 25 cells, 4:3 and as wide as this page,
        # with a bar of one more row under it, and centred.
        def click(column, row):
            width, height = 390, 844
            line = width * 0.75 / 25
            page.mouse.click((column - 0.5) * width / 80, height / 2 + (row - 13.5) * line, delay=40)
            self.frames()

        page = self.page
        page.set_viewport_size({"width": 390, "height": 844})
        page.goto(self.base + "?example=michaelis-menten")
        self.ready()
        page.keyboard.press("Control+F12")
        expect(page.get_by_role("button", name="Table view")).to_be_hidden()
        click(21, 1)  # EDIT
        click(20, 4)  # edit equation Type
        click(30, 17)  # k. Linear regression
        click(30, 13)  # VARIABLE
        click(65, 26)  # the bar's Modern interface button
        expect(page.get_by_role("button", name="Table view")).to_be_visible()
        page.get_by_role("button", name="Table view").click()
        expect(page.get_by_role("combobox", name="Equation")).to_have_value("k")

    def test_keyboard_paste_fit_copy_and_report(self):
        page = self.page
        page.goto(self.base)
        self.ready(start=True)
        page.keyboard.press("Tab")
        entry = page.get_by_role("button", name="Table view")
        expect(entry).to_be_focused()
        page.keyboard.press("Enter")
        text = page.get_by_role("textbox", name="Data pairs")
        expect(text).to_be_focused()
        data = "X\tY\n1\t3\n2\t5\n3\t7\n4\t9\n5\t11\n6\t13"
        page.evaluate("s => navigator.clipboard.writeText(s)", data)
        page.keyboard.press("Control+v")
        expect(text).to_have_value(data)
        page.keyboard.press("Tab")
        equation = page.get_by_role("combobox", name="Equation")
        expect(equation).to_be_focused()
        page.keyboard.press("Home")
        for _ in range(10):
            page.keyboard.press("ArrowDown")  # equation k, linear regression
        expect(equation).to_have_value("k")
        page.keyboard.press("Tab")
        expect(page.get_by_role("button", name="Fit", exact=True)).to_be_focused()
        page.keyboard.press("Enter")
        expect(page.get_by_role("status")).to_contain_text("6 points")
        params = page.get_by_role("table", name="Parameter estimates")
        expect(params.get_by_role("row", name="Slope")).to_contain_text("2")
        expect(params.get_by_role("row", name="Intercept")).to_contain_text("1")
        expect(params.get_by_role("columnheader", name="95% interval")).to_be_visible()
        expect(page.get_by_role("table", name="Plot data").get_by_role("row")).to_have_count(7)
        page.keyboard.press("Tab")
        expect(page.get_by_role("button", name="Copy results")).to_be_focused()
        page.keyboard.press("Enter")
        expect(page.get_by_role("status")).to_contain_text("copied")
        copied = page.evaluate("navigator.clipboard.readText()")
        self.assertIn("Slope\t2\t0", copied)
        self.assertIn("6\t6\t13\t13\t0", copied)
        page.keyboard.press("Tab")
        expect(page.get_by_role("button", name="Write report")).to_be_focused()
        name, report = self.key_download("Enter")
        self.assertEqual(name, "results.txt")
        self.assertIn("SLOPE", report.upper())
        text.fill("1,5\n2,3?\n3,8")
        page.get_by_role("button", name="Fit", exact=True).click()
        expect(page.get_by_role("status")).to_contain_text("row 2")
        expect(page.get_by_role("button", name="Copy results")).to_be_disabled()
        expect(params).to_be_hidden()
        page.keyboard.press("Escape")
        expect(page.get_by_role("dialog")).to_be_visible()
        page.get_by_role("button", name="Discard edits and return").click()
        expect(page.locator("#canvas")).to_be_focused()
        page.get_by_role("button", name="Table view").click()
        expect(params).to_be_visible()
        expect(text).to_have_value("1\t3\n2\t5\n3\t7\n4\t9\n5\t11\n6\t13\n")


if __name__ == "__main__":
    unittest.main(verbosity=2)
