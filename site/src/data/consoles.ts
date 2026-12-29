/** What each kind of console gets. Sources: docs/TECHNICAL.md (the DSi's
 *  extras, a DS's cuts, the Pak), gui/Installer.cpp (the Pak option). */
export const tiers = [
  {
    name: "DS mode",
    who: "A DS or DS Lite, or a DSi or 3DS started in DS mode",
    what: "Half-Life, Blue Shift and They Hunger. The biggest maps give up some detail and sound to fit the memory.",
  },
  {
    name: "DS + Memory Expansion Pak",
    who: "A DS or DS Lite with the Pak in its GBA slot",
    what: "Fuller maps, the DSi's better sounds and the console font. Ask for it when converting: the card still plays without the Pak. Not yet confirmed on hardware.",
  },
  {
    name: "DSi mode",
    who: "A DSi, or a 3DS through TWiLight Menu++",
    what: "Four times the memory: Opposing Force and Decay, sound at the game's own rate, more effects and models, finer lighting, WPA Wi-Fi, chat in matches and voice online.",
  },
] as const;
