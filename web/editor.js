// SDL's fill-document window hides earlier body children. Add the HTML
// controls after SDL has attached the canvas. All analysis stays in App.
Module.installTableView = function (models) {
  const byId = id => document.getElementById(id);
  document.body.append(byId("sheet-template").content.cloneNode(true));
  const entry = byId("table-view"), dialog = byId("sheet");
  // SDL normally consumes Tab. Let it keep Tab within the grid and offer
  // a first keyboard stop on the native form before entering the canvas.
  let firstTab = true;
  Module.canvas.addEventListener("pointerdown", () => { firstTab = false; });
  Module.canvas.addEventListener("keydown", e => {
    if (entry.hidden) return;
    if ((firstTab && e.key === "Tab") || (e.altKey && e.shiftKey && e.code === "KeyT")) {
      e.preventDefault();
      e.stopPropagation();
      entry.focus();
    }
    firstTab = false;
  });
  const data = byId("pairs"), equation = byId("equation");
  const fit = byId("fit-sheet"), copy = byId("copy-sheet"), report = byId("write-sheet");
  const results = byId("sheet-results"), back = byId("close-sheet"), saveCSV = byId("export-sheet");
  const announce = text => { byId("sheet-status").textContent = text; };
  for (const m of models) equation.add(new Option(m.name, m.letter));
  const runs = byId("sheet-runs"), levels = byId("sheet-levels"), add = byId("new-run");
  const fitAll = byId("fit-all"), apply = byId("apply-sheet"), save = byId("save-project");
  const settings = ["enzyme", "substrate", "km", "time"];
  let original, current, confirmAction;
  function fields() {
    const values = {levels: Array.from(levels.querySelectorAll("input"), el => el.value)};
    for (const key of settings) values[key] = byId("sheet-" + key).value;
    values.time = Number(values.time);
    return values;
  }

  function table(id, columns, rows) {
    const t = byId(id);
    t.replaceChildren(t.caption);
    const header = t.createTHead().insertRow();
    for (const column of columns) {
      const th = document.createElement("th");
      th.scope = "col";
      th.textContent = column;
      header.append(th);
    }
    const body = t.createTBody();
    for (const values of rows) {
      const tr = body.insertRow();
      values.forEach((value, i) => {
        const cell = document.createElement(i ? "td" : "th");
        if (!i) cell.scope = "row";
        cell.textContent = value;
        tr.append(cell);
      });
    }
  }

  // Jump to the last (interval or residual) column with End on a phone.
  for (const region of dialog.querySelectorAll(".scroll")) {
    region.addEventListener("keydown", e => {
      if (e.ctrlKey || e.altKey || e.shiftKey || region.scrollWidth <= region.clientWidth) return;
      if (e.key !== "Home" && e.key !== "End") return;
      e.preventDefault();
      region.scrollLeft = e.key === "Home" ? 0 : region.scrollWidth;
    });
  }

  // Whether the draft has the selected run's complete pairs, in any order, and
  // its level, as App::citation() asks of the run itself.
  function published() {
    const pairs = text => text.split("\n").map(line => line.trim().split(/[\s,;]+/))
      .filter(cells => cells.length > 1 && cells.slice(0, 2).every(cell => cell && isFinite(cell)))
      .map(cells => Number(cells[0]) + " " + Number(cells[1])).sort().join("\n");
    const level = text => text.trim() === "" ? "" : Number(text);
    const input = byId("level-" + original.index);
    return pairs(data.value) === pairs(original.data) &&
      (!input || level(input.value) === level(original.runs[original.index].level));
  }

  function render(sheet) {
    current = sheet;
    const cited = !!original.citation && published();
    byId("sheet-source").hidden = !cited;
    data.setAttribute("aria-describedby", (cited ? "sheet-source " : "") + "pairs-hint axes");
    confirmAction = sheet.few ? sheet.action : null;
    fit.textContent = confirmAction === "fit" ? "Fit anyway" : "Fit";
    fitAll.textContent = confirmAction === "all" ? "Fit all anyway" : "Fit all";
    runs.disabled = add.disabled = save.disabled = !!Module.tableDraft;
    apply.disabled = !Module.tableDraft;
    const model = models[equation.selectedIndex];
    levels.querySelectorAll("label").forEach((label, i) => {
      label.textContent = (original.levelName || model.level || "Level") + " — " + original.runs[i].name;
    });
    byId("axes").textContent = "Columns for " + model.name + " are " + model.axes;
    back.textContent = Module.tableDraft ? "Discard edits and return" : "Return to graph";
    copy.disabled = saveCSV.disabled = results.hidden = !sheet.tsv;
    report.disabled = !sheet.tsv || !!sheet.reportProblem;
    if (!sheet.tsv) {
      announce(sheet.message || "Enter data and choose Fit.");
      return;
    }
    const verdict = byId("verdict");
    verdict.replaceChildren();
    for (const line of sheet.verdict) {
      const li = document.createElement("li");
      li.textContent = line;
      verdict.append(li);
    }
    table("parameters", ["Parameter", "Value", "SD", "Unit", "95% interval"], sheet.parameters);
    table("observations", sheet.headings, sheet.points);
    announce([sheet.summary, sheet.verdict[0], sheet.reportProblem, sheet.unsaved ? "Unsaved analysis." : ""]
      .filter(Boolean).join(" "));
  }

  function load(sheet) {
    original = sheet;
    Module.tableDraft = false;
    byId("sheet-run").textContent = sheet.run;
    // The publication the run's data are from, with the link it ends in.
    // render() shows it while the data are the published ones.
    const source = byId("sheet-source"), url = sheet.citationLink;
    source.textContent = "Source: " + sheet.citation.slice(0, sheet.citation.length - url.length);
    if (url) {
      const link = document.createElement("a");
      link.href = link.textContent = url;
      link.target = "_blank";
      link.rel = "noopener";
      link.style.color = "inherit";
      source.append(link);
    }
    data.value = sheet.data;
    equation.value = sheet.model;
    runs.replaceChildren();
    levels.replaceChildren();
    sheet.runs.forEach((r, i) => {
      runs.add(new Option(r.name + " — " + r.status, String(i)));
      const div = document.createElement("div");
      const label = document.createElement("label"), input = document.createElement("input");
      input.id = label.htmlFor = "level-" + i;
      input.inputMode = "decimal";
      input.value = r.level;
      div.append(label, input);
      levels.append(div);
    });
    runs.selectedIndex = sheet.index;
    for (const key of settings) byId("sheet-" + key).value = sheet[key];
    render(sheet);
  }

  function edit() {
    Module.tableDraft = data.value !== original.data || equation.value !== original.model ||
      settings.some(key => byId("sheet-" + key).value !== original[key]) ||
      fields().levels.some((level, i) => level !== original.runs[i].level);
    render(Module.tableDraft ? {message: "Choose Fit, Fit all or Apply edits to keep your changes."} : original);
  }
  data.addEventListener("input", edit);
  equation.addEventListener("change", edit);
  byId("sheet-settings").addEventListener("input", edit);
  runs.onchange = () => { load(Module.selectSheetRun(runs.selectedIndex)); data.focus(); };
  add.onclick = () => { load(Module.selectSheetRun(-1)); data.focus(); };
  save.onclick = () => {
    const sheet = Module.saveSheet();
    load(sheet);
    announce(sheet.message || "Saved analysis. Check your downloads.");
  };
  function submit(action) {
    const sheet = Module.submitSheet(data.value, equation.value, action === confirmAction, action, fields());
    if (sheet.runs) {
      load(sheet);
      if (action === "apply") announce("Edits applied. Fit to update results.");
    } else {
      sheet.action = action;
      render(sheet);
    }
  }
  dialog.querySelector("form").addEventListener("submit", e => {
    e.preventDefault();
    submit("fit");
  });
  fitAll.onclick = () => submit("all");
  apply.onclick = () => submit("apply");

  copy.onclick = async () => {
    const sheet = current;
    try {
      await navigator.clipboard.writeText(sheet.tsv);
      if (current === sheet) announce("Results copied to the clipboard.");
    } catch {
      announce("Could not copy results. Select the table text to copy it, or choose Write report.");
    }
  };
  report.onclick = () => announce(Module.writeSheetReport());
  saveCSV.onclick = () => announce(Module.exportSheetResults());
  entry.onclick = () => {
    Module.cancelTablePaste();
    Module.cancelFileRead();
    // Filled before it opens, as opening moves the focus, whose description
    // is then read out; the status is announced once it is there to be heard.
    load(Module.readSheet());
    dialog.showModal();
    announce(byId("sheet-status").textContent);
    dialog.scrollTop = 0;
    data.focus();
  };
  back.onclick = () => dialog.close();
  dialog.oncancel = e => {
    if (Module.tableDraft) {
      e.preventDefault();
      announce("Choose Fit to use your edits or Discard edits and return to leave them out.");
    }
  };
  dialog.onclose = () => {
    Module.tableDraft = false;
    firstTab = true;
    Module.canvas.focus();
  };
  // Keep native typing, paste, keyboard navigation and scrolling out of SDL.
  for (const element of [dialog, entry]) {
    for (const name of ["keydown", "keypress", "wheel", "paste"])
      element.addEventListener(name, e => e.stopPropagation());
    // The shortcut started in SDL. Release its modifiers there too or
    // scrolling the canvas afterwards can be interpreted as Shift+wheel.
    element.addEventListener("keyup", e => {
      if (!["Alt", "Shift", "Control", "Meta"].includes(e.key)) e.stopPropagation();
    });
  }
};
