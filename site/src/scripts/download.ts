// Download page: reads the latest release from GitHub, guesses the visitor's
// system, and points at the matching converter package. Release notes are
// shown as headings and bullets only, every piece of text set as text.
import { apiUrl, latestReleaseUrl, releasesUrl } from "../data/site";
import { osOrder, systems, type Arch, type OsId } from "../data/downloads";

interface Asset {
  name: string;
  size: number;
  browser_download_url: string;
}

interface Release {
  tag_name: string;
  name: string | null;
  html_url: string;
  published_at: string;
  body: string | null;
  draft: boolean;
  prerelease: boolean;
  assets: Asset[];
}

interface State {
  os: OsId;
  arch: string;
  assets: Asset[];
  release: Release | null;
  guessed: boolean;
  /** What was detected, as parts: [plain, bold, plain]. */
  detail: [string, string, string];
}

const state: State = { os: "windows", arch: "x64", assets: [], release: null, guessed: true, detail: ["", "", ""] };

function el<T extends HTMLElement = HTMLElement>(id: string): T {
  const e = document.getElementById(id);
  if (!e) throw new Error(`no #${id}`);
  return e as T;
}

function fmtSize(bytes: number): string {
  if (!bytes) return "";
  const mb = bytes / (1024 * 1024);
  return mb >= 10 ? `${Math.round(mb)} MB` : `${mb.toFixed(1)} MB`;
}

function fmtDate(iso: string): string {
  const d = new Date(iso);
  return Number.isNaN(d.getTime()) ? iso.slice(0, 10)
    : d.toLocaleDateString("en-GB", { year: "numeric", month: "long", day: "numeric" });
}

/** An asset whose name ends with "-<key>": the release's own name for it,
 *  else any version's; never the command line's file for the window's
 *  ("...-cli-linux-x86_64.tar.gz" ends as "linux-x86_64.tar.gz" does). */
function findAsset(key: string | undefined): Asset | null {
  if (!key) return null;
  const tag = state.release?.tag_name;
  const exact = tag ? state.assets.find((a) => a.name === `hlds-convert-${tag}-${key}`) : undefined;
  if (exact) return exact;
  return state.assets.find((a) => a.name.startsWith("hlds-convert-") && a.name.endsWith(`-${key}`) &&
    (key.startsWith("cli-") || !a.name.endsWith(`-cli-${key}`))) ?? null;
}

// ---------- Detection ----------

interface UAData {
  platform?: string;
  getHighEntropyValues?: (hints: string[]) => Promise<{ architecture?: string; bitness?: string }>;
}

function uaData(): UAData | undefined {
  return (navigator as Navigator & { userAgentData?: UAData }).userAgentData;
}

function detectOS(): OsId | null {
  const p = (uaData()?.platform ?? navigator.platform ?? "").toLowerCase();
  const ua = navigator.userAgent.toLowerCase();
  if (p.includes("win") || ua.includes("windows")) return "windows";
  if (p.includes("mac") || ua.includes("mac os")) return /iphone|ipad/.test(ua) ? null : "macos";
  if (ua.includes("android") || /iphone|ipad|cros/.test(ua)) return null;
  if (p.includes("linux") || ua.includes("linux") || ua.includes("x11")) return "linux";
  return null;
}

function archFromUA(os: OsId): { arch: string; sure: boolean } {
  const ua = navigator.userAgent.toLowerCase();
  if (os === "windows") {
    if (ua.includes("arm64") || ua.includes("aarch64")) return { arch: "arm64", sure: true };
    return { arch: "x64", sure: false };
  }
  if (os === "linux") {
    if (ua.includes("aarch64") || ua.includes("arm64")) return { arch: "arm64", sure: true };
    if (ua.includes("x86_64") || ua.includes("amd64")) return { arch: "x86_64", sure: true };
    return { arch: "x86_64", sure: false };
  }
  return { arch: "universal", sure: true };
}

async function detect(): Promise<void> {
  const os = detectOS();
  if (!os) {
    state.os = "windows";
    state.arch = "x64";
    state.guessed = true;
    state.detail = ["This device can't run the converter. Pick the computer you'll use.", "", ""];
    return;
  }
  state.os = os;
  let guess = archFromUA(os);
  const uad = uaData();
  if (os !== "macos" && uad?.getHighEntropyValues) {
    try {
      const v = await uad.getHighEntropyValues(["architecture", "bitness"]);
      if (v.architecture === "arm") guess = { arch: "arm64", sure: true };
      else if (v.architecture === "x86" && v.bitness === "32" && os === "windows") guess = { arch: "x86", sure: true };
      else if (v.architecture === "x86") guess = { arch: os === "windows" ? "x64" : "x86_64", sure: true };
    } catch { /* keep the user-agent guess */ }
  }
  state.arch = guess.arch;
  state.guessed = !guess.sure;
  const arch = systems[os].archs.find((a) => a.id === guess.arch);
  state.detail = ["Detected ", systems[os].name + (os === "macos" || !arch ? "" : ` ${arch.label}`),
    state.guessed ? " (processor guessed; check below if unsure)." : "."];
}

// ---------- Rendering ----------

function renderArchs(): void {
  const row = el("arch-row");
  row.textContent = "";
  for (const a of systems[state.os].archs) {
    const b = document.createElement("button");
    b.type = "button";
    b.className = "seg";
    b.setAttribute("aria-pressed", String(a.id === state.arch));
    b.textContent = a.label;
    const s = document.createElement("span");
    s.className = "sub";
    s.textContent = a.sub;
    b.appendChild(s);
    b.addEventListener("click", () => { state.arch = a.id; render(); });
    row.appendChild(b);
  }
}

function setAlt(link: HTMLAnchorElement, sizeEl: HTMLElement | null, asset: Asset | null): void {
  if (asset) {
    link.href = asset.browser_download_url;
    link.classList.remove("missing");
    if (sizeEl) sizeEl.textContent = fmtSize(asset.size);
  } else if (state.release) {
    link.href = "#";
    link.classList.add("missing");
    if (sizeEl) sizeEl.textContent = "n/a";
  } else {
    link.href = latestReleaseUrl;
    link.classList.remove("missing");
    if (sizeEl) sizeEl.textContent = "";
  }
}

function render(): void {
  const sys = systems[state.os];
  const arch: Arch = sys.archs.find((a) => a.id === state.arch) ?? sys.archs[0]!;
  state.arch = arch.id;

  for (const b of document.querySelectorAll<HTMLButtonElement>("#os-row .seg")) {
    b.setAttribute("aria-pressed", String(b.dataset["os"] === state.os));
  }
  renderArchs();
  const detected = el("detected");
  detected.textContent = state.detail[0];
  if (state.detail[1]) {
    const b = document.createElement("b");
    b.textContent = state.detail[1];
    detected.append(b, state.detail[2]);
  }

  for (const g of document.querySelectorAll<HTMLElement>("[data-guide]")) g.hidden = g.dataset["guide"] !== state.os;
  for (const n of document.querySelectorAll<HTMLElement>("[data-os-name]")) n.textContent = sys.name;

  // The main package.
  const app = findAsset(arch.app);
  el("main-title").textContent = `Converter for ${sys.name}${state.os === "macos" ? "" : ` ${arch.label}`}`;
  el("main-desc").textContent = sys.desc;
  const btn = el<HTMLAnchorElement>("main-btn");
  const word = el("main-word");
  if (app) {
    btn.href = app.browser_download_url;
    el("main-file").textContent = app.name;
    el("main-size").textContent = fmtSize(app.size);
    word.textContent = "Download";
  } else {
    btn.href = state.release ? state.release.html_url : latestReleaseUrl;
    el("main-file").textContent = state.release ? "Not in this release." : `hlds-convert-<version>-${arch.app}`;
    el("main-size").textContent = "";
    word.textContent = "Open the release page";
  }

  // Windows: the same with no setup.
  const zip = el<HTMLAnchorElement>("alt-zip");
  zip.hidden = state.os !== "windows";
  if (!zip.hidden) setAlt(zip, el("alt-zip-s"), findAsset(arch.zip));

  // The command line: Windows has it beside the window.
  const cli = el<HTMLAnchorElement>("alt-cli");
  cli.hidden = state.os === "windows";
  if (!cli.hidden) {
    el("alt-cli-d").textContent = state.os === "linux"
      ? "A static program, no window: for scripts and servers"
      : "No window, for scripts and Terminal";
    setAlt(cli, el("alt-cli-s"), findAsset(arch.cli));
  }

  // Linux: the same program as a Debian package, an Arch package, and a
  // plain folder.
  for (const kind of ["deb", "pkg", "tar"] as const) {
    const link = el<HTMLAnchorElement>(`alt-${kind}`);
    link.hidden = state.os !== "linux";
    if (!link.hidden) setAlt(link, el(`alt-${kind}-s`), findAsset(arch[kind]));
  }

  setAlt(el<HTMLAnchorElement>("alt-sums"), null, state.assets.find((a) => a.name === "SHA256SUMS.txt") ?? null);
}

/** Release notes: headings and bullets only, every piece of text escaped. */
function renderNotes(body: string | null): boolean {
  const box = el("notes");
  box.textContent = "";
  let list: HTMLUListElement | null = null;
  const plain = (s: string): string => s.replace(/\*\*|`/g, "");
  for (const raw of (body ?? "").split(/\r?\n/)) {
    const line = raw.trim();
    if (!line) { list = null; continue; }
    const h = /^#{1,6}\s+(.*)$/.exec(line);
    const li = /^[-*]\s+(.*)$/.exec(line);
    if (h) {
      const e = document.createElement("h4");
      e.textContent = plain(h[1] ?? "");
      box.appendChild(e);
      list = null;
    } else if (li) {
      if (!list) { list = document.createElement("ul"); box.appendChild(list); }
      const e = document.createElement("li");
      e.textContent = plain(li[1] ?? "");
      list.appendChild(e);
    } else {
      const e = document.createElement("p");
      e.className = "dim small";
      e.textContent = plain(line);
      box.appendChild(e);
      list = null;
    }
  }
  return box.childElementCount > 0;
}

function renderOlder(list: Release[]): void {
  const ul = el("older");
  ul.textContent = "";
  for (const r of list) {
    if (r.draft) continue;
    const li = document.createElement("li");
    const a = document.createElement("a");
    a.href = r.html_url;
    a.textContent = r.name || r.tag_name;
    const d = document.createElement("span");
    d.className = "dim";
    d.textContent = fmtDate(r.published_at) + (r.prerelease ? " · pre-release" : "");
    li.append(a, d);
    ul.appendChild(li);
  }
  const all = document.createElement("li");
  const a = document.createElement("a");
  a.href = releasesUrl;
  a.textContent = "All releases on GitHub";
  all.appendChild(a);
  ul.appendChild(all);
}

// ---------- Data ----------

async function getJSON<T>(url: string): Promise<T> {
  const r = await fetch(url, { headers: { Accept: "application/vnd.github+json" } });
  if (!r.ok) throw new Error(`${url}: ${r.status}`);
  return (await r.json()) as T;
}

async function load(): Promise<void> {
  try {
    const rel = await getJSON<Release>(`${apiUrl}/releases/latest`);
    state.release = rel;
    state.assets = rel.assets ?? [];
    el("status-dot").className = "dot live";
    el("status-text").textContent = "Latest release";
    el("version").textContent = rel.tag_name;
    el("date").textContent = fmtDate(rel.published_at);
    el("status-version").hidden = false;
    el("status-date").hidden = false;
    for (const n of document.querySelectorAll<HTMLElement>("[data-notes-version]")) n.textContent = rel.tag_name;
    el("notes-box").hidden = !renderNotes(rel.body);
  } catch {
    el("status-dot").className = "dot err";
    el("status-text").textContent = "Release list unavailable";
    el("api-error").hidden = false;
  }
  render();
}

/** The download page's picker. */
export function startDownload(): void {
  for (const b of document.querySelectorAll<HTMLButtonElement>("#os-row .seg")) {
    b.addEventListener("click", () => {
      const os = b.dataset["os"];
      if (os && (osOrder as readonly string[]).includes(os)) {
        state.os = os as OsId;
        state.arch = systems[state.os].archs[0]!.id;
        render();
      }
    });
  }
  void detect().then(() => { render(); return load(); });
}

/** The FAQ's list of releases. */
export function startReleases(): void {
  void getJSON<Release[]>(`${apiUrl}/releases?per_page=10`)
    .then(renderOlder)
    .catch(() => { /* the link to all releases stays */ });
}
