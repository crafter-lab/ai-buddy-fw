/* AI Buddy Desktop App (1.0.0) · Frontend Controller
 * Platform-independent UI logic over Tauri 2 IPC. Strict CSP compliant (no inline styles).
 */
(() => {
  "use strict";

  const invoke = window.__TAURI__?.core?.invoke;
  const listen = window.__TAURI__?.event?.listen;
  const $ = (id) => document.getElementById(id);

  const VIEW_TITLES = {
    wizard: "Configurar AI Buddy",
    device: "Dispositivo",
    remote_control: "Control remoto",
    mac_controls: "Controles del Mac",
    agents: "Agentes y Patio",
    usage: "Usage",
    patio: "Patio & Bridge",
    apps_mcp: "Apps y MCP",
    approvals: "Aprobaciones",
    listen: "Escuchar",
    notifications: "Notificaciones",
    settings: "Ajustes",
  };

  const STEP_NAMES = {
    scan: "Buscar el AI Buddy",
    connect: "Conectar por Bluetooth",
    encrypt: "PIN de Bluetooth (macOS)",
    pair: "Solicitar emparejado al aparato",
    sas: "Confirmar los 3 números en el aparato",
    keychain: "Guardar clave en el Llavero",
  };

  const appState = {
    currentView: "device",
    patioBridge: { enabled: true, listening: false, port: 7435, lan_ip: "", tailscale_ip: "", bridge_url: "", tailscale_url: "", patio_web_url: "https://ai-buddy-patio.lovable.app", prefer_tailscale: false, token_set: false, token_prefix: "", serial_ports: [], total_unread_dms: 0, requests_served: 0, last_device_poll: "" },
    patioFrameLoadedUrl: "",
    patioDmThread: { unread: 0, messages: [] },
    patioApprovals: { pending: [], history: [] },
    wizardDismissed: false,
    wizardActive: false,
    wizardStep: 1,
    initialStatusLoaded: false,
    snap: {
      app_version: "1.0.0",
      platform_os: "macos",
      vibrancy_enabled: false,
      bridge_ok: false,
      bridge_version: "-",
      endpoints: [],
      last_seen_device: "",
      ble_running: false,
      ble_status: "",
      autostart_enabled: false,
      modules: [],
      sessions: [],
    },
    link: {
      mode: "real",
      virtual_dropped: false,
      state: "unpaired",
      conn: false,
      via: "",
      paired: false,
      up: false,
      pairing: false,
      reconnecting: false,
      manual_disconnect: false,
      fail_streak: 0,
      battery: null,
      charging: false,
      low_battery: false,
      peer_fw: "",
      min_fw: "0.6.2-a",
      fw_compatible: null,
      last_error_code: null,
      last_error_msg: null,
      last_remote_key: "",
      last_remote_target: "",
      sas_attempts_left: 3,
      sim: {
        active: false,
        connected: false,
        fw: "0.6.2-a",
        battery: 84,
        charging: false,
        screen: "idle",
        active_ask: null,
        last_remote_key: "",
        last_remote_target: "",
      },
    },
    approve: {
      listening: false,
      port: 7431,
      hook_installed: false,
      pending: null,
      queue: [],
      history: [],
    },
    control: {
      ui_label: "Control remoto",
      selected_id: "hy300",
      targets: [],
    },
    notifyPrefs: {
      approval_pending: true,
      link_lost: true,
      low_battery: true,
      needs_repair: true,
    },
    macControls: {
      supported_os: true,
      brightness: null,
      brightness_supported: false,
      volume: 50,
      muted: false,
      now_playing_title: "",
      now_playing_artist: "",
      now_playing_app: "",
      now_playing_playing: false,
      app_switcher_enabled: false,
      apply_virtual_to_host: false,
      running_apps: [],
    },
    lan: {
      enabled: true,
      listening: false,
      port: 7432,
      local_ip: "127.0.0.1",
      url: "ws://127.0.0.1:7432",
    },
    agents: {
      agents: [],
      pet: { comida: 82, animo: 88, energia: 76, orden: 84, mood_note: "Listo en el escritorio" },
      selected_agent_id: "claude_code",
      custom_sprites_loaded: false,
      custom_sprites: {},
    },
    agentRouter: {
      active_voice_agent: "xiaozhi",
      omniroute_reachable: false,
      omniroute_key_ready: false,
      beeper_ready: false,
      maritime_installed: false,
      routes: {},
      beeperMatches: [],
    },
    deviceCfg: {
      brightness: 80,
      volume: 65,
      sfx_clicks: true,
      lang: "ES",
      gyro_on: true,
      gyro_nav: false,
      aod: false,
      storage_used_kb: 412,
      storage_total_kb: 2048,
      alarm_hm: "07:30",
      alarm_on: false,
      alarm_days: "L,M,X,J,V",
      focus_min: 25,
      focus_active: false,
      focus_dnd_mac: false,
      synced_with_device: false,
    },
    pointer: {
      settings: { enabled: false, flip_to_mute: true, air_speed: 1.0, air_accel: 0.4, pad_speed: 1.0, pad_accel: 0.35, scroll_speed: 1.0, glide: 0.3 },
      accessibility_trusted: false,
      mic_muted: false,
      supported_os: true,
    },
    context: {
      enabled: false,
      frontmost_bundle: "",
      active_mode: "idle",
      rules: [],
    },
    islandEnabled: true,
    tailscale: { installed: false, running: false, backend_state: "", host_name: "", tailscale_ip: "", peers_online: 0, peers_total: 0, note: "" },
    aiEnvs: [],
    escucharRust: { running: false, port: 0, engine: "rust-native", ingested_sessions: 0 },
    tunnelApps: { terminal_lines: [], reader_title: "", reader_pages: [], reader_page_idx: 0, home_devices: [], actions: [] },
    mcpApps: { connectors: [], dictionary: [], notion_dry_run_default: true },
    storePackages: [],
    gamesBridge: { enabled: false, listening: false, url: "ws://127.0.0.1:7433", clients: 0, supported_games: [] },
    fwUpdater: { allowed_offset_hex: "0x410000", ready_for_safe_update: false, blockers: [] },
    wizardSteps: {},
  };

  function escapeHtml(text) {
    return String(text ?? "")
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;")
      .replace(/"/g, "&quot;");
  }

  function formatTime(tsUnix) {
    if (!tsUnix) return "";
    const d = new Date(tsUnix * 1000);
    return d.toLocaleTimeString("es-PE", { hour: "2-digit", minute: "2-digit" });
  }

  /* ---- Navigation ---- */
  function setView(viewName, options = {}) {
    if (!VIEW_TITLES[viewName]) return;
    appState.currentView = viewName;
    if (viewName === "usage") renderUsageView();
    if (viewName === "patio") { refreshPatioBridge(); renderPatioView(); }
    if (viewName === "agents") refreshSelectedAgentDmThread();
    appState.wizardActive = viewName === "wizard";

    document.querySelectorAll(".view").forEach((el) => {
      el.classList.toggle("hidden", el.id !== "view-" + viewName);
    });
    document.querySelectorAll("#sidebarNav .nav-item").forEach((btn) => {
      btn.classList.toggle("active", btn.dataset.view === viewName);
    });

    const title = viewName === "remote_control" ? appState.control.ui_label : VIEW_TITLES[viewName];
    $("viewTitle").textContent = title;

    if (options.openAdvanced && viewName === "settings") {
      $("advancedAccordion").open = true;
    }
    renderBanner();
  }

  function openWizard(stepNum = 1) {
    appState.wizardDismissed = false;
    setWizardStep(stepNum);
    setView("wizard");
  }

  function setWizardStep(stepNum) {
    appState.wizardStep = stepNum;
    [1, 2, 3, 4].forEach((n) => {
      $("wizStep" + n).classList.toggle("hidden", n !== stepNum);
    });
    document.querySelectorAll("#wizardStepsBar .w-step").forEach((el) => {
      const s = Number(el.dataset.step);
      el.classList.toggle("done", s < stepNum);
      el.classList.toggle("active", s === stepNum);
    });
  }

  function setWizardError(msg) {
    const e2 = $("wizErr2");
    const e3 = $("wizErr3");
    e2.textContent = msg || "";
    e2.classList.toggle("hidden", !msg);
    e3.textContent = msg || "";
    e3.classList.toggle("hidden", !msg);
  }

  function renderWizardChecklist() {
    const html = Object.keys(STEP_NAMES)
      .filter((k) => appState.wizardSteps[k])
      .map((k) => {
        const entry = appState.wizardSteps[k];
        const mark = entry.state === "ok" ? "OK" : entry.state === "fail" ? "X" : "...";
        const note = entry.state === "doing" || entry.state === "fail" ? " · " + escapeHtml(entry.note || "") : "";
        return `<li class="${entry.state}"><span>[${mark}]</span><span>${escapeHtml(STEP_NAMES[k])}${note}</span></li>`;
      })
      .join("");
    $("wizStepList").innerHTML = html;
    $("wizStepList3").innerHTML = html;
    const encDoing = appState.wizardSteps.encrypt && appState.wizardSteps.encrypt.state === "doing";
    $("wizPinCallout").classList.toggle("hidden", !encDoing);
  }

  function resetWizardSteps() {
    appState.wizardSteps = {
      scan: { state: "doing", note: "Buscando el AI Buddy por Bluetooth..." },
    };
    setWizardError("");
    renderWizardChecklist();
  }

  /* ---- Top Status Pill & Global State Banner ---- */
  function renderStatusPill() {
    const L = appState.link;
    const dot = $("pillDot");
    const stEl = $("pillState");
    const batEl = $("pillBat");
    const fwEl = $("pillFw");

    dot.className = "pill-dot";
    switch (L.state) {
      case "connected":
        dot.classList.add("ok");
        stEl.textContent = "Conectado";
        break;
      case "searching":
        dot.classList.add("warn");
        stEl.textContent = "Buscando...";
        break;
      case "reconnecting":
        dot.classList.add("warn");
        stEl.textContent = "Reconectando...";
        break;
      case "far":
        dot.classList.add("warn");
        stEl.textContent = "Aparato lejos";
        break;
      case "error":
        dot.classList.add("danger");
        stEl.textContent = "Requiere acción";
        break;
      case "disconnected":
        stEl.textContent = "Desconectado";
        break;
      case "unpaired":
      default:
        stEl.textContent = "Sin emparejar";
        break;
    }

    const hasBat = typeof L.battery === "number" && L.battery >= 0;
    batEl.className = "pill-meta";
    if (hasBat) {
      batEl.textContent = L.battery + "%" + (L.charging ? " USB" : "");
      if (L.low_battery) {
        batEl.classList.add("danger");
      } else {
        batEl.classList.add("ok");
      }
    } else {
      batEl.textContent = "Bat --";
    }

    fwEl.textContent = L.peer_fw ? "fw " + L.peer_fw : "fw --";
    $("sidebarFwVer").textContent = L.peer_fw ? "Aparato fw " + L.peer_fw : "Aparato sin conectar";
  }

  function renderBanner() {
    const banner = $("stateBanner");
    const title = $("bannerTitle");
    const sub = $("bannerSub");
    const btn = $("bannerAction");
    const L = appState.link;

    if (appState.currentView === "wizard") {
      banner.classList.add("hidden");
      return;
    }

    banner.className = "state-banner";
    btn.classList.remove("hidden");
    btn.onclick = null;

    if (L.state === "error") {
      banner.classList.add("danger");
      title.textContent = "No se pudo abrir la sesión segura";
      sub.textContent = L.last_error_msg || "Vuelve a emparejar el aparato desde Ajustes > Avanzado.";
      if (L.last_error_code === "bt_unavailable") {
        btn.textContent = "Reintentar";
        btn.onclick = () => invoke && invoke("link_reconnect_now");
      } else {
        btn.textContent = "Re-emparejar";
        btn.onclick = () => openWizard(1);
      }
      return;
    }

    if (L.low_battery && L.up) {
      banner.classList.add("danger");
      title.textContent = "Batería baja (" + L.battery + " %)";
      sub.textContent = "Conecta tu AI Buddy a USB-C para evitar que se apague.";
      btn.classList.add("hidden");
      return;
    }

    if (L.up && L.fw_compatible === false) {
      banner.classList.add("warn");
      title.textContent = "Firmware antiguo detectado (fw " + L.peer_fw + ")";
      sub.textContent = "Esta versión de la app requiere firmware " + L.min_fw + " o superior.";
      btn.textContent = "Ver detalles";
      btn.onclick = () => setView("settings");
      return;
    }

    if (L.state === "far") {
      banner.classList.add("warn");
      title.textContent = "Aparato lejos o en reposo";
      sub.textContent = "La app sigue buscando en silencio cada 30 s. Acerca el AI Buddy o busca ahora.";
      btn.textContent = "Buscar ahora";
      btn.onclick = () => invoke && invoke("link_reconnect_now");
      return;
    }

    if (L.state === "disconnected") {
      title.textContent = "Enlace pausado manualmente";
      sub.textContent = "La reconexión automática está pausada hasta que vuelvas a conectar.";
      btn.textContent = "Reconectar";
      btn.onclick = () => invoke && invoke("link_reconnect_now");
      return;
    }

    if (L.state === "unpaired") {
      title.textContent = "Aún no emparejas tu AI Buddy";
      sub.textContent = "Empareja una sola vez para activar la conexión automática y las aprobaciones.";
      btn.textContent = "Configurar ahora";
      btn.onclick = () => openWizard(1);
      return;
    }

    banner.classList.add("hidden");
  }

  /* ---- Render: Dispositivo ---- */
  function renderDeviceView() {
    const L = appState.link;
    const S = appState.snap;
    const A = appState.approve;

    let heroText = "Sin emparejar";
    const isVirtual = L.mode === "virtual";
    $("heroName").textContent = isVirtual ? "AI Buddy virtual (ab-sim)" : "AI Buddy de escritorio";
    if (L.state === "connected") {
      heroText = isVirtual
        ? "Simulador embebido activo en memoria · clave real intacta"
        : (L.via === "sim"
            ? "Conectado al simulador local"
            : L.via === "lan"
              ? "Conectado por túnel LAN WebSocket"
              : "Conectado por Bluetooth") + " · reconexión automática activa";
    } else if (L.state === "searching") {
      heroText = "Buscando tu AI Buddy por Bluetooth...";
    } else if (L.state === "reconnecting") {
      heroText = isVirtual ? "Enlace virtual en pausa (caída simulada)" : "Reconectando automáticamente en segundo plano...";
    } else if (L.state === "far") {
      heroText = "Aparato fuera de alcance · reintentando en silencio";
    } else if (L.state === "error") {
      heroText = "Requiere volver a emparejar o revisar Bluetooth";
    } else if (L.state === "disconnected") {
      heroText = "Desconectado manualmente";
    }
    $("heroSub").textContent = heroText;

    const hasBat = typeof L.battery === "number" && L.battery >= 0;
    const pctEl = $("heroBatPct");
    const fillEl = $("heroBatFill");
    if (hasBat) {
      pctEl.textContent = L.battery + "%" + (L.charging ? " · cargando" : "");
      pctEl.classList.toggle("danger", !!L.low_battery);
      const clamped = Math.max(0, Math.min(100, L.battery));
      fillEl.setAttribute("width", String(Math.round((clamped / 100) * 72)));
      fillEl.setAttribute("class", "bat-fill" + (L.low_battery ? " danger" : clamped <= 35 ? " warn" : ""));
    } else {
      pctEl.textContent = "--";
      pctEl.classList.remove("danger");
      fillEl.setAttribute("width", "0");
      fillEl.setAttribute("class", "bat-fill");
    }

    const apState = $("devApproveState");
    apState.className = "status-text";
    if (A.pending) {
      apState.textContent = "Permiso pendiente";
      apState.classList.add("warn");
    } else if (A.listening && A.hook_installed) {
      apState.textContent = "Hook activo";
      apState.classList.add("ok");
    } else if (A.listening) {
      apState.textContent = "Sin hook";
      apState.classList.add("warn");
    } else {
      apState.textContent = "Inactivo";
    }

    const readyNames = (appState.control.targets || [])
      .filter((t) => t.status === "ready")
      .map((t) => t.name)
      .join(", ");
    $("devRemoteSub").textContent = readyNames || "Registro de dispositivos destino";

    const sessCount = (S.sessions || []).length;
    const sessLabel = sessCount === 1 ? "1 sesión local" : sessCount + " sesiones locales";
    $("devListenSub").textContent = sessLabel + " · Notion en dry-run";

    $("devAutostart").checked = !!S.autostart_enabled;
    $("setAutostart").checked = !!S.autostart_enabled;
    $("wizAutostart").checked = !!S.autostart_enabled;

    const compatNote = L.peer_fw
      ? "fw " + L.peer_fw + (L.fw_compatible === false ? " (actualizar)" : " compatible")
      : "fw mínimo " + (L.min_fw || "0.6.2-a");
    $("devFootCompat").textContent = "App v" + S.app_version + " · " + compatNote;

    renderMirrorCard();
    renderDeviceCfgSection();
  }

  /* ---- Render: Device Remote Settings, Alarm & Focus (0.6.0) ---- */
  function renderDeviceCfgSection() {
    const C = appState.deviceCfg;
    $("devCfgBright").value = String(C.brightness ?? 80);
    $("devCfgBrightVal").textContent = (C.brightness ?? 80) + "%";
    $("devCfgVol").value = String(C.volume ?? 65);
    $("devCfgVolVal").textContent = (C.volume ?? 65) + "%";
    $("devCfgSyncSub").textContent =
      (C.synced_with_device ? "Sincronizado con el aparato" : "Guardado local · se enviará al conectar") +
      " · LittleFS " + (C.storage_used_kb ?? 412) + " / " + (C.storage_total_kb ?? 2048) + " KB";
    $("btnDevCfgSfx").textContent = C.sfx_clicks ? "Clics: Sí" : "Clics: No";
    $("btnDevCfgLang").textContent = "Idioma: " + (C.lang || "ES");
    $("btnDevCfgGyro").textContent = C.gyro_on ? "Giro: Sí" : "Giro: No";
    $("btnDevCfgAod").textContent = C.aod ? "AOD: Sí" : "AOD: No";
    if (document.activeElement !== $("devAlarmTime")) {
      $("devAlarmTime").value = C.alarm_hm || "07:30";
    }
    $("devAlarmOn").checked = !!C.alarm_on;
    $("devAlarmSub").textContent = "Días: " + (C.alarm_days || "L,M,X,J,V") + (C.alarm_on ? " · activa" : " · apagada");
    $("devFocusMin").value = String(C.focus_min || 25);
    $("btnDevFocusToggle").textContent = C.focus_active ? "Detener Focus" : "Iniciar Focus";
  }

  function renderBeeperPickerResults() {
    const wrap = $("inspBeeperResults");
    if (!wrap) return;
    wrap.innerHTML = "";
    const matches = appState.agentRouter.beeperMatches || [];
    if (!matches.length) return;
    const aid = appState.agents.selected_agent_id || "instinct";
    for (const ch of matches.slice(0, 12)) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "btn";
      btn.textContent = `${ch.title} · ${ch.network} (#${ch.chat_id})`;
      btn.addEventListener("click", async () => {
        if (!invoke) return;
        const prev = (appState.agentRouter.routes && appState.agentRouter.routes[aid]) || {
          agent_id: aid,
          kind: "beeper_chat",
          beeper_chat_id: "",
          beeper_chat_label: "",
          maritime_agent: "",
          omniroute_model: "auto/smart",
          custom_cmd: "",
          last_reply: "",
          last_status: "",
        };
        const cfg = Object.assign({}, prev, {
          agent_id: aid,
          kind: "beeper_chat",
          beeper_chat_id: ch.chat_id,
          beeper_chat_label: `${ch.title} · ${ch.network}`,
        });
        try {
          const ar = await invoke("agent_router_set_route", { config: cfg });
          Object.assign(appState.agentRouter, ar);
          appState.agentRouter.beeperMatches = [];
          renderAgentsView();
        } catch (err) {
          if ($("inspTestReply")) $("inspTestReply").textContent = String(err);
        }
      });
      wrap.appendChild(btn);
    }
  }

  function renderAgentRouteInspector(selected) {
    const AR = appState.agentRouter || {};
    const r = (AR.routes && AR.routes[selected.id]) || { kind: "omniroute", omniroute_model: "auto/smart" };
    const isVoice = AR.active_voice_agent === selected.id;
    const badge = $("inspVoiceBadge");
    if (badge) {
      badge.textContent = isVoice ? "Voz activa en aparato" : "Voz en oficina";
      badge.className = "tag mono " + (isVoice ? "ok" : "");
    }
    const kindSel = $("inspRouteKind");
    if (kindSel && document.activeElement !== kindSel) {
      kindSel.value = r.kind || "omniroute";
    }
    const targetInp = $("inspRouteTarget");
    if (targetInp && document.activeElement !== targetInp) {
      if (r.kind === "beeper_chat") targetInp.value = r.beeper_chat_id || "";
      else if (r.kind === "maritime") targetInp.value = r.maritime_agent || "OpenClaw Agent";
      else if (r.kind === "custom_cmd") targetInp.value = r.custom_cmd || "";
      else targetInp.value = r.omniroute_model || "auto/smart";
    }
    const stEl = $("inspRouteStatus");
    if (stEl) {
      let detail = "Listo para voz desde la oficina del aparato";
      if (r.kind === "beeper_chat") {
        detail = r.beeper_chat_id
          ? `Vinculado a Beeper: ${r.beeper_chat_label || ("chatID " + r.beeper_chat_id)} (lista blanca de agente)`
          : "Sin chat vinculado: usa Buscar chat Beeper para elegir el chatID exacto (WhatsApp / Telegram)";
      } else if (r.kind === "maritime") {
        detail = `Maritime VM: ${r.maritime_agent || "OpenClaw Agent"} · ${AR.maritime_installed ? "CLI listo" : "CLI no detectado"}`;
      } else if (r.kind === "omniroute") {
        detail = `Omniroute (${r.omniroute_model || "auto/smart"}) · ${AR.omniroute_reachable ? "en línea :20128" : "sin conexión"}`;
      } else if (r.kind === "xiaozhi") {
        detail = "Voz directa integrada en el AI Buddy (xiaozhi.me)";
      } else if (r.kind === "claude_cli") {
        detail = "Claude Code CLI local con tus MCPs (fallback Omniroute)";
      } else if (r.kind === "codex_cli") {
        detail = "Codex CLI local (fallback Omniroute)";
      } else if (r.kind === "agy_cli") {
        detail = "Antigravity CLI local (agy -p, fallback Omniroute)";
      } else if (r.kind === "custom_cmd") {
        detail = r.custom_cmd ? `Comando custom: ${r.custom_cmd}` : "Escribe un comando que lea $AI_BUDDY_PROMPT";
      }
      stEl.textContent = detail;
    }
    const repEl = $("inspTestReply");
    if (repEl && r.last_reply) {
      repEl.textContent = `${r.last_status || "OK"}: ${r.last_reply}`;
    } else if (repEl && !repEl.textContent.startsWith("Esperando")) {
      repEl.textContent = "Sin mensajes de prueba todavía.";
    }
    renderBeeperPickerResults();
  }

  /* ---- Render: 16 Agents, Patio, PokePET & Usage (0.6.0) ---- */
  function renderAgentsView() {
    const AG = appState.agents;
    const U = AG.usage || {};
    const uTitle = $("usageLiveTitle");
    if (uTitle) {
      uTitle.textContent = U.live
        ? `${U.total_tokens_label || "0"} · ${U.est_cost_label || "$0.00"} (30 d) · ${U.active_agents_count || 0} agentes activos`
        : "Escaneando agentes y uso local...";
    }
    const uSub = $("usageLiveSub");
    if (uSub && U.source_note) uSub.textContent = U.source_note;
    const uTag = $("usageLivePctTag");
    if (uTag) {
      const pct = Number(U.quota_pct || 0);
      uTag.textContent = pct + " %";
      uTag.className = "tag mono " + (pct >= 90 ? "warn" : U.live ? "ok" : "accent");
    }
    const list = AG.agents || [];
    const grid = $("patioGrid");
    const spriteFn = window.AIBuddySprites?.renderPixelSpriteSvg;

    grid.innerHTML = "";
    let selected = list.find((a) => a.id === AG.selected_agent_id) || list[0];
    for (const a of list) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "agent-tile" + (selected && a.id === selected.id ? " selected" : "");
      const customRows = AG.custom_sprites ? AG.custom_sprites[a.id] : null;
      const svg = spriteFn ? spriteFn(a.id, a.accent, customRows) : "";
      const metaTxt = a.running ? "Activo" : a.configured ? (a.mcp_servers && a.mcp_servers.length ? `${a.mcp_servers.length} MCP` : "Listo") : `${a.usage_pct}%`;
      btn.innerHTML = `
        <span class="agent-state-dot ${escapeHtml(a.status)}"></span>
        ${svg}
        <span class="agent-tile-name">${escapeHtml(a.name)}</span>
        <span class="agent-tile-meta mono">${escapeHtml(metaTxt)}</span>
      `;
      btn.addEventListener("click", () => {
        appState.agents.selected_agent_id = a.id;
        invoke && invoke("agents_select", { agentId: a.id }).catch(() => {});
        renderAgentsView();
        refreshSelectedAgentDmThread();
      });
      grid.appendChild(btn);
    }

    if (selected) {
      const customRows = AG.custom_sprites ? AG.custom_sprites[selected.id] : null;
      $("inspSprite").innerHTML = spriteFn ? spriteFn(selected.id, selected.accent, customRows) : "";
      $("inspName").textContent = selected.name;
      $("inspRole").textContent = selected.role;
      const inspConn = $("inspConn");
      if (inspConn) inspConn.textContent = selected.connection_label || (selected.running ? "Activo ahora en Mac" : selected.configured ? "Configurado en Mac" : "No detectado");
      const mcpsWrap = $("inspMcpsWrap");
      if (mcpsWrap) {
        mcpsWrap.innerHTML = "";
        const mcps = selected.mcp_servers || [];
        if (mcps.length === 0) {
          const sp = document.createElement("span");
          sp.className = "tag";
          sp.textContent = selected.configured ? "Sin MCPs propios detectados" : "Agente no configurado en este Mac";
          mcpsWrap.appendChild(sp);
        } else {
          for (const m of mcps.slice(0, 18)) {
            const sp = document.createElement("span");
            sp.className = "tag ok";
            sp.textContent = m;
            mcpsWrap.appendChild(sp);
          }
          if (mcps.length > 18) {
            const more = document.createElement("span");
            more.className = "tag accent";
            more.textContent = `+${mcps.length - 18} más`;
            mcpsWrap.appendChild(more);
          }
        }
      }
      $("btnAgIdle").classList.toggle("active", selected.status === "idle");
      $("btnAgBusy").classList.toggle("active", selected.status === "busy");
      $("btnAgWait").classList.toggle("active", selected.status === "wait");
      $("inspUsageSlider").value = String(selected.usage_pct ?? 0);
      $("inspUsageVal").textContent = (selected.usage_pct ?? 0) + " %";
      renderAgentRouteInspector(selected);
    }

    const pet = AG.pet || {};
    const setBar = (barId, valId, val) => {
      const v = Math.max(0, Math.min(100, Number(val) || 0));
      $(barId).setAttribute("width", String(Math.round((v / 100) * 120)));
      $(barId).setAttribute("class", "bat-fill" + (v <= 25 ? " danger" : v <= 45 ? " warn" : ""));
      $(valId).textContent = v + " %";
    };
    setBar("petBarComida", "petValComida", pet.comida);
    setBar("petBarAnimo", "petValAnimo", pet.animo);
    setBar("petBarEnergia", "petValEnergia", pet.energia);
    setBar("petBarOrden", "petValOrden", pet.orden);
    $("petMoodNote").textContent = pet.mood_note || "Listo en el escritorio";
  }

  /* ---- Render: Embedded Mirror / Virtual ab-sim (0.4.2) ---- */
  function renderMirrorCard() {
    const L = appState.link;
    const A = appState.approve;
    const isVirtual = L.mode === "virtual";
    const sim = L.sim || {};

    $("btnModeReal").classList.toggle("active", !isVirtual);
    $("btnModeReal").setAttribute("aria-selected", String(!isVirtual));
    $("btnModeVirtual").classList.toggle("active", isVirtual);
    $("btnModeVirtual").setAttribute("aria-selected", String(isVirtual));

    $("mirrorRealPanel").classList.toggle("hidden", isVirtual);
    $("mirrorVirtualPanel").classList.toggle("hidden", !isVirtual);

    const activeAsk = isVirtual ? sim.active_ask || A.pending : A.pending;
    const bezel = $("mirrorBezel");
    const screen = $("mirrorScreen");
    bezel.className = "puck-bezel" + (activeAsk ? " ring-ask" : isVirtual ? " ring-virtual" : "");
    screen.classList.toggle("dim", !L.up);

    const batEl = $("mirrorScrBat");
    const hasBat = typeof L.battery === "number" && L.battery >= 0;
    batEl.className = "puck-scr-bat mono" + (L.low_battery ? " low" : L.charging ? " chg" : "");
    batEl.textContent = hasBat ? L.battery + "%" + (L.charging ? " USB" : "") : "--";

    const idleBox = $("mirrorScrIdle");
    const askBox = $("mirrorScrAsk");
    if (activeAsk && L.up) {
      idleBox.classList.add("hidden");
      askBox.classList.remove("hidden");
      $("mirrorScrAskTitle").textContent = activeAsk.title || "Solicitud pendiente";
    } else {
      askBox.classList.add("hidden");
      idleBox.classList.remove("hidden");
      const cap = $("mirrorScrCaption");
      if (L.up) {
        if (L.last_remote_key) {
          cap.textContent = "Control: " + L.last_remote_key;
        } else {
          cap.textContent = isVirtual ? "Virtual · listo" : "Enlazado";
        }
      } else if (isVirtual && L.virtual_dropped) {
        cap.textContent = "Caída simulada";
      } else if (L.state === "reconnecting" || L.state === "searching") {
        cap.textContent = "Buscando...";
      } else if (L.state === "far") {
        cap.textContent = "Aparato lejos";
      } else {
        cap.textContent = "Sin enlace";
      }
    }

    $("mirrorScrFoot").textContent = L.peer_fw
      ? (isVirtual ? "sim " : "fw ") + L.peer_fw
      : isVirtual
        ? "ab-sim"
        : "fw --";

    const rk = L.last_remote_key
      ? L.last_remote_key + (L.last_remote_target ? " (" + L.last_remote_target + ")" : "")
      : "Ninguna";
    $("mirrorLastRemote").textContent = rk;

    if (isVirtual) {
      const hasVirtualAsk = !!(sim.active_ask && L.up);
      $("btnSimTestAsk").disabled = !L.up;
      $("btnSimAllow").disabled = !hasVirtualAsk;
      $("btnSimDeny").disabled = !hasVirtualAsk;
      const batVal = typeof sim.battery === "number" ? sim.battery : (hasBat ? L.battery : 84);
      $("simBatSlider").value = String(batVal);
      $("simBatVal").textContent = batVal + " %";
      $("btnSimCharge").textContent = sim.charging ? "USB-C: Sí" : "USB-C: No";
      $("btnSimDrop").textContent = L.virtual_dropped ? "Reconectar virtual" : "Simular caída";
      const dialEl = $("simDialState");
      if (dialEl) {
        const b = typeof sim.brightness === "number" ? sim.brightness : 70;
        const v = typeof sim.volume === "number" ? sim.volume : 55;
        dialEl.textContent = "B " + b + " % · V " + v + " %";
      }
      ["btnSimBrightDown", "btnSimBrightUp", "btnSimVolDown", "btnSimVolUp"].forEach((id) => {
        const el = $(id);
        if (el) el.disabled = !L.up;
      });
    }

    const attemptsEl = $("wizSasAttempts");
    if (attemptsEl) {
      const left = typeof L.sas_attempts_left === "number" ? L.sas_attempts_left : 3;
      attemptsEl.textContent = "Intentos disponibles: " + left + " de 3";
    }
  }

  /* ---- Render: Control remoto ---- */
  function renderControlView() {
    const list = $("remoteTargetsList");
    const targets = appState.control.targets || [];
    $("navRemoteLabel").textContent = appState.control.ui_label || "Control remoto";

    if (!targets.length) {
      list.innerHTML = '<div class="empty-row">No hay dispositivos destino registrados.</div>';
    } else {
      list.innerHTML = "";
      for (const t of targets) {
        const isSelected = t.id === appState.control.selected_id;
        const isReady = t.status === "ready";
        const btn = document.createElement("button");
        btn.type = "button";
        btn.className = "row row-selectable" + (isSelected ? " selected" : "");
        btn.disabled = !isReady;
        btn.innerHTML = `
          <div class="row-actions">
            <span class="radio-dot" aria-hidden="true"></span>
          </div>
          <div class="row-stack">
            <div class="row-title">${escapeHtml(t.name)}</div>
            <div class="row-sub">${escapeHtml(t.note)}</div>
          </div>
          <span class="tag ${isReady ? (isSelected ? "accent" : "ok") : ""}">${isReady ? (isSelected ? "Activo" : "Listo") : "Planificado"}</span>
        `;
        if (isReady) {
          btn.addEventListener("click", () => selectControlTarget(t.id));
        }
        list.appendChild(btn);
      }
    }

    const isMacMedia = appState.control.selected_id === "mac_media";
    const enabled = !!appState.link.up || isMacMedia;
    document.querySelectorAll("#remotePad .remote-key").forEach((b) => {
      b.disabled = !enabled;
    });
    $("remoteHint").textContent = isMacMedia
      ? "Media del Mac activo: volumen, silencio, pausa y pista funcionan directo en este Mac."
      : enabled
        ? "Atajos activos en esta vista: flechas, Enter (OK), Esc (Atrás) y Espacio (Pausa)."
        : "Conecta el AI Buddy para enviar teclas al dispositivo destino seleccionado.";
  }

  /* ---- Render: Controles del Mac (0.5.0) ---- */
  function renderMacControlsView() {
    const M = appState.macControls;
    const Lan = appState.lan;

    const bSlider = $("mcBrightSlider");
    const bVal = $("mcBrightVal");
    if (M.brightness_supported && typeof M.brightness === "number") {
      bSlider.disabled = false;
      bSlider.value = String(M.brightness);
      bVal.textContent = M.brightness + " %";
      $("mcBrightSub").textContent = "Sincronizado con el dial del AI Buddy vía DisplayServices.";
    } else {
      bSlider.disabled = true;
      bVal.textContent = "n/d";
      $("mcBrightSub").textContent = "Este monitor no expone brillo integrado (o SO sin DisplayServices).";
    }

    $("mcVolSlider").value = String(M.volume ?? 50);
    $("mcVolVal").textContent = (M.volume ?? 50) + " %";
    $("mcMuteToggle").checked = !!M.muted;

    if (M.now_playing_title) {
      $("mcNowPlayingTitle").textContent = M.now_playing_title;
      const status = M.now_playing_playing ? "Reproduciendo" : "En pausa";
      const artist = M.now_playing_artist ? " · " + M.now_playing_artist : "";
      $("mcNowPlayingSub").textContent = (M.now_playing_app || "Reproductor") + " · " + status + artist;
    } else {
      $("mcNowPlayingTitle").textContent = "Sin reproducción activa";
      $("mcNowPlayingSub").textContent = "Abre Apple Music o Spotify para controlar pistas desde aquí o desde el aparato.";
    }

    $("mcLanUrl").textContent = Lan.url || "ws://127.0.0.1:7432";
    const lanTag = $("mcLanTag");
    lanTag.textContent = !Lan.enabled ? "Pausado" : Lan.listening ? "Escuchando" : "Sin red";
    lanTag.className = "tag " + (!Lan.enabled ? "" : Lan.listening ? "ok" : "warn");
    $("mcLanToggle").checked = !!Lan.enabled;

    $("mcApplyVirtualToggle").checked = !!M.apply_virtual_to_host;
    $("mcAppSwitcherToggle").checked = !!M.app_switcher_enabled;

    const appsWrap = $("mcAppsWrap");
    if (M.app_switcher_enabled && Array.isArray(M.running_apps) && M.running_apps.length) {
      appsWrap.classList.remove("hidden");
      appsWrap.innerHTML = "";
      for (const name of M.running_apps) {
        const btn = document.createElement("button");
        btn.type = "button";
        btn.className = "btn";
        btn.textContent = name;
        btn.addEventListener("click", () => {
          invoke && invoke("mac_controls_activate_app", { name }).catch(() => {});
        });
        appsWrap.appendChild(btn);
      }
    } else {
      appsWrap.classList.add("hidden");
      appsWrap.innerHTML = "";
    }

    /* 0.7.0 Pointer & Context Layer */
    const P = appState.pointer;
    const ps = P.settings || {};
    $("ptrEnabledToggle").checked = !!ps.enabled;
    $("ptrFlipToggle").checked = !!ps.flip_to_mute;
    const axTag = $("ptrAxTag");
    axTag.textContent = P.accessibility_trusted ? "Accesibilidad OK" : "Sin permiso";
    axTag.className = "tag " + (P.accessibility_trusted ? "ok" : "warn");
    const rxCount = Number(P.rx_count || 0);
    const modeLabel = P.last_mode === "pres" ? "presentación" : P.last_mode === "tilt" ? "puntero" : "trackpad";
    if (!P.accessibility_trusted && rxCount > 0) {
      $("ptrAxSub").textContent =
        "Llegan paquetes de " + modeLabel + " (" + rxCount + "), pero macOS bloquea el cursor por Accesibilidad. Si AI Buddy ya sale activo en Ajustes, quítalo con (-) y vuelve a añadirlo.";
    } else if (!P.accessibility_trusted && ps.enabled) {
      $("ptrAxSub").textContent =
        "Sin permiso vigente de Accesibilidad (tras recompilar, quita AI Buddy con (-) y vuelve a añadirlo en Privacidad > Accesibilidad).";
    } else if (rxCount > 0) {
      $("ptrAxSub").textContent =
        "Recibiendo " + modeLabel + " en vivo (" + rxCount + " paquetes) · cursor activo.";
    } else {
      $("ptrAxSub").textContent = "Permiso de Accesibilidad solo se solicita al activar esta función.";
    }
    $("ptrFlipSub").textContent = P.mic_muted
      ? "Micrófono silenciado por volteo del aparato."
      : "Silencia la entrada de audio del Mac al voltear el aparato en llamadas.";
    $("ptrAirSpeed").value = String(ps.air_speed ?? 1.0);
    $("ptrAirSpeedVal").textContent = Number(ps.air_speed ?? 1.0).toFixed(1);
    $("ptrAirAccel").value = String(ps.air_accel ?? 0.4);
    $("ptrAirAccelVal").textContent = Number(ps.air_accel ?? 0.4).toFixed(1);
    $("ptrPadSpeed").value = String(ps.pad_speed ?? 1.0);
    $("ptrPadSpeedVal").textContent = Number(ps.pad_speed ?? 1.0).toFixed(1);
    $("ptrPadAccel").value = String(ps.pad_accel ?? 0.35);
    $("ptrPadAccelVal").textContent = Number(ps.pad_accel ?? 0.35).toFixed(2);
    $("ptrScroll").value = String(ps.scroll_speed ?? 1.0);
    $("ptrScrollVal").textContent = Number(ps.scroll_speed ?? 1.0).toFixed(1);
    $("ptrGlide").value = String(ps.glide ?? 0.3);
    $("ptrGlideVal").textContent = Number(ps.glide ?? 0.3).toFixed(2);

    const CX = appState.context;
    $("ctxEnabledToggle").checked = !!CX.enabled;
    $("ctxModeTag").textContent = CX.active_mode || "idle";
    $("ctxModeTag").className = "tag " + (CX.enabled ? "accent" : "");
    $("ctxStatusSub").textContent = CX.frontmost_bundle
      ? "App al frente (bundle ID): " + CX.frontmost_bundle + " · cero títulos capturados."
      : "Solo lee el bundle ID de la app activa (nunca títulos ni contenido de ventanas).";
    const ctxWrap = $("ctxRulesWrap");
    ctxWrap.innerHTML = "";
    for (const r of CX.rules || []) {
      const span = document.createElement("span");
      span.className = "tag";
      span.textContent = r.label + " -> " + r.face_mode;
      span.title = r.bundle_id;
      ctxWrap.appendChild(span);
    }

    const islToggle = $("setIslandToggle");
    if (islToggle) islToggle.checked = !!appState.islandEnabled;
  }

  /* ---- Render: Aprobaciones ---- */
  function renderApprovalsView() {
    const A = appState.approve;
    const dot = $("navApproveDot");
    dot.className = "nav-dot";
    if (A.pending) {
      dot.classList.add("warn");
    } else if (A.listening && A.hook_installed) {
      dot.classList.add("ok");
    } else {
      dot.classList.add("hidden");
    }

    const card = $("askPendingCard");
    const qLen = (A.queue || []).length;
    if (A.pending) {
      $("askAgent").textContent =
        (A.pending.agent || "Claude Code") +
        " · Permiso pendiente" +
        (qLen > 0 ? " (+" + qLen + " en cola)" : "");
      $("askTitle").textContent = A.pending.title || "Solicitud pendiente";
      $("askBody").textContent = A.pending.body || "";
      $("askBody").classList.toggle("hidden", !A.pending.body);
      $("askQueueNote").textContent =
        qLen > 0
          ? "Toca el AI Buddy para permitir o gira atrás para denegar. Hay " + qLen + " más en cola."
          : "Toca el AI Buddy para permitir, o gira atrás para denegar.";
      card.classList.remove("hidden");
    } else {
      card.classList.add("hidden");
    }

    const testBtn = $("btnApproveTest");
    if (testBtn) {
      testBtn.disabled = !appState.link.up;
    }

    const listenTag = $("approveListenTag");
    listenTag.textContent = A.listening ? "Escuchando" : "Inactivo";
    listenTag.className = "tag " + (A.listening ? "ok" : "danger");

    const hookTag = $("approveHookTag");
    hookTag.textContent = A.hook_installed ? "Instalado" : "Sin instalar";
    hookTag.className = "tag " + (A.hook_installed ? "ok" : "warn");
    $("btnHookToggle").textContent = A.hook_installed ? "Quitar hook" : "Instalar hook";

    const histEl = $("approveHistoryList");
    const items = A.history || [];
    if (!items.length) {
      histEl.innerHTML = '<div class="empty-row">Sin solicitudes en esta sesión.</div>';
    } else {
      histEl.innerHTML = "";
      for (const h of items) {
        const row = document.createElement("div");
        row.className = "row";
        const decMap = {
          allow: { label: "Permitido", cls: "ok" },
          deny: { label: "Denegado", cls: "danger" },
          fallback: { label: "En terminal", cls: "" },
        };
        const d = decMap[h.decision] || { label: h.decision, cls: "" };
        row.innerHTML = `
          <div class="row-stack">
            <div class="row-title">${escapeHtml(h.tool)}</div>
            <div class="row-sub mono">${escapeHtml(formatTime(h.ts_unix))}</div>
          </div>
          <span class="tag ${d.cls}">${d.label}</span>
        `;
        histEl.appendChild(row);
      }
    }
  }

  /* ---- Render: Escuchar ---- */
  function renderListenView() {
    const S = appState.snap;
    const tag = $("listenBridgeTag");
    tag.textContent = S.bridge_ok ? "Puente OK" : "Puente caído";
    tag.className = "tag " + (S.bridge_ok ? "ok" : "danger");

    const verSuffix = S.bridge_version && S.bridge_version !== "-" ? " · sidecar v" + S.bridge_version : "";
    $("listenBridgeSub").textContent = (S.endpoints || ["127.0.0.1:7420"]).join(" · ") + verSuffix;

    const R = appState.escucharRust;
    const rTag = $("listenRustTag");
    if (rTag) {
      rTag.textContent = R.running ? "Rust :" + R.port : "Inactivo";
      rTag.className = "tag " + (R.running ? "ok" : "warn");
      $("listenRustSub").textContent = R.running
        ? "Motor nativo embebido en 127.0.0.1:" + R.port + " · " + (R.ingested_sessions || 0) + " sesiones ingeridas."
        : "Servidor HTTP/HMAC embebido en Rust (sin depender de Python, listo para móvil).";
    }

    const list = $("sessionsList");
    const sessions = S.sessions || [];
    if (!sessions.length) {
      list.innerHTML = '<div class="empty-row">Aún no hay sesiones locales guardadas.</div>';
    } else {
      list.innerHTML = "";
      for (const s of sessions) {
        const div = document.createElement("div");
        div.className = "session-item";
        const bullets = (s.puntos_clave || []).map((p) => `<li>${escapeHtml(p)}</li>`).join("");
        div.innerHTML = `
          <div class="session-head">
            <div class="row-title">${escapeHtml(s.title)}</div>
            <span class="row-sub mono">${Math.round(s.duration_sec || 0)} s · ${escapeHtml(s.status)}</span>
          </div>
          <div class="row-sub mono">${escapeHtml(s.session_id)} · ${escapeHtml(s.metodo)}</div>
          ${bullets ? `<ul class="session-bullets">${bullets}</ul>` : ""}
        `;
        if (s.has_notion_payload) {
          const wrap = document.createElement("div");
          wrap.className = "session-actions";
          const btn = document.createElement("button");
          btn.type = "button";
          btn.className = "btn";
          btn.textContent = "Ver payload dry-run Notion";
          btn.addEventListener("click", () => previewDryRun(s.session_id));
          wrap.appendChild(btn);
          div.appendChild(wrap);
        }
        list.appendChild(div);
      }
    }

    const dictWrap = $("escucharDictWrap");
    if (dictWrap) {
      dictWrap.innerHTML = "";
      for (const term of appState.mcpApps.dictionary || []) {
        const btn = document.createElement("button");
        btn.type = "button";
        btn.className = "tag";
        btn.textContent = term + " x";
        btn.title = "Quitar del diccionario";
        btn.addEventListener("click", async () => {
          if (!invoke) return;
          try {
            Object.assign(appState.mcpApps, await invoke("escuchar_dict_remove", { term }));
            renderListenView();
          } catch (_) {}
        });
        dictWrap.appendChild(btn);
      }
    }
  }

  /* ---- Render: Apps Túnel y MCP Apps (0.9.0) ---- */
  function renderAppsMcpView() {
    const T = appState.tunnelApps;
    const M = appState.mcpApps;
    const termOut = $("tunnelTermOut");
    if (termOut) termOut.textContent = (T.terminal_lines || []).join("\n");
    const readerMeta = $("tunnelReaderMeta");
    if (readerMeta) {
      const n = (T.reader_pages || []).length;
      const preview = (T.reader_pages && T.reader_pages[0]) ? " · " + T.reader_pages[0].slice(0, 60) : "";
      readerMeta.textContent = (T.reader_title || "Lector") + " · " + n + " pág." + preview;
    }

    const C = T.chat || {};
    const beepSub = $("beeperStatusSub");
    if (beepSub && C.beeper_note) {
      beepSub.textContent = C.beeper_note + (C.beeper_token_saved ? " · token en Llavero" : "");
    }
    // 1.4.8: live tag reflects the read-only auto-sync state (no manual click needed).
    const liveTxt = C.beeper_live ? "Beeper en vivo" : C.beeper_token_saved ? "Token guardado · sin sync" : "Sin vincular";
    const liveCls = "tag mono " + (C.beeper_live ? "ok" : C.beeper_token_saved ? "warn" : "");
    for (const id of ["beeperLiveTag", "inspBeeperLiveTag"]) {
      const el = $(id);
      if (!el) continue;
      el.textContent = liveTxt;
      el.className = liveCls;
      el.classList.remove("hidden");
    }
    const roToggle = $("beeperReadOnlyToggle");
    if (roToggle) roToggle.checked = C.read_only !== false;
    const replyRow = $("beeperReplyRow");
    if (replyRow) replyRow.classList.toggle("hidden", C.read_only !== false);
    const chatsList = $("beeperChatsList");
    if (chatsList) {
      chatsList.innerHTML = "";
      for (const ch of C.chats || []) {
        const row = document.createElement("div");
        row.className = "row";
        const sel = ch.chat_id === C.selected_chat_id;
        row.innerHTML = `
          <div class="row-stack">
            <div class="row-title">${escapeHtml(ch.title)} <span class="tag ${sel ? "accent" : ""}">${escapeHtml(ch.network)}</span>${ch.unread ? ` <span class="tag warn">${ch.unread} sin leer</span>` : ""}</div>
            <div class="row-sub">${escapeHtml(ch.preview || "Toca Leer para abrir mensajes")}</div>
          </div>
          <button class="btn" type="button">${sel ? "Leyendo" : "Leer"}</button>
        `;
        row.querySelector("button").addEventListener("click", async () => {
          if (!invoke) return;
          try {
            Object.assign(appState.tunnelApps, await invoke("tunnel_beeper_open_chat", { chatId: ch.chat_id }));
            renderAppsMcpView();
          } catch (err) {
            if (beepSub) beepSub.textContent = String(err);
          }
        });
        chatsList.appendChild(row);
      }
    }
    const msgsBox = $("beeperMsgsPreview");
    if (msgsBox) {
      const msgs = C.messages || [];
      msgsBox.classList.toggle("hidden", msgs.length === 0);
      msgsBox.textContent = msgs.map((m) => `${m.sender}: ${m.text}`).join("\n");
    }

    const haSub = $("haStatusSub");
    if (haSub) {
      haSub.textContent = (T.ha_note || "Modo local") + (T.ha_token_saved ? " · token guardado en Llavero" : "");
    }
    const haUrlEl = $("haUrlInput");
    if (haUrlEl && !haUrlEl.matches(":focus") && T.ha_url && !haUrlEl.value) {
      haUrlEl.value = T.ha_url;
    }

    const homeList = $("homeDevicesList");
    if (homeList) {
      homeList.innerHTML = "";
      const devs = T.home_devices || [];
      if (devs.length === 0) {
        homeList.innerHTML = `<div class="empty-row">Sin dispositivos configurados aún (0 dispositivos falsos). Añade arriba una Rutina Alexa (webhook), un Atajo macOS o conecta Home Assistant.</div>`;
      }
      for (const d of devs) {
        const row = document.createElement("div");
        row.className = "row";
        const provTag = d.provider === "alexa_webhook" ? "Alexa" : d.provider === "shortcut" ? "Atajo macOS" : "HA";
        row.innerHTML = `
          <div class="row-stack">
            <div class="row-title">${escapeHtml(d.name)} <span class="tag">${escapeHtml(provTag)}</span></div>
            <div class="row-sub">${d.sensitive ? "Acción sensible · exige toque físico en el aparato" : "Acción real conectada"}</div>
          </div>
          <div class="row-actions">
            <button class="btn" data-act="run" type="button">${d.sensitive ? "Pedir toque" : "Ejecutar"}</button>
            <button class="btn" data-act="del" type="button">Quitar</button>
          </div>
        `;
        row.querySelector('[data-act="run"]').addEventListener("click", async () => {
          if (!invoke) return;
          try {
            Object.assign(appState.tunnelApps, await invoke("tunnel_home_toggle", { deviceId: d.id }));
            renderAppsMcpView();
          } catch (err) {
            $("haStatusSub").textContent = String(err);
          }
        });
        row.querySelector('[data-act="del"]').addEventListener("click", async () => {
          if (!invoke) return;
          try {
            Object.assign(appState.tunnelApps, await invoke("tunnel_home_remove_action", { deviceId: d.id }));
            renderAppsMcpView();
          } catch (_) {}
        });
        homeList.appendChild(row);
      }
    }

    const actList = $("physicalActionsList");
    if (actList) {
      actList.innerHTML = "";
      for (const a of (T.actions || []).slice(0, 4)) {
        const row = document.createElement("div");
        row.className = "row";
        const cls = a.status === "approved" ? "ok" : a.status === "denied" ? "danger" : "warn";
        row.innerHTML = `
          <div class="row-stack">
            <div class="row-title">${escapeHtml(a.summary)}</div>
            <div class="row-sub mono">${escapeHtml(a.ask_id)} · ${escapeHtml(a.kind)}</div>
          </div>
          <span class="tag ${cls}">${escapeHtml(a.status)}</span>
        `;
        actList.appendChild(row);
      }
    }

    const agentMatrix = $("agentMcpsMatrix");
    if (agentMatrix) {
      agentMatrix.innerHTML = "";
      const withMcps = (appState.agents.agents || []).filter((a) => a.configured || a.running || (a.mcp_servers && a.mcp_servers.length));
      if (withMcps.length === 0) {
        agentMatrix.innerHTML = `<div class="empty-row">Pulsa Detectar ahora en Agentes y Patio para escanear tus MCPs locales por agente.</div>`;
      } else {
        for (const ag of withMcps) {
          const row = document.createElement("div");
          row.className = "row";
          const mcps = ag.mcp_servers || [];
          const preview = mcps.length ? mcps.slice(0, 8).join(", ") + (mcps.length > 8 ? ` (+${mcps.length - 8} más)` : "") : "Sin MCPs configurados en su archivo local";
          row.innerHTML = `
            <div class="row-stack">
              <div class="row-title">${escapeHtml(ag.name)} <span class="tag ${ag.running ? "ok" : "accent"}">${ag.running ? "Activo ahora" : "Configurado"}</span></div>
              <div class="row-sub mono">${escapeHtml(preview)}</div>
            </div>
            <span class="tag mono">${mcps.length} MCPs</span>
          `;
          agentMatrix.appendChild(row);
        }
      }
    }

    const mcpSyncSub = $("mcpSyncSub");
    if (mcpSyncSub && M.last_sync_note) mcpSyncSub.textContent = M.last_sync_note;
    const mcpFeed = $("mcpLiveItemsList");
    if (mcpFeed) {
      mcpFeed.innerHTML = "";
      for (const item of M.live_items || []) {
        const row = document.createElement("div");
        row.className = "row";
        row.innerHTML = `
          <div class="row-stack">
            <div class="row-title">${escapeHtml(item.title)}</div>
            <div class="row-sub mono">${escapeHtml(item.subtitle)}</div>
          </div>
          <button class="btn" type="button">Leer en aparato</button>
        `;
        row.querySelector("button").addEventListener("click", async () => {
          if (!invoke) return;
          try {
            Object.assign(appState.tunnelApps, await invoke("tunnel_reader_load", {
              title: item.title,
              body: item.title + ". " + item.subtitle + " " + (item.url || ""),
            }));
            renderAppsMcpView();
          } catch (_) {}
        });
        mcpFeed.appendChild(row);
      }
    }

    const mcpList = $("mcpConnectorsList");
    if (mcpList) {
      mcpList.innerHTML = "";
      for (const c of M.connectors || []) {
        const row = document.createElement("div");
        row.className = "row";
        row.innerHTML = `
          <div class="row-stack">
            <div class="row-title">${escapeHtml(c.name)} <span class="tag">${escapeHtml(c.gateway)}</span> <span class="tag ${c.oauth_local_ready ? "ok" : ""}">${c.oauth_local_ready ? "OAuth listo" : "Pendiente"}</span></div>
            <div class="row-sub">${escapeHtml(c.note)}</div>
          </div>
          <label class="switch">
            <input type="checkbox" ${c.enabled ? "checked" : ""} />
            <span class="switch-track"></span>
          </label>
        `;
        row.querySelector("input").addEventListener("change", async (e) => {
          if (!invoke) return;
          try {
            Object.assign(appState.mcpApps, await invoke("mcp_connector_toggle", { connectorId: c.id, enabled: e.target.checked }));
            renderAppsMcpView();
          } catch (_) {}
        });
        mcpList.appendChild(row);
      }
    }

    const storeList = $("storePackagesList");
    if (storeList) {
      storeList.innerHTML = "";
      for (const p of appState.storePackages || []) {
        const row = document.createElement("div");
        row.className = "row";
        row.innerHTML = `
          <div class="row-stack">
            <div class="row-title">${escapeHtml(p.name)} <span class="tag ${p.verified ? "ok" : "danger"}">${p.verified ? "ECDSA OK" : "No verificado"}</span></div>
            <div class="row-sub">${escapeHtml(p.summary)}</div>
          </div>
          <button class="btn ${p.installed ? "" : "btn-primary"}" type="button">${p.installed ? "Quitar" : "Instalar"}</button>
        `;
        row.querySelector("button").addEventListener("click", async () => {
          if (!invoke) return;
          try {
            appState.storePackages = await invoke("store_toggle_install", { packageId: p.id, install: !p.installed });
            renderAppsMcpView();
          } catch (_) {}
        });
        storeList.appendChild(row);
      }
    }

    const GB = appState.gamesBridge;
    const gbTag = $("gamesBridgeTag");
    if (gbTag) {
      gbTag.textContent = !GB.enabled ? "Apagado" : GB.listening ? "Activo (" + (GB.clients || 0) + ")" : "Iniciando";
      gbTag.className = "tag " + (GB.enabled && GB.listening ? "ok" : "");
      $("gamesBridgeToggle").checked = !!GB.enabled;
      $("gamesBridgeSub").textContent = (GB.url || "ws://127.0.0.1:7433") + " · " + (GB.enabled ? "escuchando solo en loopback" : "apagado por defecto");
    }
  }

  /* ---- Render: Notificaciones ---- */
  function renderNotificationsView() {
    const P = appState.notifyPrefs;
    $("prefApproval").checked = !!P.approval_pending;
    $("prefLinkLost").checked = !!P.link_lost;
    $("prefLowBat").checked = !!P.low_battery;
    $("prefNeedsRepair").checked = !!P.needs_repair;
  }

  /* ---- Render: Ajustes ---- */
  function renderSettingsView() {
    const S = appState.snap;
    const L = appState.link;

    $("sidebarAppVer").textContent = "AI Buddy v" + S.app_version;
    $("headerAppVer").textContent = "App v" + S.app_version;
    $("setAppVer").textContent = "v" + S.app_version;

    const fwTag = $("setFwTag");
    if (!L.peer_fw) {
      fwTag.textContent = "Sin conectar";
      fwTag.className = "tag";
      $("setFwSub").textContent = "Requiere firmware mínimo " + (L.min_fw || "0.6.2-a") + ".";
    } else if (L.fw_compatible === false) {
      fwTag.textContent = "fw " + L.peer_fw + " (antiguo)";
      fwTag.className = "tag warn";
      $("setFwSub").textContent = "Actualiza el aparato a " + (L.min_fw || "0.6.2-a") + " o superior.";
    } else {
      fwTag.textContent = "fw " + L.peer_fw + " compatible";
      fwTag.className = "tag ok";
      $("setFwSub").textContent = "Firmware mínimo requerido: " + (L.min_fw || "0.6.2-a") + ".";
    }

    $("setMaterialTag").textContent = S.vibrancy_enabled ? "Vibrancy macOS" : "Superficie sólida";
    $("setThemeSub").textContent = S.vibrancy_enabled
      ? "Sigue claro/oscuro, acento y barra lateral translúcida de macOS."
      : "Sigue claro/oscuro del sistema con respaldo sólido multiplataforma.";

    $("advPairSub").textContent = L.paired
      ? "Emparejado con este Mac (clave guardada en el Llavero)."
      : "Sin emparejamiento guardado en este Mac.";
    $("btnAdvDisconnect").disabled = !L.conn;
    $("btnAdvForget").disabled = !L.paired;

    const bver = S.bridge_version && S.bridge_version !== "-" ? "sidecar v" + S.bridge_version : "sidecar sin responder";
    $("advSidecarSub").textContent = bver + " · " + (S.last_seen_device || "Sin actividad LAN reciente");
    $("advLegacyBleSub").textContent = S.ble_status || "Listo";
    $("btnAdvLegacyBle").textContent = S.ble_running ? "Detener BLE" : "Iniciar BLE";

    const modsEl = $("advModules");
    modsEl.innerHTML = "";
    for (const m of S.modules || []) {
      const span = document.createElement("span");
      span.className = "tag " + (m.state === "ready" ? "ok" : "");
      span.textContent = m.name + (m.state === "ready" ? " · activo" : m.state === "offline" ? " · sin conexión" : " · plan");
      span.title = m.summary || "";
      modsEl.appendChild(span);
    }

    const TS = appState.tailscale;
    const tsTag = $("tsStatusTag");
    if (tsTag) {
      tsTag.textContent = TS.running ? "Activa" : TS.installed ? TS.backend_state : "No instalado";
      tsTag.className = "tag " + (TS.running ? "ok" : TS.installed ? "warn" : "");
      const ipNote = TS.tailscale_ip ? " · " + TS.tailscale_ip : "";
      $("tsStatusSub").textContent = (TS.note || "Sin información") + ipNote;
    }
    const envWrap = $("aiEnvsWrap");
    if (envWrap) {
      envWrap.innerHTML = "";
      for (const e of appState.aiEnvs || []) {
        const span = document.createElement("span");
        span.className = "tag " + (e.status === "online" ? "ok" : e.status === "standby" ? "accent" : "");
        span.textContent = e.name + " · " + e.status;
        span.title = e.note || "";
        envWrap.appendChild(span);
      }
    }

    const FWU = appState.fwUpdater;
    const fwuTag = $("fwUpdaterTag");
    if (fwuTag) {
      fwuTag.textContent = FWU.ready_for_safe_update ? "Listo (0x410000)" : "Bloqueado";
      fwuTag.className = "tag " + (FWU.ready_for_safe_update ? "ok" : "warn");
      const blockers = (FWU.blockers || []).join(" · ");
      $("fwUpdaterSub").textContent = blockers
        ? "Solo 0x410000 · " + blockers
        : "Solo 0x410000 (nunca 0x0 ni 0x8000 ni borrado total) · SHA-256, respaldo previo y batería >= 25 % o USB-C listos.";
    }

    const OTA = appState.otaWifi;
    const otaTag = $("otaWifiTag");
    if (otaTag && OTA) {
      otaTag.textContent = OTA.staged ? ("v" + OTA.version + " · " + OTA.build_variant) : "Sin .bin";
      otaTag.className = "tag " + (OTA.staged ? "ok" : "warn");
      const sub = $("otaWifiSub");
      if (sub) {
        if (OTA.staged) {
          const kb = Math.round((OTA.size || 0) / 1024);
          const sha = (OTA.sha256 || "").slice(0, 12);
          const tsPart = OTA.tailscale_manifest_url ? (" · Tailscale: " + OTA.tailscale_manifest_url) : "";
          sub.textContent = "Listo (" + kb + " KiB, SHA " + sha + "…) · " + OTA.manifest_url + tsPart;
        } else {
          sub.textContent = (OTA.error || "Sin binario .bin preparado.") + " · " + (OTA.manifest_url || "");
        }
      }
      const inp = $("otaBinPathInput");
      if (inp && !inp.value && OTA.bin_path) inp.value = OTA.bin_path;
    }
  }

  function renderAll() {
    document.documentElement.dataset.vibrancy = appState.snap.vibrancy_enabled ? "true" : "false";
    renderStatusPill();
    renderBanner();
    renderDeviceView();
    renderControlView();
    renderMacControlsView();
    renderAgentsView();
    renderAppsMcpView();
    renderApprovalsView();
    renderListenView();
    renderNotificationsView();
    renderSettingsView();
  }

  /* ---- IPC Actions ---- */
  async function refreshSnapshot() {
    if (!invoke) return;
    try {
      const snap = await invoke("hub_snapshot");
      Object.assign(appState.snap, snap);
      renderAll();
    } catch (_) {}
  }

  async function refreshLink() {
    if (!invoke) return;
    try {
      const st = await invoke("link_status");
      Object.assign(appState.link, st);
      if (!appState.initialStatusLoaded) {
        appState.initialStatusLoaded = true;
        if (!appState.link.paired && !appState.wizardDismissed) {
          openWizard(1);
        }
      }
      renderAll();
    } catch (_) {}
  }

  async function refreshApprove() {
    if (!invoke) return;
    try {
      const st = await invoke("approve_status");
      Object.assign(appState.approve, st);
      renderApprovalsView();
      renderDeviceView();
    } catch (_) {}
  }

  async function loadControlTargets() {
    if (!invoke) return;
    try {
      const res = await invoke("control_targets");
      appState.control.ui_label = res.ui_label || "Control remoto";
      appState.control.selected_id = res.selected_id || "hy300";
      appState.control.targets = res.targets || [];
      renderControlView();
      renderDeviceView();
    } catch (_) {}
  }

  async function selectControlTarget(targetId) {
    if (!invoke) return;
    try {
      const picked = await invoke("control_select_target", { targetId });
      appState.control.selected_id = picked.id;
      renderControlView();
      renderDeviceView();
    } catch (_) {}
  }

  async function loadNotifyPrefs() {
    if (!invoke) return;
    try {
      const prefs = await invoke("notify_prefs_get");
      Object.assign(appState.notifyPrefs, prefs);
      renderNotificationsView();
    } catch (_) {}
  }

  async function refreshMacControls() {
    if (!invoke) return;
    try {
      const mc = await invoke("mac_controls_get");
      Object.assign(appState.macControls, mc);
      const lan = await invoke("lan_status");
      Object.assign(appState.lan, lan);
      renderMacControlsView();
    } catch (_) {}
  }

  async function refreshAgentsAndCfg() {
    if (!invoke) return;
    try {
      const ag = await invoke("agents_get");
      Object.assign(appState.agents, ag);
      renderAgentsView();
    } catch (_) {}
    try {
      const ar = await invoke("agent_router_snapshot");
      Object.assign(appState.agentRouter, ar);
      renderAgentsView();
    } catch (_) {}
    try {
      const cfg = await invoke("device_cfg_get");
      Object.assign(appState.deviceCfg, cfg);
      renderDeviceCfgSection();
    } catch (_) {}
    try {
      const ptr = await invoke("pointer_get");
      Object.assign(appState.pointer, ptr);
    } catch (_) {}
    try {
      const ctx = await invoke("context_get");
      Object.assign(appState.context, ctx);
    } catch (_) {}
    try {
      const isl = await invoke("island_get");
      appState.islandEnabled = !!isl.enabled;
    } catch (_) {}
    try {
      const ts = await invoke("tailscale_status");
      Object.assign(appState.tailscale, ts);
    } catch (_) {}
    try {
      appState.aiEnvs = await invoke("ai_envs_get");
    } catch (_) {}
    try {
      const er = await invoke("escuchar_rust_status");
      Object.assign(appState.escucharRust, er);
    } catch (_) {}
    try {
      Object.assign(appState.tunnelApps, await invoke("tunnel_apps_get"));
    } catch (_) {}
    try {
      Object.assign(appState.mcpApps, await invoke("mcp_apps_get"));
    } catch (_) {}
    try {
      appState.storePackages = await invoke("store_list");
    } catch (_) {}
    try {
      Object.assign(appState.gamesBridge, await invoke("games_bridge_status"));
    } catch (_) {}
    try {
      Object.assign(appState.fwUpdater, await invoke("fw_updater_status"));
    } catch (_) {}
    try {
      appState.otaWifi = await invoke("patio_bridge_ota_status");
    } catch (_) {}
    renderAll();
  }

  async function pushDeviceCfgPatch(partial) {
    if (!invoke) return;
    const next = Object.assign({}, appState.deviceCfg, partial);
    Object.assign(appState.deviceCfg, next);
    renderDeviceCfgSection();
    try {
      const saved = await invoke("device_cfg_update", { patch: next });
      Object.assign(appState.deviceCfg, saved);
      renderDeviceCfgSection();
    } catch (_) {}
  }

  async function saveNotifyPrefs() {
    if (!invoke) return;
    const prefs = {
      approval_pending: $("prefApproval").checked,
      link_lost: $("prefLinkLost").checked,
      low_battery: $("prefLowBat").checked,
      needs_repair: $("prefNeedsRepair").checked,
    };
    Object.assign(appState.notifyPrefs, prefs);
    try {
      await invoke("notify_prefs_set", { prefs });
    } catch (_) {}
  }

  async function setAutostart(enable) {
    if (!invoke) return;
    try {
      const res = await invoke("set_autostart", { enable });
      appState.snap.autostart_enabled = !!res;
      renderDeviceView();
    } catch (_) {
      renderDeviceView();
    }
  }

  async function previewDryRun(sessionId) {
    if (!invoke) return;
    const box = $("dryRunOut");
    try {
      const payload = await invoke("notion_dry_run_preview", { sessionId });
      box.textContent = JSON.stringify(payload, null, 2);
      box.classList.remove("hidden");
    } catch (err) {
      box.textContent = String(err);
      box.classList.remove("hidden");
    }
  }

  async function startWizardPairing() {
    if (!invoke) return;
    resetWizardSteps();
    setWizardStep(2);
    try {
      await invoke("link_connect_ble");
    } catch (err) {
      setWizardError(String(err));
    }
    await refreshLink();
  }

  /* ---- DOM Event Bindings ---- */
  function bindEvents() {
    document.querySelectorAll("#sidebarNav .nav-item").forEach((btn) => {
      btn.addEventListener("click", () => {
        appState.wizardDismissed = true;
        setView(btn.dataset.view);
      });
    });

    $("statusPill").addEventListener("click", () => {
      appState.wizardDismissed = true;
      setView("device");
    });

    document.querySelectorAll("[data-jump]").forEach((btn) => {
      btn.addEventListener("click", () => setView(btn.dataset.jump));
    });

    $("btnJumpAdvanced").addEventListener("click", () => {
      setView("settings", { openAdvanced: true });
    });

    /* Real / Virtual (ab-sim) toggle & virtual device controls (0.4.2) */
    const switchMode = async (mode) => {
      if (!invoke) return;
      try {
        const st = await invoke("link_set_mode", { mode });
        Object.assign(appState.link, st);
        renderAll();
      } catch (err) {
        $("heroSub").textContent = String(err);
      }
    };
    $("btnModeReal").addEventListener("click", () => switchMode("real"));
    $("btnModeVirtual").addEventListener("click", () => switchMode("virtual"));
    $("btnQuickVirtual").addEventListener("click", () => switchMode("virtual"));

    $("btnSimTestAsk").addEventListener("click", async () => {
      if (!invoke) return;
      try {
        await invoke("approve_send_test");
        refreshApprove();
      } catch (_) {}
    });
    $("btnSimAllow").addEventListener("click", async () => {
      if (!invoke) return;
      try {
        await invoke("sim_answer", { allow: true });
      } catch (_) {}
    });
    $("btnSimDeny").addEventListener("click", async () => {
      if (!invoke) return;
      try {
        await invoke("sim_answer", { allow: false });
      } catch (_) {}
    });
    $("simBatSlider").addEventListener("input", async (e) => {
      const pct = Number(e.target.value);
      $("simBatVal").textContent = pct + " %";
      if (!invoke) return;
      const chg = !!(appState.link.sim && appState.link.sim.charging);
      try {
        await invoke("sim_set_battery", { pct, charging: chg });
      } catch (_) {}
    });
    $("btnSimCharge").addEventListener("click", async () => {
      if (!invoke) return;
      const pct = Number($("simBatSlider").value) || 84;
      const nextChg = !(appState.link.sim && appState.link.sim.charging);
      try {
        await invoke("sim_set_battery", { pct, charging: nextChg });
      } catch (_) {}
    });
    $("btnSimDrop").addEventListener("click", async () => {
      if (!invoke) return;
      try {
        await invoke("sim_toggle_drop");
      } catch (_) {}
    });

    /* Virtual DialKit test buttons (0.5.0) */
    const bumpVirtualDial = async (kind, delta) => {
      if (!invoke) return;
      const sim = appState.link.sim || {};
      const cur = kind === "bright" ? (sim.brightness ?? 70) : (sim.volume ?? 55);
      const next = Math.max(0, Math.min(100, cur + delta));
      try {
        await invoke("sim_dial", { kind, value: next });
      } catch (_) {}
    };
    $("btnSimBrightDown").addEventListener("click", () => bumpVirtualDial("bright", -10));
    $("btnSimBrightUp").addEventListener("click", () => bumpVirtualDial("bright", 10));
    $("btnSimVolDown").addEventListener("click", () => bumpVirtualDial("vol", -10));
    $("btnSimVolUp").addEventListener("click", () => bumpVirtualDial("vol", 10));

    /* Controles del Mac (0.5.0) */
    $("mcBrightSlider").addEventListener("input", async (e) => {
      const value = Number(e.target.value);
      $("mcBrightVal").textContent = value + " %";
      if (!invoke) return;
      try {
        const view = await invoke("mac_controls_set_brightness", { value });
        Object.assign(appState.macControls, view);
        renderMacControlsView();
      } catch (_) {}
    });
    $("mcVolSlider").addEventListener("input", async (e) => {
      const value = Number(e.target.value);
      $("mcVolVal").textContent = value + " %";
      if (!invoke) return;
      try {
        const view = await invoke("mac_controls_set_volume", { value });
        Object.assign(appState.macControls, view);
        renderMacControlsView();
      } catch (_) {}
    });
    $("mcMuteToggle").addEventListener("change", async (e) => {
      if (!invoke) return;
      try {
        const view = await invoke("mac_controls_set_muted", { muted: e.target.checked });
        Object.assign(appState.macControls, view);
        renderMacControlsView();
      } catch (_) {}
    });
    const sendMacMedia = async (action) => {
      if (!invoke) return;
      try {
        const res = await invoke("mac_controls_media", { action });
        if (res && res.state) {
          Object.assign(appState.macControls, res.state);
          renderMacControlsView();
        }
        if (res && res.note && !appState.macControls.now_playing_title) {
          $("mcNowPlayingSub").textContent = res.note;
        }
      } catch (_) {}
    };
    $("btnMcPrev").addEventListener("click", () => sendMacMedia("prev"));
    $("btnMcPlayPause").addEventListener("click", () => sendMacMedia("play_pause"));
    $("btnMcNext").addEventListener("click", () => sendMacMedia("next"));

    $("mcLanToggle").addEventListener("change", async (e) => {
      if (!invoke) return;
      try {
        const st = await invoke("lan_set_enabled", { enabled: e.target.checked });
        Object.assign(appState.lan, st);
        renderMacControlsView();
      } catch (_) {}
    });
    const saveMacPrefs = async () => {
      if (!invoke) return;
      try {
        const view = await invoke("mac_controls_set_prefs", {
          appSwitcherEnabled: $("mcAppSwitcherToggle").checked,
          applyVirtualToHost: $("mcApplyVirtualToggle").checked,
        });
        Object.assign(appState.macControls, view);
        renderMacControlsView();
      } catch (_) {}
    };
    $("mcAppSwitcherToggle").addEventListener("change", saveMacPrefs);
    $("mcApplyVirtualToggle").addEventListener("change", saveMacPrefs);

    /* Pointer (#27), Context Layer (#73) & Island toggle (0.7.0) */
    const savePointerSettings = async () => {
      if (!invoke) return;
      const settings = {
        enabled: $("ptrEnabledToggle").checked,
        flip_to_mute: $("ptrFlipToggle").checked,
        air_speed: Number($("ptrAirSpeed").value),
        air_accel: Number($("ptrAirAccel").value),
        pad_speed: Number($("ptrPadSpeed").value),
        pad_accel: Number($("ptrPadAccel").value),
        scroll_speed: Number($("ptrScroll").value),
        glide: Number($("ptrGlide").value),
      };
      try {
        const snap = await invoke("pointer_set", { settings });
        Object.assign(appState.pointer, snap);
        renderMacControlsView();
      } catch (_) {}
    };
    ["ptrEnabledToggle", "ptrFlipToggle", "ptrAirSpeed", "ptrAirAccel", "ptrPadSpeed", "ptrPadAccel", "ptrScroll", "ptrGlide"].forEach((id) => {
      $(id).addEventListener("change", savePointerSettings);
    });
    $("btnPtrReset").addEventListener("click", async () => {
      if (!invoke) return;
      try {
        const snap = await invoke("pointer_reset");
        Object.assign(appState.pointer, snap);
        renderMacControlsView();
      } catch (_) {}
    });
    $("btnPtrAx").addEventListener("click", () => invoke && invoke("pointer_open_accessibility"));
    window.addEventListener("focus", async () => {
      if (!invoke) return;
      try {
        const ptr = await invoke("pointer_get");
        Object.assign(appState.pointer, ptr);
        renderMacControlsView();
      } catch (_) {}
    });
    $("ctxEnabledToggle").addEventListener("change", async (e) => {
      if (!invoke) return;
      try {
        const snap = await invoke("context_set_enabled", { enabled: e.target.checked });
        Object.assign(appState.context, snap);
        renderMacControlsView();
      } catch (_) {}
    });
    $("setIslandToggle").addEventListener("change", async (e) => {
      if (!invoke) return;
      try {
        const prefs = await invoke("island_set_enabled", { enabled: e.target.checked });
        appState.islandEnabled = !!prefs.enabled;
        renderMacControlsView();
      } catch (_) {}
    });
    $("btnTsRefresh").addEventListener("click", async () => {
      if (!invoke) return;
      try {
        const ts = await invoke("tailscale_push_device");
        Object.assign(appState.tailscale, ts);
        renderSettingsView();
      } catch (_) {}
    });
    $("btnEnvsCheck").addEventListener("click", async () => {
      if (!invoke) return;
      try {
        appState.aiEnvs = await invoke("ai_envs_check");
        renderSettingsView();
      } catch (_) {}
    });

    /* Apps Túnel, MCP & Escuchar Dictionary (0.9.0) */
    const runTerm = async (preset) => {
      if (!invoke) return;
      try {
        Object.assign(appState.tunnelApps, await invoke("tunnel_terminal_run", { preset }));
        renderAppsMcpView();
      } catch (_) {}
    };
    $("btnTermDate").addEventListener("click", () => runTerm("git"));
    $("btnTermUptime").addEventListener("click", () => runTerm("uptime"));
    $("btnTermUname").addEventListener("click", () => runTerm("ls"));
    $("btnTermRun").addEventListener("click", () => {
      const cmd = $("termCmdInput").value.trim();
      if (cmd) runTerm(cmd);
    });
    $("termCmdInput").addEventListener("keydown", (e) => {
      if (e.key === "Enter") {
        const cmd = $("termCmdInput").value.trim();
        if (cmd) runTerm(cmd);
      }
    });
    $("btnReaderLoad").addEventListener("click", async () => {
      if (!invoke) return;
      const body = $("readerBodyInput").value.trim();
      if (!body) return;
      $("tunnelReaderMeta").textContent = "Cargando y enviando al AI Buddy...";
      try {
        Object.assign(appState.tunnelApps, await invoke("tunnel_reader_load", { title: "Lectura rápida", body }));
        renderAppsMcpView();
      } catch (e) {
        $("tunnelReaderMeta").textContent = "Error: " + String(e);
      }
    });
    const btnBeepConn = $("btnBeeperConnect");
    if (btnBeepConn) {
      btnBeepConn.addEventListener("click", async () => {
        if (!invoke) return;
        $("beeperStatusSub").textContent = "Conectando con Beeper Desktop MCP (:23373)...";
        try {
          Object.assign(appState.tunnelApps, await invoke("tunnel_beeper_configure", {
            token: $("beeperTokenInput").value,
            readOnly: $("beeperReadOnlyToggle").checked,
          }));
          $("beeperTokenInput").value = "";
          renderAppsMcpView();
        } catch (err) {
          $("beeperStatusSub").textContent = String(err);
        }
      });
    }
    const btnBeepSync = $("btnBeeperSync");
    if (btnBeepSync) {
      btnBeepSync.addEventListener("click", async () => {
        if (!invoke) return;
        $("beeperStatusSub").textContent = "Leyendo chats desde Beeper MCP...";
        try {
          Object.assign(appState.tunnelApps, await invoke("tunnel_beeper_sync"));
          renderAppsMcpView();
        } catch (err) {
          $("beeperStatusSub").textContent = String(err);
        }
      });
    }
    const roEl = $("beeperReadOnlyToggle");
    if (roEl) {
      roEl.addEventListener("change", async (e) => {
        if (!invoke) return;
        try {
          Object.assign(appState.tunnelApps, await invoke("tunnel_beeper_set_readonly", { readOnly: e.target.checked }));
          renderAppsMcpView();
        } catch (_) {}
      });
    }
    $("btnChatQueue").addEventListener("click", async () => {
      if (!invoke) return;
      try {
        Object.assign(appState.tunnelApps, await invoke("tunnel_chat_queue_draft", {
          recipient: $("chatRecipInput").value,
          message: $("chatMsgInput").value,
        }));
        $("chatQueueSub").textContent = "Solicitud enviada al aparato. Toca el AI Buddy para confirmar envío.";
        renderAppsMcpView();
      } catch (err) {
        $("chatQueueSub").textContent = String(err);
      }
    });
    const btnHomeAdd = $("btnHomeAddAction");
    if (btnHomeAdd) {
      btnHomeAdd.addEventListener("click", async () => {
        if (!invoke) return;
        const name = $("homeActName").value;
        const provider = $("homeProviderSel").value;
        const target = $("homeActTarget").value;
        const sens = /cerradura|puerta|lock|alarm/i.test(name);
        try {
          Object.assign(appState.tunnelApps, await invoke("tunnel_home_add_action", {
            name, provider, target, sensitive: sens,
          }));
          $("homeActName").value = "";
          $("homeActTarget").value = "";
          renderAppsMcpView();
        } catch (err) {
          $("haStatusSub").textContent = String(err);
        }
      });
    }
    $("btnHaSave").addEventListener("click", async () => {
      if (!invoke) return;
      try {
        $("haStatusSub").textContent = "Conectando con Home Assistant...";
        Object.assign(appState.tunnelApps, await invoke("tunnel_ha_configure", {
          url: $("haUrlInput").value,
          token: $("haTokenInput").value,
        }));
        $("haTokenInput").value = "";
        renderAppsMcpView();
      } catch (err) {
        $("haStatusSub").textContent = String(err);
      }
    });
    const btnMcpSync = $("btnMcpSync");
    if (btnMcpSync) {
      btnMcpSync.addEventListener("click", async () => {
        if (!invoke) return;
        $("mcpSyncSub").textContent = "Consultando GitHub y Google Workspace en Mac...";
        try {
          Object.assign(appState.mcpApps, await invoke("mcp_sync_live"));
          renderAppsMcpView();
        } catch (err) {
          $("mcpSyncSub").textContent = String(err);
        }
      });
    }
    const btnMcpToReader = $("btnMcpToReader");
    if (btnMcpToReader) {
      btnMcpToReader.addEventListener("click", async () => {
        if (!invoke) return;
        const items = appState.mcpApps.live_items || [];
        const summary = items.length
          ? items.map((x, i) => `${i + 1}. ${x.title} (${x.subtitle})`).join(" · ")
          : "Sin elementos MCP sincronizados aún. Pulsa Sincronizar MCP primero.";
        try {
          Object.assign(appState.tunnelApps, await invoke("tunnel_reader_load", {
            title: "Resumen MCP (GitHub)",
            body: summary,
          }));
          renderAppsMcpView();
        } catch (_) {}
      });
    }
    $("btnDictAdd").addEventListener("click", async () => {
      if (!invoke) return;
      const term = $("dictTermInput").value.trim();
      if (!term) return;
      try {
        Object.assign(appState.mcpApps, await invoke("escuchar_dict_add", { term }));
        $("dictTermInput").value = "";
        renderListenView();
      } catch (_) {}
    });
    $("gamesBridgeToggle").addEventListener("change", async (e) => {
      if (!invoke) return;
      try {
        Object.assign(appState.gamesBridge, await invoke("games_bridge_set_enabled", { enabled: e.target.checked }));
        renderAppsMcpView();
      } catch (_) {}
    });

    /* Device remote settings, Alarm & Focus (0.6.0) */
    $("devCfgBright").addEventListener("change", (e) => pushDeviceCfgPatch({ brightness: Number(e.target.value) }));
    $("devCfgBright").addEventListener("input", (e) => { $("devCfgBrightVal").textContent = e.target.value + "%"; });
    $("devCfgVol").addEventListener("change", (e) => pushDeviceCfgPatch({ volume: Number(e.target.value) }));
    $("devCfgVol").addEventListener("input", (e) => { $("devCfgVolVal").textContent = e.target.value + "%"; });
    $("btnDevCfgSfx").addEventListener("click", () => pushDeviceCfgPatch({ sfx_clicks: !appState.deviceCfg.sfx_clicks }));
    $("btnDevCfgLang").addEventListener("click", () => pushDeviceCfgPatch({ lang: appState.deviceCfg.lang === "ES" ? "EN" : "ES" }));
    $("btnDevCfgGyro").addEventListener("click", () => pushDeviceCfgPatch({ gyro_on: !appState.deviceCfg.gyro_on }));
    $("btnDevCfgAod").addEventListener("click", () => pushDeviceCfgPatch({ aod: !appState.deviceCfg.aod }));
    $("devAlarmTime").addEventListener("change", (e) => pushDeviceCfgPatch({ alarm_hm: e.target.value.trim() }));
    $("devAlarmOn").addEventListener("change", (e) => pushDeviceCfgPatch({ alarm_on: e.target.checked }));
    $("devFocusMin").addEventListener("change", (e) => pushDeviceCfgPatch({ focus_min: Number(e.target.value) }));
    $("btnDevFocusToggle").addEventListener("click", () => pushDeviceCfgPatch({ focus_active: !appState.deviceCfg.focus_active }));

    /* Agents, Patio, PokePET & Usage (0.6.0) */
    const setSelectedAgentStatus = async (status) => {
      if (!invoke) return;
      const agentId = appState.agents.selected_agent_id || "claude_code";
      try {
        const snap = await invoke("agents_set_status", { agentId, status });
        Object.assign(appState.agents, snap);
        renderAgentsView();
      } catch (_) {}
    };
    $("btnAgIdle").addEventListener("click", () => setSelectedAgentStatus("idle"));
    $("btnAgBusy").addEventListener("click", () => setSelectedAgentStatus("busy"));
    $("btnAgWait").addEventListener("click", () => setSelectedAgentStatus("wait"));
    $("inspUsageSlider").addEventListener("input", (e) => { $("inspUsageVal").textContent = e.target.value + " %"; });
    $("inspUsageSlider").addEventListener("change", async (e) => {
      if (!invoke) return;
      const agentId = appState.agents.selected_agent_id || "claude_code";
      try {
        const snap = await invoke("agents_set_usage", { agentId, pct: Number(e.target.value) });
        Object.assign(appState.agents, snap);
        renderAgentsView();
      } catch (_) {}
    });
    const runPetAction = async (action) => {
      if (!invoke) return;
      try {
        const snap = await invoke("pokepet_action", { action });
        Object.assign(appState.agents, snap);
        renderAgentsView();
      } catch (_) {}
    };
    $("btnPetFeed").addEventListener("click", () => runPetAction("feed"));
    $("btnPetPet").addEventListener("click", () => runPetAction("pet"));
    $("btnPetBall").addEventListener("click", () => runPetAction("ball"));
    $("btnPetNap").addEventListener("click", () => runPetAction("nap"));
    const btnScan = $("btnAgentsScan");
    if (btnScan) {
      btnScan.addEventListener("click", async () => {
        if (!invoke) return;
        try {
          const snap = await invoke("agents_refresh_live");
          Object.assign(appState.agents, snap);
          const ar = await invoke("agent_router_snapshot");
          Object.assign(appState.agentRouter, ar);
          renderAgentsView();
        } catch (_) {}
      });
    }
    const btnSetVoice = $("btnSetVoiceAgent");
    if (btnSetVoice) {
      btnSetVoice.addEventListener("click", async () => {
        if (!invoke) return;
        const aid = appState.agents.selected_agent_id || "xiaozhi";
        try {
          const ar = await invoke("agent_router_set_active_voice", { agentId: aid });
          Object.assign(appState.agentRouter, ar);
          renderAgentsView();
        } catch (_) {}
      });
    }
    const btnSaveRoute = $("btnSaveAgentRoute");
    if (btnSaveRoute) {
      btnSaveRoute.addEventListener("click", async () => {
        if (!invoke) return;
        const aid = appState.agents.selected_agent_id || "claude_code";
        const kind = $("inspRouteKind").value;
        const target = ($("inspRouteTarget").value || "").trim();
        const prev = (appState.agentRouter.routes && appState.agentRouter.routes[aid]) || {
          agent_id: aid,
          kind,
          beeper_chat_id: "",
          beeper_chat_label: "",
          maritime_agent: "",
          omniroute_model: "auto/smart",
          custom_cmd: "",
          last_reply: "",
          last_status: "",
        };
        const cfg = Object.assign({}, prev, { agent_id: aid, kind });
        if (kind === "beeper_chat") {
          cfg.beeper_chat_id = target;
          if (!cfg.beeper_chat_label || prev.beeper_chat_id !== target) {
            cfg.beeper_chat_label = target ? `chatID ${target}` : "";
          }
        } else if (kind === "maritime") {
          cfg.maritime_agent = target || "OpenClaw Agent";
        } else if (kind === "custom_cmd") {
          cfg.custom_cmd = target;
        } else if (kind === "omniroute") {
          cfg.omniroute_model = target || "auto/smart";
        }
        try {
          const ar = await invoke("agent_router_set_route", { config: cfg });
          Object.assign(appState.agentRouter, ar);
          renderAgentsView();
        } catch (err) {
          if ($("inspTestReply")) $("inspTestReply").textContent = String(err);
        }
      });
    }
    const btnSearchBeeper = $("btnSearchBeeperChats");
    if (btnSearchBeeper) {
      btnSearchBeeper.addEventListener("click", async () => {
        if (!invoke) return;
        const sel = (appState.agents.agents || []).find((a) => a.id === appState.agents.selected_agent_id);
        const q = ($("inspBeeperQuery").value || "").trim() || (sel ? sel.name.split(" ")[0] : "");
        const wrap = $("inspBeeperResults");
        if (wrap) wrap.innerHTML = `<span class="tag">Buscando "${escapeHtml(q)}" en Beeper...</span>`;
        try {
          const chats = await invoke("agent_router_search_beeper", { query: q });
          appState.agentRouter.beeperMatches = Array.isArray(chats) ? chats : [];
          renderBeeperPickerResults();
        } catch (err) {
          if (wrap) wrap.innerHTML = `<span class="tag warn">${escapeHtml(String(err))}</span>`;
        }
      });
    }
    const btnTestAgent = $("btnTestAgentMsg");
    if (btnTestAgent) {
      btnTestAgent.addEventListener("click", async () => {
        if (!invoke) return;
        const aid = appState.agents.selected_agent_id || "claude_code";
        const prompt = ($("inspTestPrompt").value || "").trim();
        if (!prompt) return;
        const out = $("inspTestReply");
        if (out) out.textContent = "Esperando respuesta del agente...";
        try {
          const res = await invoke("agent_router_send_message", { agentId: aid, prompt });
          if (out) out.textContent = `[${res.kind} · ${res.latency_ms} ms] ${res.reply}`;
          $("inspTestPrompt").value = "";
        } catch (err) {
          if (out) out.textContent = "Error: " + String(err);
        }
      });
    }
    const btnClearHist = $("btnClearAgentHistory");
    if (btnClearHist) {
      btnClearHist.addEventListener("click", async () => {
        if (!invoke) return;
        const aid = appState.agents.selected_agent_id || "claude_code";
        try {
          const ar = await invoke("agent_router_clear_history", { agentId: aid });
          Object.assign(appState.agentRouter, ar);
          renderAgentsView();
        } catch (_) {}
      });
    }

    /* QR Pairing validation & optional camera scan (0.5.0, #26) */
    let qrStream = null;
    const stopQrCam = () => {
      if (qrStream) {
        qrStream.getTracks().forEach((t) => t.stop());
        qrStream = null;
      }
      $("wizQrVideo").classList.add("hidden");
    };
    const validateQrText = async (payload) => {
      if (!invoke) return;
      try {
        const info = await invoke("qr_validate_payload", { payload });
        $("wizQrStatus").textContent =
          "QR AB1 válido (" + info.device_id + " · pk " + info.peer_pk_prefix + "). Pulsa Empezar emparejado para completar el vínculo.";
      } catch (err) {
        $("wizQrStatus").textContent = String(err);
      }
    };
    $("btnWizQrValidate").addEventListener("click", () => validateQrText($("wizQrInput").value));
    $("btnWizQrCamera").addEventListener("click", async () => {
      if (qrStream) {
        stopQrCam();
        $("wizQrStatus").textContent = "Cámara detenida.";
        return;
      }
      if (!navigator.mediaDevices || !navigator.mediaDevices.getUserMedia) {
        $("wizQrStatus").textContent = "Cámara no disponible en esta vista; pega el código AB1 manualmente.";
        return;
      }
      try {
        qrStream = await navigator.mediaDevices.getUserMedia({ video: { facingMode: "environment" } });
        const vid = $("wizQrVideo");
        vid.srcObject = qrStream;
        vid.classList.remove("hidden");
        await vid.play();
        if (typeof window.BarcodeDetector === "function") {
          const det = new window.BarcodeDetector({ formats: ["qr_code"] });
          $("wizQrStatus").textContent = "Apunta la cámara al QR de tu AI Buddy...";
          const tick = async () => {
            if (!qrStream) return;
            try {
              const codes = await det.detect(vid);
              if (codes && codes.length && codes[0].rawValue) {
                $("wizQrInput").value = codes[0].rawValue;
                stopQrCam();
                validateQrText(codes[0].rawValue);
                return;
              }
            } catch (_) {}
            setTimeout(tick, 350);
          };
          tick();
        } else {
          $("wizQrStatus").textContent = "Cámara abierta; si tu sistema no tiene BarcodeDetector, pega el código AB1 arriba.";
        }
      } catch (_) {
        $("wizQrStatus").textContent = "Permiso de cámara denegado o cámara ocupada. Puedes usar el código manual o el método de 3 números.";
      }
    });

    /* Autostart toggles */
    ["devAutostart", "setAutostart", "wizAutostart"].forEach((id) => {
      $(id).addEventListener("change", (e) => setAutostart(e.target.checked));
    });

    /* Wizard buttons */
    $("btnWizSkip").addEventListener("click", () => {
      appState.wizardDismissed = true;
      setView("device");
    });
    $("btnWizStart").addEventListener("click", startWizardPairing);
    $("btnWizRetry2").addEventListener("click", startWizardPairing);
    $("btnWizBack2").addEventListener("click", () => setWizardStep(1));
    $("btnWizCancel3").addEventListener("click", () => {
      appState.wizardDismissed = true;
      setView("device");
    });
    $("btnWizRetryPair").addEventListener("click", async () => {
      if (!invoke) return;
      setWizardError("");
      delete appState.wizardSteps.pair;
      delete appState.wizardSteps.sas;
      delete appState.wizardSteps.keychain;
      renderWizardChecklist();
      try {
        await invoke("link_pair");
      } catch (err) {
        setWizardError(String(err));
      }
    });
    $("btnWizDone").addEventListener("click", () => {
      appState.wizardDismissed = true;
      setView("device");
    });

    /* Control remoto keys & keyboard shortcuts */
    document.querySelectorAll("#remotePad .remote-key").forEach((btn) => {
      btn.addEventListener("click", () => {
        const allowNow = appState.link.up || appState.control.selected_id === "mac_media";
        if (!invoke || !allowNow) return;
        invoke("link_send_remote", {
          key: btn.dataset.k,
          target: appState.control.selected_id,
        }).catch(() => {});
      });
    });

    window.addEventListener("keydown", (e) => {
      const allowNow = appState.link.up || appState.control.selected_id === "mac_media";
      if (appState.currentView !== "remote_control" || !allowNow || !invoke) return;
      if (e.target && ["INPUT", "TEXTAREA", "SELECT"].includes(e.target.tagName)) return;
      const map = {
        ArrowUp: "up",
        ArrowDown: "down",
        ArrowLeft: "left",
        ArrowRight: "right",
        Enter: "ok",
        Escape: "back",
        Backspace: "back",
        " ": "play_pause",
      };
      const k = map[e.key];
      if (!k) return;
      e.preventDefault();
      invoke("link_send_remote", { key: k, target: appState.control.selected_id }).catch(() => {});
    });

    /* Approvals */
    $("btnAskCancel").addEventListener("click", async () => {
      if (!invoke) return;
      try {
        await invoke("approve_cancel");
      } catch (_) {}
      refreshApprove();
    });

    $("btnApproveTest").addEventListener("click", async () => {
      if (!invoke) return;
      try {
        await invoke("approve_send_test");
        $("approveTestSub").textContent = "Tarjeta de prueba enviada. Toca el aparato para permitir o gira atrás para denegar.";
      } catch (err) {
        $("approveTestSub").textContent = String(err);
      }
      refreshApprove();
    });

    $("btnHookToggle").addEventListener("click", async () => {
      if (!invoke) return;
      const removing = !!appState.approve.hook_installed;
      try {
        await invoke(removing ? "approve_uninstall_hook" : "approve_install_hook");
        $("approveHookSub").textContent = removing
          ? "Hook quitado de ~/.claude/settings.json (respaldo creado)."
          : "Hook instalado en ~/.claude/settings.json (respaldo creado).";
      } catch (err) {
        $("approveHookSub").textContent = "Error actualizando hook: " + String(err);
      }
      refreshApprove();
    });

    /* Notifications */
    ["prefApproval", "prefLinkLost", "prefLowBat", "prefNeedsRepair"].forEach((id) => {
      $(id).addEventListener("change", saveNotifyPrefs);
    });
    $("btnNotifyTest").addEventListener("click", async () => {
      if (!invoke) return;
      try {
        await invoke("notify_test");
        $("notifyTestSub").textContent = "Notificación enviada. Si no la ves, revisa Ajustes del Sistema > Notificaciones.";
      } catch (err) {
        $("notifyTestSub").textContent = "No pude enviar el aviso: " + String(err);
      }
    });

    /* Settings > Advanced */
    $("btnAdvRepair").addEventListener("click", () => openWizard(1));
    $("btnAdvDisconnect").addEventListener("click", async () => {
      if (!invoke) return;
      try {
        await invoke("link_disconnect");
      } catch (_) {}
      refreshLink();
    });
    $("btnAdvForget").addEventListener("click", async () => {
      if (!invoke) return;
      if (!window.confirm("¿Olvidar el emparejamiento de este AI Buddy en macOS?")) return;
      try {
        await invoke("link_unpair");
        await refreshLink();
        openWizard(1);
      } catch (_) {}
    });
    $("btnAdvSim").addEventListener("click", async () => {
      if (!invoke) return;
      try {
        await invoke("link_connect_sim", { port: 7421 });
        await refreshLink();
        setView("device");
      } catch (err) {
        $("advPairSub").textContent = String(err);
      }
    });
    $("btnAdvRestartBridge").addEventListener("click", async () => {
      if (!invoke) return;
      try {
        await invoke("restart_bridge");
      } catch (_) {}
      setTimeout(refreshSnapshot, 1200);
    });
    $("btnAdvLogs").addEventListener("click", () => invoke && invoke("open_logs_dir"));

    const pinInput = $("advPinInput");
    const copyPinBtn = $("btnAdvCopyPin");
    pinInput.addEventListener("input", () => {
      pinInput.value = pinInput.value.replace(/\D/g, "").slice(0, 6);
      copyPinBtn.disabled = pinInput.value.length !== 6;
    });
    copyPinBtn.addEventListener("click", async () => {
      if (pinInput.value.length === 6) {
        await navigator.clipboard.writeText(pinInput.value);
        $("advLegacyBleSub").textContent = "PIN copiado al portapapeles.";
      }
    });
    $("btnAdvLegacyBle").addEventListener("click", async () => {
      if (!invoke) return;
      try {
        await invoke(appState.snap.ble_running ? "stop_ble_client" : "start_ble_client");
        await refreshSnapshot();
      } catch (err) {
        $("advLegacyBleSub").textContent = String(err);
      }
    });
  }

  /* ---- Live Backend Events ---- */
  function bindBackendEvents() {
    if (!listen) return;

    listen("link", ({ payload: p }) => {
      if (!p) return;
      if (p.kind === "status") {
        Object.assign(appState.link, p);
        renderAll();
      } else if (p.kind === "step") {
        appState.wizardSteps[p.id] = { state: p.state, note: p.note };
        renderWizardChecklist();
      } else if (p.kind === "need_pin") {
        if (appState.wizardActive) {
          setWizardStep(2);
          $("wizPinCallout").classList.remove("hidden");
        }
      } else if (p.kind === "sas" && Array.isArray(p.sas)) {
        p.sas.forEach((n, i) => {
          const el = $("wizSas" + i);
          if (el) el.textContent = String(n).padStart(2, "0");
        });
        setWizardError("");
        if (appState.wizardActive) setWizardStep(3);
      } else if (p.kind === "paired") {
        appState.link.paired = true;
        if (p.keychain === false) {
          setWizardError("Emparejado, pero la clave no se guardó en el Llavero de macOS.");
        } else {
          setWizardError("");
          if (appState.wizardActive) setWizardStep(4);
        }
        renderAll();
      } else if (p.kind === "pair_failed") {
        if (typeof p.attempts_left === "number") {
          appState.link.sas_attempts_left = p.attempts_left;
        }
        setWizardError(p.msg || "No se completó el emparejamiento.");
        renderMirrorCard();
      } else if (p.kind === "error") {
        setWizardError(p.msg || "Ocurrió un error en el enlace.");
      } else if (p.kind === "conn") {
        appState.link.conn = !!p.on;
        if (!p.on) appState.link.up = false;
        renderAll();
      } else if (p.kind === "session") {
        appState.link.up = !!p.up;
        renderAll();
      }
    });

    listen("sim", ({ payload }) => {
      if (!payload) return;
      appState.link.sim = payload;
      renderMirrorCard();
    });

    listen("mac_controls", ({ payload }) => {
      if (!payload) return;
      Object.assign(appState.macControls, payload);
      renderMacControlsView();
    });

    listen("agents", ({ payload }) => {
      if (!payload) return;
      Object.assign(appState.agents, payload);
      renderAgentsView();
      renderUsageView();
    });

    listen("agent_router", ({ payload }) => {
      if (!payload) return;
      Object.assign(appState.agentRouter, payload);
      renderAgentsView();
    });

    listen("device_cfg", ({ payload }) => {
      if (!payload) return;
      Object.assign(appState.deviceCfg, payload);
      renderDeviceCfgSection();
    });

    listen("pointer", ({ payload }) => {
      if (!payload) return;
      Object.assign(appState.pointer, payload);
      renderMacControlsView();
    });

    listen("context", ({ payload }) => {
      if (!payload) return;
      Object.assign(appState.context, payload);
      renderMacControlsView();
    });

    listen("island_prefs", ({ payload }) => {
      if (!payload) return;
      appState.islandEnabled = !!payload.enabled;
      renderMacControlsView();
    });

    listen("navigate_view", ({ payload }) => {
      if (typeof payload === "string") {
        appState.wizardDismissed = true;
        setView(payload);
      }
    });

    listen("tunnel_apps", ({ payload }) => {
      if (!payload) return;
      Object.assign(appState.tunnelApps, payload);
      renderAppsMcpView();
    });

    listen("mcp_apps", ({ payload }) => {
      if (!payload) return;
      Object.assign(appState.mcpApps, payload);
      renderAppsMcpView();
      renderListenView();
    });

    listen("patio-bridge-approvals", ({ payload }) => {
      if (payload) { appState.patioApprovals = payload; renderPatioApprovals(); }
    });
    listen("approve", ({ payload }) => {
      if (!payload) return;
      appState.approve.pending = payload.pending || null;
      if (Array.isArray(payload.queue)) {
        appState.approve.queue = payload.queue;
      }
      if (Array.isArray(payload.history)) {
        appState.approve.history = payload.history;
      }
      renderApprovalsView();
      renderDeviceView();
    });
  }

  /* ---- Phase 3: Usage Dashboard, Integrated Patio Micro-App & Mac Bridge ---- */
  function renderUsageView() {
    const U = (appState.agents && appState.agents.usage) || {};
    const title = $("usageDashTitle");
    if (title) {
      title.textContent = U.live
        ? (U.total_tokens_label || "0 tok") + " · " + (U.est_cost_label || "$0.00") + " (30d)"
        : "Scanning local usage sources...";
    }
    const sub = $("usageDashSub");
    if (sub && U.source_note) sub.textContent = U.source_note;
    const pctTag = $("usageDashPct");
    if (pctTag) {
      const pct = Number(U.quota_pct || 0);
      pctTag.textContent = pct + " %";
      pctTag.className = "tag mono " + (pct >= 90 ? "warn" : U.live ? "ok" : "accent");
    }
    if ($("usageKpiTokens")) $("usageKpiTokens").textContent = U.total_tokens_label || "0 tok";
    if ($("usageKpiCost")) $("usageKpiCost").textContent = U.est_cost_label || "$0.00";
    if ($("usageKpiActive")) $("usageKpiActive").textContent = String(U.active_agents_count || 0);
    if ($("usageKpiSessions")) $("usageKpiSessions").textContent = String(U.sessions_scanned || 0);
    const wrap = $("usageBreakdownList");
    if (!wrap) return;
    const rows = Array.isArray(U.per_agent) ? U.per_agent : [];
    wrap.innerHTML = "";
    if (rows.length === 0) {
      const empty = document.createElement("div");
      empty.className = "row";
      empty.innerHTML = '<div class="row-sub">No per-agent usage rows detected yet. Click Scan now.</div>';
      wrap.appendChild(empty);
      return;
    }
    for (const r of rows) {
      const row = document.createElement("div");
      row.className = "row";
      const pct = Math.max(0, Math.min(100, Number(r.quota_pct || 0)));
      const badgeCls = r.running ? "tag ok" : "tag";
      const badgeTxt = r.running ? "Running" : (r.source || "Local");
      const fillCls = pct >= 85 ? "usage-bar-fill warn" : "usage-bar-fill";
      row.innerHTML =
        '<div class="usage-agent-row"><div class="usage-agent-head"><div>' +
        '<span class="row-title">' + escapeHtml(r.name) + '</span>' +
        '<span class="row-sub mono"> · ' + escapeHtml(r.source || "") + ' · ' + escapeHtml(r.quota_note || "") + '</span>' +
        '</div><div class="row-actions">' +
        '<span class="tag mono">' + escapeHtml(r.tokens_label || "0 tok") + '</span>' +
        '<span class="tag mono">' + escapeHtml(r.cost_label || "$0.00") + '</span>' +
        '<span class="' + badgeCls + '">' + escapeHtml(badgeTxt) + '</span>' +
        '</div></div><div class="usage-bar-track"><div class="' + fillCls + '"></div></div></div>';
      const fillEl = row.querySelector(".usage-bar-fill");
      if (fillEl) fillEl.style.width = pct + "%";
      wrap.appendChild(row);
    }
  }


  function renderPatioApprovals() {
    const A = appState.patioApprovals || { pending: [], history: [] };
    const pend = Array.isArray(A.pending) ? A.pending : [];
    const hist = Array.isArray(A.history) ? A.history : [];
    const tag = $("patioApprovalPendingTag");
    if (tag) {
      tag.textContent = pend.length + " pending";
      tag.className = "tag mono " + (pend.length > 0 ? "warn" : "ok");
    }
    const list = $("patioApprovalList");
    if (!list) return;
    if (pend.length === 0 && hist.length === 0) {
      list.innerHTML = '<div class="row-sub">No watch approvals in this session yet.</div>';
      return;
    }
    let html = "";
    for (const p of pend) {
      html += '<div class="row-sub mono"><strong>[PENDING · ' + escapeHtml(p.risk || "medium") + ' · ' + escapeHtml(String(p.remaining_sec || 0)) + 's]</strong> ' + escapeHtml(p.agent_id || "") + ': ' + escapeHtml(p.action || "") + ' — ' + escapeHtml(p.summary || "") + '</div>';
    }
    for (const h of hist.slice(0, 8)) {
      const st = escapeHtml(h.status || "");
      html += '<div class="row-sub mono">[' + st.toUpperCase() + ' · ' + escapeHtml(h.source || "") + '] ' + escapeHtml(h.agent_id || "") + ': ' + escapeHtml(h.action || "") + '</div>';
    }
    list.innerHTML = html;
  }

  function renderPatioView() {
    const B = appState.patioBridge || {};
    const title = $("patioBridgeTitle");
    if (title) title.textContent = "Patio Mac Bridge (:" + (B.port || 7435) + ") · " + (B.requests_served || 0) + " device polls";
    const urls = $("patioBridgeUrls");
    if (urls) {
      const tsPart = B.tailscale_url ? (" · Tailscale: " + B.tailscale_url) : " · Tailscale: offline";
      const pollPart = B.last_device_poll ? (" · Last poll: " + B.last_device_poll.slice(11, 19) + "Z") : "";
      urls.textContent = "LAN: http://" + (B.lan_ip || "127.0.0.1") + ":" + (B.port || 7435) + tsPart + pollPart;
    }
    const hs = $("patioHotspotUrls");
    if (hs) {
      const hlist = Array.isArray(B.hotspot_urls) && B.hotspot_urls.length ? B.hotspot_urls : (B.bridge_url ? [B.bridge_url] : []);
      hs.textContent = hlist.length ? ("Active LAN / Hotspot URLs: " + hlist.join("  ·  ")) : "Active LAN / Hotspot URLs: offline (connect Wi-Fi or phone hotspot)";
    }
    renderPatioApprovals();
    const badge = $("patioBridgeBadge");
    if (badge) {
      badge.textContent = B.listening ? "Listening" : "Stopped";
      badge.className = "tag mono " + (B.listening ? "ok" : "warn");
    }
    const tokTag = $("patioTokenPrefix");
    if (tokTag) {
      tokTag.textContent = B.token_set ? ("Token: " + (B.token_prefix || "") + "...") : "No token";
      tokTag.className = "tag mono " + (B.token_set ? "accent" : "warn");
    }
    const chkTs = $("chkPatioTailscale");
    if (chkTs) chkTs.checked = !!B.prefer_tailscale;
    const serialMeta = $("patioSerialMeta");
    if (serialMeta) {
      const ports = Array.isArray(B.serial_ports) ? B.serial_ports : [];
      serialMeta.textContent = ports.length
        ? ("ESP32 USB detected: " + ports.join(", ") + " · Active bridge target: " + (B.bridge_url || ""))
        : "No ESP32 USB serial port detected (/dev/cu.usbmodem*). Connect via USB to provision.";
    }
    const navDot = $("navPatioDot");
    if (navDot) navDot.classList.toggle("hidden", !(B.total_unread_dms > 0));
    const urlInput = $("patioWebUrlInput");
    const targetUrl = B.patio_web_url || "https://ai-buddy-patio.lovable.app";
    if (urlInput && document.activeElement !== urlInput) urlInput.value = targetUrl;
    const frame = $("patioMicroAppFrame");
    if (frame && appState.currentView === "patio" && appState.patioFrameLoadedUrl !== targetUrl) {
      frame.src = targetUrl;
      appState.patioFrameLoadedUrl = targetUrl;
    }
  }

  function renderSelectedAgentDmThread() {
    const box = $("inspDmThread");
    const unreadEl = $("inspDmUnread");
    if (!box) return;
    const th = appState.patioDmThread || { unread: 0, messages: [] };
    if (unreadEl) {
      unreadEl.textContent = (th.unread || 0) + " unread";
      unreadEl.className = "tag mono " + (th.unread > 0 ? "accent" : "");
    }
    box.innerHTML = "";
    const msgs = Array.isArray(th.messages) ? th.messages : [];
    if (msgs.length === 0) {
      const empty = document.createElement("div");
      empty.className = "row-sub";
      empty.textContent = "No bridge DMs with this agent yet. Messages from ESP32 or here appear live.";
      box.appendChild(empty);
      return;
    }
    const aid = (appState.agents && appState.agents.selected_agent_id) || "claude_code";
    const stList = (appState.agentsStatus && Array.isArray(appState.agentsStatus.agents)) ? appState.agentsStatus.agents : [];
    const ast = stList.find((x) => x.id === aid) || null;
    const badge = $("inspDmBackendBadge");
    if (badge && ast) {
      badge.textContent = ast.thinking ? "Thinking..." : (ast.reachable ? (ast.backend + " ready") : (ast.backend + " offline"));
      badge.className = "tag mono " + (ast.thinking ? "accent" : (ast.reachable ? "ok" : ""));
    }
    const metaEl = $("inspDmMeta");
    if (metaEl && ast) {
      const sttTag = appState.agentsStatus.stt_ready ? "Voice STT ready" : ("Voice STT: " + (appState.agentsStatus.stt_detail || "offline"));
      metaEl.textContent = ast.last_error ? ("Last error: " + ast.last_error) : (ast.status_detail + " · " + sttTag);
    }
    for (const m of msgs) {
      const div = document.createElement("div");
      div.className = "dm-bubble " + (m.sender === "owner" ? "owner" : "agent");
      const viaTag = m.via === "voice" ? " [voice]" : "";
      div.innerHTML = "<div>" + escapeHtml(m.body) + '</div><div class="dm-bubble-meta mono">' + escapeHtml(m.sender + viaTag) + " · " + escapeHtml((m.created_at || "").slice(11, 19)) + "</div>";
      box.appendChild(div);
    }
    if (ast && ast.thinking) {
      const thDiv = document.createElement("div");
      thDiv.className = "dm-bubble agent";
      thDiv.innerHTML = "<div>Thinking...</div>";
      box.appendChild(thDiv);
    }
    box.scrollTop = box.scrollHeight;
  }

  async function refreshSelectedAgentDmThread() {
    if (!invoke) return;
    const aid = (appState.agents && appState.agents.selected_agent_id) || "claude_code";
    try {
      const [th, agSt] = await Promise.all([
        invoke("patio_bridge_dms_get", { agentId: aid }),
        invoke("patio_bridge_agents_status").catch(() => null),
      ]);
      if (agSt) appState.agentsStatus = agSt;
      if (th) { appState.patioDmThread = th; renderSelectedAgentDmThread(); }
    } catch (_) {}
  }

  async function refreshPatioBridge() {
    if (!invoke) return;
    try {
      const st = await invoke("patio_bridge_status");
      try {
        appState.otaWifi = await invoke("patio_bridge_ota_status");
      } catch (_) {}
      const btnOtaStage = $("btnOtaStage");
      if (btnOtaStage && !btnOtaStage.dataset.bound) {
        btnOtaStage.dataset.bound = "1";
        btnOtaStage.addEventListener("click", async () => {
          const p = ($("otaBinPathInput") ? $("otaBinPathInput").value : "").trim();
          if (!p) return;
          try {
            appState.otaWifi = await invoke("patio_bridge_ota_stage", { binPath: p, version: null, buildVariant: null, notes: null });
            renderAll();
          } catch (e) {
            if ($("otaWifiSub")) $("otaWifiSub").textContent = "Error: " + String(e);
          }
        });
      }
      const btnOtaAuto = $("btnOtaAuto");
      if (btnOtaAuto && !btnOtaAuto.dataset.bound) {
        btnOtaAuto.dataset.bound = "1";
        btnOtaAuto.addEventListener("click", async () => {
          try {
            appState.otaWifi = await invoke("patio_bridge_ota_auto_detect");
            if ($("otaBinPathInput") && appState.otaWifi && appState.otaWifi.bin_path) {
              $("otaBinPathInput").value = appState.otaWifi.bin_path;
            }
            renderAll();
          } catch (e) {
            if ($("otaWifiSub")) $("otaWifiSub").textContent = "Error: " + String(e);
          }
        });
      }
      try { appState.patioApprovals = await invoke("patio_bridge_approvals_status"); } catch (_) {}
      if (st) { Object.assign(appState.patioBridge, st); renderPatioView(); }
    } catch (_) {}
  }

  function bindPhase3Events() {
    $("btnUsageScan")?.addEventListener("click", async () => {
      if (!invoke) return;
      try {
        const snap = await invoke("agents_refresh_live");
        if (snap) { Object.assign(appState.agents, snap); renderAgentsView(); renderUsageView(); }
      } catch (_) {}
    });
    $("btnPatioProvision")?.addEventListener("click", async () => {
      if (!invoke) return;
      const out = $("patioSerialOut");
      if (out) out.textContent = "Provisioning ESP32 over USB serial (setting bridge URL + 64-hex token + polling)...";
      try {
        const res = await invoke("patio_bridge_provision_serial", { port: null });
        if (out) out.textContent = "[" + res.port + "] Target: " + res.bridge_url + " · token=" + (res.token_set ? "set" : "missing") + " · health=" + (res.health_ok ? "OK" : "pending") + "\n" + (res.status_output || "");
        refreshPatioBridge();
      } catch (e) { if (out) out.textContent = "Provision error: " + String(e); }
    });
    $("btnPatioSerialStatus")?.addEventListener("click", async () => {
      if (!invoke) return;
      const out = $("patioSerialOut");
      if (out) out.textContent = "Reading patio status over USB serial...";
      try {
        const res = await invoke("patio_bridge_serial_status", { port: null });
        if (out) out.textContent = "[" + res.port + "] token=" + (res.token_set ? "set" : "missing") + " · health=" + (res.health_ok ? "OK" : "check") + "\n" + (res.status_output || "");
        refreshPatioBridge();
      } catch (e) { if (out) out.textContent = "Serial status error: " + String(e); }
    });

    $("btnPatioCopyUrl")?.addEventListener("click", async () => {
      const B = appState.patioBridge || {};
      const url = B.bridge_url || ("http://" + (B.lan_ip || "127.0.0.1") + ":" + (B.port || 7435));
      try {
        await navigator.clipboard.writeText(url);
        const out = $("patioSerialOut");
        if (out) out.textContent = "Copied Hub URL to clipboard: " + url;
      } catch (_) {}
    });
    $("btnPatioMcpCopy")?.addEventListener("click", async () => {
      const url = $("patioMcpUrl")?.textContent?.trim() || "http://127.0.0.1:7435/api/mcp";
      try {
        await navigator.clipboard.writeText(url);
        if ($("patioMcpBadge")) $("patioMcpBadge").textContent = "Copied";
      } catch (_) {}
    });
    $("btnPatioMcpTest")?.addEventListener("click", async () => {
      if (!invoke) return;
      const outEl = $("patioMcpOut");
      const badgeEl = $("patioMcpBadge");
      try {
        if (badgeEl) badgeEl.textContent = "Running...";
        const res = await invoke("patio_bridge_mcp_test");
        const sc = res?.result?.structuredContent || res;
        if (outEl) outEl.textContent = JSON.stringify(sc, null, 2);
        if (badgeEl) badgeEl.textContent = res?.error ? "Error" : "OK";
      } catch (err) {
        if (outEl) outEl.textContent = String(err);
        if (badgeEl) badgeEl.textContent = "Error";
      }
    });
    $("btnPatioRefreshIps")?.addEventListener("click", () => {
      refreshPatioBridge();
    });
    $("btnPatioApprovalTest")?.addEventListener("click", async () => {
      if (!invoke) return;
      const stEl = $("patioApprovalStatus");
      try {
        const snap = await invoke("patio_bridge_approvals_create_test", {
          agentId: "codex",
          action: "Deploy demo build",
          summary: "Approve live demo action on AI Buddy watch",
          risk: "medium",
          ttlSec: 60,
        });
        if (snap) { appState.patioApprovals = snap; renderPatioApprovals(); }
        if (stEl) stEl.textContent = "Test approval queued for watch. Tap Approve or Deny on the watch screen.";
      } catch (e) {
        if (stEl) stEl.textContent = "Approval test error: " + String(e);
      }
    });

    $("btnPatioRotateToken")?.addEventListener("click", async () => {
      if (!invoke) return;
      try {
        const st = await invoke("patio_bridge_rotate_token");
        Object.assign(appState.patioBridge, st);
        renderPatioView();
        const out = $("patioSerialOut");
        if (out) out.textContent = "Token rotated in macOS Keychain. Click Provision ESP32 (USB) to sync the watch.";
      } catch (_) {}
    });
    $("chkPatioTailscale")?.addEventListener("change", async (ev) => {
      if (!invoke) return;
      try {
        const st = await invoke("patio_bridge_set_config", { preferTailscale: !!ev.target.checked });
        Object.assign(appState.patioBridge, st);
        renderPatioView();
      } catch (_) {}
    });
    $("btnPatioLoadUrl")?.addEventListener("click", async () => {
      if (!invoke) return;
      const val = ($("patioWebUrlInput")?.value || "").trim();
      if (!val) return;
      try {
        const st = await invoke("patio_bridge_set_config", { patioWebUrl: val });
        Object.assign(appState.patioBridge, st);
        appState.patioFrameLoadedUrl = "";
        renderPatioView();
      } catch (e) { const out = $("patioSerialOut"); if (out) out.textContent = "Invalid URL: " + String(e); }
    });
    $("btnPatioReloadFrame")?.addEventListener("click", () => {
      const frame = $("patioMicroAppFrame");
      const url = (appState.patioBridge && appState.patioBridge.patio_web_url) || "https://ai-buddy-patio.lovable.app";
      if (frame) { frame.src = url; appState.patioFrameLoadedUrl = url; }
    });
    $("btnPatioOpenWindow")?.addEventListener("click", async () => {
      if (!invoke) return;
      try { await invoke("patio_open_window"); } catch (e) { const out = $("patioSerialOut"); if (out) out.textContent = "Could not open Patio window: " + String(e); }
    });
    $("btnDmBridgeSend")?.addEventListener("click", async () => {
      if (!invoke) return;
      const inp = $("inspDmInput");
      const body = (inp?.value || "").trim();
      if (!body) return;
      const aid = (appState.agents && appState.agents.selected_agent_id) || "claude_code";
      if (inp) inp.value = "";
      try {
        const th = await invoke("patio_bridge_dm_send", { agentId: aid, body });
        if (th) { appState.patioDmThread = th; renderSelectedAgentDmThread(); }
      } catch (_) {}
    });
    $("btnDmBridgeMarkRead")?.addEventListener("click", async () => {
      if (!invoke) return;
      const aid = (appState.agents && appState.agents.selected_agent_id) || "claude_code";
      try {
        const st = await invoke("patio_bridge_dm_mark_read", { agentId: aid });
        Object.assign(appState.patioBridge, st);
        renderPatioView();
        refreshSelectedAgentDmThread();
      } catch (_) {}
    });
    $("btnDmBridgeRetry")?.addEventListener("click", async () => {
      if (!invoke) return;
      const aid = (appState.agents && appState.agents.selected_agent_id) || "claude_code";
      try {
        const th = await invoke("patio_bridge_dm_retry", { agentId: aid });
        if (th) { appState.patioDmThread = th; refreshSelectedAgentDmThread(); }
      } catch (e) { const el = $("inspDmMeta"); if (el) el.textContent = "Retry error: " + String(e); }
    });
    $("btnDmBridgeClear")?.addEventListener("click", async () => {
      if (!invoke) return;
      const aid = (appState.agents && appState.agents.selected_agent_id) || "claude_code";
      try {
        const th = await invoke("patio_bridge_dm_clear", { agentId: aid });
        if (th) { appState.patioDmThread = th; refreshSelectedAgentDmThread(); }
      } catch (_) {}
    });
    $("btnInspProbeRoute")?.addEventListener("click", async () => {
      if (!invoke) return;
      const aid = (appState.agents && appState.agents.selected_agent_id) || "claude_code";
      const out = $("inspTestReply");
      if (out) out.textContent = "Probing backend connection...";
      try {
        const res = await invoke("agent_router_probe_backend", { agentId: aid });
        if (out) out.textContent = (res.reachable ? "ONLINE" : "OFFLINE") + " · " + res.kind + " (" + res.target + ") · " + res.detail + " (" + res.latency_ms + " ms)";
        refreshSelectedAgentDmThread();
      } catch (e) { if (out) out.textContent = "Probe error: " + String(e); }
    });
    if (listen) {
      listen("patio-bridge-status", ({ payload }) => {
        if (!payload) return;
        Object.assign(appState.patioBridge, payload);
        renderPatioView();
      });
      listen("patio-bridge-dm", () => {
        refreshSelectedAgentDmThread();
        refreshPatioBridge();
      });
    }
  }

  /* ---- Init ---- */
  bindEvents();
  bindBackendEvents();
  refreshSnapshot();
  refreshLink();
  refreshApprove();
  loadControlTargets();
  loadNotifyPrefs();
  refreshMacControls();
  refreshAgentsAndCfg();
  bindPhase3Events();
  refreshPatioBridge();
  refreshSelectedAgentDmThread();
  setInterval(refreshSnapshot, 4000);
  setInterval(refreshApprove, 5000);
  setInterval(refreshMacControls, 6000);
})();
