"use strict";
const $ = (selector) => document.querySelector(selector);
const all = (selector) => [...document.querySelectorAll(selector)];
const native = window.__TAURI__;
const invoke = (name, args) => native.core.invoke(name, args);
const sections = {
  overview: ["Overview", "M3 3h7v7H3zM14 3h7v7h-7zM3 14h7v7H3zM14 14h7v7h-7z"],
  device: ["Device", "M6 5h12v14H6zM10 9h4v6h-4zM9 2v3m6-3v3M9 19v3m6-3v3M3 9h3m-3 6h3M18 9h3m-3 6h3"],
  tailscale: [
    "Tailscale",
    "M9 5a3 3 0 1 0 6 0 3 3 0 1 0-6 0M2 18a3 3 0 1 0 6 0 3 3 0 1 0-6 0M16 18a3 3 0 1 0 6 0 3 3 0 1 0-6 0M6 15l5-7m2 0 5 7M8 18h8",
  ],
  mcps: ["MCPs", "M8 3v6m8-6v6M5 9h14v2a7 7 0 0 1-14 0zM12 18v4"],
  agents: ["Agents", "M3 4h18v16H3zM7 9l3 3-3 3m6 0h4"],
  settings: ["Settings", "M3 7h5m4 0h9M3 17h10m4 0h4M8 5h4v4H8zM13 15h4v4h-4z"],
};
const titles = {
  device: "ESP32 Device",
  tailscale: "Tailscale",
  mcps: "Local MCPs",
  agents: "Local Agents & Watcher",
};
const state = {};
let hubUrl = $("#hubUrl").value;
let serialBusy = false;
function node(tag, text, cls) {
  const el = document.createElement(tag);
  if (text != null) el.textContent = text;
  if (cls) el.className = cls;
  return el;
}
function icon(path) {
  const ns = "http://www.w3.org/2000/svg";
  const svg = document.createElementNS(ns, "svg");
  svg.setAttribute("viewBox", "0 0 24 24");
  svg.setAttribute("class", "icon");
  svg.setAttribute("aria-hidden", "true");
  const line = document.createElementNS(ns, "path");
  line.setAttribute("d", path);
  svg.append(line);
  return svg;
}
function error(message = "") {
  $("#error").textContent = String(message);
  $("#error").hidden = !message;
}
function bind(el, fn) {
  el.onclick = async () => {
    error();
    try {
      await fn();
    } catch (e) {
      error(e);
    }
  };
}
function view(id) {
  for (const section of all("section")) section.hidden = section.id !== id;
  for (const btn of all("nav button")) {
    if (btn.dataset.id === id) btn.setAttribute("aria-current", "page");
    else btn.removeAttribute("aria-current");
  }
  $("h1").textContent = sections[id][0];
  $("#content").scrollTop = 0;
  if (id !== "device") $("#token").value = "";
}
function status(text, active) {
  return node("span", text, "status " + (active == null ? "" : active ? "good" : "warn"));
}
function metric(label, value) {
  const row = node("span", label, "metric");
  row.append(node("b", value ?? "Unavailable"));
  return row;
}
function table(target, columns, rows, empty) {
  if (!rows.length) return target.replaceChildren(node("p", empty));
  const t = node("table");
  const head = t.createTHead().insertRow();
  columns.forEach((c) => head.append(node("th", c)));
  const body = t.createTBody();
  for (const values of rows) {
    const row = body.insertRow();
    for (const v of values) row.insertCell().append(v ?? "Unavailable");
  }
  target.replaceChildren(t);
}
function summary(id, label, active, metrics) {
  const card = $("#card-" + id);
  const title = node("span", null, "card-title");
  title.append(icon(sections[id][1]), titles[id], icon("M9 6l6 6-6 6"));
  card.replaceChildren(
    title,
    status(state[id] ? label : native ? "Checking…" : "Mac access required", active),
    ...metrics.map(([k, v]) => metric(k, state[id] ? v : "Unavailable")),
  );
}
function device() {
  const data = state.device;
  const ports = data?.ports ?? [];
  const select = $("#port");
  const was = select.value;
  select.replaceChildren(...ports.map((p) => new Option(p.label + " · " + p.path, p.path)));
  if (ports.some((p) => p.path === was)) select.value = was;
  if (!ports.length) select.add(new Option("No USB serial ports detected", ""));
  select.disabled = !ports.length || serialBusy;
  $("#cli").disabled = select.disabled;
  $("#firmware").textContent = data?.firmware.version ?? "Not detected locally";
  $("#fwPath").textContent = data?.firmware.path ?? "";
  summary("device", ports.length ? "USB detected" : "No USB device", data && !!ports.length, [[
    "Serial ports",
    ports.length,
  ], ["Local firmware", data?.firmware.version]]);
}
function tailscale() {
  const t = state.tailscale;
  $("#self").replaceChildren(
    status(t?.backend_state ?? "Unavailable", t?.connected),
    metric("Hostname", t?.self_hostname),
    metric("MagicDNS", t?.self_dns_name),
    metric("IPv4", t?.self_ipv4),
    metric("Tailnet", t?.tailnet_name),
  );
  if (t?.error) $("#self").append(node("p", t.error));
  table(
    $("#peers"),
    ["Name", "OS", "IPv4", "Status"],
    (t?.peers ?? []).map(
      (
        p,
      ) => [p.host_name || p.dns_name, p.os, p.ipv4, status(p.online ? "Online" : "Offline", p.online)],
    ),
    "No peers available.",
  );
  summary("tailscale", t?.backend_state, t?.connected, [["This Mac", t?.self_ipv4], [
    "Online peers",
    t && !t.error ? t.online_peers_count + " of " + t.total_peers_count : null,
  ]]);
}
function mcps() {
  const m = state.mcps;
  const count = m?.runtime.count;
  const runtime = count == null ? "Unavailable" : count + " running";
  $("#runtime").replaceChildren(
    node("h2", "patio-mcp-stdio.mjs"),
    status(runtime, count == null ? null : count > 0),
  );
  $("#sources").replaceChildren();
  for (const name of ["Cursor", "Claude", "Codex"]) {
    const group = node("article");
    const rows = m?.servers.filter((s) => s.source === name.toLowerCase()) ?? [];
    const list = node("div");
    table(
      list,
      ["Server", "Transport", "Binary"],
      rows.map((s) => [s.name, s.transport, s.command ?? "Unspecified"]),
      m?.errors.includes(name.toLowerCase()) ? "Cannot read configuration." : "No servers detected.",
    );
    group.append(node("h2", name), list);
    $("#sources").append(group);
  }
  summary(
    "mcps",
    m?.errors.length ? "Partial access" : m?.servers.length ? "Configured" : "No servers",
    m && (!m.errors.length && m.servers.length > 0),
    [["Configured servers", m?.servers.length], ["Patio runtime", runtime]],
  );
}
function agents() {
  const a = state.agents;
  const w = a?.watcher;
  const list = a?.agents ??
    ["codex", "claude", "cursor-agent", "agy", "orca", "hermes"].map((name) => ({ name }));
  $("#tools").replaceChildren(...list.map((tool) => {
    const card = node("article");
    card.append(
      node("strong", tool.name),
      status(!a ? "Unavailable" : tool.installed ? "Installed" : "Missing", tool.installed),
    );
    if (tool.installed) card.append(node("small", tool.version || "Version unavailable"));
    return card;
  }));
  const loaded = !w ? "Unavailable" : w.loaded ? "Loaded" : "Not loaded";
  $("#watcher").replaceChildren(
    status(loaded, w?.loaded),
    metric("Process ID", w?.pid),
    metric("Last exit status", w?.last_exit_status),
    metric("Autoreply folder", w && (w.exists ? "Found" : "Missing")),
  );
  $("#runPoll").disabled = !w?.can_poll;
  $("#restart").disabled = !w?.can_restart;
  $("#tail").textContent = w?.logs.join("\n") || "No recent activity.";
  summary("agents", w?.loaded ? "Watcher loaded" : "Watcher unavailable", w?.loaded, [[
    "Installed CLIs",
    list.filter((t) => t.installed).length + " of " + list.length,
  ], ["Last exit status", w?.last_exit_status]]);
}
const render = { device, tailscale, mcps, agents };
const load = {
  device: async () => {
    const [ports, firmware] = await Promise.all([
      invoke("list_serial_ports"),
      invoke("get_firmware_info"),
    ]);
    return { ports, firmware };
  },
  tailscale: () => invoke("get_tailscale_status"),
  mcps: () => invoke("list_local_mcps"),
  agents: () => invoke("get_local_agents"),
};
const pending = new Map();
async function refresh(id) {
  if (id === "all") return Promise.all(Object.keys(load).map(refresh));
  if (pending.has(id)) return pending.get(id);
  const btn = $('[data-refresh="' + id + '"]');
  btn.disabled = true;
  $('[data-refresh="all"]').disabled = true;
  const task = load[id]().then((data) => {
    state[id] = data;
    render[id]();
  }).catch((e) => {
    delete state[id];
    render[id]();
    $("#card-" + id + " .status").replaceChildren("Refresh failed");
    error(e);
  }).finally(() => {
    pending.delete(id);
    btn.disabled = false;
    $('[data-refresh="all"]').disabled = !!pending.size;
  });
  pending.set(id, task);
  return task;
}
function log(id, text) {
  const box = $(id);
  const old = box.dataset.active ? box.textContent + "\n" : "";
  box.dataset.active = "true";
  box.textContent = (old + new Date().toLocaleTimeString() + "  " + text).slice(-16000);
  box.scrollTop = box.scrollHeight;
}
async function send(key) {
  const port = $("#port").value;
  if (!port || serialBusy) return error(serialBusy ? "Serial port busy." : "Select a USB serial port.");
  let secretArg = null;
  if (key === "url") secretArg = $("#url").value.trim();
  if (key === "dm" && (!$("#agent").value.trim() || !$("#message").value.trim())) {
    return error("Enter an agent ID and message.");
  }
  if (key === "dm") secretArg = $("#agent").value.trim() + " " + $("#message").value.trim();
  if (key === "token") {
    secretArg = $("#token").value;
    $("#token").value = "";
  }
  serialBusy = true;
  $("#cli").disabled = $("#port").disabled = true;
  const command = "patio " + key;
  log("#serial", command + (key === "token" ? " [REDACTED]" : ""));
  try {
    const result = await invoke("send_serial_command", { port, command, secretArg });
    log("#serial", key === "token" ? "Token sent [REDACTED]" : result || "No response.");
  } catch (e) {
    log("#serial", key === "token" ? "Token send failed [REDACTED]" : String(e));
  } finally {
    serialBusy = false;
    device();
  }
}
let sim = {};
function simulator() {
  $("#simState").textContent = !native ? "Mac access required" : [
    sim.connected ? "Connected" : "Disconnected",
    sim.paired ? "Paired" : "Unpaired",
    sim.up ? "Session active" : "Session inactive",
  ].join(" · ");
  $("#connect_sim").disabled = !native || sim.connected;
  $("#pair").disabled = !sim.connected;
  $("#hello").disabled = !sim.connected || !sim.paired;
  $("#unpair").disabled = !sim.paired;
}
function link(e) {
  if (e.kind === "conn") {
    sim.connected = e.on;
    sim.up = false;
  }
  if (e.kind === "session") sim.up = e.up;
  if (e.kind === "pairing") {
    sim.paired = e.paired;
    if (!e.paired) sim.up = false;
  }
  if (e.kind === "sas") {
    $("#sas").textContent = "Compare on simulator: " +
      e.sas.map((n) => String(n).padStart(2, "0")).join(" ");
  } else if (["pair_failed", "conn", "pairing", "session"].includes(e.kind)) $("#sas").textContent = "";
  log("#protocol", [e.kind, e.why ?? e.ty ?? e.on ?? e.paired ?? e.up].join(" "));
  simulator();
}
async function menu(id) {
  error();
  if (id in sections) return view(id);
  if (id === "diagnostics") {
    view("settings");
    $("#diagnostics").scrollIntoView();
    return;
  }
  view("device");
  if (id === "ports" || !state.device) await refresh("device");
  if (["status", "poll"].includes(id)) await send(id);
}
async function start() {
  for (const [id, [name, path]] of Object.entries(sections)) {
    const btn = node("button");
    btn.dataset.id = id;
    btn.append(icon(path), name);
    bind(btn, () => view(id));
    $("nav").append(btn);
    if (id in titles) {
      const card = node("button", null, "summary");
      card.id = "card-" + id;
      bind(card, () => view(id));
      $("#cards").append(card);
      render[id]();
    }
  }
  view("overview");
  simulator();
  $("#preview").hidden = !!native;
  for (const btn of all(".web")) {
    bind(
      btn,
      () =>
        native
          ? invoke("open_external", { url: hubUrl })
          : window.open(hubUrl, "_blank", "noopener,noreferrer"),
    );
  }
  for (const btn of all("[data-refresh]")) {
    btn.disabled = !native;
    bind(btn, () => refresh(btn.dataset.refresh));
  }
  $("#tokenForm").onsubmit = (e) => {
    e.preventDefault();
    if (native) send("token").catch(() => error("Token send failed [REDACTED]"));
  };
  if (!native) return;
  for (const btn of all("[data-send]")) bind(btn, () => send(btn.dataset.send));
  bind($("#useIp"), async () => {
    await refresh("tailscale");
    const t = state.tailscale;
    if (!t?.connected || !t.self_ipv4) return error("Connect Tailscale to use this Mac's address.");
    let url;
    try {
      url = new URL($("#url").value);
    } catch {
      url = new URL("http://" + t.self_ipv4);
    }
    if (!["http:", "https:"].includes(url.protocol)) return error("Use an HTTP or HTTPS device URL.");
    url.hostname = t.self_ipv4;
    url.username = url.password = "";
    $("#url").value = url.href;
  });
  for (
    const [selector, command] of [["#runPoll", "run_patio_poll_now"], [
      "#restart",
      "restart_patio_watcher",
    ]]
  ) {
    bind($(selector), async () => {
      $("#runPoll").disabled = $("#restart").disabled = true;
      $("#result").textContent = "Working…";
      try {
        const result = await invoke(command);
        $("#result").textContent = result.status +
          (result.exit_code == null ? "" : " · Exit " + result.exit_code);
      } catch (e) {
        $("#result").textContent = String(e);
      } finally {
        await refresh("agents");
      }
    });
  }
  for (const id of ["connect_sim", "pair", "hello", "unpair"]) {
    bind($("#" + id), () => invoke(id, id === "connect_sim" ? { port: 7421 } : {}));
  }
  bind($("#save"), async () => {
    const url = $("#hubUrl").value.trim();
    await invoke("save_web_hub_url", { url });
    hubUrl = url;
    $("#saved").textContent = "Saved. Opens in your default browser.";
  });
  await Promise.all([
    native.event.listen("hub-action", (e) => menu(e.payload).catch(error)),
    native.event.listen("hub-error", (e) => error(e.payload)),
    native.event.listen("link", (e) => link(e.payload)),
    refresh("all"),
    invoke("hub_status").then((data) => {
      sim = data;
      simulator();
    }),
    invoke("get_web_hub_url").then((url) => {
      hubUrl = $("#hubUrl").value = url;
      $("#hubUrl").disabled = $("#save").disabled = false;
    }),
  ]);
}
start().catch(error);
