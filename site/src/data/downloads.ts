// What each computer gets, by the end of each release asset's name (after
// "hlds-convert-<version>-"). Source: .github/workflows/converter.yml,
// tools/package/linux-packages.sh.

export type OsId = "windows" | "macos" | "linux";

export interface Arch {
  id: string;
  label: string;
  sub: string;
  /** The converter with its window. */
  app: string;
  /** Windows: the same, unpacked by hand. */
  zip?: string;
  cli?: string;
  deb?: string;
  pkg?: string;
  tar?: string;
}

export interface System {
  name: string;
  archs: readonly Arch[];
  desc: string;
}

export const systems: Record<OsId, System> = {
  windows: {
    name: "Windows",
    archs: [
      { id: "x64", label: "x64", sub: "Intel / AMD 64-bit", app: "windows-x64-setup.exe", zip: "windows-x64.zip" },
      { id: "arm64", label: "ARM64", sub: "Snapdragon, Surface", app: "windows-arm64-setup.exe", zip: "windows-arm64.zip" },
      { id: "x86", label: "x86", sub: "32-bit Windows", app: "windows-x86-setup.exe", zip: "windows-x86.zip" },
    ],
    desc: "A setup for your own account, with no administrator needed. It updates itself.",
  },
  macos: {
    name: "macOS",
    archs: [
      { id: "universal", label: "Universal", sub: "Apple silicon and Intel", app: "macos-universal.zip", cli: "cli-macos-universal.tar.gz" },
    ],
    desc: "The hub as a Mac app, in a zip. Runs on macOS 12 and later.",
  },
  linux: {
    name: "Linux",
    archs: [
      {
        id: "x86_64", label: "x86_64", sub: "Intel / AMD 64-bit", app: "linux-x86_64.AppImage", cli: "cli-linux-x86_64.tar.gz",
        deb: "linux-x86_64.deb", pkg: "linux-x86_64.pkg.tar.zst", tar: "linux-x86_64.tar.gz",
      },
      {
        id: "arm64", label: "ARM64", sub: "aarch64", app: "linux-arm64.AppImage", cli: "cli-linux-arm64.tar.gz",
        deb: "linux-arm64.deb", pkg: "linux-arm64.pkg.tar.zst", tar: "linux-arm64.tar.gz",
      },
    ],
    desc: "One AppImage for most distributions, which updates itself. Or take the .deb, the Arch package or the plain folder beside it.",
  },
};

export const osOrder: readonly OsId[] = ["windows", "macos", "linux"];
