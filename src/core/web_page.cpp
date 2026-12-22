#include "core/http_server.hpp"

namespace c2 {

// Control page served by the headset. Pure HTML/CSS/JS, no external resources
// (the PC / phone viewing it may not have internet access).
const char* kIndexHtml = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Camera2 Quest</title>
<style>
:root{--bg:#0f1115;--panel:#181b22;--line:#2a2f3a;--text:#e8eaf0;--mute:#8d94a5;--accent:#4ea1ff;--ok:#4cc38a;--bad:#ff6b6b;color-scheme:dark}
@media (prefers-color-scheme:light){:root{--bg:#f3f4f7;--panel:#fff;--line:#d9dce3;--text:#171a21;--mute:#5d6577;--accent:#1b6fe0;--ok:#168a55;--bad:#d33;color-scheme:light}}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--text);font:15px/1.4 system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
header{display:flex;align-items:center;gap:12px;padding:12px 16px;border-bottom:1px solid var(--line);flex-wrap:wrap}
h1{font-size:17px;margin:0;font-weight:650}
#status{font-size:13px;color:var(--mute)}
#status b{color:var(--ok);font-weight:600}
main{display:grid;grid-template-columns:minmax(0,1.6fr) minmax(300px,1fr);gap:16px;padding:16px;max-width:1400px;margin:0 auto}
@media (max-width:860px){main{grid-template-columns:1fr}}
.card{background:var(--panel);border:1px solid var(--line);border-radius:12px;padding:14px}
#tabs{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:12px}
.tab{border:1px solid var(--line);background:transparent;color:var(--text);padding:6px 12px;border-radius:999px;cursor:pointer;font:inherit}
.tab[aria-selected=true]{background:var(--accent);border-color:var(--accent);color:#fff}
.tab.off::after{content:" \00b7 off";color:var(--mute);font-size:12px}
.tab[aria-selected=true].off::after{color:#ffffffb0}
#view{position:relative;background:#000;border-radius:8px;overflow:hidden;aspect-ratio:16/9;display:flex;align-items:center;justify-content:center}
#view img{width:100%;height:100%;object-fit:contain;display:block}
#hint{position:absolute;inset:0;display:flex;align-items:center;justify-content:center;color:#9aa;text-align:center;padding:20px;font-size:14px;pointer-events:none}
.row{display:grid;grid-template-columns:120px 1fr 64px;gap:8px;align-items:center;margin:8px 0}
.row label{color:var(--mute);font-size:13px}
.row output{font-variant-numeric:tabular-nums;text-align:right;font-size:13px}
input[type=range]{width:100%;accent-color:var(--accent)}
select,input[type=text]{background:var(--bg);color:var(--text);border:1px solid var(--line);border-radius:8px;padding:6px 8px;font:inherit;width:100%}
h2{font-size:12px;letter-spacing:.06em;text-transform:uppercase;color:var(--mute);margin:16px 0 4px;font-weight:600}
h2:first-child{margin-top:0}
.chk{display:inline-flex;gap:6px;align-items:center;margin:4px 12px 4px 0;font-size:14px}
.btns{display:flex;gap:8px;flex-wrap:wrap;margin-top:12px}
.act{display:inline-block;text-decoration:none;background:var(--bg);color:var(--text);border:1px solid var(--line);border-radius:8px;padding:7px 12px;font:inherit;cursor:pointer}
.act:hover{border-color:var(--accent)}
.danger:hover{border-color:var(--bad);color:var(--bad)}
a{color:var(--accent)}
.small{font-size:12px;color:var(--mute)}
</style>
</head>
<body>
<header>
  <h1>Camera2 Quest</h1>
  <span id="status">connecting…</span>
</header>
<main>
  <section class="card">
    <div id="tabs" role="tablist"></div>
    <div id="view"><img id="img" alt="Live camera view"><div id="hint"></div></div>
    <div class="btns">
      <a class="act" id="snap" target="_blank">Snapshot (JPEG)</a>
      <button class="act" id="reload" type="button">Reload configs from disk</button>
    </div>
    <p class="small" id="info"></p>
  </section>
  <section class="card" id="panel"></section>
</main>
<script>
"use strict";
const $ = (s) => document.querySelector(s);
let state = null, current = null, pending = {}, timer = null;

const ctl = {
  FOV:{min:3,max:140,step:.1,label:"Field of view"},
  renderScale:{min:.2,max:3,step:.1,label:"Render scale"},
  fpsLimit:{min:0,max:90,step:1,label:"FPS limit (0 = default)"},
  smoothPosition:{min:.1,max:50,step:.1,label:"Position smoothing"},
  smoothRotation:{min:.1,max:50,step:.1,label:"Rotation smoothing"}
};
const vec = [["x",-10,10,.01],["y",-5,10,.01],["z",-10,10,.01]];
const rotv = [["x",0,360,.5],["y",0,360,.5],["z",0,360,.5]];

function api(path, body) {
  return fetch(path, body === undefined ? {} : {method:"POST", body: JSON.stringify(body)}).then(r => r.json());
}
function queue(patch) {
  const merge = (a, b) => { for (const k in b) a[k] = (b[k] && typeof b[k] === "object") ? merge(a[k] || {}, b[k]) : b[k]; return a; };
  merge(pending, patch);
  clearTimeout(timer);
  timer = setTimeout(async () => {
    const p = pending; pending = {};
    await api("/api/cam/" + encodeURIComponent(current), p);
    refresh(false);
  }, 90);
}

function slider(label, val, min, max, step, onchange) {
  const row = document.createElement("div"); row.className = "row";
  const l = document.createElement("label"); l.textContent = label;
  const i = document.createElement("input"); i.type = "range"; i.min = min; i.max = max; i.step = step; i.value = val;
  const o = document.createElement("output"); o.textContent = (+val).toFixed(step < 1 ? 2 : 0);
  i.oninput = () => { o.textContent = (+i.value).toFixed(step < 1 ? 2 : 0); onchange(+i.value); };
  row.append(l, i, o);
  return row;
}
function select(label, val, options, onchange) {
  const row = document.createElement("div"); row.className = "row";
  const l = document.createElement("label"); l.textContent = label;
  const s = document.createElement("select");
  for (const o of options) { const e = document.createElement("option"); e.value = e.textContent = o; s.append(e); }
  s.value = val; s.onchange = () => onchange(s.value);
  row.append(l, s, document.createElement("span"));
  return row;
}
function check(label, val, onchange) {
  const l = document.createElement("label"); l.className = "chk";
  const c = document.createElement("input"); c.type = "checkbox"; c.checked = !!val; c.onchange = () => onchange(c.checked);
  l.append(c, document.createTextNode(label));
  return l;
}
function heading(t) { const h = document.createElement("h2"); h.textContent = t; return h; }

function render() {
  const cam = state.cameras.find(c => c.name === current);
  const tabs = $("#tabs"); tabs.textContent = "";
  for (const c of state.cameras) {
    const b = document.createElement("button");
    b.className = "tab" + (c.active ? "" : " off"); b.textContent = c.name; b.role = "tab";
    b.setAttribute("aria-selected", c.name === current);
    b.onclick = () => { current = c.name; setStream(); render(); };
    tabs.append(b);
  }
  const panel = $("#panel"); panel.textContent = "";
  if (!cam) { panel.textContent = "No camera."; return; }

  panel.append(heading("Camera"));
  panel.append(select("Type", cam.type, ["FirstPerson","Positionable","Attached"], v => queue({type:v})));
  for (const k of ["FOV","renderScale","fpsLimit"]) { const c = ctl[k]; panel.append(slider(c.label, cam[k], c.min, c.max, c.step, v => queue({[k]:v}))); }

  panel.append(heading("Offset position"));
  for (const [a,mn,mx,st] of vec) panel.append(slider(a.toUpperCase(), cam.targetPos[a], mn, mx, st, v => queue({targetPos:{[a]:v}})));
  panel.append(heading("Offset rotation"));
  for (const [a,mn,mx,st] of rotv) panel.append(slider(a.toUpperCase(), cam.targetRot[a], mn, mx, st, v => queue({targetRot:{[a]:v}})));

  if (cam.type !== "Positionable") {
    panel.append(heading("Smoothing"));
    for (const k of ["smoothPosition","smoothRotation"]) { const c = ctl[k]; panel.append(slider(c.label, cam[k], c.min, c.max, c.step, v => queue({[k]:v}))); }
  }

  panel.append(heading("Visibility"));
  panel.append(select("Walls", cam.visible.Walls, ["Visible","Transparent","Hidden"], v => queue({visible:{Walls:v}})));
  panel.append(select("Notes", cam.visible.Notes, ["Visible","Hidden"], v => queue({visible:{Notes:v}})));
  panel.append(select("Avatar", cam.visible.Avatar, ["Visible","Hidden","ForceVisibleInFP"], v => queue({visible:{Avatar:v}})));
  const box = document.createElement("div");
  for (const k of ["Debris","UI","Floor","CutParticles","Sabers","EverythingElse"])
    box.append(check(k, cam.visible[k], v => queue({visible:{[k]:v}})));
  panel.append(box);

  panel.append(heading("Scenes where this camera is active"));
  const sb = document.createElement("div");
  for (const s of state.scenes) sb.append(check(s, cam.scenes.includes(s), v => queue({scenes:{[s]:v}})));
  panel.append(sb);

  panel.append(heading("Stream (this page)"));
  panel.append(slider("Width (px)", cam.stream.width, 160, 1280, 16, v => queue({stream:{width:v}})));
  panel.append(slider("Max FPS", cam.stream.fps, 1, 30, 1, v => queue({stream:{fps:v}})));
  panel.append(slider("JPEG quality", cam.stream.quality, 20, 100, 1, v => queue({stream:{quality:v}})));

  const b = document.createElement("div"); b.className = "btns";
  const add = document.createElement("button"); add.className = "act"; add.textContent = "Add camera";
  add.onclick = async () => { const r = await api("/api/cmd", {cmd:"add"}); await refresh(false); if (r.name) { current = r.name; render(); setStream(); } };
  const del = document.createElement("button"); del.className = "act danger"; del.textContent = "Delete this camera";
  del.onclick = async () => { if (confirm("Delete camera " + current + "?")) { await api("/api/cmd", {cmd:"delete", name:current}); current = null; await refresh(true); } };
  b.append(add, del); panel.append(b);
}

function setStream() {
  const img = $("#img");
  if (!current) { img.removeAttribute("src"); return; }
  const url = "/stream/" + encodeURIComponent(current) + ".mjpg?_=" + Date.now();
  img.src = url;
  $("#snap").href = "/snapshot/" + encodeURIComponent(current) + ".jpg";
  const cam = state && state.cameras.find(c => c.name === current);
  $("#hint").textContent = cam && !cam.active ? "This camera is not active in the current scene (" + state.currentScene + ")." : "";
}

async function refresh(full) {
  try {
    const s = await api("/api/state");
    state = s;
    if (!current || !s.cameras.some(c => c.name === current)) { current = s.cameras.length ? s.cameras[0].name : null; full = true; }
    $("#status").innerHTML = "<b>connected</b> · scene: " + s.currentScene + " · " + s.cameras.filter(c => c.active).length + " active camera(s)";
    $("#info").textContent = "Streaming costs headset performance, so frames are only encoded while this page is open. Camera2 Quest " + s.version + ".";
    if (full) { render(); setStream(); }
    else {
      // keep the sliders the user is dragging, only refresh tab state
      const cam = s.cameras.find(c => c.name === current);
      $("#hint").textContent = cam && !cam.active ? "This camera is not active in the current scene (" + s.currentScene + ")." : "";
      document.querySelectorAll(".tab").forEach((t, i) => t.classList.toggle("off", !s.cameras[i].active));
    }
  } catch (e) { $("#status").textContent = "disconnected — retrying…"; }
}

$("#reload").onclick = async () => { await api("/api/cmd", {cmd:"reload"}); refresh(true); };
$("#img").onerror = () => setTimeout(() => state && setStream(), 2000);
refresh(true);
setInterval(() => refresh(false), 2000);
</script>
</body>
</html>
)HTML";

}  // namespace c2
