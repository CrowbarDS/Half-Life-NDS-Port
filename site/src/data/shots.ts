// The owner's real captures of the port (docs/screenshots/), read at build
// time: the only pictures of the game this site shows.
import type { ImageMetadata } from "astro";
import titleTop from "../../../docs/screenshots/title-top.png";
import lobbyTop from "../../../docs/screenshots/lobby-top.png";
import hallTop from "../../../docs/screenshots/hall-top.png";
import bsTitleTop from "../../../docs/screenshots/bs-title-top.png";
import bsLobbyTop from "../../../docs/screenshots/bs-lobby-top.png";

export interface Shot {
  image: ImageMetadata;
  alt: string;
  caption: string;
}

export const shots: readonly Shot[] = [
  { image: titleTop, alt: "Half-Life's title, top screen", caption: "Half-Life: the title" },
  { image: lobbyTop, alt: "People in a lobby of Black Mesa", caption: "Half-Life: a Black Mesa lobby" },
  { image: hallTop, alt: "A large machine hall, with the health and armour display", caption: "Half-Life: a machine hall, with the HUD" },
  { image: bsTitleTop, alt: "Blue Shift's title, top screen", caption: "Blue Shift: the title" },
  { image: bsLobbyTop, alt: "Black Mesa's lobby in Blue Shift, with its seal on the floor", caption: "Blue Shift: the lobby" },
];
