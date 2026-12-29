// Real captures of the port (docs/screenshots/), taken in melonDS at the
// console's own resolution and read at build time: the only pictures of the
// games this site shows.
import type { ImageMetadata } from "astro";
import hlCliffs from "../../../docs/screenshots/hl-cliffs.png";
import bsXen from "../../../docs/screenshots/bs-xen.png";
import ofSlaves from "../../../docs/screenshots/of-slaves.png";
import decayCanyon from "../../../docs/screenshots/decay-canyon.png";
import hungerMob from "../../../docs/screenshots/hunger-mob.png";
import ps2Zombie from "../../../docs/screenshots/ps2-zombie.png";
import hlLobby from "../../../docs/screenshots/hl-lobby.png";
import hlBreakroom from "../../../docs/screenshots/hl-breakroom.png";
import hlSoldier from "../../../docs/screenshots/hl-soldier.png";
import bsSecurity from "../../../docs/screenshots/bs-security.png";
import ofBootcamp from "../../../docs/screenshots/of-bootcamp.png";
import decayKeller from "../../../docs/screenshots/decay-keller.png";
import hungerPoliceman from "../../../docs/screenshots/hunger-policeman.png";
import hungerCove from "../../../docs/screenshots/hunger-cove.png";
import ps2Lobby from "../../../docs/screenshots/ps2-lobby.png";

export interface Shot {
  image: ImageMetadata;
  alt: string;
  caption: string;
}

/** The home page's first six: one for each game, and the disc's version. */
export const shots: readonly Shot[] = [
  { image: hlCliffs, alt: "A soldier on a cliff path above a desert canyon, a jet in the sky", caption: "Half-Life: the cliffs of Surface Tension" },
  { image: bsXen, alt: "A bullsquid on an alien world of stone and ribbed towers", caption: "Blue Shift: Xen" },
  { image: ofSlaves, alt: "Alien slaves throwing green lightning down a wrecked office corridor", caption: "Opposing Force: alien slaves attack" },
  { image: decayCanyon, alt: "A desert base under a red evening sky", caption: "Decay: the desert base" },
  { image: hungerMob, alt: "Zombies, one with a torch, in a rocky valley at night", caption: "They Hunger: a mob in the valley" },
  { image: ps2Zombie, alt: "A zombie in a wrecked laboratory corridor", caption: "Half-Life, PlayStation 2 disc: a zombie in the labs" },
];

/** More of each, under "The games". */
export const moreShots: readonly Shot[] = [
  { image: hlLobby, alt: "Scientists and a guard in the Anomalous Materials lobby", caption: "Half-Life: the Anomalous Materials lobby" },
  { image: hlBreakroom, alt: "A scientist at the drinks machines of a break room", caption: "Half-Life: the break room" },
  { image: hlSoldier, alt: "A soldier with a red beret firing at the player", caption: "Half-Life: the soldiers arrive" },
  { image: bsSecurity, alt: "A scientist at the window of Black Mesa's security desk", caption: "Blue Shift: the security desk" },
  { image: ofBootcamp, alt: "A drill sergeant watches a recruit do push-ups", caption: "Opposing Force: Boot Camp" },
  { image: decayKeller, alt: "Dr. Keller in his wheelchair, with brackets round him that show USE would reach him", caption: "Decay: Dr. Keller, in the USE brackets" },
  { image: hungerPoliceman, alt: "A zombie policeman close up, a street lamp behind him", caption: "They Hunger: the police are no help" },
  { image: hungerCove, alt: "A zombie policeman aiming under an orange night sky", caption: "They Hunger: under an orange sky" },
  { image: ps2Lobby, alt: "The same lobby with the PlayStation 2 version's people", caption: "Half-Life, PlayStation 2 disc: the same lobby" },
];
