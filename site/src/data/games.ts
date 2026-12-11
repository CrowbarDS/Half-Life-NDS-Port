// The three games: one ROM each, chosen in the console's loader.
// Sources: shared/HlGame.hpp (folders, which needs a DSi), build.py (the
// ROMs), tools/hlds-convert/install/RomHeader.hpp (their names on the card),
// docs/TECHNICAL.md "Blue Shift and Opposing Force".

export type GameId = "valve" | "bshift" | "gearbox";

export interface Game {
  id: GameId;
  name: string;
  /** The ROM the converter puts at the card's root. */
  rom: string;
  /** Where its data goes on the card. */
  data: string;
  /** Needs a DSi or a 3DS in DSi mode. */
  dsiOnly: boolean;
  runsOn: string;
  has: readonly string[];
  notes: readonly string[];
}

export const games: readonly Game[] = [
  {
    id: "valve",
    name: "Half-Life",
    rom: "half-life-nds-port.nds",
    data: "_nds/hl_nds/data/",
    dsiOnly: false,
    runsOn: "DS, DSi and 3DS",
    has: [
      "The campaign, at three difficulties",
      "The Hazard Course",
      "Half-Life: Uplink, if your copy has it",
      "Matches for 2 to 8 players: deathmatch and teamplay",
      "Download Play for consoles without the game",
      "The 68 achievements of Half-Life: Legacy",
    ],
    notes: [],
  },
  {
    id: "bshift",
    name: "Blue Shift",
    rom: "blue-shift-nds-port.nds",
    data: "_nds/hl_nds/data/bshift/",
    dsiOnly: false,
    runsOn: "DS, DSi and 3DS",
    has: ["The campaign", "Its own Hazard Course"],
    notes: [
      "No matches between consoles, no achievements",
    ],
  },
  {
    id: "gearbox",
    name: "Opposing Force",
    rom: "opposing-force-nds-port.nds",
    data: "_nds/hl_nds/data/gearbox/",
    dsiOnly: true,
    runsOn: "DSi and 3DS, in DSi mode",
    has: [
      "The campaign",
      "Boot Camp",
      "Matches: deathmatch and Capture the Flag",
      "Download Play for consoles in DSi mode",
    ],
    notes: ["Needs a DSi or a 3DS: a DS hasn't the memory", "No achievements"],
  },
];
