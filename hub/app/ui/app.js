// AI Buddy Hub UI. Vanilla JS, no build step. In Tauri it talks to the Rust core (invoke + "link" events);
// in a plain browser it runs a demo mock so the screens can be rendered and compared without the app.
const $ = (s) => document.querySelector(s);
const T = window.__TAURI__;
const invoke = T ? T.core.invoke : mockInvoke;
const listen = T ? T.event.listen : mockListen;

const MODS = [
  ["DialKit", "#72", "Brillo y volumen del Mac desde el bisel", true],
  ["Trackpad / Puntero", "#27", "Puntero del Mac moviendo el aparato", true],
  ["Mando HY300", "nuevo", "El aparato como mando BLE del proyector", true],
  ["Tailscale", "#85", "Resumen de la red en el aparato", true],
  ["Terminal", "#83", "Comandos cortos, acciones críticas piden toque", false],
  ["Lector", "#84", "Texto largo en el aparato", false],
  ["Chat", "#32", "Beeper por dentro: avisos cortos", false],
  ["Home Automation", "#33", "Escenas de casa", false],
];
$("#mods").innerHTML = MODS.map(([n, i, s, on]) =>
  `<div class="row"><span class="lbl">${n} <span class="pill">${i}</span><span class="sub">${s}</span></span><input type="checkbox" class="sw" ${on ? "checked" : ""} aria-label="${n}"></div>`).join("");

// navigation (no animation when switching by keyboard: Emil's rule for frequent actions)
let byKey = false;
document.addEventListener("keydown", () => (byKey = true));
document.addEventListener("pointerdown", () => (byKey = false));
function show(v) {
  document.querySelectorAll(".nav").forEach((b) => (b.dataset.v === v ? b.setAttribute("aria-current", "page") : b.removeAttribute("aria-current")));
  document.querySelectorAll(".view").forEach((s) => { s.classList.toggle("on", s.id === "v-" + v); s.style.animation = byKey ? "none" : ""; });
}
document.querySelectorAll(".nav").forEach((b) => b.addEventListener("click", () => show(b.dataset.v)));

function toast(t) { const e = $("#toast"); e.textContent = t; e.classList.add("on"); clearTimeout(toast.h); toast.h = setTimeout(() => e.classList.remove("on"), 1800); }
function log(t) { const e = $("#log"); e.textContent = (new Date().toTimeString().slice(0, 8) + "  " + t + "\n" + e.textContent).slice(0, 2000); }

const st = { conn: false, up: false, paired: false, peer: "", bat: null };
function render() {
  const dot = (el, c) => (el.className = "dot " + c);
  $("#t-link").textContent = st.up ? "Puente OK" : st.conn ? "Conectado · sin sesión" : "Sin enlace";
  dot($("#d-link"), st.up ? "ok" : st.conn ? "wait" : "bad");
  $("#t-pair").textContent = st.paired ? "Emparejado" : "Sin emparejar";
  dot($("#d-pair"), st.paired ? "ok" : "");
  $("#t-peer").textContent = st.paired ? st.peer || "AI Buddy" : "—";
  $("#t-bat").textContent = st.bat == null ? "—" : st.bat + " %";
  $("#b-bat").style.width = (st.bat || 0) + "%";
  $("#pill-t").textContent = st.up ? "Puente OK" : "Sin enlace";
  dot($("#pill-dot"), st.up ? "ok" : "bad");
  $("#foot-link").textContent = st.up ? "Puente OK · simulador" : "Sin enlace";
}

listen("link", (e) => {
  const m = e.payload;
  if (m.kind === "conn") { st.conn = m.on; if (!m.on) st.up = false; }
  if (m.kind === "pairing") st.paired = m.paired, st.peer = m.peer || "";
  if (m.kind === "sas") { const s = $("#sas"); s.classList.remove("idle"); s.innerHTML = m.sas.map((n) => `<span>${String(n).padStart(2, "0")}</span>`).join(""); $("#sas-hint").textContent = "Esperando el toque en el aparato…"; step(2); }
  if (m.kind === "paired") { toast("Emparejado · clave en el Llavero"); step(3, true); $("#sas-hint").textContent = "Emparejado"; }
  if (m.kind === "pair_failed") { toast("No coincidió · intenta de nuevo"); step(0); $("#sas").classList.add("idle"); $("#sas-hint").textContent = "Intento cancelado; la clave anterior sigue igual"; }
  if (m.kind === "session") st.up = m.up;
  if (m.kind === "msg") {
    log(m.ty + " " + m.kv.map(([k, v]) => k + "=" + v).join(" "));
    const g = Object.fromEntries(m.kv);
    if (m.ty === "bat" || m.ty === "state") st.bat = +(g.bat ?? g.p);
  }
  render();
});
function step(n, done) { ["#st1", "#st2", "#st3"].forEach((s, i) => { $(s).className = "step" + (i + 1 === n ? " on" : i + 1 < n || done ? " done" : ""); }); }

function openPatio(command) {
  if (T) return invoke(command).catch((error) => toast(String(error)));
  window.open("https://ai-buddy-patio.lovable.app", "_blank", "noopener,noreferrer");
}
$("#b-patio").onclick = () => openPatio("open_patio");
$("#b-patio-browser").onclick = () => openPatio("open_patio_browser");
$("#b-connect").onclick = async () => { try { await invoke("connect_sim", { port: 7421 }); } catch (e) { toast(String(e)); } };
$("#b-hello").onclick = () => invoke("hello").catch((e) => toast(String(e)));
$("#b-pair").onclick = () => { step(1); invoke("pair").catch((e) => toast(String(e))); };
$("#b-unpair").onclick = () => invoke("unpair").then(() => toast("Aparato olvidado"));
document.querySelectorAll("[data-k]").forEach((b) => b.addEventListener("click", () => invoke("send_remote", { key: b.dataset.k }).then(() => log("→ hid " + b.dataset.k)).catch((e) => toast(String(e)))));

// static example QR (decorative, not a real code)
(function qr() {
  let s = "", r = 7;
  const fin = (x, y) => `<rect x="${x}" y="${y}" width="7" height="7" fill="#1D1D1F"/><rect x="${x + 1}" y="${y + 1}" width="5" height="5" fill="#fff"/><rect x="${x + 2}" y="${y + 2}" width="3" height="3" fill="#1D1D1F"/>`;
  for (let y = 0; y < 29; y++) for (let x = 0; x < 29; x++) { r = (r * 1103515245 + 12345) & 0x7fffffff; if ((r >> 16) & 1 && !((x < 8 && y < 8) || (x > 20 && y < 8) || (x < 8 && y > 20))) s += `<rect x="${x}" y="${y}" width="1" height="1" fill="#1D1D1F"/>`; }
  $("#qr").innerHTML = `<rect width="29" height="29" fill="#fff"/>` + s + fin(0, 0) + fin(22, 0) + fin(0, 22);
})();

// ---- browser demo mock (no Tauri) ----
function mockListen(_ev, cb) { mockListen.cb = cb; return Promise.resolve(() => {}); }
function mockInvoke(cmd, args) {
  const emit = (p, ms = 0) => setTimeout(() => mockListen.cb && mockListen.cb({ payload: p }), ms);
  if (cmd === "connect_sim") { emit({ kind: "conn", on: true }); emit({ kind: "pairing", paired: true, peer: "AI Buddy (sim)" }, 50); emit({ kind: "session", up: true }, 120); emit({ kind: "msg", ty: "state", kv: [["bat", "84"], ["vol", "50"]] }, 160); }
  if (cmd === "pair") emit({ kind: "sas", sas: [3, 7, 41] }, 200);
  if (cmd === "send_remote") emit({ kind: "msg", ty: "hid", kv: [["k", args.key]] }, 30);
  return Promise.resolve();
}
const q = new URLSearchParams(location.search);
if (!T && q.get("demo")) { mockInvoke("connect_sim"); if (q.get("v")) setTimeout(() => show(q.get("v")), 10); if (q.get("v") === "emparejar") setTimeout(() => { step(2); mockInvoke("pair"); }, 20); if (q.get("v") === "mando") ["up", "ok", "back", "vol_up"].forEach((k, i) => setTimeout(() => mockInvoke("send_remote", { key: k }), 30 + i * 10)); }
render();
// screenshot / measurement helpers for the design comparison (browser only)
if (!T && q.get("shot")) { const s = document.createElement("style"); s.textContent = "*{transition:none!important;animation:none!important}"; document.head.appendChild(s); }
if (!T && q.get("measure")) setTimeout(() => {
  const m = {};
  const cs = (sel, props) => { const e = document.querySelector(sel); if (!e) return; const c = getComputedStyle(e), r = e.getBoundingClientRect(); m[sel] = Object.fromEntries([["w", r.width], ["h", r.height], ...props.map((p) => [p, c[p]])]); };
  cs(".side", ["paddingTop", "paddingLeft", "backgroundColor"]);
  cs(".nav[aria-current]", ["paddingLeft", "borderRadius", "fontSize", "fontWeight"]);
  cs(".chip", ["borderRadius"]);
  cs(".row", ["paddingTop", "paddingLeft", "minHeight"]);
  cs(".card", ["borderRadius", "borderTopColor"]);
  cs(".group-t", ["fontSize", "fontWeight", "color"]);
  cs(".titlebar h1", ["fontSize", "fontFamily"]);
  cs(".view.on", ["paddingTop", "paddingLeft"]);
  cs(".sw", ["borderRadius", "backgroundColor"]);
  cs(".row .sub", ["fontSize"]);
  cs(".seg", ["borderRadius", "backgroundColor"]);
  cs(".sas", ["fontSize", "color"]);
  cs("body", ["fontSize", "fontFamily", "backgroundColor"]);
  const pre = document.createElement("pre"); pre.id = "measure"; pre.textContent = JSON.stringify(m); document.body.appendChild(pre);
}, 300);
