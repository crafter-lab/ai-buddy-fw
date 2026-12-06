/* AI Buddy Island Controller (0.7.0)
 * 5 states: idle, ears, allow (sticky, NO Allow button), low_battery, expanded (150ms open / 450ms close).
 */
(() => {
  "use strict";

  const invoke = window.__TAURI__?.core?.invoke;
  const listen = window.__TAURI__?.event?.listen;
  const $ = (id) => document.getElementById(id);

  const st = {
    link: { state: "unpaired", up: false, battery: null, charging: false, low_battery: false, peer_fw: "", mode: "real" },
    pending: null,
    focusActive: false,
    focusMin: 25,
    contextMode: "idle",
    hovered: false,
  };

  let openTimer = null;
  let closeTimer = null;

  function render() {
    const pill = $("islandPill");
    const sum = $("islandSummary");
    const badge = $("islandBadge");
    const allowBox = $("islandAllowBox");
    const expBox = $("islandExpanded");

    const L = st.link;
    const hasBat = typeof L.battery === "number" && L.battery >= 0;
    badge.textContent = hasBat ? L.battery + "%" : (L.up ? "OK" : "--");

    pill.className = "island-pill";
    allowBox.classList.add("hidden");
    expBox.classList.add("hidden");

    if (st.pending) {
      pill.classList.add("state-allow");
      sum.textContent = "¿Permitir? · " + (st.pending.agent || "Claude Code");
      $("islandAllowTitle").textContent = st.pending.title || "Solicitud pendiente";
      allowBox.classList.remove("hidden");
      return;
    }

    if (L.low_battery && L.up) {
      pill.classList.add("state-low");
      sum.textContent = "Batería baja";
    } else if (st.focusActive) {
      pill.classList.add("state-ears");
      sum.textContent = "Focus · " + st.focusMin + " min";
    } else if (st.contextMode && st.contextMode !== "idle") {
      pill.classList.add("state-ears");
      sum.textContent = "Modo " + st.contextMode;
    } else if (L.up) {
      pill.classList.add("state-ears");
      sum.textContent = L.mode === "virtual" ? "AI Buddy virtual" : "AI Buddy listo";
    } else {
      pill.classList.add("state-idle");
      sum.textContent = L.state === "reconnecting" ? "Reconectando..." : "AI Buddy";
    }

    if (st.hovered) {
      pill.classList.add("state-expanded");
      const fw = L.peer_fw ? "fw " + L.peer_fw : "sin aparato";
      const bat = hasBat ? " · " + L.battery + "%" : "";
      $("islandExpMeta").textContent = (L.up ? "Conectado" : "En espera") + " · " + fw + bat;
      expBox.classList.remove("hidden");
    }
  }

  const pill = $("islandPill");
  pill.addEventListener("mouseenter", () => {
    clearTimeout(closeTimer);
    openTimer = setTimeout(() => {
      st.hovered = true;
      render();
    }, 150);
  });
  pill.addEventListener("mouseleave", () => {
    clearTimeout(openTimer);
    closeTimer = setTimeout(() => {
      st.hovered = false;
      render();
    }, 450);
  });

  $("btnIslandCancel").addEventListener("click", () => {
    invoke && invoke("approve_cancel").catch(() => {});
  });
  $("btnIslandOpen").addEventListener("click", () => {
    invoke && invoke("island_open_main", { view: "device" }).catch(() => {});
  });
  $("btnIslandRemote").addEventListener("click", () => {
    invoke && invoke("island_open_main", { view: "remote_control" }).catch(() => {});
  });
  $("btnIslandAgents").addEventListener("click", () => {
    invoke && invoke("island_open_main", { view: "agents" }).catch(() => {});
  });

  async function init() {
    if (invoke) {
      try {
        Object.assign(st.link, await invoke("link_status"));
      } catch (_) {}
      try {
        const a = await invoke("approve_status");
        st.pending = a?.pending || null;
      } catch (_) {}
      try {
        const cfg = await invoke("device_cfg_get");
        st.focusActive = !!cfg?.focus_active;
        st.focusMin = cfg?.focus_min || 25;
      } catch (_) {}
      render();
    }
    if (listen) {
      listen("link", ({ payload: p }) => {
        if (p && p.kind === "status") {
          Object.assign(st.link, p);
          render();
        }
      });
      listen("approve", ({ payload }) => {
        if (!payload) return;
        st.pending = payload.pending || null;
        render();
      });
      listen("device_cfg", ({ payload }) => {
        if (!payload) return;
        st.focusActive = !!payload.focus_active;
        st.focusMin = payload.focus_min || 25;
        render();
      });
      listen("context", ({ payload }) => {
        if (!payload) return;
        st.contextMode = payload.active_mode || "idle";
        render();
      });
    }
  }

  init();
})();
