// What has been played on real hardware, as the owner states it (the README's
// table). An emulator run is not a hardware check.

export type Support = "tested" | "unconfirmed" | "none";

export interface ConsoleRow {
  console: string;
  halfLife: Support;
  blueShift: Support;
  opposingForce: Support;
  /** Matches between consoles and Download Play. */
  multiplayer: Support;
}

export const support: readonly ConsoleRow[] = [
  { console: "DSi, in DSi mode", halfLife: "tested", blueShift: "tested", opposingForce: "tested", multiplayer: "tested" },
  { console: "3DS, in DSi mode", halfLife: "tested", blueShift: "tested", opposingForce: "tested", multiplayer: "tested" },
  { console: "DSi or 3DS, in DS mode", halfLife: "tested", blueShift: "tested", opposingForce: "none", multiplayer: "tested" },
  { console: "DS and DS Lite", halfLife: "unconfirmed", blueShift: "unconfirmed", opposingForce: "none", multiplayer: "unconfirmed" },
];

export const supportLabel: Record<Support, string> = {
  tested: "Tested on hardware",
  unconfirmed: "Should work; not yet confirmed on hardware",
  none: "Not supported",
};

export const supportShort: Record<Support, string> = {
  tested: "Tested",
  unconfirmed: "Not yet confirmed",
  none: "No",
};

/** What each kind of console gets. Sources: docs/TECHNICAL.md (the DSi's
 *  extras, a DS's cuts, the Pak), gui/Installer.cpp (the Pak option). */
export const tiers = [
  {
    name: "DS mode",
    who: "A DS or DS Lite, or a DSi or 3DS started in DS mode",
    what: "Half-Life and Blue Shift. The biggest maps give up some detail and sound to fit the memory.",
  },
  {
    name: "DS + Memory Expansion Pak",
    who: "A DS or DS Lite with the Pak in its GBA slot",
    what: "Fuller maps, the DSi's better sounds and the console font. Ask for it when converting: the card still plays without the Pak. Not yet confirmed on hardware.",
  },
  {
    name: "DSi mode",
    who: "A DSi, or a 3DS through TWiLight Menu++",
    what: "Four times the memory: Opposing Force, sound at the game's own rate, more effects and models, finer lighting, WPA Wi-Fi, chat in matches and voice online.",
  },
] as const;
