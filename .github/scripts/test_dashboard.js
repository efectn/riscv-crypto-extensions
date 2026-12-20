const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const test = require("node:test");
const vm = require("node:vm");

const script = fs.readFileSync(path.join(__dirname, "../../docs/dashboard/app.js"), "utf8");

class Element {
  constructor() {
    this.options = [];
    this.style = {};
    this.listeners = {};
    this.value = "";
  }

  set innerHTML(html) {
    this.html = html;
    this.options = [];
  }

  addEventListener(event, listener) {
    this.listeners[event] = listener;
  }

  appendChild(item) {
    this.options.push(item);
  }
}

async function render(runs, withChart = true) {
  const elements = new Map();
  const byId = (id) => {
    if (!elements.has(id)) elements.set(id, new Element());
    return elements.get(id);
  };
  const charts = new Map();
  const document = { getElementById: byId, createElement: () => new Element() };
  const context = { document, fetch: async () => ({ ok: true, json: async () => ({ runs }) }) };
  if (withChart) {
    context.Chart = class {
      constructor(element, config) {
        charts.set(element, config);
      }
      destroy() {}
    };
  }
  vm.runInNewContext(script, context);
  await new Promise((resolve) => setImmediate(resolve));
  const trend = () => Array.from(charts.get(byId("trend-chart")).data.datasets[0].data);
  return { byId, trend };
}

const suite = (comparison_id, crypto_cycles = 100) => ({
  label: "Sample", comparison_id,
  rows: [{ id: "sample@16", name: "sample", bytes: 16, crypto_cycles,
    speedup: 100 / crypto_cycles, ref_status: "PASS", crypto_status: "PASS" }],
});

const run = (short_sha, suites) => ({ short_sha, branch: "main", suites });

test("all-suites trend leaves a gap for partial runs while an individual workload remains comparable", async () => {
  const { byId, trend } = await render([
    run("before", { a: suite("matching"), b: suite("matching", 10) }),
    run("after", { a: suite("matching") }),
  ]);
  assert.deepEqual(trend(), [null, 1]);
  assert.match(byId("compare-tbody").html, /0\.00%/);
  const selection = byId("trend-workload-select");
  selection.value = "a:sample@16";
  selection.listeners.change();
  assert.deepEqual(trend(), [1, 1]);
});

test("different toolchain or legacy data does not produce a delta", async () => {
  const { byId, trend } = await render([
    run("legacy", { a: suite(undefined, 50) }),
    run("other", { a: suite("incompatible", 60) }),
    run("after", { a: suite("current") }),
  ]);
  assert.deepEqual(trend(), [null, null, 1]);
  assert.doesNotMatch(byId("compare-tbody").html, /%/);
});

test("validated data renders even when the chart dependency is unavailable", async () => {
  const { byId } = await render([run("after", { a: suite("current") })], false);
  assert.match(byId("detail-tbody").html, /sample/);
  assert.equal(byId("kpi-geomean").textContent, "1.00×");
});

test("microbenchmark-only run renders CPI, cycles/crypto, and cycle delta cleanly", async () => {
  const micro = (comparison_id, cycles) => ({
    label: "Instruction Streams",
    kind: "microbenchmark",
    comparison_id,
    rows: [
      { id: "xor_chained", name: "xor_chained", crypto_ops: 0, cycles: 5125, instrs: 4610, cpi: 5125 / 4610, cycles_per_crypto: null, status: "PASS" },
      { id: "aes32esmi_chained", name: "aes32esmi_chained", crypto_ops: 4096, cycles, instrs: 4610, cpi: cycles / 4610, cycles_per_crypto: cycles / 4096, status: "PASS" },
    ],
  });
  const { byId, trend } = await render([
    run("before", { instructions: micro("m1", 20000) }),
    run("after", { instructions: micro("m1", 16000) }),
  ]);
  assert.equal(byId("kpi-geomean-label").textContent, "Mean CPI");
  assert.equal(byId("kpi-max-label").textContent, "Best cycles / crypto");
  assert.equal(byId("kpi-max-sub").textContent, "aes32esmi_chained");
  assert.match(byId("detail-thead").html, /Cycles \/ crypto/);
  assert.match(byId("compare-tbody").html, /-20\.00%/);
  assert.deepEqual(trend(), [25125, 21125]);
});

test("synthesis-only run renders Fmax, LUT/FF deltas, BRAM, and synthesis table", async () => {
  const synth = (comparison_id, fmax_mhz, luts, ffs, brams) => ({
    label: "FPGA Synthesis",
    kind: "synthesis",
    comparison_id,
    comparison: { target: "gowin" },
    rows: [
      { id: "aes_crypto_unit", name: "aes_crypto_unit", target: "gowin", luts, ffs, muxes: 240, carries: 2, brams, depth: 12, delay_ns: 1000 / fmax_mhz, fmax_mhz },
    ],
  });
  const { byId, trend } = await render([
    run("before", { synthesis: synth("s1", 80.0, 800, 80, undefined) }),
    run("after", { synthesis: synth("s1", 100.0, 720, 80, 1) }),
  ]);
  assert.equal(byId("kpi-geomean-label").textContent, "Mean Est. Fmax");
  assert.equal(byId("kpi-geomean").textContent, "100.0 MHz");
  assert.match(byId("compare-thead").html, /Δ Fmax/);
  assert.match(byId("compare-thead").html, /Δ LUTs/);
  assert.match(byId("compare-thead").html, /Δ FFs/);
  assert.match(byId("compare-tbody").html, /delta-good">\+25\.00%/);
  assert.match(byId("compare-tbody").html, /delta-good">-10\.00%/);
  assert.match(byId("compare-tbody").html, /1 BRAM/);
  assert.doesNotMatch(byId("compare-tbody").html, /0 BRAM/);
  assert.match(byId("detail-thead").html, />BRAM</);
  assert.deepEqual(trend(), [80.0, 100.0]);
  const metric = byId("trend-metric-select");
  metric.value = "brams";
  metric.listeners.change();
  assert.deepEqual(trend(), [null, 1]);
});

test("selecting an earlier commit re-renders KPIs, trend, comparison, tabs, and links from that run's perspective", async () => {
  const { byId, trend } = await render([
    {
      ...run("c111111", { a: suite("m1", 100) }),
      timestamp: "2026-12-01T10:00:00Z",
      commit_msg: "first commit",
    },
    {
      ...run("c222222", { a: suite("m1", 50) }),
      timestamp: "2026-12-02T10:00:00Z",
      commit_msg: "second commit",
      run_url: "https://github.com/example/repo/actions/runs/2",
    },
    {
      ...run("c333333", { a: suite("m1", 25), b: suite("m1", 25) }),
      timestamp: "2026-12-03T10:00:00Z",
      commit_msg: "third commit",
      run_url: "https://github.com/example/repo/actions/runs/3",
    },
  ]);

  const runMenu = byId("run-menu");
  assert.equal(runMenu.options.length, 3);
  assert.equal(byId("run-trigger-sha").textContent, "c333333");
  assert.equal(byId("run-trigger-tag").textContent, "Latest");
  assert.equal(byId("kpi-geomean").textContent, "4.00×");
  assert.equal(byId("detail-table-title").textContent, "Latest run metrics");
  assert.match(byId("compare-thead").html, /c333333 \(Latest\)/);
  assert.equal(byId("meta-run-link").style.display, "inline-block");
  assert.equal(byId("suite-tabs").options.length, 3); // All + a + b

  // Dropdown options are newest-first: [c333333, c222222, c111111]
  // Switch to the second commit (index 1 -> options[1])
  runMenu.options[1].listeners.click();
  assert.equal(byId("run-trigger-sha").textContent, "c222222");
  assert.equal(byId("kpi-geomean").textContent, "2.00×");
  assert.equal(byId("detail-table-title").textContent, "Run metrics (c222222)");
  assert.match(byId("compare-thead").html, /c222222 \(Selected\)/);
  assert.doesNotMatch(byId("compare-thead").html, /c333333/);
  assert.match(byId("compare-tbody").html, /-50\.00%/);
  assert.deepEqual(trend(), [1, 2]);
  assert.equal(byId("suite-tabs").options.length, 2); // All + a
  assert.equal(byId("meta-run-link").href, "https://github.com/example/repo/actions/runs/2");

  // Switch to the first commit (index 0 -> options[2], no run_url)
  runMenu.options[2].listeners.click();
  assert.equal(byId("run-trigger-sha").textContent, "c111111");
  assert.equal(byId("kpi-geomean").textContent, "1.00×");
  assert.equal(byId("detail-table-title").textContent, "Run metrics (c111111)");
  assert.deepEqual(trend(), [1]);
  assert.equal(byId("meta-run-link").style.display, "none");
});

test("switching commits shows centered loading bar overlay and defers heavy rendering across frames", async () => {
  const elements = new Map();
  const byId = (id) => {
    if (!elements.has(id)) elements.set(id, new Element());
    return elements.get(id);
  };
  const frames = [];
  const document = { getElementById: byId, createElement: () => new Element() };
  const runs = [
    run("c111111", { a: suite("m1", 100) }),
    run("c222222", { a: suite("m1", 50) }),
  ];
  const context = {
    document,
    requestAnimationFrame: (cb) => frames.push(cb),
    fetch: async () => ({ ok: true, json: async () => ({ runs }) }),
  };
  vm.runInNewContext(script, context);
  await new Promise((resolve) => setImmediate(resolve));
  while (frames.length) frames.shift()();

  assert.equal(byId("loading-overlay").style.display, "none");
  assert.equal(byId("kpi-geomean").textContent, "2.00×");

  // Click older commit (index 0 -> options[1])
  byId("run-menu").options[1].listeners.click();

  // Immediately after click: full-screen overlay + progress bar are visible before deferred steps run
  assert.equal(byId("loading-overlay").style.display, "flex");
  assert.equal(byId("loading-status-text").textContent, "Loading c111111…");
  assert.equal(byId("loading-progress").style.width, "15%");
  assert.equal(byId("dashboard-main").ariaBusy, "true");

  while (frames.length) frames.shift()();

  // After deferred steps complete: overlay hides and new KPI is rendered
  assert.equal(byId("loading-overlay").style.display, "none");
  assert.equal(byId("dashboard-main").ariaBusy, "false");
  assert.equal(byId("kpi-geomean").textContent, "1.00×");
});
