// Online play as the relay counts it (tools/relay/README.md, "The website's
// counts"): the top bar's ONLINE, a dot (green, and how many consoles, when
// anyone is on), and on the home page the section #online. Read when a page
// opens and every 30 s while it is shown. Only numbers are read from it, and
// only as numbers.
import { relayStatusUrl } from "../data/site";

const kEveryMs = 30_000;
/** The relay writes it each 5 s: older than this, it has stopped. */
const kStaleS = 60;

interface Status {
  updated: number;
  consoles: number;
  rooms: number;
  inRooms: number;
}

function count(v: unknown): number | null {
  return typeof v === "number" && Number.isInteger(v) && v >= 0 && v < 100_000 ? v : null;
}

function seconds(v: unknown): number | null {
  return typeof v === "number" && Number.isInteger(v) && v > 0 ? v : null;
}

/** The counts, if the file is whole and fresh. */
function parse(j: unknown): Status | null {
  const o = (typeof j === "object" && j !== null ? j : {}) as Record<string, unknown>;
  const updated = seconds(o["updated"]);
  const consoles = count(o["consoles"]);
  const rooms = count(o["rooms"]);
  const inRooms = count(o["inRooms"]);
  if (updated === null || consoles === null || rooms === null || inRooms === null) return null;
  if (Date.now() / 1000 - updated >= kStaleS) return null;
  return { updated, consoles, rooms, inRooms };
}

const consolesWord = (n: number): string => `${n} ${n === 1 ? "console" : "consoles"}`;

function showNav(status: Status | null): void {
  const nav = document.querySelector<HTMLAnchorElement>("[data-online-nav]");
  const dot = document.querySelector<HTMLElement>("[data-online-nav-dot]");
  const num = document.querySelector<HTMLElement>("[data-online-nav-count]");
  if (!nav || !dot || !num) return;
  nav.hidden = false;
  const anyone = status !== null && status.consoles > 0;
  dot.className = status === null ? "dot err" : anyone ? "dot live" : "dot";
  num.textContent = anyone ? String(status.consoles) : "";
  nav.title = status === null ? "Online play: the relay is not answering"
    : anyone ? `${consolesWord(status.consoles)} online now`
    : "Online play: nobody on right now";
}

function showSection(status: Status | null): void {
  const section = document.getElementById("online");
  const counts = document.querySelector<HTMLElement>("[data-online-counts]");
  const dot = document.querySelector<HTMLElement>("[data-online-dot]");
  const said = document.querySelector<HTMLElement>("[data-online-said]");
  const when = document.querySelector<HTMLElement>("[data-online-when]");
  if (!section || !counts || !dot || !said || !when) return;
  section.hidden = false;
  const fields = document.querySelectorAll<HTMLElement>("[data-online-field]");
  if (!status) {
    dot.className = "dot err";
    said.textContent = "The relay is not answering right now.";
    when.textContent = "";
    fields.forEach((f) => { f.textContent = "-"; });
    counts.classList.add("quiet");
    return;
  }
  fields.forEach((f) => {
    const key = f.dataset["onlineField"];
    if (key === "consoles" || key === "rooms" || key === "inRooms") f.textContent = String(status[key]);
  });
  const anyone = status.consoles > 0;
  dot.className = anyone ? "dot live" : "dot";
  counts.classList.toggle("quiet", !anyone);
  said.textContent = anyone ? `${consolesWord(status.consoles)} online now`
    : "Nobody online right now: host a game and others can join it.";
  when.textContent = `updated ${new Date(status.updated * 1000).toLocaleTimeString()}`;
}

function show(status: Status | null): void {
  showNav(status);
  showSection(status);
}

async function read(): Promise<void> {
  const abort = new AbortController();
  const stop = setTimeout(() => abort.abort(), 8000);
  try {
    const r = await fetch(relayStatusUrl, { cache: "no-store", credentials: "omit", signal: abort.signal });
    if (!r.ok) throw new Error(`status ${r.status}`);
    show(parse(await r.json()));
  } catch {
    show(null);
  } finally {
    clearTimeout(stop);
  }
}

export function startOnline(): void {
  if (!relayStatusUrl) return;
  let timer: ReturnType<typeof setInterval> | null = null;
  const start = (): void => {
    if (timer === null) { void read(); timer = setInterval(() => void read(), kEveryMs); }
  };
  const pause = (): void => {
    if (timer !== null) { clearInterval(timer); timer = null; }
  };
  document.addEventListener("visibilitychange", () => { if (document.hidden) pause(); else start(); });
  if (!document.hidden) start();
}
