// The project's website: built to dist/ and served by GitHub Pages
// (.github/workflows/pages.yml). The screenshots are the owner's captures in
// docs/screenshots/, read from there at build time and never copied here.
import { defineConfig } from "astro/config";
import { fileURLToPath } from "node:url";

export default defineConfig({
  site: "https://crowbards.github.io",
  base: "/Half-Life-NDS-Port",
  trailingSlash: "ignore",
  // download.html, guide.html: the addresses the README and older links use.
  build: { format: "file" },
  devToolbar: { enabled: false },
  vite: {
    server: {
      fs: { allow: [".", fileURLToPath(new URL("../docs/screenshots", import.meta.url))] },
    },
  },
});
