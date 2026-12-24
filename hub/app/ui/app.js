"use strict";

const $ = selector => document.querySelector(selector);
const all = selector => document.querySelectorAll(selector);
const tauri = window.__TAURI__;
const state = { connected: false, paired: false, up: false, battery: null, code: null };
const historyLines = [];
let batteryTimer;

function error(message) {
  $("#error").textContent = String(message);
  $("#error").hidden = false;
  $("main").scrollTop = 0;
}

function view(name) {
  const target = name === "diagnostics" ? "settings" : name;
  for (const section of all("section")) section.hidden = section.id !== target;
  for (const button of all("nav button")) {
    if (button.dataset.action === target) {
      button.setAttribute("aria-current", "page");
      $("#title").textContent = button.textContent.trim();
    } else button.removeAttribute("aria-current");
  }
  $("main").scrollTop = 0;
  if (name === "diagnostics") $("#diagnostics").focus();
}

function render() {
  const { connected, paired, up, path, code, battery } = state;
  $("#status").dataset.state = up ? "online" : connected ? "waiting" : "offline";
  $("#status").textContent = up ? "Session active" : connected ? "Simulator connected" : "Disconnected";
  $("#summary").textContent = up ? "The simulator link is active."
    : !connected ? "Start ab-sim on this Mac, then connect."
    : paired ? "Waiting for a session. Reconnect from Device if needed." : "Open Device to pair the simulator.";
  $("#session").textContent = up ? "Active" : "Inactive";
  for (const label of all("[data-pairing]")) label.textContent = paired ? "Paired" : "Not paired";
  for (const button of all('[data-action="connect_sim"]')) button.hidden = connected;
  $("#connected").hidden = $("#manage").hidden = !connected;
  $("#transport").textContent = connected ? "Connected" : "";
  $("#path").textContent = path || "Unavailable";
  $('[data-action="pair"]').disabled = !connected;
  $('[data-action="hello"]').disabled = !connected || !paired;
  $('[data-action="unpair"]').disabled = !paired;
  $(".code").hidden = !code;
  $("#sas").textContent = code ? code.map(n => String(n).padStart(2, "0")).join(" ") : "";
  $("#battery").hidden = battery === null;
  $("#battery span").textContent = battery === null ? "" : battery + "%";
}

function link(event) {
  let detail;
  switch (event.kind) {
    case "conn":
      state.connected = event.on;
      state.up = false;
      state.code = state.battery = null;
      detail = event.on ? "Simulator connected" : "Simulator disconnected";
      break;
    case "pairing":
      state.paired = event.paired;
      state.code = null;
      if (!event.paired) state.up = false;
      detail = event.paired ? "Paired" : "Unpaired";
      break;
    case "sas":
      state.code = event.sas;
      view("device");
      detail = "Pairing code received";
      break;
    case "pair_failed":
      state.code = null;
      detail = "Pairing failed. Try again.";
      error(detail);
      break;
    case "session":
      state.up = event.up;
      detail = event.up ? "Session active" : "Session inactive: " + event.why;
      if (!event.up && !["pairing", "reconnecting"].includes(event.why)) error(detail);
      break;
    case "msg": {
      detail = event.ty + " " + event.kv.map(([k, v]) => k + "=" + v).join(" ");
      const fields = Object.fromEntries(event.kv);
      const value = fields.bat ?? fields.p;
      if (["bat", "state"].includes(event.ty) && /^\d{1,3}$/.test(value) && Number(value) <= 100) {
        state.battery = Number(value);
        clearTimeout(batteryTimer);
        batteryTimer = setTimeout(() => { state.battery = null; render(); }, 60000);
      }
      break;
    }
    default: return;
  }
  if (!state.up) state.battery = null;
  const line = new Date().toLocaleTimeString() + "  " + detail;
  $("#last").textContent = line;
  historyLines.unshift(line);
  if (historyLines.length > 100) historyLines.pop();
  $("#log").textContent = historyLines.join("\n");
  render();
}

async function action(name, args = {}) {
  $("#error").hidden = true;
  if (["overview", "device", "settings", "diagnostics"].includes(name)) return view(name);
  if (name === "pair" || name === "hello") view("device");
  if (name === "connect_sim") args = { port: 7421 };
  try {
    await tauri.core.invoke(name, args);
  } catch (e) {
    error(e);
  }
}

async function initialize() {
  if (!tauri) throw new Error("Open AI Buddy Hub on your Mac to use these controls.");
  await tauri.event.listen("link", e => link(e.payload));
  await tauri.event.listen("hub-action", e => action(e.payload));
  await tauri.event.listen("hub-error", e => error(e.payload));
  Object.assign(state, await tauri.core.invoke("hub_status"));
  render();
  for (const button of all("[data-action]")) {
    button.addEventListener("click", () => action(button.dataset.action));
  }
  $("form").addEventListener("submit", e => {
    e.preventDefault();
    action("open_dm", { agentId: $("#agent").value });
  });
}

initialize().catch(e => {
  for (const control of all("button, input")) control.disabled = true;
  $("#status").textContent = "Unavailable";
  $("#summary").textContent = "Simulator status unavailable.";
  error(e);
});
