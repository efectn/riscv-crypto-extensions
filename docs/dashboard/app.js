(() => {
  let historyData = null;
  let selectedRunIndex = -1;
  let activeSuite = "all";
  let searchQuery = "";
  let speedupChart = null;
  let cyclesChart = null;
  let trendChart = null;
  let lastTrendMode = null;
  let renderToken = 0;
  let runMenuOpen = false;
  let runOptionItems = [];

  const chartColors = { crypto: "#527968", reference: "#858f84" };

  if (typeof Chart === "function" && Chart.defaults) {
    const theme = getComputedStyle(document.body);
    Chart.defaults.font.family = theme.fontFamily;
    Chart.defaults.color = theme.getPropertyValue("--muted").trim();
    Chart.defaults.borderColor = theme.getPropertyValue("--grid").trim();
    Chart.defaults.animation = false;
    Chart.defaults.locale = "en-US";
  }

  const fmtInt = (n) => (n == null ? "—" : Number(n).toLocaleString("en-US"));
  const fmtSp = (s) => (s == null ? "—" : `${Number(s).toFixed(2)}×`);
  const fmtDec = (n, digits = 3) => (n == null ? "—" : Number(n).toFixed(digits));
  const escapeHtml = (value) => String(value).replace(/[&<>"']/g, (char) =>
    ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[char]
  );
  const runLink = (run) => /^https:\/\//i.test(run.run_url || "") ? run.run_url : null;
  const fmtDate = (iso) => {
    if (!iso) return "—";
    const d = new Date(iso);
    return isNaN(d.getTime()) ? iso : d.toISOString().slice(0, 16).replace("T", " ") + " UTC";
  };
  const isMicroSuite = (suite) => suite?.kind === "microbenchmark";
  const isSynthSuite = (suite) => suite?.kind === "synthesis";

  function getOrderedSuiteIds(run) {
    return Object.keys(run.suites || {}).sort(
      (a, b) => (run.suites[a].order ?? 99) - (run.suites[b].order ?? 99)
    );
  }

  function getScopeSuiteIds(run) {
    if (activeSuite !== "all") return [activeSuite];
    const ordered = getOrderedSuiteIds(run);
    const comparison = ordered.filter((sid) => !isMicroSuite(run.suites[sid]) && !isSynthSuite(run.suites[sid]));
    return comparison.length ? comparison : ordered;
  }

  function getScopeKind(run) {
    const ids = getScopeSuiteIds(run);
    if (ids.length > 0 && ids.every((sid) => isSynthSuite(run.suites?.[sid]))) return "synthesis";
    if (ids.length > 0 && ids.every((sid) => isMicroSuite(run.suites?.[sid]))) return "microbenchmark";
    return "comparison";
  }

  function getRowsForScope(run) {
    const out = [];
    const suiteIds = getScopeSuiteIds(run);
    const q = searchQuery.trim().toLowerCase();
    for (const sid of suiteIds) {
      const s = run.suites?.[sid];
      if (!s) continue;
      const kind = isSynthSuite(s) ? "synthesis" : isMicroSuite(s) ? "microbenchmark" : "comparison";
      for (const r of s.rows || []) {
        const key = `${sid}:${r.id}`;
        const sizeField = kind === "microbenchmark" ? r.crypto_ops : kind === "synthesis" ? r.target : r.bytes;
        if (q && !`${s.label} ${r.name} ${sizeField ?? ""}`.toLowerCase().includes(q)) {
          continue;
        }
        out.push({
          ...r, suiteId: sid, suiteLabel: s.label, suiteKind: kind,
          key, comparisonId: s.comparison_id,
        });
      }
    }
    return out;
  }

  function comparableRow(run, row) {
    const suite = run.suites?.[row.suiteId];
    if (!row.comparisonId || suite?.comparison_id !== row.comparisonId) return null;
    if (row.suiteKind === "synthesis") {
      return suite.rows.find((candidate) => candidate.id === row.id) || null;
    }
    if (row.suiteKind === "microbenchmark") {
      return suite.rows.find((candidate) => candidate.id === row.id && candidate.crypto_ops === row.crypto_ops) || null;
    }
    return suite.rows.find((candidate) => candidate.id === row.id && candidate.bytes === row.bytes) || null;
  }

  function geomean(vals) {
    const valid = vals.filter((v) => typeof v === "number" && v > 0);
    if (!valid.length) return null;
    const sumLog = valid.reduce((acc, v) => acc + Math.log(v), 0);
    return Math.exp(sumLog / valid.length);
  }

  function mean(vals) {
    const valid = vals.filter((v) => typeof v === "number" && Number.isFinite(v));
    if (!valid.length) return null;
    return valid.reduce((acc, v) => acc + v, 0) / valid.length;
  }

  function getSelectedRun() {
    if (!historyData?.runs?.length) return null;
    const idx = selectedRunIndex >= 0 && selectedRunIndex < historyData.runs.length
      ? selectedRunIndex
      : historyData.runs.length - 1;
    return historyData.runs[idx];
  }

  function isLatestRun() {
    return Boolean(historyData?.runs?.length) && selectedRunIndex === historyData.runs.length - 1;
  }

  function setRunMenuOpen(open) {
    if (open && (!historyData?.runs || historyData.runs.length <= 1)) return;
    runMenuOpen = Boolean(open);
    const box = document.getElementById("run-select");
    const wrap = document.getElementById("run-select-wrap");
    const menu = document.getElementById("run-menu");
    if (box) box.setAttribute?.("aria-expanded", String(runMenuOpen));
    wrap?.classList?.toggle("is-open", runMenuOpen);
    if (menu) menu.hidden = !runMenuOpen;
  }

  function populateRunSelector(runs) {
    const menu = document.getElementById("run-menu");
    const wrap = document.getElementById("run-select-wrap");
    menu.innerHTML = "";
    runOptionItems = [];
    for (let i = runs.length - 1; i >= 0; i--) {
      const r = runs[i];
      const sha = r.short_sha || (r.commit ? r.commit.slice(0, 7) : `#${i + 1}`);
      const dateStr = (r.timestamp || "").slice(0, 10);
      const msg = (r.commit_msg || "").split("\n")[0].trim();
      const opt = document.createElement("button");
      opt.type = "button";
      opt.className = `run-option${i === selectedRunIndex ? " active" : ""}`;
      opt.setAttribute?.("role", "option");
      opt.setAttribute?.("aria-selected", String(i === selectedRunIndex));
      opt.value = String(i);
      const badge = i === runs.length - 1 ? `<span class="run-opt-badge">Latest</span>` : "";
      const msgHtml = msg ? `<span class="run-opt-msg">${escapeHtml(msg)}</span>` : "";
      opt.innerHTML = `
        <span class="run-opt-top">
          <span class="run-opt-sha">${escapeHtml(sha)}</span>
          ${badge}
          <span class="run-opt-date">${escapeHtml(dateStr)}</span>
        </span>
        ${msgHtml}`;
      if (r.commit_msg) opt.title = r.commit_msg;
      opt.addEventListener("click", () => {
        setRunMenuOpen(false);
        selectRunByIndex(i);
      });
      menu.appendChild(opt);
      runOptionItems.push({ index: i, el: opt });
    }
    wrap?.classList?.toggle("is-disabled", runs.length <= 1);
    setRunMenuOpen(false);
  }

  function setLoading(active, label = "Loading…", progress = 15) {
    const main = document.getElementById("dashboard-main");
    const overlay = document.getElementById("loading-overlay");
    const statusText = document.getElementById("loading-status-text");
    const progressEl = document.getElementById("loading-progress");
    if (main) main.ariaBusy = String(active);
    if (overlay) overlay.style.display = active ? "flex" : "none";
    if (statusText && active) statusText.textContent = label;
    if (progressEl && active) progressEl.style.width = `${progress}%`;
  }

  function renderHeader(selected) {
    const latest = isLatestRun();
    const sha = selected.short_sha || (selected.commit ? selected.commit.slice(0, 7) : "—");
    const box = document.getElementById("run-select");
    const wrap = document.getElementById("run-select-wrap");
    const shaEl = document.getElementById("run-trigger-sha");
    const tagEl = document.getElementById("run-trigger-tag");
    if (box) box.title = selected.commit_msg || "";
    if (shaEl) shaEl.textContent = sha;
    if (tagEl) tagEl.textContent = latest ? "Latest" : (selected.branch || "Historical");
    wrap?.classList?.toggle("is-historical", !latest);
    for (const item of runOptionItems) {
      const active = item.index === selectedRunIndex;
      item.el.classList?.toggle("active", active);
      item.el.setAttribute?.("aria-selected", String(active));
    }
    document.getElementById("meta-date").textContent = `Updated ${fmtDate(selected.timestamp)}`;
    const link = document.getElementById("meta-run-link");
    const url = runLink(selected);
    if (url) {
      link.href = url;
      link.style.display = "inline-block";
    } else {
      link.style.display = "none";
    }
  }

  function renderTabs(latest) {
    const container = document.getElementById("suite-tabs");
    container.innerHTML = "";
    const items = [{ id: "all", label: "All Suites" }].concat(
      getOrderedSuiteIds(latest).map((sid) => ({ id: sid, label: latest.suites[sid].label }))
    );
    let selectedButton = null;
    for (const item of items) {
      const btn = document.createElement("button");
      btn.className = `tab-btn${item.id === activeSuite ? " active" : ""}`;
      btn.type = "button";
      btn.ariaPressed = String(item.id === activeSuite);
      btn.textContent = item.label;
      if (item.id === activeSuite) selectedButton = btn;
      btn.addEventListener("click", () => {
        selectedButton.classList.remove("active");
        selectedButton.ariaPressed = "false";
        btn.classList.add("active");
        btn.ariaPressed = "true";
        selectedButton = btn;
        activeSuite = item.id;
        renderAll();
      });
      container.appendChild(btn);
    }
  }

  function renderKPIs(runs, latestRows, kind) {
    const latest = runs[runs.length - 1];
    if (kind === "synthesis") {
      const coproc = latestRows.find((r) => r.name === "crypto_coprocessor");
      const targetName = latestRows[0]?.target || latest.suites[activeSuite]?.comparison?.target || "FPGA";
      const fmaxVal = coproc ? coproc.fmax_mhz : mean(latestRows.map((r) => r.fmax_mhz));
      let minFmax = null;
      for (const r of latestRows) {
        if (r.fmax_mhz != null && (!minFmax || r.fmax_mhz < minFmax.fmax_mhz)) minFmax = r;
      }
      document.getElementById("kpi-geomean-label").textContent = coproc ? "Coprocessor Est. Fmax" : "Mean Est. Fmax";
      document.getElementById("kpi-geomean").textContent = fmaxVal != null ? `${fmtDec(fmaxVal, 1)} MHz` : "—";
      document.getElementById("kpi-geomean-sub").textContent = `${targetName} · ABC9 pre-P&R`;
      document.getElementById("kpi-max-label").textContent = coproc ? "Coprocessor LUTs / FFs" : "Slowest module";
      document.getElementById("kpi-max").textContent = coproc
        ? `${fmtInt(coproc.luts)} / ${fmtInt(coproc.ffs)}`
        : (minFmax ? `${fmtDec(minFmax.fmax_mhz, 1)} MHz` : "—");
      document.getElementById("kpi-max-sub").textContent = minFmax
        ? `Critical: ${minFmax.name} (${fmtDec(minFmax.fmax_mhz, 1)} MHz)`
        : "—";
      document.getElementById("kpi-passed-label").textContent = "Synthesized modules";
      document.getElementById("kpi-passed").textContent = `${latestRows.length} / ${latestRows.length}`;
    } else if (kind === "microbenchmark") {
      const avgCpi = mean(latestRows.map((r) => r.cpi));
      let bestRow = null;
      for (const r of latestRows) {
        if (r.cycles_per_crypto != null && (!bestRow || r.cycles_per_crypto < bestRow.cycles_per_crypto)) {
          bestRow = r;
        }
      }
      const passed = latestRows.filter((r) => r.status === "PASS").length;
      document.getElementById("kpi-geomean-label").textContent = "Mean CPI";
      document.getElementById("kpi-geomean").textContent = fmtDec(avgCpi, 3);
      document.getElementById("kpi-geomean-sub").textContent =
        latest.suites[activeSuite]?.label || "Instruction Streams";
      document.getElementById("kpi-max-label").textContent = "Best cycles / crypto";
      document.getElementById("kpi-max").textContent = bestRow ? fmtDec(bestRow.cycles_per_crypto, 3) : "—";
      document.getElementById("kpi-max-sub").textContent = bestRow ? bestRow.name : "—";
      document.getElementById("kpi-passed-label").textContent = "Passing streams";
      document.getElementById("kpi-passed").textContent = `${passed} / ${latestRows.length}`;
    } else {
      const sps = latestRows.map((r) => r.speedup).filter((v) => v != null && v > 0);
      const gm = geomean(sps);
      let maxRow = null;
      for (const r of latestRows) {
        if (r.speedup != null && (!maxRow || r.speedup > maxRow.speedup)) maxRow = r;
      }
      const passed = latestRows.filter(
        (r) => r.ref_status === "PASS" && r.crypto_status === "PASS"
      ).length;
      document.getElementById("kpi-geomean-label").textContent = "Geometric mean speedup";
      document.getElementById("kpi-geomean").textContent = fmtSp(gm);
      document.getElementById("kpi-geomean-sub").textContent =
        activeSuite === "all" ? "Across comparison workloads" : latest.suites[activeSuite]?.label || "";
      document.getElementById("kpi-max-label").textContent = "Peak speedup";
      document.getElementById("kpi-max").textContent = maxRow ? fmtSp(maxRow.speedup) : "—";
      document.getElementById("kpi-max-sub").textContent = maxRow
        ? `${maxRow.name}${maxRow.bytes ? ` (${maxRow.bytes} B)` : ""}`
        : "—";
      document.getElementById("kpi-passed-label").textContent = "Passing workloads";
      document.getElementById("kpi-passed").textContent = `${passed} / ${latestRows.length}`;
    }

    const viewingLatest = isLatestRun();
    const suiteCount = Object.keys(latest.suites || {}).length;
    document.getElementById("kpi-suites-sub").textContent =
      `${suiteCount} ${suiteCount === 1 ? "suite" : "suites"} in ${viewingLatest ? "latest" : "selected"} run`;
    document.getElementById("kpi-history").textContent = fmtInt(Math.min(runs.length, 5));
    document.getElementById("kpi-history-sub").textContent = viewingLatest
      ? (runs.length > 5 ? `Of ${runs.length} runs on this branch` : "On this branch")
      : (runs.length > 5 ? `Of ${runs.length} runs up to ${latest.short_sha}` : `Up to ${latest.short_sha}`);

    const rawLink = document.getElementById("raw-log-link");
    const log = latest.suites[activeSuite]?.raw_log;
    if (log === `logs/${activeSuite}.log` && activeSuite !== "all") {
      rawLink.href = log;
      rawLink.style.display = "inline-block";
    } else {
      rawLink.style.display = "none";
    }
  }

  function renderBarCharts(rows, kind) {
    const micro = kind === "microbenchmark";
    const synth = kind === "synthesis";
    document.getElementById("speedup-chart-title").textContent =
      synth ? "Estimated Fmax (MHz)" : micro ? "CPI and cycles per crypto" : "Workload speedup";
    document.getElementById("speedup-chart-hint").textContent =
      synth ? "Higher is better · Yosys ABC9 pre-P&R estimate" : micro ? "Lower is better · CV-X-IF latency & throughput" : "Reference cycles ÷ crypto cycles";
    document.getElementById("cycles-chart-title").textContent =
      synth ? "LUTs and FFs by module" : micro ? "Total stream cycles" : "Reference and crypto cycles";

    if (typeof Chart !== "function") return;
    const capped = rows.slice(0, 32);
    const labels = capped.map((r) =>
      synth || micro
        ? r.name
        : `${activeSuite === "all" ? `${r.suiteId.split("-")[0]}: ` : ""}${r.name}${r.bytes ? ` (${r.bytes}B)` : ""}`
    );

    if (speedupChart) speedupChart.destroy();
    speedupChart = new Chart(document.getElementById("speedup-chart"), {
      type: "bar",
      data: {
        labels,
        datasets: synth
          ? [{
              label: "Est. Fmax (MHz)",
              data: capped.map((r) => r.fmax_mhz ?? 0),
              backgroundColor: chartColors.crypto,
              borderRadius: 2,
            }]
          : micro
          ? [
              {
                label: "CPI",
                data: capped.map((r) => r.cpi ?? 0),
                backgroundColor: chartColors.reference,
                borderRadius: 2,
              },
              {
                label: "Cycles / crypto",
                data: capped.map((r) => r.cycles_per_crypto ?? null),
                backgroundColor: chartColors.crypto,
                borderRadius: 2,
              },
            ]
          : [{
              label: "Speedup (×)",
              data: capped.map((r) => r.speedup ?? 0),
              backgroundColor: chartColors.crypto,
              borderRadius: 2,
            }],
      },
      options: {
        responsive: true,
        maintainAspectRatio: false,
        plugins: {
          legend: { display: micro },
          tooltip: {
            callbacks: {
              label: (ctx) => synth
                ? `Est. Fmax: ${ctx.parsed.y.toFixed(1)} MHz`
                : micro
                ? `${ctx.dataset.label}: ${ctx.parsed.y.toFixed(3)}`
                : `Speedup: ${ctx.parsed.y.toFixed(2)}×`,
            },
          },
        },
        scales: {
          x: { ticks: { maxRotation: 45, font: { size: 11 } }, grid: { display: false } },
          y: { beginAtZero: true },
        },
      },
    });

    const useLog = document.getElementById("log-scale-toggle").checked;
    if (cyclesChart) cyclesChart.destroy();
    cyclesChart = new Chart(document.getElementById("cycles-chart"), {
      type: "bar",
      data: {
        labels,
        datasets: synth
          ? [
              {
                label: "LUTs",
                data: capped.map((r) => r.luts),
                backgroundColor: chartColors.crypto,
                borderRadius: 2,
              },
              {
                label: "FFs",
                data: capped.map((r) => r.ffs),
                backgroundColor: chartColors.reference,
                borderRadius: 2,
              },
            ]
          : micro
          ? [{
              label: "Cycles",
              data: capped.map((r) => r.cycles),
              backgroundColor: chartColors.crypto,
              borderRadius: 2,
            }]
          : [
              {
                label: "Reference Cycles",
                data: capped.map((r) => r.ref_cycles),
                backgroundColor: chartColors.reference,
                borderRadius: 2,
              },
              {
                label: "Crypto Cycles",
                data: capped.map((r) => r.crypto_cycles),
                backgroundColor: chartColors.crypto,
                borderRadius: 2,
              },
            ],
      },
      options: {
        responsive: true,
        maintainAspectRatio: false,
        plugins: { legend: { display: !micro } },
        scales: {
          x: { ticks: { maxRotation: 45, font: { size: 11 } }, grid: { display: false } },
          y: { type: useLog ? "logarithmic" : "linear" },
        },
      },
    });
  }

  function syncTrendMetricOptions(kind) {
    if (lastTrendMode === kind) return;
    lastTrendMode = kind;
    const metricSel = document.getElementById("trend-metric-select");
    metricSel.innerHTML = "";
    const opts = kind === "synthesis"
      ? [
          { value: "fmax_mhz", label: "Est. Fmax (MHz)" },
          { value: "luts", label: "LUTs" },
          { value: "ffs", label: "FFs" },
          { value: "brams", label: "BRAM" },
          { value: "delay_ns", label: "Delay (ns)" },
          { value: "depth", label: "Logic Depth" },
        ]
      : kind === "microbenchmark"
      ? [
          { value: "cycles", label: "Cycles" },
          { value: "cycles_per_crypto", label: "Cycles / crypto" },
          { value: "cpi", label: "CPI" },
        ]
      : [
          { value: "speedup", label: "Speedup (×)" },
          { value: "crypto_cycles", label: "Crypto Cycles" },
        ];
    for (const o of opts) {
      const opt = document.createElement("option");
      opt.value = o.value;
      opt.textContent = o.label;
      metricSel.appendChild(opt);
    }
    metricSel.value = opts[0].value;
  }

  function populateTrendSelector(rows, kind) {
    syncTrendMetricOptions(kind);
    const sel = document.getElementById("trend-workload-select");
    const prev = sel.value;
    sel.innerHTML = "";
    const optGeo = document.createElement("option");
    optGeo.value = "__geomean__";
    optGeo.textContent = kind === "synthesis"
      ? "All Modules (Mean Fmax / Total LUT-FF)"
      : kind === "microbenchmark"
      ? "All Streams (Aggregate)"
      : "Scope Geometric Mean Speedup";
    sel.appendChild(optGeo);

    for (const r of rows) {
      const opt = document.createElement("option");
      opt.value = r.key;
      opt.textContent = kind === "synthesis" || kind === "microbenchmark"
        ? r.name
        : `${r.suiteLabel}: ${r.name}${r.bytes ? ` (${r.bytes} B)` : ""}`;
      sel.appendChild(opt);
    }
    if ([...sel.options].some((o) => o.value === prev)) {
      sel.value = prev;
    } else {
      sel.value = "__geomean__";
    }
  }

  function renderTrendChart(runs, kind) {
    if (typeof Chart !== "function") return;
    const last5 = runs.slice(-5);
    const target = document.getElementById("trend-workload-select").value || "__geomean__";
    const defaultMetric = kind === "synthesis" ? "fmax_mhz" : kind === "microbenchmark" ? "cycles" : "speedup";
    const metric = document.getElementById("trend-metric-select").value || defaultMetric;
    const latestRows = getRowsForScope(last5[last5.length - 1]);
    const selected = latestRows.find((r) => r.key === target);
    const labels = last5.map((r) => `${r.short_sha} (${(r.timestamp || "").slice(5, 10)})`);
    const values = last5.map((run) => {
      if (target === "__geomean__") {
        if (getRowsForScope(run).length !== latestRows.length) return null;
        const scopeRows = latestRows.map((row) => comparableRow(run, row));
        if (scopeRows.some((row) => row == null)) return null;
        if (kind === "synthesis") {
          if (metric === "brams" && scopeRows.some((row) => row.brams == null)) return null;
          if (metric === "luts" || metric === "ffs" || metric === "brams") {
            return scopeRows.reduce((acc, x) => acc + (x[metric] || 0), 0);
          }
          return mean(scopeRows.map((x) => x[metric]));
        }
        if (kind === "microbenchmark") {
          if (metric === "cycles") {
            return scopeRows.reduce((acc, x) => acc + (x.cycles || 0), 0) || null;
          }
          return mean(scopeRows.map((x) => x[metric]));
        }
        if (metric === "crypto_cycles") {
          return scopeRows.reduce((acc, x) => acc + (x.crypto_cycles || 0), 0) || null;
        }
        return geomean(scopeRows.map((x) => x.speedup));
      }
      return selected ? comparableRow(run, selected)?.[metric] ?? null : null;
    });

    const metricLabel = {
      speedup: "Speedup (×)",
      crypto_cycles: "Crypto Cycles",
      cycles: "Cycles",
      cpi: "CPI",
      cycles_per_crypto: "Cycles / crypto",
      fmax_mhz: "Est. Fmax (MHz)",
      luts: "LUTs",
      ffs: "FFs",
      brams: "BRAM",
      delay_ns: "Delay (ns)",
      depth: "Logic Depth",
    }[metric] || metric;

    if (trendChart) trendChart.destroy();
    trendChart = new Chart(document.getElementById("trend-chart"), {
      type: "line",
      data: {
        labels,
        datasets: [{
          label: metricLabel,
          data: values,
          borderColor: chartColors.crypto,
          backgroundColor: chartColors.crypto,
          borderWidth: 2,
          pointRadius: 4,
          spanGaps: false,
        }],
      },
      options: {
        responsive: true,
        maintainAspectRatio: false,
        plugins: {
          tooltip: {
            callbacks: {
              afterLabel: (ctx) => {
                const msg = last5[ctx.dataIndex]?.commit_msg;
                return msg ? `Commit: ${msg}` : "";
              },
            },
          },
        },
        scales: {
          x: { grid: { display: false } },
        },
      },
    });
  }

  function fmtDeltaCell(latestVal, prevVal, higherIsBetter = false) {
    if (latestVal == null || prevVal == null || prevVal <= 0) {
      return `<td class="num delta-flat">—</td>`;
    }
    const pct = ((latestVal - prevVal) / prevVal) * 100;
    const good = higherIsBetter ? pct > 0.5 : pct < -0.5;
    const bad = higherIsBetter ? pct < -0.5 : pct > 0.5;
    const cls = good ? "delta-good" : bad ? "delta-bad" : "delta-flat";
    const sign = pct > 0 ? "+" : "";
    return `<td class="num ${cls}">${sign}${pct.toFixed(2)}%</td>`;
  }

  function renderCompareTable(runs, latestRows, kind) {
    const last5 = runs.slice(-5);
    const micro = kind === "microbenchmark";
    const synth = kind === "synthesis";
    const thead = document.getElementById("compare-thead");
    const tbody = document.getElementById("compare-tbody");
    document.getElementById("compare-hint").textContent = synth
      ? "Est. Fmax, LUTs, FFs and BRAM · Δ uses the nearest comparable run (+Fmax / -LUT / -FF is better)"
      : micro
      ? "Total cycles and cycles/crypto · Δ uses the nearest comparable run"
      : "Crypto cycles and speedup · Δ uses the nearest comparable run";

    const latestTag = isLatestRun() ? "Latest" : "Selected";
    const commitHeaders = last5.map((r, idx) => {
      const tag = idx === last5.length - 1 ? latestTag : `C-${last5.length - 1 - idx}`;
      const dateStr = (r.timestamp || "").slice(0, 10);
      const label = `${escapeHtml(r.short_sha)} (${tag})`;
      const url = runLink(r);
      const title = url ? `<a href="${escapeHtml(url)}" target="_blank" rel="noopener">${label}</a>` : `<span>${label}</span>`;
      return `<th class="num"><div class="commit-hdr">${title}<small>${escapeHtml(dateStr)}</small></div></th>`;
    }).join("");

    if (synth) {
      thead.innerHTML = `<tr>
        <th>Module</th>
        ${commitHeaders}
        <th class="num">Δ Fmax</th>
        <th class="num">Δ LUTs</th>
        <th class="num">Δ FFs</th>
      </tr>`;
      tbody.innerHTML = latestRows.map((row) => {
        const perCommit = last5.map((run) => comparableRow(run, row));
        const cells = perCommit.map((c) => {
          if (!c) return `<td class="num delta-flat">—</td>`;
          const fmax = c.fmax_mhz != null ? `${fmtDec(c.fmax_mhz, 1)} MHz` : "—";
          const bram = c.brams == null ? "" : ` · ${fmtInt(c.brams)} BRAM`;
          return `<td class="num"><div class="cell-stack"><span>${fmax}</span><small>${fmtInt(c.luts)} LUT · ${fmtInt(c.ffs)} FF${bram}</small></div></td>`;
        }).join("");
        const latestCell = perCommit[perCommit.length - 1];
        const prevCell = perCommit.slice(0, -1).reverse().find((cell) => cell != null);
        return `<tr>
          <td><code>${escapeHtml(row.name)}</code></td>
          ${cells}
          ${fmtDeltaCell(latestCell?.fmax_mhz, prevCell?.fmax_mhz, true)}
          ${fmtDeltaCell(latestCell?.luts, prevCell?.luts, false)}
          ${fmtDeltaCell(latestCell?.ffs, prevCell?.ffs, false)}
        </tr>`;
      }).join("");
      return;
    }

    thead.innerHTML = `<tr>
      <th>Suite</th>
      <th>${micro ? "Stream" : "Workload"}</th>
      <th class="num">${micro ? "Crypto Ops" : "Bytes"}</th>
      ${commitHeaders}
      <th class="num">Δ Cycles</th>
    </tr>`;

    tbody.innerHTML = latestRows.map((row) => {
      const perCommit = last5.map((run) => comparableRow(run, row));
      const cells = perCommit.map((c) => {
        if (!c) return `<td class="num delta-flat">—</td>`;
        if (micro) {
          const sub = c.cycles_per_crypto != null ? `${fmtDec(c.cycles_per_crypto, 3)} /op` : `${fmtDec(c.cpi, 3)} CPI`;
          return `<td class="num"><div class="cell-stack"><span>${fmtInt(c.cycles)}</span><small>${sub}</small></div></td>`;
        }
        return `<td class="num"><div class="cell-stack"><span>${fmtInt(c.crypto_cycles)}</span><small>${fmtSp(c.speedup)}</small></div></td>`;
      }).join("");

      const cycField = micro ? "cycles" : "crypto_cycles";
      const latestVal = perCommit[perCommit.length - 1]?.[cycField];
      const prevVal = perCommit.slice(0, -1).reverse().find((cell) => cell != null)?.[cycField];
      const deltaHtml = fmtDeltaCell(latestVal, prevVal, false);

      const sizeVal = micro ? (row.crypto_ops ? fmtInt(row.crypto_ops) : "—") : (row.bytes || "—");
      return `<tr>
        <td>${escapeHtml(row.suiteLabel)}</td>
        <td><code>${escapeHtml(row.name)}</code></td>
        <td class="num">${sizeVal}</td>
        ${cells}
        ${deltaHtml}
      </tr>`;
    }).join("");
  }

  function renderDetailAndSizes(latest, rows, kind) {
    const titleEl = document.getElementById("detail-table-title");
    if (titleEl) {
      titleEl.textContent = isLatestRun()
        ? "Latest run metrics"
        : `Run metrics (${latest.short_sha})`;
    }
    const thead = document.getElementById("detail-thead");
    const tbody = document.getElementById("detail-tbody");
    if (kind === "synthesis") {
      thead.innerHTML = `<tr>
        <th>Module</th>
        <th>Target</th>
        <th class="num">LUTs</th>
        <th class="num">FFs</th>
        <th class="num">MUX</th>
        <th class="num">CARRY/ALU</th>
        <th class="num">BRAM</th>
        <th class="num">Depth</th>
        <th class="num">Delay (ns)</th>
        <th class="num">Est. Fmax (MHz)</th>
      </tr>`;
      tbody.innerHTML = rows.map((r) => `<tr>
        <td><code>${escapeHtml(r.name)}</code></td>
        <td>${escapeHtml(r.target || "—")}</td>
        <td class="num">${fmtInt(r.luts)}</td>
        <td class="num">${fmtInt(r.ffs)}</td>
        <td class="num">${fmtInt(r.muxes)}</td>
        <td class="num">${fmtInt(r.carries)}</td>
        <td class="num">${fmtInt(r.brams)}</td>
        <td class="num">${fmtInt(r.depth)}</td>
        <td class="num">${fmtDec(r.delay_ns, 3)}</td>
        <td class="num"><span class="speedup">${fmtDec(r.fmax_mhz, 1)}</span></td>
      </tr>`).join("");
    } else if (kind === "microbenchmark") {
      thead.innerHTML = `<tr>
        <th>Suite</th>
        <th>Stream</th>
        <th class="num">Crypto Ops</th>
        <th class="num">Cycles</th>
        <th class="num">Retired</th>
        <th class="num">CPI</th>
        <th class="num">Cycles / crypto</th>
        <th class="num">Status</th>
      </tr>`;
      tbody.innerHTML = rows.map((r) => `<tr>
        <td>${escapeHtml(r.suiteLabel)}</td>
        <td><code>${escapeHtml(r.name)}</code></td>
        <td class="num">${r.crypto_ops ? fmtInt(r.crypto_ops) : "—"}</td>
        <td class="num">${fmtInt(r.cycles)}</td>
        <td class="num">${fmtInt(r.instrs)}</td>
        <td class="num">${fmtDec(r.cpi, 3)}</td>
        <td class="num"><span class="speedup">${fmtDec(r.cycles_per_crypto, 3)}</span></td>
        <td class="num">${escapeHtml(r.status || "PASS")}</td>
      </tr>`).join("");
    } else {
      thead.innerHTML = `<tr>
        <th>Suite</th>
        <th>Workload</th>
        <th class="num">Bytes</th>
        <th class="num">Ref Cycles</th>
        <th class="num">Crypto Cycles</th>
        <th class="num">Ref Instr.</th>
        <th class="num">Crypto Instr.</th>
        <th class="num">Ref CPI</th>
        <th class="num">Crypto CPI</th>
        <th class="num">Crypto Cyc/B</th>
        <th class="num">Speedup</th>
      </tr>`;
      tbody.innerHTML = rows.map((r) => `<tr>
        <td>${escapeHtml(r.suiteLabel)}</td>
        <td><code>${escapeHtml(r.name)}</code></td>
        <td class="num">${r.bytes || "—"}</td>
        <td class="num">${fmtInt(r.ref_cycles)}</td>
        <td class="num">${fmtInt(r.crypto_cycles)}</td>
        <td class="num">${fmtInt(r.ref_instrs)}</td>
        <td class="num">${fmtInt(r.crypto_instrs)}</td>
        <td class="num">${r.ref_cpi != null ? r.ref_cpi.toFixed(2) : "—"}</td>
        <td class="num">${r.crypto_cpi != null ? r.crypto_cpi.toFixed(2) : "—"}</td>
        <td class="num">${r.crypto_cpb != null ? r.crypto_cpb.toFixed(2) : "—"}</td>
        <td class="num"><span class="speedup">${fmtSp(r.speedup)}</span></td>
      </tr>`).join("");
    }

    const sizesPanel = document.getElementById("sizes-panel");
    const sizesBody = document.getElementById("sizes-tbody");
    const suiteIds = getScopeSuiteIds(latest);
    const sizeRows = [];
    for (const sid of suiteIds) {
      const s = latest.suites?.[sid];
      if (!s || !s.sizes) continue;
      for (const sz of s.sizes) {
        sizeRows.push({ suiteLabel: s.label, ...sz });
      }
    }
    if (sizeRows.length) {
      sizesPanel.style.display = "block";
      sizesBody.innerHTML = sizeRows.map((sz) => `<tr>
        <td>${escapeHtml(sz.suiteLabel)}</td>
        <td><code>${escapeHtml(sz.label)}</code></td>
        <td class="num">${fmtInt(sz.text)}</td>
        <td class="num">${fmtInt(sz.rodata)}</td>
        <td class="num">${fmtInt(sz.data)}</td>
        <td class="num">${fmtInt(sz.bss)}</td>
        <td class="num">${fmtInt(sz.total)}</td>
      </tr>`).join("");
    } else {
      sizesPanel.style.display = "none";
    }
  }

  const scheduleNext = (fn) => {
    if (typeof setTimeout === "function") {
      setTimeout(fn, 0);
    } else {
      requestAnimationFrame(fn);
    }
  };

  function renderAll({ defer = false, loadingLabel = "Updating…" } = {}) {
    const selected = getSelectedRun();
    if (!selected) {
      setLoading(false);
      return;
    }
    const token = ++renderToken;

    const runs = historyData.runs
      .slice(0, selectedRunIndex + 1)
      .filter((run) => run.branch === selected.branch);
    const kind = getScopeKind(selected);

    if (!defer || typeof requestAnimationFrame !== "function") {
      if (activeSuite !== "all" && !selected.suites?.[activeSuite]) {
        activeSuite = "all";
        renderTabs(selected);
      }
      renderHeader(selected);
      const rows = getRowsForScope(selected);
      renderKPIs(runs, rows, kind);
      populateTrendSelector(rows, kind);
      renderCompareTable(runs, rows, kind);
      renderDetailAndSizes(selected, rows, kind);
      renderBarCharts(rows, kind);
      renderTrendChart(runs, kind);
      setLoading(false);
      return;
    }

    renderHeader(selected);
    setLoading(true, loadingLabel, 15);
    requestAnimationFrame(() => {
      if (token !== renderToken) return;
      scheduleNext(() => {
        if (token !== renderToken) return;
        if (activeSuite !== "all" && !selected.suites?.[activeSuite]) {
          activeSuite = "all";
          renderTabs(selected);
        }
        const rows = getRowsForScope(selected);
        renderKPIs(runs, rows, kind);
        populateTrendSelector(rows, kind);
        setLoading(true, loadingLabel, 35);
        scheduleNext(() => {
          if (token !== renderToken) return;
          renderCompareTable(runs, rows, kind);
          setLoading(true, loadingLabel, 55);
          scheduleNext(() => {
            if (token !== renderToken) return;
            renderDetailAndSizes(selected, rows, kind);
            setLoading(true, loadingLabel, 75);
            scheduleNext(() => {
              if (token !== renderToken) return;
              renderBarCharts(rows, kind);
              setLoading(true, loadingLabel, 90);
              scheduleNext(() => {
                if (token !== renderToken) return;
                renderTrendChart(runs, kind);
                setLoading(true, loadingLabel, 100);
                setLoading(false);
              });
            });
          });
        });
      });
    });
  }

  function selectRunByIndex(nextIdx) {
    if (!historyData?.runs?.length || !Number.isInteger(nextIdx)) return;
    if (nextIdx < 0 || nextIdx >= historyData.runs.length) return;
    if (nextIdx === selectedRunIndex) return;
    selectedRunIndex = nextIdx;
    const selected = getSelectedRun();
    if (activeSuite !== "all" && !selected.suites?.[activeSuite]) {
      activeSuite = "all";
    }
    renderTabs(selected);
    const sha = selected.short_sha || `#${nextIdx + 1}`;
    renderAll({ defer: true, loadingLabel: `Loading ${sha}…` });
  }

  const runSelectBox = document.getElementById("run-select");
  if (runSelectBox) {
    runSelectBox.addEventListener("click", (e) => {
      e?.stopPropagation?.();
      setRunMenuOpen(!runMenuOpen);
    });
    runSelectBox.addEventListener("keydown", (e) => {
      if (e?.key === "Enter" || e?.key === " ") {
        e?.preventDefault?.();
        setRunMenuOpen(!runMenuOpen);
      } else if (e?.key === "ArrowDown" && !runMenuOpen) {
        e?.preventDefault?.();
        setRunMenuOpen(true);
      }
    });
  }
  document.addEventListener?.("click", (e) => {
    if (!runMenuOpen) return;
    const wrap = document.getElementById("run-select-wrap");
    if (wrap && !wrap.contains?.(e?.target)) {
      setRunMenuOpen(false);
    }
  });
  document.addEventListener?.("keydown", (e) => {
    if (e?.key === "Escape" && runMenuOpen) {
      setRunMenuOpen(false);
    }
  });
  document.getElementById("search-input").addEventListener("input", (e) => {
    searchQuery = e.target.value;
    renderAll();
  });
  document.getElementById("log-scale-toggle").addEventListener("change", () => {
    const selected = getSelectedRun();
    if (selected) {
      renderBarCharts(getRowsForScope(selected), getScopeKind(selected));
    }
  });
  document.getElementById("trend-workload-select").addEventListener("change", () => {
    renderAll();
  });
  document.getElementById("trend-metric-select").addEventListener("change", () => {
    renderAll();
  });

  setLoading(true, "Loading benchmarks…");
  fetch("data/history.json", { cache: "no-store" })
    .then((res) => {
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      return res.json();
    })
    .then((data) => {
      historyData = data;
      if (data.runs?.length) {
        selectedRunIndex = data.runs.length - 1;
        populateRunSelector(data.runs);
        renderTabs(data.runs[selectedRunIndex]);
      }
      renderAll({ defer: true, loadingLabel: "Rendering charts…" });
    })
    .catch((err) => {
      setLoading(false);
      document.getElementById("kpi-geomean").textContent = "No Data";
      document.getElementById("kpi-geomean-sub").textContent = `Failed to load data/history.json (${err.message})`;
    });
})();
