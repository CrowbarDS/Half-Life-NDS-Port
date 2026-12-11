// The console the card is for: the installer's Console page, the command
// line's --device (tools/hlds-convert/install/RomHeader.hpp). It changes how
// the loader sees the ROMs, never the game, except that a DS gets no
// Opposing Force.

export interface Device {
  flag: "dsi" | "3ds" | "ds" | "emulator";
  console: string;
  what: string;
}

export const devices: readonly Device[] = [
  { flag: "dsi", console: "DSi (TWiLight Menu++, hiyaCFW, Unlaunch)", what: "All three games." },
  {
    flag: "3ds",
    console: "3DS (TWiLight Menu++)",
    what: "All three games, with their own game codes, so that TWiLight Menu++ offers the wide screen.",
  },
  {
    flag: "ds",
    console: "DS, DS Lite, or a DS flashcard",
    what: "The default. Half-Life and Blue Shift; the converter can add the Expansion Pak's maps.",
  },
  { flag: "emulator", console: "An emulator (melonDS and others)", what: "All three games; the emulator gives the ROM its SD card." },
];
