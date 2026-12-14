// Adapt the published client's authenticated PNG requests in the Patio window.
(() => {
  if (window !== window.top || location.origin !== "https://ai-buddy-patio.lovable.app") return;
  const fetch = window.fetch.bind(window);
  window.fetch = async (input, init) => {
    const match = typeof input === "string" &&
      /^\/api\/private-art\/(?:patio|(?:pets|offices)\/[a-z0-9_-]+)\.png$/.test(input);
    if (!match || (init?.method ?? "GET") !== "GET") return fetch(input, init);
    const bearer = new Headers(init?.headers).get("authorization");
    const invoke = window.__TAURI__?.core?.invoke;
    if (!invoke || !bearer?.startsWith("Bearer ")) return fetch(input, init);
    const key = input.slice("/api/private-art/".length, -4).replace("/", "_");
    init?.signal?.throwIfAborted?.();
    try {
      const data = await invoke("cache_private_art", { key, token: bearer.slice(7) });
      init?.signal?.throwIfAborted?.();
      return new Response(new Uint8Array(data), { headers: { "Content-Type": "image/png" } });
    } catch {
      // Preserve the web client's behavior if native IPC or local storage fails.
      return fetch(input, init);
    }
  };
})();
