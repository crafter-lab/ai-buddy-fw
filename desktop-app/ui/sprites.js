/* AI Buddy Original MIT Pixel Sprites (0.6.0)
 * 100% original 12x12 pixel-art mascots created for AI Buddy (zero Pokemon / zero external assets).
 * Renders crisp SVG grids with zero inline styles (strict CSP compliant).
 */
(() => {
  "use strict";

  const PALETTE = {
    ".": null,
    "B": "#1C1F26", // dark outline
    "W": "#F8FAFC", // eye / highlight
    "E": "#0B0E14", // pupil
    "A": "ACCENT",  // per-agent primary color
    "S": "#CBD5E1", // secondary metallic/soft body
    "G": "#F5A524", // warm amber spark
  };

  // 8 original robot/creature chassis archetypes combined with per-agent colors & crests -> 16 distinct mascots.
  const SPRITES = {
    xiaozhi: [
      "....BBBB....",
      "...BAAAAB...",
      "..BAAAAAAB..",
      ".BAWWAAWWAB.",
      ".BAWEAAWEAB.",
      ".BAAAAAAAB..",
      "..BAAAAAB...",
      "...BSSSSB...",
      "..BSAAAASB..",
      "...BSSSSB...",
      "...BB..BB...",
      "............",
    ],
    grok_bot: [
      "..BB....BB..",
      "...BAAAAB...",
      "..BAAAAAAB..",
      ".BASSWWSSAB.",
      ".BASSWESSAB.",
      ".BAAAAAAAB..",
      "..BBAAAABB..",
      "...BAAAAB...",
      "..BAAAAAAB..",
      "...BB..BB...",
      "..BB....BB..",
      "............",
    ],
    claude_code: [
      ".....GG.....",
      "...BAAAAB...",
      "..BAAAAAAB..",
      ".BAWWAAWWAB.",
      ".BAWEAAWEAB.",
      ".BAAAGAAAB..",
      "..BAAAAAAB..",
      "..BAASSAAB..",
      "..BAAAAAAB..",
      "...BB..BB...",
      "..BB....BB..",
      "............",
    ],
    orca: [
      "....BBBB....",
      "..BBAAAABB..",
      ".BAAAAAAAAB.",
      ".BAWWAAWWAB.",
      ".BAWEAAWEAB.",
      ".BWWAAAAWWB.",
      "..BWWAAWWB..",
      "...BWWWWB...",
      "..BAAAAAAB..",
      "...BB..BB...",
      "............",
      "............",
    ],
    hermes_pana: [
      ".GG.BBBB.GG.",
      "..GBAAAABG..",
      "..BAAAAAAB..",
      ".BAWWAAWWAB.",
      ".BAWEAAWEAB.",
      ".BAAAAAAAB..",
      "..BSSSSSSB..",
      "...BAAAAB...",
      "..BSAAAASB..",
      "...BB..BB...",
      "............",
      "............",
    ],
    t3_code: [
      "..BBBBBBBB..",
      ".BAAAAAAAAB.",
      ".BAWWAAWWAB.",
      ".BAWEAAWEAB.",
      ".BAAAAAAAAB.",
      "..BSSSSSSB..",
      "..BSAAAASB..",
      "..BSAAAASB..",
      "..BSSSSSSB..",
      "...BB..BB...",
      "............",
      "............",
    ],
    instinct: [
      ".....BB.....",
      "....BAAB....",
      "..BBAAAABB..",
      ".BAWWAAWWAB.",
      ".BAWEAAWEAB.",
      ".BAAAAAAAAB.",
      "..BAAAAAB...",
      "...BGGGGB...",
      "..BAAAAAAB..",
      "...BB..BB...",
      "............",
      "............",
    ],
    cue: [
      "....BBBB....",
      "..BAAAAAAB..",
      ".BAAAAAAAAB.",
      ".BAWWAAWWAB.",
      ".BAWEAAWEAB.",
      ".BAAAAAAAAB.",
      "..BAAAAAAB..",
      "....BGGGB...",
      "...BAAAAB...",
      "...BB..BB...",
      "............",
      "............",
    ],
    openbot: [
      "....B..B....",
      "...BAAAAB...",
      "..BSSSSSSB..",
      ".BSWWAAWWSB.",
      ".BSWEAAWESB.",
      ".BSSSSSSSB..",
      "..BAAAAAAB..",
      "..BAAAAAAB..",
      "...BSSSSB...",
      "..BB....BB..",
      "............",
      "............",
    ],
    zeroclaw: [
      "..B......B..",
      "..BBAAAABB..",
      ".BAAAAAAAAB.",
      ".BAWWAAWWAB.",
      ".BAWEAAWEAB.",
      "..BAAAAAAB..",
      ".B.BAAAAB.B.",
      "....BAAAAB..",
      "...BB..BB...",
      "............",
      "............",
      "............",
    ],
    nullclaw: [
      "...B....B...",
      "..BSSSSSSB..",
      ".BSSSSSSSSB.",
      ".BSWWSSWWSB.",
      ".BSWESSWESB.",
      ".BSGSSSSGSB.",
      "..BSSSSSSB..",
      "...BAAAAB...",
      "..B.B..B.B..",
      "............",
      "............",
      "............",
    ],
    openclaw: [
      ".B........B.",
      ".BB.BBBB.BB.",
      "..BAAAAAAB..",
      ".BAWWAAWWAB.",
      ".BAWEAAWEAB.",
      ".BAAAAAAAAB.",
      "..BAAAAAAB..",
      "...BSSSSB...",
      "..BB....BB..",
      "............",
      "............",
      "............",
    ],
    codex: [
      "...BBBBBB...",
      "..BAAAAAAB..",
      ".BAWWAAWWAB.",
      ".BAWEAAWEAB.",
      ".BASSSSSSAB.",
      ".BAAAAAAAAB.",
      "..BSSSSSSB..",
      "..BAAAAAAB..",
      "...BB..BB...",
      "............",
      "............",
      "............",
    ],
    antigravity: [
      ".....GG.....",
      "...BGGGGB...",
      "..BAAAAAAB..",
      ".BAWWAAWWAB.",
      ".BAWEAAWEAB.",
      ".BAAAAAAAAB.",
      "..BAAAAAAB..",
      "...BAAAAB...",
      "....BGGGB...",
      ".....GG.....",
      "............",
      "............",
    ],
    meta_muse: [
      "...G.GG.G...",
      "..BAAAAAAB..",
      ".BAAAAAAAAB.",
      ".BAWWAAWWAB.",
      ".BAWEAAWEAB.",
      ".BAAAGAAAB..",
      "..BAAAAAAB..",
      "..BSAAAASB..",
      "...BAAAAB...",
      "...BB..BB...",
      "............",
      "............",
    ],
    tu_mascota: [
      "..BB....BB..",
      ".BAAB..BAAB.",
      ".BAAAAAAAAB.",
      ".BAWWAAWWAB.",
      ".BAWEAAWEAB.",
      ".BAAAGAAAB..",
      "..BAAAAAAB..",
      "..BAAAAAAB..",
      "...BAAAAB...",
      "..BB....BB..",
      "............",
      "............",
    ],
  };

  function renderPixelSpriteSvg(agentId, accent, customSprite) {
    // 0.7.2: Support local multi-color 24x24 (or NxN) overlay sprites from ~/.aibuddy/sprites.json
    // ({ size: 24, palette: { "P": "#635A93", ... }, rows: [24 strings] }) without bundling private art in the public repo.
    if (customSprite && !Array.isArray(customSprite) && Array.isArray(customSprite.rows) && customSprite.palette) {
      const rows = customSprite.rows;
      const sz = Number(customSprite.size) || rows.length || 24;
      const pal = customSprite.palette;
      const rects = [];
      for (let y = 0; y < rows.length && y < sz; y++) {
        const line = String(rows[y] || "");
        for (let x = 0; x < line.length && x < sz; x++) {
          const ch = line[x];
          if (ch === "." || ch === " ") continue;
          const fill = pal[ch];
          if (!fill || typeof fill !== "string" || !/^#[0-9A-Fa-f]{6}$/.test(fill)) continue;
          rects.push(`<rect x="${x}" y="${y}" width="1" height="1" fill="${fill}" />`);
        }
      }
      return `<svg class="pixel-sprite" viewBox="0 0 ${sz} ${sz}" shape-rendering="crispEdges" aria-hidden="true">${rects.join("")}</svg>`;
    }

    const rows = Array.isArray(customSprite) && customSprite.length === 12
      ? customSprite
      : (SPRITES[agentId] || SPRITES.tu_mascota);
    const rects = [];
    for (let y = 0; y < rows.length; y++) {
      const line = String(rows[y] || "");
      for (let x = 0; x < line.length && x < 12; x++) {
        const ch = line[x];
        let fill = PALETTE[ch];
        if (!fill) continue;
        if (fill === "ACCENT") fill = accent || "#F5A524";
        rects.push(`<rect x="${x}" y="${y}" width="1" height="1" fill="${fill}" />`);
      }
    }
    return `<svg class="pixel-sprite" viewBox="0 0 12 12" shape-rendering="crispEdges" aria-hidden="true">${rects.join("")}</svg>`;
  }

  window.AIBuddySprites = {
    renderPixelSpriteSvg,
  };
})();
