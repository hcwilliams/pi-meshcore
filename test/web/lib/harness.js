// Runs the web page's own <script> in Node against a throwaway node, with a stand-in for the browser DOM.
//
//   node --experimental-websocket harness.js --port P [--key K] [--inc file.inc | --script page.js --html page.html]
//        [--tests a.js,b.js] [--serve] [--startup-ms 20000] [--verbose]
//
// --tests: each file is evaluated in the page's global scope (so it sees `state`, `cmd`, `sendDirect`, ...)
//          and registers cases with T.test(name, async fn). Cases run in order; one line per case:
//          "PASS <file> :: <name>" or "FAIL <file> :: <name> :: <reason>". Exit code = number of failures.
// --serve: adapter mode for the contract scenarios. Reads JSON lines {id, js} on stdin, runs js as the body
//          of an async function in the page scope, answers "@@ {id, ok, v | err}" on stdout.
'use strict';
const fs = require('fs'), vm = require('vm'), path = require('path');

const args = {};
for (let i = 2; i < process.argv.length; i++) {
  const a = process.argv[i];
  if (!a.startsWith('--')) continue;
  const k = a.slice(2), nxt = process.argv[i + 1];
  if (nxt === undefined || nxt.startsWith('--')) args[k] = true; else { args[k] = nxt; i++; }
}
const PORT = Number(args.port || 8090), BASE = 'http://127.0.0.1:' + PORT;
const VERBOSE = !!args.verbose || !!process.env.VERBOSE;
const t0 = Date.now(), T_ = () => ((Date.now() - t0) / 1000).toFixed(2).padStart(6);
const vlog = (...a) => { if (VERBOSE) process.stderr.write(T_() + ' ' + a.join(' ') + '\n'); };

// ---------------------------------------------------------------- the page source
const DEFAULT_INC = path.resolve(__dirname, '../../../src/helpers/linux/companion_page.inc');
function fromInc(file) {
  const inc = fs.readFileSync(file, 'utf8');
  const m = /R"MCWEB\(([\s\S]*)\)MCWEB"/.exec(inc);
  if (!m) throw new Error('no R"MCWEB(...)MCWEB" raw string in ' + file);
  return m[1];
}
const html = args.html ? fs.readFileSync(args.html, 'utf8') : fromInc(args.inc || DEFAULT_INC);
function longestScript(h) {
  let best = '';
  const re = /<script>([\s\S]*?)<\/script>/g;
  let m;
  while ((m = re.exec(h))) if (m[1].length > best.length) best = m[1];
  return best;
}
const src = args.script ? fs.readFileSync(args.script, 'utf8') : longestScript(html);
if (!src) throw new Error('no <script> found');
const realIds = new Set(Array.from(html.matchAll(/\sid="([^"]+)"/g), (m) => m[1]));

// ---------------------------------------------------------------- timers (T.fast scales the long ones)
const realSetTimeout = setTimeout, realClearTimeout = clearTimeout;
let timeScale = 1;
const requestedDelays = [];   // what the page asked for while scaled (T.delays), so tests can still pin the durations
globalThis.setTimeout = function (fn, d, ...rest) {
  if (timeScale !== 1 && typeof d === 'number' && d >= 1000 && d <= 200000) { requestedDelays.push(d); d = Math.max(150, Math.round(d * timeScale)); }
  return realSetTimeout(fn, d, ...rest);
};
const realSleep = (ms) => new Promise((res) => realSetTimeout(res, ms));

// ---------------------------------------------------------------- DOM stand-in
const missing = new Set();
function stub(name) {
  const f = function () {};
  const props = new Map();
  return new Proxy(f, {
    get(_, k) {
      if (k === 'then') return undefined;
      if (k === Symbol.toPrimitive) return () => '';
      if (k === Symbol.iterator) return function* () {};
      if (k === '__name') return name;
      if (props.has(k)) return props.get(k);
      if (k === 'length' || k === 'scrollTop' || k === 'scrollHeight' || k === 'clientHeight' || k === 'offsetWidth' || k === 'offsetHeight') return 0;
      if (k === 'toString' || k === 'valueOf') return () => '';
      if (k === 'hidden' || k === 'open' || k === 'checked' || k === 'disabled') return false;
      if (k === 'value' || k === 'textContent' || k === 'className' || k === 'title' || k === 'innerHTML' || k === 'placeholder') return '';
      if (k === 'options' || k === 'children' || k === 'files' || k === 'childNodes') return [];
      if (k === 'showModal') { const fn = () => props.set('open', true); props.set(k, fn); return fn; }
      if (k === 'close') { const fn = () => props.set('open', false); props.set(k, fn); return fn; }
      if (k === 'append' || k === 'appendChild' || k === 'prepend') {
        const fn = (...kids) => { const list = props.get('__kids') || []; list.push(...kids); props.set('__kids', list); return kids[0]; };
        props.set(k, fn); return fn;
      }
      const s = stub(name + '.' + String(k));
      props.set(k, s);
      return s;
    },
    set(_, k, v) { props.set(k, v); if (k === 'textContent' && v === '') props.set('__kids', []); return true; },
    apply() { return stub(name + '()'); },
    construct() { return stub('new ' + name); },
    has() { return true; },
  });
}
const els = new Map();
const document = stub('document');
document.getElementById = (id) => {
  if (!realIds.has(id)) { if (!missing.has(id)) { missing.add(id); vlog('NO ELEMENT WITH ID', id); } return null; }
  if (!els.has(id)) els.set(id, stub('#' + id));
  return els.get(id);
};
const created = [];   // every element the page made with createElement, for tests that read rendered text
document.createElement = (tag) => { const e = stub('<' + tag + '>'); e.tagName = tag.toUpperCase(); created.push(e); if (created.length > 50000) created.splice(0, 25000); return e; };
document.querySelector = () => stub('qs');
document.querySelectorAll = () => [];
document.addEventListener = () => {};
document.body = stub('body'); document.documentElement = stub('html');
document.hidden = false;
const store = new Map();
const g = globalThis;
g.document = document; g.window = g;
g.localStorage = { getItem: (k) => (store.has(k) ? store.get(k) : null), setItem: (k, v) => store.set(k, String(v)), removeItem: (k) => store.delete(k), clear: () => store.clear() };
g.sessionStorage = g.localStorage;
g.location = { protocol: 'http:', host: '127.0.0.1:' + PORT, hash: '', search: '', href: BASE + '/', reload() {} };
g.history = stub('history'); g.matchMedia = () => ({ matches: false, addEventListener() {}, addListener() {} });
g.addEventListener = () => {}; g.removeEventListener = () => {};
g.confirm = () => (g.__confirm !== undefined ? g.__confirm : false); g.alert = (m) => vlog('ALERT', m);
g.requestAnimationFrame = (f) => realSetTimeout(f, 0);
g.Notification = stub('Notification'); g.Audio = stub('Audio'); g.Image = stub('Image');
g.ResizeObserver = class { observe() {} disconnect() {} unobserve() {} }; g.IntersectionObserver = g.ResizeObserver; g.MutationObserver = g.ResizeObserver;
g.getComputedStyle = () => stub('style'); g.innerWidth = 1200; g.innerHeight = 800;
try { if (!g.navigator) g.navigator = stub('navigator'); } catch (e) { }
const realFetch = g.fetch;
const fetchLog = [];
g.fetch = async (u, o) => {
  const url = u.startsWith('/') ? BASE + u : u;
  if (!url.startsWith(BASE)) throw new Error('harness: no internet (' + url.slice(0, 60) + ')');
  const t = Date.now();
  const r = await realFetch(url, o);
  fetchLog.push({ method: (o && o.method) || 'GET', path: u.split('?')[0], status: r.status });
  vlog('fetch', (o && o.method) || 'GET', u.split('?')[0], r.status, (Date.now() - t) + ' ms');
  return r;
};
const RealWS = g.WebSocket;
if (!RealWS) { console.log('FAIL harness :: start :: no WebSocket global (run node with --experimental-websocket)'); process.exit(1); }
const sockets = [];
g.WebSocket = class extends RealWS {
  constructor(u) { super(u); sockets.push(this); vlog('ws open requested'); this.addEventListener('close', (e) => vlog('ws closed', e.code)); }
};
if (args.key) store.set('mcweb:key', String(args.key));
const pageErrors = [];
process.on('unhandledRejection', (e) => { pageErrors.push(String(e && e.stack || e).split('\n').slice(0, 3).join(' | ')); vlog('UNHANDLED', pageErrors[pageErrors.length - 1]); });
process.on('uncaughtException', (e) => { pageErrors.push(String(e && e.stack || e).split('\n').slice(0, 3).join(' | ')); vlog('UNCAUGHT', pageErrors[pageErrors.length - 1]); });
const consoleLog = console.log.bind(console);
if (!VERBOSE) { console.log = () => {}; console.warn = () => {}; console.error = () => {}; console.info = () => {}; }
const out = (s) => consoleLog(s);

// ---------------------------------------------------------------- test API, visible to test files as T
const statuses = [];
const deepEq = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const show = (v) => { try { return JSON.stringify(v); } catch (e) { return String(v); } };
class AssertionError extends Error {}
const T = {
  cases: [], file: '',
  test(name, fn, opts) { T.cases.push({ file: T.file, name, fn, timeout: (opts && opts.timeout) || 60000 }); },
  eq(a, b, what) { if (!deepEq(a, b)) throw new AssertionError((what ? what + ': ' : '') + 'got ' + show(a) + ', want ' + show(b)); },
  ok(c, what) { if (!c) throw new AssertionError(what || 'not true'); },
  match(s, re, what) { if (!re.test(String(s))) throw new AssertionError((what ? what + ': ' : '') + show(s) + ' does not match ' + re); },
  sleep: realSleep,
  async waitFor(fn, ms, what) {
    const end = Date.now() + (ms || 10000);
    for (;;) { const v = await fn(); if (v) return v; if (Date.now() > end) throw new AssertionError('timed out waiting for ' + (what || fn.toString().slice(0, 80))); await realSleep(25); }
  },
  fast(scale) { timeScale = scale; },          // scale page timers between 1 s and 200 s (floor 150 ms)
  get timeScale() { return timeScale; },
  delays: requestedDelays,
  statuses, missing, fetchLog, pageErrors, created, store,
  run(js) { return vm.runInThisContext(js); },  // evaluate in the page scope
  fixture(rel) { return fs.readFileSync(path.resolve(__dirname, '..', 'fixture', rel), 'utf8'); },   // a file under fixture/, as text
  // a file for a check run after the tests (run_page.py sets WEBTEST_OUT to a temp dir); returns its path, or null when not set
  out(name, text) { const dir = process.env.WEBTEST_OUT; if (!dir) return null; const p = path.join(dir, path.basename(name)); fs.writeFileSync(p, text); return p; },
  log(...a) { out('LOG ' + a.map((x) => (typeof x === 'string' ? x : show(x))).join(' ')); },
  // the text of everything the page drew into an element (stub) tree
  texts(e, outArr) {
    outArr = outArr || [];
    if (!e) return outArr;
    const t = e.textContent; if (typeof t === 'string' && t) outArr.push(t);
    for (const k of e.__kids || []) if (k && typeof k === 'object' || typeof k === 'function') T.texts(k, outArr); else if (typeof k === 'string') outArr.push(k);
    return outArr;
  },
};
g.T = T;

// ---------------------------------------------------------------- start the page
vm.runInThisContext(src, { filename: 'page.js' });
// record the status line (setStatus is a global function of the page)
try {
  const orig = vm.runInThisContext('setStatus');
  vm.runInThisContext('setStatus = function (kind, text) { T.statuses.push([kind, text]); return T.__origSetStatus(kind, text); }');
  T.__origSetStatus = orig;
} catch (e) { vlog('no setStatus to watch'); }

async function waitReady(ms) {
  const end = Date.now() + ms;
  while (Date.now() < end) {
    try { if (vm.runInThisContext('state.online')) return true; } catch (e) { }
    await realSleep(50);
  }
  return false;
}

async function runTests(files) {
  let fails = 0, passes = 0;
  const ready = await waitReady(Number(args['startup-ms'] || 20000));
  T.ready = ready;
  T.readyAt = (Date.now() - t0) / 1000;
  for (const f of files) {
    T.file = path.basename(f);
    try { vm.runInThisContext(fs.readFileSync(f, 'utf8'), { filename: f }); }
    catch (e) { out('FAIL ' + T.file + ' :: load :: ' + (e && e.message)); fails++; }
  }
  for (const c of T.cases) {
    const started = Date.now();
    let err = null;
    try {
      if (!ready && !c.fn.noReady) throw new Error('the page never reached "online" (statuses ' + show(statuses) + ')');
      let timer;
      await Promise.race([c.fn(), new Promise((_, rej) => { timer = realSetTimeout(() => rej(new Error('test timed out after ' + c.timeout + ' ms')), c.timeout); })]);
      realClearTimeout(timer);
    } catch (e) { err = e; }
    timeScale = 1;
    const secs = ((Date.now() - started) / 1000).toFixed(1);
    if (err) { fails++; out('FAIL ' + c.file + ' :: ' + c.name + ' :: ' + (err instanceof AssertionError ? err.message : (err && err.stack ? err.stack.split('\n').slice(0, 3).join(' | ') : String(err))) + ' (' + secs + ' s)'); }
    else { passes++; out('PASS ' + c.file + ' :: ' + c.name + ' (' + secs + ' s)'); }
  }
  out('HARNESS-SUMMARY ' + JSON.stringify({ passes, fails }));
  process.exit(fails ? Math.min(fails, 100) : 0);
}

async function serve() {
  const ready = await waitReady(Number(args['startup-ms'] || 20000));
  out('@@ ' + JSON.stringify({ id: 'ready', ok: ready, v: { statuses } }));
  const rl = require('readline').createInterface({ input: process.stdin });
  rl.on('line', async (line) => {
    let req;
    try { req = JSON.parse(line); } catch (e) { return; }
    try {
      const fn = vm.runInThisContext('(async () => {\n' + req.js + '\n})');
      const v = await fn();
      out('@@ ' + JSON.stringify({ id: req.id, ok: true, v: v === undefined ? null : v }));
    } catch (e) {
      out('@@ ' + JSON.stringify({ id: req.id, ok: false, err: String(e && e.stack || e).split('\n').slice(0, 3).join(' | ') }));
    }
  });
  rl.on('close', () => process.exit(0));
}

if (args.serve) serve();
else runTests(String(args.tests || '').split(',').filter(Boolean));
