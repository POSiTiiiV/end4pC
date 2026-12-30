// Spicetify extension of end4pC: an open Spotify takes the shell's new colours at once. scripts/templates.py writes them to colors.css.
(() => {
  let last;
  setInterval(async () => {
    try {
      const css = await (await fetch("colors.css", { cache: "no-store" })).text();
      const link = document.querySelector('link[href^="colors.css"]');
      if (last !== undefined && css !== last && link) link.href = "colors.css?" + Date.now();
      last = css;
    } catch {}
  }, 2000);
})();
