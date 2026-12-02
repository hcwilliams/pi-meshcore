R"MCWEB(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<meta name="color-scheme" content="light dark">
<title>MeshCore</title>
<style>
:root {
  --bg: #f3f4f7; --panel: #ffffff; --panel2: #f6f7f9; --line: #e3e6eb; --text: #14171c; --muted: #667080;
  --theirs: #eceef2; --ok: #1a7f37; --warn: #b45309; --bad: #c62828; --hover: #f0f2f6;
  --accent: #2563eb; --accent-text: #ffffff; --mine: #dbe8ff; --sel: #e6efff;
  --shadow: 0 1px 2px rgba(16, 24, 40, .06), 0 10px 30px rgba(16, 24, 40, .10);
  --r: 12px;
}
:root[data-mode="dark"] {
  --bg: #0e1013; --panel: #16191d; --panel2: #1b1f24; --line: #2a2f37; --text: #e8eaee; --muted: #939cab;
  --theirs: #252a31; --ok: #4cc26a; --warn: #e0a84a; --bad: #f0706a; --hover: #1f242b;
  --accent: #6aa5ff; --accent-text: #06122a; --mine: #1c3a6b; --sel: #18294a;
  --shadow: 0 1px 2px rgba(0, 0, 0, .4), 0 10px 30px rgba(0, 0, 0, .5);
}
/* colour schemes: each sets the accent and the two tints derived from it */
:root[data-theme="forest"] { --accent: #15803d; --mine: #d5f1dd; --sel: #e2f4e7; }
:root[data-theme="forest"][data-mode="dark"] { --accent: #4ade80; --accent-text: #052e14; --mine: #15432a; --sel: #12301f; }
:root[data-theme="sunset"] { --accent: #c2410c; --mine: #ffe1cf; --sel: #ffede2; }
:root[data-theme="sunset"][data-mode="dark"] { --accent: #fb923c; --accent-text: #2b1203; --mine: #5a2c12; --sel: #3a2112; }
:root[data-theme="grape"] { --accent: #7c3aed; --mine: #e8ddfd; --sel: #f0e9fe; }
:root[data-theme="grape"][data-mode="dark"] { --accent: #a78bfa; --accent-text: #160a33; --mine: #3b2a6e; --sel: #2a2149; }
:root[data-theme="slate"] { --accent: #334155; --mine: #dfe4ea; --sel: #e8ebf0; }
:root[data-theme="slate"][data-mode="dark"] { --accent: #cbd5e1; --accent-text: #0f172a; --mine: #36435a; --sel: #283241; }

* { box-sizing: border-box; }
[hidden] { display: none !important; }
html, body { height: 100%; margin: 0; }
body { background: var(--bg); color: var(--text); font: 15px/1.45 Inter, system-ui, -apple-system, "Segoe UI", Roboto, "Helvetica Neue", sans-serif; -webkit-font-smoothing: antialiased; }
* { scrollbar-width: thin; scrollbar-color: var(--line) transparent; }
button, input, textarea, select { font: inherit; color: inherit; }
button { cursor: pointer; border: 1px solid var(--line); background: var(--panel); border-radius: 10px; padding: 6px 13px; font-weight: 500; transition: background .12s, border-color .12s, filter .12s; }
button:hover { background: var(--hover); }
button.primary { background: var(--accent); color: var(--accent-text); border-color: transparent; font-weight: 600; }
button.primary:hover { background: var(--accent); filter: brightness(1.1); }
button.plain { border: 0; background: none; padding: 6px 8px; }
button:disabled { opacity: .5; cursor: default; }
input, textarea, select { background: var(--panel2); border: 1px solid var(--line); border-radius: 10px; padding: 9px 12px; width: 100%; }
input:focus, textarea:focus, select:focus, button:focus-visible { outline: 2px solid var(--accent); outline-offset: 1px; }

#app { display: flex; flex-direction: column; height: 100%; max-width: 2400px; margin: 0 auto; background: var(--bg); }
@media (min-width: 2440px) {
  #app { height: calc(100% - 32px); margin: 16px auto; border: 1px solid var(--line); border-radius: 18px; overflow: hidden; box-shadow: var(--shadow); }
}
header { display: flex; align-items: center; gap: 10px; padding: 10px 16px; background: var(--panel); border-bottom: 1px solid var(--line); }
.logo { width: 30px; height: 30px; border-radius: 9px; background: var(--accent); color: var(--accent-text); display: flex; align-items: center; justify-content: center; font-weight: 700; flex: none; }
header h1 { font-size: 16px; font-weight: 650; margin: 0; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; letter-spacing: -.01em; }
#status { display: flex; align-items: center; gap: 7px; color: var(--muted); font-size: 13px; min-width: 0; flex: 1; }
#status span { white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.dot { width: 8px; height: 8px; border-radius: 50%; background: var(--muted); flex: none; }
.dot.ok { background: var(--ok); box-shadow: 0 0 0 3px color-mix(in srgb, var(--ok) 22%, transparent); } .dot.warn { background: var(--warn); } .dot.bad { background: var(--bad); }
#yagibtn { font-weight: 700; letter-spacing: .03em; }
#yagibtn.on { background: var(--warn); border-color: var(--warn); color: #fff; }
#yagibtn.on.bad { background: var(--bad); border-color: var(--bad); }
/* which antenna heard it: Yagi only stands out, Yagi + vertical is quiet, vertical only has no tag */
.rxtag { display: inline-block; margin-left: 6px; padding: 0 7px; border-radius: 9px; font-size: 11px; line-height: 17px; white-space: nowrap; border: 1px solid var(--line); color: var(--muted); font-weight: 500; }
.rxtag.y { border-color: var(--warn); color: var(--warn); background: color-mix(in srgb, var(--warn) 16%, transparent); font-weight: 700; }
#logtbl tr.yonly td { background: color-mix(in srgb, var(--warn) 11%, transparent); }
#banner { display: none; padding: 9px 16px; background: var(--warn); color: #fff; font-size: 14px; }
#banner.show { display: flex; align-items: center; gap: 10px; }
#banner button { padding: 2px 10px; color: var(--text); }

#body { flex: 1; display: flex; min-height: 0; }
aside { width: clamp(300px, 22vw, 400px); flex: none; display: flex; flex-direction: column; background: var(--panel); border-right: 1px solid var(--line); min-height: 0; }
#tabs { display: flex; flex: none; gap: 4px; margin: 12px 12px 6px; padding: 4px; background: var(--panel2); border: 1px solid var(--line); border-radius: 12px; }
#tabs button { flex: 1; border: 0; border-radius: 9px; background: none; padding: 7px 6px; color: var(--muted); font-weight: 600; font-size: 14px; display: flex; align-items: center; justify-content: center; gap: 6px; }
#tabs button:hover { color: var(--text); }
#tabs button.on { background: var(--panel); color: var(--accent); box-shadow: 0 1px 3px rgba(0, 0, 0, .12); }
#listsearch { flex: none; width: auto; margin: 2px 12px 4px; padding: 7px 12px; font-size: 14px; }
#list { flex: 1; overflow-y: auto; padding: 0 8px 10px; }
.section { display: flex; align-items: center; justify-content: space-between; padding: 12px 8px 6px; color: var(--muted); font-size: 11.5px; font-weight: 600; text-transform: uppercase; letter-spacing: .06em; }
.section button { font-size: 12px; padding: 2px 10px; text-transform: none; letter-spacing: 0; }
.item { display: flex; align-items: center; gap: 11px; padding: 8px; cursor: pointer; border: 0; border-radius: 12px; width: 100%; text-align: left; background: none; font-weight: 400; }
.item:hover { background: var(--hover); }
.item.sel { background: var(--sel); }
.item .who { flex: 1; min-width: 0; }
.item .name { font-weight: 600; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.item .last { color: var(--muted); font-size: 13px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.avatar { width: 38px; height: 38px; border-radius: 50%; flex: none; display: flex; align-items: center; justify-content: center; color: #fff; font-weight: 600; font-size: 14px; background: var(--muted); }
.avatar.sq { border-radius: 11px; }
.badge { background: var(--accent); color: var(--accent-text); border-radius: 10px; font-size: 12px; padding: 1px 7px; font-weight: 600; }
.empty { color: var(--muted); padding: 10px 8px; font-size: 14px; }

main { flex: 1; display: flex; flex-direction: column; min-width: 0; min-height: 0; }
#convhead { display: flex; align-items: center; gap: 10px; padding: 10px 16px; background: var(--panel); border-bottom: 1px solid var(--line); }
#convhead .who { flex: 1; min-width: 0; }
#convhead .name { font-weight: 650; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
#convhead .sub { color: var(--muted); font-size: 13px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
#back { display: none; }
#nodebar { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; padding: 8px 16px; background: var(--panel); border-bottom: 1px solid var(--line); font-size: 13px; }
#nodebar span { flex: 1; min-width: 120px; color: var(--muted); }
#nodebar button { font-size: 13px; padding: 4px 11px; }
#routepanel { flex: none; background: var(--panel); border-bottom: 1px solid var(--line); }
#routemap { height: 50vh; min-height: 200px; position: relative; z-index: 0; }   /* half the window */
#routeinfo { margin: 0; padding: 0 16px 6px; max-height: 120px; }
#msgs { flex: 1; overflow-y: auto; padding: 16px; display: flex; flex-direction: column; gap: 6px; }
.day { align-self: center; color: var(--muted); font-size: 12px; margin: 10px 0 4px; padding: 2px 10px; border-radius: 10px; background: var(--panel); border: 1px solid var(--line); }
.msg { max-width: min(78%, 560px); padding: 8px 12px; border-radius: 18px 18px 18px 6px; background: var(--theirs); align-self: flex-start; overflow-wrap: anywhere; white-space: pre-wrap; }
.msg.out { background: var(--mine); align-self: flex-end; border-radius: 18px 18px 6px 18px; }
.msg.cli { font: 13px/1.5 ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; border-radius: 10px; }
.msg .from { display: block; border: 0; background: none; padding: 0; border-radius: 4px; font: 600 12px/1.4 system-ui, sans-serif; color: var(--accent); cursor: pointer; text-align: left; }
.msg .from:hover { background: none; text-decoration: underline; }
.msg canvas.pic { display: block; image-rendering: crisp-edges; image-rendering: pixelated; max-width: 100%; margin: 2px 0;
  background: repeating-conic-gradient(var(--panel2) 0 25%, var(--panel) 0 50%) 0 0 / 12px 12px; }   /* a light checkerboard behind transparent cells */
.msg .picnote { font-style: italic; color: var(--muted); }
.msg .meta { font: 11px/1.4 system-ui, sans-serif; color: var(--muted); margin-top: 3px; }
.msg .meta.bad { color: var(--bad); }
.msg .meta button { font-size: 11px; padding: 0 6px; margin-left: 6px; }
.at { color: var(--accent); font-weight: 600; }
.msg.tome { box-shadow: 0 0 0 2px var(--accent); }
.card { align-self: center; width: min(100%, 460px); background: var(--panel); border: 1px solid var(--line); border-radius: 14px; padding: 12px 14px; }
.card .title { font-weight: 600; }
.card .when { color: var(--muted); font-size: 12px; }
.card dl { margin-top: 8px; }
#composer { display: flex; gap: 8px; align-items: flex-end; padding: 10px 16px; background: var(--panel); border-top: 1px solid var(--line); padding-bottom: calc(10px + env(safe-area-inset-bottom)); }
#composer textarea { resize: none; max-height: 120px; border-radius: 20px; padding: 9px 15px; }
#composer button { border-radius: 20px; padding: 8px 18px; }
#count { color: var(--muted); font-size: 12px; align-self: center; min-width: 30px; text-align: right; }
#count.over { color: var(--bad); }
#placeholder { flex: 1; display: flex; align-items: center; justify-content: center; color: var(--muted); padding: 20px; text-align: center; }
#note { padding: 12px 16px; color: var(--muted); background: var(--panel); border-top: 1px solid var(--line); font-size: 14px; }

dialog { border: 1px solid var(--line); border-radius: 18px; background: var(--panel); color: var(--text); padding: 22px; width: min(440px, calc(100vw - 32px)); box-shadow: var(--shadow); }
dialog { max-height: calc(100vh - 32px); overflow-y: auto; }
fieldset { border: 1px solid var(--line); border-radius: 12px; padding: 4px 14px 14px; margin: 18px 0 0; min-width: 0; }
legend { font-weight: 600; font-size: 13px; padding: 0 6px; }
.grid2 { display: grid; grid-template-columns: 1fr 1fr; gap: 0 12px; }
fieldset input:disabled, fieldset select:disabled { opacity: .6; }
#picdlg { width: min(520px, calc(100vw - 32px)); }
#picdlg .picrow { display: flex; gap: 12px; flex-wrap: wrap; }
#picdlg .picrow > div { flex: 1; min-width: 140px; }
#picdlg .piclbl { display: block; font-size: 13px; color: var(--muted); margin: 12px 0 5px; }
#picpal { display: flex; flex-wrap: wrap; gap: 6px; padding: 3px; }
.picsw { width: 28px; height: 28px; padding: 0; border-radius: 50%; border: 2px solid var(--line); }
.picsw[aria-pressed="true"] { outline: 3px solid var(--accent); outline-offset: 2px; }
#picdlg .pictools { display: flex; flex-wrap: wrap; gap: 6px; margin: 10px 0; }
#picdlg .pictools button[aria-pressed="true"] { background: var(--accent); color: var(--accent-text); border-color: var(--accent); }
#picgrid { display: block; max-width: 100%; height: auto; margin: 8px auto; image-rendering: crisp-edges; image-rendering: pixelated; border: 1px solid var(--line); touch-action: none; cursor: crosshair; background: #fff; }
dialog::backdrop { background: rgba(8, 12, 20, .5); backdrop-filter: blur(3px); }
dialog h2 { margin: 0 0 12px; font-size: 18px; letter-spacing: -.01em; }
dialog label { display: block; font-size: 13px; color: var(--muted); margin: 12px 0 5px; }
dialog label.check { display: flex; align-items: center; gap: 8px; color: var(--text); }
dialog label.check input { width: auto; }
dialog .row { display: flex; gap: 8px; justify-content: flex-end; margin-top: 18px; flex-wrap: wrap; }
dialog .hint { color: var(--muted); font-size: 13px; margin: 6px 0 0; }
dialog .err { color: var(--bad); font-size: 13px; margin: 8px 0 0; min-height: 1em; }
dl { margin: 12px 0 0; display: grid; grid-template-columns: auto 1fr; gap: 4px 14px; font-size: 13px; }
dt { color: var(--muted); } dd { margin: 0; overflow-wrap: anywhere; }
.menu { display: flex; flex-direction: column; gap: 8px; }
.menu button { text-align: left; padding: 9px 13px; }
.swatches { display: flex; gap: 8px; flex-wrap: wrap; }
.swatches button { display: flex; align-items: center; gap: 7px; padding: 5px 11px 5px 6px; border-radius: 20px; font-size: 13px; }
.swatches button.on { border-color: var(--accent); box-shadow: 0 0 0 1px var(--accent); }
.swatches i { width: 18px; height: 18px; border-radius: 50%; display: block; }
#rtdlg { width: min(580px, calc(100vw - 32px)); }
#trdlg { width: min(680px, calc(100vw - 32px)); }
#lgdlg { width: min(640px, calc(100vw - 32px)); }
.steps { display: flex; gap: 8px; margin-top: 14px; flex-wrap: wrap; }
.steps div { flex: 1; min-width: 150px; padding: 8px 11px; border-radius: 10px; border: 1px solid var(--line); font-size: 12.5px; color: var(--muted); }
.steps div b { display: block; font-size: 13px; color: var(--text); }
.steps div.done { border-color: var(--ok); } .steps div.done b::before { content: '✓ '; color: var(--ok); }
.steps div.fail { border-color: var(--bad); } .steps div.fail b::before { content: '✕ '; color: var(--bad); }
.steps div.wait b::before { content: '… '; }
#rbdlg { width: min(780px, calc(100vw - 32px)); }
.chain { display: flex; flex-wrap: wrap; align-items: center; gap: 6px; margin-top: 12px; font-size: 14px; }
.chain .hop { display: inline-flex; align-items: center; gap: 4px; padding: 3px 4px 3px 10px; border: 1px solid var(--line); border-radius: 16px; background: var(--panel2); }
.chain .end { padding: 3px 10px; border-radius: 16px; background: var(--sel); font-weight: 600; }
.chain .hop button { border: 0; background: none; padding: 0 6px; font-size: 15px; line-height: 1; color: var(--muted); }
.chain i { color: var(--muted); font-style: normal; }
#trmap, #lgmap, #rbmap { height: 300px; margin-top: 10px; border-radius: 12px; border: 1px solid var(--line); overflow: hidden; position: relative; z-index: 0; }
.copies { margin-top: 8px; font-size: 13px; max-height: 190px; overflow-y: auto; }
.copies div { padding: 4px 0; border-top: 1px solid var(--line); display: flex; gap: 10px; justify-content: space-between; }
.copies span:last-child { color: var(--muted); white-space: nowrap; }
.mk.mk-offer { stroke: #d9a441; fill: #d9a441; fill-opacity: .15; stroke-opacity: .8; stroke-width: 1.5; }
.mk.mk-offer:hover { fill-opacity: .6; stroke-opacity: 1; }
.mk.mk-dir { stroke: #e2e8f0; fill: #e2e8f0; fill-opacity: .12; stroke-opacity: .9; stroke-width: 1.5; stroke-dasharray: 3 3; }
.mk.mk-dir:hover { fill-opacity: .6; stroke-opacity: 1; }
.mk-seen { stroke: #ffffff; fill: #f59e0b; fill-opacity: .9; stroke-width: 2; }
.mk-seen:hover { fill: #fbbf24; fill-opacity: 1; }
#rvseen { margin-top: 10px; }
.combo { position: relative; }
#rvsug { position: absolute; left: 0; right: 0; top: calc(100% + 4px); z-index: 30; max-height: 320px; overflow-y: auto; background: var(--panel); border: 1px solid var(--line); border-radius: 10px; box-shadow: 0 8px 24px rgba(0,0,0,.18); }
#rvsug .sug { padding: 7px 12px; cursor: pointer; border-top: 1px solid var(--line); font-size: 13.5px; }
#rvsug .sug:first-child { border-top: 0; }
#rvsug .sug[aria-selected="true"] { background: var(--sel); }
#rvsug .sug b { font-weight: 600; }
#rvsug .sug code { margin-left: 8px; font-size: 12px; color: var(--muted); }
#rvsug .sug i { display: block; font-style: normal; font-size: 12px; color: var(--muted); }
#rvsug .none { padding: 9px 12px; font-size: 13px; color: var(--muted); }
.obs { max-height: 420px; overflow-y: auto; margin-top: 10px; padding: 9px 12px; border: 1px solid var(--line); border-radius: 10px; background: var(--panel2); font-size: 12.5px; }
.obs h4 { margin: 0 0 3px; font-size: 13px; }
.obs .obsnote { color: var(--muted); }
.obs .obstx { margin-top: 7px; padding-top: 7px; border-top: 1px solid var(--line); }
.obs .obstx > b { font-weight: 600; display: block; margin-top: 3px; }
.obs .obstx div { margin-top: 2px; color: var(--muted); }
.obs .obstx div.heard { color: var(--text); }
.obs a { color: var(--accent); }
#rvseen .chips, .rvnb .chips { display: flex; flex-wrap: wrap; gap: 6px; margin-top: 6px; }
#rvseen .chips button, .rvnb .chips button { font-size: 12.5px; padding: 3px 10px; border-radius: 16px; background: var(--panel2); }
#rvseen .chips button b, .rvnb .chips button b { font-weight: 600; }
.rvnb { margin-top: 6px; }
.rvnb .chips button { background: var(--panel); }
#rvseen .chips button i, .rvnb .chips button i { font-style: normal; color: var(--muted); }
.mk-ghost { stroke: #68707c; stroke-dasharray: 3 3; fill: #ffffff; fill-opacity: .9; }
.fline { stroke: #7a8494; stroke-width: 2; stroke-opacity: .7; fill: none; }
.bline { stroke: var(--accent); stroke-width: 2.5; stroke-dasharray: 6 7; fill: none; }
#rtmap { height: 260px; margin-top: 14px; border-radius: 12px; border: 1px solid var(--line); overflow: hidden; position: relative; z-index: 0; }
.rline { stroke: var(--accent); stroke-width: 3; fill: none; stroke-opacity: .85; }
.msg.in { cursor: pointer; }
#detmap { height: 190px; margin-top: 14px; border-radius: 12px; border: 1px solid var(--line); overflow: hidden; position: relative; z-index: 0; }
#detmaplink { font-size: 13px; margin: 10px 0 0; } #detmaplink a { color: var(--accent); }

#view { flex: 1; min-height: 0; display: flex; flex-direction: column; background: var(--panel); }
.viewbody { flex: 1; overflow-y: auto; padding: 16px; }
#mapview, #logview, #statsview, #nearview, #rbview { flex: 1; min-height: 0; display: flex; flex-direction: column; }
/* the route builder takes the whole window: the sidebar goes, and Back returns to it */
body.full aside { display: none; }
body.full main { display: flex; }
body.full #back { display: inline-block; }
#rvbody { flex: 1; min-height: 0; display: flex; }
#rvmap { flex: 1; min-width: 0; position: relative; z-index: 0; }
#rvside { width: clamp(360px, 36vw, 560px); flex: none; overflow-y: auto; padding: 14px 16px 24px; border-left: 1px solid var(--line); }
#rvside h3 { font-size: 14px; margin: 22px 0 6px; }
#rvside h3:first-child { margin-top: 0; }
#rvside label { display: block; font-size: 12.5px; color: var(--muted); margin: 10px 0 4px; }
#rvside .hint { color: var(--muted); font-size: 13px; margin: 6px 0 0; }
#rvside .err { color: var(--bad); font-size: 13px; margin: 10px 0 0; min-height: 1em; }
#rvside .btns { display: flex; flex-wrap: wrap; gap: 8px; margin-top: 10px; align-items: center; }
.rvblock { border: 1px solid var(--line); border-radius: 12px; background: var(--panel2); padding: 9px 10px; margin-top: 8px; }
.rvblock.busy { border-color: var(--accent); }
.rvblock.end { background: var(--sel); font-weight: 600; font-size: 14px; }
.rvhead { display: flex; align-items: center; gap: 8px; }
.rvhead button { font-size: 13px; padding: 3px 10px; flex: none; }
.rvacts { flex: none; display: flex; flex-direction: column; gap: 4px; }
.rvacts button { width: 100%; }
.rvnum { flex: none; width: 24px; height: 24px; border-radius: 50%; background: var(--accent); color: var(--accent-text); font-size: 12.5px; display: flex; align-items: center; justify-content: center; }
.rvwho { flex: 1; min-width: 0; }
.rvwho b { display: block; font-weight: 600; font-size: 14px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.rvwho span { display: block; color: var(--muted); font-size: 12.5px; }
.rvstat { margin: 7px 0 0 32px; font-size: 12.5px; color: var(--muted); font-variant-numeric: tabular-nums; }
.rvstat.good { color: var(--text); }
.rvsavedrow { display: flex; align-items: center; gap: 8px; padding: 8px 0; border-top: 1px solid var(--line); }
.rvsavedrow button { font-size: 13px; padding: 3px 10px; flex: none; }
.rvsavedrow.on b::after { content: ' · open now'; font-weight: 400; color: var(--muted); }
@media (max-width: 900px) {
  #rvbody { flex-direction: column; overflow-y: auto; }
  #rvmap { flex: none; height: 42vh; }
  #rvside { width: auto; overflow: visible; border-left: 0; border-top: 1px solid var(--line); }
}
#statsbody { flex: 1; overflow-y: auto; padding: 16px; }
#statsbody h3 { font-size: 14px; margin: 22px 0 4px; }
#statsbody .hint { color: var(--muted); font-size: 13px; margin: 0 0 10px; }
.tiles { display: grid; grid-template-columns: repeat(auto-fit, minmax(160px, 1fr)); gap: 10px; }
.tile { background: var(--panel2); border: 1px solid var(--line); border-radius: 12px; padding: 12px 14px; }
.tile b { display: block; font-size: 22px; font-weight: 650; letter-spacing: -.01em; font-variant-numeric: tabular-nums; }
.tile span { display: block; color: var(--muted); font-size: 12.5px; }
#statsview.heatfull #statsbody { padding: 0; overflow: hidden; display: flex; flex-direction: column; }
#statsview.heatfull #statsbody > :not(#heatmap) { display: none; }
#statsview.heatfull #heatmap { flex: 1; height: auto; border: 0; border-radius: 0; }
.reach { stroke: #cbd5e1; stroke-width: 2.5; stroke-dasharray: 9 7; fill: #cbd5e1; fill-opacity: .06; }
.leaflet-container { background: #090909; }
.leaflet-container .leaflet-tile-pane { filter: invert(1) hue-rotate(180deg) brightness(.85) contrast(1.1) saturate(.6); }
.heatlegend { display: flex; align-items: center; gap: 10px; margin-top: 8px; font-size: 12px; color: var(--muted); }
.heatlegend i { flex: 1; max-width: 320px; height: 10px; border-radius: 5px; display: block; background: linear-gradient(90deg, #3b4cc0, #2bb3c0, #5ad45a, #f2e33b, #f59e2c, #d7301f); }
.heatlegend b { font-weight: 400; margin-left: 14px; display: inline-flex; align-items: center; gap: 6px; }
.heatlegend b::before { content: ''; width: 26px; border-top: 2.5px dashed #1f2937; display: inline-block; }
#detroute { margin-top: 12px; border-top: 1px solid var(--line); padding-top: 4px; }
#detroute h3 { font-size: 14px; margin: 10px 0 4px; }
.routehead { font-size: 12.5px; font-weight: 600; margin: 12px 0 2px; }
.routelist { margin: 0; padding-left: 24px; font-size: 13px; line-height: 1.55; }
#heatmap { height: 380px; border-radius: 12px; border: 1px solid var(--line); overflow: hidden; position: relative; z-index: 0; }
.cols { display: flex; align-items: flex-end; gap: 2px; height: 120px; border-bottom: 1px solid var(--line); }
.cols i { flex: 1; min-height: 1px; background: var(--accent); border-radius: 4px 4px 0 0; display: block; }
.cols i:hover { filter: brightness(1.25); }
.colaxis { display: flex; justify-content: space-between; color: var(--muted); font-size: 12px; margin-top: 4px; }
.hbars > div { display: grid; grid-template-columns: 110px 1fr 64px; gap: 10px; align-items: center; font-size: 13px; padding: 3px 0; }
.hbars i { display: block; height: 10px; min-width: 2px; background: var(--accent); border-radius: 0 4px 4px 0; }
.hbars span:last-child { text-align: right; font-variant-numeric: tabular-nums; color: var(--muted); }
.tbl { border-collapse: collapse; width: 100%; font-size: 13px; }
.tbl th { text-align: left; color: var(--muted); font-weight: 600; font-size: 12px; border-bottom: 1px solid var(--line); }
.tbl th, .tbl td { padding: 6px 10px; }
.tbl tbody tr { border-top: 1px solid var(--line); }
.tbl tbody tr.link { cursor: pointer; } .tbl tbody tr.link:hover { background: var(--hover); }
.tblwrap { overflow-x: auto; }
.src { display: inline-flex; align-items: center; gap: 6px; }
.src i { width: 8px; height: 8px; border-radius: 50%; background: var(--ok); flex: none; }
.src.local i { background: none; border: 2px solid var(--muted); }
#logtbl tbody tr.local td { color: var(--muted); }
.bar { display: flex; align-items: center; gap: 8px; padding: 8px 16px; color: var(--muted); font-size: 13px; border-bottom: 1px solid var(--line); }
.bar { flex-wrap: wrap; }
.bar span { flex: 1; min-width: 160px; }
.bar input { width: 220px; padding: 4px 11px; font-size: 13px; color: var(--text); }
.star { color: var(--warn); margin-left: 5px; font-size: 12px; }
#favbtn, #mutebtn { font-size: 16px; line-height: 1; padding: 5px 9px; }
#favbtn.on, #mutebtn.on { color: var(--warn); border-color: var(--warn); }
.badge.quiet { background: var(--hover); color: var(--muted); }
.mutemark { margin-left: 5px; font-size: 11px; opacity: .7; }
.section button.fold { border: 0; background: none; padding: 0; color: inherit; font: inherit; text-transform: inherit; letter-spacing: inherit; cursor: pointer; }
.grprow { display: flex; gap: 8px; }
.grprow input { flex: 1; min-width: 0; }
.bar select { width: auto; padding: 3px 8px; font-size: 13px; color: var(--text); }
.bar button { font-size: 13px; padding: 3px 11px; color: var(--text); }
.bar button.primary { color: var(--accent-text); }
#map { flex: 1; min-height: 0; position: relative; z-index: 0; }
#maplist { flex: 1; overflow-y: auto; padding: 6px 16px; }
#maplist div { padding: 7px 0; border-bottom: 1px solid var(--line); font-size: 14px; }
#maplist a { color: var(--accent); }
.mk { stroke-width: 2; fill-opacity: .75; }
.mk-chat { stroke: #0b6bcb; fill: #4c9ff0; } .mk-rep { stroke: #9a6700; fill: #d9a441; }
.mk-other { stroke: #68707c; fill: #949ca8; } .mk-self { stroke: #1a7f37; fill: #4cc26a; }
.pop b { display: block; } .pop div { font-size: 12px; color: #555; } .pop button { margin-top: 6px; font-size: 12px; padding: 2px 8px; color: #16191d; background: #fff; }
#logmappane { height: 42%; min-height: 220px; flex: none; display: flex; flex-direction: column; border-bottom: 1px solid var(--line); }
#logmap { flex: 1; min-height: 0; position: relative; z-index: 0; }
#logmapnote { padding: 6px 16px; font-size: 13px; color: var(--muted); border-top: 1px solid var(--line); }
#logtbl tbody tr.pkt.on { background: var(--sel); }
#logwrap { flex: 1; overflow: auto; }
#logtbl { border-collapse: collapse; width: 100%; font-size: 13px; }
#logtbl th { position: sticky; top: 0; background: var(--panel); text-align: left; color: var(--muted); font-weight: 600; font-size: 12px; border-bottom: 1px solid var(--line); }
#logtbl th, #logtbl td { padding: 6px 12px; white-space: nowrap; vertical-align: top; }
#logtbl td.wrap { white-space: normal; overflow-wrap: anywhere; min-width: 140px; }
#logtbl tbody tr.pkt { cursor: pointer; border-top: 1px solid var(--line); }
#logtbl tbody tr.pkt:hover { background: var(--hover); }
#logtbl tr.raw td { white-space: normal; overflow-wrap: anywhere; color: var(--muted); font: 12px/1.5 ui-monospace, Menlo, Consolas, monospace; padding-top: 0; }
.num { text-align: right; font-variant-numeric: tabular-nums; }
#trout { margin-top: 10px; font-size: 14px; }
#trout div { padding: 5px 0; border-top: 1px solid var(--line); display: flex; gap: 10px; justify-content: space-between; }
#trout div.msg1 { color: var(--muted); display: block; }
#trout div.bad { color: var(--bad); display: block; }

@media (max-width: 720px) {
  aside { width: 100%; border-right: 0; }
  main { display: none; }
  body.conv aside { display: none; }
  body.conv main { display: flex; }
  #back { display: inline-block; }
  #radio { display: none; }
  header { padding: 10px 12px; }
}
</style>
</head>
<body>
<div id="app">
  <header>
    <div class="logo" aria-hidden="true">M</div>
    <h1 id="nodename">MeshCore</h1>
    <div id="status"><i class="dot" id="dot"></i><span id="statustext">Connecting…</span><span id="radio"></span></div>
    <button id="yagibtn" hidden title="Yagi mode: send through the directional antenna">Yagi: off</button>
    <button id="routebtn" title="Build a route one repeater at a time, testing each step with a trace or a login">Route builder</button>
    <button id="advbtn" title="Announce this node to the mesh">Advertise</button>
    <button id="setbtn" title="Node settings">Settings</button>
  </header>
  <div id="banner"><span id="bannertext"></span><button id="bannerbtn" hidden></button></div>
  <div id="body">
    <aside>
      <nav id="tabs" role="tablist" aria-label="Sections">
        <button role="tab" data-tab="channels">Channels</button>
        <button role="tab" data-tab="contacts">Contacts</button>
        <button role="tab" data-tab="mesh">Mesh</button>
      </nav>
      <input id="listsearch" type="search" placeholder="Search by name or node ID" autocomplete="off" spellcheck="false" aria-label="Search channels, contacts and nodes by name or ID">
      <div id="list" role="tabpanel"></div>
    </aside>
    <main>
      <div id="placeholder">Pick a channel or contact to start chatting.</div>
      <div id="convhead" hidden>
        <button class="plain" id="back" aria-label="Back to list">‹ Back</button>
        <div class="who"><div class="name" id="convname"></div><div class="sub" id="convsub"></div></div>
        <button id="mutebtn" title="Mute this channel" aria-label="Mute this channel" hidden>🔔</button>
        <button id="favbtn" title="Pin to the top of the list" aria-label="Pin to the top of the list">☆</button>
        <button id="convmenu">Details</button>
      </div>
      <div id="nodebar" hidden>
        <span id="nodestate"></span>
        <button id="nblogin">Log in</button>
        <button id="nbstatus" title="Ask the node for its status">Status</button>
        <button id="nbtelem" title="Ask the node for its sensor readings">Telemetry</button>
        <button id="nbdrop" title="Remove the stored route to this node. The next login, status or telemetry request is then sent as a flood, and the answer teaches the node a fresh route.">Drop route</button>
        <button id="nbtrace">Trace route</button>
        <button id="nbdirect" title="Check whether this node answers a packet sent straight to it, with no repeater in between">Direct test</button>
      </div>
      <div id="routepanel" hidden>
        <div class="bar"><span id="routenote"></span><button id="routeuse" hidden title="Store the way its latest advert came, turned round, as the route to this node">Use the advert route</button><button id="routebuild" title="Choose the repeaters a packet should go through, test the route, and store it">Build a route</button><button id="routetoggle">Hide map</button></div>
        <div id="routemap"></div>
        <div id="routeinfo" class="copies"></div>
      </div>
      <div id="msgs" hidden></div>
      <div id="view" hidden>
        <div id="mapview" hidden>
          <div class="bar"><span id="mapnote"></span>
            <label for="mapheard">Heard</label>
            <select id="mapheard" title="Show only nodes whose advert was heard this recently">
              <option value="0">at any time</option>
              <option value="3600">in the last hour</option>
              <option value="21600">in the last 6 hours</option>
              <option value="86400">in the last 24 hours</option>
              <option value="259200">in the last 3 days</option>
              <option value="604800">in the last 7 days</option>
              <option value="2592000">in the last 30 days</option>
            </select>
            <button id="mapfit">Show all</button></div>
          <div id="map"></div>
          <div id="maplist" hidden></div>
        </div>
        <div id="logview" hidden>
          <div class="bar"><span id="lognote"></span><input id="logsearch" type="search" placeholder="Search the log" autocomplete="off" spellcheck="false" aria-label="Search the packet log"><button id="logolder" title="Fetch the newest two log files the node has on disk, a few days of a busy mesh. The node itself keeps a few months.">Load older</button><button id="logair" title="Hide packets that came from the repeater on this machine">Radio only</button><button id="logmapbtn">Show map</button><button id="logpause">Pause</button><button id="logclear">Clear</button></div>
          <div id="logmappane" hidden><div id="logmap"></div><div id="logmapnote"></div></div>
          <div id="logwrap"><table id="logtbl">
            <thead><tr><th>Time</th><th title="Who this radio heard transmit the packet. Packets from the repeater on this machine were not heard by the radio.">Heard from</th><th>Type</th><th>Route</th><th title="Flood: the repeaters that carried it so far. Direct: the hops still to go.">Path</th><th>Details</th><th class="num" title="Packets tagged Yagi + vertical were heard by both antennas: V is the vertical antenna's figure, Y the Yagi's. Yagi only: the figure is the Yagi's.">SNR</th><th class="num">RSSI</th><th class="num">Bytes</th></tr></thead>
            <tbody id="logrows"></tbody>
          </table></div>
        </div>
        <div id="rbview" hidden>
          <div class="bar"><span id="rvnote"></span><button id="rvnew">New route</button><button id="rvsave" class="primary">Save route</button></div>
          <div id="rvbody">
            <div id="rvmap"></div>
            <div id="rvside">
              <h3>Route</h3>
              <label for="rvname">Name</label>
              <input id="rvname" maxlength="60" autocomplete="off" placeholder="For example: South to Connecticut">
              <div id="rvblocks"></div>
              <div class="btns"><button id="rvall" title="Trace block 1, then blocks 1 to 2, and so on, stopping at the first that fails">Trace each block in turn</button><button id="rvwhole" title="One trace out to the last block and back">Trace the whole route</button></div>
              <label for="rvloop" style="display:flex;align-items:center;gap:8px;margin-top:8px;color:var(--text)" title="Repeats the trace you start, a few seconds apart, until this is unticked"><input type="checkbox" id="rvloop" style="width:auto"> Keep tracing until this is unticked</label>
              <p class="err" id="rverr"></p>
              <button id="rvstop" hidden>Stop waiting</button>
              <div id="rvobs" class="obs" hidden></div>
              <h3>Add the next block</h3>
              <p class="hint">Click a circle on the map, or choose here. Each block has to be able to hear the one before it, so test each one before adding the next. Solid amber circles are repeaters seen passing traffic with the last block: the bigger, the more often.</p>
              <p class="hint" id="rvdirnote"></p>
              <div id="rvseen"></div>
              <label for="rvfind">Find a repeater by name, or by the start of its key (a path tag such as 60 or 6079be)</label>
              <div class="combo">
                <input id="rvfind" autocomplete="off" spellcheck="false" role="combobox" aria-autocomplete="list" aria-controls="rvsug" aria-expanded="false" placeholder="Name or tag">
                <div id="rvsug" role="listbox" hidden></div>
              </div>
              <p class="hint">Contacts come first, then repeaters from the online map. Up and down arrows move through the list; Enter or a click adds the block.</p>
              <h3>Test the route</h3>
              <label for="rvsize">Tag size for the whole route</label>
              <select id="rvsize"><option value="1">1 byte: works with every firmware, but many repeaters share a tag</option><option value="2">2 bytes</option><option value="3">3 bytes: least likely to be answered by the wrong repeater</option></select>
              <p class="hint" id="rvsizenote"></p>
              <p class="hint">Trace on a block sends a packet out through every block up to it and back, and records how well each one heard the one before. Log in stores the blocks before it as the route to that repeater on the node, then logs in along them. Check asks the repeater its name along those same blocks and tells it to answer back the same way: it needs no password, and tests both directions of the route.</p>
              <h3>Use the route</h3>
              <label for="rvdest">Store it on the node as the route to</label>
              <select id="rvdest"></select>
              <div class="btns"><button id="rvstore">Store route</button></div>
              <h3>Saved routes</h3>
              <p class="hint">A saved route keeps its blocks and their test results on the node. Once saved, new test results are added to it by themselves.</p>
              <div id="rvsaved"></div>
            </div>
          </div>
        </div>
        <div id="nearview" hidden>
          <div class="bar"><span id="nearnote"></span><button id="neargo">Ask who can hear this radio</button></div>
          <div class="viewbody">
            <div class="tblwrap"><table class="tbl">
              <thead><tr><th>Repeater</th><th class="num">It heard you at</th><th class="num">You heard it at</th><th>Node ID</th><th></th></tr></thead>
              <tbody id="nearrows"></tbody>
            </table></div>
            <p class="hint" style="color:var(--muted);font-size:13px;margin-top:14px">This sends one short packet that is not passed on by anyone. Every repeater that hears it first-hand replies with how well it heard it, after a short random wait so the replies do not collide. Repeaters answer at most four such requests every two minutes, and ones set to stay hidden do not answer at all. A repeater that is missing may simply have lost the request or the reply: ask again after a minute.</p>
          </div>
        </div>
        <div id="statsview" hidden>
          <div class="bar"><span id="statsnote"></span><button id="heatfull">Full-page heat map</button><button id="statsrefresh">Refresh</button><button id="statsreset">Reset</button></div>
          <div id="statsbody">
            <div class="tiles" id="tiles"></div>
            <h3>Where the radio hears from</h3>
            <p class="hint" id="heatnote"></p>
            <p class="hint" id="reachnote"></p>
            <div id="heatmap"></div>
            <div class="heatlegend"><span>fewer packets</span><i></i><span>more packets</span><b>estimated reach</b></div>
            <h3>Heard directly from</h3>
            <p class="hint">The node whose transmission this radio received: the last repeater a packet came through, or its sender when no repeater was involved.</p>
            <div class="tblwrap"><table class="tbl">
              <thead><tr><th>Node</th><th>Heard as</th><th class="num">Packets</th><th class="num">Avg SNR</th><th class="num">Avg RSSI</th><th>Last heard</th></tr></thead>
              <tbody id="heardrows"></tbody>
            </table></div>
            <h3>Packets heard per hour, last 24 hours</h3>
            <div class="cols" id="hours"></div>
            <div class="colaxis" id="hoursaxis"></div>
            <h3>Packets heard, by type</h3>
            <div class="hbars" id="types"></div>
          </div>
        </div>
      </div>
      <div id="note" hidden></div>
      <form id="composer" hidden>
        <textarea id="text" rows="1" placeholder="Message" autocomplete="off"></textarea>
        <span id="count"></span>
        <button type="button" id="picbtn" title="Draw a picture and send it">Picture</button>
        <button class="primary" id="send">Send</button>
      </form>
    </main>
  </div>
</div>

<dialog id="picdlg">
  <h2>Picture</h2>
  <div class="picrow">
    <div><label for="picsize">Size</label>
      <select id="picsize"><option value="8">8 × 8</option><option value="16">16 × 16</option><option value="24">24 × 24</option><option value="32">32 × 32</option><option value="48">48 × 48</option><option value="64">64 × 64</option></select></div>
    <div><label for="picprof">Colours</label>
      <select id="picprof"><option value="mono">2 (black and white)</option><option value="master4">4 greys</option><option value="master8">8 colours</option><option value="master16">16 colours</option></select></div>
  </div>
  <span class="piclbl" id="piccollbl">Colour</span>
  <div id="picpal" role="group" aria-labelledby="piccollbl"></div>
  <div class="pictools">
    <button type="button" id="picpen" aria-pressed="true">Pen</button>
    <button type="button" id="piceraser" aria-pressed="false">Eraser</button>
    <button type="button" id="picfill" aria-pressed="false">Fill</button>
    <button type="button" id="picclear">Clear</button>
    <button type="button" id="picundo">Undo</button>
  </div>
  <canvas id="picgrid" tabindex="0" role="img" aria-label="Drawing" width="16" height="16"></canvas>
  <label for="picfile">Upload image</label>
  <input type="file" id="picfile" accept="image/*">
  <p class="hint" id="piccount" aria-live="polite"></p>
  <p class="err" id="picwhy" role="status"></p>
  <div class="row"><button type="button" data-close>Close</button><button type="button" class="primary" id="picsend">Send</button></div>
</dialog>

<dialog id="logindlg">
  <form method="dialog" id="loginform">
    <h2>Password</h2>
    <p class="hint">This node's web page is password protected (web_password in companion.ini).</p>
    <label for="loginkey">Password</label>
    <input id="loginkey" type="password" autocomplete="current-password">
    <p class="err" id="loginerr"></p>
    <div class="row"><button class="primary">Connect</button></div>
  </form>
</dialog>

<dialog id="advdlg">
  <h2>Advertise this node</h2>
  <p class="hint">An advert tells other nodes your name and public key so they can message you.</p>
  <div class="menu" style="margin-top:14px">
    <button data-flood="0">To direct neighbours only</button>
    <button data-flood="1">To the whole mesh (flood)</button>
  </div>
  <div class="row"><button data-close>Cancel</button></div>
</dialog>

<dialog id="setdlg">
  <form method="dialog" id="setform">
    <h2>Node settings</h2>
    <label for="setname">Name shown to other nodes</label>
    <input id="setname" maxlength="31">
    <label for="setpos">Where this node is, as latitude, longitude. Optional: it puts this node on the maps, and stays on the node unless location sharing is turned on.</label>
    <input id="setpos" placeholder="51.5007, -0.1246" autocomplete="off" spellcheck="false">
    <label for="setloc">Share this node's position with the mesh</label>
    <select id="setloc">
      <option value="0">Never: nothing about its position is transmitted</option>
      <option value="3">Generalised: rounded to about 10 km, in its adverts</option>
      <option value="2">Generalised: rounded to about 1 km, in its adverts</option>
    </select>
    <p class="hint" id="setlocnote"></p>
    <label for="sethash">Path tag size on the packets this node sends. Larger tags make repeaters easier to tell apart, at a few more bytes per hop.</label>
    <select id="sethash"><option value="0">1 byte</option><option value="1">2 bytes</option><option value="2">3 bytes</option></select>
    <label for="setacks">Acknowledgements this node sends when a direct message reaches it</label>
    <select id="setacks"><option value="0">One</option><option value="1">Two: a second copy follows the first</option></select>
    <p class="hint">An acknowledgement that gets lost makes the sender think the message never arrived, and send it again. A second copy costs a little airtime and makes that less likely on long routes. It covers what this node confirms to others; the same setting on their node covers what they confirm to you.</p>
    <label for="settries">When a direct message along a stored route is not acknowledged</label>
    <select id="settries">
      <option value="3">Try the route 3 times, then remove it and flood</option>
      <option value="4">Try the route 4 times, then remove it and flood</option>
      <option value="5">Try the route 5 times, then remove it and flood</option>
      <option value="0">Keep the route: try it 3 times and give up, never flood</option>
    </select>
    <p class="hint">After the route is removed the message is flooded up to 2 times, and the answer to a flood teaches the node a new route. A contact with no stored route is flooded up to 3 times. This choice takes effect at once and is kept on the node, so it is the same on every device.</p>
    <p class="err" id="seterr"></p>
    <div class="row" style="justify-content:flex-start;margin-top:10px">
      <button class="primary" id="setsave">Save these settings</button>
      <button type="button" id="setposhost" hidden>Use the repeater's position</button>
    </div>

    <fieldset>
      <legend>Radio settings, shared with the repeater</legend>
      <p class="hint" id="radionote"></p>
      <div id="rhostrow" hidden>
        <label for="rhost">Which node is the repeater on this machine?</label>
        <select id="rhost"></select>
      </div>
      <div class="grid2">
        <div><label for="rfreq">Frequency (MHz)</label><input id="rfreq" inputmode="decimal" autocomplete="off"></div>
        <div><label for="rbw">Bandwidth (kHz)</label><input id="rbw" inputmode="decimal" autocomplete="off"></div>
        <div><label for="rsf">Spreading factor</label><select id="rsf"><option>5</option><option>6</option><option>7</option><option>8</option><option>9</option><option>10</option><option>11</option><option>12</option></select></div>
        <div><label for="rcr">Coding rate</label><select id="rcr"><option value="5">4/5</option><option value="6">4/6</option><option value="7">4/7</option><option value="8">4/8</option></select></div>
        <div><label for="rtx">Transmit power (dBm)</label><input id="rtx" inputmode="numeric" autocomplete="off"></div>
        <div><label for="rhash">Repeater's path tag size</label><select id="rhash"><option value="">not read yet</option><option value="0">1 byte</option><option value="1">2 bytes</option><option value="2">3 bytes</option></select></div>
      </div>
      <label class="check"><input type="checkbox" id="rcohost"> Have the repeater re-broadcast this node's own flood packets</label>
      <p class="hint" id="rcohostnote"></p>
      <p class="err" id="radioerr"></p>
      <div class="row" style="justify-content:flex-start">
        <button type="button" id="radiologin" hidden>Log in to the repeater</button>
        <button type="button" id="radioapply">Apply to the repeater</button>
        <button type="button" id="radioreboot" hidden>Restart the repeater</button>
      </div>
    </fieldset>

    <label>Colour scheme</label>
    <div class="swatches" id="themes"></div>
    <label for="setmode">Appearance</label>
    <select id="setmode"><option value="auto">Match this device</option><option value="light">Light</option><option value="dark">Dark</option></select>
    <label>Online node directory</label>
    <p class="hint" id="dirnote" style="margin:0 0 6px"></p>
    <div class="row" style="justify-content:flex-start"><button type="button" id="dirfetch">Fetch it now</button></div>
    <dl id="info"></dl>
    <div class="row"><button type="button" data-close>Close</button></div>
  </form>
</dialog>

<dialog id="chdlg">
  <form method="dialog" id="chform">
    <h2>Add channel</h2>
    <label for="chname">Name</label>
    <input id="chname" maxlength="31" placeholder="#hashtag or a private name">
    <p class="hint" id="chhint"></p>
    <div id="chsecretrow">
      <label for="chsecret">Secret key (32 hex characters). Everyone in the channel needs the same key.</label>
      <input id="chsecret" spellcheck="false" autocomplete="off">
      <div class="row" style="justify-content:flex-start;margin-top:8px"><button type="button" id="chgen">Generate a new key</button></div>
    </div>
    <p class="err" id="cherr"></p>
    <div class="row"><button type="button" data-close>Cancel</button><button class="primary">Add</button></div>
  </form>
</dialog>

<dialog id="acdlg">
  <form method="dialog" id="acform">
    <h2>Add contact</h2>
    <label for="ackey">Public key (64 hex characters), the start of one, or a meshcore:// contact link</label>
    <input id="ackey" spellcheck="false" autocomplete="off" autocapitalize="off">
    <p class="hint" id="achint"></p>
    <div id="acmanual">
      <label for="acname">Name</label>
      <input id="acname" maxlength="31" placeholder="What to call it">
      <label for="actype">Kind of node</label>
      <select id="actype"><option value="1">Person (chat)</option><option value="2">Repeater</option><option value="3">Room server</option><option value="4">Sensor</option></select>
    </div>
    <p class="err" id="acerr"></p>
    <div class="row"><button type="button" data-close>Cancel</button><button class="primary" id="acgo">Add</button></div>
  </form>
</dialog>

<dialog id="detdlg">
  <h2 id="detname"></h2>
  <dl id="detinfo"></dl>
  <div id="detmap" hidden></div>
  <p id="detmaplink" hidden></p>
  <div id="detroute" hidden></div>
  <div class="menu" id="detactions" style="margin-top:14px"></div>
  <div class="row"><button data-close>Close</button></div>
</dialog>

<dialog id="rbdlg">
  <h2 id="rbname"></h2>
  <p class="hint">Choose the repeaters a packet should pass through, in order, starting from this node. Each one has to be able to hear the next. Pick them from the list, or click the hollow circles on the map: those are the other repeaters this node knows a position for. Trace the route to test it; store it to make messages, logins and requests to this node follow it.</p>
  <div id="rbchain" class="chain"></div>
  <div class="grid2">
    <div><label for="rbpick">Add a repeater</label><select id="rbpick"></select></div>
    <div><label for="rbtag">…or a path tag, 2 to 6 hex characters</label><input id="rbtag" autocomplete="off" spellcheck="false" placeholder="60 or 6079be"></div>
  </div>
  <div class="row" style="justify-content:flex-start;margin-top:10px;align-items:center">
    <button type="button" id="rbadd">Add to the route</button>
    <button type="button" id="rbstored">Start from the stored route</button>
    <button type="button" id="rbclear">Clear</button>
    <span style="margin-left:auto;font-size:13px;color:var(--muted)">Tag size <select id="rbsize" style="width:auto;padding:4px 8px"><option value="1">1 byte</option><option value="2">2 bytes</option><option value="3">3 bytes</option></select></span>
  </div>
  <div id="rbmap" hidden></div>
  <p class="err" id="rberr"></p>
  <div id="rbout" class="copies"></div>
  <div id="rbobs" class="obs" hidden></div>
  <div class="row"><button data-close>Close</button><button id="rbtrace">Trace it</button><button class="primary" id="rbuse">Use this route</button></div>
</dialog>

<dialog id="rtdlg">
  <h2>How this message reached you</h2>
  <dl id="rtinfo"></dl>
  <div id="rtmap" hidden></div>
  <p class="hint" id="rtnote"></p>
  <div class="menu" id="rtactions" style="margin-top:14px"></div>
  <div class="row"><button data-close>Close</button></div>
</dialog>

<dialog id="lgdlg">
  <form method="dialog" id="lgform">
    <h2 id="lgname"></h2>
    <p class="hint">The admin password gives management access: you can send the node commands. The guest password, or no password where the node allows it, gives read-only access to its status and telemetry.</p>
    <label for="lgpw">Password</label>
    <input id="lgpw" type="password" maxlength="15" autocomplete="off">
    <label class="check"><input type="checkbox" id="lgkeep"> Remember it in this browser</label>
    <p class="err" id="lgerr"></p>
    <div id="lgflood" hidden>
      <div class="steps" id="lgsteps"></div>
      <p class="hint" id="lgfnote"></p>
      <div id="lgmap" hidden></div>
      <div id="lgfl" class="copies"></div>
    </div>
    <div id="lgobs" class="obs" hidden></div>
    <div class="row"><button type="button" data-close>Close</button><button type="button" id="lgdrop" title="Remove the stored route to this node, so the login is sent as a flood">Drop route</button><button class="primary" id="lggo">Log in</button></div>
  </form>
</dialog>

<dialog id="trdlg">
  <h2 id="trname"></h2>
  <p class="hint" id="trroute"></p>
  <div id="trout"></div>
  <div id="trflood" hidden>
    <p class="hint" id="trfnote"></p>
    <div id="trmap" hidden></div>
    <div id="trfl" class="copies"></div>
  </div>
  <div id="trobs" class="obs" hidden></div>
  <p class="hint">Trace sends one packet along the route and back, and each repeater reports how well it heard it. Discover floods a request across the mesh to find a route.</p>
  <div class="row"><button data-close>Close</button><button id="trdisc">Discover route</button><button class="primary" id="trgo">Trace</button></div>
</dialog>

<script>
'use strict';
// MeshCore companion web client. Speaks the companion protocol (the same frames an app sends
// over BLE) through a WebSocket: one binary message per frame.

const $ = (id) => document.getElementById(id);
const enc = new TextEncoder(), dec = new TextDecoder();
const toHex = (u8) => Array.from(u8, (b) => b.toString(16).padStart(2, '0')).join('');
const fromHex = (s) => new Uint8Array((s.match(/../g) || []).map((h) => parseInt(h, 16)));
const nowSecs = () => Math.floor(Date.now() / 1000);

const CMD = { APP_START: 1, SEND_TXT: 2, SEND_CHAN_TXT: 3, GET_CONTACTS: 4, SELF_ADVERT: 7, SET_NAME: 8, SYNC_NEXT: 10, SET_LATLON: 14, SET_OTHER: 38, SET_HASH_MODE: 61,
              RESET_PATH: 13, REMOVE_CONTACT: 15, DEVICE_QUERY: 22, LOGIN: 26, STATUS: 27, LOGOUT: 29, GET_CHANNEL: 31, SET_CHANNEL: 32, TRACE: 36, TELEMETRY: 39, ANON_REQ: 57, DISCOVER: 52, BINARY_REQ: 50, IMPORT_CONTACT: 18, CONTROL: 55, ADD_CONTACT: 9 };
const RESP = { OK: 0, ERR: 1, CONTACTS_START: 2, CONTACT: 3, END_CONTACTS: 4, SELF_INFO: 5, SENT: 6, CONTACT_MSG: 7, CHAN_MSG: 8,
               NO_MORE: 10, DEVICE_INFO: 13, CONTACT_MSG_V3: 16, CHAN_MSG_V3: 17, CHANNEL_INFO: 18 };
const PUSH = { ADVERT: 0x80, PATH_UPDATED: 0x81, SEND_CONFIRMED: 0x82, MSG_WAITING: 0x83, LOGIN_OK: 0x85, LOGIN_FAIL: 0x86, STATUS: 0x87, LOG_RX: 0x88, TRACE: 0x89, NEW_ADVERT: 0x8A, TELEMETRY: 0x8B, PATH_DISC: 0x8D, CONTROL: 0x8E, CONTACT_DELETED: 0x8F,
               LOG_RX_LOCAL: 0xF1, WEB_HISTORY: 0xF2, LOG_RX_SRC: 0xF5 };   // added by this node's web interface: the packet is from the co-hosted node; one history line; a packet the Yagi heard (alone or with the vertical antenna)
const TYPE_NAMES = { 1: 'Chat', 2: 'Repeater', 3: 'Room server', 4: 'Sensor' };
const MAX_TEXT_BYTES = 150;     // firmware limit is 160 including the "name: " prefix on channels
// What this page and the node's web service agree on. Bumped there (WEB_PAGE_REV) and here together
// whenever it changes: a page left open across an update reloads itself.
const PAGE_REV = 20;
const KEEP_PER_CONV = 300;
const KEEP_LOG = 3000;   // packets held by the page; the node keeps far more on disk
const LOG_ROWS = 1000;   // rows drawn at once: a search narrows down the rest
const PKT_TYPES = { 0: 'Request', 1: 'Response', 2: 'Text', 3: 'Ack', 4: 'Advert', 5: 'Channel text', 6: 'Channel data', 7: 'Anon request',
                    8: 'Path', 9: 'Trace', 10: 'Multipart', 11: 'Control', 15: 'Raw' };
const ROUTES = ['Flood, scoped', 'Flood', 'Direct', 'Direct, scoped'];
const LEAFLET = 'https://unpkg.com/leaflet@1.9.4/dist/leaflet';
const VIEWS = {
  'v:map': ['Map', 'Where nodes say they are', 'Positions that nodes have advertised', '◎'],
  'v:log': ['Packet log', 'Everything the radio hears, live', 'Packets as they arrive', '≡'],
  'v:route': ['Route builder', 'Build and test a route one block at a time', 'Add a repeater, test the route that far, then add the next', '⇢'],
  'v:near': ['In direct range', 'Repeaters that answer this radio with nothing in between', 'A zero-hop request: only repeaters that hear this radio directly reply', '⌖'],
  'v:stats': ['Metrics', 'Totals, and where the radio hears from', 'What this radio has heard since counting began', '∑'],
};
const isView = (id) => !!id && id.startsWith('v:');

class Writer {
  constructor() { this.a = []; }
  u8(v) { this.a.push(v & 255); return this; }
  u32(v) { for (let i = 0; i < 4; i++) this.a.push((v >>> (i * 8)) & 255); return this; }
  bytes(b) { for (const v of b) this.a.push(v); return this; }
  str(s) { return this.bytes(enc.encode(s)); }
  fixed(s, n) { const b = enc.encode(s).slice(0, n - 1); this.bytes(b); for (let i = b.length; i < n; i++) this.a.push(0); return this; }
  done() { return new Uint8Array(this.a); }
}
class Reader {
  constructor(u8) { this.b = u8; this.i = 0; this.dv = new DataView(u8.buffer, u8.byteOffset, u8.byteLength); }
  get left() { return this.b.length - this.i; }
  u8() { return this.b[this.i++]; }
  i8() { return this.dv.getInt8(this.i++); }
  u16() { const v = this.dv.getUint16(this.i, true); this.i += 2; return v; }
  u32() { const v = this.dv.getUint32(this.i, true); this.i += 4; return v; }
  i32() { const v = this.dv.getInt32(this.i, true); this.i += 4; return v; }
  bytes(n) { const v = this.b.slice(this.i, this.i + n); this.i += n; return v; }
  cstr(n) { const raw = this.bytes(n); const z = raw.indexOf(0); return dec.decode(z < 0 ? raw : raw.slice(0, z)); }
  rest() { return dec.decode(this.bytes(this.left)); }
}

// SHA-256 (crypto.subtle is not available on a plain-http LAN page)
function sha256(data) {
  const K = [], H = [], isPrime = (n) => { for (let f = 2; f * f <= n; f++) if (n % f === 0) return false; return true; };
  const frac = (x) => ((x - Math.floor(x)) * 4294967296) | 0;
  for (let n = 2; K.length < 64; n++) if (isPrime(n)) { if (H.length < 8) H.push(frac(Math.sqrt(n))); K.push(frac(Math.cbrt(n))); }
  const len = data.length, padded = new Uint8Array(((len + 9 + 63) >> 6) << 6);
  padded.set(data); padded[len] = 0x80;
  const dv = new DataView(padded.buffer);
  dv.setUint32(padded.length - 4, len * 8, false);
  const w = new Int32Array(64), rotr = (x, n) => (x >>> n) | (x << (32 - n));
  for (let off = 0; off < padded.length; off += 64) {
    for (let i = 0; i < 16; i++) w[i] = dv.getInt32(off + i * 4, false);
    for (let i = 16; i < 64; i++) {
      const s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >>> 3);
      const s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >>> 10);
      w[i] = (w[i - 16] + s0 + w[i - 7] + s1) | 0;
    }
    let [a, b, c, d, e, f, g, h] = H;
    for (let i = 0; i < 64; i++) {
      const t1 = (h + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i]) | 0;
      const t2 = ((rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c))) | 0;
      h = g; g = f; f = e; e = (d + t1) | 0; d = c; c = b; b = a; a = (t1 + t2) | 0;
    }
    H[0] = (H[0] + a) | 0; H[1] = (H[1] + b) | 0; H[2] = (H[2] + c) | 0; H[3] = (H[3] + d) | 0;
    H[4] = (H[4] + e) | 0; H[5] = (H[5] + f) | 0; H[6] = (H[6] + g) | 0; H[7] = (H[7] + h) | 0;
  }
  const out = new Uint8Array(32), odv = new DataView(out.buffer);
  H.forEach((v, i) => odv.setInt32(i * 4, v, false));
  return out;
}

// ---------------------------------------------------------------- state

const state = {
  key: '',              // web password
  self: null,           // { pubkey, name, freq, bw, sf, cr, txPower }
  device: null,         // { fwVer, maxChannels, model, version, buildDate }
  contacts: new Map(),  // pubkey hex -> contact
  advRoutes: new Map(), // pubkey hex -> { t, len, path }: the repeaters its latest advert came through
  channels: [],         // by slot index: { idx, name, secret(hex) }
  convs: {},            // conversation id -> { msgs: [], unread, read }
  sel: null,            // selected conversation id
  online: false,
  rxCount: 0,
  routes: {},           // conversation id -> what the last successful login, trace and discovery found
  saved: {},            // id -> a route saved from the route builder, with its test results
  cohost: '',           // public key (hex) of the repeater on this machine, once the node has identified it
  query: '',            // what is typed in the sidebar search
  favs: new Set(),      // conversation ids pinned to the top of their list
  mutes: new Set(),     // conversation ids whose new messages are not counted in the badges or the title
  groups: new Map(),    // conversation id -> the name of the group it is listed under
  logins: {},           // pubkey hex -> { admin, at } for nodes we have logged in to
  theme: 'ocean', mode: 'auto',
  tab: 'channels',      // which sidebar section is showing: channels, contacts or mesh
  log: [],              // packets heard since the page loaded, newest last
  radioOk: true,
  yagi: { configured: false, ok: false, mode: false, active: false, error: '' },   // the optional directional radio; mode is kept on the node
  routeTries: 4,        // tries along a stored route before it is removed (0: never); kept on the node, for every device
};

// History is kept on the node (web_history.jsonl), so it is the same in every browser and survives
// closing the page. It is a log: one JSON line per message, a later line with the same id replaces
// an earlier one, and { c, del } forgets a conversation. Only the node writes the file: the page's
// lines go through it and come back numbered ("s"). Messages that carry ob: 1 are delivered by the
// node, which writes every step of their state and sends it here as it happens (0xF2). Messages that
// arrive are filed by the node as well, with or without this page open (also 0xF2). Only unread
// counts stay in this browser.
function storeKey() { return 'mcweb:' + toHex(state.self.pubkey.slice(0, 6)); }
const apiUrl = (path, extra) => path + '?key=' + encodeURIComponent(state.key) + (extra || '');
const newId = () => toHex(crypto.getRandomValues(new Uint8Array(6)));
const msgLine = (m) => JSON.stringify({ c: m.cid, m }, (k, v) => (k === 'timer' || k === 'cid' ? undefined : v));

// Lines the node pushes (0xF2) while the history is still being read are kept until it has been
// read: those it already contained (s up to X-History-Seq) are then skipped, the rest applied.
let histLoaded = false, histBuf = [], histSeq = 0;
const seenKey = () => storeKey() + ':seen';
// the newest history line this browser has had applied; lines after it are news the next time the page opens
function markSeen(s) {
  if (typeof s !== 'number') return;
  try { if (s > (Number(localStorage.getItem(seenKey())) || 0)) localStorage.setItem(seenKey(), String(s)); } catch (e) { }
}

async function loadHistory() {
  if (!await flushOutbox()) throw new Error('history unavailable');   // store what an interrupted session still owes first
  const r = await fetch(apiUrl('/api/history'), { cache: 'no-store' });
  if (!r.ok) throw new Error('history unavailable');
  const seq = Number(r.headers.get('X-History-Seq')) || 0;
  let seen = null;   // the newest line this browser has had before; none recorded: nothing counts as new
  try { const v = localStorage.getItem(seenKey()); if (v !== null && /^\d+$/.test(v)) seen = Number(v); } catch (e) { }
  const convs = {}, favs = new Set(), mutes = new Set(), groups = new Map(), routes = {}, saved = {}, fresh = {};
  let lines = 0;
  for (const line of (await r.text()).split('\n')) {
    if (!line) continue;
    lines++;
    let rec;
    try { rec = JSON.parse(line); } catch (e) { continue; }   // a torn last line after a crash
    if (!rec || typeof rec.c !== 'string') continue;
    if (rec.del) { delete convs[rec.c]; delete routes[rec.c]; delete fresh[rec.c]; favs.delete(rec.c); mutes.delete(rec.c); groups.delete(rec.c); continue; }
    if ('fav' in rec) { if (rec.fav) favs.add(rec.c); else favs.delete(rec.c); continue; }
    if ('mute' in rec) { if (rec.mute) mutes.add(rec.c); else mutes.delete(rec.c); continue; }
    if ('grp' in rec) { const g = groupName(rec.grp); if (g) groups.set(rec.c, g); else groups.delete(rec.c); continue; }
    if (rec.sr && typeof rec.sr.id === 'string') {   // a route saved from the route builder, or its deletion
      if (rec.sr.del) delete saved[rec.sr.id]; else if (Array.isArray(rec.sr.hops)) saved[rec.sr.id] = rec.sr;
      continue;
    }
    if (rec.rt && typeof rec.rt.k === 'string') { (routes[rec.c] || (routes[rec.c] = {}))[rec.rt.k] = rec.rt; continue; }
    if (!rec.m || typeof rec.m.id !== 'string') continue;
    const cv = convs[rec.c] || (convs[rec.c] = { msgs: [], ids: new Map() });
    const old = cv.ids.get(rec.m.id);
    if (old) Object.assign(old, rec.m);
    else {
      cv.ids.set(rec.m.id, rec.m); cv.msgs.push(rec.m);
      // an incoming message the node filed after the last line this browser knew of: unread here
      if (rec.m.d === 'i' && seen !== null && typeof rec.s === 'number' && rec.s > seen) fresh[rec.c] = (fresh[rec.c] || 0) + 1;
    }
  }

  let migrated = false;
  if (!lines) {   // first run with history on the node: bring over what this browser had saved
    try {
      const old = JSON.parse(localStorage.getItem(storeKey())) || {};
      for (const [id, c] of Object.entries(old)) {
        if (!c || !Array.isArray(c.msgs) || !c.msgs.length) continue;
        convs[id] = { msgs: c.msgs };
        for (const m of c.msgs) m.id = m.id || newId();
        migrated = true;
      }
    } catch (e) { }
  }

  let unread = {}, kept = 0;
  try { unread = JSON.parse(localStorage.getItem(storeKey() + ':unread')) || {}; } catch (e) { }
  for (const [id, c] of Object.entries(convs)) {
    delete c.ids;
    if (c.msgs.length > KEEP_PER_CONV) c.msgs.splice(0, c.msgs.length - KEEP_PER_CONV);
    // what was counted while this page was open (kept here) plus what came in while it was not
    c.unread = (unread[id] || 0) + (fresh[id] || 0);
    kept += c.msgs.length;
    for (const m of c.msgs) {
      m.cid = id;
      if ((m.st === 'sending' || m.st === 'sent') && !m.ob) m.st = 'unknown';   // from an earlier session; the node tracks those it delivers itself (ob)
    }
  }
  state.convs = convs;
  state.favs = favs;
  state.mutes = mutes;
  state.groups = groups;
  state.routes = routes;
  state.saved = saved;

  if (migrated || lines > kept * 2 + 500) {   // rewrite the log without superseded and trimmed lines
    const all = [];
    for (const c of Object.values(convs)) for (const m of c.msgs) all.push(msgLine(m));
    for (const id of favs) all.push(JSON.stringify({ c: id, fav: 1 }));
    for (const id of mutes) all.push(JSON.stringify({ c: id, mute: 1 }));
    for (const [id, grp] of groups) all.push(JSON.stringify({ c: id, grp }));
    for (const [id, kinds] of Object.entries(routes)) for (const rt of Object.values(kinds)) all.push(JSON.stringify({ c: id, rt }));
    for (const sr of Object.values(saved)) all.push(JSON.stringify({ c: 'v:route', sr }));
    try {
      // base says how far the history went when it was read: if the node has written since, it refuses (409) and this waits for next time
      const w = await fetch(apiUrl('/api/history', '&replace=1&base=' + seq), { method: 'POST', body: all.join('\n') + '\n' });
      if (w.ok && migrated) localStorage.removeItem(storeKey());
    } catch (e) { }
  }

  // from here on the pushed lines are applied as they come, after those the history already held
  histSeq = seq;
  markSeen(seq);
  saveUnread();
  const held = histBuf;
  histBuf = [];
  histLoaded = true;
  for (const f of held) applyHistoryPush(f);
}

// A line the node wrote (0xF2): the same rules as when the history is read.
function applyHistoryPush(f) {
  let rec;
  try { rec = JSON.parse(dec.decode(f.slice(1))); } catch (e) { return; }
  if (!rec || typeof rec.c !== 'string') return;
  if (typeof rec.s === 'number') { if (rec.s <= histSeq) return; histSeq = rec.s; markSeen(rec.s); }
  if (rec.del) { forgetConvLocal(rec.c); render(); return; }
  if ('fav' in rec) { if (rec.fav) state.favs.add(rec.c); else state.favs.delete(rec.c); renderList(); return; }
  if ('mute' in rec) { if (rec.mute) state.mutes.add(rec.c); else state.mutes.delete(rec.c); render(); updateTitle(); return; }
  if ('grp' in rec) { const g = groupName(rec.grp); if (g) state.groups.set(rec.c, g); else state.groups.delete(rec.c); renderList(); return; }
  if (rec.sr && typeof rec.sr.id === 'string') {
    if (rec.sr.del) delete state.saved[rec.sr.id]; else if (Array.isArray(rec.sr.hops)) state.saved[rec.sr.id] = rec.sr;
    return;
  }
  if (rec.rt && typeof rec.rt.k === 'string') { (state.routes[rec.c] || (state.routes[rec.c] = {}))[rec.rt.k] = rec.rt; return; }
  if (!rec.m || typeof rec.m.id !== 'string') return;
  const cv = conv(rec.c);
  const old = cv.msgs.find((x) => x.id === rec.m.id);
  if (old) {
    Object.assign(old, rec.m);
  } else {
    rec.m.cid = rec.c;
    cv.msgs.push(rec.m);
    if (cv.msgs.length > KEEP_PER_CONV) cv.msgs.splice(0, cv.msgs.length - KEEP_PER_CONV);
    if (rec.m.d === 'i' && (state.sel !== rec.c || document.hidden)) { cv.unread++; saveUnread(); }
    if (rec.m.d === 'i' && rec.m.cli) notify('cli:' + rec.c.slice(2), rec.m.t);   // the reply to a command we sent
  }
  renderList();
  if (state.sel === rec.c) renderMsgs(false);
  updateTitle();
}
function forgetConvLocal(id) {
  delete state.routes[id];
  state.favs.delete(id);
  state.mutes.delete(id);
  state.groups.delete(id);
  delete state.convs[id];
  saveUnread();
}

const outbox = [];   // history lines not yet stored on the node
let flushTimer = 0, flushChain = Promise.resolve(true);
function persist(m) { outbox.push(msgLine(m)); flushSoon(); }
function flushSoon() { clearTimeout(flushTimer); flushTimer = setTimeout(flushOutbox, 250); }
function flushOutbox() { flushChain = flushChain.then(doFlush); return flushChain; }   // resolves true once everything is stored
async function doFlush() {
  while (outbox.length) {
    const lines = outbox.slice(0, 200);
    try {
      const r = await fetch(apiUrl('/api/history'), { method: 'POST', body: lines.join('\n') + '\n' });
      if (!r.ok) throw new Error('refused');
      // the node numbers the lines: ones this page filed itself (messages it received) are not news to this browser
      try { const j = await r.json(); if (j && typeof j.s === 'number') markSeen(j.s); } catch (e) { }
    } catch (e) {
      if (!state.saveFail) { state.saveFail = true; renderStatusDetail(); }
      clearTimeout(flushTimer);
      flushTimer = setTimeout(flushOutbox, 5000);
      return false;
    }
    outbox.splice(0, lines.length);
  }
  if (state.saveFail) { state.saveFail = false; renderStatusDetail(); }
  return true;
}
window.addEventListener('pagehide', () => {
  if (outbox.length && navigator.sendBeacon && navigator.sendBeacon(apiUrl('/api/history'), outbox.join('\n') + '\n')) outbox.length = 0;
});
function saveUnread() {
  const map = {};
  for (const [id, c] of Object.entries(state.convs)) if (c.unread) map[id] = c.unread;
  try { localStorage.setItem(storeKey() + ':unread', JSON.stringify(map)); } catch (e) { }
}
function toggleFav(id) {
  const on = !state.favs.has(id);
  if (on) state.favs.add(id); else state.favs.delete(id);
  outbox.push(JSON.stringify({ c: id, fav: on ? 1 : 0 }));
  flushSoon();
  render();
}
// A muted conversation still collects its messages and shows its own count, greyed; it is left out of the
// tab badges and the page title. Like pins, mutes and groups are kept on the node, so every browser has them.
function toggleMute(id) {
  const on = !state.mutes.has(id);
  if (on) state.mutes.add(id); else state.mutes.delete(id);
  outbox.push(JSON.stringify({ c: id, mute: on ? 1 : 0 }));
  flushSoon();
  render();
  updateTitle();
}
const groupName = (v) => (typeof v === 'string' ? v.replace(/\s+/g, ' ').trim().slice(0, 24) : '');
function setGroup(id, name) {   // an empty name takes the conversation out of its group
  const g = groupName(name);
  if ((state.groups.get(id) || '') === g) return;
  if (g) state.groups.set(id, g); else state.groups.delete(id);
  outbox.push(JSON.stringify({ c: id, grp: g }));
  flushSoon();
  renderList();
}
// Groups folded shut in the list: a matter of this browser only.
let groupsShut = new Set();
try { const v = JSON.parse(localStorage.getItem('mcweb:grpshut')); if (Array.isArray(v)) groupsShut = new Set(v.filter((x) => typeof x === 'string')); } catch (e) { }
function toggleGroupShut(name) {
  if (groupsShut.has(name)) groupsShut.delete(name); else groupsShut.add(name);
  try { localStorage.setItem('mcweb:grpshut', JSON.stringify(Array.from(groupsShut))); } catch (e) { }
  renderList();
}
// Keep what a successful login, trace or discovery found out about the way to a node (rt.k says which).
function saveRoute(c, rt) {
  const id = contactId(c);
  rt.ts = nowSecs();
  (state.routes[id] || (state.routes[id] = {}))[rt.k] = rt;
  outbox.push(JSON.stringify({ c: id, rt }));
  flushSoon();
  routeSig = '';
  renderConvHead();
}
function forgetConv(id) {
  delete state.routes[id];
  state.favs.delete(id);
  state.mutes.delete(id);
  state.groups.delete(id);
  delete state.convs[id];
  outbox.push(JSON.stringify({ c: id, del: 1 }));
  flushSoon();
  saveUnread();
}

function conv(id) { return state.convs[id] || (state.convs[id] = { msgs: [], unread: 0 }); }
function addMsg(id, m, local) {   // local: the node writes the line itself (a message it delivers), do not file it
  const c = conv(id);
  m.cid = id;
  m.id = m.id || newId();
  c.msgs.push(m);
  if (c.msgs.length > KEEP_PER_CONV) c.msgs.splice(0, c.msgs.length - KEEP_PER_CONV);
  if (m.d === 'i' && (state.sel !== id || document.hidden)) { c.unread++; saveUnread(); }
  if (!local) persist(m);
  renderList();
  if (state.sel === id) renderMsgs(true);
  updateTitle();
}

// ---------------------------------------------------------------- link

let ws = null, cur = null, reconnectTimer = 0;
const queue = [];

// Send a command frame; resolves with the reply frame. `stream` may consume intermediate frames.
function cmd(bytes, opts = {}) {
  return new Promise((resolve, reject) => {
    queue.push({ bytes: bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes), resolve, reject, stream: opts.stream, timeout: opts.timeout || 8000 });
    pump();
  });
}
function pump() {
  if (cur || !queue.length || !ws || ws.readyState !== WebSocket.OPEN) return;
  cur = queue.shift();
  ws.send(cur.bytes);
  cur.timer = setTimeout(() => { const c = cur; cur = null; c.reject(new Error('The node did not answer')); pump(); }, cur.timeout);
}
function onFrame(f) {
  if (!f.length) return;
  if (f[0] >= 0x80) { onPush(f); return; }
  if (!cur) return;
  if (cur.stream && cur.stream(f)) return;
  clearTimeout(cur.timer);
  const c = cur; cur = null;
  c.resolve(f);
  pump();
}
function failAll(why) {
  const all = queue.splice(0);
  if (cur) { clearTimeout(cur.timer); all.unshift(cur); cur = null; }
  for (const c of all) c.reject(new Error(why));
}

function connect() {
  clearTimeout(reconnectTimer);
  setStatus('warn', 'Connecting…');
  const url = (location.protocol === 'https:' ? 'wss://' : 'ws://') + location.host + '/ws?rev=' + PAGE_REV + (state.key ? '&key=' + encodeURIComponent(state.key) : '');
  const sock = new WebSocket(url);
  sock.binaryType = 'arraybuffer';
  ws = sock;
  sock.onopen = () => {
    histLoaded = false; histBuf = [];   // lines the node pushes from now on wait until the history has been read
    startSession().then(() => { retries = 0; }, (e) => {
      // say what went wrong: without this a failed start looks like an unexplained disconnect
      if (ws === sock) failNote = lastFail = 'loading ' + loadStage + ' failed: ' + ((e && e.message) || 'unknown error');
      sock.close();
    });
  };
  sock.onmessage = (ev) => { if (ev.data instanceof ArrayBuffer) onFrame(new Uint8Array(ev.data)); };
  sock.onclose = (ev) => {
    if (ws !== sock) return;
    state.online = false;
    failAll('Disconnected');
    renderComposerState();
    if (ev.code === 1001) {   // another browser window took over the node's single session
      setStatus('bad', 'Disconnected');
      showBanner('This node is now open in another window or device.', 'Use it here', () => { hideBanner(); connect(); });
    } else {
      // the first retry is quick (a restart of the node is over in a second); later ones are spaced out
      const wait = retries++ ? 2000 : 400;
      setStatus('bad', 'Disconnected' + (lastFail ? ' (' + lastFail + ')' : ev.code && ev.code !== 1006 ? ' (code ' + ev.code + ')' : '') + ', retrying…');
      lastFail = '';
      reconnectTimer = setTimeout(checkAuthThenConnect, wait);
    }
  };
}
let retries = 0, lastFail = '', loadStage = '', failNote = '';   // failNote: told to the node, for its log

async function checkAuthThenConnect() {
  try {
    const r = await fetch('/api/auth?key=' + encodeURIComponent(state.key) + (failNote ? '&why=' + encodeURIComponent(failNote.slice(0, 150)) : ''), { cache: 'no-store' });
    failNote = '';
    if (r.status === 401) { askPassword(state.key ? 'Wrong password.' : ''); return; }
  } catch (e) {
    setStatus('bad', 'Cannot reach the node, retrying…');
    reconnectTimer = setTimeout(checkAuthThenConnect, 3000);
    return;
  }
  connect();
}

function askPassword(err) {
  $('loginerr').textContent = err;
  $('loginkey').value = '';
  if (!$('logindlg').open) $('logindlg').showModal();
}
$('loginform').addEventListener('submit', () => {
  state.key = $('loginkey').value;
  try { localStorage.setItem('mcweb:key', state.key); } catch (e) { }
  checkAuthThenConnect();
});
$('logindlg').addEventListener('cancel', (ev) => ev.preventDefault());

async function pollStatus() {
  try {
    const r = await fetch('/api/status?key=' + encodeURIComponent(state.key), { cache: 'no-store' });
    if (r.ok) {
      const s = await r.json();
      if (s.rev !== undefined && s.rev !== PAGE_REV) reloadForNewPage();
      if (s.yagi_configured !== undefined) {
        const y = state.yagi;
        y.configured = !!s.yagi_configured; y.ok = !!s.yagi_ok; y.mode = !!s.yagi_mode; y.active = !!s.yagi_active; y.error = s.yagi_error || '';
        renderYagi();
      }
      if (s.radio !== state.radioOk) {
        state.radioOk = s.radio;
        if (!s.radio) showBanner('No radio: the repeater daemon (meshcored) is not sharing its radio. Nothing can be sent or received.');
        else hideBanner();
      }
    }
  } catch (e) { }
}
setInterval(pollStatus, 5000);
// Yagi mode: every message this node sends leaves by the directional antenna, so the button says so all the time,
// in a warning colour. It is not there at all when the node has no Yagi radio configured.
//   off:    "Yagi: off"
//   on:     "YAGI ON"            (sends go through the Yagi)
//   on, but the radio is not usable: "YAGI ON: NOT READY" in red (the node sends through the shared radio instead)
function renderYagi() {
  const y = state.yagi, b = $('yagibtn');
  b.hidden = !y.configured;
  if (!y.configured) return;
  const on = y.mode;
  b.textContent = on ? (y.active ? 'YAGI ON' : 'YAGI ON: NOT READY') : 'Yagi: off';
  b.className = on ? (y.active ? 'on' : 'on bad') : '';
  b.title = !y.ok ? 'The Yagi radio did not start' + (y.error ? ': ' + y.error : '') + '. Everything goes through the shared radio.'
    : on && y.active ? 'Yagi mode is ON: every message this node sends goes out through the directional antenna. It listens on both radios either way. Click to turn it off.'
    : on ? 'Yagi mode is on, but the Yagi radio cannot send yet (it waits for the shared radio\u2019s settings): messages go through the shared radio. Click to turn it off.'
    : 'Yagi mode is off: messages go through the shared radio. The Yagi radio listens. Click to send through the Yagi instead.';
}
$('yagibtn').onclick = async () => {
  const want = !state.yagi.mode;
  try {
    const r = await fetch(apiUrl('/api/prefs'), { method: 'POST', body: JSON.stringify({ yagi_mode: want }) });
    if (!r.ok) throw new Error('refused (' + r.status + ')');
    state.yagi.mode = want;
    state.yagi.active = want && state.yagi.ok && state.yagi.active;   // the node says in a moment whether it is in use
    renderYagi();
    pollStatus();
  } catch (e) {
    showBanner('The node did not take the Yagi setting: ' + ((e && e.message) || 'no connection'));
    setTimeout(hideBanner, 5000);
  }
};
// The node was updated while this page was open: what it says and expects may have changed. Load
// the new page, but not more than once a minute, so a mismatch that a reload cannot cure does not loop.
function reloadForNewPage() {
  try {
    const last = Number(sessionStorage.getItem('mcweb:reloaded')) || 0;
    if (Date.now() - last < 60000) return;
    sessionStorage.setItem('mcweb:reloaded', String(Date.now()));
  } catch (e) { return; }
  location.reload();
}

// ---------------------------------------------------------------- session

async function startSession() {
  setStatus('warn', 'Loading…');
  loadStage = 'the device details';
  // A contact download cut short by the last session (a reload, a dropped connection) is still
  // being streamed by the node for a second or so: let those frames pass instead of taking one as
  // the answer. The hello that follows stops that stream on the node.
  const skipStale = (f) => f[0] === RESP.CONTACTS_START || f[0] === RESP.CONTACT || f[0] === RESP.END_CONTACTS;
  let f = await cmd([CMD.DEVICE_QUERY, 3], { stream: skipStale });
  if (f[0] !== RESP.DEVICE_INFO) throw new Error('unexpected reply, code ' + f[0]);
  let r = new Reader(f); r.u8();
  const dev = { fwVer: r.u8() };
  r.u8(); dev.maxChannels = r.u8(); r.u32();
  dev.buildDate = r.cstr(12); dev.model = r.cstr(40); dev.version = r.cstr(20);
  dev.hashMode = r.left >= 2 ? (r.u8(), r.u8()) : 0;   // path tag size this node sends: 0 = 1 byte, 1 = 2, 2 = 3
  state.device = dev;

  loadStage = 'the node settings';
  await loadSelf();
  loadLogins();
  loadStage = 'the message history';
  await loadHistory();
  try { await loadPrefs(); } catch (e) { }   // not needed to start
  loadStage = 'the contacts';
  await refreshContacts();
  loadStage = 'the channels';
  await refreshChannels();
  loadStage = 'the statistics';
  await learnCohost();
  loadDirectory();   // not waited for: the page works without it
  loadAdvRoutes();   // nor this
  try { await loadPacketLog(false); } catch (e) { }   // what the radio heard while this page was away
  if (state.sel === 'v:log') showLog();
  state.online = true;
  setStatus('ok', 'Connected');
  pollStatus();
  render();
}

async function loadSelf() {
  const f = await cmd(new Writer().u8(CMD.APP_START).bytes([0, 0, 0, 0, 0, 0, 0]).str('meshcore-web').done(),
    { stream: (x) => x[0] === RESP.CONTACTS_START || x[0] === RESP.CONTACT || x[0] === RESP.END_CONTACTS });   // see startSession
  if (f[0] !== RESP.SELF_INFO) throw new Error('unexpected reply, code ' + f[0]);
  const r = new Reader(f); r.u8(); r.u8();
  const self = { txPower: r.i8() };
  self.maxTx = r.u8();
  self.pubkey = r.bytes(32);
  self.lat = r.i32() / 1e6; self.lon = r.i32() / 1e6;
  // what the node gives away about where it is: in its adverts (0 never, 1 exact, 2 rounded to about
  // 1 km, 3 to about 10 km) and in telemetry replies (bits 2-3 of the telemetry byte; 0 = never)
  self.multiAcks = r.u8(); self.locPolicy = r.u8(); self.telemetry = r.u8(); self.manualAdd = r.u8();
  self.freq = r.u32() / 1000; self.bw = r.u32() / 1000; self.sf = r.u8(); self.cr = r.u8();
  self.name = r.rest();
  self.own = { lat: self.lat, lon: self.lon };   // what is really set on the node
  state.self = self;
  borrowPos();
  $('nodename').textContent = self.name || 'MeshCore';
  $('radio').textContent = self.freq ? ' · ' + self.freq.toFixed(3) + ' MHz SF' + self.sf + ' BW' + self.bw + ' CR' + self.cr : '';
}

// This node and the repeater sharing its radio are the same machine. Until this node is given a
// position of its own, the maps use the repeater's, so routes and reach have somewhere to start.
function borrowPos() {
  const self = state.self;
  if (!self || !self.own) return;
  const host = state.cohost ? state.contacts.get(state.cohost) : null;
  self.borrowed = !hasPos(self.own) && !!host && hasPos(host);
  self.lat = self.borrowed ? host.lat : self.own.lat;
  self.lon = self.borrowed ? host.lon : self.own.lon;
}
async function learnCohost() {
  try { const st = await loadStats(); if (st.cohost) state.cohost = st.cohost; } catch (e) { }
  borrowPos();
}
function parseContact(f) {
  const r = new Reader(f); r.u8();
  const c = { key: r.bytes(32) };
  c.hex = toHex(c.key);
  c.type = r.u8(); c.flags = r.u8(); c.pathLen = r.u8(); c.path = r.bytes(64);
  c.name = r.cstr(32); c.lastAdvert = r.u32(); c.lat = r.i32() / 1e6; c.lon = r.i32() / 1e6; c.lastmod = r.u32();
  return c;
}
async function refreshContacts() {
  const found = new Map();
  await cmd([CMD.GET_CONTACTS], {
    timeout: 60000,
    stream: (f) => {
      if (f[0] === RESP.CONTACTS_START) return true;
      if (f[0] === RESP.CONTACT) { const c = parseContact(f); found.set(c.hex, c); return true; }
      return false;
    },
  });
  state.contacts = found;
  borrowPos();
  render();
  if (state.sel === 'v:map') showMap();
}
let contactsTimer = 0;
function refreshContactsSoon() {   // adverts can arrive in bursts
  clearTimeout(contactsTimer);
  contactsTimer = setTimeout(() => refreshContacts().catch(() => { }), 800);
}

async function refreshChannels() {
  const list = [];
  for (let i = 0; i < state.device.maxChannels; i++) {
    const f = await cmd([CMD.GET_CHANNEL, i]);
    if (f[0] !== RESP.CHANNEL_INFO) { list.push({ idx: i, name: '', secret: '' }); continue; }   // empty slot
    const r = new Reader(f); r.u8(); r.u8();
    list.push({ idx: i, name: r.cstr(32), secret: toHex(r.bytes(16)) });
  }
  state.channels = list;
}

const chanId = (ch) => 'ch:' + ch.secret;
const contactId = (c) => 'c:' + c.hex;

function onPush(f) {
  switch (f[0]) {
    case PUSH.WEB_HISTORY: if (histLoaded) applyHistoryPush(f); else histBuf.push(f); break;   // the node delivers messages and files what arrives, and reports every step
    case PUSH.NEW_ADVERT: { const c = parseContact(f); state.contacts.set(c.hex, c); renderList(); refreshContactsSoon(); break; }
    case PUSH.ADVERT: case PUSH.PATH_UPDATED: refreshContactsSoon(); break;
    case PUSH.CONTACT_DELETED: state.contacts.delete(toHex(f.slice(1, 33))); renderList(); break;
    case PUSH.LOG_RX: state.rxCount++; renderStatusDetail(); onLogRx(f, false); break;
    case PUSH.LOG_RX_LOCAL: onLogRx(f, true); break;
    case PUSH.LOG_RX_SRC: state.rxCount++; renderStatusDetail(); onLogRx(f, false, f[3]); break;   // 0xF5: snr, rssi, source (1 Yagi only, 2 both), Yagi snr, Yagi rssi, packet
    case PUSH.CONTROL: {   // a zero-hop control packet; here, a repeater answering 'who can hear me?'
      const d = f.slice(4);
      if (d.length >= 38 && (d[0] & 0xF0) === 0x90 && new DataView(d.buffer, 2, 4).getUint32(0, true) === near.tag) {
        const key = d.slice(6, 38);
        near.rows.set(toHex(key), { key, heardUs: new Int8Array(d.buffer, 1, 1)[0] / 4, snr: new Int8Array(f.buffer, f.byteOffset + 1, 1)[0] / 4, rssi: new Int8Array(f.buffer, f.byteOffset + 2, 1)[0] });
        if (state.sel === 'v:near') showNear();
      }
      break;
    }
    case PUSH.LOGIN_OK: notify('login:' + toHex(f.slice(2, 8)), { ok: true, admin: f[1] === 1 || (f.length > 12 && (f[12] & 3) === 3) }); break;
    case PUSH.LOGIN_FAIL: notify('login:' + toHex(f.slice(2, 8)), { ok: false }); break;
    case PUSH.STATUS: notify('status:' + toHex(f.slice(2, 8)), f.slice(8)); break;
    case 0xF4: if (f.length >= 38) {   // an advert has just arrived: the repeaters it came through
      state.advRoutes.set(toHex(f.slice(1, 33)), { t: new DataView(f.buffer, f.byteOffset + 33, 4).getUint32(0, true), len: f[37], path: f.slice(38) });
      renderRoutePanelSoon();
    } break;
    case 0xF3: if (f.length >= 5) notify('hop:' + f[3] + ':' + f[4], { ok: f[1] === 1, sends: f[2] }); break;   // the node stopped watching a packet of ours for its first hop
    case 0x8C: if (f.length >= 6) notify('bin:' + new Reader(f.slice(2)).u32(), f.slice(6)); break;   // answer to a binary request, matched by its tag
    case PUSH.TELEMETRY: notify('telem:' + toHex(f.slice(2, 8)), f.slice(8)); break;
    case PUSH.TRACE: {
      const r = new Reader(f); r.u8(); r.u8();
      const len = r.u8(), flags = r.u8(), tag = r.u32(); r.u32();
      const size = 1 << (flags & 3), hops = [], snrs = [];
      for (let i = 0; i + size <= len; i += size) hops.push(r.bytes(size));
      for (let i = 0; i < hops.length; i++) snrs.push(r.i8() / 4);
      snrs.push(r.i8() / 4);   // how well this node heard the last hop
      notify('trace:' + tag, { hops, snrs });
      break;
    }
    case PUSH.PATH_DISC: {
      const r = new Reader(f); r.u8(); r.u8();
      const prefix = toHex(r.bytes(6));
      const outLen = r.u8(), out = r.bytes(pathBytes(outLen)), inLen = r.u8(), back = r.bytes(pathBytes(inLen));
      notify('disc:' + prefix, { out: pathHops(outLen, out), back: pathHops(inLen, back) });
      break;
    }
  }
}

// ---------------------------------------------------------------- paths

const waiters = new Map();   // key -> resolver for a push frame we are waiting on
function waitPush(key, ms) {
  return new Promise((resolve, reject) => {
    const fn = (v) => { clearTimeout(t); if (waiters.get(key) === fn) waiters.delete(key); resolve(v); };
    const t = setTimeout(() => { if (waiters.get(key) === fn) waiters.delete(key); reject(new Error('timeout')); }, ms);
    fn.stop = () => { clearTimeout(t); if (waiters.get(key) === fn) waiters.delete(key); reject(new Error('stopped')); };
    waiters.set(key, fn);
  });
}
function stopWait(key) { const w = waiters.get(key); if (w && w.stop) w.stop(); }   // give up a wait early: it ends with the error 'stopped'
// Wait for an answer (key), but not the whole time when the node reports that nobody was heard passing
// the request on (hopKey): then only `grace` longer, in case it got through unheard. Resolves null for no answer.
function waitAnswer(key, hopKey, ms, grace) {
  return new Promise((resolve) => {
    let done = false, t2 = null;
    const end = (v) => { if (done) return; done = true; clearTimeout(t2); stopWait(key); stopWait(hopKey); resolve(v); };
    waitPush(key, ms).then(end, () => end(null));
    waitPush(hopKey, ms).then((h) => { if (h && !h.ok && !done) t2 = setTimeout(() => end(null), grace); }, () => { });
  });
}
// Wait for the expected time, then say so and keep listening: the node accepts an answer however late it is.
async function waitLong(key, ms, onLate) {
  try { return await waitPush(key, ms); } catch (e) { if (e.message !== 'timeout') throw e; }
  // onLate is told the time left, once a second, and is handed a function that gives the wait up
  const stop = onLate ? countdown(LATE_MS, (left) => onLate(left, () => stopWait(key))) : null;
  try { return await waitPush(key, LATE_MS); } finally { if (stop) stop(); }
}
// A line that counts a late wait down, with a button to give it up.
function lateRow(stopFn) {
  const row = el('div', 'msg1'), text = el('span'), b = el('button', null, 'Stop waiting');
  b.style.cssText = 'margin-left:8px;padding:2px 10px;font-size:12.5px';
  b.onclick = () => { b.disabled = true; stopFn(); };
  row.append(text, b);
  return { row, text, b };
}
// Count a wait down once a second: show() gets the time left as text. Returns a function that stops it.
function countdown(ms, show) {
  const end = Date.now() + ms, tick = () => show(Math.max(0, Math.ceil((end - Date.now()) / 1000)) + ' s');
  tick();
  const timer = setInterval(tick, 1000);
  return () => clearInterval(timer);
}
const LATE_MS = 90000;

// ---- how long an answer should take
// Time on air for a packet of this many bytes at the radio's present settings.
function airtimeMs(bytes) {
  const r = state.self;
  if (!r || !r.sf || !r.bw) return 200;
  const sf = r.sf, sym = Math.pow(2, sf) / r.bw, cr = r.cr > 4 ? r.cr - 4 : (r.cr || 1), slow = sym > 16 ? 1 : 0;
  const body = 8 + Math.max(0, Math.ceil((8 * bytes - 4 * sf + 44) / (4 * (sf - 2 * slow))) * (cr + 4));
  return (16 + 4.25 + body) * sym;
}
// Round trips this page has timed itself, as milliseconds for each time the packet crossed from one node to the next.
let paceSeen = null;
function paceLoad() {
  if (!paceSeen) { try { paceSeen = JSON.parse(localStorage.getItem('mcweb:pace')) || {}; } catch (e) { paceSeen = {}; } }
  return paceSeen;
}
function paceNote(flood, crossings, ms) {
  if (!(crossings > 0) || !(ms > 0)) return;
  const all = paceLoad(), k = flood ? 'f' : 'd', list = all[k] || (all[k] = []);
  list.push(Math.round(ms / crossings));
  while (list.length > 30) list.shift();
  try { localStorage.setItem('mcweb:pace', JSON.stringify(all)); } catch (e) { }
}
function paceOf(flood, part) {
  const list = (paceLoad()[flood ? 'f' : 'd'] || []).slice().sort((a, b) => a - b);
  return list.length < 3 ? 0 : list[Math.min(list.length - 1, Math.floor(list.length * part))];
}
// How many repeaters stand between this node and a contact, and how that is known.
let advHopsMemo = { key: '', map: null };
function advertHops(c) {
  const log = state.log, key = log.length + ':' + (log.length ? log[0].t + '-' + log[log.length - 1].t : '');
  if (advHopsMemo.key !== key) {
    const map = new Map();
    for (const e of log) {
      const p = e.p;
      if (!p || e.loop || p.type !== 4 || (p.route !== 0 && p.route !== 1) || p.payload.length < 32) continue;
      const k = toHex(p.payload.slice(0, 6)), n = p.hops.length;
      if (!map.has(k) || map.get(k) > n) map.set(k, n);
    }
    advHopsMemo = { key, map };
  }
  const n = advHopsMemo.map.get(c.hex.slice(0, 12));
  return n === undefined ? -1 : n;
}
function hopsTo(c, flood) {
  const stored = pathHops(c.pathLen, c.path);
  if (!flood && stored) return { n: stored.length, how: 'its stored route' };
  const adv = advertHops(c);
  if (adv >= 0) return { n: adv, how: 'the shortest way its adverts arrived' };
  if (stored) return { n: stored.length, how: 'its stored route' };
  return { n: 8, how: 'a guess, as none of its adverts are in the packet log' };
}
// What to expect from a request the node has just sent (f is its SENT frame, carrying the node's own estimate).
// A repeater passes a flood on after a random pause of up to 2.5 times its airtime, and puts packets that have
// already travelled far behind nearer ones in its queue, so the wait has to grow with the hop count.
function replyPlan(c, f, flood) {
  if (flood === undefined) flood = f[1] === 1;
  const node = new Reader(f.slice(6)).u32(), hops = hopsTo(c, flood), crossings = 2 * (hops.n + 1), air = airtimeMs(60);
  const usual = paceOf(flood, 0.5) || air * (flood ? 2.25 : 1.5), slow = Math.max(paceOf(flood, 0.9), air * (flood ? 3.5 : 2.5));
  const typical = 300 + crossings * usual;
  const wait = Math.min(120000, Math.max(5000, node + 2000, 2000 + crossings * slow * 1.5));
  return { flood, hops: hops.n, how: hops.how, crossings, typical, wait, t0: Date.now() };
}
const secsText = (ms) => (ms < 9500 ? (ms / 1000).toFixed(1).replace(/\.0$/, '') : String(Math.round(ms / 1000))) + ' s';
function planText(pl) {
  return 'An answer usually takes about ' + secsText(pl.typical) + ' here: ' + (pl.hops ? pl.hops + ' repeater' + (pl.hops === 1 ? '' : 's') + ' each way' : 'no repeaters in between')
    + ' (from ' + pl.how + ')' + (pl.flood ? ', sent as a flood' : '') + (state.yagi.active ? ', by the Yagi antenna' : '') + '. Waiting up to ' + secsText(pl.wait) + '.';
}
function notify(key, v) { const w = waiters.get(key); if (w) w(v); }

// A path length byte packs the hop count (low 6 bits) and the hash size - 1 (top 2 bits); 0xFF = unknown.
const pathBytes = (len) => (len === 0xFF ? 0 : (len & 63) * ((len >> 6) + 1));
function pathHops(len, bytes) {
  if (len === 0xFF) return null;
  const size = (len >> 6) + 1, hops = [];
  for (let i = 0; i < (len & 63); i++) hops.push(bytes.slice(i * size, (i + 1) * size));
  return hops;
}
const cname = (c) => c.name || c.hex.slice(0, 8);
const forwards = (c) => c.type === 2 || c.type === 3;   // repeaters and room servers relay packets
// Hops are named by the first bytes of a public key, so a short hash can match several nodes.
// ---------------------------------------------------------------- online node directory
// The node fetches the public node list behind the MeshCore map once a day and keeps the part around
// itself. It names and places repeaters this radio has no advert from: adverts stop after a few
// hops, so most of a long route is made of repeaters that never announce themselves here. An entry
// is shaped like a contact (key, hex, name, type, lat, lon) with dir set, so it can stand in for one;
// what it says was reported by the node's owner at some point and may be out of date.
const dir = { ts: 0, off: false, km: 0, total: 0, nodes: new Map(), byTag: new Map() };
// The route each node's latest advert took to get here, recorded by the node as adverts arrive.
// advRouteOf turns it round: the hops from this node out to that node, a route to it.
async function loadAdvRoutes() {
  try {
    const r = await fetch(apiUrl('/api/advroutes', ''), { cache: 'no-store' });
    if (!r.ok) return;
    const all = (await r.json()).routes || {};
    for (const k of Object.keys(all)) {
      const have = state.advRoutes.get(k);
      if (!have || have.t <= all[k][0]) state.advRoutes.set(k, { t: all[k][0], len: all[k][1], path: fromHex(all[k][2]) });
    }
    renderRoutePanelSoon();
  } catch (e) { }
}
function advRouteOf(c) {
  const r = state.advRoutes.get(c.hex);
  if (!r) return null;
  return { t: r.t, size: (r.len >> 6) + 1, hops: (pathHops(r.len, r.path) || []).reverse() };
}
const advRouteText = (c, a) => (a.hops.length ? 'this node → ' + a.hops.map(hopName).join(' → ') + ' → ' + cname(c) : 'heard first-hand, with no repeater in between');
function renderRoutePanelSoon() {
  const t = target(state.sel);
  if (t && t.c && !$('routepanel').hidden) renderRoutePanel(t.c);
}
async function loadDirectory() {
  try {
    const r = await fetch(apiUrl('/api/directory'), { cache: 'no-store' });
    if (!r.ok) return;
    const d = await r.json(), nodes = new Map(), byTag = new Map();
    for (const n of Array.isArray(d.nodes) ? d.nodes : []) {
      if (!Array.isArray(n) || typeof n[0] !== 'string' || n[0].length !== 64) continue;
      const e = { dir: true, hex: n[0], key: fromHex(n[0]), type: n[1], name: String(n[2] || ''), lat: Number(n[3]) || 0, lon: Number(n[4]) || 0,
                  flags: 0, pathLen: 0xFF, path: new Uint8Array(64), lastAdvert: Number(n[5]) || 0, lastmod: 0 };
      nodes.set(e.hex, e);
      const t = e.hex.slice(0, 2);
      if (!byTag.has(t)) byTag.set(t, []);
      byTag.get(t).push(e);
    }
    dir.ts = Number(d.ts) || 0; dir.off = !!d.off; dir.km = Number(d.km) || 0; dir.total = Number(d.total) || 0;
    dir.nodes = nodes; dir.byTag = byTag;
    dirMemo.clear();
  } catch (e) { }
  renderDirNote();
  if (state.sel === 'v:route') renderRv();
}
// The one repeater or room server in the directory whose key starts with these hex characters, if
// there is exactly one. The directory only holds this region, which is what makes short tags usable.
const dirMemo = new Map();
function dirUnique(hex) {
  if (hex.length < 2 || !dir.nodes.size) return null;
  if (dirMemo.has(hex)) return dirMemo.get(hex);
  const m = (dir.byTag.get(hex.slice(0, 2)) || []).filter((e) => forwards(e) && e.hex.startsWith(hex));
  const one = m.length === 1 ? m[0] : null;
  dirMemo.set(hex, one);
  return one;
}
function renderDirNote() {
  const note = $('dirnote');
  if (!note) return;
  note.textContent = dir.off ? 'Turned off (directory_url = off in companion.ini).'
    : !dir.ts ? 'Not fetched yet. The node downloads it once a day; nothing about this node is sent.'
    : dir.nodes.size.toLocaleString() + ' nodes within ' + Math.round(dir.km) + ' km of this node, out of ' + dir.total.toLocaleString() + ' on the online map. Fetched ' + ago(dir.ts)
      + '. Used to name and place repeaters this radio has no advert from; positions are as their owners reported them and may be out of date.';
  $('dirfetch').hidden = dir.off;
}
$('dirfetch').onclick = async () => {
  const b = $('dirfetch'), was = dir.ts;
  b.disabled = true; b.textContent = 'Fetching…';
  try {
    await fetch(apiUrl('/api/directory'), { method: 'POST' });
    for (let i = 0; i < 30 && dir.ts === was; i++) { await new Promise((done) => setTimeout(done, 4000)); await loadDirectory(); }
  } catch (e) { }
  b.disabled = false; b.textContent = dir.ts === was ? 'Fetch it now (the last try did not finish)' : 'Fetch it now';
};
// Make a contact of a directory entry. The directory keeps each node's own signed advert, so the node
// checks the signature and stores name, type and position exactly as if it had heard the advert.
async function dirImport(d) {
  if (state.contacts.has(d.hex)) return state.contacts.get(d.hex);
  try {
    const r = await fetch(apiUrl('/api/directory', '&link=' + d.hex), { cache: 'no-store' });
    if (!r.ok) return null;
    const raw = fromHex((await r.text()).trim()), p = parsePacket(raw);
    if (!p || p.type !== 4 || toHex(p.payload.slice(0, 32)) !== d.hex) return null;
    if (!(await importAdvert(raw, p))) return null;
  } catch (e) { return null; }
  return state.contacts.get(d.hex) || null;
}
// Hand the node a node's own signed advert (from the directory, or from a contact link someone shared).
async function importAdvert(raw, p) {
  const lenAt = (raw[0] & 3) === 0 || (raw[0] & 3) === 3 ? 5 : 1;
  // handed over as a plain flood with no hops: the signature covers only what follows the path
  const f = await cmd(new Writer().u8(CMD.IMPORT_CONTACT).u8((raw[0] & 0xFC) | 1).u8(raw[lenAt] & 0xC0).bytes(p.payload).done());
  if (f[0] !== RESP.OK) return false;
  await new Promise((done) => setTimeout(done, 400));   // the node takes it in on its next pass
  await refreshContacts();
  return true;
}
function hopName(h) {
  const p = toHex(h);
  const m = Array.from(state.contacts.values()).filter((c) => forwards(c) && c.hex.startsWith(p));
  if (!m.length) { const d = dirUnique(p); if (d) return (p.length < 6 ? 'probably ' : '') + (d.name || 'unnamed') + ' (' + p + ', from the online map)'; }
  return m.length === 1 ? cname(m[0]) + ' (' + p + ')' : m.length ? p + ' (one of ' + m.length + ' known)' : p;
}
function whoIs(b) {   // 1-byte source/destination hash
  const p = toHex([b]);
  const m = Array.from(state.contacts.values()).filter((c) => c.hex.startsWith(p)).map(cname);
  if (state.self && state.self.pubkey[0] === b) m.push('this node');
  return m.length === 1 ? m[0] + ' (' + p + ')' : p;
}

// ---------------------------------------------------------------- node login, status, telemetry

function saveLogins() { try { localStorage.setItem(storeKey() + ':logins', JSON.stringify(state.logins)); } catch (e) { } }
function loadLogins() { try { state.logins = JSON.parse(localStorage.getItem(storeKey() + ':logins')) || {}; } catch (e) { state.logins = {}; } }
const pwKey = (c) => 'mcweb:pw:' + c.hex;
const isManaged = (c) => c.type === 2 || c.type === 4;   // repeaters and sensors take commands, not chat
function card(c, title, rows) { addMsg(contactId(c), { d: 's', title, rows: rows || [], ts: nowSecs() }); }
// A request that got no answer is kept in the conversation with what is known about it: how it was
// sent, how long it waited, and which repeaters were overheard passing it on. d.k names the kind
// ('login', 'status', 'telem', 'trace'); the same details are stored with the card (fail) so they can be counted later.
function logFail(c, title, d, note) {
  const rows = [];
  const how = (x) => (x.flood ? 'as a flood (no stored route)' : x.hops && x.hops.length ? 'along the stored route: ' + x.hops.map((h) => hopName(fromHex(h))).join(' → ') : 'straight to it (stored route with no repeaters)');
  if (d.sends && d.sends.length) d.sends.forEach((x, i) => rows.push([d.sends.length > 1 ? 'Try ' + (i + 1) : 'Sent', how(x)]));
  else if (d.flood != null) rows.push(['Sent', d.flood ? 'as a flood (no stored route)' : d.hops && d.hops.length ? 'along the stored route: ' + d.hops.map((h) => hopName(fromHex(h))).join(' → ') : 'straight to it (stored route with no repeaters)']);
  else if (d.hops) rows.push(['Route', d.hops.map((h) => hopName(fromHex(h))).join(' → ')]);
  if (d.tries) rows.push(['Tries', String(d.tries)]);
  if (d.waitMs) rows.push(['Waited', secsText(d.waitMs) + (d.tries > 1 ? ' each' : '')]);
  if (d.heard) rows.push(['Overheard', d.heard.length ? 'passed on by ' + d.heard.map((h) => hopName(fromHex(h))).join(', ') : 'nobody was heard passing it on']);
  if (d.far != null) rows.push(['Got as far as', d.far ? d.farName + ' (SNR ' + d.farSnr + ' dB)' : 'not seen leaving the first hop']);
  if (note) rows.push(['', note]);
  addMsg(contactId(c), { d: 's', title, rows, ts: nowSecs(), fail: d });
}

let lgContact = null, lgDone = false, lgRun = 0, lgStop = null, nodeBusy = false;
let lgAfter = null;   // set by the route builder: told how a login it opened turned out
function openLogin(c) {
  lgContact = c;
  let saved = '';
  try { saved = localStorage.getItem(pwKey(c)) || ''; } catch (e) { }
  $('lgname').textContent = 'Log in to ' + cname(c);
  $('lgpw').value = saved;
  $('lgkeep').checked = !!saved;
  $('lgerr').textContent = '';
  $('lgerr').className = 'err';
  $('lggo').disabled = false;
  $('lggo').textContent = 'Log in';
  $('lgflood').hidden = true;
  lgDone = false;
  lgRun++;
  lgStop = null;
  lgDropShow();
  $('lgdlg').showModal();
}
function lgDropShow() {
  const c = lgContact && (state.contacts.get(lgContact.hex) || lgContact);
  const none = !c || c.pathLen === 0xFF;
  $('lgdrop').disabled = none || !state.online;
  $('lgdrop').textContent = none ? 'No stored route: floods' : 'Drop route (' + ((c.pathLen & 63) || 'direct, 0') + ' hops)';
}
$('lgdrop').onclick = async () => {
  if (!lgContact) return;
  $('lgdrop').disabled = true;
  try {
    await dropRoute(lgContact);
    lgContact = state.contacts.get(lgContact.hex) || lgContact;
    if (!lgStop) { $('lgerr').className = 'hint'; $('lgerr').textContent = 'Stored route removed. Log in now sends the request as a flood.'; }
  } catch (e) { $('lgerr').className = 'err'; $('lgerr').textContent = e.message; }
  lgDropShow();
};
$('lgform').addEventListener('submit', async (ev) => {
  ev.preventDefault();
  const c = (lgContact && state.contacts.get(lgContact.hex)) || lgContact, pw = $('lgpw').value;   // as the node has it now: its route may have changed since the dialog opened
  if (lgStop) { const stop = lgStop; lgStop = null; $('lggo').disabled = true; stop(); return; }   // the button reads 'Stop waiting'
  if (lgDone) { $('lgdlg').close(); return; }
  if (!c || !state.online) return;
  $('lggo').disabled = true;
  $('lgerr').className = 'hint';
  $('lgerr').textContent = 'Logging in…';
  const mine = toHex(state.self.pubkey);
  // a login request names the node it is for, then carries our whole public key
  const fw = startWatch(c, 'login', { dlg: 'lgdlg', box: 'lgflood', note: 'lgfnote', map: 'lgmap', list: 'lgfl', steps: 'lgsteps' },
    (p) => p.type === 7 && p.payload.length >= 33 && p.payload[0] === c.key[0] && toHex(p.payload.slice(1, 33)) === mine);
  const run = ++lgRun;
  const sends = [];   // how each try went out: { flood, hops }
  const noteSend = (flood) => {
    const now = state.contacts.get(c.hex) || c, hops = flood ? null : pathHops(now.pathLen, now.path) || [];
    if (hops) fw.route = hops;   // a try along a route is followed along the route it really used
    sends.push({ flood, hops: hops ? hops.map(toHex) : null });
  };
  let res = null, plan = null, tries = 0, why = 'No answer after two tries. The password may be wrong, or the node is out of reach.';
  obsWatch('lgobs', [7]);
  try {
    const f = await cmd(new Writer().u8(CMD.LOGIN).bytes(c.key).str(pw).done());
    if (f[0] !== RESP.SENT) throw new Error('refused');
    fw.t0 = Date.now(); fw.flood = f[1] === 1; fw.state = 'waiting'; tries = 1; noteSend(fw.flood);
    renderFlood();
    plan = replyPlan(c, f);
    $('lgerr').textContent = 'Logging in… ' + planText(plan);
    const key = 'login:' + c.hex.slice(0, 12);
    try { res = await waitPush(key, plan.wait); } catch (e) { if (e.message !== 'timeout') throw e; }
    if (!res && run === lgRun && state.online) {   // silence: send it once more before settling down to listen
      const f2 = await cmd(new Writer().u8(CMD.LOGIN).bytes(c.key).str(pw).done());
      if (f2[0] !== RESP.SENT) throw new Error('refused');
      tries = 2;
      fw.body = null; fw.flood = f2[1] === 1;   // the second request is a new packet: follow that one now
      noteSend(fw.flood);
      plan = replyPlan(c, f2);
      if (run === lgRun) $('lgerr').textContent = 'No answer to the first try, so the login was sent again. ' + planText(plan);
      res = await waitLong(key, plan.wait, (left, stop) => {
        if (run === lgRun && !lgStop) { lgStop = stop; $('lggo').textContent = 'Stop waiting'; $('lggo').disabled = false; }
        if (run === lgRun) $('lgerr').textContent = 'No answer after two tries of ' + secsText(plan.wait) + ' each, which is long for ' + plan.hops + ' hops. Still listening for another ' + left + ' in case it is only late.';
      });
    }
  } catch (e) {
    if (e.message === 'stopped') why = 'Stopped waiting. No answer had come.';
    else if (e.message !== 'timeout') { why = 'The node could not send the login.'; fw.state = 'unsent'; }
  }
  if (run === lgRun) { lgStop = null; $('lggo').textContent = 'Log in'; }
  if (res && res.ok && plan) paceNote(plan.flood, plan.crossings, Date.now() - plan.t0);
  if (!res || !res.ok) {
    const sent = fw.state !== 'unsent';
    logFail(c, res ? 'Login refused' : sent ? 'Login: no answer' : 'Login could not be sent',
      { k: 'login', why: res ? 'refused' : sent ? 'none' : 'unsent', flood: sent ? !!fw.flood : null, hops: fw.route.map(toHex), tries: sent ? tries : 0, sends,
        waitMs: plan ? Math.round(plan.wait) : 0, heard: sent ? Array.from(new Set(fw.copies.filter((x) => !x.loop).map((x) => x.hex.slice(-x.ps * 2)))) : null },
      res ? 'The node answered and refused the password.' : sent ? why : '');
  }
  if (run !== lgRun) {   // the dialog has moved on; a late success still counts
    if (res && res.ok) { state.logins[c.hex] = { admin: res.admin, at: nowSecs() }; saveLogins(); card(c, res.admin ? 'Logged in with management access' : 'Logged in with read-only access'); renderConvHead(); }
    return;
  }
  $('lggo').disabled = false;
  $('lgerr').className = 'err';
  if (!res || !res.ok) {
    if (fw.state !== 'unsent') fw.state = res ? 'refused' : 'none';
    if (floodWatch === fw) renderFlood();
    $('lgerr').textContent = res ? 'The node refused the login.' : why;
    if (lgAfter) lgAfter(false, { refused: !!res, sent: fw.state !== 'unsent' });
    return;
  }
  try { if ($('lgkeep').checked) localStorage.setItem(pwKey(c), pw); else localStorage.removeItem(pwKey(c)); } catch (e) { }
  state.logins[c.hex] = { admin: res.admin, at: nowSecs() };
  saveLogins();
  fw.state = 'ok';
  const now = state.contacts.get(c.hex);
  if (now) fw.route = pathHops(now.pathLen, now.path) || fw.route;
  if (floodWatch === fw) renderFlood();
  saveRoute(c, { k: 'login', admin: !!res.admin, flood: !!fw.flood, relays: fw.copies.length,
                 replyMs: fw.reply ? fw.reply.dt : null, replySnr: fw.reply ? fw.reply.snr : null, hops: fw.route.map(toHex) });
  if (lgAfter) lgAfter(true, { admin: !!res.admin, flood: !!fw.flood, ms: fw.reply ? fw.reply.dt : null, snr: fw.reply ? fw.reply.snr : null });
  $('lgerr').className = 'hint';
  $('lgerr').textContent = res.admin ? 'Logged in with management access.' : 'Logged in with read-only access.';
  lgDone = true;
  $('lggo').textContent = 'Done';
  card(c, res.admin ? 'Logged in with management access' : 'Logged in with read-only access');
  renderConvHead();
});
$('lgdlg').addEventListener('close', () => { if (floodWatch && floodWatch.ui.dlg === 'lgdlg') floodWatch = null; lgAfter = null; lgRun++; lgStop = null; obsEnd('lgobs'); });
async function logout(c) {
  delete state.logins[c.hex];
  saveLogins();
  renderConvHead();
  try { await cmd(new Writer().u8(CMD.LOGOUT).bytes(c.key).done()); } catch (e) { }
}

// Ask a node something and wait for the push that answers it. Resolves null when nothing came back.
async function nodeRequest(c, frame, key) {
  nodeBusy = true; renderConvHead();
  let res = null, waited = '', last = null, asked = 0;
  // Asked twice at most: a request or its answer lost on the way is the usual reason for silence.
  // No late listening here: the buttons stay locked while this waits.
  for (let tries = 1; tries <= 2 && !res && state.online; tries++) {
    try {
      const f = await cmd(frame);
      if (f[0] !== RESP.SENT) break;
      const plan = replyPlan(c, f);
      last = plan; asked = tries;
      waited = ' after ' + (tries > 1 ? 'asking twice, ' : '') + secsText(plan.wait) + (tries > 1 ? ' each' : '') + (plan.hops ? ' (' + plan.hops + (plan.hops === 1 ? ' repeater' : ' repeaters') + ' each way)' : '');
      res = await waitPush(key + ':' + c.hex.slice(0, 12), plan.wait);
      if (res) paceNote(plan.flood, plan.crossings, Date.now() - plan.t0);
    } catch (e) { if (e.message !== 'timeout') break; }
  }
  nodeBusy = false; renderConvHead();
  if (!res) {
    const now = state.contacts.get(c.hex) || c;
    logFail(c, 'No answer' + waited, { k: key, why: last ? 'none' : 'unsent', flood: last ? !!last.flood : null, hops: (pathHops(now.pathLen, now.path) || []).map(toHex), tries: asked, waitMs: last ? Math.round(last.wait) : 0 },
      !last ? 'The node could not send the request.' : state.logins[c.hex] ? 'The node did not reply. It may be out of reach, or it may have forgotten the login: try logging in again.' : 'Nodes only answer after a login. Log in first.');
  }
  return res;
}
function span(secs) {
  const d = Math.floor(secs / 86400), h = Math.floor(secs % 86400 / 3600), m = Math.floor(secs % 3600 / 60);
  return d ? d + ' d ' + h + ' h' : h ? h + ' h ' + m + ' min' : m ? m + ' min' : secs + ' s';
}
async function askStatus(c) {
  const d = await nodeRequest(c, new Writer().u8(CMD.STATUS).bytes(c.key).done(), 'status');
  if (!d) return;
  const dv = new DataView(d.buffer, d.byteOffset, d.byteLength), rows = [];
  const u16 = (o) => dv.getUint16(o, true), i16 = (o) => dv.getInt16(o, true), u32 = (o) => dv.getUint32(o, true);
  if (d.length >= 24) {
    rows.push(['Battery', (u16(0) / 1000).toFixed(2) + ' V'], ['Up for', span(u32(20))],
      ['Noise floor', i16(4) + ' dBm'], ['Last signal', 'RSSI ' + i16(6) + ' dBm' + (d.length >= 44 ? ', SNR ' + i16(42) / 4 + ' dB' : '')],
      ['Packets', u32(8) + ' received, ' + u32(12) + ' sent'], ['Time transmitting', span(u32(16))], ['Waiting to send', String(u16(2))]);
  }
  if (d.length >= 48) {
    rows.push(['Flood', u32(32) + ' received, ' + u32(24) + ' sent'], ['Direct', u32(36) + ' received, ' + u32(28) + ' sent'],
      ['Duplicates', u16(46) + ' flood, ' + u16(44) + ' direct'], ['Error events', String(u16(40))]);
  }
  if (c.type === 2 && d.length >= 56) rows.push(['Time receiving', span(u32(48))], ['Receive errors', String(u32(52))]);
  card(c, 'Status', rows.length ? rows : [['Raw', toHex(d)]]);
}
// Telemetry is Cayenne LPP: channel, type, then a big-endian value whose size depends on the type.
const LPP = {
  0: [1, 'Digital in', (v) => String(v.getUint8(0))], 1: [1, 'Digital out', (v) => String(v.getUint8(0))],
  2: [2, 'Analog in', (v) => String(v.getInt16(0) / 100)], 3: [2, 'Analog out', (v) => String(v.getInt16(0) / 100)],
  100: [4, 'Value', (v) => String(v.getUint32(0))], 101: [2, 'Light', (v) => v.getUint16(0) + ' lux'],
  102: [1, 'Presence', (v) => (v.getUint8(0) ? 'yes' : 'no')], 103: [2, 'Temperature', (v) => (v.getInt16(0) / 10).toFixed(1) + ' °C'],
  104: [1, 'Humidity', (v) => v.getUint8(0) / 2 + ' %'],
  113: [6, 'Acceleration', (v) => [0, 2, 4].map((o) => v.getInt16(o) / 1000).join(', ') + ' g'],
  115: [2, 'Pressure', (v) => (v.getUint16(0) / 10).toFixed(1) + ' hPa'], 116: [2, 'Voltage', (v) => (v.getUint16(0) / 100).toFixed(2) + ' V'],
  117: [2, 'Current', (v) => (v.getUint16(0) / 1000).toFixed(3) + ' A'], 118: [4, 'Frequency', (v) => v.getUint32(0) + ' Hz'],
  120: [1, 'Percentage', (v) => v.getUint8(0) + ' %'], 121: [2, 'Altitude', (v) => v.getInt16(0) + ' m'],
  125: [2, 'Concentration', (v) => v.getUint16(0) + ' ppm'], 128: [2, 'Power', (v) => v.getUint16(0) + ' W'],
  130: [4, 'Distance', (v) => (v.getUint32(0) / 1000).toFixed(3) + ' m'], 131: [4, 'Energy', (v) => (v.getUint32(0) / 1000).toFixed(3) + ' kWh'],
  132: [2, 'Direction', (v) => v.getUint16(0) + '°'], 133: [4, 'Time', (v) => new Date(v.getUint32(0) * 1000).toLocaleString()],
  134: [6, 'Rotation', (v) => [0, 2, 4].map((o) => v.getInt16(o) / 100).join(', ') + ' °/s'],
  135: [3, 'Colour', (v) => '#' + toHex([v.getUint8(0), v.getUint8(1), v.getUint8(2)])],
  136: [9, 'Position', (v) => { const i24 = (o) => ((v.getInt8(o) << 16) | v.getUint16(o + 1)); return (i24(0) / 1e4).toFixed(4) + ', ' + (i24(3) / 1e4).toFixed(4) + ', ' + (i24(6) / 100).toFixed(0) + ' m'; }],
  142: [1, 'Switch', (v) => (v.getUint8(0) ? 'on' : 'off')],
};
async function askTelemetry(c) {
  const d = await nodeRequest(c, new Writer().u8(CMD.TELEMETRY).bytes([0, 0, 0]).bytes(c.key).done(), 'telem');
  if (!d) return;
  const rows = [];
  let i = 0;
  while (i + 2 <= d.length) {
    const ch = d[i], def = LPP[d[i + 1]];
    if (!def || i + 2 + def[0] > d.length) break;   // padding, or a type this page does not know
    rows.push([def[1] + (ch > 1 ? ' ' + ch : ''), def[2](new DataView(d.buffer, d.byteOffset + i + 2, def[0]))]);
    i += 2 + def[0];
  }
  card(c, 'Telemetry', rows.length ? rows : [['Raw', toHex(d)]]);
}
function renderNodeBar(c) {
  $('nodebar').hidden = !c;
  if (!c) return;
  const lg = state.logins[c.hex];
  $('nodestate').textContent = lg ? (lg.admin ? 'Management access' : 'Read-only access') + ' · logged in ' + ago(lg.at) : 'Not logged in';
  $('nblogin').textContent = lg ? 'Log out' : 'Log in';
  for (const id of ['nblogin', 'nbstatus', 'nbtelem', 'nbdirect']) $(id).disabled = !state.online || nodeBusy;
  const now = state.contacts.get(c.hex) || c;
  $('nbdrop').disabled = !state.online || nodeBusy || now.pathLen === 0xFF;
  $('nbdrop').textContent = now.pathLen === 0xFF ? 'No stored route' : 'Drop route';
  $('nbdirect').hidden = !forwards(c);
}
const barContact = () => { const t = target(state.sel); return t && t.c ? t.c : null; };
// One click: forget the stored route, so whatever is asked next goes out as a flood.
async function dropRoute(c) {
  const f = await cmd(new Writer().u8(CMD.RESET_PATH).bytes(c.key).done());
  if (f[0] !== RESP.OK) throw new Error('The node did not remove the route.');
  await refreshContacts();
  renderConvHead();
}
$('nbdrop').onclick = async () => {
  const c = barContact();
  if (!c) return;
  try { await dropRoute(c); card(c, 'Stored route removed', [['', 'The next login, request or message to this node is sent as a flood.']]); } catch (e) { card(c, 'Route not removed', [['', e.message]]); }
};
$('nblogin').onclick = () => { const c = barContact(); if (c) { if (state.logins[c.hex]) logout(c); else openLogin(c); } };
$('nbstatus').onclick = () => { const c = barContact(); if (c) askStatus(c); };
$('nbtelem').onclick = () => { const c = barContact(); if (c) askTelemetry(c); };
$('nbdirect').onclick = () => { const c = barContact(); if (c) directTest(c); };
$('nbtrace').onclick = () => { const c = barContact(); if (c) openTrace(c); };

// ---------------------------------------------------------------- trace

let tr = null;   // { c, hops, src } for the open trace dialog
function trLine(cls, a, b) { const d = el('div', cls, b == null ? a : null); if (b != null) d.append(el('span', null, a), el('span', null, b)); $('trout').append(d); }
function tracePlan() {   // the hashes a trace packet visits: out along the route and back again
  if (!tr || !tr.hops) return null;
  // A trace packet names its hops with 1, 2, 4 or 8 bytes of their keys. A route stored with 3-byte
  // tags is traced with the first two bytes of each, which still names the same repeaters.
  // Two-byte names are an extension that repeaters on firmware from before late 2025 ignore, so after
  // a failed try the next one falls back to one byte (tr.small), which every repeater understands.
  const size = !tr.small && tr.hops.length && tr.hops[0].length >= 2 ? 2 : 1;
  const out = tr.hops.map((h) => h.slice(0, size));
  if (forwards(tr.c)) out.push(tr.c.key.slice(0, size));
  if (!out.length || out.length * 2 - 1 > 60) return null;
  return { size, list: out.concat(out.slice(0, -1).reverse()) };
}
function trLabel(h) {
  return forwards(tr.c) && tr.c.hex.startsWith(toHex(h)) ? cname(tr.c) : hopName(h);
}
function renderTraceHead(busy) {
  let text;
  if (!tr.hops) text = 'No route to this node is known yet. Discover one first.';
  else if (!tr.hops.length) text = (tr.src === 'found' ? 'Discovered' : 'Stored') + ' route: direct, no repeaters in between.' + (forwards(tr.c) ? '' : ' There is nothing to trace.');
  else text = (tr.src === 'found' ? 'Discovered' : 'Stored') + ' route: this node → ' + tr.hops.map(hopName).join(' → ') + ' → ' + cname(tr.c);
  $('trroute').textContent = text;
  $('trgo').disabled = busy || !state.online || !tracePlan();
  $('trdisc').disabled = busy || !state.online;
}
function openTrace(c) {
  tr = { c, hops: pathHops(c.pathLen, c.path), src: 'stored' };
  $('trname').textContent = 'Route to ' + cname(c);
  $('trout').textContent = '';
  $('trflood').hidden = true;
  floodWatch = null;
  renderTraceHead(false);
  $('trdlg').showModal();
}
let traceWatch = null;   // { tag, steps }: forwards of our own trace that this radio overheard
function showTraceResult(res) {
  saveRoute(tr.c, { k: 'trace', tags: res.hops.map(toHex), snrs: res.snrs });
  $('trout').textContent = '';
  const names = ['This node'].concat(res.hops.map(trLabel), ['This node']);
  res.snrs.forEach((snr, i) => trLine(null, names[i] + ' → ' + names[i + 1], 'SNR ' + snr + ' dB'));
  trLine('msg1', 'Each line is how well the node on the right heard the one on the left.');
}
async function runTrace() {
  const t = tr, plan = tracePlan();
  if (!plan) return;
  obsWatch('trobs');
  $('trout').textContent = '';
  trLine('msg1', 'Tracing…');
  renderTraceHead(true);
  const tag = crypto.getRandomValues(new Uint32Array(1))[0], watch = traceWatch = { tag, steps: new Map() };
  const fw = startWatch(t.c, 'trace', { dlg: 'trdlg', box: 'trflood', note: 'trfnote', map: 'trmap', list: 'trfl' }, () => false);
  fw.plain = true;
  fw.found = { out: t.hops, back: null };
  renderFlood();
  let res = null, sent = false;
  try {
    const w = new Writer().u8(CMD.TRACE).u32(tag).u32(0).u8(plan.size === 2 ? 1 : 0);
    for (const h of plan.list) w.bytes(h);
    const f = await cmd(w.done());
    if (f[0] !== RESP.SENT) throw new Error('refused');
    sent = true;
    // the node's estimate assumes every hop answers promptly; busy repeaters queue a trace behind other traffic
    res = await waitPush('trace:' + tag, new Reader(f.slice(6)).u32() * 2 + 4000);
  } catch (e) { }
  if (tr !== t) return;
  renderTraceHead(false);
  if (res) { showTraceResult(res); return; }
  $('trout').textContent = '';
  if (!sent) { trLine('bad', 'The node could not send the trace.'); logFail(t.c, 'Trace could not be sent', { k: 'trace', why: 'unsent', hops: plan.list.map(toHex) }); return; }

  // Say how far it got. The radio overhears a hop passing the trace on when that hop is in range,
  // and each copy carries one signal reading per hop it has been through.
  const names = ['This node'].concat(plan.list.map(trLabel), ['This node']);
  const far = Math.max(0, ...watch.steps.keys());
  logFail(t.c, 'Trace: no reply', { k: 'trace', why: 'none', hops: plan.list.map(toHex), far, farName: far ? names[far] : null, farSnr: far ? watch.steps.get(far) : null },
    far ? 'Lost somewhere after that point. A trace has one chance at each hop and is not retried.' : 'The first hop most likely did not hear it.');
  if (!far) {
    trLine('bad', 'No reply, and nothing was overheard after this node sent the trace. The first hop, ' + names[1] + ', most likely did not hear it. A trace has one chance at each hop and is not retried.');
  } else {
    const later = [];
    for (let i = far; i < names.length - 1; i++) later.push(names[i] + ' → ' + names[i + 1]);
    trLine('bad', 'No reply. The trace got at least as far as ' + names[far] + ': it was seen passing the trace on (SNR ' + watch.steps.get(far) + ' dB). It was lost on one of the steps after that: ' + later.join(', ') + '.');
  }
  if (plan.size === 2) {
    t.small = true;
    trLine('msg1', 'The next try will name the hops with 1-byte tags instead of 2: repeaters on older firmware do not pass on a trace that uses 2-byte tags.');
  } else {
    trLine('msg1', 'Weak links often work on a second try.');
  }
  const late = lateRow(() => stopWait('trace:' + tag));
  $('trout').append(late.row);
  const stop = countdown(45000, (left) => { late.text.textContent = 'Still listening for another ' + left + ' in case the reply is only late.'; });
  waitPush('trace:' + tag, 45000).then((res) => { stop(); if (tr === t && traceWatch === watch) showTraceResult(res); },
    (e) => { stop(); late.row.textContent = e.message === 'stopped' ? 'Stopped listening.' : 'Stopped listening: no late reply came.'; });
}
// ---- watching a request travel
// Discover and Log in both send one packet and wait for an answer. Sent as a flood, every repeater
// that hears it passes it on once, adding its own tag to the path; sent along a stored route, each
// repeater on the route passes it on in turn. This radio overhears the copies made within earshot,
// which is enough to show how far the request got. The answer is recognised when it comes back.
let floodWatch = null;
const floodMaps = {};
const floodLabel = (h) => (h.c ? (h.guess ? 'probably ' : '') + cname(h.c) : h.hex);
// ui: element ids { dlg, box, note, map, list, steps }. match(p): is this packet a copy of our request?
function startWatch(c, what, ui, match) {
  floodWatch = { c, what, ui, match, t0: Date.now(), body: null, copies: [], found: null, reply: null, flood: null, state: 'sending',
                 route: pathHops(c.pathLen, c.path) || [] };
  renderFlood();
  return floodWatch;
}
function floodSee(e, loop) {
  const fw = floodWatch, p = e.p;
  if (!fw || !p || !state.self) return;
  const d = p.payload;
  if (fw.match(p)) {
    const body = toHex(d);
    if (!fw.body) fw.body = body;   // every copy of one packet carries the same payload
    if (fw.body !== body) return;
    let hops = p.hops;
    if (p.route >= 2) {   // along a route the path lists the hops still to come, so the ones done are the rest
      const done = fw.route.length - p.hops.length;
      if (done <= 0) return;
      hops = fw.route.slice(0, done);
    }
    if (!hops.length) return;
    fw.copies.push({ dt: e.t - fw.t0, hex: hops.map(toHex).join(''), ps: hops[0].length, snr: e.snr, loop, yagi: !!e.yagi, rx: e.rx, ysnr: e.ysnr });
    renderFlood();
  } else if (!loop && !fw.reply && (p.type === 1 || p.type === 8) && d.length >= 2 && d[0] === state.self.pubkey[0] && d[1] === fw.c.key[0]) {
    fw.reply = { snr: e.snr, dt: e.t - fw.t0 };   // the answer, as this radio heard it arrive
    renderFlood();
  }
}
function renderFlood() {
  const fw = floodWatch;
  if (!fw) return;
  const ui = fw.ui;
  $(ui.box).hidden = false;
  const copies = fw.copies.map((cp) => Object.assign({ hops: resolveRoute({ path: cp.hex, ps: cp.ps }) }, cp));
  const list = $(ui.list);
  list.textContent = '';
  for (const cp of copies) {
    const row = el('div');
    row.append(el('span', null, 'This node → ' + cp.hops.map(floodLabel).join(' → ')),
      el('span', null, '+' + (cp.dt / 1000).toFixed(1) + ' s · ' + (cp.loop ? 'the repeater on this machine' : rxSnrText(cp))));
    list.append(row);
  }
  const relays = new Set(copies.map((cp) => cp.hex.slice(-cp.ps * 2))), deepest = Math.max(0, ...copies.map((cp) => cp.hops.length));
  const heard = copies.length + (copies.length === 1 ? ' copy' : ' copies') + ' passed on by ' + relays.size + (relays.size === 1 ? ' repeater' : ' repeaters') + ', up to ' + deepest + (deepest === 1 ? ' hop' : ' hops') + ' out';
  const geo = floodGeo(fw, copies);
  const ghostNote = (geo.ghosts.length ? ' Hollow markers (' + geo.ghosts.join(', ') + ') are repeaters whose position is not known, because this node has not heard an advert from them yet: they are drawn at a made-up spot only so the link can be shown.' : '')
    + (geo.me ? '' : ' Give this node a position in Settings to have lines start from it.');
  $(ui.note).textContent = fw.plain ? 'Solid line: the route being traced.' + ghostNote : (copies.length ? 'Overheard ' + heard + '. ' : fw.state === 'sending' || fw.state === 'waiting' ? 'Listening for repeaters passing the ' + fw.what + ' on… ' : 'No repeater was overheard passing the ' + fw.what + ' on. ')
    + 'Only copies made within earshot of this radio can be seen. Grey lines: the ' + fw.what + ' travelling.' + (fw.what === 'request' ? ' Solid: the route found. Dashed: the way the answer came back.' : '') + ghostNote;

  if (ui.steps) {
    const box = $(ui.steps);
    box.textContent = '';
    const step = (cls, title, text) => { const d = el('div', cls); d.append(el('b', null, title), text); box.append(d); };
    step(fw.state === 'sending' ? 'wait' : fw.state === 'unsent' ? 'fail' : 'done', 'Sent',
      fw.state === 'sending' ? 'Handing it to the radio' : fw.state === 'unsent' ? 'The node could not send it' : fw.flood ? 'As a flood: no route is stored, so every repeater passes it on' : 'Along the stored route' + (fw.route.length ? ' through ' + fw.route.map(hopName).join(' → ') : ', straight to the node'));
    step(copies.length ? 'done' : fw.state === 'none' ? 'fail' : 'wait', 'Passed on', copies.length ? heard : fw.state === 'ok' ? 'Nothing overheard: the node may have heard this radio itself' : fw.state === 'none' ? 'Nothing overheard: the first repeater may not have heard this radio' : 'Listening…');
    step(fw.state === 'ok' ? 'done' : fw.state === 'none' || fw.state === 'refused' ? 'fail' : 'wait', 'Answer',
      fw.state === 'ok' ? 'Logged in' + (fw.reply ? ', answer heard after ' + (fw.reply.dt / 1000).toFixed(1) + ' s at SNR ' + fw.reply.snr + ' dB' : '')
      : fw.state === 'refused' ? 'The node answered, but refused' : fw.state === 'none' ? (fw.reply ? 'Something came back but was not a login' : 'Nothing came back in time') : 'Waiting…');
  }
  drawFlood(fw, geo);
}
// Work out what to draw. A repeater this node has never heard an advert from has no known
// position; rather than drop its line, it is drawn as a hollow 'ghost' at a made-up spot: part-way
// to the next known place, or a short way off when nothing known lies beyond it.
function floodGeo(fw, copies) {
  const me = state.self && hasPos(state.self) ? [state.self.lat, state.self.lon] : null;
  const target = hasPos(fw.c) ? [fw.c.lat, fw.c.lon] : null;
  const lines = [], marks = new Map(), ghosts = new Map();
  const at = (h) => (h.c && hasPos(h.c) ? [h.c.lat, h.c.lon] : null);
  const run = (start, hops, end, cls) => {
    const pts = start ? [start] : [];
    for (let i = 0; i < hops.length; i++) {
      const h = hops[i];
      let ll = at(h);
      if (ll) marks.set(h.c.hex, { ll, name: cname(h.c), cls: 'rep' });
      else if (pts.length) {
        const prev = pts[pts.length - 1];
        let gap = 1, next = null;   // unknown hops in a row, and the next known place after them
        for (let j = i + 1; j <= hops.length; j++) {
          next = j < hops.length ? at(hops[j]) : end;
          if (next || j === hops.length) break;
          gap++;
        }
        if (next) ll = [prev[0] + (next[0] - prev[0]) / (gap + 1), prev[1] + (next[1] - prev[1]) / (gap + 1)];
        else { const ang = parseInt(h.hex.slice(0, 2), 16) / 256 * 2 * Math.PI; ll = [prev[0] + 0.035 * Math.cos(ang), prev[1] + 0.05 * Math.sin(ang)]; }
        const id = h.hex + '@' + ll[0].toFixed(4) + ',' + ll[1].toFixed(4);
        ghosts.set(id, { ll, name: (h.c ? cname(h.c) : h.hex) + ' (position unknown)', cls: 'ghost', hex: h.c ? cname(h.c) : h.hex });
      }
      if (ll) pts.push(ll);
    }
    if (end) pts.push(end);
    if (pts.length > 1) lines.push([pts, cls]);
  };
  const viaHops = (hops) => (hops && hops.length ? resolveRoute({ path: hops.map(toHex).join(''), ps: hops[0].length }) : []);
  for (const cp of copies) run(me, cp.hops, null, 'fline');
  if (fw.found) {
    run(me, fw.found.hops || viaHops(fw.found.out), target, 'rline');
    // the reply's path was built up on its way to us, so it reads from the node's side towards this one
    if (fw.found.back) run(target, viaHops(fw.found.back), me, 'bline');
  } else if (fw.state === 'ok') {
    run(me, viaHops(fw.route), target, 'rline');   // logged in: the route now in use
  }
  if (target) marks.set(fw.c.hex, { ll: target, name: cname(fw.c), cls: 'chat' });
  return { me, lines, marks: Array.from(marks.values()).concat(Array.from(ghosts.values())), ghosts: Array.from(new Set(Array.from(ghosts.values()).map((g) => g.hex))) };
}
// Draw what floodGeo worked out on the small map with element id 'id'. holder remembers the framing.
async function drawGeoOn(id, geo, holder, wanted) {
  try { await loadLeaflet(); } catch (e) { return; }
  if (!wanted()) return;
  if (!geo.lines.length && !geo.marks.length && !geo.me && !(geo.offers && geo.offers.length)) { $(id).hidden = true; return; }
  $(id).hidden = false;
  let fm = floodMaps[id];
  if (!fm) {
    const m = L.map(id).setView([20, 0], 2);
    baseTiles().addTo(m);
    fm = floodMaps[id] = { map: m, layer: L.layerGroup().addTo(m) };
  }
  fm.map.invalidateSize();
  fm.layer.clearLayers();
  for (const [pts, cls] of geo.lines) L.polyline(pts, { className: cls }).addTo(fm.layer);
  let all = geo.me ? [geo.me] : [];
  // repeaters on offer, not yet part of the route: drawn underneath, clicked to add, and left out of the framing
  for (const mk of geo.offers || []) {
    L.circleMarker(mk.ll, { radius: mk.r || 6, className: 'mk ' + (mk.cls || 'mk-offer') }).bindTooltip(el('span', null, mk.name), { direction: 'top', offset: [0, -6] })
      .on('click', mk.click).addTo(fm.layer);
  }
  for (const mk of geo.marks) {
    L.circleMarker(mk.ll, { radius: 7, className: 'mk mk-' + mk.cls })
      .bindTooltip(el('span', null, mk.name), { permanent: geo.marks.length <= 8, direction: 'top', offset: [0, -6] }).addTo(fm.layer);
    all.push(mk.ll);
  }
  if (!all.length && geo.offers) all = geo.offers.map((mk) => mk.ll);
  if (geo.me) L.circleMarker(geo.me, { radius: 8, className: 'mk mk-self' }).bindTooltip(el('span', null, 'This node'), { permanent: true, direction: 'bottom', offset: [0, 6] }).addTo(fm.layer);
  const shape = all.map((q) => q[0].toFixed(3) + ',' + q[1].toFixed(3)).join(';') + ':' + geo.lines.length;
  if (holder.shape !== shape && all.length) {   // re-frame only when something new appears
    holder.shape = shape;
    if (holder.hold) holder.hold = false;   // a click on the map changed the route: leave the view where the user put it
    else if (all.length > 1) fm.map.fitBounds(L.latLngBounds(all).pad(0.25), { maxZoom: 14 }); else fm.map.setView(all[0], 12);
  }
}
function drawFlood(fw, geo) {
  return drawGeoOn(fw.ui.map, geo, fw, () => floodWatch === fw && $(fw.ui.dlg).open);
}

// ---- the last known route to a contact or node, shown above its conversation
let routeSig = '', routeShown = true;
const routeHolder = {};
try { routeShown = localStorage.getItem('mcweb:routemap') !== '0'; } catch (e) { }
function renderRoutePanel(c) {
  $('routepanel').hidden = !c;
  if (!c) { routeSig = ''; return; }
  const kinds = state.routes[contactId(c)] || {}, hops = pathHops(c.pathLen, c.path), me = state.self, adv = advRouteOf(c);
  const sameAsAdv = !!adv && !!hops && hops.map(toHex).join(' ') === adv.hops.map(toHex).join(' ');
  const sig = JSON.stringify([c.hex, c.pathLen, hops ? hops.map(toHex) : null, c.lat, c.lon, me && me.lat, me && me.lon, routeShown, state.contacts.size, adv && adv.t, adv && adv.hops.map(toHex),
    kinds.login && kinds.login.ts, kinds.trace && kinds.trace.ts, kinds.disc && kinds.disc.ts]);
  if (sig === routeSig) return;   // nothing changed since it was last drawn
  routeSig = sig;

  $('routetoggle').textContent = routeShown ? 'Hide map' : 'Show map';
  $('routenote').textContent = !hops && adv ? 'Route from its latest advert, heard ' + ago(adv.t) + ': ' + advRouteText(c, adv) + '. It is the way the advert came, turned round, and has not been tried; nothing is stored yet, so the next message still floods.'
    : !hops ? 'No route to ' + cname(c) + ' is stored and no advert from it has been heard, so the next message to it floods. A login, trace or discovery that succeeds will record one here.'
    : !hops.length ? 'Last known route: direct, with no repeaters in between.'
    : 'Last known route: this node → ' + hops.map(hopName).join(' → ') + ' → ' + cname(c);
  const use = $('routeuse');
  use.hidden = !adv || sameAsAdv;
  use.onclick = async () => {
    use.disabled = true;
    try { await rvSetPath(c, adv.hops, adv.size); routeSig = ''; renderRoutePanelSoon(); } catch (e) { alert(e.message); }
    use.disabled = false;
  };

  // what the last successful login, trace and discovery found
  const info = $('routeinfo');
  info.textContent = '';
  const row = (a, b) => { const d = el('div'); d.append(el('span', null, a), el('span', null, b)); info.append(d); };
  const lg = kinds.login, trc = kinds.trace, dsc = kinds.disc;
  if (adv && hops) row('Latest advert, heard ' + ago(adv.t) + (sameAsAdv ? ': it came the same way as the stored route' : ': ' + advRouteText(c, adv)), '');
  if (lg) {
    row('Logged in ' + ago(lg.ts) + ', ' + (lg.admin ? 'management access' : 'read-only access') + (lg.flood ? ', sent as a flood' : ', sent along the route')
      + (lg.relays ? ', ' + lg.relays + (lg.relays === 1 ? ' relay' : ' relays') + ' overheard' : ''),
      lg.replyMs != null ? 'answer in ' + (lg.replyMs / 1000).toFixed(1) + ' s' + (lg.replySnr != null ? ' at SNR ' + lg.replySnr + ' dB' : '') : '');
  }
  if (trc && trc.tags && trc.snrs) {
    const label = (tag) => (forwards(c) && c.hex.startsWith(tag) ? cname(c) : hopName(fromHex(tag)));
    const names = ['This node'].concat(trc.tags.map(label), ['This node']);
    row('Traced ' + ago(trc.ts) + ': how well each node heard the one before it', '');
    trc.snrs.forEach((snr, i) => row('  ' + names[i] + ' → ' + names[i + 1], 'SNR ' + snr + ' dB'));
  }
  if (dsc) {
    const via = (list) => (list && list.length ? list.map((h) => hopName(fromHex(h))).join(' → ') : 'direct');
    row('Discovered ' + ago(dsc.ts) + ': out via ' + via(dsc.out), 'back via ' + via(dsc.back));
  }

  $('routemap').hidden = !routeShown;
  if (!routeShown) return;
  const drawn = hops || (adv ? adv.hops : null);   // no stored route: the advert's
  const geo = floodGeo({ c, found: drawn ? { out: drawn, back: null } : null, state: '' }, []);
  if (!geo.me && !geo.marks.length) {
    $('routemap').hidden = true;
    $('routenote').textContent += ' Neither this node nor ' + cname(c) + ' has a known position, so there is nothing to put on a map.';
    return;
  }
  if (geo.ghosts.length) $('routenote').textContent += ' Hollow markers (' + geo.ghosts.join(', ') + ') stand for repeaters whose position is not known.';
  const want = c.hex;
  drawGeoOn('routemap', geo, routeHolder, () => { const t = target(state.sel); return routeShown && !!t && !!t.c && t.c.hex === want; });
}
// ---- building a route by hand
// rb.hops: the repeaters chosen, in order. Each has 'key', as many bytes of its public key as are
// known (all 32 when picked from the contacts, 1 to 3 when typed as a tag), and 'c' when it is, or
// probably is, a known contact.
let rb = null, rbBusy = false;
const rbHolder = {};
// ---- observer feedback. The node remembers each packet it sends, and /api/heard asks a public
// analyzer which of its observers reported that packet. A watch shows, in one box, the packets sent
// since it began. Observers report over the internet, seconds after the fact, so a packet is asked
// about again and again for three minutes before silence is taken as an answer.
const OBS_TYPES = { 0: 'Request', 1: 'Response', 2: 'Message', 3: 'Acknowledgement', 4: 'Advert', 5: 'Channel message', 6: 'Group data', 7: 'Login', 8: 'Route reply', 9: 'Trace', 10: 'Multi-part packet', 11: 'Control packet' };
const OBS_WINDOW = 180;   // seconds; the node stops asking about a packet after this
const obs = { watches: new Map(), timer: null, busy: false, info: null, places: new Map(), placesAt: 0 };
// Where each observer is: id -> [name, region, lat, lon, town, state], which the node looks up once every few days
async function obsPlaces() {
  if (Date.now() - obs.placesAt < 120000) return;
  obs.placesAt = Date.now();
  try {
    const r = await fetch(apiUrl('/api/observers'), { cache: 'no-store' }), d = r.ok ? await r.json() : null;
    if (d && d.obs && typeof d.obs === 'object') obs.places = new Map(Object.entries(d.obs));
    if (!d || !d.ts) obs.placesAt = Date.now() - 100000;   // not ready yet: ask again soon
  } catch (e) { }
}
function obsWatch(boxId, types) {   // start a watch, or carry on with the one this box has
  let w = obs.watches.get(boxId);
  if (!w) { w = { t0: Date.now(), types: types || null, tx: new Map() }; obs.watches.set(boxId, w); }
  w.touched = Date.now();
  obsRender(boxId);
  if (!obs.timer && !obs.busy) obs.timer = setTimeout(obsPoll, 1500);
}
function obsEnd(boxId) {
  obs.watches.delete(boxId);
  const box = $(boxId);
  if (box) { box.textContent = ''; box.hidden = true; }
}
async function obsPoll() {
  obs.timer = null;
  if (!obs.watches.size || obs.busy) return;
  obs.busy = true;
  try {
    const r = await fetch(apiUrl('/api/heard'), { cache: 'no-store' });
    if (r.ok) {
      const d = await r.json(), at = Date.now();
      await obsPlaces();
      obs.info = { on: !!d.on, err: d.err || '', lag: d.lag, lagAge: d.lagAge, srcs: typeof d.src === 'string' ? d.src.split(' ').filter(Boolean) : [], at };
      for (const [id, w] of obs.watches) {
        for (const x of Array.isArray(d.tx) ? d.tx : []) {
          if (at - x.age < w.t0 - 500 || (w.types ? !w.types.includes(x.ty) : x.ty === 3)) continue;
          w.tx.set(x.q, Object.assign({ at }, x));
        }
        obsRender(id);
      }
    } else obs.info = { on: true, err: 'the node answered ' + r.status, lag: -1, src: '', at: Date.now() };
  } catch (e) { obs.info = { on: true, err: 'the node did not answer', lag: -1, src: '', at: Date.now() }; }
  obs.busy = false;
  const now = Date.now();
  let live = false;
  for (const w of obs.watches.values()) {
    if (now - w.touched < 45000) live = true;
    for (const x of w.tx.values()) if (x.age + (now - x.at) < (OBS_WINDOW + 8) * 1000) live = true;
  }
  if (live && obs.info.on !== false) obs.timer = setTimeout(obsPoll, 4000);
}
function obsName(tag) {   // the repeater a path tag stands for, when exactly one known repeater fits
  const m = Array.from(state.contacts.values()).filter((c) => forwards(c) && c.hex.startsWith(tag));
  if (m.length === 1) return cname(m[0]);
  const d = m.length ? null : dirUnique(tag);
  return d && d.name ? d.name : tag;
}
// Where a reported copy was in its journey: { k: hops passed (0: sent by this node), of, text }
function obsStage(x, v, path) {
  const tags = x.tags || [];
  let k = 0, last = '';
  if (x.ty === 9) { k = v; last = k ? tags[k - 1] : ''; }
  else if (x.rt === 2 || x.rt === 3) { k = Math.max(0, tags.length - path.length); last = k ? tags[k - 1] : ''; }
  else { k = path.length; last = k ? path[k - 1] : ''; }
  const direct = x.ty === 9 || x.rt === 2 || x.rt === 3;
  return { k, direct, text: !k ? 'straight from this node' : 'from ' + obsName(last) + ', ' + (direct ? 'hop ' + k + ' of ' + tags.length : k + (k === 1 ? ' hop out' : ' hops out')) };
}
// A reply on its way back: a flood has gathered the repeaters it passed, a routed one lists those still to come
function obsReplyStage(rt, path) {
  const flood = rt === 0 || rt === 1, k = path.length;
  return { k, direct: false, text: flood ? (k ? 'from ' + obsName(path[k - 1]) + ', ' + k + (k === 1 ? ' hop' : ' hops') + ' from the sender' : 'straight from the sender')
                                         : k + (k === 1 ? ' hop' : ' hops') + ' still to go' };
}
// Reports gathered by the town their observers are in, the farthest from this node first. Each
// observer is listed once, with the copy that had got furthest (or, for a flood, that came first).
// heard: [{ o: a report, st: its stage }]; t0: when the packet was sent, unix seconds.
function obsGroups(heard, t0) {
  const per = new Map(), groups = new Map(), me = state.self && hasPos(state.self) ? state.self : null, regionKm = new Map();
  const place = (id) => { const p = obs.places.get(id); return Array.isArray(p) ? p : null; };
  const kmTo = (p) => (me && p && typeof p[2] === 'number' && typeof p[3] === 'number' ? kmBetween(me, { lat: p[2], lon: p[3] }) : -1);
  for (const p of obs.places.values()) { const d = kmTo(p); if (d >= 0 && p[1]) regionKm.set(p[1], regionKm.has(p[1]) ? (regionKm.get(p[1]) + d) / 2 : d); }
  for (const h of heard) {
    const id = h.o[2] || h.o[0], cur = per.get(id);
    if (!cur) per.set(id, { best: h, n: 1 });
    else { cur.n++; if (h.st.direct ? h.st.k > cur.best.st.k : (h.o[6] || 1e12) < (cur.best.o[6] || 1e12)) cur.best = h; }
  }
  for (const e of per.values()) {
    const o = e.best.o, p = place(o[2]), town = p && p[4] ? p[4].replace(/^(Town|City|Village|Borough) of /, '') + (p[5] ? ', ' + p[5] : '') : '';
    const label = town || (o[1] ? 'Region ' + o[1] + ', position not published' : 'Position not published');
    let g = groups.get(label);
    if (!g) groups.set(label, g = { label, km: -1, about: false, list: [] });
    const d = kmTo(p);
    if (d >= 0) g.km = Math.max(g.km, d);
    else if (!town && regionKm.has(o[1]) && g.km < 0) { g.km = regionKm.get(o[1]); g.about = true; }
    g.list.push(e);
  }
  return Array.from(groups.values()).sort((a, b) => b.km - a.km || a.label.localeCompare(b.label)).map((g) => {
    const line = el('div', 'heard');
    line.append(el('b', null, g.label), g.km >= 0 ? ' · ' + (g.about ? 'region about ' : '') + Math.round(g.km) + ' km away' : '', ' — ');
    g.list.forEach((e, i) => {
      const o = e.best.o, dt = o[6] && t0 ? Math.round(o[6] - t0) : null, info = obs.info;
      if (i) line.append('; ');
      const from = info && info.srcs[o[7] || 0];   // the analyzer that passed this report on
      if (o[2] && from && /^https:\/\//.test(from)) {
        const a = el('a', null, o[0] || 'an observer');
        a.href = from + '/#/observers/' + o[2].toUpperCase(); a.target = '_blank'; a.rel = 'noopener noreferrer';
        line.append(a);
      } else line.append(o[0] || 'an observer');
      line.append(' (' + [e.best.st.text, o[3] != null ? 'SNR ' + (o[3] > 0 ? '+' : '') + o[3] + ' dB' : '', dt != null && dt >= -5 && dt < 900 ? Math.max(0, dt) + ' s after sending' : '',
                          e.n > 1 ? e.n + ' copies' : ''].filter(Boolean).join(', ') + ')');
    });
    return line;
  });
}
function obsRender(boxId) {
  const box = $(boxId), w = obs.watches.get(boxId), info = obs.info;
  if (!box || !w) return;
  box.hidden = false;
  box.textContent = '';
  box.append(el('h4', null, 'Heard by observers'));
  if (info && info.on === false) { box.append(el('div', 'obsnote', 'Observer feedback is turned off on the node (observer_url = off).')); return; }
  const hosts = info ? info.srcs.map((u) => u.replace(/^https?:\/\//, '')) : [], many = hosts.length > 1;
  const host = hosts.length ? hosts.slice(0, -1).join(', ') + (many ? ' and ' : '') + hosts[hosts.length - 1] : 'the public analyzer';
  const late = info && info.lag > 90;
  box.append(el('div', 'obsnote', !info ? 'Asking which observers reported the packet…'
    : info.err ? (many ? 'The analyzers' : 'The analyzer') + ' could not be asked just now (' + info.err + '). Trying again.'
    : 'From ' + host + (info.lag >= 0 ? ': ' + (many ? 'the newest report among them' : 'its newest report') + ' is ' + span(info.lag) + ' old' + (late ? ', so reports are running late' : '') : '')
      + '. An observer reports only what it hears itself, a few seconds after the fact; silence means no observer was in range of a radio that sent the packet, not that it went nowhere.'));
  const rows = Array.from(w.tx.values()).sort((a, b) => b.q - a.q), now = Date.now(), tally = new Map();
  for (const x of rows) for (const [, list] of x.obs || []) for (const o of new Set(list.map((o) => o[1] || '?'))) tally.set(o, (tally.get(o) || 0) + 1);
  if (rows.length > 1 && tally.size) {
    box.append(el('div', 'obsnote', 'Regions that reported any of these ' + rows.length + ' packets: ' + Array.from(tally.entries()).sort((a, b) => b[1] - a[1]).map(([r, n]) => r + ' ×' + n).join(', ') + '.'));
  }
  if (!rows.length) { box.append(el('div', 'obstx', 'Nothing has been sent yet.')); return; }
  for (const x of rows.slice(0, 5)) {
    const age = (x.age + (now - x.at)) / 1000, row = el('div', 'obstx');
    row.append(el('b', null, (OBS_TYPES[x.ty] || 'Packet') + ' sent ' + span(Math.round(age)) + ' ago' + (x.n > 1 ? ', ' + x.n + ' times' : '')));
    const heard = [];
    for (const [v, list] of x.obs || []) for (const o of list) heard.push({ o, st: obsStage(x, v, Array.isArray(o[5]) ? o[5] : []) });
    const groups = obsGroups(heard, x.t), left = Math.round(OBS_WINDOW - age);
    if (groups.length) row.append(el('div', null, heard.length + (heard.length === 1 ? ' report from ' : ' reports from ') + groups.length + (groups.length === 1 ? ' place' : ' places') + ', the farthest first:'));
    for (const g of groups) row.append(g);
    if (!heard.length) {
      row.append(el('div', null, x.got < 0 ? (age > OBS_WINDOW ? 'The observers were never asked about this one.' : 'Asking the observers…')
        : left > 0 ? 'No report yet, ' + span(Math.round(x.got / 1000)) + ' after sending' + (late ? '; the analyzer is behind, so this proves little so far' : '') + '. Asking again for another ' + span(left) + '.'
        : 'No observer reported it in ' + span(OBS_WINDOW) + '.'));
    }
    if (x.ask) {   // a login or a request: was an answer to it seen on its way back?
      const reps = Array.isArray(x.rep) ? x.rep : [];
      for (const [ty, rt, seen, list] of reps) {
        const back = (Array.isArray(list) ? list : []).map((o) => ({ o, st: obsReplyStage(rt, Array.isArray(o[5]) ? o[5] : []) })), dt = Math.round(seen - x.t);
        row.append(el('b', null, 'It was answered: a reply was seen' + (dt >= -5 && dt < 900 ? ' ' + Math.max(0, dt) + ' s after sending' : '') + (rt === 0 || rt === 1 ? ', coming back as a flood' : ', coming back along a route')
          + '. Observers hearing it does not mean it reached this node.'));
        for (const g of obsGroups(back, x.t)) row.append(g);
      }
      if (!reps.length && x.got >= 0) row.append(el('div', null, left > 0 ? 'No reply to it has been seen by any observer yet.' : 'No reply to it was seen by any observer: the node asked most likely never received it.'));
    }
    box.append(row);
  }
  if (rows.length > 5) box.append(el('div', 'obsnote', 'The ' + (rows.length - 5) + ' packets before these are not shown.'));
}
function traceOnce(list, size) {   // send one trace along these tags; resolves { res, sent, watch }
  const tag = crypto.getRandomValues(new Uint32Array(1))[0], watch = traceWatch = { tag, steps: new Map() };
  const w = new Writer().u8(CMD.TRACE).u32(tag).u32(0).u8(size === 4 ? 2 : size === 2 ? 1 : 0);
  for (const h of list) w.bytes(h);
  return cmd(w.done()).then((f) => {
    if (f[0] !== RESP.SENT) return { res: null, sent: false, watch };
    const t0 = Date.now(), slow = Math.max(paceOf(false, 0.9), airtimeMs(40) * 2.5);
    return waitPush('trace:' + tag, Math.max(new Reader(f.slice(6)).u32() * 2 + 4000, 3000 + (list.length + 1) * slow * 1.5)).then((res) => {
      paceNote(false, list.length + 1, Date.now() - t0);
      return { res, sent: true, watch };
    }, () => ({ res: null, sent: true, watch }));
  }, () => ({ res: null, sent: false, watch }));
}
function rbFromStored() {
  const hops = pathHops(rb.c.pathLen, rb.c.path) || [];
  rb.hops = hops.map((h) => {
    const m = Array.from(state.contacts.values()).filter((c) => forwards(c) && c.hex.startsWith(toHex(h)));
    return m.length === 1 ? { key: m[0].key, c: m[0] } : { key: h, c: null };
  });
}
const rbMaxSize = () => (rb.hops.length ? Math.min(3, ...rb.hops.map((h) => h.key.length)) : 3);
const rbSize = () => Math.min(Number($('rbsize').value) || 1, rbMaxSize());
const rbLabel = (h) => (h.c ? (h.key.length < 32 ? 'probably ' : '') + cname(h.c) : toHex(h.key));
function openBuilder(c) {
  rb = { c, hops: [] };
  rbFromStored();
  $('rbname').textContent = 'Build a route to ' + cname(c);
  $('rbsize').value = String(Math.min(2, rbMaxSize()));
  $('rbtag').value = '';
  $('rbout').textContent = '';
  $('rberr').className = 'err'; $('rberr').textContent = '';
  $('rbdlg').showModal();
  renderBuilder();
}
function renderBuilder() {
  if (!rb) return;
  const chain = $('rbchain');
  chain.textContent = '';
  chain.append(el('span', 'end', 'This node'));
  rb.hops.forEach((h, i) => {
    const pill = el('span', 'hop', rbLabel(h)), x = el('button', null, '×');
    x.title = 'Take ' + rbLabel(h) + ' out of the route';
    x.onclick = () => { rb.hops.splice(i, 1); renderBuilder(); };
    pill.append(x);
    chain.append(el('i', null, '→'), pill);
  });
  chain.append(el('i', null, '→'), el('span', 'end', cname(rb.c)));

  const max = rbMaxSize();
  for (const o of $('rbsize').options) o.disabled = Number(o.value) > max;
  $('rbsize').value = String(rbSize());

  // repeaters to choose from: those that answered 'who can hear me' first, then nearest to the end of the route so far
  const last = rb.hops.length ? rb.hops[rb.hops.length - 1].c : state.self, from = last && hasPos(last) ? last : null;
  const used = new Set(rb.hops.map((h) => (h.c ? h.c.hex : '')));
  const dist = (c) => (from && hasPos(c) ? kmBetween(from, c) : Infinity);
  const cands = Array.from(state.contacts.values()).filter((c) => forwards(c) && c.hex !== rb.c.hex && !used.has(c.hex))
    .sort((a, b) => (near.rows.has(b.hex) ? 1 : 0) - (near.rows.has(a.hex) ? 1 : 0) || dist(a) - dist(b) || cname(a).localeCompare(cname(b)));
  const pick = $('rbpick'), keep = pick.value;
  pick.textContent = '';
  const opt = (value, text) => { const o = el('option', null, text); o.value = value; pick.append(o); };
  opt('', 'Choose…');
  for (const c of cands) {
    opt(c.hex, cname(c) + (near.rows.has(c.hex) ? ' · in direct range of this radio' : '') + (dist(c) < Infinity ? ' · ' + Math.round(dist(c)) + ' km on' : '') + (c.hex === state.cohost ? ' · the repeater on this machine' : ''));
  }
  pick.value = cands.some((c) => c.hex === keep) ? keep : '';

  $('rbtrace').disabled = !state.online || rbBusy || (!rb.hops.length && !forwards(rb.c));
  $('rbuse').disabled = !state.online || rbBusy;
  const geo = floodGeo({ c: rb.c, found: { hops: rb.hops.map((h) => ({ hex: toHex(h.key.slice(0, 3)), c: h.c, guess: !!h.c && h.key.length < 32 })), back: null }, state: '' }, []);
  geo.offers = cands.filter(hasPos).map((c) => ({ ll: [c.lat, c.lon], name: cname(c) + (near.rows.has(c.hex) ? ' · in direct range' : '') + ' · click to add',
    click: () => { if (rbBusy) return; rbHolder.hold = true; rbAddHop({ key: c.key, c }); } }));
  drawGeoOn('rbmap', geo, rbHolder, () => $('rbdlg').open);
}
function rbAddHop(h) {
  rb.hops.push(h);
  if (rb.hops.length * 3 > 64 && rbSize() === 3) $('rbsize').value = '2';
  $('rberr').textContent = '';
  renderBuilder();
}
$('rbadd').onclick = () => {
  const say = (t) => { $('rberr').className = 'err'; $('rberr').textContent = t; };
  const hex = $('rbtag').value.trim().toLowerCase().replace(/\s/g, ''), pickHex = $('rbpick').value;
  if (hex) {
    if (!/^([0-9a-f]{2}){1,3}$/.test(hex)) return say('A tag is 2, 4 or 6 hex characters, the start of a repeater’s key.');
    const m = Array.from(state.contacts.values()).filter((c) => forwards(c) && c.hex.startsWith(hex));
    $('rbtag').value = '';
    rbAddHop({ key: fromHex(hex), c: m.length === 1 ? m[0] : null });
  } else if (pickHex && state.contacts.get(pickHex)) {
    const c = state.contacts.get(pickHex);
    rbAddHop({ key: c.key, c });
  } else return say('Choose a repeater from the list, or type a tag.');
};
$('rbstored').onclick = () => { rbFromStored(); renderBuilder(); };
$('rbclear').onclick = () => { rb.hops = []; renderBuilder(); };
$('rbsize').onchange = () => renderBuilder();
$('rbtrace').onclick = async () => {
  const r = rb, size = Math.min(rbSize(), 2), out = r.hops.map((h) => h.key.slice(0, size)), box = $('rbout');
  const line = (a, b) => { const d = el('div'); d.append(el('span', null, a), el('span', null, b || '')); box.append(d); };
  if (forwards(r.c)) out.push(r.c.key.slice(0, size));
  if (!out.length) return;
  const list = out.concat(out.slice(0, -1).reverse());
  if (list.length > 60) { $('rberr').className = 'err'; $('rberr').textContent = 'That is too long to trace: out and back it comes to ' + list.length + ' hops.'; return; }
  const labels = r.hops.map(rbLabel).concat(forwards(r.c) ? [cname(r.c)] : []);
  const names = ['This node'].concat(labels, labels.slice(0, -1).reverse(), ['This node']);
  box.textContent = '';
  line('Tracing with ' + size + '-byte tags…');
  rbBusy = true; renderBuilder();
  obsWatch('rbobs', [9]);
  const got = await traceOnce(list, size);
  rbBusy = false;
  if (rb !== r) return;
  renderBuilder();
  box.textContent = '';
  if (got.res) {
    saveRoute(r.c, { k: 'trace', tags: got.res.hops.map(toHex), snrs: got.res.snrs });
    line('The route works. How well each node heard the one before it:');
    got.res.snrs.forEach((snr, i) => line('  ' + names[i] + ' → ' + names[i + 1], 'SNR ' + snr + ' dB'));
    return;
  }
  if (!got.sent) { line('The node could not send the trace.'); return; }
  const far = Math.max(0, ...got.watch.steps.keys());
  line(far ? 'No reply. The trace got at least as far as ' + names[far] + ', which was seen passing it on. It was lost somewhere after that.'
    : 'No reply, and nothing was seen passing the trace on. The first hop, ' + names[1] + ', most likely did not hear this radio.');
  line(size === 2 ? 'Repeaters on older firmware ignore traces that use 2-byte tags: set the tag size to 1 byte and try again before giving up on the route.'
    : 'One lost packet anywhere along the way looks the same as a broken route, so try once more before changing it.');
};
$('rbuse').onclick = async () => {
  const r = rb, c = r.c, size = rbSize(), n = r.hops.length, say = (t, ok) => { $('rberr').className = ok ? 'hint' : 'err'; $('rberr').textContent = t; };
  if (n > 63 || n * size > 64) return say('A stored route holds at most 64 bytes of tags: ' + Math.floor(64 / size) + ' hops at this tag size.');
  const path = new Uint8Array(64);
  r.hops.forEach((h, i) => path.set(h.key.slice(0, size), i * size));
  rbBusy = true; renderBuilder();
  try {
    // the contact as the node has it, with only the route changed
    const f = await cmd(new Writer().u8(CMD.ADD_CONTACT).bytes(c.key).u8(c.type).u8(c.flags).u8(n ? ((size - 1) << 6) | n : 0).bytes(path)
      .fixed(c.name, 32).u32(c.lastAdvert).u32(Math.round(c.lat * 1e6)).u32(Math.round(c.lon * 1e6)).done());
    if (f[0] !== RESP.OK) throw new Error('The node refused the route.');
    await refreshContacts();
    say(n ? 'Stored. Messages, logins and requests to ' + cname(c) + ' now go this way, until the node learns another route or you forget this one.'
      : 'Stored as direct: packets to ' + cname(c) + ' are now sent straight to it, with no repeater in between.', true);
  } catch (e) { say(e.message); }
  rbBusy = false;
  if (rb === r) { const now = state.contacts.get(c.hex); if (now) rb.c = now; renderBuilder(); }
};
$('rbdlg').addEventListener('close', () => { rb = null; obsEnd('rbobs'); });
$('routebuild').onclick = () => { const t = target(state.sel); if (t && t.c) openBuilder(t.c); };
$('routetoggle').onclick = () => {
  routeShown = !routeShown;
  try { localStorage.setItem('mcweb:routemap', routeShown ? '1' : '0'); } catch (e) { }
  routeSig = '';
  renderConvHead();
};

// ---------------------------------------------------------------- route builder (full page)
// A route is built one block at a time: add a repeater, test the route as far as that block with a
// trace or a login, then add the next. rv.hops[i] is { key, c, name, tr, lg }: key is as much of the
// repeater's public key as is known (all 32 bytes when picked, 1 to 3 when typed as a tag), c the
// contact it is or probably is, and tr and lg count the traces and logins tried as far as that
// block: { n, ok, last, good }, where 'good' is the last one that worked.
let rv = { id: '', name: '', hops: [] }, rvBusy = -1, rvRestored = false, rvLooping = false;   // rvBusy: the block under test, or -1
const rvHolder = {};
let rvCtx = null, rvSug = [], rvSugAt = 0;
const rvLabel = (h) => (h.c ? (h.key.length < 32 ? 'probably ' : '') + cname(h.c) : h.d ? (h.key.length < 32 ? 'probably ' : '') + (h.d.name || toHex(h.key.slice(0, 3))) : h.name ? h.name + ' (' + toHex(h.key.slice(0, 3)) + ')' : toHex(h.key));
const rvMaxSize = () => (rv.hops.length ? Math.min(3, ...rv.hops.map((h) => h.key.length)) : 3);
const rvWant = () => (rv.size >= 1 && rv.size <= 3 ? rv.size : 2);   // the tag size chosen for the whole route
const rvSize = () => Math.min(rvWant(), rvMaxSize());                // what stored routes use: no block may be named by more bytes than are known of it
// A trace packet can only name its hops with 1, 2, 4 or 8 bytes. A choice of 3 is sent as 4 when
// at least 4 bytes of every block's key are known, and as 2 otherwise.
function rvTraceSize(upTo) {
  const s = rvSize();
  if (s < 3) return s;
  return rv.hops.slice(0, upTo + 1).every((h) => h.key.length >= 4) ? 4 : 2;
}
const rvSay = (t, ok) => { $('rverr').className = ok ? 'hint' : 'err'; $('rverr').textContent = t || ''; };
const rvDb = (list) => (list || []).map((x) => (x > 0 ? '+' : '') + x).join(', ') + ' dB';
function rvResolve(h) {   // find the contact a block stands for; a short tag only counts when exactly one repeater matches
  h.d = null;
  if (h.c) { h.c = state.contacts.get(h.c.hex) || h.c; return; }
  const hex = toHex(h.key), m = Array.from(state.contacts.values()).filter((c) => forwards(c) && c.hex.startsWith(hex));
  if (m.length === 1) h.c = m[0];
  else if (!m.length) h.d = dirUnique(hex);   // not a contact: the online map may still know which repeater this is
}
// A block's repeater has to be a contact before it can be logged in to. One known only from the online
// map is made into a contact first: from its signed advert when the node will take it, else by key alone.
async function rvContact(h) {
  if (h.c && h.key.length === 32) return h.c;
  const d = h.d || (h.key.length === 32 ? dir.nodes.get(toHex(h.key)) : null);
  if (!d) return null;
  const c = (await dirImport(d)) || { key: d.key, hex: d.hex, type: d.type, flags: 0, name: d.name || 'Repeater ' + d.hex.slice(0, 6), lastAdvert: 0, lat: 0, lon: 0 };
  h.key = d.key; h.c = c; h.d = null;
  return c;
}
function rvPack() {   // the route as it is saved
  return { id: rv.id, name: rv.name, size: rvWant(), ts: nowSecs(),
           hops: rv.hops.map((h) => ({ k: toHex(h.key), n: h.c ? cname(h.c) : h.name || '', tr: h.tr || undefined, lg: h.lg || undefined, ak: h.ak || undefined, nb: h.nb || undefined })) };
}
function rvUnpack(sr) {
  const hops = (Array.isArray(sr.hops) ? sr.hops : []).filter((h) => h && typeof h.k === 'string' && /^([0-9a-f]{2}){1,32}$/.test(h.k))
    .map((h) => ({ key: fromHex(h.k), c: null, name: typeof h.n === 'string' ? h.n : '', tr: h.tr || null, lg: h.lg || null, ak: h.ak || null, nb: h.nb && Array.isArray(h.nb.list) ? h.nb : null }));
  hops.forEach(rvResolve);
  return { id: typeof sr.id === 'string' ? sr.id : '', name: typeof sr.name === 'string' ? sr.name : '', hops, size: Number(sr.size) || 2 };
}
function rvLoadForm() {
  $('rvname').value = rv.name;
  $('rvsize').value = String(rvWant());
  $('rvfind').value = '';
  rvSugHide();
  obsEnd('rvobs');
  rvSay('');
  rvHolder.shape = '';
}
function rvKeep() { try { localStorage.setItem('mcweb:rvdraft', JSON.stringify(rvPack())); } catch (e) { } }   // survives a reload, in this browser
const rvSameAsSaved = () => {
  const s = state.saved[rv.id];
  return !!s && s.hops.length === rv.hops.length && s.hops.every((h, i) => h.k === toHex(rv.hops[i].key));
};
const rvUnsaved = () => rv.hops.length > 0 && !rvSameAsSaved();
function rvSave(quiet) {
  if (!rv.hops.length) { rvSay('Add at least one block before saving.'); return; }
  rv.name = $('rvname').value.trim() || 'To ' + rvLabel(rv.hops[rv.hops.length - 1]);
  $('rvname').value = rv.name;
  if (!rv.id) rv.id = newId();
  const sr = rvPack();
  state.saved[rv.id] = sr;
  outbox.push(JSON.stringify({ c: 'v:route', sr }));
  flushSoon();
  rvKeep();
  if (!quiet) { rvSay('Saved as “' + rv.name + '” with its test results. It is kept on the node, so every browser sees it.', true); renderRv(); }
}
function rvTested() {   // a test finished: keep the result, and add it to the saved copy when that is still the same route
  rvKeep();
  if (rv.id && rvSameAsSaved()) rvSave(true);
  renderRv();
}
function rvCount(h, kind, ok, more) {
  const s = h[kind] || (h[kind] = { n: 0, ok: 0 });
  s.n++;
  if (ok) s.ok++;
  s.last = Object.assign({ ts: nowSecs(), ok }, more);
  if (ok) s.good = s.last;
}
function rvAdd(h) {
  rv.hops.push({ key: h.key, c: h.c || null, name: '', tr: null, lg: null, ak: null });

  rvSay('');
  rvKeep();
  renderRv();
}
function rvRemove(i) {
  rv.hops.splice(i, 1);
  for (let j = i; j < rv.hops.length; j++) rv.hops[j].tr = rv.hops[j].lg = rv.hops[j].ak = null;   // the way to every later block has changed
  rvSay('');
  rvKeep();
  renderRv();
}
// Swap block i with the one before it (dir -1) or after it (dir 1)
function rvMove(i, dir) {
  const j = i + dir;
  if (j < 0 || j >= rv.hops.length || rvBusy >= 0 || rvLooping) return;
  const t = rv.hops[i]; rv.hops[i] = rv.hops[j]; rv.hops[j] = t;
  for (let k = Math.min(i, j); k < rv.hops.length; k++) rv.hops[k].tr = rv.hops[k].lg = rv.hops[k].ak = null;   // the way to these blocks has changed
  rvSay('');
  rvKeep();
  renderRv();
}
function rvTraceLine(h) {
  const s = h.tr;
  if (!s || !s.last) return '';
  const l = s.last, g = s.good;
  let t = 'Trace: worked ' + s.ok + ' of ' + s.n + ' · last try ' + ago(l.ts)
    + (l.ok ? ' worked' : l.sent === false ? ' could not be sent' : l.far ? ' was lost after ' + l.far : ' got no reply, and nothing was seen passing it on');
  if (g) t += ' · ' + (l.ok ? '' : 'the last that worked, ' + ago(g.ts) + ': ') + (g.ms / 1000).toFixed(1) + ' s there and back · heard on the way out at ' + rvDb(g.out) + ' · on the way back at ' + rvDb(g.back);
  return t;
}
function rvLoginLine(h) {
  const s = h.lg;
  if (!s || !s.last) return '';
  const l = s.last;
  return 'Login: worked ' + s.ok + ' of ' + s.n + ' · last try ' + ago(l.ts)
    + (l.ok ? ': ' + (l.admin ? 'management' : 'read-only') + ' access' + (l.ms != null ? ', answer after ' + (l.ms / 1000).toFixed(1) + ' s' : '') + (l.snr != null ? ' at SNR ' + l.snr + ' dB' : '') + (l.flood ? ', sent as a flood' : '')
       : l.refused ? ' was refused' : l.sent === false ? ' could not be sent' : ' got no answer');
}
// Who has been seen passing traffic with a repeater. A flood packet lists the repeaters it came
// through in order, so two tags side by side in a path mean the second heard the first. tag is the
// repeater's key in hex, or as much of it as is known; '' asks about this radio, whose neighbours
// are the last hops of packets it heard itself. Gives { packets, known: contact hex -> count,
// unknown: tag -> { n, known } } for tags that are no contact, or could be several.
let rvSeenMemo = { key: null, val: null };
function rvSeen(tag) {
  const log = state.log, key = tag + ':' + log.length + ':' + (log.length ? log[0].t + '-' + log[log.length - 1].t : '') + ':' + state.contacts.size;
  if (rvSeenMemo.key === key) return rvSeenMemo.val;
  const reps = Array.from(state.contacts.values()).filter(forwards), match = new Map();
  const who = (t) => { let m = match.get(t); if (!m) { m = reps.filter((c) => c.hex.startsWith(t)); match.set(t, m); } return m; };
  const tally = new Map(), note = (h) => { const t = toHex(h); tally.set(t, (tally.get(t) || 0) + 1); };
  let packets = 0;
  for (const e of log) {
    const p = e.p;
    if (!p || (p.route !== 0 && p.route !== 1) || p.type === 9 || !p.hops || !p.hops.length) continue;   // floods only; a trace keeps signal readings where the path goes
    packets++;
    if (!tag) { if (!e.loop) note(p.hops[p.hops.length - 1]); continue; }
    for (let i = 0; i < p.hops.length; i++) {
      const t = toHex(p.hops[i]);
      if (!tag.startsWith(t) && !t.startsWith(tag)) continue;
      if (t.length < tag.length && who(t).length > 1) continue;   // a short tag that several known repeaters share: it may not be this one
      if (i > 0) note(p.hops[i - 1]);
      if (i + 1 < p.hops.length) note(p.hops[i + 1]);
    }
  }
  const known = new Map(), loose = new Map();
  for (const [t, c] of tally) {
    const m = who(t);
    if (m.length === 1) known.set(m[0].hex, (known.get(m[0].hex) || 0) + c);
    else loose.set(t, (loose.get(t) || 0) + c);
  }
  // the same unknown repeater turns up under 1, 2 and 3-byte tags: gather them under the 2-byte one
  const unknown = new Map(), add = (t, c) => { const r = unknown.get(t) || { n: 0, known: who(t).length }; r.n += c; unknown.set(t, r); };
  for (const [t, c] of loose) if (t.length >= 4) add(t.slice(0, 4), c);
  for (const [t, c] of loose) {
    if (t.length >= 4) continue;
    const longer = Array.from(unknown.keys()).filter((u) => u.length === 4 && u.startsWith(t));
    add(longer.length === 1 ? longer[0] : t, c);
  }
  if (tag) { known.delete(tag); if (state.self) known.delete(toHex(state.self.pubkey)); }
  if (state.cohost) known.delete(state.cohost);   // the repeater on this machine hears whatever this radio does: no way onward
  rvSeenMemo = { key, val: { packets, known, unknown } };
  return rvSeenMemo.val;
}
function showRoute() {
  if (!rvRestored) {   // pick up where this browser left off
    rvRestored = true;
    try { const d = JSON.parse(localStorage.getItem('mcweb:rvdraft')); if (d && Array.isArray(d.hops)) rv = rvUnpack(d); } catch (e) { }
    if (rv.id && !state.saved[rv.id]) rv.id = '';   // it was deleted since
    rvLoadForm();
  }
  if (!dir.nodes.size && !dir.off) loadDirectory();   // it may not have been fetched yet when the page started
  renderRv();
}
function rvAskLine(h) {
  const s = h.ak;
  if (!s || !s.last) return '';
  const l = s.last, skew = l.skew == null ? '' : Math.abs(l.skew) < 5 ? ', its clock agrees with this node’s' : ', its clock is ' + secsText(Math.abs(l.skew) * 1000) + (l.skew > 0 ? ' ahead' : ' behind');
  return 'Check: answered ' + s.ok + ' of ' + s.n + ' · last try ' + ago(l.ts)
    + (l.ok ? ': there and back along these blocks in ' + (l.ms / 1000).toFixed(1) + ' s' + (l.name ? ' · it calls itself “' + l.name + '”' : '') + (l.owner ? ' · owner note: ' + l.owner : '') + skew
       : l.sent === false ? ' could not be sent' : ' got no answer');
}
// Ask a repeater for its name and owner note, there and back along the blocks before it. Unlike a
// login, whose answer comes back by whatever route the repeater holds, this request carries the route
// for the answer: the same blocks in reverse. It needs no password. Repeaters on firmware from before
// 2026 do not know the request and stay silent.
async function rvAsk(i) {
  if (rvBusy >= 0 || rbBusy) return false;
  const r = rv, h = r.hops[i];
  if (!(h.c && h.key.length === 32) && !h.d) { rvSay('A check needs the repeater’s whole key: pick it from the list or the map instead of typing a tag.'); return false; }
  if (!state.online) { rvSay('The node is not connected.'); return false; }
  const size = rvSize(), way = r.hops.slice(0, i).map((x) => x.key);
  rvBusy = i;
  rvSay('Storing the route to ' + rvLabel(h) + '…', true);
  renderRv();
  let c = null, err = '', f = null, d = null, t0 = 0, tries = 0;
  try {
    c = await rvSetPath(await rvContact(h), way, size);
    const w = new Writer().u8(CMD.ANON_REQ).bytes(c.key).u8(2).u8(way.length ? ((size - 1) << 6) | way.length : 0);   // 2: name and owner note; then the route for the answer
    way.slice().reverse().forEach((k) => w.bytes(k.slice(0, size)));
    obsWatch('rvobs', [7]);
    // two tries at most: a repeater answers four of these requests in three minutes, from everybody together
    for (let n = 1; n <= 2 && !d; n++) {
      tries = n;
      t0 = Date.now();
      f = await cmd(w.done());
      if (f[0] !== RESP.SENT) break;
      const plan = replyPlan(c, f, false), limit = Math.min(plan.wait, Math.max(8000, plan.typical * 3));
      rvSay((n > 1 ? 'No answer; asking once more. ' : 'Asked ' + cname(c) + ' for its name, with the answer to come back the same way. ') + 'Waiting up to ' + secsText(limit) + '.', true);
      d = await waitAnswer('bin:' + new Reader(f.slice(2)).u32(), 'hop:7:' + c.key[0], limit, Math.min(limit, Math.max(3000, plan.typical)));
    }
  } catch (e) { err = e.message || 'The node did not answer.'; }
  const ms = Date.now() - t0;
  rvBusy = -1;
  if (rv !== r || r.hops[i] !== h) { renderRv(); return false; }
  if (!c) { rvSay(err); renderRv(); return false; }
  h.c = c;
  const sent = !!f && f[0] === RESP.SENT;
  if (d && d.length >= 4) {
    const text = new TextDecoder().decode(d.slice(4)).replace(/\0+$/, ''), nl = text.indexOf('\n');
    const name = (nl < 0 ? text : text.slice(0, nl)).trim().slice(0, 40), owner = nl < 0 ? '' : text.slice(nl + 1).trim().replace(/\s+/g, ' ').slice(0, 120);
    rvCount(h, 'ak', true, { ms, size, tries, name, owner, skew: new Reader(d).u32() - nowSecs() });
    rvSay(cname(c) + ' answered in ' + (ms / 1000).toFixed(1) + ' s: the route works there and back' + (i ? ' through blocks 1 to ' + i : '') + '.', true);
  } else {
    rvCount(h, 'ak', false, { size, sent, tries });
    rvSay(!sent ? 'The node could not send the request.'
      : 'No answer from ' + cname(c) + ' to ' + tries + (tries === 1 ? ' request' : ' requests') + '. The request or its answer was lost along these blocks, or the repeater runs firmware from before 2026, which does not know this request: a trace or a login tells those apart.');
  }
  rvTested();
  return !!d;
}
function renderRv() {
  if (state.sel !== 'v:route') return;
  rv.hops.forEach(rvResolve);
  const busy = rvBusy >= 0 || rvLooping, n = rv.hops.length, box = $('rvblocks');
  box.textContent = '';
  box.append(el('div', 'rvblock end', 'This node' + (state.self && state.self.name ? ': ' + state.self.name : '')));
  let prev = state.self && hasPos(state.self) ? state.self : null, total = 0, unplaced = 0;
  rv.hops.forEach((h, i) => {
    const row = el('div', 'rvblock' + (rvBusy === i ? ' busy' : '')), head = el('div', 'rvhead'), who = el('div', 'rvwho');
    const at = h.c || h.d, here = at && hasPos(at) ? at : null, before = i ? 'block ' + i : 'this node';
    let where = 'position unknown';
    if (here && prev) { const d = kmBetween(prev, here); total += d; where = Math.round(d) + ' km from ' + before; }
    else if (here) where = 'distance unknown: ' + before + ' has no known position';
    if (!here) unplaced++;
    prev = here;
    who.append(el('b', null, rvLabel(h)), el('span', null, toHex(h.key.slice(0, 3)) + ' · ' + where + (!h.c && h.d ? ' · known from the online map, not a contact yet' : '')));
    const full = (!!h.c && h.key.length === 32) || (!h.c && !!h.d);   // its whole key is known, from a contact or from the online map
    const bt = el('button', null, rvBusy === i ? 'Working…' : 'Trace'), bl = el('button', null, 'Log in'), ba = el('button', null, 'Check'), bn = el('button', null, 'Neighbours'), bx = el('button', 'plain', '×');
    bt.title = i ? 'Send a trace out through blocks 1 to ' + (i + 1) + ' and back again' : 'Send a trace to this block and back';
    bl.title = !full ? 'Logging in needs the repeater’s whole key: pick it from the list or the map instead of typing a tag'
      : i ? 'Store blocks 1 to ' + i + ' on the node as the route to this repeater, then log in to it along them' : 'Store this repeater on the node as directly reachable, then log in to it';
    const inside = full && !!h.c && !!state.logins[h.c.hex];
    bn.title = inside ? 'Ask this repeater which repeaters it hears directly, and how well' : 'A repeater only gives its neighbour list after a login: log in to it first';
    bn.disabled = busy || !inside;
    bn.onclick = () => rvNeighbours(i);
    bx.title = 'Take block ' + (i + 1) + ' out of the route';
    bx.setAttribute('aria-label', bx.title);
    bt.disabled = busy;
    bl.disabled = busy || !full;
    ba.disabled = busy || !full;
    ba.title = !full ? 'A check needs the repeater’s whole key: pick it from the list or the map instead of typing a tag'
      : 'Ask this repeater its name, ' + (i ? 'out along blocks 1 to ' + i + ' and back the same way' : 'directly') + '. No password needed; the answer is told which way to come back';
    ba.onclick = () => rvAsk(i);
    bx.disabled = busy;
    bt.onclick = () => rvTrace(i);
    bl.onclick = () => rvLogin(i);
    bx.onclick = () => rvRemove(i);
    const bu = el('button', 'plain', '↑'), bd = el('button', 'plain', '↓');
    bu.title = 'Move block ' + (i + 1) + ' one place earlier in the route';
    bd.title = 'Move block ' + (i + 1) + ' one place later in the route';
    bu.setAttribute('aria-label', bu.title);
    bd.setAttribute('aria-label', bd.title);
    bu.disabled = busy || i === 0;
    bd.disabled = busy || i === n - 1;
    bu.onclick = () => rvMove(i, -1);
    bd.onclick = () => rvMove(i, 1);
    const acts = el('div', 'rvacts');   // the tests, one above the other
    acts.append(bt, bl, ba, bn);
    head.append(el('b', 'rvnum', String(i + 1)), who, acts, bu, bd, bx);
    row.append(head);
    const tl = rvTraceLine(h), ll = rvLoginLine(h);
    if (tl) row.append(el('div', 'rvstat' + (h.tr.last.ok ? ' good' : ''), tl));
    if (ll) row.append(el('div', 'rvstat' + (h.lg.last.ok ? ' good' : ''), ll));
    const al = rvAskLine(h);
    if (al) row.append(el('div', 'rvstat' + (h.ak.last.ok ? ' good' : ''), al));
    if (!tl && !ll && !al) row.append(el('div', 'rvstat', 'Not tested yet.'));
    if (h.nb) {
      const nb = h.nb, nbBox = el('div', 'rvnb'), chips = el('div', 'chips'), mine = state.self ? toHex(state.self.pubkey) : '';
      nbBox.append(el('div', 'hint', nb.list.length
        ? 'Hears ' + nb.total + (nb.total === 1 ? ' repeater' : ' repeaters') + ' directly (asked ' + ago(nb.ts) + ')' + (nb.list.length < nb.total ? ', the strongest ' + nb.list.length + ' shown' : ', strongest first')
          + '. The figure is how well this block hears each one. Click one to ' + (i === n - 1 ? 'add it as the next block:' : 'branch the route from here:')
        : 'It hears no other repeaters directly (asked ' + ago(nb.ts) + ').'));
      nb.list.forEach((x, j) => {
        const known = Array.from(state.contacts.values()).find((c) => c.hex.startsWith(x.k));
        const me = (mine && mine.startsWith(x.k)) || (state.cohost && state.cohost.startsWith(x.k)), inRoute = rv.hops.some((o) => x.k.startsWith(toHex(o.key).slice(0, 12)));
        const b = el('button');
        const mapped = known || me ? null : dirUnique(x.k);   // not a contact: the online map may know it by the six bytes given
        b.append(el('b', null, me ? 'This node' : known ? cname(known) : mapped ? mapped.name || x.k.slice(0, 6) : x.k.slice(0, 6)), ' ' + (x.snr > 0 ? '+' : '') + x.snr + ' dB ');
        b.append(el('i', null, me ? 'it hears you' : inRoute ? 'in the route' : known ? '' : mapped ? x.k.slice(0, 6) + ', from the online map' + (hasPos(mapped) && h.c && hasPos(h.c) ? ', ' + Math.round(kmBetween(h.c, mapped)) + ' km away' : '') : 'not a contact, not on the online map'));
        b.title = 'Last heard ' + span(x.ago) + ' before the list was fetched';
        b.disabled = busy || me || inRoute;
        b.onclick = () => rvPickNb(i, j);
        chips.append(b);
      });
      nbBox.append(chips);
      row.append(nbBox);
    }
    box.append(row);
  });
  if (!n) box.append(el('div', 'empty', 'No blocks yet. Add the first repeater: one this radio can reach directly.'));

  const isSaved = !!rv.id && !!state.saved[rv.id];
  $('rvnote').textContent = (n ? n + (n === 1 ? ' block' : ' blocks') + (total ? ' · ' + Math.round(total) + ' km' + (unplaced ? ' between the blocks with a known position' : '') : '') : 'Build a route one block at a time')
    + (!n ? '' : !isSaved ? ' · not saved' : rvSameAsSaved() ? ' · saved as “' + state.saved[rv.id].name + '”' : ' · changed since it was saved');
  $('rvsave').textContent = isSaved ? 'Save changes' : 'Save route';
  $('rvsave').disabled = busy || !n;
  $('rvnew').disabled = busy;

  const want = rvWant(), sizeNow = rvSize(), short = rv.hops.findIndex((h) => h.key.length < want), trSize = n ? rvTraceSize(n - 1) : (want === 3 ? 4 : want);
  $('rvsize').value = String(want);
  $('rvsize').disabled = busy;
  $('rvsizenote').textContent = (sizeNow < want
      ? 'Using ' + sizeNow + '-byte tags for now: block ' + (short + 1) + ', ' + rvLabel(rv.hops[short]) + ', is only known by a ' + rv.hops[short].key.length + '-byte tag. Your choice of ' + want + ' comes back when that block is replaced or taken out. '
      : 'Every trace, login and stored route from this page uses this size. ')
    + (trSize !== sizeNow ? 'Traces go out with ' + trSize + '-byte tags, as a trace packet can carry 1, 2 or 4 bytes for each hop but not 3. ' : '')
    + (sizeNow > 1 && n * sizeNow > 64 ? 'A stored route holds 64 bytes of tags, so this route is too long to store at this size: ' + Math.floor(64 / sizeNow) + ' blocks at most.' : '');

  // repeaters to choose from: those in direct range first, then the nearest to the end of the route so far
  const placed = rv.hops.map((h) => h.c || h.d).filter((x) => x && hasPos(x));
  const last = n ? rv.hops[n - 1].c || rv.hops[n - 1].d : state.self, from = last && hasPos(last) ? last : placed.length ? placed[placed.length - 1] : state.self && hasPos(state.self) ? state.self : null;
  const used = new Set(rv.hops.map((h) => (h.c ? h.c.hex : '')));
  const dist = (c) => (from && hasPos(c) ? kmBetween(from, c) : Infinity);
  // Repeaters seen next to the last block in the paths of packets this radio received come first:
  // they have passed traffic to it or taken traffic from it, so they can very likely hear it.
  const lastName = n ? rvLabel(rv.hops[n - 1]) : 'this radio', seen = rvSeen(n ? toHex(rv.hops[n - 1].key) : '');
  const seenN = (c) => (seen.known.get(c.hex) || 0);
  const cands = Array.from(state.contacts.values()).filter((c) => forwards(c) && !used.has(c.hex))
    .sort((a, b) => seenN(b) - seenN(a) || (near.rows.has(b.hex) ? 1 : 0) - (near.rows.has(a.hex) ? 1 : 0) || dist(a) - dist(b) || cname(a).localeCompare(cname(b)));
  // Repeaters known only from the online map, near the end of the route: the rest of the candidates.
  const usedKeys = new Set(rv.hops.map((h) => (h.c || h.d || {}).hex || ''));
  const dirCands = !from ? [] : Array.from(dir.nodes.values()).filter((e) => forwards(e) && !state.contacts.has(e.hex) && !usedKeys.has(e.hex) && hasPos(e) && kmBetween(from, e) <= 160)
    .sort((a, b) => kmBetween(from, a) - kmBetween(from, b));
  $('rvdirnote').textContent = dir.off ? 'The online node directory is turned off, so only repeaters this radio has heard are offered.'
    : !dir.nodes.size ? 'The online node directory has not been loaded yet, so only repeaters this radio has heard are offered. It is fetched once a day; see Settings.'
    : !from ? 'The online node directory holds ' + dir.nodes.size.toLocaleString() + ' nodes, but nothing in the route has a known position to measure from, so none are offered.'
    : 'Dashed grey circles are ' + dirCands.length.toLocaleString() + ' more repeaters within 160 km of ' + (from === state.self ? 'this node' : from.name || 'the last placed block') + ', known only from the online map (' + dir.nodes.size.toLocaleString() + ' nodes, fetched ' + ago(dir.ts) + '). Nothing heard here says they are in reach.';
  const usedTags = rv.hops.map((h) => toHex(h.key)), isUsedTag = (t) => usedTags.some((u) => u.startsWith(t) || t.startsWith(u));
  const chipList = cands.filter((c) => seenN(c)).map((c) => ({ n: seenN(c), text: cname(c), add: () => rvAdd({ key: c.key, c }) }))
    .concat(Array.from(seen.unknown.entries()).filter(([t]) => !isUsedTag(t)).map(([t, r]) => {
      const d = r.known ? null : dirUnique(t);   // a tag no contact has: the online map may name it and give its whole key
      return { n: r.n, text: d ? d.name || t : t, note: r.known ? 'one of ' + r.known + ' known' : d ? t + ', from the online map' : 'not a contact', add: () => rvAdd({ key: d ? d.key : fromHex(t), c: null }) };
    }))
    .sort((a, b) => b.n - a.n);
  const seenBox = $('rvseen');
  seenBox.textContent = '';
  seenBox.append(el('div', 'hint', chipList.length
    ? 'Seen passing traffic with ' + lastName + ', in the ' + seen.packets.toLocaleString() + ' packets the page has. Click one to add it:'
    : 'Nothing has been seen passing traffic with ' + lastName + ' in the ' + seen.packets.toLocaleString() + ' packets the page has.'));
  const chips = el('div', 'chips');
  for (const ch of chipList.slice(0, 16)) {
    const b = el('button');
    b.append(el('b', null, ch.text), ' ×' + ch.n + (ch.note ? ' ' : ''));
    if (ch.note) b.append(el('i', null, ch.note));
    b.disabled = busy;
    b.onclick = ch.add;
    chips.append(b);
  }
  if (!logAll) {
    const more = el('button', null, 'Look further back');
    more.title = 'Fetch the older packets the node has on disk, and count those too';
    more.disabled = busy;
    more.onclick = async () => { more.disabled = true; more.textContent = 'Fetching…'; try { await loadPacketLog(true); } catch (e) { } renderRv(); };
    chips.append(more);
  }
  seenBox.append(chips);
  const opt = (sel, value, text) => { const o = el('option', null, text); o.value = value; sel.append(o); };
  rvCtx = { cands, dirCands, seenN, dist, lastName, from, usedKeys };
  $('rvfind').disabled = busy;
  if (busy) rvSugHide(); else if (!$('rvsug').hidden) rvSuggest();

  $('rvall').disabled = $('rvwhole').disabled = busy || !n;
  const dest = $('rvdest'), keepDest = dest.value, end = n ? rv.hops[n - 1] : null;
  dest.textContent = '';
  opt(dest, '', end ? 'The last block, ' + rvLabel(end) + ', through the blocks before it' : 'The last block');
  const others = Array.from(state.contacts.values()).filter((c) => !used.has(c.hex)).sort((a, b) => cname(a).localeCompare(cname(b)));
  for (const c of others) opt(dest, c.hex, cname(c) + ', through every block');
  dest.value = others.some((c) => c.hex === keepDest) ? keepDest : '';
  $('rvstore').disabled = dest.disabled = busy || !n;

  const list = $('rvsaved');
  list.textContent = '';
  const saved = Object.values(state.saved).sort((a, b) => (b.ts || 0) - (a.ts || 0));
  if (!saved.length) list.append(el('div', 'empty', 'No saved routes yet.'));
  for (const sr of saved) {
    const row = el('div', 'rvsavedrow' + (sr.id === rv.id ? ' on' : '')), who = el('div', 'rvwho'), lastHop = sr.hops[sr.hops.length - 1], t = lastHop && lastHop.tr;
    who.append(el('b', null, sr.name || 'Unnamed'),
      el('span', null, sr.hops.length + (sr.hops.length === 1 ? ' block' : ' blocks') + (lastHop ? ' · ends at ' + (lastHop.n || lastHop.k.slice(0, 6)) : '')
        + (t ? ' · whole-route trace worked ' + t.ok + ' of ' + t.n : ' · whole route not traced yet') + ' · saved ' + ago(sr.ts || 0)));
    const open = el('button', null, 'Open'), del = el('button', null, 'Delete');
    open.disabled = del.disabled = busy;
    open.onclick = () => {
      if (sr.id !== rv.id && rvUnsaved() && !confirm('Open “' + (sr.name || 'Unnamed') + '”? The route on screen has changes that are not saved.')) return;
      rv = rvUnpack(sr);
      rvLoadForm();
      rvKeep();
      renderRv();
    };
    del.onclick = () => {
      if (!confirm('Delete the saved route “' + (sr.name || 'Unnamed') + '” and its test results?')) return;
      delete state.saved[sr.id];
      outbox.push(JSON.stringify({ c: 'v:route', sr: { id: sr.id, del: 1 } }));
      flushSoon();
      if (rv.id === sr.id) rv.id = '';
      rvKeep();
      renderRv();
    };
    row.append(who, open, del);
    list.append(row);
  }

  // the map: the route so far, and every other repeater with a known position as a hollow circle to click
  const geo = floodGeo({ c: { hex: '', lat: 0, lon: 0 }, found: { hops: rv.hops.map((h) => ({ hex: toHex(h.key.slice(0, 3)), c: h.c || h.d, guess: !!(h.c || h.d) && h.key.length < 32 })), back: null }, state: '' }, []);
  const seenMax = Math.max(1, ...cands.map(seenN));
  geo.offers = cands.filter(hasPos).sort((x, y) => seenN(x) - seenN(y)).map((c) => ({   // the ones seen are drawn last, on top
    ll: [c.lat, c.lon], cls: seenN(c) ? 'mk-seen' : 'mk-offer', r: seenN(c) ? 6 + 6 * Math.sqrt(seenN(c) / seenMax) : 6,
    name: cname(c) + (seenN(c) ? ' · passed traffic with ' + lastName + ' ×' + seenN(c) : '') + (near.rows.has(c.hex) ? ' · in direct range' : '') + ' · click to add as block ' + (n + 1),
    click: () => { if (rvBusy >= 0) return; rvHolder.hold = true; rvAdd({ key: c.key, c }); } }));
  // repeaters from the online map go underneath, dashed: nothing heard here says they are in reach
  geo.offers = dirCands.map((e) => ({ ll: [e.lat, e.lon], cls: 'mk-dir', r: 5,
    name: (e.name || e.hex.slice(0, 6)) + ' · from the online map, not heard by this radio' + (e.lastAdvert ? ' · reported ' + ago(e.lastAdvert) : '') + ' · click to add as block ' + (n + 1),
    click: () => { if (rvBusy >= 0) return; rvHolder.hold = true; rvAdd({ key: e.key, c: null }); } })).concat(geo.offers);
  drawGeoOn('rvmap', geo, rvHolder, () => state.sel === 'v:route');
}
// Trace out through blocks 1 to i + 1 and back. Resolves true when the reply came.
async function rvTrace(i) {
  if (rvBusy >= 0 || rbBusy) return false;
  if (!state.online) { rvSay('The node is not connected.'); return false; }
  const r = rv, h = r.hops[i], size = rvTraceSize(i), out = r.hops.slice(0, i + 1).map((x) => x.key.slice(0, size));
  const list = out.concat(out.slice(0, -1).reverse());
  if (list.length > 60 || list.length * size > 172) { rvSay('That is too long to trace with ' + size + '-byte tags: out and back it comes to ' + list.length + ' hops.' + (size > 1 ? ' A smaller tag size would fit.' : '')); return false; }
  const labels = r.hops.slice(0, i + 1).map(rvLabel), names = ['This node'].concat(labels, labels.slice(0, -1).reverse(), ['This node']);
  rvBusy = i;
  rvSay('Tracing as far as ' + labels[i] + ' with ' + size + '-byte tags…', true);
  renderRv();
  obsWatch('rvobs', [9]);
  const t0 = Date.now(), got = await traceOnce(list, size), ms = Date.now() - t0;
  rvBusy = -1;
  if (rv !== r || r.hops[i] !== h) { renderRv(); return false; }
  if (got.res) {
    const snrs = got.res.snrs;
    rvCount(h, 'tr', true, { ms, size, out: snrs.slice(0, i + 1), back: snrs.slice(i + 1) });
    rvSay('The route works as far as ' + labels[i] + ': there and back in ' + (ms / 1000).toFixed(1) + ' s.', true);
  } else {
    const far = got.sent ? Math.max(0, ...got.watch.steps.keys()) : 0;
    rvCount(h, 'tr', false, { size, sent: got.sent, far: far ? names[far] : '' });
    rvSay(!got.sent ? 'The node could not send the trace.'
      : (far ? 'No reply. The trace got at least as far as ' + names[far] + ', which was seen passing it on, and was lost somewhere after that. '
             : 'No reply, and nothing was seen passing the trace on: ' + names[1] + ' most likely did not hear this radio. ')
        + (size > 1 ? 'Repeaters on older firmware ignore traces with tags longer than 1 byte, so try a tag size of 1 byte before giving up on the block.'
                      : 'One lost packet anywhere along the way looks the same as a broken route, so try once more before changing it.'));
  }
  rvTested();
  return !!got.res;
}
// The node's contact list is full. Offer to remove the contact least likely to be missed: never one
// that is pinned, has messages, is logged in to, or is part of a route; chat contacts before repeaters,
// and the one whose advert was heard longest ago first. Resolves true when a slot was freed.
async function makeRoom(forName) {
  const inRoutes = new Set(rv.hops.map((h) => (h.c ? h.c.hex : '')));
  for (const sr of Object.values(state.saved)) for (const h of sr.hops || []) if (h.k && h.k.length === 64) inRoutes.add(h.k);
  const spare = Array.from(state.contacts.values()).filter((c) => {
    const id = contactId(c), cv = state.convs[id];
    return !(c.flags & 1) && !state.favs.has(id) && !(cv && cv.msgs && cv.msgs.length) && !state.logins[c.hex] && !inRoutes.has(c.hex) && c.hex !== state.cohost && !near.rows.has(c.hex);
  }).sort((a, b) => (a.type === 1 ? 0 : 1) - (b.type === 1 ? 0 : 1) || a.lastAdvert - b.lastAdvert);
  const v = spare[0];
  if (!v) { alert('The node’s contact list is full (' + state.contacts.size + ' contacts) and every contact is pinned, in use or has messages. Remove one by hand to make room.'); return false; }
  if (!confirm('The node’s contact list is full (' + state.contacts.size + ' contacts), so it cannot store ' + forName + '.\n\nRemove “' + cname(v) + '” to make room? It is a ' + (TYPE_NAMES[v.type] || 'node').toLowerCase()
      + ' with no messages, not pinned and not in any route; its advert was last heard ' + (v.lastAdvert ? ago(v.lastAdvert) : 'never') + '. It comes back by itself if it is heard again and there is room.')) return false;
  const f = await cmd(new Writer().u8(CMD.REMOVE_CONTACT).bytes(v.key).done());
  if (f[0] !== RESP.OK) return false;
  await refreshContacts();
  return true;
}
// Store a route to a contact on the node: the contact as the node has it, with only the route changed.
async function rvSetPath(c, keys, size) {
  const n = keys.length;
  if (n > 63 || n * size > 64) throw new Error('A stored route holds at most 64 bytes of tags: ' + Math.floor(64 / size) + ' hops at this tag size.');
  const path = new Uint8Array(64);
  keys.forEach((k, j) => path.set(k.slice(0, size), j * size));
  const frame = new Writer().u8(CMD.ADD_CONTACT).bytes(c.key).u8(c.type).u8(c.flags).u8(n ? ((size - 1) << 6) | n : 0).bytes(path)
    .fixed(c.name, 32).u32(c.lastAdvert).u32(Math.round(c.lat * 1e6)).u32(Math.round(c.lon * 1e6)).done();
  let f = await cmd(frame);
  // error 3: every contact slot on the node is taken, which only matters for a contact it does not have yet
  if (f[0] === RESP.ERR && f[1] === 3 && !state.contacts.has(c.hex)) {
    if (!(await makeRoom(cname(c)))) throw new Error('The node’s contact list is full (' + state.contacts.size + ' contacts), so it could not store ' + cname(c) + '.');
    f = await cmd(frame);
  }
  if (f[0] !== RESP.OK) throw new Error(f[0] === RESP.ERR && f[1] === 3 ? 'The node’s contact list is still full.' : 'The node refused the route (error ' + (f[0] === RESP.ERR ? f[1] : '?') + ').');
  await refreshContacts();
  return state.contacts.get(c.hex) || c;
}
// ---- a repeater's own neighbour list
// A repeater keeps a list of the repeaters it has heard directly (from their zero-hop adverts) and
// gives it to any client that has logged in. Entries come back strongest first, each with as many
// bytes of the neighbour's key as asked for, the seconds since it was heard, and its SNR x 4.
async function nbAsk(c, count, offset, keyLen, onLate) {
  const w = new Writer().u8(CMD.BINARY_REQ).bytes(c.key).u8(6).u8(0).u8(count).u8(offset & 255).u8(offset >> 8).u8(2).u8(keyLen);
  w.bytes(crypto.getRandomValues(new Uint8Array(4)));
  const f = await cmd(w.done());
  if (f[0] !== RESP.SENT) throw new Error('The node could not send the request.');
  const plan = replyPlan(c, f);
  let d = null;
  let stopped = false;
  try {
    d = await waitLong('bin:' + new Reader(f.slice(2)).u32(), plan.wait, onLate ? (left, stop) => {
      $('rvstop').hidden = false;
      $('rvstop').onclick = () => { $('rvstop').hidden = true; stop(); };
      onLate(plan, left);
    } : null);
  } catch (e) { stopped = e.message === 'stopped'; }
  $('rvstop').hidden = true;
  if (stopped) throw new Error('Stopped waiting for ' + cname(c) + '. No answer had come.');
  if (!d) return null;   // nothing came back at all
  if (d.length < 4) return { total: 0, list: [], bad: true };   // an answer, but not a neighbour list
  paceNote(plan.flood, plan.crossings, Date.now() - plan.t0);
  const r = new Reader(d), total = r.u16(), got = r.u16(), list = [];
  for (let k = 0; k < got && d.length >= 4 + (k + 1) * (keyLen + 5); k++) list.push({ k: toHex(r.bytes(keyLen)), ago: r.u32(), snr: r.i8() / 4 });
  return { total, list };
}
async function rvNeighbours(i) {
  if (rvBusy >= 0 || rbBusy) return;
  const r = rv, h = r.hops[i];
  if (!h.c || h.key.length < 32 || !state.logins[h.c.hex]) { rvSay('A repeater only gives its neighbour list after a login: log in to this block first.'); return; }
  if (!state.online) { rvSay('The node is not connected.'); return; }
  rvBusy = i;
  rvSay('Asking ' + rvLabel(h) + ' which repeaters it hears…', true);
  renderRv();
  const list = [];
  let total = 0, failed = false, failWhy = '';
  try {
    for (let page = 0; page < 4; page++) {   // 11 six-byte entries fit in one answer
      const d = await nbAsk(h.c, 11, list.length, 6, (plan, left) => {
        if (rv === r && rvBusy === i) rvSay('No answer from ' + rvLabel(h) + ' after ' + secsText(plan.wait) + '. Still listening for another ' + left + ' in case it is only late…', true);
      });
      if (rv !== r || r.hops[i] !== h) break;
      if (!d) { failed = true; break; }
      total = d.total;
      for (const x of d.list) if (!list.some((o) => o.k === x.k)) list.push(x);
      if (!d.list.length || list.length >= total) break;
      rvSay('Asking ' + rvLabel(h) + ' which repeaters it hears… ' + list.length + ' of ' + total + ' so far.', true);
    }
  } catch (e) { failed = true; failWhy = e.message || ''; }
  rvBusy = -1;
  if (rv !== r || r.hops[i] !== h) { renderRv(); return; }
  if (failed && !list.length) { rvSay(failWhy || 'No answer from ' + rvLabel(h) + '. Its login may have lapsed, or the request was lost on the way: log in again and retry.'); renderRv(); return; }
  h.nb = { ts: nowSecs(), total: Math.max(total, list.length), list };
  rvSay(failed ? 'Only part of the list arrived: ' + list.length + ' of ' + total + '.' : '', true);
  rvTested();
}
// Continue the route with one of a block's neighbours. One that is not a contact is asked for by its
// place in the list, to get its whole key, and stored as a contact so that it can be logged in to.
async function rvPickNb(i, j) {
  if (rvBusy >= 0 || rbBusy) return;
  const r = rv, h = r.hops[i], x = h.nb && h.nb.list[j];
  if (!x) return;
  if (i < r.hops.length - 1 && !confirm('Branch the route here? Blocks ' + (i + 2) + ' onwards will be taken out.')) return;
  let c = Array.from(state.contacts.values()).find((o) => o.hex.startsWith(x.k)) || null, key = c ? c.key : fromHex(x.k), note = '';   // the six bytes of its key that the list gave
  const known = c ? null : dirUnique(x.k);
  if (known) {   // the online map has its whole key: no need to ask the repeater for it
    r.hops.length = i + 1;
    rvAdd({ key: known.key, c: null });
    rvSay((known.name || known.hex.slice(0, 6)) + ' is known from the online map. It becomes a contact when you log in to it.', true);
    return;
  }
  if (!c && h.c && state.online && state.logins[h.c.hex]) {
    rvBusy = i;
    rvSay('Asking ' + rvLabel(h) + ' for the whole key of ' + x.k.slice(0, 6) + ', so that it can be logged in to…', true);
    renderRv();
    let why = '';
    try {
      const d = await nbAsk(h.c, 1, j, 32, (plan, left) => {
        if (rv === r && rvBusy === i) rvSay('No answer from ' + rvLabel(h) + ' after ' + secsText(plan.wait) + '. Still listening for another ' + left + ' in case it is only late…', true);
      });
      if (!d) why = 'No answer came back from ' + rvLabel(h) + ': the request or its reply was lost on the way, or the login there has lapsed. Trying again often works.';
      else if (d.bad) why = rvLabel(h) + ' answered, but not with a neighbour list. Its firmware may be too old to give one.';
      else if (!d.list.length) why = rvLabel(h) + ' answered that it has no neighbour in that place in its list any more (it now lists ' + d.total + '). Press Neighbours to fetch the list again.';
      else if (!d.list[0].k.startsWith(x.k)) why = rvLabel(h) + ' answered with a different repeater, ' + d.list[0].k.slice(0, 6) + ': the order of its list has changed since it was fetched. Press Neighbours to fetch it again.';
      else {
        const hex = d.list[0].k, keys = r.hops.slice(0, i + 1).map((o) => o.key), size = Math.min(rvSize(), Math.floor(64 / keys.length)) || 1;
        c = await rvSetPath({ key: fromHex(hex), hex, type: 2, flags: 0, name: 'Repeater ' + hex.slice(0, 6), lastAdvert: 0, lat: 0, lon: 0 }, keys, size);
        if (!state.contacts.has(hex)) { c = null; why = 'The key arrived, but this node did not store it as a contact.'; } else key = c.key;
      }
    } catch (e) { why = e.message || 'The node did not take the request.'; }
    rvBusy = -1;
    if (rv !== r || r.hops[i] !== h) { renderRv(); return; }
    note = c ? cname(c) + ' is now a contact, with blocks 1 to ' + (i + 1) + ' stored as its route. Its name and position will fill in when one of its adverts arrives.'
             : why + ' It was added by its tag instead: it can be traced, but not logged in to.';
  }
  r.hops.length = i + 1;
  rvAdd({ key, c });
  if (note) rvSay(note, !!c);
}
// Log in to block i + 1 along the blocks before it. A login follows the route the node has stored
// for that repeater, so the blocks before it are stored as its route first.
async function rvLogin(i) {
  if (rvBusy >= 0 || rbBusy) return;
  const r = rv, h = r.hops[i];
  if (!(h.c && h.key.length === 32) && !h.d) { rvSay('Logging in needs the repeater’s whole key: pick it from the list or the map instead of typing a tag.'); return; }
  if (!state.online) { rvSay('The node is not connected.'); return; }
  rvBusy = i;
  rvSay((h.c ? '' : 'Making a contact of ' + rvLabel(h) + ' from the online map, then storing its route…') || 'Storing the route to ' + rvLabel(h) + '…', true);
  renderRv();
  let c = null, err = '';
  try { c = await rvSetPath(await rvContact(h), r.hops.slice(0, i).map((x) => x.key), rvSize()); } catch (e) { err = e.message || 'The node did not answer.'; }
  rvBusy = -1;
  if (rv !== r || r.hops[i] !== h) { renderRv(); return; }
  if (!c) { rvSay(err); renderRv(); return; }
  h.c = c;
  rvSay(i ? 'Blocks 1 to ' + i + ' are now stored as the route to ' + cname(c) + '.' : cname(c) + ' is now stored as directly reachable.', true);
  renderRv();
  openLogin(c);
  lgAfter = (ok, more) => {
    if (rv !== r || r.hops[i] !== h) return;
    rvCount(h, 'lg', ok, more);
    rvTested();
  };
}
// One box finds the next block. What is typed is matched against the names of the repeaters among
// the contacts and on the online map, and, when it is hex, against the start of their keys. A bare
// tag of 1 to 3 bytes can also be added as typed, for a repeater nothing here knows.
function rvSugHide() { $('rvsug').hidden = true; $('rvfind').setAttribute('aria-expanded', 'false'); }
function rvSuggest() {
  const box = $('rvsug'), inp = $('rvfind'), x = rvCtx, q = inp.value.trim().toLowerCase();
  rvSug = [];
  if (!x || inp.disabled) { rvSugHide(); return; }
  const hexq = /^[0-9a-f\s]+$/.test(q) ? q.replace(/\s/g, '') : '', words = q.split(/\s+/).filter(Boolean);
  const hit = (name, hex) => !q || (hexq && hex.startsWith(hexq)) || words.every((w) => name.toLowerCase().includes(w));
  const km = (e) => (x.from && hasPos(e) ? kmBetween(x.from, e) : Infinity);
  for (const c of x.cands) {
    if (!hit(cname(c), c.hex)) continue;
    rvSug.push({ name: cname(c), tag: c.hex.slice(0, 6), add: () => rvAdd({ key: c.key, c }),
      note: [x.seenN(c) ? 'passed traffic with ' + x.lastName + ' ×' + x.seenN(c) : '', near.rows.has(c.hex) ? 'in direct range of this radio' : '',
             x.dist(c) < Infinity ? Math.round(x.dist(c)) + ' km on' : '', c.hex === state.cohost ? 'the repeater on this machine' : ''].filter(Boolean).join(' · ') || 'a contact, not heard passing traffic here' });
  }
  const known = rvSug.length;
  // with nothing typed, only the map's repeaters near the end of the route; a search looks through all of them
  const pool = q ? Array.from(dir.nodes.values()).filter((e) => forwards(e) && !state.contacts.has(e.hex) && !x.usedKeys.has(e.hex) && hit(e.name || '', e.hex)).sort((a, b) => km(a) - km(b)) : x.dirCands;
  for (const e of pool.slice(0, 40)) {
    rvSug.push({ name: e.name || e.hex.slice(0, 6), tag: e.hex.slice(0, 6), add: () => rvAdd({ key: e.key, c: null }),
      note: (km(e) < Infinity ? Math.round(km(e)) + ' km on · ' : '') + 'from the online map, not heard here' });
  }
  if (/^([0-9a-f]{2}){1,3}$/.test(hexq)) {
    const m = Array.from(state.contacts.values()).filter((c) => forwards(c) && c.hex.startsWith(hexq)), all = known + pool.length;
    const typed = { name: 'The tag ' + hexq + ', as typed', tag: '', add: () => rvAdd({ key: fromHex(hexq), c: m.length === 1 ? m[0] : null }),
      note: !all ? 'no repeater known here starts with it' : all === 1 ? 'adds the tag alone; the entry above adds the same repeater with its whole key, which a login needs'
        : all + ' known repeaters start with it, and any of them may answer' };
    if (all === 1) rvSug.push(typed); else rvSug.unshift(typed);
  }
  rvSugAt = Math.min(rvSugAt, Math.max(0, rvSug.length - 1));
  box.textContent = '';
  if (!rvSug.length) box.append(el('div', 'none', q ? 'Nothing known here matches “' + inp.value.trim() + '”. A repeater that is not known can still be added by its tag: 2, 4 or 6 hex characters.' : 'No repeaters are known yet.'));
  rvSug.forEach((g, i) => {
    const row = el('div', 'sug');
    row.setAttribute('role', 'option');
    row.setAttribute('aria-selected', i === rvSugAt ? 'true' : 'false');
    row.append(el('b', null, g.name));
    if (g.tag) row.append(el('code', null, g.tag));
    row.append(el('i', null, g.note));
    row.onmousedown = (ev) => { ev.preventDefault(); rvSugPick(i); };   // before the box loses focus
    box.append(row);
  });
  if (q && pool.length > 40) box.append(el('div', 'none', (pool.length - 40) + ' more on the online map match: type more to narrow them down.'));
  box.hidden = false;
  inp.setAttribute('aria-expanded', 'true');
}
function rvSugPick(i) {
  const g = rvSug[i];
  if (!g || rvBusy >= 0 || rvLooping) return;
  $('rvfind').value = '';
  rvSugAt = 0;
  rvSugHide();
  g.add();
}
$('rvfind').addEventListener('input', () => { rvSugAt = 0; rvSuggest(); });
$('rvfind').addEventListener('focus', rvSuggest);
$('rvfind').addEventListener('click', () => { if ($('rvsug').hidden) rvSuggest(); });
$('rvfind').addEventListener('blur', rvSugHide);
$('rvfind').addEventListener('keydown', (ev) => {
  const open = !$('rvsug').hidden;
  if (ev.key === 'ArrowDown' || ev.key === 'ArrowUp') {
    ev.preventDefault();
    if (!open) { rvSuggest(); return; }
    if (!rvSug.length) return;
    rvSugAt = (rvSugAt + (ev.key === 'ArrowDown' ? 1 : rvSug.length - 1)) % rvSug.length;
    rvSuggest();
    const cur = $('rvsug').children[rvSugAt];
    if (cur) cur.scrollIntoView({ block: 'nearest' });
  } else if (ev.key === 'Enter') {
    ev.preventDefault();
    if (!open) { rvSuggest(); return; }
    if (rvSug.length) rvSugPick(rvSugAt);
    else rvSay('Choose a repeater from the list, click one on the map, or type a tag of 2, 4 or 6 hex characters.');
  } else if (ev.key === 'Escape' && open) { ev.preventDefault(); ev.stopPropagation(); rvSugHide(); }
});
$('rvname').addEventListener('input', () => { rv.name = $('rvname').value.trim(); rvKeep(); });
$('rvsize').onchange = () => { rv.size = Number($('rvsize').value) || 2; rvSay(''); rvKeep(); renderRv(); };
$('rvsave').onclick = () => rvSave(false);
$('rvnew').onclick = () => {
  if (rvUnsaved() && !confirm('Start a new route? The route on screen has changes that are not saved.')) return;
  rv = { id: '', name: '', hops: [], size: rvWant() };
  rvLoadForm();
  rvKeep();
  renderRv();
};
// One round of each kind of trace; true when every trace in it answered
const rvWholeOnce = () => rvTrace(rv.hops.length - 1);
async function rvEachOnce() {
  const r = rv;
  for (let i = 0; i < r.hops.length; i++) {
    if (rv !== r || state.sel !== 'v:route') return false;
    if (!await rvTrace(i)) return false;   // stop at the first block that does not answer: its message stays on screen
    if (i + 1 < r.hops.length) await new Promise((done) => setTimeout(done, 1500));   // let the air clear before the next one
  }
  if (rv === r && r.hops.length) rvSay('Every block answered, one after the other.', true);
  return true;
}
// Run a trace once, or, with the box ticked, again and again until it is unticked (or the route or the view changes)
async function rvRun(once) {
  if (rvLooping || rvBusy >= 0 || rbBusy || !rv.hops.length) return;
  if (!$('rvloop').checked) { await once(); return; }
  const r = rv, n = r.hops.length;
  let rounds = 0, good = 0;
  rvLooping = true;
  try {
    while ($('rvloop').checked && rv === r && r.hops.length === n && state.sel === 'v:route' && state.online) {
      rounds++;
      if (await once()) good++;
      for (let k = 0; k < 16 && $('rvloop').checked; k++) await new Promise((done) => setTimeout(done, 250));   // 4 s between rounds, ended early by unticking
    }
  } finally { rvLooping = false; }
  $('rvloop').checked = false;
  if (rv === r) rvSay('Stopped tracing after ' + rounds + (rounds === 1 ? ' round: ' : ' rounds: ') + good + ' answered all the way, ' + (rounds - good) + ' did not.', good > 0);
  renderRv();
}
$('rvwhole').onclick = () => rvRun(rvWholeOnce);
$('rvall').onclick = () => rvRun(rvEachOnce);
$('rvstore').onclick = async () => {
  if (rvBusy >= 0 || rbBusy) return;
  const r = rv, n = r.hops.length, v = $('rvdest').value;
  if (!n) return;
  if (!state.online) { rvSay('The node is not connected.'); return; }
  let c, keys;
  if (v) { c = state.contacts.get(v); keys = r.hops.map((x) => x.key); }
  else {
    const end = r.hops[n - 1];
    if (!end.c || end.key.length < 32) { rvSay('The last block was typed as a tag, so the node has no contact to store a route for. Pick it from the list or the map instead.'); return; }
    c = end.c; keys = r.hops.slice(0, n - 1).map((x) => x.key);
  }
  if (!c) return;
  rvBusy = n;   // no block is under test, but nothing else should start
  renderRv();
  let done = false, err = '';
  try { await rvSetPath(c, keys, rvSize()); done = true; } catch (e) { err = e.message || 'The node did not answer.'; }
  rvBusy = -1;
  rvSay(done ? 'Stored. Messages, logins and requests to ' + cname(c) + ' now go this way, until the node learns another route or you change it.' : err, done);
  renderRv();
};

async function runDiscover() {
  const t = tr;
  obsWatch('trobs');
  $('trout').textContent = '';
  trLine('msg1', 'Looking for a route…');
  renderTraceHead(true);
  const fw = startWatch(t.c, 'request', { dlg: 'trdlg', box: 'trflood', note: 'trfnote', map: 'trmap', list: 'trfl' },
    (p) => p.type === 0 && p.payload.length >= 2 && p.payload[0] === t.c.key[0] && p.payload[1] === state.self.pubkey[0]);
  let res = null, err = 'No answer. The node may be out of reach. Repeaters, rooms and sensors only answer after you have logged in to them.';
  try {
    const f = await cmd(new Writer().u8(CMD.DISCOVER).u8(0).bytes(t.c.key).done());
    if (f[0] !== RESP.SENT) throw new Error('refused');
    fw.t0 = Date.now(); fw.flood = true; fw.state = 'waiting';
    const plan = replyPlan(t.c, f, true);
    let late = null;
    trLine('msg1', planText(plan));
    res = await waitLong('disc:' + t.c.hex.slice(0, 12), plan.wait, (left, stop) => {
      if (tr !== t) return;
      if (!late) { late = lateRow(stop); $('trout').append(late.row); }
      late.text.textContent = 'No answer after ' + secsText(plan.wait) + '. Still listening for another ' + left + ' in case it is only late.';
    });
    if (res && res.out) paceNote(true, plan.crossings, Date.now() - plan.t0);
  } catch (e) {
    if (e.message === 'stopped') err = 'Stopped waiting. No answer had come.';
    else if (e.message !== 'timeout') err = 'The node could not send the request.';
  }
  if (tr !== t) return;
  $('trout').textContent = '';
  if (!res || !res.out) trLine('bad', err);
  else {
    t.hops = res.out; t.src = 'found';
    fw.found = res;
    fw.state = 'found';
    saveRoute(t.c, { k: 'disc', out: (res.out || []).map(toHex), back: (res.back || []).map(toHex) });
    const show = (hops) => (hops && hops.length ? hops.map(hopName).join(' → ') : 'direct');
    trLine(null, 'Way out', show(res.out));
    trLine(null, 'Way back', show(res.back));
  }
  if (fw.state !== 'found') fw.state = 'none';
  if (floodWatch === fw) renderFlood();   // it keeps collecting late copies until the dialog closes
  renderTraceHead(false);
}
$('trgo').onclick = runTrace;
$('trdisc').onclick = runDiscover;
$('trdlg').addEventListener('close', () => { tr = null; floodWatch = null; obsEnd('trobs'); });

// ---------------------------------------------------------------- packet log

let logPaused = false, logSel = null, logMapOn = false;
try { logMapOn = localStorage.getItem('mcweb:logmap') === '1'; } catch (e) { }
// The map beside the log follows the newest packet that has a route to draw, until a row is clicked.
function drawLogMap(e) {
  if (!logMapOn || state.sel !== 'v:log') return;
  const r = e ? packetRoute(e) : null;
  if (!logSel && e && (!r || r.points.length < 2)) return;   // while following, skip packets with nothing to draw
  $('logmapnote').textContent = !e ? 'Waiting for a packet with a route. Positions come from adverts, and this node needs one too (Settings).'
    : (logSel ? 'Pinned. ' : 'Newest. ') + (r ? r.text : 'This packet has no route to draw.') + (logSel ? ' Click the row again to follow new packets.' : ' Click a row to pin it.');
  drawRouteOn('logmap', r ? r.points : [], () => logMapOn && state.sel === 'v:log');
}
function latestRouted() {
  for (let i = state.log.length - 1; i >= 0; i--) {
    if (state.log[i].loop) continue;
    const r = packetRoute(state.log[i]);
    if (r && r.points.length > 1) return state.log[i];
  }
  return null;
}
const chanHashes = new Map();   // channel secret (hex) -> first byte of its hash
function chanByHash(b) {
  for (const ch of state.channels) {
    if (!ch.name) continue;
    if (!chanHashes.has(ch.secret)) chanHashes.set(ch.secret, sha256(fromHex(ch.secret))[0]);
    if (chanHashes.get(ch.secret) === b) return ch;
  }
  return null;
}
function parsePacket(raw) {
  if (raw.length < 2) return null;
  let i = 0;
  const h = raw[i++], p = { route: h & 3, type: (h >> 2) & 15 };
  if (p.route === 0 || p.route === 3) i += 4;   // transport codes
  if (i >= raw.length) return null;
  const pl = raw[i++], size = (pl >> 6) + 1, n = pl & 63;
  if (i + n * size > raw.length) return null;
  p.hops = [];
  for (let k = 0; k < n; k++) p.hops.push(raw.slice(i + k * size, i + (k + 1) * size));
  p.payload = raw.slice(i + n * size);
  return p;
}
function packetInfo(p) {
  const d = p.payload;
  switch (p.type) {
    case 4: {   // advert: key, timestamp, signature, then flags and optional position and name
      if (d.length < 101) return '';
      const flags = d[100], dv = new DataView(d.buffer, d.byteOffset, d.byteLength);
      let j = 101, pos = '';
      if (flags & 0x10) { if (d.length >= j + 8) pos = ' at ' + (dv.getInt32(j, true) / 1e6).toFixed(4) + ', ' + (dv.getInt32(j + 4, true) / 1e6).toFixed(4); j += 8; }
      if (flags & 0x20) j += 2;
      if (flags & 0x40) j += 2;
      const name = (flags & 0x80) && d.length > j ? dec.decode(d.slice(j)).replace(/\0+$/, '') : toHex(d.slice(0, 4));
      return (TYPE_NAMES[flags & 15] || 'Node') + ' "' + name + '"' + pos;
    }
    case 0: case 1: case 2: case 8: return d.length >= 2 ? 'from ' + whoIs(d[1]) + ' to ' + whoIs(d[0]) : '';
    case 7: return d.length ? 'to ' + whoIs(d[0]) : '';
    case 5: case 6: { if (!d.length) return ''; const ch = chanByHash(d[0]); return ch ? 'channel ' + ch.name : 'unknown channel ' + toHex([d[0]]); }
    case 3: return d.length >= 4 ? 'code ' + toHex(d.slice(0, 4)) : '';
    case 9: return d.length >= 9 ? (d.length - 9) + ' bytes of route, ' + p.hops.length + ' hops done' : '';
    default: return '';
  }
}
// Who the radio heard transmit a packet: the last repeater in a flood path, or the sender itself.
function heardFrom(e) {
  const p = e.p;
  if (e.loop) return 'Local repeater';
  if (!p) return 'Unknown';
  if (p.type === 9 || p.route === 2 || p.route === 3) return 'Not stated';   // direct routes do not say who sent this hop
  if (p.hops.length) return hopName(p.hops[p.hops.length - 1]);
  const d = p.payload;
  if (p.type === 4 && d.length >= 32) { const c = state.contacts.get(toHex(d.slice(0, 32))); return (c ? cname(c) : toHex(d.slice(0, 4))) + ', first-hand'; }
  if ((p.type <= 2 || p.type === 8) && d.length >= 2) return whoIs(d[1]) + ', first-hand';
  return 'Its sender, first-hand';
}
let logAirOnly = false, logQuery = [], logCap = KEEP_LOG, logAll = false, logMatched = 0;
// time of day, with the date in front for anything not from today
function logTime(e) {
  const d = new Date(e.t), time = d.toLocaleTimeString([], { hour12: false });
  return d.toDateString() === new Date().toDateString() ? time : d.toLocaleDateString([], { month: 'short', day: 'numeric' }) + ' ' + time;
}
// The node records every packet it receives, page open or not. all = false fetches the newest few
// thousand (quick); all = true everything it still has on disk.
async function loadPacketLog(all) {
  const list = await readPacketLog(all);
  state.log = list;
  logAll = all;
  logCap = Math.max(KEEP_LOG, list.length + 1000);
  logSel = null;
}
// Which antenna(s) heard a packet or message. rx: 'y' the Yagi only, 'b' both, anything else the vertical antenna (or there is no Yagi radio): no tag.
const dbf = (x) => (x > 0 ? '+' : '') + x;
function rxTag(rx, snr, ysnr) {
  if (rx !== 'y' && rx !== 'b') return null;
  const t = el('span', 'rxtag ' + rx, rx === 'y' ? 'Yagi only' : 'Yagi + vertical');
  t.title = rx === 'y' ? 'Heard only by the Yagi: turn Yagi mode on before replying'
    : 'Heard by both antennas: vertical SNR ' + dbf(snr) + ' dB, Yagi SNR ' + dbf(ysnr) + ' dB. Reply through the one with the better signal.';
  return t;
}
function rxSnrText(x) {   // x has snr, rx, ysnr
  return x.rx === 'b' ? 'SNR V ' + dbf(x.snr) + ' / Y ' + dbf(x.ysnr) + ' dB (Yagi + vertical)' : 'SNR ' + x.snr + ' dB' + (x.rx === 'y' ? ' (Yagi only)' : '');
}
function rxNote(e) {
  return e.rx === 'y' ? ' (heard by the Yagi only)' : e.rx === 'b' ? ' (heard by both antennas; the Yagi: SNR ' + dbf(e.ysnr) + ' dB, RSSI ' + e.yrssi + ' dBm)' : '';
}
async function readPacketLog(all) {
  const r = await fetch(apiUrl('/api/packets', all ? '&all=1' : ''), { cache: 'no-store' });
  if (!r.ok) throw new Error('no packet log');
  const buf = new Uint8Array(await r.arrayBuffer()), dv = new DataView(buf.buffer), list = [];
  let i = 0;
  // record: time, flags (bit 0: not heard on air, bit 1: heard on the Yagi radio, bit 2: heard on both radios), SNR x4, RSSI, length, packet,
  // and with bit 2 two more bytes: the Yagi's SNR x4 and RSSI. Without bit 2 the figures are the Yagi's if bit 1 is set, else the vertical antenna's;
  // with it they are the vertical antenna's. (Records from before revision 18 never have bit 2.)
  while (i + 8 <= buf.length) {
    const fl = buf[i + 4], n = buf[i + 7], extra = (fl & 4) ? 2 : 0;
    if (i + 8 + n + extra > buf.length) break;
    const raw = buf.slice(i + 8, i + 8 + n);
    const e = { t: dv.getUint32(i, true) * 1000, loop: (fl & 1) === 1, yagi: (fl & 6) !== 0, rx: (fl & 1) ? '' : (fl & 4) ? 'b' : (fl & 2) ? 'y' : '', snr: dv.getInt8(i + 5) / 4, rssi: dv.getInt8(i + 6), raw, p: parsePacket(raw) };
    if (extra) { e.ysnr = dv.getInt8(i + 8 + n) / 4; e.yrssi = dv.getInt8(i + 9 + n); }
    else if (e.rx === 'y') { e.ysnr = e.snr; e.yrssi = e.rssi; }
    list.push(e);
    i += 8 + n + extra;
  }
  return list;
}
// The route a node's latest advert took to get here, read from the packet log. One advert usually
// arrives several times, once by each chain of repeaters that carried it: every copy is listed.
let advertRouteFor = null;   // the contact the details dialog is showing a route for: a slower, older answer is dropped
async function showAdvertRoute(c) {
  let box = $('detroute');
  advertRouteFor = c.hex;
  box.hidden = false;
  box.textContent = '';
  // what the node recorded as the advert arrived: shown at once, and still there when the packet log no longer has the advert
  const adv = advRouteOf(c), top = el('div');
  box.append(top);
  if (adv) {
    top.append(el('h3', null, 'Route from its latest advert'));
    top.append(el('p', 'hint', 'Heard ' + new Date(adv.t * 1000).toLocaleString() + (adv.hops.length ? ', through ' + adv.hops.length + (adv.hops.length === 1 ? ' repeater' : ' repeaters') + '. Turned round, the way it came is a route to this node:' : ', first-hand: no repeater in between.')));
    if (adv.hops.length) {
      const ol = el('ol', 'routelist');
      ol.append(el('li', null, 'This node'));
      adv.hops.forEach((h) => ol.append(el('li', null, hopName(h))));
      ol.append(el('li', null, cname(c)));
      top.append(ol);
    }
  }
  const outer = box;
  box = el('div');
  outer.append(box);
  box.append(el('p', 'hint', 'Reading the packet log…'));
  let list;
  try { list = await readPacketLog(true); } catch (e) { if (advertRouteFor !== c.hex) return; box.textContent = ''; box.append(el('p', 'err', 'The packet log could not be read.')); return; }
  if (advertRouteFor !== c.hex) return;
  const copies = [];
  for (const e of list) {
    const p = e.p;
    if (e.loop || !p || p.type !== 4 || p.payload.length < 36 || toHex(p.payload.slice(0, 32)) !== c.hex) continue;
    copies.push({ e, stamp: new DataView(p.payload.buffer, p.payload.byteOffset + 32, 4).getUint32(0, true) });
  }
  box.textContent = '';
  const since = list.length ? new Date(list[0].t).toLocaleString() : '';
  if (!copies.length) {
    box.append(el('p', 'hint', adv ? 'The packet log no longer holds a copy of that advert.' : 'No advert from this node is in the packet log' + (since ? ', which goes back to ' + since : '') + '. '
      + (c.lastAdvert ? 'Its details were stored before that, or came from the online map or a contact link.' : 'It was added by key and has not been heard.')));
    return;
  }
  const newest = copies.reduce((a, x) => Math.max(a, x.stamp), 0);
  const same = copies.filter((x) => x.stamp === newest).sort((a, b) => a.e.t - b.e.t);
  const earlier = new Set(copies.map((x) => x.stamp)).size - 1;
  box.append(el('h3', null, 'Every copy of that advert in the packet log'));
  box.append(el('p', 'hint', 'Advert sent ' + new Date(newest * 1000).toLocaleString() + ' by the node’s own clock, heard here ' + same.length + (same.length === 1 ? ' time' : ' times, by different routes')
    + '. Each list runs from the node to this radio.' + (earlier ? ' ' + earlier + ' earlier ' + (earlier === 1 ? 'advert is' : 'adverts are') + ' also in the log (search the packet log for ' + c.hex.slice(0, 12) + ').' : '')));
  for (const x of same.slice(0, 8)) {
    const p = x.e.p, size = p.hops.length ? p.hops[0].length : 0;
    box.append(el('p', 'routehead', new Date(x.e.t).toLocaleTimeString() + ' · ' + (p.hops.length ? p.hops.length + (p.hops.length === 1 ? ' hop' : ' hops') + ', ' + size + '-byte tags' : 'heard first-hand, no repeater in between')
      + ' · SNR ' + x.e.snr + ' dB, RSSI ' + x.e.rssi + ' dBm' + rxNote(x.e)));
    const ol = el('ol', 'routelist');
    ol.append(el('li', null, cname(c) + ' (sent it)'));
    p.hops.forEach((h, k) => ol.append(el('li', null, hopName(h) + (k === p.hops.length - 1 ? ' · the one this radio heard' : ''))));
    ol.append(el('li', null, 'This node'));
    box.append(ol);
  }
  if (same.length > 8) box.append(el('p', 'hint', (same.length - 8) + ' more copies not shown.'));
}
// Everything a row shows, plus its raw bytes, as one lower-case string to search in.
function logText(e) {
  if (e.q == null) {
    const p = e.p, parts = [logTime(e), heardFrom(e)];
    if (p) parts.push(PKT_TYPES[p.type] || 'Type ' + p.type, ROUTES[p.route], p.hops.map(toHex).join(' '), p.type === 9 ? '' : p.hops.map(hopName).join(' '), packetInfo(p));
    parts.push('snr ' + e.snr, 'rssi ' + e.rssi, toHex(e.raw));
    if (e.rx === 'y') parts.push('yagi only');
    else if (e.rx === 'b') parts.push('yagi + vertical');
    else if (e.yagi) parts.push('yagi');
    e.q = parts.join(' ').toLowerCase();
  }
  return e.q;
}
function logShown(e) {
  if (logAirOnly && e.loop) return false;
  if (!logQuery.length) return true;
  const text = logText(e);
  return logQuery.every((w) => text.includes(w));
}
// src: for a 0xF5 push, 1 = heard by the Yagi only, 2 = by both (the frame then has the Yagi's figures in f[4], f[5] and the packet from f[6]).
function onLogRx(f, loop, src) {
  if (f.length < (src ? 7 : 4)) return;
  const i8 = (k) => new Int8Array(f.buffer, f.byteOffset + k, 1)[0];
  const raw = f.slice(src ? 6 : 3);
  const e = { loop, yagi: !!src, rx: src === 2 ? 'b' : src === 1 ? 'y' : '', t: Date.now(), snr: i8(1) / 4, rssi: i8(2), raw, p: parsePacket(raw) };
  if (src) { e.ysnr = i8(4) / 4; e.yrssi = i8(5); }
  floodSee(e, loop);
  // (a copy from the repeater on this machine counts too: when it is the first hop, that is how its forward is seen)
  if (traceWatch && e.p && e.p.type === 9 && e.p.payload.length >= 4
      && new DataView(e.p.payload.buffer, e.p.payload.byteOffset, 4).getUint32(0, true) === traceWatch.tag) {
    traceWatch.steps.set(e.p.hops.length, e.snr);   // our own trace, overheard on its way: one reading per hop so far
  }
  state.log.push(e);
  if (state.log.length > logCap) state.log.shift();
  if (state.sel !== 'v:log' || logPaused || !logShown(e)) return;
  const rows = $('logrows');
  for (const r of rows.querySelectorAll('tr.none')) r.remove();   // the 'nothing matches' line
  rows.prepend(logRow(e));
  while (rows.children.length > KEEP_LOG * 2) rows.lastChild.remove();
  renderLogNote();
  if (!logSel && !loop) drawLogMap(e);
}
function logRow(e) {
  const tr1 = el('tr', 'pkt' + (e === logSel ? ' on' : '') + (e.loop ? ' local' : '') + (e.rx === 'y' ? ' yonly' : '')), p = e.p;
  const cell = (text, cls) => tr1.append(el('td', cls, text));
  cell(logTime(e));
  const src = el('td'), tag = el('span', 'src' + (e.loop ? ' local' : ''));
  tag.title = e.loop ? 'Sent by the repeater on this machine and passed across internally. The radio did not hear it.' : e.rx === 'y' ? 'Heard on air by the Yagi radio (the directional antenna) only.' : e.rx === 'b' ? 'Heard on air by both antennas.' : 'Heard on air by this radio.';
  tag.append(el('i'), heardFrom(e));
  src.append(tag);
  const rt = e.loop ? null : rxTag(e.rx, e.snr, e.ysnr);
  if (rt) src.append(rt);
  tr1.append(src);
  if (!p) { cell('Unreadable'); cell(''); cell(''); cell('', 'wrap'); }
  else {
    const trace = p.type === 9;
    cell(PKT_TYPES[p.type] || 'Type ' + p.type);
    cell(ROUTES[p.route]);
    cell(trace ? '' : p.hops.length ? p.hops.map(toHex).join(' → ') : p.route === 1 || p.route === 0 ? 'none: heard first-hand' : 'last hop', 'wrap');
    cell(packetInfo(p), 'wrap');
  }
  cell(e.rx === 'b' ? 'V ' + dbf(e.snr) + ' / Y ' + dbf(e.ysnr) : String(e.snr), 'num');
  cell(e.rx === 'b' ? 'V ' + e.rssi + ' / Y ' + e.yrssi : String(e.rssi), 'num');
  cell(String(e.raw.length), 'num');
  const frag = document.createDocumentFragment();
  frag.append(tr1);
  tr1.onclick = () => {
    for (const r of document.querySelectorAll('#logrows tr.on')) r.classList.remove('on');
    logSel = logSel === e ? null : e;   // a second click lets the map follow new packets again
    if (logSel) tr1.classList.add('on');
    drawLogMap(logSel || latestRouted());
    if (tr1.nextSibling && tr1.nextSibling.className === 'raw') { tr1.nextSibling.remove(); return; }
    const r2 = el('tr', 'raw'), td = el('td');
    td.colSpan = 9;
    if (p && p.hops.length && p.type !== 9) td.append(el('div', null, 'Path: ' + p.hops.map(hopName).join(' → ')));
    td.append(el('div', null, toHex(e.raw)));
    r2.append(td);
    tr1.after(r2);
  };
  return frag;
}
function renderLogNote() {
  const first = state.log.length ? state.log[0] : null;
  $('logolder').hidden = logAll;
  if (first) {
    $('lognote').textContent = state.log.length.toLocaleString() + ' packets since ' + new Date(first.t).toLocaleString([], { month: 'short', day: 'numeric', hour: '2-digit', minute: '2-digit' })
      + ' (' + state.log.filter((e) => !e.loop).length.toLocaleString() + ' heard by the radio), newest first, kept on the node'
      + (logQuery.length || logAirOnly ? '. ' + logMatched.toLocaleString() + ' match' : '')
      + (logMatched > LOG_ROWS ? '; showing the newest ' + LOG_ROWS.toLocaleString() + ', narrow the search to see others' : '')
      + (logPaused ? ' (paused)' : '') + '. Click one for its raw bytes.';
    return;
  }
  $('lognote').textContent = state.log.length
    ? state.log.length + (state.log.length >= KEEP_LOG ? ' most recent' : '') + ' packets (' + state.log.filter((e) => !e.loop).length + ' heard by the radio), newest first' + (logQuery.length ? ', ' + state.log.filter(logShown).length + ' matching the search' : '') + (logPaused ? ' (paused)' : '') + '. Click one for its raw bytes.'
    : 'Waiting for packets. This lists everything the radio hears while this page is open.';
}
function showLog() {
  const rows = $('logrows');
  rows.textContent = '';
  let shown = 0;
  logMatched = 0;
  for (let i = state.log.length - 1; i >= 0; i--) {
    if (!logShown(state.log[i])) continue;
    logMatched++;
    if (shown < LOG_ROWS) { rows.append(logRow(state.log[i])); shown++; }
  }
  if (!shown && state.log.length) {
    const tr2 = el('tr', 'none'), td = el('td', null, logQuery.length ? 'No packet in the log matches the search.' : 'No packets to show.');
    td.colSpan = 9;
    tr2.append(td);
    rows.append(tr2);
  }
  $('logair').textContent = logAirOnly ? 'Show all' : 'Radio only';
  $('logpause').textContent = logPaused ? 'Resume' : 'Pause';
  $('logmapbtn').textContent = logMapOn ? 'Hide map' : 'Show map';
  $('logmappane').hidden = !logMapOn;
  renderLogNote();
  drawLogMap(logSel || latestRouted());
}
$('logmapbtn').onclick = () => {
  logMapOn = !logMapOn;
  try { localStorage.setItem('mcweb:logmap', logMapOn ? '1' : '0'); } catch (e) { }
  showLog();
};
$('logpause').onclick = () => { logPaused = !logPaused; showLog(); };
let searchTimer = 0;
$('logsearch').addEventListener('input', () => {
  clearTimeout(searchTimer);
  searchTimer = setTimeout(() => { logQuery = $('logsearch').value.toLowerCase().split(/\s+/).filter(Boolean); showLog(); }, 150);
});
$('logolder').onclick = async () => {
  $('logolder').disabled = true;
  $('lognote').textContent = 'Loading everything the node has kept…';
  try { await loadPacketLog(true); } catch (e) { }
  $('logolder').disabled = false;
  showLog();
};
$('logair').onclick = () => { logAirOnly = !logAirOnly; showLog(); };
$('logclear').onclick = () => { state.log = []; logSel = null; showLog(); };

// ---------------------------------------------------------------- map

let map = null, mapMarks = null, mapFitted = false, mapPopup = false, leaflet = null;
const hasPos = (n) => (n.lat !== 0 || n.lon !== 0) && Math.abs(n.lat) <= 90 && Math.abs(n.lon) <= 180;
// OpenStreetMap's standard tiles, turned near-black by the .leaflet-tile filter in the stylesheet: no key, no second provider
function baseTiles() {
  return L.tileLayer('https://tile.openstreetmap.org/{z}/{x}/{y}.png', { maxZoom: 19,
    attribution: '&copy; <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a> contributors' });
}
function loadLeaflet() {   // fetched from the internet on first use; the rest of the page works without it
  if (!leaflet) {
    leaflet = new Promise((resolve, reject) => {
      const css = el('link'); css.rel = 'stylesheet'; css.href = LEAFLET + '.css'; css.crossOrigin = '';
      css.integrity = 'sha256-p4NxAoJBhIIN+hmNHrzRCf9tD/miZyoHS5obTRR9BMY=';
      const js = el('script'); js.src = LEAFLET + '.js'; js.crossOrigin = '';
      js.integrity = 'sha256-20nQCchB9co0qIjJZRGuk2/Z9VM+kNiyxNV1lvTlZBo=';
      js.onload = resolve;
      js.onerror = () => { leaflet = null; reject(new Error('no map library')); };
      document.head.append(css, js);
    });
  }
  return leaflet;
}
// "Latest heard" filter: only nodes whose advert was heard within this many seconds (0: all). Kept per browser.
let mapHeard = 0;
const HEARD_WORDS = { 3600: 'in the last hour', 21600: 'in the last 6 hours', 86400: 'in the last 24 hours', 259200: 'in the last 3 days', 604800: 'in the last 7 days', 2592000: 'in the last 30 days' };
try { const v = Number(localStorage.getItem('mcweb:mapheard')); if (HEARD_WORDS[v]) mapHeard = v; } catch (e) { }
$('mapheard').value = String(mapHeard);
const heardLately = (c) => !mapHeard || (c.lastAdvert || 0) >= nowSecs() - mapHeard;
function mapNodes() {
  const nodes = Array.from(state.contacts.values()).filter((c) => hasPos(c) && heardLately(c)).map((c) => ({
    lat: c.lat, lon: c.lon, name: cname(c), id: contactId(c),
    cls: c.type === 1 ? 'chat' : forwards(c) ? 'rep' : 'other',
    sub: (TYPE_NAMES[c.type] || 'Node') + ' · heard ' + ago(c.lastAdvert),
  }));
  if (state.self && hasPos(state.self)) nodes.push({ lat: state.self.lat, lon: state.self.lon, name: state.self.name || 'This node', cls: 'self', sub: 'This node' });
  return nodes;
}
function fitMap(nodes) {
  if (!map || !nodes.length) return;
  map.fitBounds(L.latLngBounds(nodes.map((n) => [n.lat, n.lon])).pad(0.15), { maxZoom: 14 });
}
async function showMap() {
  const nodes = mapNodes(), total = state.contacts.size;
  const placed = Array.from(state.contacts.values()).filter(hasPos).length;
  const shown = nodes.filter((n) => n.id).length;
  const note = mapHeard ? shown + ' of the ' + placed + ' nodes with a position were heard ' + HEARD_WORDS[mapHeard] + '. Blue: chat, amber: repeaters and rooms, green: this node.'
    : nodes.length ? nodes.length + ' nodes share a position (of ' + total + ' known). Blue: chat, amber: repeaters and rooms, green: this node.'
    : 'None of the ' + total + ' known nodes has shared a position yet. Positions arrive with adverts.';
  $('mapnote').textContent = note;
  try { await loadLeaflet(); } catch (e) {
    $('map').hidden = true; $('mapfit').hidden = true; $('maplist').hidden = false;
    $('mapnote').textContent = 'The map needs internet access from this browser and could not load. Positions are listed instead.';
    const list = $('maplist');
    list.textContent = '';
    for (const n of nodes) {
      const row = el('div', null, n.name + ' · ' + n.sub + ' · '), a = el('a', null, n.lat.toFixed(5) + ', ' + n.lon.toFixed(5));
      a.href = 'https://www.openstreetmap.org/?mlat=' + n.lat + '&mlon=' + n.lon + '#map=14/' + n.lat + '/' + n.lon;
      a.target = '_blank'; a.rel = 'noopener';
      row.append(a);
      list.append(row);
    }
    if (!nodes.length) list.append(el('div', null, 'No positions known yet.'));
    return;
  }
  if (state.sel !== 'v:map') return;
  $('map').hidden = false; $('mapfit').hidden = false; $('maplist').hidden = true;
  if (!map) {
    map = L.map('map').setView([20, 0], 2);
    baseTiles().addTo(map);
    mapMarks = L.layerGroup().addTo(map);
    map.on('popupopen', () => { mapPopup = true; });
    map.on('popupclose', () => { mapPopup = false; });
  }
  map.invalidateSize();
  if (mapPopup) return;   // don't pull a popup out from under the reader; the next refresh redraws
  mapMarks.clearLayers();
  for (const n of nodes) {
    // names come from the air, so they go in as text nodes, never as HTML
    const pop = el('div', 'pop');
    pop.append(el('b', null, n.name), el('div', null, n.sub), el('div', null, n.lat.toFixed(5) + ', ' + n.lon.toFixed(5)));
    if (n.id) { const b = el('button', null, 'Open'); b.onclick = () => select(n.id); pop.append(b); }
    L.circleMarker([n.lat, n.lon], { radius: n.cls === 'self' ? 9 : 7, className: 'mk mk-' + n.cls })
      .bindTooltip(el('span', null, n.name)).bindPopup(pop).addTo(mapMarks);
  }
  if (!mapFitted && nodes.length) { fitMap(nodes); mapFitted = true; }
}
$('mapfit').onclick = () => fitMap(mapNodes());
$('mapheard').onchange = () => {
  mapHeard = Number($('mapheard').value) || 0;
  try { localStorage.setItem('mcweb:mapheard', String(mapHeard)); } catch (e) { }
  if (map) map.closePopup();
  mapPopup = false;
  showMap();
};

function selectView(id) {
  state.sel = id;
  state.tab = 'mesh';
  document.body.classList.add('conv');
  render();
  if (id === 'v:map') showMap(); else if (id === 'v:log') showLog(); else if (id === 'v:near') showNear(); else if (id === 'v:route') showRoute(); else showStats();
}

// ---------------------------------------------------------------- repeaters in direct range

let near = { tag: 0, rows: new Map(), at: 0, until: 0 };
function showNear() {
  const body = $('nearrows'), listening = Date.now() < near.until;
  body.textContent = '';
  const rows = Array.from(near.rows.entries()).sort((a, b) => b[1].heardUs - a[1].heardUs);
  for (const [hex, r] of rows) {
    const c = state.contacts.get(hex), here = hex === state.cohost, tr2 = el('tr', c ? 'link' : '');
    tr2.append(el('td', null, (c ? cname(c) : 'Not a contact yet') + (here ? ' (the repeater on this machine: not a radio test)' : '')),
      el('td', 'num', here ? 'n/a' : r.heardUs + ' dB'), el('td', 'num', here ? 'n/a' : r.snr + ' dB, ' + r.rssi + ' dBm'), el('td', null, hex.slice(0, 16) + '…'));
    const act = el('td');
    if (c) tr2.onclick = () => select(contactId(c));
    else {
      const add = el('button', null, 'Add as a contact');
      add.onclick = async () => {
        add.disabled = true;
        try {   // its key is all that is needed; it answered with no repeater in between, so the route is 'direct'
          const f = await cmd(new Writer().u8(CMD.ADD_CONTACT).bytes(r.key).u8(2).u8(0).u8(0).bytes(new Uint8Array(64)).fixed('Repeater ' + hex.slice(0, 6), 32).u32(nowSecs()).done());
          if (f[0] !== RESP.OK) throw new Error('refused');
          await refreshContacts();
          showNear();
        } catch (e) { add.disabled = false; add.textContent = 'Could not add'; }
      };
      act.append(add);
    }
    tr2.append(act);
    body.append(tr2);
  }
  if (!rows.length) { const tr2 = el('tr'), td = el('td', null, listening ? 'Listening for replies…' : near.at ? 'No repeater answered.' : 'Nothing asked yet.'); td.colSpan = 5; tr2.append(td); body.append(tr2); }
  $('nearnote').textContent = listening ? 'Asked just now. Replies arrive over the next few seconds…'
    : near.at ? rows.length + (rows.length === 1 ? ' repeater' : ' repeaters') + ' answered when asked ' + ago(near.at) + '. A repeater added from here gets its real name the next time it advertises.'
    : 'Finds the repeaters that hear this radio first-hand, and how well.';
  $('neargo').disabled = !state.online || listening;
}
$('neargo').onclick = async () => {
  const tag = crypto.getRandomValues(new Uint32Array(1))[0] || 1;
  near = { tag, rows: new Map(), at: nowSecs(), until: Date.now() + 15000 };
  showNear();
  try {
    // control request 0x80 = 'node discover', asking for repeaters (type 2), full keys, no 'since' filter
    const f = await cmd(new Writer().u8(CMD.CONTROL).u8(0x80).u8(1 << 2).u32(tag).u32(0).done());
    if (f[0] !== RESP.OK) throw new Error('refused');
  } catch (e) { near.until = 0; near.at = 0; $('nearnote').textContent = 'The node could not send the request.'; return; }
  setTimeout(() => { if (state.sel === 'v:near') showNear(); }, 15200);
};

// One node: does it answer a packet sent straight to it? A trace naming only that node goes out and
// comes back without any repeater in between, and reports the signal both ways.
async function directTest(c) {
  if (c.hex === state.cohost) { card(c, 'Direct test', [['', 'This is the repeater on this machine. It shares this radio, so there is no radio link between the two to test.']]); return; }
  nodeBusy = true; renderConvHead();
  const tag = crypto.getRandomValues(new Uint32Array(1))[0];
  let res = null;
  try {
    const f = await cmd(new Writer().u8(CMD.TRACE).u32(tag).u32(0).u8(0).bytes(c.key.slice(0, 1)).done());
    if (f[0] === RESP.SENT) res = await waitPush('trace:' + tag, new Reader(f.slice(6)).u32() * 2 + 4000);
  } catch (e) { }
  nodeBusy = false; renderConvHead();
  if (res && res.snrs.length >= 2) {
    card(c, 'Direct test: it answers this radio directly', [['It heard you at', res.snrs[0] + ' dB SNR'], ['You heard it at', res.snrs[1] + ' dB SNR'],
      ['Note', 'The test names the node by the first byte of its key (' + c.hex.slice(0, 2) + '). Another repeater in range sharing that byte would answer the same way.']]);
  } else {
    card(c, 'Direct test: no direct answer', [['', 'Nothing came back from a packet sent straight to it with no repeater in between. It may be out of direct range, or the packet or its reply was lost: one failed try is weak evidence, so try again in a minute.']]);
  }
}

// ---------------------------------------------------------------- metrics

// The node counts every packet it receives, page open or not, and serves the totals as text:
// one record per line (see statsText() in WebCompanionInterface.cpp).
async function loadStats() {
  const r = await fetch(apiUrl('/api/stats'), { cache: 'no-store' });
  if (!r.ok) throw new Error('no statistics');
  const st = { since: 0, air: 0, loop: 0, first: 0, bytes: 0, snr4: 0, rssi: 0, cohost: '', types: [], routes: {}, hours: new Map(), heard: [] };
  for (const line of (await r.text()).split('\n')) {
    const a = line.split(' ');
    switch (a[0]) {
      case 'S': st.since = +a[1]; st.air = +a[2]; st.loop = +a[3]; st.first = +a[4]; st.bytes = +a[5]; st.snr4 = +a[6]; st.rssi = +a[7]; break;
      case 'C': st.cohost = a[1]; break;
      case 'Y': st.types.push([+a[1], +a[2]]); break;
      case 'R': st.routes[a[1]] = +a[2]; break;
      case 'H': st.hours.set(+a[1], +a[2]); break;
      case 'N': st.heard.push({ key: a[1], n: +a[2], snr4: +a[3], rssi: +a[4], last: +a[5] }); break;
    }
  }
  return st;
}
// Tie a counted transmitter back to a contact. Adverts name their sender exactly; a repeater in a
// path is only the start of its key, so several can match, and then the nearest one is assumed.
// Who the radio heard first-hand, and how sure that is.
// Certain: a node's own advert that arrived with no hops (it carries the whole key), and a last-hop
// tag of two bytes or more that fits exactly one repeater close enough to be heard. A one-byte tag
// fits dozens of repeaters, so it is only ever given to a node already on that certain list, never
// to whichever known repeater happens to share the byte: that is what used to put far-off places
// on the heat map.
function firmlyHeard(st) {
  const me = state.self && hasPos(state.self) ? state.self : null;
  const pool = new Map();
  for (const c of state.contacts.values()) if (c.hex !== st.cohost && forwards(c)) pool.set(c.hex, c);
  for (const e of dir.nodes.values()) if (e.hex !== st.cohost && forwards(e) && !pool.has(e.hex)) pool.set(e.hex, e);
  const firm = new Map();
  for (const h of st.heard) {
    const cut = h.key.indexOf(':'), kind = h.key.slice(0, cut), hex = h.key.slice(cut + 1);
    if (cut < 0) continue;
    if (kind === 'key' && hex !== st.cohost) firm.set(hex, state.contacts.get(hex) || dir.nodes.get(hex) || { hex, name: '', lat: 0, lon: 0 });
    if (kind === 'hop' && hex.length >= 4) {
      const cand = Array.from(pool.values()).filter((c) => c.hex.startsWith(hex) && !(me && hasPos(c) && kmBetween(c, me) > REACH_MAX_KM));
      if (cand.length === 1) firm.set(cand[0].hex, cand[0]);
    }
  }
  return firm;
}
function resolveHeard(h, st, firm) {
  const cut = h.key.indexOf(':'), kind = cut < 0 ? h.key : h.key.slice(0, cut), hex = cut < 0 ? '' : h.key.slice(cut + 1);
  const nameOf = (c) => (state.contacts.has(c.hex) ? cname(c) : (c.name || c.hex.slice(0, 8) + '…') + (dir.nodes.has(c.hex) ? ' (from the online map)' : ' (not a contact)'));
  if (kind === 'key') {
    if (hex === st.cohost) return null;
    const c = firm.get(hex);
    return { id: 'k' + hex, name: nameOf(c), c, as: 'Itself, first-hand' };
  }
  if (kind === 'hop' || kind === 'src') {
    const what = kind === 'hop' ? 'A repeater passing packets on' : 'Itself, first-hand';
    const cand = Array.from(firm.values()).filter((c) => c.hex.startsWith(hex) && (kind === 'src' || forwards(c) || !c.type));
    if (cand.length === 1) {
      const sure = kind === 'hop' && hex.length >= 4;
      return { id: 'k' + cand[0].hex, name: (sure ? '' : 'Probably ') + nameOf(cand[0]), c: cand[0], as: what + (sure ? '' : ' (tag ' + hex + ')') };
    }
    const why = cand.length ? 'fits ' + cand.length + ' nodes heard first-hand' : hex.length >= 4 ? 'no single known repeater in range fits' : 'too short to say which node';
    return { id: h.key, name: (kind === 'hop' ? 'Repeater tagged ' : 'Sender tagged ') + hex + ' (' + why + ')', as: what };
  }
  const label = { direct: 'Direct-route packets', unknown: 'Channel and other traffic', trace: 'Trace packets', bad: 'Unreadable packets' }[kind] || h.key;
  const as = { direct: 'The packet does not say who sent this hop', unknown: 'First-hand, but the packet does not name its sender' }[kind] || '';
  return { id: h.key, name: label, as, loose: true };
}
let heat = null, heatLib = null, statsBusy = false;
function loadHeatLib() {   // optional: without it the map still shows sized markers
  if (!heatLib) {
    heatLib = new Promise((resolve) => {
      const js = el('script'); js.src = 'https://unpkg.com/leaflet.heat@0.2.0/dist/leaflet-heat.js'; js.crossOrigin = '';
      js.integrity = 'sha256-65UqrlgGoRAnKfKRuriH3eeDrOhZgZo1SCenduc+SGo=';
      js.onload = () => resolve(true);
      js.onerror = () => resolve(false);
      document.head.append(js);
    });
  }
  return heatLib;
}
const REACH_MAX_KM = 250;   // beyond this a 'direct' reception is far likelier a mistaken match than real
function convexHull(points) {   // [lat, lon] pairs -> the ones on the outside, in order
  const p = Array.from(new Map(points.map((q) => [q[0] + ',' + q[1], q])).values()).sort((a, b) => a[1] - b[1] || a[0] - b[0]);
  if (p.length < 3) return p;
  const turn = (o, a, b) => (a[1] - o[1]) * (b[0] - o[0]) - (a[0] - o[0]) * (b[1] - o[1]);
  const half = (seq) => {
    const out = [];
    for (const q of seq) { while (out.length >= 2 && turn(out[out.length - 2], out[out.length - 1], q) <= 0) out.pop(); out.push(q); }
    return out.slice(0, -1);
  };
  return half(p).concat(half(p.slice().reverse()));
}
// Turn the outline into a rounded curve: push it out a little from its middle so the nodes sit
// inside it, then run a smooth closed curve (Catmull-Rom) through the corners.
function roundedRing(ring) {
  const n = ring.length;
  if (n < 3) return ring;
  const k = Math.cos(ring[0][0] * Math.PI / 180) || 1;   // a degree of longitude is shorter than one of latitude
  const cy = ring.reduce((a, q) => a + q[0], 0) / n, cx = ring.reduce((a, q) => a + q[1] * k, 0) / n;
  const P = ring.map((q) => [cy + (q[0] - cy) * 1.08, cx + (q[1] * k - cx) * 1.08]), out = [];
  for (let i = 0; i < n; i++) {
    const a = P[(i - 1 + n) % n], b = P[i], c = P[(i + 1) % n], d = P[(i + 2) % n];
    for (let step = 0; step < 16; step++) {
      const t = step / 16, t2 = t * t, t3 = t2 * t;
      const at = (j) => 0.5 * (2 * b[j] + (c[j] - a[j]) * t + (2 * a[j] - 5 * b[j] + 4 * c[j] - d[j]) * t2 + (3 * b[j] - a[j] - 3 * c[j] + d[j]) * t3);
      out.push([at(0), at(1) / k]);
    }
  }
  return out;
}
// placed: the nodes heard first-hand that have a position. Works out the outline and a sentence about it.
function reachOf(placed) {
  const me = state.self && hasPos(state.self) ? state.self : null;
  if (!me) return { ring: [], me: null, far: null, text: 'Give this node a position in Settings to have the reach of its radio estimated: distances are measured from it.' };
  const near = [], dropped = [];
  for (const r of placed) {
    const km = kmBetween(me, r.c);
    if (km > REACH_MAX_KM) dropped.push(r.name + ' (' + Math.round(km) + ' km)'); else near.push({ r, km });
  }
  const far = near.slice().sort((a, b) => b.km - a.km)[0] || null;
  const ring = convexHull(near.map((x) => [x.r.c.lat, x.r.c.lon]).concat([[me.lat, me.lon]]));
  let text = !far ? 'No node with a known position has been heard first-hand yet, so there is no reach to draw.'
    : 'Dashed line: the estimated reach of this radio, a rounded outline drawn round the outermost of the ' + near.length + (near.length === 1 ? ' node' : ' nodes') + ' it has heard first-hand. The farthest is ' + far.r.name + ', ' + Math.round(far.km) + ' km away'
      + (ring.length < 3 ? ' (too few places for an outline, so a circle of that radius is drawn).' : '.')
      + ' It shows where transmissions have been received from, not a guarantee of coverage in between, and it only grows as more nodes are heard and share their position.';
  if (dropped.length) text += ' Left out as too far to be a real first-hand reception, most likely a short path tag matched to the wrong repeater: ' + dropped.join(', ') + '.';
  return { ring, me: [me.lat, me.lon], far, text };
}
async function drawHeat(rows) {
  const placed = rows.filter((r) => r.c && hasPos(r.c));
  try { await loadLeaflet(); } catch (e) { $('heatmap').hidden = true; return; }
  const haveHeat = await loadHeatLib();
  if (state.sel !== 'v:stats') return;
  $('heatmap').hidden = false;
  if (!heat) {
    const m = L.map('heatmap').setView([20, 0], 2);
    baseTiles().addTo(m);
    heat = { map: m, layer: L.layerGroup().addTo(m), fitted: false };
  }
  heat.map.invalidateSize();
  heat.layer.clearLayers();
  const max = Math.max(1, ...placed.map((r) => r.n));
  if (haveHeat && L.heatLayer && placed.length) {
    // cool to hot: blue for a few packets, through green and yellow, to red for the most (the legend
    // under the map says so). Square-root scale so one busy repeater does not hide the rest.
    L.heatLayer(placed.map((r) => [r.c.lat, r.c.lon, Math.sqrt(r.n / max)]), {
      radius: 40, blur: 26, max: 1, minOpacity: 0.35,
      gradient: { 0.15: '#3b4cc0', 0.35: '#2bb3c0', 0.5: '#5ad45a', 0.68: '#f2e33b', 0.84: '#f59e2c', 1: '#d7301f' },
    }).addTo(heat.layer);
  }
  for (const r of placed) {
    const tip = el('span', null, r.name + ': ' + r.n.toLocaleString() + ' packets, SNR ' + (r.snr4 / 4 / r.n).toFixed(1) + ' dB');
    L.circleMarker([r.c.lat, r.c.lon], { radius: haveHeat ? 5 : 6 + 14 * Math.sqrt(r.n / max), className: 'mk mk-rep' }).bindTooltip(tip).addTo(heat.layer);
  }
  const pts = placed.map((r) => [r.c.lat, r.c.lon]);
  // Reach: a line round the outermost places this radio has heard a transmission from first-hand.
  const reach = reachOf(placed);
  if (reach.ring.length >= 3) L.polygon(roundedRing(reach.ring), { className: 'reach' }).addTo(heat.layer);
  else if (reach.me && reach.far) L.circle(reach.me, { radius: reach.far.km * 1000, className: 'reach' }).addTo(heat.layer);
  $('reachnote').textContent = reach.text;
  if (state.self && hasPos(state.self)) {
    L.circleMarker([state.self.lat, state.self.lon], { radius: 8, className: 'mk mk-self' }).bindTooltip(el('span', null, 'This node')).addTo(heat.layer);
    pts.push([state.self.lat, state.self.lon]);
  }
  heat.bounds = pts.length > 1 ? L.latLngBounds(pts).pad(0.2) : null;
  if (!heat.fitted && pts.length) {
    if (heat.bounds) heat.map.fitBounds(heat.bounds, { maxZoom: 13 }); else heat.map.setView(pts[0], 11);
    heat.fitted = true;
  }
}
async function showStats() {
  if (statsBusy) return;
  statsBusy = true;
  let st;
  try { st = await loadStats(); } catch (e) { $('statsnote').textContent = 'The statistics could not be loaded.'; statsBusy = false; return; }
  statsBusy = false;
  if (state.sel !== 'v:stats') return;
  const n = (v) => Math.round(v).toLocaleString(), pct = (v) => (st.air ? Math.round(v / st.air * 100) + '%' : '0%');
  const hoursUp = Math.max((nowSecs() - st.since) / 3600, 1 / 60);
  $('statsnote').textContent = 'Counting since ' + new Date(st.since * 1000).toLocaleString() + '. Counted by the node itself, so it includes the time this page was closed.';

  const tiles = $('tiles');
  tiles.textContent = '';
  const tile = (value, label) => { const t = el('div', 'tile'); t.append(el('b', null, value), el('span', null, label)); tiles.append(t); };
  tile(n(st.air), 'packets heard by the radio');
  tile(n(st.air / hoursUp), 'per hour, on average');
  tile(n(st.first) + ' · ' + pct(st.first), 'heard first-hand, no repeater in between');
  tile(st.air ? (st.snr4 / 4 / st.air).toFixed(1) + ' dB' : 'n/a', 'average SNR');
  tile(st.air ? Math.round(st.rssi / st.air) + ' dBm' : 'n/a', 'average RSSI');
  tile(n((st.routes[0] || 0) + (st.routes[1] || 0)) + ' / ' + n((st.routes[2] || 0) + (st.routes[3] || 0)), 'flood / direct-route packets');
  tile(st.bytes > 1e6 ? (st.bytes / 1e6).toFixed(1) + ' MB' : n(st.bytes / 1000) + ' kB', 'received over the air');
  tile(n(st.loop), 'from the repeater on this machine, left out of everything else here');
  const saved = Array.from(state.contacts.values()), savedReps = saved.filter((c) => c.type === 2).length;
  tile(n(savedReps) + ' / ' + n(saved.length), 'repeaters / all contacts saved on this node');

  // merge the ways one node was counted (its own adverts, and packets it passed on)
  const merged = new Map(), firm = firmlyHeard(st);
  for (const h of st.heard) {
    const r = resolveHeard(h, st, firm);
    if (!r) continue;
    const row = merged.get(r.id) || { n: 0, snr4: 0, rssi: 0, last: 0, as: new Set() };
    Object.assign(row, { name: row.name && !row.name.startsWith('Probably') ? row.name : r.name, c: r.c || row.c, loose: r.loose });
    row.n += h.n; row.snr4 += h.snr4; row.rssi += h.rssi; row.last = Math.max(row.last, h.last);
    if (r.as) row.as.add(r.as);
    merged.set(r.id, row);
  }
  const rows = Array.from(merged.values()).sort((a, b) => (a.loose ? 1 : 0) - (b.loose ? 1 : 0) || b.n - a.n);
  const body = $('heardrows');
  body.textContent = '';
  for (const r of rows) {
    const tr2 = el('tr', r.c && state.contacts.has(r.c.hex) ? 'link' : '');
    tr2.append(el('td', null, r.name), el('td', null, Array.from(r.as).join('; ')), el('td', 'num', n(r.n)),
      el('td', 'num', (r.snr4 / 4 / r.n).toFixed(1) + ' dB'), el('td', 'num', Math.round(r.rssi / r.n) + ' dBm'), el('td', null, ago(r.last)));
    if (r.c && state.contacts.has(r.c.hex)) tr2.onclick = () => openDetails(contactId(r.c));
    body.append(tr2);
  }
  if (!rows.length) { const tr2 = el('tr'), td = el('td', null, 'Nothing heard yet.'); td.colSpan = 6; tr2.append(td); body.append(tr2); }

  const placedN = rows.filter((r) => r.c && hasPos(r.c)).reduce((a, r) => a + r.n, 0);
  $('heatnote').textContent = n(placedN) + ' of the ' + n(st.air) + ' packets heard (' + pct(placedN) + ') were transmitted by a node this radio heard first-hand, whose identity is certain or near enough and whose position is known; only those are drawn. A packet relayed from far away counts for the last repeater that sent it, never for where it started. '
    + 'Colour runs from blue (few) through green and yellow to red (most). The rest came from nodes with no known position, carried a tag too short to say which node sent them, or did not say who transmitted them. Packets from the repeater on this machine are never included'
    + (st.cohost ? '.' : '; it has not been identified yet, which happens the first time it advertises.');
  drawHeat(rows);

  // packets per hour, one series: the title names it
  const cols = $('hours'), nowHour = Math.floor(nowSecs() / 3600), series = [];
  for (let h = nowHour - 23; h <= nowHour; h++) series.push([h, st.hours.get(h) || 0]);
  const top = Math.max(1, ...series.map((x) => x[1]));
  cols.textContent = '';
  for (const [h, v] of series) {
    const bar = el('i');
    bar.style.height = Math.max(1, v / top * 100) + '%';
    bar.title = new Date(h * 3600000).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' }) + ': ' + n(v) + ' packets';
    cols.append(bar);
  }
  const axis = $('hoursaxis'), hm = (h) => new Date(h * 3600000).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' });
  axis.textContent = '';
  axis.append(el('span', null, hm(nowHour - 23)), el('span', null, 'busiest hour: ' + n(top)), el('span', null, hm(nowHour) + ' (now)'));

  const types = $('types'), tmax = Math.max(1, ...st.types.map((t) => t[1]));
  types.textContent = '';
  for (const [type, v] of st.types.sort((a, b) => b[1] - a[1])) {
    const row = el('div'), bar = el('i');
    bar.style.width = (v / tmax * 100) + '%';
    row.title = (PKT_TYPES[type] || 'Type ' + type) + ': ' + n(v) + ' packets, ' + pct(v);
    row.append(el('span', null, PKT_TYPES[type] || 'Type ' + type), bar, el('span', null, n(v)));
    types.append(row);
  }
}
$('statsrefresh').onclick = showStats;
// the heat map can take over the whole Metrics view
$('heatfull').onclick = () => {
  const full = $('statsview').classList.toggle('heatfull');
  $('heatfull').textContent = full ? 'Back to metrics' : 'Full-page heat map';
  if (heat) { heat.map.invalidateSize(); if (heat.bounds) heat.map.fitBounds(heat.bounds, { maxZoom: 13 }); }
};
$('statsreset').onclick = async () => {
  if (!confirm('Start counting again from zero? The totals so far are discarded.')) return;
  try { await fetch(apiUrl('/api/stats'), { method: 'POST', body: 'reset' }); } catch (e) { }
  if (heat) heat.fitted = false;
  showStats();
};
setInterval(() => { if (state.sel === 'v:stats' && !document.hidden) showStats(); }, 30000);

// ---------------------------------------------------------------- sending

// A direct message is handed to the node, which sends it, waits for the confirmation, tries again
// along the stored route and then by flood, and records every step (a 0xF2 line each). Nothing here
// needs the page to stay open. A failed hand-over is shown on the message and not saved.
async function handOver(path, body, m) {
  try {
    const r = await fetch(apiUrl(path), { method: 'POST', body: JSON.stringify(body) });
    if (r.ok) return true;
    m.st = 'fail'; m.err = 'Not handed to the node: ' + r.status;
  } catch (e) {
    m.st = 'fail'; m.err = 'Not handed to the node: ' + ((e && e.message) || 'no connection');
  }
  renderMsgs(false);
  return false;
}

// A command to a repeater or sensor. There is no delivery receipt; the answer arrives as a message.
async function sendCli(c, m) {
  m.st = 'sending'; renderMsgs(false);
  try {
    const f = await cmd(new Writer().u8(CMD.SEND_TXT).u8(1).u8(0).u32(m.ts).bytes(c.key.slice(0, 6)).str(m.t).done());
    if (f[0] !== RESP.SENT) throw new Error('The node refused the command');
    m.st = 'chsent';
  } catch (e) {
    m.st = 'fail'; m.err = e.message;
  }
  persist(m); renderMsgs(false);
}
// A message to a channel or a contact is handed to the node (handOver): it sends it, listens for a
// repeater passing a channel message on and sends it again if none is heard, or waits for the
// confirmation of a direct one and tries again along the stored route and then by flood. Only commands
// to repeaters and sensors are still sent from here.
function dispatch(t, m) {
  sendCli(t.c, m);
}

function target(id) {
  if (!id) return null;
  if (id.startsWith('ch:')) { const ch = state.channels.find((x) => x.name && chanId(x) === id); return ch ? { ch } : null; }
  const c = state.contacts.get(id.slice(2));
  return c ? { c } : null;
}
function submit() {
  const text = $('text').value.trim();
  const t = target(state.sel);
  if (!text || !t || !state.online || enc.encode(text).length > MAX_TEXT_BYTES) return;
  const m = { d: 'o', t: text, ts: nowSecs(), attempt: 0, st: 'sending' };
  if (t.c && isManaged(t.c)) m.cli = 1;
  $('text').value = ''; onTextInput();
  if (!m.cli) {
    // the node delivers it: its first line replaces this one (ts, state) when it arrives
    m.id = newId(); m.ob = 1;
    addMsg(state.sel, m, true);
    handOver('/api/send', { id: m.id, c: m.cid, t: m.t }, m);
    return;
  }
  addMsg(state.sel, m);
  dispatch(t, m);
}
function retry(m) {
  const t = target(state.sel);
  if (!t) return;
  if (!m.cli) {
    // c and t as well, so that a message the node no longer holds (an old one, or one this page sent itself) is taken over
    m.st = 'sending'; delete m.err; delete m.quiet; delete m.rep; delete m.sends; m.ob = 1;
    renderMsgs(false);
    // a picture sent to a channel goes again as the same bytes; a direct one is an im3: text, which retries as a text
    handOver('/api/retry', m.dt === 288 && typeof m.data === 'string' ? { id: m.id, c: m.cid, dt: 288, data: m.data } : { id: m.id, c: m.cid, t: m.t }, m);
    return;
  }
  if (!state.online) return;
  m.attempt = 0; m.ts = nowSecs(); delete m.err; delete m.purged; delete m.flood; delete m.onRoute; delete m.floods; delete m.late;
  dispatch(t, m);
}
async function cancelMsg(m) {
  try { await fetch(apiUrl('/api/cancel'), { method: 'POST', body: JSON.stringify({ id: m.id }) }); } catch (e) { }   // its line comes back as 0xF2
}

// ---------------------------------------------------------------- MCOimg pictures
// MCOimg v3 (complete) and the raster-layer subset of v4: pictures sent as im3:/im4: texts and as 0x0120 channel data
// (MeshCore One, MCO Advanced). Self-contained: nothing outside this block is used except el() by mcoimgBody().
// A picture is { kind: 'picture', width, height, profile, pixels, transparent }; pixels are palette references
// (dynamic profiles: global512 indexes), -1 where nothing is drawn. Other kinds: 'unsupported', 'damaged', 'other'.
const MCOIMG_PALETTES = (() => {   // the Dart tables (mcoimg_palette.dart, mcoimg_dynamic_palettes.dart), as hex colours / base-36 index pairs
  const hx = (s) => { const t = []; for (let i = 0; i + 6 <= s.length; i += 6) t.push([parseInt(s.substr(i, 2), 16), parseInt(s.substr(i + 2, 2), 16), parseInt(s.substr(i + 4, 2), 16)]); return t; };
  const FIXED = {
    mono: 'ffffff000000',
    master4: 'ffffffc0c0c0565656000000',
    master8: 'ffffff8d8d8d000000fe2400f1d10047c0003d69ff7900ff',
    master16: 'ffffffa4a4a4000000d11e01620e01ff84007b4000f1d100907c0241b000286e007fdcff003aff0022966a00e32f0064',
    master32: 'ffffffb3b3b3666666000000ffb0a3ff5541fe2400620e01ffb363ff8400c566018e4900f5de5bf1d100b59d0278690295da7647c00028' +
      '6e001d4f00c4f1ff01c3ff038db8016d8f7596ff003aff022eca002296d7b2ffb287ff853dff2f0064',
    master64: 'ffffffd9d9d9b3b3b38a8b8a6f6f6f4f4f4f242424000000ffb0a3ff9a89ff5541fe2400d11e01911500620e01450a00ffb363ffa855ff' +
      '9333ff8400e47601c566018e49007b4000f7e572f5de5bf1d100dfc102cbb101b59d02907c02786902b7e69b95da766dcd4b47c00041b0' +
      '00369401286e001d4f00c4f1ffabe9ff7fdcff01c3ff00b6ee01aadf038db8016d8f91aaff7596ff3b64ff003aff0233e1022eca0128b0' +
      '002296d7b2ffb287ff9a65ff853dff7900ff6902dd5301af2f0064',
    grayscale8: 'ffffffdbdbdbb6b6b69191916d6d6d484848242424000000',
    grayscale16: 'ffffffeeeeeeddddddccccccbbbbbbaaaaaa999999888888777777666666555555444444333333222222111111000000',
    grayscale32: 'fffffff7f7f7efefefe6e6e6dededed6d6d6cececec5c5c5bdbdbdb5b5b5adadada5a5a59c9c9c9494948c8c8c8484847b7b7b7373736b' +
      '6b6b6363635a5a5a5252524a4a4a424242393939313131292929212121181818101010080808000000',
  };
  const GLOBAL = 'fffffff1d3b3d7ae83bb875d9b633e7c492d5e331f41211625110bd9d9d9ffede5ffe5d3ffd8c6f8ccbff4bfa5ebb88fe0a984d2977bb3' +
    'b3b3ffd6e0ffdcc8fff2b8cdeccfc9eef0ceddfae0d2f4eacfe38a8b8ae4e0aecac783aaa95f898b436d71345356293a3c1e2324166f6f' +
    '6ffff1b8ffe08af4c95dddaf37c493249d711874500f4930084f4f4fb9f3e882ddcf4ec3b527a4971684790e635c08443f032622242424' +
    'f4c0a8e79b7cd47657b9563e963d2d722b224f1c182b0e0d000000ffb0a3faf3e8efe3d2e2d1b9d3bfa2c2a987aa906f8d765c6f5c49ff' +
    '9a89ffe0c2f4c29fdfa57ec88962aa6b4982503a5b352a35201bff55418d8d8da4a4a4666666ff3f24fe3a1dfe3416fe2f0efe2907fe24' +
    '00f92300f42300ef2200ea2100e52101e02001db1f01d61f01d11e01ca1d01c31c01bc1b01b51a01ad1900a618009f1700981600911500' +
    '8c14008713008113007c12007711017210016c1001670f01620e015f0e015c0d01580d01550c01520c004f0b004b0b00480a00450a00ff' +
    'b363ffb261ffb160ffaf5effae5dffad5bffac5affaa58ffa957ffa855ffa651ffa34dffa14aff9f46ff9c42ff9a3eff983bff9537ff93' +
    '33ff912dff9028ff8e22ff8c1cff8b17ff8911ff870bff8606ff8400fc8200f98100f67f00f37e00f07c01ed7b01ea7901e77801e47601' +
    'e17401dd7201da7101d66f01d36d01cf6b01cc6a01c86801c56601bf6301b96001b35c01ad5901a65600a053009a4f00944c008e49008c' +
    '48008a47008846008645008344008143007f42007d41007b4000f7e572f7e46ff7e36df6e36af6e268f6e165f6e063f5e060f5df5ef5de' +
    '5bf5dd51f4db47f4da3df3d833f3d728f2d51ef2d414f1d20af1d100efcf00edcd00ebcc01e9ca01e7c801e5c601e3c502e1c302dfc102' +
    'ddbf02dbbd02d8bc02d6ba02d4b801d2b601cfb501cdb301cbb101c9af01c6ad01c4aa01c1a801bfa602bca402baa102b79f02b59d02b1' +
    '9902ad9602a99202a58e02a08b029c8702988302948002907c028d7a028b7802887602857402837102806f027d6d027b6b02786902b7e6' +
    '9bb3e597afe393ace28fa8e18ba4df86a0de829ddd7e99db7a95da7691d9718cd76c88d66883d4637fd35e7ad15976d05571ce506dcd4b' +
    '69cc4365ca3a60c9325cc72a58c62154c4194fc3114bc10847c00046be0046bc0045bb0044b90044b70043b50042b40042b20041b00040' +
    'ad003faa003da7003ca4003ba0013a9d01389a01379701369401349001338c013187013083012e7f002d7b002b76002a7200286e00276b' +
    '00266700246400236000225d002159001f56001e52001d4f00c4f1ffc1f0ffbeefffbceeffb9edffb6edffb3ecffb1ebffaeeaffabe9ff' +
    'a6e8ffa1e6ff9ce5ff97e3ff93e2ff8ee0ff89dfff84ddff7fdcff71d9ff63d6ff55d4ff47d1ff39ceff2bcbff1dc9ff0fc6ff01c3ff01' +
    'c2fd01c0fb01bff901bdf700bcf600baf400b9f200b7f000b6ee00b5ec00b3eb00b2e900b1e701afe601aee401ade201abe101aadf01a7' +
    'db01a4d602a0d2029dce029ac90297c50393c10390bc038db80389b30386af0282aa027fa6027ba102789d017498017194016d8f91aaff' +
    '8ea8ff8ba6ff88a3ff85a1ff819fff7e9dff7b9aff7898ff7596ff6f90ff688bff6285ff5b80ff557aff4e75ff486fff3d69ff3b64ff34' +
    '5fff2e5bff2756ff2151ff1a4dff1448ff0d43ff073fff003aff0039fc0038f80138f50137f20136ee0135eb0235e80234e40233e10232' +
    'de0232dc0231d90231d70230d40230d2022fcf022fcd022eca022dc7022dc4022cc1022bbe012bbc012ab90129b60129b30128b00127ad' +
    '0127aa0126a70125a40025a200249f00239c002399002296d7b2ffd3adffcfa8ffcba4ffc79fffc29affbe95ffba91ffb68cffb287ffaf' +
    '83ffad7fffaa7cffa778ffa574ffa270ff9f6dff9d69ff9a65ff9861ff955cff9358ff9153ff8e4fff8c4aff8a46ff8741ff853dff8436' +
    'ff822fff8129ff8022ff7e1bff7d14ff7c0eff7a07ff7900ff7700fb7500f77401f47201f07001ec6e01e86d02e56a00e36902dd6702d8' +
    '6402d36202ce5f02c95d01c35a01be5801b95501b45301af4f01a74b019e47019643018e3f00853b007d37007533006c2f0064';
  const DYN = {
    dynamicGlobal8: '002b1r2j5u7vb5dg',
    dynamicGlobal16: '002c1r2s3a4b5b5u6u848m9ebfcfdoe7',
    dynamicGlobal32: '000i2d1r1s2a2j3a3k4b4t525l5u6l737d7v8m8v8w9naeanaxbfbxcfcgcpd7e7',
    dynamicGlobal64: '00090i0r10191i1r1s212a2j2s313a3j3k3t424b4k4t525b5c5l5u636c6l6u73747d7m7v848d8m8v8w959e9n9wa5aeanaoaxb6bfbobxc6' +
      'cfcgcpcyd7dgdpdye7',
    dynamicGlobal128: '00090i0r10191i1r1s212a2j2s313a3j3k3t424b4k4t525b5c5l5u636c6l6u73747d7m7v848d8m8v8w959e9n9wa5aeanaoaxb6bfbobxc6' +
      'cfcgcpcyd7dgdpdye701020304050607080a0b0c0d0e0f0g0h0j0k0l0m0n0o0p0q0s0t0u0v0w0x0y0z11121314151617181a1b1c1d1e1f' +
      '1g1h1j1k1l1m1n1o1p1q1t1u1v1w1x1y1z20',
    dynamicGlobal256: '00090i0r10191i1r1s212a2j2s313a3j3k3t424b4k4t525b5c5l5u636c6l6u73747d7m7v848d8m8v8w959e9n9wa5aeanaoaxb6bfbobxc6' +
      'cfcgcpcyd7dgdpdye701020304050607080a0b0c0d0e0f0g0h0j0k0l0m0n0o0p0q0s0t0u0v0w0x0y0z11121314151617181a1b1c1d1e1f' +
      '1g1h1j1k1l1m1n1o1p1q1t1u1v1w1x1y1z2022232425262728292b2c2d2e2f2g2h2i2k2l2m2n2o2p2q2r2t2u2v2w2x2y2z303233343536' +
      '3738393b3c3d3e3f3g3h3i3l3m3n3o3p3q3r3s3u3v3w3x3y3z4041434445464748494a4c4d4e4f4g4h4i4j4l4m4n4o4p4q4r4s4u4v4w4x' +
      '4y4z5051535455565758595a5d5e5f5g5h5i5j5k5m5n5o5p5q5r5s5t5v5w5x5y5z606162',
  };
  const dynamicIndices = {};
  for (const n of Object.keys(DYN)) { dynamicIndices[n] = []; for (let i = 0; i < DYN[n].length; i += 2) dynamicIndices[n].push(parseInt(DYN[n].substr(i, 2), 36)); }
  dynamicIndices.dynamicGlobal512 = Array.from({ length: 512 }, (_, i) => i);   // the identity
  const fixed = {};
  for (const n of Object.keys(FIXED)) fixed[n] = hx(FIXED[n]);
  return { profiles: ['mono',  'master4',  'master8',  'master16',  'master32',  'master64',  'grayscale16',  'grayscale32',  'grayscale8',  'dynamicGlobal8',  'dynamicGlobal16',  'dynamicGlobal32',  'dynamicGlobal64',  'dynamicGlobal128',  'dynamicGlobal256',  'dynamicGlobal512'], fixed, global512: hx(GLOBAL), dynamicIndices };
})();

// Everything below reads untrusted bytes: nothing here throws out of a public mcoimg* function, and every loop or
// allocation driven by a decoded number is bounded first (by the 256x256 limit, the bits left, or the pixels left).
class McoErr { constructor(why, unsup) { this.why = why; this.unsup = !!unsup; } }
const mcoBad = (why) => { throw new McoErr(why, false); };
const mcoBl = (n) => (n > 0 ? 32 - Math.clz32(n) : 0);   // bitLength, for n < 2^32
const MCO_MAX_BYTES = 65536;
const MCO_SIZE = MCOIMG_PALETTES.profiles.map((n, i) => (i < 9 ? MCOIMG_PALETTES.fixed[n].length : MCOIMG_PALETTES.dynamicIndices[n].length));
// block algorithms: 0 rawGlobal 1 rawLocal 2 compactRle 3 compactSparse 4 biColorMask 5 rowRepeat 6 lzPixels 7 quadtree
// 8 bitplanes 9 adaptiveBitplanes 10 directBitplanes 11 compactRowDelta 12 directRowDelta 13 rowDelta 14 varUintRle 15 varUintSparse
const mcoCompactHdr = (a) => a === 0 || a === 1 || a === 4;   // rawGlobal, rawLocal, biColorMask: no scan field
const mcoHasBg = (a) => a === 3 || a === 4 || a === 15;       // sparse and mask algorithms: a background reference

class McoBits {   // LSB-first at the current bit position
  constructor(d, at) { this.d = d; this.p = at * 8; this.end = d.length * 8; }
  read(n) {
    if (n <= 0) return 0;
    if (this.p + n > this.end) mcoBad('truncated');
    let v = 0, got = 0, p = this.p;
    while (got < n) {
      const off = p & 7, take = Math.min(8 - off, n - got);
      v += ((this.d[p >> 3] >> off) & ((1 << take) - 1)) * 2 ** got;
      p += take; got += take;
    }
    this.p = p;
    return v;
  }
  varuint() { let v = 0; for (let i = 0; i < 5; i++) { const b = this.read(8); v += (b & 127) * 2 ** (7 * i); if (!(b & 128)) return v; } return mcoBad('varuint longer than 5 bytes'); }
  compact() {   // after the prefix 1,1,1 the varuint IS the value (the Dart reader does not insist on 276 or more)
    if (!this.read(1)) return this.read(2);
    if (!this.read(1)) return 4 + this.read(4);
    if (!this.read(1)) return 20 + this.read(8);
    return this.varuint();
  }
  range(max) { if (max < 0) mcoBad('no room'); const v = max <= 7 ? this.read(mcoBl(max)) : this.compact(); if (v > max) mcoBad('over its maximum'); return v; }
  bounded(max) {
    if (max < 0) mcoBad('no room');
    let v;
    if (max <= 7) v = this.read(mcoBl(max));
    else if (!this.read(1)) v = this.read(2);
    else if (!this.read(1)) v = 4 + this.read(4);
    else if (!this.read(1)) v = 20 + this.read(8);
    else { if (max < 276) mcoBad('escape with a small maximum'); v = 276 + this.read(mcoBl(max - 276)); }
    if (v > max) mcoBad('over its maximum');
    return v;
  }
  finish() {   // zero padding to the byte boundary and nothing after it
    while (this.p & 7) if (this.read(1)) mcoBad('padding bit set');
    if (this.p !== this.end) mcoBad('trailing bytes');
  }
  v4varuint() {   // byte-sized groups at the current bit position, shortest form
    let v = 0;
    for (let i = 0; i < 5; i++) { const b = this.read(8); if (i && !b) mcoBad('leading zero group'); v += (b & 127) * 2 ** (7 * i); if (!(b & 128)) return v; }
    return mcoBad('varUint7 longer than 5 bytes');
  }
  v4compact() {
    if (!this.read(1)) return this.read(2);
    if (!this.read(1)) return 4 + this.read(4);
    if (!this.read(1)) return 20 + this.read(8);
    const v = this.v4varuint();
    if (v <= 275) mcoBad('non-canonical bitCompactUint');
    return v;
  }
}

function mcoDims(r) {
  const mode = r.read(2);
  let w, h;
  if (mode === 0) { w = h = r.read(6) + 1; return [w, h]; }
  if (mode === 1) { w = r.read(5) + 1; h = r.read(5) + 1; if (w === h) mcoBad('dimensions'); return [w, h]; }
  if (mode === 2) { w = r.read(6) + 1; h = r.read(6) + 1; if (w === h || (w <= 32 && h <= 32)) mcoBad('dimensions'); return [w, h]; }
  if (!r.read(1)) { w = h = r.read(8) + 1; if (w <= 64) mcoBad('dimensions'); return [w, h]; }
  w = r.read(8) + 1; h = r.read(8) + 1;
  if (w === h || (w <= 64 && h <= 64)) mcoBad('dimensions');
  return [w, h];
}

// the pixel order of a scan (0 h, 1 v, 2 snake rows, 3 snake columns) back to row-major
function mcoPlace(seq, w, h, scan) {
  if (!scan) return seq;
  const out = new Array(w * h);
  let k = 0;
  if (scan & 1) { for (let x = 0; x < w; x++) for (let j = 0; j < h; j++) out[((scan === 3 && (x & 1)) ? h - 1 - j : j) * w + x] = seq[k++]; }
  else { for (let y = 0; y < h; y++) for (let j = 0; j < w; j++) out[y * w + ((y & 1) ? w - 1 - j : j)] = seq[k++]; }
  return out;
}

// one RLE-style bit plane: a starting bit, then alternating runs; next() reads one run length given the pixels left
function mcoRuns(r, n, next) {
  let b = r.read(1), pos = 0;
  const bits = new Uint8Array(n);
  while (pos < n) {
    const k = next(n - pos);
    if (k < 1 || k > n - pos) mcoBad('run past the block');
    if (b) bits.fill(1, pos, pos + k);
    pos += k; b ^= 1;
  }
  return bits;
}
function mcoShortRun(r, rem) {
  let k;
  if (!r.read(1)) k = 1; else if (!r.read(1)) k = 2; else if (!r.read(1)) k = 3; else k = r.range(rem - 4) + 4;
  if (k > rem) mcoBad('run past the block');
  return k;
}
// planes of n values of nbits bits each (adaptiveBitplanes and directBitplanes)
function mcoPlanes(r, n, nbits) {
  const vals = new Array(n).fill(0);
  for (let plane = 0; plane < nbits; plane++) {
    let bits;
    if (!r.read(1)) { bits = new Uint8Array(n); for (let i = 0; i < n; i++) bits[i] = r.read(1); }
    else if (!r.read(1)) bits = mcoRuns(r, n, (rem) => r.range(rem - 1) + 1);
    else if (!r.read(1)) bits = mcoRuns(r, n, (rem) => mcoShortRun(r, rem));
    else {
      const m = r.read(2);   // 0 all zero, 1 all one, 2 mostly zero with ones listed, 3 mostly one with zeros listed
      bits = new Uint8Array(n).fill(m & 1);
      if (m >= 2) {
        const count = r.range(n - 1) + 1;
        let prev = -1;
        for (let i = 0; i < count; i++) { prev += r.range(n - prev - (count - i - 1) - 2) + 1; bits[prev] = m === 2 ? 1 : 0; }
      }
    }
    for (let i = 0; i < n; i++) vals[i] += bits[i] * 2 ** plane;
  }
  return vals;
}
const mcoPredictor = (r) => (r.read(1) ? (r.read(1) ? 2 : 1) : 0);   // 0 same, 1 from the left, 2 from the right
function mcoPredict(prev, pr) {
  const L = prev.length;
  return pr === 0 ? prev.slice() : prev.map((_, x) => prev[pr === 1 ? (x + L - 1) % L : (x + 1) % L]);
}
const mcoRow = (r, L, vb) => { const row = new Array(L); for (let x = 0; x < L; x++) row[x] = r.read(vb); return row; };
// rowDelta: rows of L values, R rows. Row 0 may be predicted from a virtual row of zeros.
function mcoRowDelta(r, L, R, vb) {
  const virt = r.read(1), shift = r.read(1), rows = [], xb = mcoBl(L - 1);
  if (!virt) rows.push(mcoRow(r, L, vb));
  while (rows.length < R) {
    const first = !rows.length, prev = first ? new Array(L).fill(0) : rows[rows.length - 1];
    const pred = () => { const pr = shift ? mcoPredictor(r) : 0; if (pr && first) mcoBad('shifted predictor on the virtual row'); return pr; };
    const op = r.read(2);
    if (op === 0) rows.push(mcoRow(r, L, vb));
    else if (op === 1) rows.push(prev.slice());
    else if (op === 2) {
      const row = mcoPredict(prev, pred()), count = r.read(mcoBl(L));
      if (count > L) mcoBad('change count');
      let last = -1;
      for (let i = 0; i < count; i++) { const x = r.read(xb); if (x <= last || x >= L) mcoBad('change position'); last = x; row[x] = r.read(vb); }
      rows.push(row);
    } else {
      const ext = r.read(2);
      if (ext === 3) {
        if (R - rows.length < 2) mcoBad('repeat run');
        const k = r.range(R - rows.length - 2) + 2;
        for (let i = 0; i < k; i++) rows.push(prev.slice());
      } else {
        const row = mcoPredict(prev, pred());
        if (ext === 1) {
          const segs = r.read(xb) + 1;
          let end = 0;
          for (let i = 0; i < segs; i++) {
            const s = r.read(xb), k = r.read(xb) + 1;
            if (s < end || s + k > L) mcoBad('segment');
            for (let x = s; x < s + k; x++) row[x] = r.read(vb);
            end = s + k;
          }
        } else {
          const xs = [];
          for (let x = 0; x < L; x++) if (r.read(1)) xs.push(x);
          if (!xs.length) mcoBad('empty mask');
          if (ext === 0) for (const x of xs) row[x] = r.read(vb);
          else { const v = r.read(vb); for (const x of xs) row[x] = v; }
        }
        rows.push(row);
      }
    }
  }
  return [].concat(...rows);
}
// compactRowDelta; directGray: the values are grayscale levels that may be coded as a residual against the prediction
function mcoCompactRowDelta(r, L, R, vb, nvals, directGray) {
  const rows = [];
  if (!r.read(1)) rows.push(mcoRow(r, L, vb));
  while (rows.length < R) {
    const first = !rows.length, prev = first ? new Array(L).fill(0) : rows[rows.length - 1];
    const op = r.read(3);
    if (op === 0) { rows.push(prev.slice()); continue; }
    if (op === 1) { rows.push(mcoRow(r, L, vb)); continue; }
    if (op === 6) { const k = r.range(R - rows.length - 2) + 2; for (let i = 0; i < k; i++) rows.push(prev.slice()); continue; }
    const pr = mcoPredictor(r);
    if (pr && first) mcoBad('shifted predictor on the virtual row');
    const row = mcoPredict(prev, pr);
    if (op === 7) { rows.push(row); continue; }
    const resid = directGray ? r.read(1) : 0;
    const delta = () => { const code = r.compact() + 1; return code & 1 ? (code + 1) / 2 : -(code / 2); };
    const val = (x) => { const v = resid ? row[x] + delta() : r.read(vb); if (v < 0 || v >= nvals) mcoBad('value outside the palette'); return v; };
    const gaps = () => {   // changed positions, as gaps
      const count = r.range(L - 1) + 1, xs = [];
      let px = -1;
      for (let i = 0; i < count; i++) { px += 1 + r.range(L - px - (count - i - 1) - 2); xs.push(px); }
      return xs;
    };
    let xs = [];
    if (op === 2 || op === 3) xs = gaps();
    else if (op === 4) {
      const count = r.range(L - 1) + 1;
      let end = 0;
      for (let i = 0; i < count; i++) {
        const rem = count - i - 1, s = end + r.range(L - end - rem - 1), k = r.range(L - s - rem - 1) + 1;
        for (let x = s; x < s + k; x++) xs.push(x);
        end = s + k;
      }
    } else {
      const s = r.range(L - 1), span = r.range(L - s - 1) + 1;
      for (let i = 0; i < span; i++) if (r.read(1)) xs.push(s + i);
      if (!xs.length) mcoBad('empty mask');
    }
    if (op === 3) { const v = val(xs[0]); for (const x of xs) row[x] = v; }   // one value (or residual) for every listed position
    else { const vs = xs.map(val); xs.forEach((x, i) => { row[x] = vs[i]; }); }   // all positions are read first, then the values
    rows.push(row);
  }
  return [].concat(...rows);
}

// One v3 picture from a body (the packet nonce first). Throws McoErr; mcoimgDecodeV3 turns that into a result.
function mcoV3(body) {
  if (body.length < 4 || body.length > MCO_MAX_BYTES) mcoBad('size');
  const r = new McoBits(body, 1), hdr = r.read(8), prof = hdr & 15, scan = (hdr >> 4) & 3, iw = (hdr >> 6) & 1;
  const [W, H] = mcoDims(r);
  const cc = r.read(8), cont = cc >> 5, ctx = cc & 31;
  const N = MCO_SIZE[prof], gb = mcoBl(N - 1), dyn = prof >= 9, gray = prof >= 6 && prof <= 8;
  const idx = dyn ? MCOIMG_PALETTES.dynamicIndices[MCOIMG_PALETTES.profiles[prof]] : null;
  const out = (v) => (dyn ? idx[v] : v);
  const ref = () => r.read(gb);   // a profile reference: always below N, the sizes being powers of two
  const lidx = (p, lb) => { const v = r.read(lb); if (v >= p.length) mcoBad('palette index'); return p[v]; };
  const lcheck = (p, vals) => vals.map((v) => { if (v >= p.length) mcoBad('palette index'); return p[v]; });
  const algoOf = (a) => { if (a > 15) mcoBad('algorithm'); return a; };

  const descLen = () => {
    if (N <= 64) return r.read(gb) + 1;
    if (!r.read(1)) return r.read(6) + 1;
    if (!r.read(1)) return r.read(6) + 65;
    if (N <= 128) mcoBad('length prefix');
    const n = r.read(mcoBl(N - 129)) + 129;
    if (n > N) mcoBad('palette longer than the profile');
    return n;
  };
  const palette = () => {   // a local palette: profile references
    let desc = -1, n = 0, pal = [];
    if (N <= 64) { if (!r.read(1)) n = r.read(gb) + 1; else desc = r.read(2); }
    else if (!r.read(1)) n = r.read(6) + 1;
    else if (!r.read(1)) n = r.read(6) + 65;
    else if (!r.read(1)) n = r.read(8) + 129;
    else if (!r.read(1)) n = r.read(7) + 385;
    else desc = r.read(2);
    if (desc < 0) {
      if (n > N) mcoBad('palette longer than the profile');
      for (let i = 0; i < n; i++) pal.push(ref());
    } else if (desc === 0) { for (let i = 0; i < N; i++) if (r.read(1)) pal.push(i); }
    else if (desc === 1) {
      n = descLen();
      pal.push(ref());
      for (let i = 1; i < n; i++) { const v = pal[i - 1] + r.compact() + 1; if (v >= N) mcoBad('colour outside the profile'); pal.push(v); }
    } else if (desc === 2) {
      const runs = r.range(N - 1) + 1;
      for (let i = 0; i < runs; i++) {
        const start = ref(), len = r.compact() + 1;
        if (start + len > N || (pal.length && start <= pal[pal.length - 1])) mcoBad('colour run');
        for (let x = start; x < start + len; x++) pal.push(x);
      }
    } else {
      if (prof !== 15) mcoBad('banked palette outside dynamicGlobal512');
      if (!r.read(1)) {   // bank bitmaps
        const mask = r.read(8);
        for (let bank = 0; bank < 8; bank++) {
          if (!((mask >> bank) & 1)) continue;
          const before = pal.length;
          for (let i = 0; i < 64; i++) if (r.read(1)) pal.push(bank * 64 + i);
          if (pal.length === before) mcoBad('an empty bank');
        }
      } else {   // ordered, one bank or several
        n = descLen();
        if (!r.read(1)) {
          if (n > 64) mcoBad('one bank holds 64');
          const bank = r.read(3);
          for (let i = 0; i < n; i++) pal.push(bank * 64 + r.read(6));
        } else {
          const mask = r.read(8), banks = [];
          for (let b = 0; b < 8; b++) if ((mask >> b) & 1) banks.push(b);
          if (banks.length < 2 || n > banks.length * 64) mcoBad('banks');
          const bits = mcoBl(banks.length - 1), used = new Set();
          for (let i = 0; i < n; i++) {
            const bi = r.read(bits);
            if (bi >= banks.length) mcoBad('bank index');
            used.add(bi);
            pal.push(banks[bi] * 64 + r.read(6));
          }
          if (used.size !== banks.length) mcoBad('a bank is unused');
        }
      }
    }
    if (!pal.length || new Set(pal).size !== pal.length) mcoBad('palette');
    return pal;
  };

  // a block of w x h pixels in row-major order, as profile references. bg: the background (-1: read its own, when the
  // algorithm has one); shared: a palette shared by the regions.
  const block = (algo, w, h, bscan, bg, shared) => {
    const n = w * h, L = bscan & 1 ? h : w;
    algoOf(algo);
    if (mcoHasBg(algo) && bg < 0) bg = iw ? 0 : ref();
    if ((algo === 10 || algo === 12) && !(gray || dyn)) mcoBad('direct algorithm for this profile');
    if (algo === 7 && bscan) mcoBad('quadtree needs the horizontal scan');
    if (shared && (algo === 0 || algo === 10 || algo === 12)) mcoBad('algorithm without a palette in a shared-palette region');
    if (algo === 0) return mcoPlace(Array.from({ length: n }, ref), w, h, bscan);
    if (algo === 10) { const v = mcoPlanes(r, n, gb); return mcoPlace(v, w, h, bscan); }
    if (algo === 12) return mcoPlace(mcoCompactRowDelta(r, L, n / L, gb, N, gray), w, h, bscan);
    if (algo === 4) {
      let fg;
      if (shared) { fg = shared[r.read(mcoBl(shared.length - 1))]; if (fg === undefined || fg === bg) mcoBad('foreground'); } else fg = ref();
      const seq = new Array(n);
      for (let i = 0; i < n; i++) seq[i] = r.read(1) ? fg : bg;
      return mcoPlace(seq, w, h, bscan);
    }
    const p = shared || palette(), lb = mcoBl(p.length - 1);
    if (algo === 3 || algo === 15) {
      if (!shared && p.includes(bg)) mcoBad('background in the sparse palette');
      const seq = new Array(n).fill(bg), seg = () => { const c = lidx(p, lb); if (shared && c === bg) mcoBad('background colour in a segment'); return c; };
      let pos = 0;
      if (algo === 3) {
        const count = r.bounded(n - 1) + 1;
        for (let i = 0; i < count; i++) {
          if (pos >= n) mcoBad('segment past the block');
          pos += r.bounded(n - pos - 1);
          const c = seg(), len = r.bounded(n - pos - 1) + 1;
          seq.fill(c, pos, pos + len);
          pos += len;
        }
      } else {
        const count = r.varuint();
        if (count < 1 || count > n) mcoBad('segment count');
        for (let i = 0; i < count; i++) {
          const skip = r.varuint();
          if (skip > n - pos) mcoBad('skip');
          pos += skip;
          if (pos >= n) mcoBad('segment past the block');
          const c = seg(), len = r.varuint();
          if (len < 1 || pos + len > n) mcoBad('segment length');
          seq.fill(c, pos, pos + len);
          pos += len;
        }
      }
      return mcoPlace(seq, w, h, bscan);
    }
    if (algo === 7) {
      const res = new Array(n).fill(p[0]);
      const node = (x, y, ww, hh) => {
        if (r.read(1)) { const c = lidx(p, lb); for (let yy = y; yy < y + hh; yy++) res.fill(c, yy * w + x, yy * w + x + ww); return; }
        if (ww === 1 && hh === 1) mcoBad('split of one pixel');
        const lw = ww === 1 ? 1 : ww >> 1, th = hh === 1 ? 1 : hh >> 1;
        if (ww === 1) { node(x, y, 1, th); node(x, y + th, 1, hh - th); }
        else if (hh === 1) { node(x, y, lw, 1); node(x + lw, y, ww - lw, 1); }
        else { node(x, y, lw, th); node(x + lw, y, ww - lw, th); node(x, y + th, lw, hh - th); node(x + lw, y + th, ww - lw, hh - th); }
      };
      node(0, 0, w, h);
      return res;
    }
    let seq;
    if (algo === 1) { seq = new Array(n); for (let i = 0; i < n; i++) seq[i] = lidx(p, lb); }
    else if (algo === 2 || algo === 14) {
      seq = [];
      while (seq.length < n) {
        const c = lidx(p, lb), run = algo === 2 ? r.bounded(n - seq.length - 1) + 1 : r.varuint();
        if (run < 1 || run > n - seq.length) mcoBad('run past the block');
        for (let i = 0; i < run; i++) seq.push(c);
      }
    } else if (algo === 6) {
      seq = [];
      while (seq.length < n) {
        if (!r.read(1)) { const k = r.range(n - seq.length - 1) + 1; for (let i = 0; i < k; i++) seq.push(lidx(p, lb)); }
        else {
          const dist = r.range(seq.length - 1) + 1, k = r.range(n - seq.length - 3) + 3;
          for (let i = 0; i < k; i++) seq.push(seq[seq.length - dist]);
        }
      }
    } else if (algo === 8) {
      const v = new Array(n).fill(0);
      for (let plane = 0; plane < lb; plane++) {
        const bits = r.read(1) ? mcoRuns(r, n, (rem) => r.range(rem - 1) + 1) : Uint8Array.from({ length: n }, () => r.read(1));
        for (let i = 0; i < n; i++) v[i] += bits[i] * 2 ** plane;
      }
      seq = lcheck(p, v);
    } else if (algo === 9) seq = lcheck(p, mcoPlanes(r, n, lb));
    else if (algo === 5) {
      seq = [];
      for (let x = 0; x < L; x++) seq.push(lidx(p, lb));
      for (let row = 1; row < n / L; row++) {
        if (r.read(1)) for (let x = 0; x < L; x++) seq.push(seq[seq.length - L]);
        else for (let x = 0; x < L; x++) seq.push(lidx(p, lb));
      }
    } else if (algo === 13) seq = lcheck(p, mcoRowDelta(r, L, n / L, lb));
    else seq = lcheck(p, mcoCompactRowDelta(r, L, n / L, lb, p.length, false));
    return mcoPlace(seq, w, h, bscan);
  };

  const geom = (compact) => {   // x, y, w, h of a rectangle inside the image
    const xb = compact ? mcoBl(W - 1) : 8, yb = compact ? mcoBl(H - 1) : 8;
    const x = r.read(xb), y = r.read(yb);
    if (x >= W || y >= H) mcoBad('rectangle origin');
    const w = r.read(compact ? mcoBl(W - x - 1) : 8) + 1, h = r.read(compact ? mcoBl(H - y - 1) : 8) + 1;
    if (x + w > W || y + h > H) mcoBad('rectangle outside the image');
    return [x, y, w, h];
  };
  const paint = (img, x, y, w, h, vals) => { for (let yy = 0; yy < h; yy++) for (let xx = 0; xx < w; xx++) img[(y + yy) * W + x + xx] = vals[yy * w + xx]; };

  // container checks (the Dart decoder's)
  if (cont <= 3) {
    algoOf(ctx);
    if (cont === 0 && mcoCompactHdr(ctx)) mcoBad('a compact-header algorithm needs compactBlock');
    if (cont === 1 && !mcoCompactHdr(ctx)) mcoBad('compactBlock with another algorithm');
    if (cont === 3 && mcoCompactHdr(ctx) && scan) mcoBad('compactBoundsBlock needs the horizontal scan');
    if (ctx === 7 && scan) mcoBad('quadtree needs the horizontal scan');
    if (iw && cont <= 1 && !mcoHasBg(ctx)) mcoBad('implicit white without a background');
  }
  if ((cont === 1 || cont >= 4) && scan) mcoBad('this container needs the horizontal scan');
  const transparent = (hdr & 128) ? out(ref()) : null;
  let img;
  if (cont <= 1) img = block(ctx, W, H, cont ? 0 : scan, -1, null);
  else if (cont <= 3) {
    const bg = iw ? 0 : ref(), [x, y, w, h] = geom(cont === 3);
    img = new Array(W * H).fill(bg);
    paint(img, x, y, w, h, block(ctx, w, h, scan, bg, null));
  } else if (cont === 4 || cont === 5) {
    const bg = iw ? 0 : ref();
    let common = 0, delta = 0, hasShared = 0, hybrid = false, calgo = 0, cscan = 0, shared = null, prev = null;
    if (cont === 5) {
      common = r.read(1); delta = r.read(1); hasShared = r.read(1);
      if (common) {
        calgo = r.read(5);
        if (calgo === 31) { hybrid = true; calgo = r.read(5); }
        algoOf(calgo);
        cscan = mcoCompactHdr(calgo) ? 0 : r.read(2);
      }
      if (hasShared) shared = palette();
    }
    img = new Array(W * H).fill(bg);
    for (let i = 0; i < ctx + 1; i++) {
      let x, y, w, h;
      if (delta && i > 0) {
        const sg = () => { const e = r.compact(); return e & 1 ? -(e + 1) / 2 : e / 2; };
        x = prev[0] + sg(); y = prev[1] + sg(); w = prev[2] + sg(); h = prev[3] + sg();
        if (x < 0 || y < 0 || w < 1 || h < 1 || x + w > W || y + h > H) mcoBad('delta rectangle outside the image');
      } else [x, y, w, h] = geom(cont === 5);
      prev = [x, y, w, h];
      let algo = calgo, rscan = cscan;
      if (!common || (hybrid && r.read(1))) { algo = algoOf(r.read(5)); rscan = mcoCompactHdr(algo) ? 0 : r.read(2); }
      paint(img, x, y, w, h, block(algo, w, h, rscan, bg, shared));
    }
  } else if (cont === 6) {
    let c;
    if (iw) { if (ctx) mcoBad('context bits with implicit white'); c = 0; }
    else { c = ctx; if (gb > 5) c += r.read(gb - 5) * 32; if (c >= N) mcoBad('colour outside the profile'); }
    img = new Array(W * H).fill(c);
  } else {
    const bg = iw ? 0 : ref(), pal = palette(), lb = mcoBl(pal.length - 1), count = ctx + 32 * r.read(1) + 1;
    img = new Array(W * H).fill(bg);
    for (let i = 0; i < count; i++) {
      const [x, y, w, h] = geom(true), c = lidx(pal, lb);
      paint(img, x, y, w, h, new Array(w * h).fill(c));
    }
  }
  r.finish();
  return { kind: 'picture', width: W, height: H, profile: MCOIMG_PALETTES.profiles[prof], pixels: Int16Array.from(dyn ? img.map(out) : img), transparent };
}

// ---- v4: the raster-layer subset (mode 1, RASTER_LAYER only, then the transport tail). Throws McoErr; unsup = a format we cannot show.
const mcoMargin = (size) => Math.min(16, Math.max(1, Math.ceil(size / 8)));
const mcoCoordBits = (size) => Math.max(1, mcoBl(size + 2 * mcoMargin(size) - 1));
function mcoV4(body) {
  if (body.length < 2 || body.length > MCO_MAX_BYTES) mcoBad('size');
  const r = new McoBits(body, 1);
  if (r.read(2) !== 1) throw new McoErr('vector or reserved mode', true);
  const prof = r.read(4), [W, H] = mcoDims(r), N = MCO_SIZE[prof], dyn = prof >= 9;
  const idx = dyn ? MCOIMG_PALETTES.dynamicIndices[MCOIMG_PALETTES.profiles[prof]] : null;
  let bg = 0;   // the profile white
  if (r.read(1)) {
    if (r.read(1)) { const v = r.read(Math.max(1, mcoBl(N - 1))); if (v >= N) mcoBad('colour outside the profile'); bg = dyn ? idx[v] : v; } else bg = -1;
  }
  const img = new Int16Array(W * H).fill(bg);
  let layers = 0;
  for (;;) {
    const op = r.read(4);
    if (!op) break;
    if (op !== 15) throw new McoErr('vector opcode', true);
    const ext = r.read(4);
    if (ext !== 14) throw new McoErr('extended opcode', true);
    const xs = r.read(mcoCoordBits(W)), ys = r.read(mcoCoordBits(H));
    if (xs >= W + 2 * mcoMargin(W) || ys >= H + 2 * mcoMargin(H)) mcoBad('spare coordinate code');
    const ox = xs - mcoMargin(W), oy = ys - mcoMargin(H), high = r.read(4), n = r.v4compact();
    if (n < 2) mcoBad('raster payload shorter than 2 bytes');
    if (r.p + 8 * n > r.end) mcoBad('truncated');
    const lay = new Uint8Array(n + 2);
    lay[1] = (high << 4) | prof;
    for (let i = 0; i < n; i++) lay[i + 2] = r.read(8);
    const pic = mcoV3(lay);
    if (pic.profile !== MCOIMG_PALETTES.profiles[prof]) mcoBad('layer profile differs');
    layers++;
    for (let y = 0; y < pic.height; y++) {
      const Y = oy + y;
      if (Y < 0 || Y >= H) continue;
      for (let x = 0; x < pic.width; x++) {
        const X = ox + x, v = pic.pixels[y * pic.width + x];
        if (X >= 0 && X < W && v !== pic.transparent) img[Y * W + X] = v;
      }
    }
  }
  if (!layers) mcoBad('a mixed document without a raster layer');
  while (r.p & 7) if (r.read(1)) mcoBad('padding bit set');
  const tail = body.subarray(r.p >> 3);
  if (tail.length) {
    const f = tail[0];
    if (f & 0xFC) throw new McoErr('transport tail flags', true);
    if (!f) mcoBad('empty transport tail');
    let i = 1;
    if (f & 1) {
      let v = 0, k = 0, b;
      do {
        if (i >= tail.length || k >= 5) mcoBad('target name length');
        b = tail[i++];
        if (k && !b) mcoBad('target name length');
        v += (b & 127) * 2 ** (7 * k++);
      } while (b & 128);
      if (!v || i + v > tail.length) mcoBad('target name');
      mcoUtf8(tail.subarray(i, i + v));
      i += v;
    }
    if (f & 2) { if (i + 4 > tail.length) mcoBad('reply timestamp'); i += 4; }
    if (i !== tail.length) mcoBad('bytes after the transport tail');
  }
  return { kind: 'picture', width: W, height: H, profile: MCOIMG_PALETTES.profiles[prof], pixels: img, transparent: null };
}
function mcoUtf8(bytes) {   // strict UTF-8 -> string; throws McoErr when invalid
  try { return new TextDecoder('utf-8', { fatal: true }).decode(bytes); } catch (e) { return mcoBad('not UTF-8'); }
}

// ---- public functions: never throw
function mcoRun(fn, bytes) {
  try {
    if (!(bytes instanceof Uint8Array)) bytes = Uint8Array.from(bytes || []);
    return fn(bytes);
  } catch (e) {
    return e instanceof McoErr && e.unsup ? { kind: 'unsupported', reason: e.why } : { kind: 'damaged', reason: e instanceof McoErr ? e.why : String(e) };
  }
}
const mcoimgDecodeV3 = (bytes) => mcoRun(mcoV3, bytes);
const mcoimgDecodeV4 = (bytes) => mcoRun(mcoV4, bytes);

const MCO_B91 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!#$%&()*+,./:;<=>?@[]^_`{|}~"';
const MCO_B91_AT = (() => { const t = new Int8Array(128).fill(-1); for (let i = 0; i < 91; i++) t[MCO_B91.charCodeAt(i)] = i; return t; })();
function mcoimgBase91Decode(s) {
  try {
    const out = [];
    let v = -1, q = 0, nb = 0;
    for (let i = 0; i < s.length; i++) {
      const c = s.charCodeAt(i), d = c < 128 ? MCO_B91_AT[c] : -1;
      if (d < 0) return null;
      if (v < 0) v = d;
      else {
        v += d * 91;
        q |= v << nb;
        nb += (v & 8191) > 88 ? 13 : 14;
        while (nb > 7) { out.push(q & 255); q >>= 8; nb -= 8; }
        v = -1;
      }
    }
    if (v >= 0) out.push((q | (v << nb)) & 255);
    return Uint8Array.from(out);
  } catch (e) { return null; }
}

// the text of a picture message: im<0..15>:<Base91>, null for anything else
function mcoimgFromText(text) {
  try {
    if (typeof text !== 'string') return null;
    const t = text.trim(), colon = t.indexOf(':');
    if (!t.startsWith('im') || colon < 0) return null;
    const digits = t.slice(2, colon), rest = t.slice(colon + 1);
    if (!/^[0-9]{1,2}$/.test(digits) || !rest) return null;
    const version = Number(digits), data = version <= 15 ? mcoimgBase91Decode(rest) : null;
    if (!data) return null;
    let res;
    if (version !== 3 && version !== 4) res = { kind: 'unsupported', reason: 'version ' + version };
    else if (!data.length) res = { kind: 'damaged', reason: 'empty' };
    else if (version === 4) res = mcoimgDecodeV4(data);
    else res = data[0] === 0x13 ? mcoimgDecodeV3(data.subarray(1)) : { kind: 'damaged', reason: 'not a v3 payload' };
    return Object.assign({}, res, { version });
  } catch (e) { return null; }
}

// a 0x0120 envelope: nameLen (varuint, at most 5 bytes, shortest form), the name (UTF-8), a subtype/revision byte, the body
function mcoimgFromAppData(d) {
  const none = { kind: 'other', name: null, subtype: null, revision: null };
  try {
    if (!(d instanceof Uint8Array)) d = Uint8Array.from(d || []);
    let n = 0, i = 0, k = 0, b;
    do {
      if (k >= 5 || i >= d.length) return none;
      b = d[i++];
      if (k && !b) return none;
      n += (b & 127) * 2 ** (7 * k++);
    } while (b & 128);
    if (i + n >= d.length) return none;
    let name;
    try { name = mcoUtf8(d.subarray(i, i + n)); } catch (e) { return none; }
    const sv = d[i + n], body = d.subarray(i + n + 1), subtype = sv >> 4, revision = sv & 15;
    if (subtype !== 1) return { kind: 'other', name, subtype, revision };
    const res = revision === 3 ? mcoimgDecodeV3(body) : revision === 4 ? mcoimgDecodeV4(body) : { kind: 'unsupported', reason: 'revision ' + revision };
    return Object.assign({}, res, { name, subtype, revision });
  } catch (e) { return { kind: 'damaged', reason: String(e), name: null, subtype: null, revision: null }; }
}

// RGBA of a picture: palette colours, alpha 255; cells nothing is drawn in, and the transparent colour, are 0,0,0,0
function mcoimgRgba(p) {
  const P = MCOIMG_PALETTES, tab = P.fixed[p.profile] || P.global512, out = new Uint8ClampedArray(p.width * p.height * 4);
  for (let i = 0; i < p.pixels.length; i++) {
    const v = p.pixels[i], c = v < 0 || v === p.transparent ? null : tab[v];
    if (c) { out[i * 4] = c[0]; out[i * 4 + 1] = c[1]; out[i * 4 + 2] = c[2]; out[i * 4 + 3] = 255; }
  }
  return out;
}

// What a message shows as a picture: a result of the functions above, or null for an ordinary text. Results are cached
// by their source string (never on the message: msgLine writes every field of a message back to the history).
const mcoCache = new Map();
function mcoimgOf(m) {
  try {
    const data = m && m.dt === 288 && typeof m.data === 'string', src = data ? m.data : m && typeof m.t === 'string' ? m.t : null;
    if (src === null || (!data && !/^\s*im/.test(src))) return null;
    const key = (data ? 'd' : 't') + src;
    if (mcoCache.has(key)) return mcoCache.get(key);
    const bytes = data && /^([0-9a-fA-F]{2})*$/.test(src) ? Uint8Array.from(src.match(/../g) || [], (h) => parseInt(h, 16)) : null;
    const res = data ? (bytes ? mcoimgFromAppData(bytes) : { kind: 'other', name: null, subtype: null, revision: null }) : mcoimgFromText(src);
    if (mcoCache.size >= 100) mcoCache.delete(mcoCache.keys().next().value);
    mcoCache.set(key, res);
    return res;
  } catch (e) { return null; }
}
function mcoimgSummary(m) {
  const r = mcoimgOf(m);
  return r ? (r.kind === 'other' ? 'Data message' : 'Picture') : null;
}
// the body of a message bubble for a picture message (a canvas or a plain note), or null for an ordinary text
function mcoimgBody(m) {
  const r = mcoimgOf(m);
  if (!r) return null;
  if (r.kind === 'picture') {
    const c = el('canvas', 'pic'), label = 'Picture ' + r.width + '×' + r.height;
    c.width = r.width; c.height = r.height;
    c.title = label; c.textContent = label;
    c.setAttribute('role', 'img'); c.setAttribute('aria-label', label);
    const scale = Math.max(1, Math.min(8, Math.floor(192 / Math.max(r.width, r.height))));
    c.style.width = r.width * scale + 'px'; c.style.height = r.height * scale + 'px';
    const ctx = c.getContext && c.getContext('2d');
    if (ctx) { const img = ctx.createImageData(r.width, r.height); img.data.set(mcoimgRgba(r)); ctx.putImageData(img, 0, 0); }
    return c;
  }
  return el('div', 'picnote', r.kind === 'unsupported' ? 'This picture is in a format this page cannot show yet.'
    : r.kind === 'damaged' ? 'This picture arrived damaged and cannot be shown.'
    : 'Received data this page cannot show (0x0120 MCO Advanced' + (r.subtype == null ? ').' : ', subtype ' + r.subtype + ' version ' + r.revision + ').'));
}
// ---- the encoder: v3 only, and only the constructs an upstream fixture proves (docs/pi-meshcore/mcoimg-sending.md 4.3, 4.4).
// It makes every candidate of a fixed list, counts its bits without writing, and writes the smallest (the earlier one on a tie).
// A candidate that would need a construct that may not be written (a compactUint escape, a bitVarUint of two bytes, ...) is skipped.
const MCO_SCAN_NAMES = ['h', 'v', 's', 'sv'];
const MCO_ALGO_NAMES = ['rawGlobal', 'rawLocal', 'compactRle', 'compactSparse', 'biColorMask', 'rowRepeat', 'lzPixels', 'quadtree',
  'bitplanes', 'adaptiveBitplanes', 'directBitplanes', 'compactRowDelta', 'directRowDelta', 'rowDelta', 'varUintRle', 'varUintSparse'];
const MCO_CONT_NAMES = ['block', 'compactBlock', 'boundsBlock', 'compactBoundsBlock', 'regions', 'compactRegionsStream', 'solidBackground', 'solidRects'];

class McoOut {   // a bit writer, LSB first; dry: only counts. bad: something that may not be written was asked for
  constructor(dry) { this.dry = dry; this.n = 0; this.bad = false; this.b = []; }
  put(v, k) {
    if (this.dry) { this.n += k; return; }
    while (k > 0) {
      const off = this.n & 7, take = Math.min(8 - off, k);
      if (!off) this.b.push(0);
      this.b[this.b.length - 1] |= (v & ((1 << take) - 1)) << off;
      v >>>= take; k -= take; this.n += take;
    }
  }
}
// compactUint: 0+2 bits (0..3), 10+4 (4..19), 110+8 (20..275); the escape is never written
const mcoCuBits = (v) => (v < 4 ? 3 : v < 20 ? 6 : v < 276 ? 11 : Infinity);
const mcoRgBits = (v, max) => (max < 0 || v < 0 || v > max ? Infinity : max <= 7 ? mcoBl(max) : mcoCuBits(v));   // rangeCompactUint and boundedCompactUint
function mcoRg(o, v, max) {
  if (max < 0 || v < 0 || v > max) { o.bad = true; return; }
  if (max <= 7) { o.put(v, mcoBl(max)); return; }
  if (v < 4) { o.put(0, 1); o.put(v, 2); }
  else if (v < 20) { o.put(1, 2); o.put(v - 4, 4); }
  else if (v < 276) { o.put(3, 3); o.put(v - 20, 8); }
  else o.bad = true;
}
function mcoVu(o, v) { if (v < 0 || v > 127) o.bad = true; else o.put(v, 8); }   // a bitVarUint of one byte

function mcoDimsWrite(o, w, h) {
  if (w === h && w <= 64) { o.put(0, 2); o.put(w - 1, 6); }
  else if (w !== h && w <= 32 && h <= 32) { o.put(1, 2); o.put(w - 1, 5); o.put(h - 1, 5); }
  else if (w !== h && w <= 64 && h <= 64) { o.put(2, 2); o.put(w - 1, 6); o.put(h - 1, 6); }
  else if (w === h) { o.put(3, 2); o.put(0, 1); o.put(w - 1, 8); }
  else { o.put(3, 2); o.put(1, 1); o.put(w - 1, 8); o.put(h - 1, 8); }
}

// pixel k of a scan (0 h, 1 v, 2 snake rows, 3 snake columns) is at this row-major index
function mcoOrder(w, h, scan) {
  const idx = new Int32Array(w * h);
  let k = 0;
  if (scan & 1) { for (let x = 0; x < w; x++) for (let j = 0; j < h; j++) idx[k++] = ((scan === 3 && (x & 1)) ? h - 1 - j : j) * w + x; }
  else { for (let y = 0; y < h; y++) for (let j = 0; j < w; j++) idx[k++] = y * w + ((scan === 2 && (y & 1)) ? w - 1 - j : j); }
  return idx;
}
// a region: w x h pixels (profile references, row-major), their counts and the colours present, most used first
function mcoRegion(w, h, px, N) {
  const cnt = new Int32Array(N);
  for (let i = 0; i < px.length; i++) cnt[px[i]]++;
  const cols = [];
  for (let r = 0; r < N; r++) if (cnt[r]) cols.push(r);
  cols.sort((a, b) => cnt[b] - cnt[a] || a - b);
  return { w, h, px, cnt, cols, seq: [], lz: [] };
}
function mcoSeq(E, reg, scan) {
  if (reg.seq[scan]) return reg.seq[scan];
  const key = reg.w + ',' + reg.h + ',' + scan;
  let ord = E.orders.get(key);
  if (!ord) { ord = mcoOrder(reg.w, reg.h, scan); E.orders.set(key, ord); }
  const sq = new Int16Array(ord.length);
  for (let i = 0; i < ord.length; i++) sq[i] = reg.px[ord[i]];
  reg.seq[scan] = sq;
  return sq;
}
// greedy LZ: at each position the longest match (3..278 pixels, 1..276 back, overlapping allowed, the nearer one on a tie), else a literal
// (runs of at most 276). Tokens: [0, start, count] literal, [1, distance, length] match. It does not depend on the palette.
function mcoLzParse(sq, n) {
  const toks = [];
  let pos = 0, lit = -1;
  const flush = (end) => { while (lit >= 0 && lit < end) { const k = Math.min(276, end - lit); toks.push([0, lit, k]); lit += k; } lit = -1; };
  while (pos < n) {
    let bd = 0, bn = 0;
    if (pos >= 1 && n - pos >= 3) {
      const maxd = Math.min(276, pos), maxl = Math.min(278, n - pos), c = sq[pos];
      for (let d = 1; d <= maxd; d++) {
        if (sq[pos - d] !== c) continue;
        let l = 1;
        while (l < maxl && sq[pos + l] === sq[pos + l - d]) l++;
        if (l > bn) { bn = l; bd = d; if (l === maxl) break; }
      }
    }
    if (bn >= 3) { flush(pos); toks.push([1, bd, bn]); pos += bn; }
    else { if (lit < 0) lit = pos; pos++; }
  }
  flush(n);
  return toks;
}
// the segments of the pixels that are not bg: [gap, colour, length, ...], a run cut into pieces of at most maxLen
function mcoSegs(sq, n, bg, maxLen) {
  const segs = [];
  let pos = 0, end = 0;
  while (pos < n) {
    if (sq[pos] === bg) { pos++; continue; }
    const c = sq[pos];
    let j = pos;
    while (j < n && sq[j] === c) j++;
    for (let s = pos; s < j; ) { const k = Math.min(maxLen, j - s); segs.push(s - end, c, k); end = s + k; s += k; }
    pos = j;
  }
  return segs;
}
// a local palette: flat (0, length - 1, references) or the bitmap descriptor (1, 00, one bit per colour of the profile)
function mcoPalWrite(o, E, pv) {
  if (pv.bitmap) {
    const set = new Uint8Array(E.N);
    for (const r of pv.pal) set[r] = 1;
    o.put(1, 1); o.put(0, 2);
    for (let i = 0; i < E.N; i++) o.put(set[i], 1);
  } else {
    o.put(0, 1); o.put(pv.pal.length - 1, E.gb);
    for (const r of pv.pal) o.put(r, E.gb);
  }
}
// the palettes to try for these colours (most used first) without one colour: flat in that order, and the bitmap (ascending)
function mcoPalettes(cols, skip) {
  const flat = cols.filter((r) => r !== skip);
  if (!flat.length) return [];
  return [{ pal: flat, bitmap: false }, { pal: flat.slice().sort((a, b) => a - b), bitmap: true }];
}
// one bit plane. bitplanes: raw or runs; adaptiveBitplanes: raw, runs, a constant, or the minority listed (only forms without an escape)
function mcoPlane(o, bits, n, adaptive) {
  const runs = [];
  let ones = 0, maxRun = 0;
  for (let i = 0; i < n; ) {
    let j = i + 1;
    while (j < n && bits[j] === bits[i]) j++;
    runs.push(j - i);
    if (j - i > maxRun) maxRun = j - i;
    ones += (j - i) * bits[i];
    i = j;
  }
  const cost = [1 + n, Infinity, Infinity, Infinity, Infinity];   // raw, runs, constant, ones listed, zeros listed
  if (maxRun <= 276) {
    let c = (adaptive ? 3 : 2), rem = n;
    for (const r of runs) { c += mcoRgBits(r - 1, rem - 1); rem -= r; }
    cost[1] = c;
  }
  let ps = null;
  if (adaptive) {
    if (ones === 0 || ones === n) cost[2] = 5;
    else {
      ps = [[], []];
      for (let i = 0; i < n; i++) ps[bits[i] ? 0 : 1].push(i);
      for (let k = 0; k < 2; k++) {
        const list = ps[k];
        let c = 5 + mcoRgBits(list.length - 1, n - 1), prev = -1;
        for (let i = 0; i < list.length; i++) { c += mcoRgBits(list[i] - prev - 1, n - prev - (list.length - i - 1) - 2); prev = list[i]; }
        cost[3 + k] = c;
      }
    }
  }
  let best = 0;
  for (let k = 1; k < 5; k++) if (cost[k] < cost[best]) best = k;
  if (best === 0) {
    o.put(0, 1);
    for (let i = 0; i < n; i++) o.put(bits[i], 1);
  } else if (best === 1) {
    if (adaptive) o.put(1, 2); else o.put(1, 1);   // adaptive: 1, 0
    o.put(bits[0], 1);
    let rem = n;
    for (const r of runs) { mcoRg(o, r - 1, rem - 1); rem -= r; }
  } else if (best === 2) { o.put(7, 3); o.put(ones ? 1 : 0, 2); }
  else {
    o.put(7, 3); o.put(best === 3 ? 2 : 3, 2);   // 2: mostly zero, the ones listed; 3: mostly one, the zeros listed
    const list = ps[best - 3];
    mcoRg(o, list.length - 1, n - 1);
    let prev = -1;
    for (let i = 0; i < list.length; i++) { mcoRg(o, list[i] - prev - 1, n - prev - (list.length - i - 1) - 2); prev = list[i]; }
  }
}
// what follows the container byte (and the background, where the algorithm has one that is not inherited) for one algorithm
function mcoBody(o, E, algo, reg, scan, pv, bg, fg) {
  const n = reg.w * reg.h, L = scan & 1 ? reg.h : reg.w, sq = mcoSeq(E, reg, scan), gb = E.gb;
  if (algo === 0) { for (let i = 0; i < n; i++) o.put(sq[i], gb); return; }
  if (algo === 4) { o.put(fg, gb); for (let i = 0; i < n; i++) o.put(sq[i] === fg ? 1 : 0, 1); return; }
  const pal = pv.pal, lb = mcoBl(pal.length - 1), loc = new Int16Array(E.N).fill(-1);
  pal.forEach((r, i) => { loc[r] = i; });
  mcoPalWrite(o, E, pv);
  if (algo === 1) { for (let i = 0; i < n; i++) o.put(loc[sq[i]], lb); return; }
  if (algo === 2 || algo === 14) {
    const cut = algo === 2 ? 276 : 127;
    for (let i = 0; i < n; ) {
      let j = i + 1;
      while (j < n && sq[j] === sq[i]) j++;
      for (let left = j - i; left > 0; ) {
        const k = Math.min(left, cut);
        o.put(loc[sq[i]], lb);
        if (algo === 2) mcoRg(o, k - 1, n - i - 1); else mcoVu(o, k);
        i += k; left -= k;
      }
    }
    return;
  }
  if (algo === 3 || algo === 15) {
    const segs = mcoSegs(sq, n, bg, algo === 3 ? 276 : 127), count = segs.length / 3;
    if (!count) { o.bad = true; return; }
    if (algo === 3) {
      mcoRg(o, count - 1, n - 1);
      let at = 0;
      for (let i = 0; i < segs.length; i += 3) {
        mcoRg(o, segs[i], n - at - 1); at += segs[i];
        o.put(loc[segs[i + 1]], lb);
        mcoRg(o, segs[i + 2] - 1, n - at - 1); at += segs[i + 2];
      }
    } else {
      mcoVu(o, count);
      for (let i = 0; i < segs.length; i += 3) { mcoVu(o, segs[i]); o.put(loc[segs[i + 1]], lb); mcoVu(o, segs[i + 2]); }
    }
    return;
  }
  if (algo === 5) {
    const rows = n / L;
    for (let x = 0; x < L; x++) o.put(loc[sq[x]], lb);
    for (let r = 1; r < rows; r++) {
      let same = true;
      for (let x = 0; x < L && same; x++) same = sq[r * L + x] === sq[(r - 1) * L + x];
      if (same) o.put(1, 1);
      else { o.put(0, 1); for (let x = 0; x < L; x++) o.put(loc[sq[r * L + x]], lb); }
    }
    return;
  }
  if (algo === 6) {
    if (!reg.lz[scan]) reg.lz[scan] = mcoLzParse(sq, n);
    let pos = 0;
    for (const t of reg.lz[scan]) {
      if (t[0] === 0) {
        o.put(0, 1); mcoRg(o, t[2] - 1, n - pos - 1);
        for (let i = 0; i < t[2]; i++) o.put(loc[sq[pos + i]], lb);
        pos += t[2];
      } else {
        o.put(1, 1); mcoRg(o, t[1] - 1, pos - 1); mcoRg(o, t[2] - 3, n - pos - 3);
        pos += t[2];
      }
    }
    return;
  }
  // 8 bitplanes, 9 adaptiveBitplanes: the local indexes, one plane at a time
  const bits = new Uint8Array(n);
  for (let p = 0; p < lb; p++) {
    for (let i = 0; i < n; i++) bits[i] = (loc[sq[i]] >> p) & 1;
    mcoPlane(o, bits, n, algo === 9);
  }
}

function mcoEncode(img, opts) {
  if (!img || typeof img !== 'object' || (img.transparent !== null && img.transparent !== undefined)) return null;
  const W = img.width, H = img.height, P = MCOIMG_PALETTES, pi = P.profiles.indexOf(img.profile);
  if (!Number.isInteger(W) || !Number.isInteger(H) || W < 1 || H < 1 || W > 256 || H > 256 || pi < 0 || typeof img.profile !== 'string') return null;
  const src = img.pixels;
  if (!(Array.isArray(src) || ArrayBuffer.isView(src)) || src.length !== W * H) return null;
  const N = MCO_SIZE[pi], gb = mcoBl(N - 1), dyn = pi >= 9, px = new Int16Array(W * H);
  let local = null;
  if (dyn) { local = new Map(); P.dynamicIndices[img.profile].forEach((g, i) => local.set(g, i)); }
  for (let i = 0; i < px.length; i++) {
    const v = src[i];
    if (!Number.isInteger(v)) return null;
    if (dyn) { const r = local.get(v); if (r === undefined) return null; px[i] = r; }
    else { if (v < 0 || v >= N) return null; px[i] = v; }
  }
  const nonce = opts && Number.isInteger(opts.nonce) && opts.nonce >= 0 && opts.nonce <= 255 ? opts.nonce : 0;
  const E = { N, gb, orders: new Map() };
  const dimsOut = new McoOut(true);
  mcoDimsWrite(dimsOut, W, H);
  const base = 16 + dimsOut.n + 8;   // nonce, header, dimensions, container byte
  let best = null;
  // cont: container, ctx: the 5 bits of the container byte, algo: the algorithm's name index (-1: none)
  const consider = (cont, ctx, algo, scan, iw, payload) => {
    const o = new McoOut(true);
    payload(o);
    if (o.bad) return;
    const bytes = Math.ceil((base + o.n) / 8);
    if (!best || bytes < best.bytes) best = { bytes, cont, ctx, algo, scan, iw, payload };
  };
  const reg = mcoRegion(W, H, px, N), small = N <= 64, cols = reg.cols;
  const scans = W * H > 4096 ? [0] : [0, 1, 2, 3];
  const bgs = [cols[0]];
  if (reg.cnt[0] && cols[0] !== 0) bgs.push(0);

  // 1. solidBackground (colours that fit the 5 bits of the container byte; white as the implicit white)
  if (cols.length === 1 && gb <= 5) consider(6, cols[0], -1, 0, cols[0] === 0 ? 1 : 0, () => {});
  // 2. compactBlock rawGlobal
  consider(1, 0, 0, 0, 0, (o) => mcoBody(o, E, 0, reg, 0, null, -1, -1));
  // 3. compactBlock rawLocal
  if (small) for (const pv of mcoPalettes(cols, -1)) consider(1, 1, 1, 0, 0, (o) => mcoBody(o, E, 1, reg, 0, pv, -1, -1));
  // 4. compactBlock biColorMask, each colour as the background
  if (cols.length <= 2) {
    for (const bg of cols) {
      const fg = cols.length === 2 ? (cols[0] === bg ? cols[1] : cols[0]) : (bg === 0 ? 1 : 0);
      consider(1, 4, 4, 0, 0, (o) => { o.put(bg, gb); mcoBody(o, E, 4, reg, 0, null, bg, fg); });
    }
  }
  // 5. block, every scan; 6. compactBoundsBlock around what is not the background
  const algos = (r, sc, wrap, bg) => {   // the block algorithms of one region and scan; wrap(algo, scan, write) makes the candidate
    for (const a of [2, 14, 6, 5, 8, 9]) for (const pv of mcoPalettes(r.cols, -1)) wrap(a, sc, (o) => mcoBody(o, E, a, r, sc, pv, -1, -1), false);
    for (const a of [3, 15]) for (const pv of mcoPalettes(r.cols, bg)) wrap(a, sc, (o) => mcoBody(o, E, a, r, sc, pv, bg, -1), true);
  };
  if (small) {
    for (const sc of scans) {
      for (const a of [2, 14, 6, 5, 8, 9]) for (const pv of mcoPalettes(cols, -1)) consider(0, a, a, sc, 0, (o) => mcoBody(o, E, a, reg, sc, pv, -1, -1));
      for (const a of [3, 15]) for (const bg of bgs) for (const pv of mcoPalettes(cols, bg)) consider(0, a, a, sc, 0, (o) => { o.put(bg, gb); mcoBody(o, E, a, reg, sc, pv, bg, -1); });
    }
  }
  for (const bg of bgs) {
    let x0 = W, y0 = H, x1 = -1, y1 = -1;
    for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) if (px[y * W + x] !== bg) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
    if (x1 < 0) continue;
    const w = x1 - x0 + 1, h = y1 - y0 + 1;
    if (w * h >= W * H) continue;
    const sub = new Int16Array(w * h);
    for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) sub[y * w + x] = px[(y0 + y) * W + x0 + x];
    const sr = mcoRegion(w, h, sub, N), iw = bg === 0 ? 1 : 0;
    const head = (o) => {   // the background (unless it is the implicit white) and the box
      if (!iw) o.put(bg, gb);
      o.put(x0, mcoBl(W - 1)); o.put(y0, mcoBl(H - 1)); o.put(w - 1, mcoBl(W - x0 - 1)); o.put(h - 1, mcoBl(H - y0 - 1));
    };
    const add = (a, sc, write) => consider(3, a, a, sc, iw, (o) => { head(o); write(o); });
    add(0, 0, (o) => mcoBody(o, E, 0, sr, 0, null, -1, -1));
    if (small) for (const pv of mcoPalettes(sr.cols, -1)) add(1, 0, (o) => mcoBody(o, E, 1, sr, 0, pv, -1, -1));
    const fgs = sr.cols.filter((r) => r !== bg);
    if (fgs.length === 1) add(4, 0, (o) => mcoBody(o, E, 4, sr, 0, null, bg, fgs[0]));
    if (small) for (const sc of scans) algos(sr, sc, (a, s2, write) => add(a, s2, write), bg);
  }
  if (!best) return null;
  const o = new McoOut(false);
  o.put(nonce, 8); o.put(pi | best.scan << 4 | best.iw << 6, 8);
  mcoDimsWrite(o, W, H);
  o.put(best.cont << 5 | best.ctx, 8);
  best.payload(o);
  if (o.bad || o.b.length !== best.bytes || o.b.length > MCO_MAX_BYTES) return null;
  return { body: Uint8Array.from(o.b), size: o.b.length, container: MCO_CONT_NAMES[best.cont], algorithm: best.algo < 0 ? null : MCO_ALGO_NAMES[best.algo], scan: MCO_SCAN_NAMES[best.scan] };
}
// the picture to a body (nonce first), or null for anything this encoder does not write. Never throws.
function mcoimgEncodeV3(img, opts) {
  try { return mcoEncode(img, opts); } catch (e) { return null; }
}

// Base91 of the specification's "Text fallback": a queue of bits, 13 or 14 at a time; the tail is one character when 7 or fewer bits are left and the queue holds at most 90
function mcoimgBase91Encode(bytes) {
  try {
    let q = 0, nb = 0, out = '';
    for (let i = 0; i < bytes.length; i++) {
      q |= (bytes[i] & 255) << nb; nb += 8;
      if (nb > 13) {
        let v = q & 8191;
        if (v > 88) { q >>>= 13; nb -= 13; } else { v = q & 16383; q >>>= 14; nb -= 14; }
        out += MCO_B91[v % 91] + MCO_B91[Math.floor(v / 91)];
      }
    }
    if (nb) { out += MCO_B91[q % 91]; if (nb > 7 || q > 90) out += MCO_B91[Math.floor(q / 91)]; }
    return out;
  } catch (e) { return ''; }
}
// the text of a picture message: im3: and the Base91 of 0x13 and the body
function mcoimgText(body) {
  try {
    const b = new Uint8Array(body.length + 1);
    b[0] = 0x13; b.set(body, 1);
    return 'im3:' + mcoimgBase91Encode(b);
  } catch (e) { return ''; }
}
const mcoVarLen = (n) => (n < 128 ? 1 : n < 16384 ? 2 : n < 2097152 ? 3 : n < 268435456 ? 4 : 5);
// the MCO Advanced envelope of channel data 0x0120: name length (LEB128), the UTF-8 name, 0x13, the body
function mcoimgEnvelope(name, body) {
  try {
    const nb = new TextEncoder().encode(String(name == null ? '' : name)), len = [];
    for (let n = nb.length; ; ) { const b = n & 127; n = Math.floor(n / 128); if (n) len.push(b | 128); else { len.push(b); break; } }
    const out = new Uint8Array(len.length + nb.length + 1 + body.length);
    out.set(len, 0); out.set(nb, len.length); out[len.length + nb.length] = 0x13; out.set(body, len.length + nb.length + 1);
    return out;
  } catch (e) { return new Uint8Array(0); }
}
// what a body costs in a channel (the envelope's bytes of the 165 the node takes) or in a direct message (the im3: text of at most 150)
function mcoimgCost(kind, body, name) {
  try {
    if (kind === 'dm') { const used = mcoimgText(body).length; return { used, limit: 150, fits: used <= 150 }; }
    const nb = new TextEncoder().encode(String(name == null ? '' : name)).length, limit = 165 - mcoVarLen(nb) - nb - 1;
    return { used: body.length, limit, fits: body.length <= limit };
  } catch (e) { return { used: 0, limit: 0, fits: false }; }
}
// a random byte for the next picture, never the previous one: the same drawing sent twice is two different packets
function mcoimgNonce(prev) {
  let b;
  try { b = crypto.getRandomValues(new Uint8Array(1))[0]; } catch (e) { b = Math.floor(Math.random() * 256); }
  if (Number.isInteger(prev) && prev >= 0 && prev <= 255) { b %= 255; if (b >= prev) b++; }
  return b;
}

// ---------------------------------------------------------------- end of MCOimg pictures

// ---------------------------------------------------------------- MCOimg picture dialog
// Drawing a picture (or reducing an uploaded image to one) and sending it: docs/pi-meshcore/mcoimg-sending.md, section 5.
// The pure functions work on a drawing state { size, profile, pixels (Uint8Array of palette references, 0 = white), undo: [snapshots] };
// the glue at the end is the only part that touches the page. A file is read in the browser only: nothing is uploaded.
const PIC_SIZES = [8, 16, 24, 32, 48, 64];
const PIC_PROFILES = ['mono', 'master4', 'master8', 'master16'];
const PIC_UNDO = 50;
const picHex = (c) => '#' + c.map((v) => v.toString(16).padStart(2, '0')).join('');
const picTable = (profile) => MCOIMG_PALETTES.fixed[profile];
function picNearest(profile, r, g, b) {   // the colour of the profile nearest in RGB (squared distance), the lower index on a tie
  const t = picTable(profile);
  let best = 0, bd = Infinity;
  for (let i = 0; i < t.length; i++) {
    const d = (t[i][0] - r) ** 2 + (t[i][1] - g) ** 2 + (t[i][2] - b) ** 2;
    if (d < bd) { bd = d; best = i; }
  }
  return best;
}
function picNew(size, profile) {
  if (!PIC_SIZES.includes(size) || !PIC_PROFILES.includes(profile)) return null;
  return { size, profile, pixels: new Uint8Array(size * size), undo: [], stroking: false };
}
function picPush(st) {   // one undo step: the drawing as it is now
  st.undo.push({ size: st.size, profile: st.profile, pixels: st.pixels.slice() });
  while (st.undo.length > PIC_UNDO) st.undo.shift();
}
// A stroke is the calls from one with cont falsy to the last with cont true; its undo step is pushed when it first changes a pixel.
function picStroke(st, points, colour, cont) {
  if (!cont) st.stroking = false;
  if (!Number.isInteger(colour) || colour < 0 || colour >= picTable(st.profile).length) return 0;
  let n = 0;
  for (const p of points) {
    const x = p && p[0], y = p && p[1];
    if (!Number.isInteger(x) || !Number.isInteger(y) || x < 0 || y < 0 || x >= st.size || y >= st.size || st.pixels[y * st.size + x] === colour) continue;
    if (!st.stroking) { picPush(st); st.stroking = true; }
    st.pixels[y * st.size + x] = colour;
    n++;
  }
  return n;
}
function picFill(st, x, y, colour) {   // 4-connected, with a stack of its own (no recursion)
  const s = st.size;
  if (!Number.isInteger(x) || !Number.isInteger(y) || x < 0 || y < 0 || x >= s || y >= s) return 0;
  if (!Number.isInteger(colour) || colour < 0 || colour >= picTable(st.profile).length) return 0;
  const from = st.pixels[y * s + x];
  if (from === colour) return 0;
  picPush(st);
  const stack = new Int32Array(s * s * 4 + 4);   // (a cell is pushed at most once per neighbour)
  let top = 0, n = 0;
  st.pixels[y * s + x] = colour; stack[top++] = y * s + x; n++;
  while (top) {
    const i = stack[--top], cx = i % s, cy = (i - cx) / s;
    if (cx > 0 && st.pixels[i - 1] === from) { st.pixels[i - 1] = colour; stack[top++] = i - 1; n++; }
    if (cx < s - 1 && st.pixels[i + 1] === from) { st.pixels[i + 1] = colour; stack[top++] = i + 1; n++; }
    if (cy > 0 && st.pixels[i - s] === from) { st.pixels[i - s] = colour; stack[top++] = i - s; n++; }
    if (cy < s - 1 && st.pixels[i + s] === from) { st.pixels[i + s] = colour; stack[top++] = i + s; n++; }
  }
  return n;
}
function picClear(st) {
  let n = 0;
  for (let i = 0; i < st.pixels.length; i++) if (st.pixels[i]) n++;
  if (!n) return 0;
  picPush(st);
  st.pixels.fill(0);
  return n;
}
function picUndo(st) {
  const s = st.undo.pop();
  if (!s) return false;
  st.size = s.size; st.profile = s.profile; st.pixels = s.pixels;
  st.stroking = false;
  return true;
}
function picSetSize(st, size) {   // the top-left part that fits stays, the rest is white
  if (!PIC_SIZES.includes(size) || size === st.size) return false;
  picPush(st);
  const px = new Uint8Array(size * size), k = Math.min(size, st.size);
  for (let y = 0; y < k; y++) for (let x = 0; x < k; x++) px[y * size + x] = st.pixels[y * st.size + x];
  st.size = size; st.pixels = px;
  return true;
}
function picSetProfile(st, profile) {   // every colour becomes the nearest one of the new palette
  if (!PIC_PROFILES.includes(profile) || profile === st.profile) return false;
  picPush(st);
  const was = picTable(st.profile), map = was.map((c) => picNearest(profile, c[0], c[1], c[2]));
  for (let i = 0; i < st.pixels.length; i++) st.pixels[i] = map[st.pixels[i]] || 0;
  st.profile = profile;
  return true;
}
const picImage = (st) => ({ width: st.size, height: st.size, profile: st.profile, pixels: Array.from(st.pixels), transparent: null });
// RGBA sw x sh -> size x size: "contain" (the whole image, centred, white around), each target pixel the average of the source pixels it covers,
// every source pixel laid on white by its alpha first
function picScale(rgba, sw, sh, size) {
  const out = new Uint8ClampedArray(size * size * 4).fill(255);
  const s = Math.min(size / sw, size / sh), dw = Math.max(1, Math.min(size, Math.round(sw * s))), dh = Math.max(1, Math.min(size, Math.round(sh * s)));
  const ox = Math.floor((size - dw) / 2), oy = Math.floor((size - dh) / 2);
  for (let v = 0; v < dh; v++) {
    const y0 = Math.floor(v * sh / dh), y1 = Math.max(y0 + 1, Math.floor((v + 1) * sh / dh));
    for (let u = 0; u < dw; u++) {
      const x0 = Math.floor(u * sw / dw), x1 = Math.max(x0 + 1, Math.floor((u + 1) * sw / dw));
      let r = 0, g = 0, b = 0, count = 0;
      for (let y = y0; y < y1; y++) for (let x = x0; x < x1; x++) {
        const i = (y * sw + x) * 4, a = rgba[i + 3], w = 255 * (255 - a);
        r += rgba[i] * a + w; g += rgba[i + 1] * a + w; b += rgba[i + 2] * a + w; count++;
      }
      const o = ((oy + v) * size + ox + u) * 4, d = 255 * count;
      out[o] = Math.round(r / d); out[o + 1] = Math.round(g / d); out[o + 2] = Math.round(b / d); out[o + 3] = 255;
    }
  }
  return out;
}
function picQuantize(rgba, profile) {   // references of the nearest colours, each pixel laid on white by its alpha first
  const n = rgba.length >> 2, out = new Uint8Array(n);
  for (let i = 0; i < n; i++) {
    const a = rgba[i * 4 + 3];
    const f = (c) => Math.round((c * a + 255 * (255 - a)) / 255);
    out[i] = picNearest(profile, f(rgba[i * 4]), f(rgba[i * 4 + 1]), f(rgba[i * 4 + 2]));
  }
  return out;
}
function picLoadRgba(st, rgba, sw, sh) {
  if (!Number.isInteger(sw) || !Number.isInteger(sh) || sw < 1 || sh < 1 || !rgba || rgba.length !== sw * sh * 4) return false;
  const px = picQuantize(picScale(rgba, sw, sh, st.size), st.profile);
  picPush(st);
  st.pixels = px;
  return true;
}
// what goes to /api/send: a channel takes the envelope as channel data 0x0120, anything else the im3: text
function picSendBody(id, cid, body, name) {
  if (String(cid).startsWith('ch:')) return { id, c: cid, dt: 288, data: toHex(mcoimgEnvelope(name, body)) };
  return { id, c: cid, t: mcoimgText(body) };
}
// the drawing encoded with this nonce, what it costs in this conversation, and the reason if it does not fit. The body is read back
// with the page's own decoder first: a picture that does not read back as the drawing is never offered for sending.
function picStatus(st, cid, name, nonce) {
  const kind = String(cid).startsWith('ch:') ? 'ch' : 'dm', img = picImage(st);
  let r = mcoimgEncodeV3(img, { nonce });
  if (r) {
    const d = mcoimgDecodeV3(r.body);
    if (d.kind !== 'picture' || d.width !== img.width || d.height !== img.height || d.profile !== img.profile || d.transparent !== null || d.pixels.length !== img.pixels.length
      || img.pixels.some((v, i) => d.pixels[i] !== v)) r = null;
  }
  if (!r) return { body: null, used: 0, limit: 0, fits: false, text: '', why: 'This picture could not be prepared.' };
  const c = mcoimgCost(kind, r.body, name);
  return { body: r.body, used: c.used, limit: c.limit, fits: c.fits, text: c.used + ' of ' + c.limit + ' bytes',
    why: c.fits ? '' : 'Too big to send in one message: ' + c.used + ' bytes, at most ' + c.limit + ' fit. Try a smaller size or fewer colours.' };
}

// ---- the dialog
let picState = null;                    // the drawing; kept between openings and after a Send
let picNonce = mcoimgNonce();           // the nonce of the next picture: the body counted on the screen is the body sent
let picTool = 'pen', picColour = 0, picCur = { x: 0, y: 0 }, picUpErr = '', picTimer = 0, picDown = false, picLast = null;

function picAllowed() {   // the conversations a picture can go to: channels, people, room servers (repeaters and sensors take commands only)
  const t = target(state.sel);
  return !!t && !(t.c && isManaged(t.c));
}
function picBlack(profile) { return picNearest(profile, 0, 0, 0); }
function picDraw() {   // the grid: the picture itself, one square per pixel, and the keyboard's cell
  const st = picState, cv = $('picgrid');
  if (!st) return;
  const k = Math.max(1, Math.floor(384 / st.size)), tab = picTable(st.profile);
  cv.width = st.size * k; cv.height = st.size * k;
  cv.style.width = st.size * k + 'px';
  cv.setAttribute('aria-label', 'Drawing, ' + st.size + ' × ' + st.size);
  const ctx = cv.getContext && cv.getContext('2d');
  if (!ctx) return;
  for (let y = 0; y < st.size; y++) for (let x = 0; x < st.size; x++) {
    ctx.fillStyle = picHex(tab[st.pixels[y * st.size + x]]);
    ctx.fillRect(x * k, y * k, k, k);
  }
  if (document.activeElement === cv) {
    ctx.lineWidth = 2; ctx.strokeStyle = '#e91e63';
    ctx.strokeRect(picCur.x * k + 1, picCur.y * k + 1, k - 2, k - 2);
  }
}
function picPalette() {   // the colour buttons of the current palette
  const box = $('picpal'), tab = picTable(picState.profile);
  if (picColour >= tab.length) picColour = picBlack(picState.profile);
  const kids = tab.map((c, i) => {
    const b = el('button', 'picsw');
    b.type = 'button';
    b.style.background = picHex(c);
    b.setAttribute('aria-label', picHex(c));
    b.setAttribute('aria-pressed', String(i === picColour));
    b.onclick = () => { picColour = i; if (picTool === 'eraser') picTool = 'pen'; picPalette(); picTools(); };
    return b;
  });
  box.textContent = '';
  box.append(...kids);
}
function picTools() {
  for (const [id, tool] of [['picpen', 'pen'], ['piceraser', 'eraser'], ['picfill', 'fill']]) $(id).setAttribute('aria-pressed', String(picTool === tool));
}
function picRender() {   // synchronous: draw, encode, say what it costs, and whether it can go
  if (!picState) return;
  picDraw();
  const s = picStatus(picState, state.sel, state.self.name, picNonce);
  $('piccount').textContent = s.text;
  $('picwhy').textContent = !state.online ? 'Not connected to the node.' : picUpErr || s.why;
  $('picsend').disabled = !state.online || !s.fits;
}
function picSoon() { clearTimeout(picTimer); picTimer = setTimeout(picRender, 150); }   // while drawing, the encoding waits for a pause
function picChanged() { picUpErr = ''; picDraw(); picSoon(); }
function openPicture() {
  if (!picAllowed()) return;
  if (!picState) { picState = picNew(16, 'master8'); picColour = picBlack('master8'); }   // a new drawing starts with a black pen
  if (picColour >= picTable(picState.profile).length) picColour = picBlack(picState.profile);
  picUpErr = '';
  $('picsize').value = String(picState.size);
  $('picprof').value = picState.profile;
  picPalette(); picTools();
  picRender();
  $('picdlg').showModal();
}
function picSend() {
  if (!picAllowed() || !picState) return false;
  if (!state.online) { picRender(); return false; }
  const s = picStatus(picState, state.sel, state.self.name, picNonce);
  if (!s.fits) { picRender(); return false; }
  const id = newId(), body = picSendBody(id, state.sel, s.body, state.self.name);
  const m = { d: 'o', t: body.t || '', ts: nowSecs(), attempt: 0, st: 'sending', id, ob: 1 };
  if (body.dt) { m.dt = body.dt; m.data = body.data; }
  addMsg(state.sel, m, true);   // the node writes the history line itself
  handOver('/api/send', body, m);
  picNonce = mcoimgNonce(picNonce);
  $('picdlg').close();
  return true;
}
function picCell(ev) {
  const r = $('picgrid').getBoundingClientRect(), s = picState.size;
  return [Math.max(0, Math.min(s - 1, Math.floor((ev.clientX - r.left) / (r.width || 1) * s))), Math.max(0, Math.min(s - 1, Math.floor((ev.clientY - r.top) / (r.height || 1) * s)))];
}
function picLine(a, b) {   // the cells between two pointer positions, so that a fast stroke leaves no gaps
  const pts = [], n = Math.max(Math.abs(b[0] - a[0]), Math.abs(b[1] - a[1]), 1);
  for (let i = 0; i <= n; i++) pts.push([Math.round(a[0] + (b[0] - a[0]) * i / n), Math.round(a[1] + (b[1] - a[1]) * i / n)]);
  return pts;
}
function picApply(x, y, cont) {   // the current tool at a cell
  if (picTool === 'fill') picFill(picState, x, y, picColour);
  else picStroke(picState, picLine(picLast || [x, y], [x, y]), picTool === 'eraser' ? 0 : picColour, cont);
  picLast = [x, y];
  picChanged();
}
function picUndoStep() { if (picState && picUndo(picState)) { $('picsize').value = String(picState.size); $('picprof').value = picState.profile; picPalette(); picChanged(); } }

$('picbtn').onclick = openPicture;
$('picsend').onclick = () => { picSend(); };
$('picsize').onchange = () => { if (!picSetSize(picState, Number($('picsize').value))) $('picsize').value = String(picState.size); picChanged(); };
$('picprof').onchange = () => {
  const was = picTable(picState.profile)[picColour];   // the current colour becomes the nearest one of the new palette
  if (picSetProfile(picState, $('picprof').value)) picColour = picNearest(picState.profile, was[0], was[1], was[2]);
  else $('picprof').value = picState.profile;
  picPalette(); picChanged();
};
$('picpen').onclick = () => { picTool = 'pen'; picTools(); };
$('piceraser').onclick = () => { picTool = 'eraser'; picTools(); };
$('picfill').onclick = () => { picTool = 'fill'; picTools(); };
$('picclear').onclick = () => { picClear(picState); picChanged(); };
$('picundo').onclick = picUndoStep;
$('picgrid').addEventListener('pointerdown', (ev) => {
  if (!picState || ev.button > 0) return;
  ev.preventDefault();
  $('picgrid').focus();
  try { $('picgrid').setPointerCapture(ev.pointerId); } catch (e) { }
  picDown = true; picLast = null;
  const c = picCell(ev);
  picCur = { x: c[0], y: c[1] };
  picApply(c[0], c[1], false);
});
$('picgrid').addEventListener('pointermove', (ev) => {
  if (!picDown || !picState || picTool === 'fill') return;
  const c = picCell(ev);
  picCur = { x: c[0], y: c[1] };
  picApply(c[0], c[1], true);
});
for (const type of ['pointerup', 'pointercancel']) $('picgrid').addEventListener(type, () => { picDown = false; picLast = null; picSoon(); });
$('picgrid').addEventListener('keydown', (ev) => {   // the arrow keys move the highlighted cell, Space or Enter apply the tool there
  if (!picState) return;
  const s = picState.size, d = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[ev.key];
  if (d) { ev.preventDefault(); picCur = { x: Math.max(0, Math.min(s - 1, picCur.x + d[0])), y: Math.max(0, Math.min(s - 1, picCur.y + d[1])) }; picDraw(); }
  else if (ev.key === ' ' || ev.key === 'Enter') { ev.preventDefault(); picLast = null; picApply(picCur.x, picCur.y, false); }
});
$('picgrid').addEventListener('focus', picDraw);
$('picgrid').addEventListener('blur', picDraw);
$('picfile').addEventListener('change', async (ev) => {
  const f = ev.target.files && ev.target.files[0];
  if (!f || !picState) return;
  try {
    const bmp = await createImageBitmap(f), k = Math.min(1, 1024 / Math.max(bmp.width, bmp.height));   // (a very large photo is first drawn smaller)
    const w = Math.max(1, Math.round(bmp.width * k)), h = Math.max(1, Math.round(bmp.height * k));
    const cv = document.createElement('canvas');
    cv.width = w; cv.height = h;
    const ctx = cv.getContext('2d');
    ctx.drawImage(bmp, 0, 0, w, h);
    if (bmp.close) bmp.close();
    const data = ctx.getImageData(0, 0, w, h);
    picLoadRgba(picState, data.data, w, h);
    picChanged();
  } catch (e) {
    picUpErr = 'That file could not be read as a picture.';
    picRender();
  }
  ev.target.value = '';
});
// ---------------------------------------------------------------- end of MCOimg picture dialog

// ---------------------------------------------------------------- rendering

function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text != null) e.textContent = text;
  return e;
}
function setStatus(kind, text) { $('dot').className = 'dot ' + kind; state.statusText = text; renderStatusDetail(); }
function renderStatusDetail() {
  $('statustext').textContent = state.statusText + (state.online && state.rxCount ? ' · ' + state.rxCount + ' packets heard' : '')
    + (state.saveFail ? ' · history not saved, retrying' : '');
}
function showBanner(text, btn, fn) {
  $('bannertext').textContent = text;
  $('bannerbtn').hidden = !btn;
  $('bannerbtn').textContent = btn || '';
  $('bannerbtn').onclick = fn || null;
  $('banner').className = 'show';
}
function hideBanner() { $('banner').className = ''; }
function updateTitle() {
  const n = Object.entries(state.convs).reduce((a, [id, c]) => a + (state.mutes.has(id) ? 0 : c.unread || 0), 0);
  document.title = (n ? '(' + n + ') ' : '') + ((state.self && state.self.name) || 'MeshCore');
}
function ago(secs) {
  if (!secs) return 'never';
  const d = nowSecs() - secs;
  if (d < 90) return 'just now';
  if (d < 5400) return Math.round(d / 60) + ' min ago';
  if (d < 129600) return Math.round(d / 3600) + ' h ago';
  return Math.round(d / 86400) + ' days ago';
}
function lastOf(id) { const c = state.convs[id]; return c && c.msgs.length ? c.msgs[c.msgs.length - 1] : null; }

function avatar(id, name, glyph) {   // a coloured disc with initials; the colour is fixed per conversation
  let h = 0;
  for (let i = 0; i < id.length; i++) h = (h * 31 + id.charCodeAt(i)) >>> 0;
  const words = name.replace(/^#/, '').trim().split(/\s+/).filter(Boolean);
  const text = glyph || (id.startsWith('ch:') ? '#' : ((words[0] || '?')[0] + (words[1] ? words[1][0] : '')).toUpperCase());
  const a = el('span', 'avatar' + (id.startsWith('c:') ? '' : ' sq'), text);
  a.style.background = 'hsl(' + (h % 360) + ' 48% 46%)';
  return a;
}
function listItem(id, name, sub) {
  const b = el('button', 'item' + (state.sel === id ? ' sel' : ''));
  const who = el('div', 'who');
  who.append(el('div', 'name', name));
  const last = lastOf(id);
  who.append(el('div', 'last', !last ? sub : last.d === 's' ? last.title : (last.d === 'o' ? 'You: ' : (last.from ? last.from + ': ' : '')) + (mcoimgSummary(last) || last.t)));
  b.append(avatar(id, name), who);
  if (state.favs.has(id)) who.firstChild.append(el('span', 'star', '★'));
  const muted = state.mutes.has(id);
  if (muted) { const q = el('span', 'mutemark', '🔕'); q.title = 'Muted'; who.firstChild.append(q); }
  const unread = state.convs[id] && state.convs[id].unread;
  if (unread) b.append(el('span', 'badge' + (muted ? ' quiet' : ''), String(unread)));
  b.onclick = () => select(id);
  return b;
}
function unreadIn(prefix) {
  let n = 0;
  for (const [id, c] of Object.entries(state.convs)) if (id.startsWith(prefix) && !state.mutes.has(id)) n += c.unread || 0;
  return n;
}
function tabOf(id) {   // the section a conversation or view is listed under
  if (isView(id)) return 'mesh';
  if (id.startsWith('ch:')) return 'channels';
  const c = state.contacts.get(id.slice(2));
  return c && c.type !== 1 ? 'mesh' : 'contacts';
}
function setTab(tab) {
  state.tab = tab;
  try { localStorage.setItem('mcweb:tab', tab); } catch (e) { }
  renderList();
  $('list').scrollTop = 0;
}
for (const b of document.querySelectorAll('#tabs button')) b.onclick = () => { $('listsearch').value = ''; state.query = ''; setTab(b.dataset.tab); };
$('listsearch').addEventListener('input', () => { state.query = $('listsearch').value.trim().toLowerCase(); renderList(); $('list').scrollTop = 0; });

function renderTabs() {
  const others = Array.from(state.contacts.values()).filter((c) => c.type !== 1);
  const unread = {
    channels: unreadIn('ch:'),
    mesh: others.reduce((n, c) => n + ((state.convs[contactId(c)] || {}).unread || 0), 0),
  };
  unread.contacts = unreadIn('c:') - unread.mesh;
  for (const b of document.querySelectorAll('#tabs button')) {
    const tab = b.dataset.tab, on = state.tab === tab;
    b.className = on ? 'on' : '';
    b.setAttribute('aria-selected', on ? 'true' : 'false');
    b.textContent = tab[0].toUpperCase() + tab.slice(1);
    if (unread[tab] > 0) b.append(el('span', 'badge', String(unread[tab])));
  }
}
function renderList() {
  const list = $('list');
  const scroll = list.scrollTop;
  list.textContent = '';
  renderTabs();
  if (!state.self) { list.append(el('div', 'empty', 'Waiting for the node…')); return; }

  const recent = (c) => { const m = lastOf(contactId(c)); return Math.max(m ? m.ts : 0, c.lastAdvert || 0); };
  // items: [conversation id, list entry]. The pinned ones go in their own section above 'before'.
  const place = (items, before) => {
    const pinned = items.filter((it) => state.favs.has(it[0]));
    if (pinned.length) {
      list.insertBefore(el('div', 'section', 'Pinned'), before);
      for (const it of pinned) list.insertBefore(it[1], before);
    }
    for (const it of items) if (!state.favs.has(it[0])) list.append(it[1]);
  };
  const all = Array.from(state.contacts.values()).sort((a, b) => recent(b) - recent(a));

  if (state.query) {   // a search looks in every section at once, by name or by the start (or any part) of a node's key
    const q = state.query, hexq = q.replace(/[^0-9a-f]/g, '');
    const hit = (c) => cname(c).toLowerCase().includes(q) || (hexq.length >= 2 && hexq.length === q.replace(/\s/g, '').length && c.hex.includes(hexq));
    const chans = state.channels.filter((ch) => ch.name && ch.name.toLowerCase().includes(q));
    const found = all.filter(hit).sort((a, b) => (hexq && b.hex.startsWith(hexq) ? 1 : 0) - (hexq && a.hex.startsWith(hexq) ? 1 : 0));
    const chats = found.filter((c) => c.type === 1), others = found.filter((c) => c.type !== 1);
    const group = (title, items) => { if (items.length) { list.append(el('div', 'section', title)); for (const it of items) list.append(it); } };
    group('Channels', chans.map((ch) => listItem(chanId(ch), ch.name, 'Channel')));
    group('Contacts', chats.map((c) => listItem(contactId(c), cname(c), 'ID ' + c.hex.slice(0, 12) + ' · heard ' + ago(c.lastAdvert))));
    group('Repeaters and other nodes', others.map((c) => listItem(contactId(c), cname(c), (TYPE_NAMES[c.type] || 'Node') + ' · ID ' + c.hex.slice(0, 12) + ' · heard ' + ago(c.lastAdvert))));
    if (!chans.length && !found.length) list.append(el('div', 'empty', 'Nothing matches "' + q + '". Only nodes this one has heard an advert from can be found.'));
    list.scrollTop = scroll;
    return;
  }
  if (state.tab === 'channels') {
    const head = el('div', 'section', 'Channels');
    const add = el('button', null, 'Add');
    add.onclick = openChannelDialog;
    head.append(add);
    list.append(head);
    const chans = state.channels.filter((ch) => ch.name);
    if (!chans.length) list.append(el('div', 'empty', 'No channels yet. Use Add to join or create one.'));
    // pinned channels first, then each named group (folded or open), then the rest under the heading
    const grouped = new Map();
    for (const ch of chans) {
      const id = chanId(ch), g = state.groups.get(id);
      if (g && !state.favs.has(id)) { if (!grouped.has(g)) grouped.set(g, []); grouped.get(g).push(ch); }
    }
    place(chans.filter((ch) => state.favs.has(chanId(ch)) || !state.groups.get(chanId(ch))).map((ch) => [chanId(ch), listItem(chanId(ch), ch.name, 'Channel')]), head);
    for (const g of Array.from(grouped.keys()).sort((a, b) => a.localeCompare(b))) {
      const members = grouped.get(g), shut = groupsShut.has(g);
      const sec = el('div', 'section'), fold = el('button', 'fold', (shut ? '▸ ' : '▾ ') + g + (shut ? ' (' + members.length + ')' : ''));
      fold.title = shut ? 'Show the channels in this group' : 'Hide the channels in this group';
      fold.setAttribute('aria-expanded', shut ? 'false' : 'true');
      fold.onclick = () => toggleGroupShut(g);
      sec.append(fold);
      const n = members.reduce((a, ch) => a + (state.mutes.has(chanId(ch)) ? 0 : (state.convs[chanId(ch)] || {}).unread || 0), 0);
      if (shut && n) sec.append(el('span', 'badge', String(n)));
      list.insertBefore(sec, head);
      if (!shut) for (const ch of members) list.insertBefore(listItem(chanId(ch), ch.name, 'Channel'), head);
    }
    if (grouped.size) head.firstChild.textContent = 'Other channels';
  } else if (state.tab === 'contacts') {
    const chats = all.filter((c) => c.type === 1);
    const head = el('div', 'section', chats.length ? chats.length + (chats.length === 1 ? ' contact' : ' contacts') : 'Contacts');
    const add = el('button', null, 'Add');
    add.onclick = () => openContactDialog(1);
    head.append(add);
    list.append(head);
    if (!chats.length) list.append(el('div', 'empty', 'No contacts yet. They appear when another node advertises; use Advertise so others can see you, or Add if you have their public key.'));
    place(chats.map((c) => [contactId(c), listItem(contactId(c), cname(c), c.lastAdvert ? 'Heard ' + ago(c.lastAdvert) : 'Added by key, not heard yet')]), head);
  } else {
    list.append(el('div', 'section', 'Tools'));
    for (const [id, [name, sub]] of Object.entries(VIEWS)) {
      const b = el('button', 'item' + (state.sel === id ? ' sel' : '')), who = el('div', 'who');
      who.append(el('div', 'name', name), el('div', 'last', sub));
      b.append(avatar(id, name, VIEWS[id][3]), who);
      b.onclick = () => selectView(id);
      list.append(b);
    }
    const others = all.filter((c) => c.type !== 1);
    const head = el('div', 'section', 'Repeaters and other nodes');
    const add = el('button', null, 'Add');
    add.onclick = () => openContactDialog(2);
    head.append(add);
    list.append(head);
    if (!others.length) list.append(el('div', 'empty', 'None heard yet.'));
    place(others.map((c) => [contactId(c), listItem(contactId(c), cname(c), (TYPE_NAMES[c.type] || 'Node') + (c.lastAdvert ? ' · heard ' + ago(c.lastAdvert) : ' · added by key, not heard yet'))]), head);
  }
  list.scrollTop = scroll;
}

function select(id) {
  state.sel = id;
  state.tab = tabOf(id);
  const c = conv(id);
  c.unread = 0;
  saveUnread();
  document.body.classList.add('conv');
  render();
  renderMsgs(true);
  updateTitle();
  if (matchMedia('(min-width: 721px)').matches) $('text').focus();
}

function renderConvHead() {
  const t = target(state.sel);
  const show = !!state.sel, view = isView(state.sel);
  $('placeholder').hidden = show;
  $('convhead').hidden = !show;
  $('msgs').hidden = !show || view;
  $('view').hidden = !view;
  $('mapview').hidden = state.sel !== 'v:map';
  $('logview').hidden = state.sel !== 'v:log';
  $('statsview').hidden = state.sel !== 'v:stats';
  $('nearview').hidden = state.sel !== 'v:near';
  $('rbview').hidden = state.sel !== 'v:route';
  document.body.classList.toggle('full', state.sel === 'v:route');
  $('convmenu').hidden = view;
  $('favbtn').hidden = !show || view;
  $('mutebtn').hidden = !show || view || !state.sel.startsWith('ch:');
  if (!$('mutebtn').hidden) {
    const off = state.mutes.has(state.sel);
    $('mutebtn').textContent = off ? '🔕' : '🔔';
    $('mutebtn').className = off ? 'on' : '';
    $('mutebtn').title = off ? 'Muted: new messages here are not counted in the badges. Click to unmute.' : 'Mute this channel';
    $('mutebtn').setAttribute('aria-label', $('mutebtn').title);
    $('mutebtn').setAttribute('aria-pressed', off ? 'true' : 'false');
  }
  if (show && !view) {
    const on = state.favs.has(state.sel);
    $('favbtn').textContent = on ? '★' : '☆';
    $('favbtn').className = on ? 'on' : '';
    $('favbtn').title = on ? 'Pinned to the top of the list. Click to unpin.' : 'Pin to the top of the list';
    $('favbtn').setAttribute('aria-pressed', on ? 'true' : 'false');
  }
  if (!show || view) {
    $('composer').hidden = true; $('note').hidden = true; renderNodeBar(null); renderRoutePanel(null);
    if (view) {
      $('convname').textContent = VIEWS[state.sel][0];
      $('convsub').textContent = VIEWS[state.sel][2];
    }
    return;
  }

  let name = 'Unknown', sub = '', note = '';
  if (t && t.ch) {
    name = t.ch.name;
    sub = t.ch.name.startsWith('#') || t.ch.secret === '8b3387e9c5cdea6ac9e5edbaa115cd72' ? 'Public channel: anyone can read it' : 'Private channel';
  } else if (t && t.c) {
    name = t.c.name || t.c.hex.slice(0, 8);
    const route = t.c.pathLen === 0xFF ? 'no known path (floods)' : (t.c.pathLen & 63) === 0 ? 'direct' : (t.c.pathLen & 63) + ' hops';
    sub = (TYPE_NAMES[t.c.type] || 'Node') + ' · ' + route + ' · heard ' + ago(t.c.lastAdvert);
    const lg = state.logins[t.c.hex];
    if (isManaged(t.c) && !(lg && lg.admin)) note = 'Log in with the admin password to send this ' + TYPE_NAMES[t.c.type].toLowerCase() + ' commands. A read-only login is enough for Status and Telemetry.';
    if (t.c.type === 3 && !lg) note = 'Log in to this room to read and post in it.';
  } else {
    sub = state.sel.startsWith('ch:') ? 'This channel was removed from the node' : 'This contact is no longer on the node';
    note = 'You can read the saved history, but not send.';
  }
  $('convname').textContent = name;
  $('convsub').textContent = sub;
  $('note').textContent = note;
  $('note').hidden = !note;
  $('composer').hidden = !!note;
  renderNodeBar(t && t.c && t.c.type !== 1 ? t.c : null);
  renderRoutePanel(t && t.c ? t.c : null);
  renderComposerState();
}
function renderComposerState() {
  $('send').disabled = !state.online;
  const t = target(state.sel);
  $('picbtn').hidden = !t || !!(t.c && isManaged(t.c));   // repeaters and sensors take commands only
  $('picbtn').disabled = !state.online;
  $('text').placeholder = !state.online ? 'Not connected' : t && t.c && isManaged(t.c) ? 'Command, for example: ver' : 'Message';
}

function statusLine(m) {
  const time = new Date(m.ts * 1000).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' });
  if (m.d === 'i') {
    const via = m.hops == null ? 'direct route' : m.hops === 0 ? 'heard directly' : m.hops + (m.hops === 1 ? ' hop' : ' hops');
    return time + ' · ' + via + (m.snr != null ? ' · SNR ' + m.snr : '');
  }
  switch (m.st) {
    case 'sending': return time + ' · sending…' + (m.attempt ? ' (try ' + (m.attempt + 1) + (m.purged ? ', stored route removed, flooding' : '') + ')' : '');
    case 'sent': return time + ' · sent' + (m.flood ? ' as a flood' : ' along the stored route') + ', waiting for confirmation' + (m.attempt ? ' (try ' + (m.attempt + 1) + (m.purged ? ', stored route removed' : '') + ')' : '');
    case 'ok': return time + ' · delivered' + (m.late ? ' (confirmed late, by an earlier try)' : m.trip ? ' in ' + (m.trip / 1000).toFixed(1) + ' s' : '') + (m.purged ? ' by flood, after the stored route failed and was removed' : '');
    case 'chsent': return time + ' · sent' + (m.sends > 1 ? ' ' + m.sends + ' times' : '')
      + (m.rep ? ' · heard ' + m.rep + (m.rep === 1 ? ' repeater' : ' repeaters') + ' pass it on' : m.quiet ? ' · no repeater was heard passing it on' : '');
    case 'unknown': return time + ' · sent, delivery not confirmed';
    default: return time + ' · ' + (String(m.cid || '').startsWith('ch:') ? 'not sent' + (m.err ? ': ' + m.err.toLowerCase() : '') : m.err || 'not delivered') + (m.purged && !m.err ? ' · the stored route got no confirmation and was removed' : '');
  }
}
// A mention is written @[name], the form the MeshCore apps use, so it shows as one there too.
function msgText(text) {
  const box = el('div'), re = /@\[([^\]]+)\]/g;
  let last = 0, hit;
  while ((hit = re.exec(text))) {
    if (hit.index > last) box.append(text.slice(last, hit.index));
    box.append(el('span', 'at', '@' + hit[1]));
    last = hit.index + hit[0].length;
  }
  if (last < text.length) box.append(text.slice(last));
  return box;
}
function replyTo(name) {
  const ta = $('text'), tag = '@[' + name + '] ';
  if (!ta.value.includes(tag.trim())) ta.value = tag + ta.value;
  onTextInput();
  ta.focus();
  ta.setSelectionRange(ta.value.length, ta.value.length);
}
function renderMsgs(toBottom) {
  const box = $('msgs');
  if (!state.sel || isView(state.sel)) return;
  const nearBottom = box.scrollHeight - box.scrollTop - box.clientHeight < 80;
  box.textContent = '';
  let day = '';
  for (const m of conv(state.sel).msgs) {
    const d = new Date(m.ts * 1000).toLocaleDateString([], { weekday: 'short', day: 'numeric', month: 'short' });
    if (d !== day) { day = d; box.append(el('div', 'day', d)); }
    if (m.d === 's') {   // something the page recorded: a login, a status or telemetry reading
      const cd = el('div', 'card');
      cd.append(el('div', 'title', m.title), el('div', 'when', new Date(m.ts * 1000).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' })));
      if (m.rows && m.rows.length) { const dl = el('dl'); infoRows(dl, m.rows); cd.append(dl); }
      box.append(cd);
      continue;
    }
    const b = el('div', 'msg' + (m.d === 'o' ? ' out' : ' in') + (m.cli ? ' cli' : ''));
    if (m.d === 'i') {
      b.title = 'Show how this message reached you';
      b.onclick = (ev) => { if (!ev.target.closest('button') && !String(getSelection())) openRoute(m); };
    }
    if (m.from) {
      const who = el('button', 'from', m.from);
      who.title = 'Contact information';
      who.onclick = () => openSender(m.from);
      b.append(who);
    }
    b.append(mcoimgBody(m) || msgText(m.t));
    if (m.d === 'i' && state.self && state.self.name && m.t.includes('@[' + state.self.name + ']')) b.classList.add('tome');
    const meta = el('div', 'meta' + (m.st === 'fail' ? ' bad' : ''), statusLine(m));
    if (m.d === 'i') { const rt = rxTag(m.rx, m.snr, m.ysnr); if (rt) meta.append(rt); }
    if (m.d === 'i' && m.from && !$('composer').hidden) {
      const reply = el('button', null, 'Reply');
      reply.title = 'Start a message addressed to ' + m.from;
      reply.onclick = () => replyTo(m.from);
      meta.append(reply);
    }
    if (m.st === 'fail' || m.st === 'unknown') { const again = el('button', null, 'Retry'); again.onclick = () => retry(m); meta.append(again); }
    // a channel message the node is still listening for (sent, nothing heard yet) can be stopped too
    const listening = m.st === 'chsent' && !m.rep && !m.quiet && String(m.cid || '').startsWith('ch:');
    if (m.ob && (m.st === 'sending' || m.st === 'sent' || listening)) { const stop = el('button', null, 'Cancel'); stop.onclick = () => cancelMsg(m); meta.append(stop); }
    b.append(meta);
    box.append(b);
  }
  if (!conv(state.sel).msgs.length) box.append(el('div', 'empty', 'No messages yet.'));
  if (toBottom || nearBottom) box.scrollTop = box.scrollHeight;
}
function render() { renderList(); renderConvHead(); updateTitle(); }

// ---------------------------------------------------------------- composer

function onTextInput() {
  const ta = $('text');
  ta.style.height = 'auto';
  ta.style.height = Math.min(ta.scrollHeight + 2, 120) + 'px';
  const n = enc.encode(ta.value).length;
  $('count').textContent = n > MAX_TEXT_BYTES - 40 ? String(MAX_TEXT_BYTES - n) : '';
  $('count').className = n > MAX_TEXT_BYTES ? 'over' : '';
}
$('text').addEventListener('input', onTextInput);
$('text').addEventListener('keydown', (ev) => { if (ev.key === 'Enter' && !ev.shiftKey && !ev.isComposing) { ev.preventDefault(); submit(); } });
$('composer').addEventListener('submit', (ev) => { ev.preventDefault(); submit(); });
$('back').onclick = () => { document.body.classList.remove('conv'); state.sel = null; render(); };
document.addEventListener('visibilitychange', () => {
  if (!document.hidden && state.sel && !isView(state.sel)) { conv(state.sel).unread = 0; saveUnread(); renderList(); updateTitle(); }
});

// ---------------------------------------------------------------- dialogs

for (const b of document.querySelectorAll('[data-close]')) b.addEventListener('click', () => b.closest('dialog').close());

$('advbtn').onclick = () => $('advdlg').showModal();
$('routebtn').onclick = () => selectView('v:route');
for (const b of document.querySelectorAll('#advdlg [data-flood]')) {
  b.onclick = async () => {
    $('advdlg').close();
    try {
      const f = await cmd([CMD.SELF_ADVERT, Number(b.dataset.flood)]);
      const was = state.statusText;
      setStatus('ok', f[0] === RESP.OK ? 'Advert sent' : 'Advert failed');
      setTimeout(() => { if (state.online) setStatus('ok', 'Connected'); else setStatus('bad', was); }, 2500);
    } catch (e) { }
  };
}

function infoRows(dl, rows) {
  dl.textContent = '';
  for (const [k, v] of rows) { dl.append(el('dt', null, k), el('dd', null, v)); }
}
$('setbtn').onclick = () => {
  if (!state.self) return;
  $('setname').value = state.self.name;
  $('setpos').value = hasPos(state.self.own) ? state.self.own.lat.toFixed(5) + ', ' + state.self.own.lon.toFixed(5) : '';
  $('setpos').placeholder = state.self.borrowed ? 'Not set: the maps are using the repeater\u2019s position' : '51.5007, -0.1246';
  $('sethash').value = String(state.device.hashMode || 0);
  renderLocChoice();
  renderRadioBox();
  $('seterr').className = 'err'; $('seterr').textContent = '';
  $('setposhost').hidden = true;
  infoRows($('info'), [
    ['Public key', toHex(state.self.pubkey)],
    ['Radio', state.self.freq.toFixed(3) + ' MHz, SF' + state.self.sf + ', BW ' + state.self.bw + ' kHz, CR ' + state.self.cr + ', ' + state.self.txPower + ' dBm'],
    ['Firmware', state.device.version + ' (' + state.device.buildDate + ')'],
    ['Hardware', state.device.model],
    ['History', 'Kept on the node: the same from every browser, and messages are saved while this page is closed'],
  ]);
  renderThemes();
  $('setdlg').showModal();
};

function renderLocChoice() {
  const self = state.self, sel = $('setloc');
  for (const o of Array.from(sel.options)) if (o.value === '1') o.remove();
  if (self.locPolicy === 1) {   // only another app can have chosen this; show it rather than hide it
    const o = el('option', null, 'Exact position, in its adverts (set from another app)');
    o.value = '1';
    sel.append(o);
  }
  sel.value = String(self.locPolicy);
  const tele = (self.telemetry >> 2) & 3;
  $('setacks').value = self.multiAcks ? '1' : '0';
  $('settries').value = String(state.routeTries);
  $('setlocnote').textContent = (self.locPolicy === 0 ? 'Now: off. This node\u2019s adverts carry no position.' : self.locPolicy === 1 ? 'Now: adverts carry the exact position.' : 'Now: adverts carry the position rounded to about ' + (self.locPolicy === 2 ? '1 km.' : '10 km.'))
    + (tele ? ' Telemetry replies can currently include the exact position; saving here turns that off.' : ' Telemetry replies never include it.')
    + ' The position above is otherwise only used to draw this page\u2019s maps. The repeater on this machine is a separate node and advertises its own position.';
}

// ---- radio settings. The radio belongs to the repeater on this machine; this node only borrows it.
// So changes are made by sending the repeater its own commands, which needs its admin login.
let radioHost = null, radioHash = '', radioBusy = false, radioCohost = '';   // radioCohost: 'on', 'off', or '' while unknown
const COHOST_NOTE = 'Both nodes use the same antenna, so a repeat reaches nobody the original did not and only uses airtime. Untick to stop it. Logging in to the repeater and managing it work either way, and new routes will no longer start with the repeater.';
async function findCohost() {   // the node knows which contact is the co-hosted repeater once it has advertised
  try { const st = await loadStats(); return st.cohost ? state.contacts.get(st.cohost) || null : null; } catch (e) { return null; }
}
// Send the repeater one command and wait for its reply. Both are kept in its conversation.
async function cliAsk(c, text, wantReply) {
  const wait = wantReply === false ? null : waitPush('cli:' + c.hex, 10000);
  if (wait) wait.catch(() => { });
  const m = { d: 'o', t: text, ts: nowSecs(), attempt: 0, cli: 1, st: 'chsent' };
  const f = await cmd(new Writer().u8(CMD.SEND_TXT).u8(1).u8(0).u32(m.ts).bytes(c.key.slice(0, 6)).str(text).done());
  if (f[0] !== RESP.SENT) throw new Error('This node could not send the command to the repeater.');
  addMsg(contactId(c), m);
  if (!wait) return '';
  try { return await wait; } catch (e) { throw new Error('The repeater did not answer "' + text + '". Its login may have lapsed: log in to it again.'); }
}
function radioFields(enabled) {
  for (const id of ['rfreq', 'rbw', 'rsf', 'rcr', 'rtx', 'rhash']) $(id).disabled = !enabled || radioBusy;
  $('rcohost').disabled = !enabled || radioBusy || !radioCohost;
  $('radioapply').disabled = !enabled || radioBusy || !state.online;
}
async function renderRadioBox() {
  const self = state.self;
  $('rfreq').value = self.freq.toFixed(3); $('rbw').value = String(self.bw); $('rsf').value = String(self.sf); $('rcr').value = String(self.cr); $('rtx').value = String(self.txPower);
  $('rhash').value = '';
  $('radioerr').className = 'err'; $('radioerr').textContent = '';
  $('radioreboot').hidden = true; $('radiologin').hidden = true;
  radioHash = ''; radioCohost = '';
  $('rcohost').checked = true;
  $('rcohostnote').textContent = COHOST_NOTE;
  radioFields(false);
  $('radionote').textContent = 'Looking for the repeater on this machine…';
  let host = await findCohost();
  if (!$('setdlg').open) return;
  const sure = !!host;   // the node itself has seen which repeater shares its radio
  if (!sure) {           // otherwise go by what was chosen here before, and offer the choice
    let picked = '';
    try { picked = localStorage.getItem(storeKey() + ':cohost') || ''; } catch (e) { }
    host = state.contacts.get(picked) || null;
    const sel = $('rhost');
    sel.textContent = '';
    const opt = (value, label) => { const o = el('option', null, label); o.value = value; sel.append(o); };
    opt('', 'Choose…');
    const reps = Array.from(state.contacts.values()).filter((c) => c.type === 2)
      .sort((a, b) => (a.pathLen === 0 ? 0 : 1) - (b.pathLen === 0 ? 0 : 1) || cname(a).localeCompare(cname(b)));
    for (const c of reps) opt(c.hex, cname(c) + (c.pathLen === 0 ? ' (direct, no repeaters in between)' : '') + ' · ' + c.hex.slice(0, 8));
    sel.value = host ? host.hex : '';
  }
  $('rhostrow').hidden = sure;
  radioHost = host;
  $('setposhost').hidden = !(host && hasPos(host));
  if (!host) {
    $('radionote').textContent = 'These belong to the repeater that owns the radio; this node uses whatever it is set to. The node has not worked out by itself which repeater that is yet (it does the first time the repeater advertises), so choose it below to change them.';
    return;
  }
  const lg = state.logins[host.hex];
  if (!(lg && lg.admin)) {
    $('radionote').textContent = 'These belong to ' + cname(host) + ', the repeater that owns the radio; this node uses whatever it is set to. Log in to it with its admin password to change them.';
    $('radiologin').hidden = false;
    return;
  }
  $('radionote').textContent = 'These belong to ' + cname(host) + ', the repeater that owns the radio, and are changed there. Frequency, bandwidth, spreading factor and coding rate must match the rest of your mesh, and only take effect when the repeater restarts.';
  radioFields(true);
  try {
    const reply = await cliAsk(host, 'get path.hash.mode'), found = /(\d)/.exec(reply);
    if (found && $('setdlg').open) { radioHash = found[1]; $('rhash').value = radioHash; }
    const rep = await cliAsk(host, 'get repeat.cohost'), state2 = /\b(on|off)\b/.exec(rep);
    if (!$('setdlg').open) return;
    if (state2) { radioCohost = state2[1]; $('rcohost').checked = radioCohost === 'on'; }
    else $('rcohostnote').textContent = 'The repeater that is running does not have this switch yet: it comes with the newer repeater build. ' + COHOST_NOTE;
    radioFields(true);
  } catch (e) { if ($('setdlg').open) $('radioerr').textContent = e.message; }
}
$('setposhost').onclick = () => {
  if (!radioHost || !hasPos(radioHost)) return;
  $('setpos').value = radioHost.lat.toFixed(5) + ', ' + radioHost.lon.toFixed(5);
  $('seterr').className = 'hint';
  $('seterr').textContent = 'Filled in from ' + cname(radioHost) + '. Press Save to keep it.';
};
$('rhost').onchange = () => {
  try { localStorage.setItem(storeKey() + ':cohost', $('rhost').value); } catch (e) { }
  renderRadioBox();
};
$('radiologin').onclick = () => { if (radioHost) { $('setdlg').close(); openLogin(radioHost); } };
$('radioapply').onclick = async () => {
  const host = radioHost, self = state.self, say = (text, ok) => { $('radioerr').className = ok ? 'hint' : 'err'; $('radioerr').textContent = text; };
  if (!host || radioBusy) return;
  const freq = Number($('rfreq').value), bw = Number($('rbw').value), sf = Number($('rsf').value), cr = Number($('rcr').value), tx = Number($('rtx').value), hash = $('rhash').value;
  if (!(freq >= 150 && freq <= 2500)) return say('The frequency must be between 150 and 2500 MHz.');
  if (!(bw >= 7 && bw <= 500)) return say('The bandwidth must be between 7 and 500 kHz.');
  if (!Number.isInteger(tx) || tx < -9 || tx > (self.maxTx || 22)) return say('The transmit power must be a whole number up to ' + (self.maxTx || 22) + ' dBm.');
  const radioChanged = Math.abs(freq - self.freq) > 0.0005 || Math.abs(bw - self.bw) > 0.0005 || sf !== self.sf || cr !== self.cr;
  const todo = [];
  if (radioChanged) todo.push('set radio ' + freq + ',' + bw + ',' + sf + ',' + cr);
  if (tx !== self.txPower) todo.push('set tx ' + tx);
  if (hash !== '' && hash !== radioHash) todo.push('set path.hash.mode ' + hash);
  const cohost = $('rcohost').checked ? 'on' : 'off';
  if (radioCohost && cohost !== radioCohost) todo.push('set repeat.cohost ' + cohost);
  if (!todo.length) return say('Nothing has been changed.', true);
  if (radioChanged && !confirm('Change the radio to ' + freq + ' MHz, ' + bw + ' kHz, SF' + sf + ', CR 4/' + cr + '?\n\nThe repeater and this node will only hear nodes using exactly the same values.')) return;
  radioBusy = true; radioFields(true);
  try {
    for (const line of todo) {
      say('Sending: ' + line, true);
      const reply = await cliAsk(host, line);
      if (!/OK/i.test(reply)) throw new Error('The repeater answered "' + reply + '" to "' + line + '".');
    }
    if (hash !== '') radioHash = hash;
    if (radioCohost) radioCohost = cohost;
    say(radioChanged ? 'Saved on the repeater. The new frequency, bandwidth, spreading factor and coding rate take effect when it restarts.' : 'Applied.', true);
    $('radioreboot').hidden = !radioChanged;
    setTimeout(() => loadSelf().catch(() => { }), 3000);   // the transmit power reaches this node through the shared radio
  } catch (e) { say(e.message); }
  radioBusy = false; radioFields(true);
};
$('radioreboot').onclick = async () => {
  if (!radioHost || !confirm('Restart the repeater now? The radio is off the air for a few seconds while it does.')) return;
  try {
    await cliAsk(radioHost, 'reboot', false);
    $('radioerr').className = 'hint';
    $('radioerr').textContent = 'Restart sent. The radio comes back by itself in a few seconds, on the new settings.';
    $('radioreboot').hidden = true;
    setTimeout(() => loadSelf().catch(() => { }), 8000);
  } catch (e) { $('radioerr').className = 'err'; $('radioerr').textContent = e.message; }
};

const THEMES = { ocean: ['Ocean', '#2563eb'], forest: ['Forest', '#15803d'], sunset: ['Sunset', '#c2410c'], grape: ['Grape', '#7c3aed'], slate: ['Slate', '#475569'] };
const darkQuery = matchMedia('(prefers-color-scheme: dark)');
function applyTheme() {
  const root = document.documentElement;
  const dark = state.mode === 'dark' || (state.mode !== 'light' && darkQuery.matches);
  root.dataset.theme = state.theme;
  root.dataset.mode = dark ? 'dark' : 'light';
  root.style.colorScheme = dark ? 'dark' : 'light';
}
function renderThemes() {
  const box = $('themes');
  box.textContent = '';
  for (const [key, [label, colour]] of Object.entries(THEMES)) {
    const b = el('button', state.theme === key ? 'on' : ''), dot = el('i');
    b.type = 'button';
    dot.style.background = colour;
    b.append(dot, label);
    b.onclick = () => { state.theme = key; try { localStorage.setItem('mcweb:theme', key); } catch (e) { } applyTheme(); renderThemes(); };
    box.append(b);
  }
  $('setmode').value = state.mode;
}
$('settries').onchange = async () => {
  const v = Number($('settries').value);
  try {
    const r = await fetch(apiUrl('/api/prefs'), { method: 'POST', body: JSON.stringify({ route_tries: v }) });
    if (!r.ok) throw new Error('refused (' + r.status + ')');
    state.routeTries = v;
    $('seterr').textContent = '';
  } catch (e) {
    $('settries').value = String(state.routeTries);
    $('seterr').textContent = 'The node did not take that setting: ' + ((e && e.message) || 'no connection');
  }
};
// The route-tries setting lives on the node. A browser that still has one of its own from before
// hands it over once, if the node has none yet.
async function loadPrefs() {
  const r = await fetch(apiUrl('/api/prefs'), { cache: 'no-store' });
  if (!r.ok) return;
  const p = await r.json();
  if (typeof p.route_tries === 'number') state.routeTries = p.route_tries;
  if (!p.set) {
    let old = null;
    try { old = localStorage.getItem('mcweb:routetries'); } catch (e) { }
    if (old !== null && /^[0345]$/.test(old)) {
      try {
        const w = await fetch(apiUrl('/api/prefs'), { method: 'POST', body: JSON.stringify({ route_tries: Number(old) }) });
        if (w.ok) { state.routeTries = Number(old); localStorage.removeItem('mcweb:routetries'); }
      } catch (e) { }
    }
  } else {
    try { localStorage.removeItem('mcweb:routetries'); } catch (e) { }
  }
  $('settries').value = String(state.routeTries);
}
$('setmode').onchange = () => { state.mode = $('setmode').value; try { localStorage.setItem('mcweb:mode', state.mode); } catch (e) { } applyTheme(); };
if (darkQuery.addEventListener) darkQuery.addEventListener('change', applyTheme);
$('setform').addEventListener('submit', async (ev) => {
  ev.preventDefault();
  const name = $('setname').value.trim();
  if (!name) { $('seterr').textContent = 'Enter a name.'; return; }
  const posText = $('setpos').value.trim(), pos = posText.split(/[,\s]+/).map(Number);
  if (posText && !(pos.length === 2 && Math.abs(pos[0]) <= 90 && Math.abs(pos[1]) <= 180)) {
    $('seterr').textContent = 'Write the position as latitude, longitude, for example 51.5007, -0.1246.'; return;
  }
  try {
    const lat = posText ? Math.round(pos[0] * 1e6) : 0, lon = posText ? Math.round(pos[1] * 1e6) : 0;
    if (lat !== Math.round(state.self.own.lat * 1e6) || lon !== Math.round(state.self.own.lon * 1e6)) {
      const g = await cmd(new Writer().u8(CMD.SET_LATLON).u32(lat).u32(lon).done());
      if (g[0] !== RESP.OK) throw new Error('The node refused the position');
    }
    // Location sharing. Whatever is chosen, the position is never given out in telemetry replies:
    // those would carry the exact one.
    const share = Number($('setloc').value), self0 = state.self;
    if (share !== 0 && !posText) throw new Error('Give this node a position before sharing a generalised one.');
    const acks = Number($('setacks').value);
    if (share !== self0.locPolicy || (self0.telemetry & 0x0C) || acks !== (self0.multiAcks ? 1 : 0)) {
      const o = await cmd([CMD.SET_OTHER, self0.manualAdd, self0.telemetry & ~0x0C, share, acks]);
      if (o[0] !== RESP.OK) throw new Error('The node refused the location or acknowledgement setting');
    }
    const mode = Number($('sethash').value);
    if (mode !== (state.device.hashMode || 0)) {
      const h = await cmd([CMD.SET_HASH_MODE, 0, mode]);
      if (h[0] !== RESP.OK) throw new Error('The node refused the path tag size');
      state.device.hashMode = mode;
    }
    const f = await cmd(new Writer().u8(CMD.SET_NAME).bytes(enc.encode(name).slice(0, 31)).done());
    if (f[0] !== RESP.OK) throw new Error('The node refused the name');
    await loadSelf();
    updateTitle();
    $('seterr').className = 'hint';
    $('seterr').textContent = 'Saved.' + (hasPos(state.self.own) ? ' This node is at ' + state.self.own.lat.toFixed(5) + ', ' + state.self.own.lon.toFixed(5) + '.'
      : state.self.borrowed ? ' No position of its own is set, so the maps use the position of the repeater on this machine.' : ' No position is set, so this node is not drawn on the maps.');
    mapFitted = false;
    renderLocChoice();
  } catch (e) { $('seterr').className = 'err'; $('seterr').textContent = e.message; }
});

function onChannelNameInput() {
  const hashtag = $('chname').value.trim().startsWith('#');
  $('chsecretrow').hidden = hashtag;
  $('chhint').textContent = hashtag ? 'Hashtag channels are public: the key comes from the name, so anyone who knows the name can read it.' : '';
}
function openChannelDialog() {
  $('chname').value = ''; $('chsecret').value = ''; $('cherr').textContent = '';
  onChannelNameInput();
  $('chdlg').showModal();
}
$('chname').addEventListener('input', onChannelNameInput);
$('chgen').onclick = () => { $('chsecret').value = toHex(crypto.getRandomValues(new Uint8Array(16))); };
$('chform').addEventListener('submit', async (ev) => {
  ev.preventDefault();
  const name = $('chname').value.trim();
  const fail = (msg) => { $('cherr').textContent = msg; };
  if (!name) return fail('Enter a name.');
  if (enc.encode(name).length > 31) return fail('That name is too long.');
  let secret;
  if (name.startsWith('#')) {
    secret = sha256(enc.encode(name)).slice(0, 16);
  } else {
    const hexKey = $('chsecret').value.trim().toLowerCase();
    if (!/^[0-9a-f]{32}$/.test(hexKey)) return fail('The key must be 32 hex characters. Generate one, or paste the key the others use.');
    if (/^0+$/.test(hexKey)) return fail('An all-zero key is not private. Generate a real one.');
    secret = fromHex(hexKey);
  }
  if (state.channels.some((c) => c.name && c.secret === toHex(secret))) return fail('That channel is already on the node.');
  const slot = state.channels.find((c) => !c.name);
  if (!slot) return fail('All ' + state.channels.length + ' channel slots are in use.');
  try {
    const f = await cmd(new Writer().u8(CMD.SET_CHANNEL).u8(slot.idx).fixed(name, 32).bytes(secret).done());
    if (f[0] !== RESP.OK) throw new Error('The node refused the channel');
    await refreshChannels();
    $('chdlg').close();
    select('ch:' + toHex(secret));
  } catch (e) { fail(e.message); }
});

// ---- add a contact by its public key
// Three things can be typed: a contact link (it carries the node's signed advert, so name, kind and
// position come with it), a whole key, or the start of one that the online directory can complete.
function acRead() {
  const t = $('ackey').value.trim();
  const link = /^meshcore:\/\/([0-9a-fA-F]{200,})$/.exec(t);
  if (link) {
    try {
      const raw = fromHex(link[1].toLowerCase()), p = parsePacket(raw);
      if (p && p.type === 4 && p.payload.length > 100) return { kind: 'link', raw, p, hex: toHex(p.payload.slice(0, 32)) };
    } catch (e) { }
    return { kind: 'bad', why: 'That link does not hold a contact.' };
  }
  if (/^meshcore:/i.test(t)) return { kind: 'bad', why: 'That link does not hold a contact.' };
  const hex = t.replace(/[\s:-]/g, '').toLowerCase();
  if (!hex) return { kind: 'empty' };
  if (!/^[0-9a-f]+$/.test(hex)) return { kind: 'bad', why: 'A key is made of the characters 0-9 and a-f only.' };
  if (hex.length > 64) return { kind: 'bad', why: 'That is ' + hex.length + ' characters; a key has 64.' };
  if (hex.length === 64) {
    if (state.self && toHex(state.self.pubkey) === hex) return { kind: 'bad', why: 'That is this node’s own key.' };
    return { kind: 'key', hex, have: state.contacts.get(hex) || null, d: dir.nodes.get(hex) || null };
  }
  const mine = Array.from(state.contacts.values()).filter((c) => c.hex.startsWith(hex));
  const known = hex.length >= 2 ? (dir.byTag.get(hex.slice(0, 2)) || []).filter((e) => e.hex.startsWith(hex) && !state.contacts.has(e.hex)) : [];
  return { kind: 'part', hex, mine, known };
}
function acShow() {
  const r = acRead(), kindOf = (x) => (TYPE_NAMES[x.type] || 'node').toLowerCase();
  let hint = '', manual = false, go = false;
  if (r.kind === 'bad') hint = r.why;
  else if (r.kind === 'link') { hint = state.contacts.has(r.hex) ? 'Already a contact: ' + cname(state.contacts.get(r.hex)) + '. Adding refreshes its details.' : 'A contact link: its name, kind and position come with it.'; go = true; }
  else if (r.kind === 'key') {
    if (r.have) hint = 'Already a contact: ' + cname(r.have) + '.';
    else if (r.d) { hint = 'On the online map as ' + (r.d.name || 'an unnamed node') + ' (' + kindOf(r.d) + '). Its name and position will be used.'; go = true; }
    else { hint = (dir.nodes.size ? 'Not on the online map near here, so' : 'The online map is not loaded, so') + ' give it a name and say what it is. The node cannot check a key typed by hand: a wrong character gives a contact that never answers.'; manual = true; go = true; }
  } else if (r.kind === 'part') {
    if (r.known.length === 1 && r.hex.length >= 4) { hint = 'The online map has one match: ' + (r.known[0].name || 'unnamed') + ' (' + kindOf(r.known[0]) + ', ' + r.known[0].hex.slice(0, 12) + '…). Add adds that one.'; go = true; }
    else if (r.known.length > 1) hint = r.known.length + ' nodes on the online map start with that' + (r.known.length <= 4 ? ': ' + r.known.map((e) => e.name || e.hex.slice(0, 8)).join(', ') : '') + '. Type more of the key.';
    else if (r.mine.length) hint = 'Already a contact: ' + r.mine.slice(0, 3).map(cname).join(', ') + '.';
    else hint = r.hex.length + ' of 64 characters. ' + (dir.nodes.size ? 'Nothing on the online map near here starts with that, so the whole key is needed.' : 'The whole key is needed.');
  }
  $('achint').textContent = hint;
  $('acmanual').hidden = !manual;
  $('acgo').disabled = !go;
  return r;
}
function openContactDialog(type) {
  $('ackey').value = ''; $('acname').value = ''; $('actype').value = String(type || 1); $('acerr').textContent = '';
  acShow();
  $('acdlg').showModal();
  if (!dir.nodes.size && !dir.off) loadDirectory().then(() => { if ($('acdlg').open) acShow(); });
}
$('ackey').addEventListener('input', () => { $('acerr').textContent = ''; acShow(); });
async function acSubmit() {
  const r = acShow(), fail = (msg) => { $('acerr').textContent = msg; $('acgo').disabled = false; };
  const full = (extra) => 'The node’s contact list is full (' + state.contacts.size + ' contacts)' + (extra || '.');
  $('acgo').disabled = true;
  try {
    let hex = r.hex, made = null;
    if (r.kind === 'link') {
      if (!(await importAdvert(r.raw, r.p)) && !state.contacts.has(hex)) return fail('The node did not accept that link: its signature does not check out, or the contact list is full.');
      made = state.contacts.get(hex);
    } else if ((r.kind === 'key' && r.d) || (r.kind === 'part' && r.known.length === 1 && r.hex.length >= 4)) {
      const d = r.kind === 'key' ? r.d : r.known[0];
      hex = d.hex;
      made = await dirImport(d);
      if (!made) return fail('The node did not take the entry from the online map. Its contact list may be full (' + state.contacts.size + ' contacts).');
    } else if (r.kind === 'key' && !r.have) {
      const name = $('acname').value.trim();
      if (!name) return fail('Give it a name.');
      if (enc.encode(name).length > 31) return fail('That name is too long.');
      // path length 0xFF: no route known yet, so the first message goes out as a flood and learns one
      const frame = new Writer().u8(CMD.ADD_CONTACT).bytes(fromHex(hex)).u8(Number($('actype').value)).u8(0).u8(0xFF).bytes(new Uint8Array(64))
        .fixed(name, 32).u32(0).u32(0).u32(0).done();
      let f = await cmd(frame);
      if (f[0] === RESP.ERR && f[1] === 3) {
        if (!(await makeRoom(name))) return fail(full(', so it could not be stored.'));
        f = await cmd(frame);
      }
      if (f[0] !== RESP.OK) return fail(f[0] === RESP.ERR && f[1] === 3 ? full() : 'The node refused the contact (error ' + (f[0] === RESP.ERR ? f[1] : '?') + ').');
      await refreshContacts();
      made = state.contacts.get(hex);
    } else if (r.kind === 'key' && r.have) made = r.have;
    else return fail('Enter a whole key or a contact link.');
    if (!made) return fail('The node answered, but the contact is not in its list.');
    $('acdlg').close();
    select(contactId(made));
  } catch (e) { fail(e.message || 'That did not work.'); }
}
$('acform').addEventListener('submit', (ev) => { ev.preventDefault(); acSubmit(); });

$('convmenu').onclick = () => openDetails(state.sel);
$('favbtn').onclick = () => { if (state.sel && !isView(state.sel)) toggleFav(state.sel); };
$('mutebtn').onclick = () => { if (state.sel && state.sel.startsWith('ch:')) toggleMute(state.sel); };
// Details for a conversation. It need not be the open one: a sender's name in a channel leads here too.
function openDetails(id) {
  const t = target(id);
  const acts = $('detactions');
  acts.textContent = '';
  const action = (label, fn) => { const b = el('button', null, label); b.onclick = async () => { $('detdlg').close(); try { await fn(); } catch (e) { } }; acts.append(b); };
  let pos = null;   // a node whose position the dialog should show on a small map
  const forget = () => {
    forgetConv(id);
    if (state.sel === id) { state.sel = null; document.body.classList.remove('conv'); }
    render();
  };

  if (t && t.ch) {
    $('detname').textContent = t.ch.name;
    const grp = state.groups.get(id) || '';
    infoRows($('detinfo'), [['Secret key', t.ch.secret], ['Slot', String(t.ch.idx)], ['Group', grp || 'none'],
      ['Muted', state.mutes.has(id) ? 'yes: its new messages are not counted in the badges' : 'no'], ['Pinned', state.favs.has(id) ? 'yes' : 'no']]);
    action(state.favs.has(id) ? 'Unpin from the top of the list' : 'Pin to the top of the list', async () => { toggleFav(id); });
    action(state.mutes.has(id) ? 'Unmute this channel' : 'Mute this channel', async () => { toggleMute(id); });
    for (const g of Array.from(new Set(state.groups.values())).sort((a, b) => a.localeCompare(b))) if (g !== grp) action('Move to the group "' + g + '"', async () => { setGroup(id, g); });
    if (grp) action('Take out of the group "' + grp + '"', async () => { setGroup(id, ''); });
    const row = el('div', 'grprow'), name = el('input'), put = el('button', null, 'Put in this group');
    name.id = 'detgroup'; name.type = 'text'; name.maxLength = 24; name.placeholder = 'New group name'; name.autocomplete = 'off';
    name.setAttribute('aria-label', 'New group name');
    put.id = 'detgroupgo';
    put.onclick = () => { if (!groupName(name.value)) return; setGroup(id, name.value); $('detdlg').close(); };
    row.append(name, put);
    acts.append(row);
    action('Remove this channel from the node', async () => {
      if (!confirm('Remove channel "' + t.ch.name + '" and its history?')) return;
      await cmd(new Writer().u8(CMD.SET_CHANNEL).u8(t.ch.idx).fixed('', 32).bytes(new Uint8Array(16)).done());
      await refreshChannels();
      forget();
    });
  } else if (t && t.c) {
    $('detname').textContent = t.c.name || t.c.hex.slice(0, 8);
    infoRows($('detinfo'), [['Type', TYPE_NAMES[t.c.type] || 'Node'], ['Public key', t.c.hex], ['Last advert', t.c.lastAdvert ? new Date(t.c.lastAdvert * 1000).toLocaleString() : 'never'],
      ['Position', hasPos(t.c) ? t.c.lat.toFixed(5) + ', ' + t.c.lon.toFixed(5) : 'not shared']]);
    if (state.sel !== id) action(t.c.type === 1 ? 'Open the chat with this contact' : 'Open this node', async () => { select(id); });
    if (t.c.type !== 1) action(state.logins[t.c.hex] ? 'Log in again…' : 'Log in to this node…', async () => { openLogin(t.c); });
    action('Trace the route to this node…', async () => { openTrace(t.c); });
    if (hasPos(t.c)) { action('Show on the full map', async () => { selectView('v:map'); focusMap(t.c); }); pos = t.c; }
    action('Forget the route (next message floods)', async () => {
      await cmd(new Writer().u8(CMD.RESET_PATH).bytes(t.c.key).done());
      await refreshContacts();
    });
    action('Remove this contact from the node', async () => {
      if (!confirm('Remove "' + (t.c.name || 'this contact') + '" and its history?')) return;
      await cmd(new Writer().u8(CMD.REMOVE_CONTACT).bytes(t.c.key).done());
      await refreshContacts();
      forget();
    });
  } else {
    $('detname').textContent = 'Saved history';
    infoRows($('detinfo'), []);
    action('Delete this history', async () => { forget(); });
  }
  $('detmap').hidden = true; $('detmaplink').hidden = true;
  $('detroute').hidden = true; $('detroute').textContent = '';
  advertRouteFor = null;
  $('detdlg').showModal();
  if (pos) showMiniMap(pos);
  if (t && t.c) showAdvertRoute(t.c).catch(() => { });   // the way its latest advert got here, without being asked
}

// ---------------------------------------------------------------- message route

const kmBetween = (a, b) => {
  const k = Math.PI / 180, x = (b.lon - a.lon) * k * Math.cos((a.lat + b.lat) * k / 2), y = (b.lat - a.lat) * k;
  return Math.sqrt(x * x + y * y) * 6371;
};
// Turn the recorded hop names back into repeaters. A hop is the first byte or so of a key, so
// several repeaters can match; then the one nearest the next hop towards us is the likely one.
function resolveRoute(m) {
  const size = (m.ps || 1) * 2, hops = [];
  for (let i = 0; i + size <= m.path.length; i += size) hops.push({ hex: m.path.slice(i, i + size) });
  const reps = Array.from(state.contacts.values()).filter(forwards);
  let next = state.self && hasPos(state.self) ? state.self : null;
  for (let i = hops.length - 1; i >= 0; i--) {
    // repeaters this node has as contacts, then the ones only the online map knows of
    const h = hops[i], cand = reps.filter((c) => c.hex.startsWith(h.hex))
      .concat((dir.byTag.get(h.hex.slice(0, 2)) || []).filter((e) => forwards(e) && e.hex.startsWith(h.hex) && !state.contacts.has(e.hex)));
    h.count = cand.length;
    if (cand.length === 1) h.c = cand[0];
    else if (cand.length > 1 && next) {
      // a one-byte tag fits dozens of repeaters on the online map: guess only among the ones this node has heard
      const pool = h.hex.length < 4 ? cand.filter((c) => state.contacts.has(c.hex)) : cand;
      const near = pool.filter(hasPos).sort((a, b) => kmBetween(a, next) - kmBetween(b, next))[0];
      if (near && kmBetween(near, next) < 150) { h.c = near; h.guess = true; }
    }
    if (h.c && hasPos(h.c)) next = h.c;
    h.dir = !!h.c && !state.contacts.has(h.c.hex);   // known only from the online map
  }
  return hops;
}
const routeMaps = {};   // one small map per place a route is drawn: element id -> { map, layer }
// points: { lat, lon, name, cls, off } in travel order; 'off' marks one to show but leave out of the line
async function drawRouteOn(id, points, wanted) {
  try { await loadLeaflet(); } catch (e) { return; }
  if (!wanted()) return;
  $(id).hidden = false;
  let rm = routeMaps[id];
  if (!rm) {
    const m = L.map(id).setView([20, 0], 2);
    baseTiles().addTo(m);
    rm = routeMaps[id] = { map: m, layer: L.layerGroup().addTo(m) };
  }
  rm.map.invalidateSize();
  rm.layer.clearLayers();
  const line = points.filter((p) => !p.off).map((p) => [p.lat, p.lon]), all = points.map((p) => [p.lat, p.lon]);
  if (line.length > 1) L.polyline(line, { className: 'rline' }).addTo(rm.layer);
  for (const p of points) {
    L.circleMarker([p.lat, p.lon], { radius: 7, className: 'mk mk-' + p.cls })
      .bindTooltip(el('span', null, p.name), { permanent: true, direction: 'top', offset: [0, -6] }).addTo(rm.layer);
  }
  if (all.length > 1) rm.map.fitBounds(L.latLngBounds(all).pad(0.3), { maxZoom: 14 }); else if (all.length) rm.map.setView(all[0], 12);
}
const hopLabel = (h) => (h.c ? (h.guess ? 'probably ' : '') + cname(h.c) + ' (' + h.hex + (h.dir ? ', from the online map' : '') + ')' : h.hex + (h.count > 1 ? ' (one of ' + h.count + ' known repeaters)' : ' (unknown repeater)'));
const hopPoint = (h) => ({ lat: h.c.lat, lon: h.c.lon, name: (h.guess ? '? ' : '') + cname(h.c), cls: h.dir ? 'dir' : 'rep' });
// someone the node has no contact for, looked up on the online map: by whole key, or by a name only one node there uses
function dirByName(name) {
  if (!name || !dir.nodes.size) return null;
  const m = Array.from(dir.nodes.values()).filter((e) => e.name === name);
  return m.length === 1 ? m[0] : null;
}

// The route of a packet from the log, as far as it can be told: who sent it (adverts say; other
// packets only if their one-byte source matches a single contact) and the repeaters in its path.
function packetRoute(e) {
  const p = e.p;
  if (!p || p.type === 9) return null;   // a trace keeps signal readings where the path would be
  const d = p.payload, flood = p.route === 0 || p.route === 1;
  let origin = null, originName = 'sender';
  if (p.type === 4 && d.length >= 101) {
    const c = state.contacts.get(toHex(d.slice(0, 32))) || dir.nodes.get(toHex(d.slice(0, 32)));
    originName = c ? cname(c) : toHex(d.slice(0, 4));
    if ((d[100] & 0x10) && d.length >= 109) {
      const dv = new DataView(d.buffer, d.byteOffset + 101, 8);
      origin = { lat: dv.getInt32(0, true) / 1e6, lon: dv.getInt32(4, true) / 1e6 };
    } else if (c) origin = c;
  } else if ((p.type <= 2 || p.type === 8) && d.length >= 2) {
    const m = Array.from(state.contacts.values()).filter((c) => c.hex.startsWith(toHex([d[1]])));
    if (m.length === 1) { origin = m[0]; originName = 'probably ' + cname(m[0]); }
  }
  // a flood path runs from the sender towards us; a direct path lists the hops still ahead, nearest first
  let hex = p.hops.map(toHex);
  if (!flood) hex = hex.reverse();
  let hops = hex.length ? resolveRoute({ path: hex.join(''), ps: p.hops[0].length }) : [];
  if (!flood) hops = hops.reverse();
  const points = [], me = state.self && hasPos(state.self) ? { lat: state.self.lat, lon: state.self.lon, name: 'This node', cls: 'self' } : null;
  const type = PKT_TYPES[p.type] || 'Packet';
  let text;
  if (flood) {
    if (origin && hasPos(origin)) points.push({ lat: origin.lat, lon: origin.lon, name: originName, cls: 'chat' });
    for (const h of hops) if (h.c && hasPos(h.c)) points.push(hopPoint(h));
    if (me) points.push(me);
    text = type + ': ' + [originName].concat(hops.map(hopLabel), ['this node']).join(' → ');
  } else {
    if (me) points.push(Object.assign({ off: true }, me));
    for (const h of hops) if (h.c && hasPos(h.c)) points.push(hopPoint(h));
    text = type + ', on a direct route: ' + (hops.length ? 'still to pass ' + hops.map(hopLabel).join(' → ') : 'on its last hop') + '.';
  }
  return { points, text };
}

function openRoute(m) {
  const t = target(m.cid);
  const named = m.from ? Array.from(state.contacts.values()).filter((c) => c.name === m.from) : t && t.c ? [t.c] : [];
  const who = named.length === 1 ? named[0] : null;
  const rows = [['From', m.from || (who ? cname(who) : 'Unknown')],
    ['Sent', new Date(m.ts * 1000).toLocaleString() + (m.snr != null ? ' · heard here at SNR ' + m.snr + ' dB' : '')]];
  if (m.rx === 'y') rows.push(['Antenna', 'Heard only by the Yagi (SNR ' + dbf(m.ysnr != null ? m.ysnr : m.snr) + ' dB' + (m.yrssi != null ? ', RSSI ' + m.yrssi + ' dBm' : '') + '): turn Yagi mode on before replying.']);
  else if (m.rx === 'b') rows.push(['Antenna', 'Heard by both: vertical SNR ' + dbf(m.snr) + ' dB, Yagi SNR ' + dbf(m.ysnr) + ' dB' + (m.yrssi != null ? ' (Yagi RSSI ' + m.yrssi + ' dBm)' : '') + '.']);
  if (who) {
    rows.push(['Contact', (TYPE_NAMES[who.type] || 'Node') + ' · key ' + who.hex.slice(0, 16) + '…'],
      ['Last advert', who.lastAdvert ? new Date(who.lastAdvert * 1000).toLocaleString() : 'never'],
      ['Position', hasPos(who) ? who.lat.toFixed(5) + ', ' + who.lon.toFixed(5) : 'not shared']);
  } else if (m.from) {
    rows.push(['Contact', named.length ? named.length + ' contacts share this name, so it is not certain which one sent it' : 'Not recorded: this node has not heard an advert from anyone with this name']);
  }
  // not a contact, but the online map may have exactly one node of that name
  const mapped = !who && !named.length ? dirByName(m.from) : null;
  if (mapped) {
    rows.push(['Online map', (TYPE_NAMES[mapped.type] || 'Node') + ' of this name · key ' + mapped.hex.slice(0, 16) + '…' + (mapped.lastAdvert ? ' · reported ' + ago(mapped.lastAdvert) : '')
      + '. A name is not proof: anyone can use it.'],
      ['Position', hasPos(mapped) ? mapped.lat.toFixed(5) + ', ' + mapped.lon.toFixed(5) + ' (from the online map)' : 'not shared']);
  }

  const hops = m.path ? resolveRoute(m) : null, missing = [], points = [];
  const label = hopLabel;
  let route;
  if (m.hops == null) route = 'It came along a direct route, which does not record the repeaters it used.';
  else if (m.hops === 0) route = 'Heard first-hand from the sender: no repeaters in between.';
  else if (!hops) route = m.hops + (m.hops === 1 ? ' repeater' : ' repeaters') + ', but which ones was not recorded for this message. Newer messages have it.';
  else route = 'Sender → ' + hops.map(label).join(' → ') + ' → this node';
  rows.push(['Route', route]);
  infoRows($('rtinfo'), rows);

  if (who && hasPos(who)) points.push({ lat: who.lat, lon: who.lon, name: cname(who), cls: 'chat' });
  else if (mapped && hasPos(mapped)) points.push({ lat: mapped.lat, lon: mapped.lon, name: '? ' + m.from, cls: 'dir' });
  else missing.push('the sender');
  for (const h of hops || []) {
    if (h.c && hasPos(h.c)) points.push(hopPoint(h));
    else missing.push(h.c ? cname(h.c) : h.hex);
  }
  if (state.self && hasPos(state.self)) points.push({ lat: state.self.lat, lon: state.self.lon, name: 'This node', cls: 'self' });
  else missing.push('this node (set its position in Settings)');
  $('rtnote').textContent = (points.length ? 'The line joins the points whose position is known, in order. ' : '')
    + (missing.length ? 'Not on the map, no position known: ' + missing.join(', ') + '.' : '')
    + (hops && hops.some((h) => h.guess) ? ' "Probably" marks a hop tag shared by several repeaters; the one nearest the next hop was picked.' : '')
    + ((hops && hops.some((h) => h.dir)) || mapped ? ' Dashed circles and "from the online map" mark nodes this radio has not heard an advert from: their names and positions come from the online node directory.' : '');
  if (mapped) {
    const b = el('button', null, 'Add ' + m.from + ' as a contact');
    b.onclick = async () => { b.disabled = true; const c = await dirImport(mapped); $('rtdlg').close(); if (c) openDetails(contactId(c)); };
    setTimeout(() => $('rtactions').append(b), 0);
  }

  const acts = $('rtactions');
  acts.textContent = '';
  if (who) {
    const b = el('button', null, 'Contact details');
    b.onclick = () => { $('rtdlg').close(); openDetails(contactId(who)); };
    acts.append(b);
  }
  $('rtmap').hidden = true;
  $('rtdlg').showModal();
  if (points.length) drawRouteOn('rtmap', points, () => $('rtdlg').open);
}

// A name on a channel message is only what the sender typed into their node: channel messages
// carry no key. So this looks the name up among the contacts, and says so when it cannot be sure.
function openSender(name) {
  const found = Array.from(state.contacts.values()).filter((c) => c.name === name);
  if (found.length === 1) { openDetails(contactId(found[0])); return; }
  const acts = $('detactions');
  acts.textContent = '';
  $('detname').textContent = name;
  $('detmap').hidden = true; $('detmaplink').hidden = true;
  if (!found.length) {
    infoRows($('detinfo'), [['Contact', 'No known contact has this name. It appears here once that node advertises and this node hears it.']]);
  } else {
    infoRows($('detinfo'), [['Contact', found.length + ' contacts share this name. Channel messages do not say which one sent them.']]);
    for (const c of found) {
      const b = el('button', null, (TYPE_NAMES[c.type] || 'Node') + ' · ' + c.hex.slice(0, 12) + ' · heard ' + ago(c.lastAdvert));
      b.onclick = () => { $('detdlg').close(); openDetails(contactId(c)); };
      acts.append(b);
    }
  }
  $('detdlg').showModal();
}

let miniMap = null, miniMark = null;
async function showMiniMap(c) {
  const link = $('detmaplink'), a = el('a', null, 'Open this position in OpenStreetMap');
  a.href = 'https://www.openstreetmap.org/?mlat=' + c.lat + '&mlon=' + c.lon + '#map=14/' + c.lat + '/' + c.lon;
  a.target = '_blank'; a.rel = 'noopener';
  link.textContent = ''; link.append(a); link.hidden = false;
  try { await loadLeaflet(); } catch (e) { return; }   // no internet for the map: the link still works
  if (!$('detdlg').open) return;
  $('detmap').hidden = false;
  if (!miniMap) {
    miniMap = L.map('detmap', { zoomControl: false, attributionControl: true });
    baseTiles().addTo(miniMap);
  }
  if (miniMark) miniMark.remove();
  miniMap.invalidateSize();
  miniMap.setView([c.lat, c.lon], 13);
  miniMark = L.circleMarker([c.lat, c.lon], { radius: 8, className: 'mk mk-' + (c.type === 1 ? 'chat' : forwards(c) ? 'rep' : 'other') }).addTo(miniMap);
}
async function focusMap(c) {   // centre the full map on one node
  try { await loadLeaflet(); } catch (e) { return; }
  await showMap();
  if (map) { mapFitted = true; map.setView([c.lat, c.lon], 14); }
}

// ---------------------------------------------------------------- start

try { state.key = localStorage.getItem('mcweb:key') || ''; } catch (e) { }
try {
  const th = localStorage.getItem('mcweb:theme'), mo = localStorage.getItem('mcweb:mode');
  if (th && THEMES[th]) state.theme = th;
  if (mo === 'light' || mo === 'dark') state.mode = mo;
} catch (e) { }
applyTheme();
try { const t = localStorage.getItem('mcweb:tab'); if (t === 'contacts' || t === 'mesh') state.tab = t; } catch (e) { }
render();
checkAuthThenConnect();
setInterval(() => { if (state.online) { renderList(); renderConvHead(); } }, 60000);   // keep "heard N min ago" fresh
</script>
</body>
</html>
)MCWEB"
