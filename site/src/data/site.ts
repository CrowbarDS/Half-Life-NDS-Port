// Addresses the whole site uses.

export const repo = "CrowbarDS/Half-Life-NDS-Port";
export const repoUrl = `https://github.com/${repo}`;
export const releasesUrl = `${repoUrl}/releases`;
export const latestReleaseUrl = `${releasesUrl}/latest`;
export const issuesUrl = `${repoUrl}/issues`;
export const licenceUrl = `${repoUrl}#licence`;
export const apiUrl = `https://api.github.com/repos/${repo}`;

/** The relay's counts, over HTTPS (tools/relay/README.md, "The website's
 *  counts"). Empty: the top bar's ONLINE and the home page's counts are never
 *  shown. */
export const relayStatusUrl = "https://vps-9c7b89aa.vps.ovh.net/status.json";

/** A page of this site, under the base path GitHub Pages serves it from. */
export function page(path: string): string {
  const base = import.meta.env.BASE_URL.replace(/\/$/, "");
  return `${base}/${path.replace(/^\//, "")}`;
}

export const pages = [
  { path: "", label: "Home" },
  { path: "download.html", label: "Download" },
  { path: "guide.html", label: "Guide" },
  { path: "faq.html", label: "FAQ" },
] as const;
