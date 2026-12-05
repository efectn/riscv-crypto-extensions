(() => {
  let historyData = null;
  let activeSuite = "all";
  let searchQuery = "";
  let speedupChart = null;
  let cyclesChart = null;
  let trendChart = null;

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
  const escapeHtml = (value) => String(value).replace(/[&<>"']/g, (char) =>
    ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[char]
  );
  const runLink = (run) => /^https:\/\//i.test(run.run_url || "") ? run.run_url : null;
  const fmtDate = (iso) => {
    if (!iso) return "—";
    const d = new Date(iso);
    return isNaN(d.getTime()) ? iso : d.toISOString().slice(0, 16).replace("T", " ") + " UTC";
  };

  function getOrderedSuiteIds(run) {
    return Object.keys(run.suites || {}).sort(
      (a, b) => (run.suites[a].order ?? 99) - (run.suites[b].order ?? 99)
    );
  }

  function getRowsForScope(run) {
    const out = [];
    const suiteIds = activeSuite === "all" ? getOrderedSuiteIds(run) : [activeSuite];
    const q = searchQuery.trim().toLowerCase();
    for (const sid of suiteIds) {
      const s = run.suites?.[sid];
      if (!s) continue;
      for (const r of s.rows || []) {
        const key = `${sid}:${r.id}`;
        if (q && !`${s.label} ${r.name} ${r.bytes}`.toLowerCase().includes(q)) {
          continue;
        }
        out.push({ ...r, suiteId: sid, suiteLabel: s.label, key, comparisonId: s.comparison_id });
      }
    }
    return out;
  }

  function comparableRow(run, row) {
    const suite = run.suites?.[row.suiteId];
    if (!row.comparisonId || suite?.comparison_id !== row.comparisonId) return null;
    return suite.rows.find((candidate) => candidate.id === row.id && candidate.bytes === row.bytes) || null;
  }

  function geomean(vals) {
    const valid = vals.filter((v) => typeof v === "number" && v > 0);
    if (!valid.length) return null;
    const sumLog = valid.reduce((acc, v) => acc + Math.log(v), 0);
    return Math.exp(sumLog / valid.length);
  }

  function renderHeader(latest) {
    document.getElementById("meta-commit").textContent =
      `commit: ${latest.short_sha}${latest.branch ? ` (${latest.branch})` : ""}`;
    document.getElementById("meta-date").textContent = `updated: ${fmtDate(latest.timestamp)}`;
    const link = document.getElementById("meta-run-link");
    const url = runLink(latest);
    if (url) {
      link.href = url;
      link.style.display = "inline-block";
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

  function renderKPIs(runs, latestRows) {
    const latest = runs[runs.length - 1];
    const sps = latestRows.map((r) => r.speedup).filter((v) => v != null && v > 0);
    const gm = geomean(sps);
    let maxRow = null;
    for (const r of latestRows) {
      if (r.speedup != null && (!maxRow || r.speedup > maxRow.speedup)) maxRow = r;
    }
    const passed = latestRows.filter(
      (r) => r.ref_status === "PASS" && r.crypto_status === "PASS"
    ).length;

    document.getElementById("kpi-geomean").textContent = fmtSp(gm);
    document.getElementById("kpi-geomean-sub").textContent =
      activeSuite === "all" ? "Across selected workloads" : latest.suites[activeSuite]?.label || "";
    document.getElementById("kpi-max").textContent = maxRow ? fmtSp(maxRow.speedup) : "—";
    document.getElementById("kpi-max-sub").textContent = maxRow
      ? `${maxRow.name}${maxRow.bytes ? ` (${maxRow.bytes} B)` : ""}`
      : "—";
    document.getElementById("kpi-passed").textContent = `${passed} / ${latestRows.length}`;
    const suiteCount = Object.keys(latest.suites || {}).length;
    document.getElementById("kpi-suites-sub").textContent =
      `${suiteCount} ${suiteCount === 1 ? "suite" : "suites"} in latest run`;
    document.getElementById("kpi-history").textContent = fmtInt(Math.min(runs.length, 5));
    document.getElementById("kpi-history-sub").textContent =
      runs.length > 5 ? `Of ${runs.length} runs on this branch` : "On this branch";

    const rawLink = document.getElementById("raw-log-link");
    const log = latest.suites[activeSuite]?.raw_log;
    if (log === `logs/${activeSuite}.log` && activeSuite !== "all") {
      rawLink.href = log;
      rawLink.style.display = "inline-block";
    } else {
      rawLink.style.display = "none";
    }
  }

  function renderBarCharts(rows) {
    if (typeof Chart !== "function") return;
    const capped = rows.slice(0, 32);
    const labels = capped.map((r) =>
      `${activeSuite === "all" ? `${r.suiteId.split("-")[0]}: ` : ""}${r.name}${r.bytes ? ` (${r.bytes}B)` : ""}`
    );

    if (speedupChart) speedupChart.destroy();
    speedupChart = new Chart(document.getElementById("speedup-chart"), {
      type: "bar",
      data: {
        labels,
        datasets: [{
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
          legend: { display: false },
          tooltip: {
            callbacks: {
              label: (ctx) => `Speedup: ${ctx.parsed.y.toFixed(2)}×`,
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
        datasets: [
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
        scales: {
          x: { ticks: { maxRotation: 45, font: { size: 11 } }, grid: { display: false } },
          y: { type: useLog ? "logarithmic" : "linear" },
        },
      },
    });
  }

  function populateTrendSelector(rows) {
    const sel = document.getElementById("trend-workload-select");
    const prev = sel.value;
    sel.innerHTML = "";
    const optGeo = document.createElement("option");
    optGeo.value = "__geomean__";
    optGeo.textContent = "Scope Geometric Mean Speedup";
    sel.appendChild(optGeo);

    for (const r of rows) {
      const opt = document.createElement("option");
      opt.value = r.key;
      opt.textContent = `${r.suiteLabel}: ${r.name}${r.bytes ? ` (${r.bytes} B)` : ""}`;
      sel.appendChild(opt);
    }
    if ([...sel.options].some((o) => o.value === prev)) {
      sel.value = prev;
    }
  }

  function renderTrendChart(runs) {
    if (typeof Chart !== "function") return;
    const last5 = runs.slice(-5);
    const target = document.getElementById("trend-workload-select").value || "__geomean__";
    const metric = document.getElementById("trend-metric-select").value || "speedup";
    const latestRows = getRowsForScope(last5[last5.length - 1]);
    const selected = latestRows.find((r) => r.key === target);
    const labels = last5.map((r) => `${r.short_sha} (${(r.timestamp || "").slice(5, 10)})`);
    const values = last5.map((run) => {
      if (target === "__geomean__") {
        if (getRowsForScope(run).length !== latestRows.length) return null;
        const scopeRows = latestRows.map((row) => comparableRow(run, row));
        if (scopeRows.some((row) => row == null)) return null;
        if (metric === "crypto_cycles") {
          return scopeRows.reduce((acc, x) => acc + (x.crypto_cycles || 0), 0) || null;
        }
        return geomean(scopeRows.map((x) => x.speedup));
      }
      return selected ? comparableRow(run, selected)?.[metric] ?? null : null;
    });

    if (trendChart) trendChart.destroy();
    trendChart = new Chart(document.getElementById("trend-chart"), {
      type: "line",
      data: {
        labels,
        datasets: [{
          label: metric === "speedup" ? "Speedup (×)" : "Crypto Cycles",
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

  function renderCompareTable(runs, latestRows) {
    const last5 = runs.slice(-5);
    const thead = document.getElementById("compare-thead");
    const tbody = document.getElementById("compare-tbody");

    const commitHeaders = last5.map((r, idx) => {
      const tag = idx === last5.length - 1 ? "Latest" : `C-${last5.length - 1 - idx}`;
      const dateStr = (r.timestamp || "").slice(0, 10);
      const label = `${escapeHtml(r.short_sha)} (${tag})`;
      const url = runLink(r);
      const title = url ? `<a href="${escapeHtml(url)}" target="_blank" rel="noopener">${label}</a>` : `<span>${label}</span>`;
      return `<th class="num"><div class="commit-hdr">${title}<small>${escapeHtml(dateStr)}</small></div></th>`;
    }).join("");

    thead.innerHTML = `<tr>
      <th>Suite</th>
      <th>Workload</th>
      <th class="num">Bytes</th>
      ${commitHeaders}
      <th class="num">Δ Cycles</th>
    </tr>`;

    tbody.innerHTML = latestRows.map((row) => {
      const perCommit = last5.map((run) => comparableRow(run, row));
      const cells = perCommit.map((c) => {
        if (!c) return `<td class="num delta-flat">—</td>`;
        return `<td class="num"><div class="cell-stack"><span>${fmtInt(c.crypto_cycles)}</span><small>${fmtSp(c.speedup)}</small></div></td>`;
      }).join("");

      const latestVal = perCommit[perCommit.length - 1]?.crypto_cycles;
      const prevVal = perCommit.slice(0, -1).reverse().find((cell) => cell != null)?.crypto_cycles;
      let deltaHtml = `<td class="num delta-flat">—</td>`;
      if (latestVal != null && prevVal != null && prevVal > 0) {
        const pct = ((latestVal - prevVal) / prevVal) * 100;
        const cls = pct < -0.5 ? "delta-good" : pct > 0.5 ? "delta-bad" : "delta-flat";
        const sign = pct > 0 ? "+" : "";
        deltaHtml = `<td class="num ${cls}">${sign}${pct.toFixed(2)}%</td>`;
      }

      return `<tr>
        <td>${escapeHtml(row.suiteLabel)}</td>
        <td><code>${escapeHtml(row.name)}</code></td>
        <td class="num">${row.bytes || "—"}</td>
        ${cells}
        ${deltaHtml}
      </tr>`;
    }).join("");
  }

  function renderDetailAndSizes(latest, rows) {
    const tbody = document.getElementById("detail-tbody");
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

    const sizesPanel = document.getElementById("sizes-panel");
    const sizesBody = document.getElementById("sizes-tbody");
    const suiteIds = activeSuite === "all" ? getOrderedSuiteIds(latest) : [activeSuite];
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

  function renderAll() {
    if (!historyData || !historyData.runs?.length) return;
    const latest = historyData.runs[historyData.runs.length - 1];
    const runs = historyData.runs.filter((run) => run.branch === latest.branch);
    renderHeader(latest);
    const rows = getRowsForScope(latest);
    renderKPIs(runs, rows);
    populateTrendSelector(rows);
    renderCompareTable(runs, rows);
    renderDetailAndSizes(latest, rows);
    renderBarCharts(rows);
    renderTrendChart(runs);
  }

  document.getElementById("search-input").addEventListener("input", (e) => {
    searchQuery = e.target.value;
    renderAll();
  });
  document.getElementById("log-scale-toggle").addEventListener("change", () => {
    if (historyData) renderBarCharts(getRowsForScope(historyData.runs[historyData.runs.length - 1]));
  });
  document.getElementById("trend-workload-select").addEventListener("change", () => {
    renderAll();
  });
  document.getElementById("trend-metric-select").addEventListener("change", () => {
    renderAll();
  });

  fetch("data/history.json", { cache: "no-store" })
    .then((res) => {
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      return res.json();
    })
    .then((data) => {
      historyData = data;
      if (data.runs?.length) renderTabs(data.runs[data.runs.length - 1]);
      renderAll();
    })
    .catch((err) => {
      document.getElementById("kpi-geomean").textContent = "No Data";
      document.getElementById("kpi-geomean-sub").textContent = `Failed to load data/history.json (${err.message})`;
    });
})();
