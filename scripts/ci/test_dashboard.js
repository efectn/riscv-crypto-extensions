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
