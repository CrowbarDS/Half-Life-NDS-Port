// The five games: one ROM each, chosen in the console's loader.
// Sources: shared/HlGame.hpp (folders, which needs a DSi), build.py (the
// ROMs), tools/hlds-convert/install/RomHeader.hpp (their names on the card),
// docs/TECHNICAL.md "Blue Shift and Opposing Force", "Decay".
import type { ImageMetadata } from "astro";
import hlTitle from "../../../docs/screenshots/hl-title.png";
import bsTitle from "../../../docs/screenshots/bs-title.png";
import ofTitle from "../../../docs/screenshots/of-title.png";
import dyTitle from "../../../docs/screenshots/decay-title.png";
import thTitle from "../../../docs/screenshots/hunger-title.png";

export type GameId = "valve" | "bshift" | "gearbox" | "decay" | "hunger";

export interface Game {
  id: GameId;
  name: string;
  /** Its title screen, as the console shows it. */
  title: ImageMetadata;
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
    title: hlTitle,
    rom: "half-life-nds-port.nds",
    data: "_nds/hl_nds/data/",
    dsiOnly: false,
    runsOn: "DS, DSi and 3DS",
    has: [
      "The campaign, at three difficulties",
      "The Hazard Course, and Uplink if your copy has it",
      "Deathmatch and teamplay for 2 to 8 players",
      "Download Play for consoles without the game",
      "68 achievements",
    ],
    notes: ["Also from its PlayStation 2 disc, with that version's own maps, models and music. Best on a DSi."],
  },
  {
    id: "bshift",
    name: "Blue Shift",
    title: bsTitle,
    rom: "blue-shift-nds-port.nds",
    data: "_nds/hl_nds/data/bshift/",
    dsiOnly: false,
    runsOn: "DS, DSi and 3DS",
    has: ["The campaign, as security guard Barney Calhoun", "Its own Hazard Course", "19 achievements"],
    notes: ["No matches between consoles"],
  },
  {
    id: "gearbox",
    name: "Opposing Force",
    title: ofTitle,
    rom: "opposing-force-nds-port.nds",
    data: "_nds/hl_nds/data/gearbox/",
    dsiOnly: true,
    runsOn: "DSi and 3DS, in DSi mode",
    has: [
      "The campaign, as the soldier Adrian Shephard",
      "Boot Camp",
      "Deathmatch and Capture the Flag",
      "Download Play for consoles in DSi mode",
      "17 achievements",
    ],
    notes: [],
  },
  {
    id: "decay",
    name: "Decay",
    title: dyTitle,
    rom: "decay-nds-port.nds",
    data: "_nds/hl_nds/data/decay/",
    dsiOnly: true,
    runsOn: "DSi and 3DS, in DSi mode",
    has: [
      "The missions of Gina Cross and Colette Green",
      "Two players, each on their own console, or one who changes between the two",
      "Checkpoints, and a grade for each mission",
      "Download Play for a partner whose console has an SD card",
    ],
    notes: ["From the PC version, or from Half-Life's PlayStation 2 disc"],
  },
  {
    id: "hunger",
    name: "They Hunger",
    title: thTitle,
    rom: "they-hunger-nds-port.nds",
    data: "_nds/hl_nds/data/hunger/",
    dsiOnly: false,
    runsOn: "DS, DSi and 3DS",
    has: ["The three episodes of the zombie mod by Neil Manke", "Its own weapons, monsters and music"],
    notes: ["No matches between consoles, no achievements"],
  },
];
