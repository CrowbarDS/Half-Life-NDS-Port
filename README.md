# Half-Life for Nintendo DS

Half-Life and its expansions Blue Shift and Opposing Force, running natively on the Nintendo DS family. Half-Life and Blue Shift run on a DS, DSi or 3DS. Opposing Force needs a DSi or a 3DS in DSi mode. Half-Life and Opposing Force have matches over local wireless or online, and Download Play.

**No game files are in the repository or the ROMs.** You bring your own copy of the games, and a converter turns it into the files the console reads from its SD card. The only numbers taken from the games are their difficulty tables (`skill.cfg`), which are typed into the code for now.

This is an unofficial fan project, not affiliated with or endorsed by Valve.

**Website, downloads and player guide: [crowbards.github.io/Half-Life-NDS-Port](https://crowbards.github.io/Half-Life-NDS-Port/)**

<table>
  <tr><th colspan="3">Half-Life</th></tr>
  <tr>
    <td><img src="docs/screenshots/title-top.png" width="256" alt="The title's top screen"></td>
    <td><img src="docs/screenshots/lobby-top.png" width="256" alt="People in a lobby of Black Mesa"></td>
    <td><img src="docs/screenshots/hall-top.png" width="256" alt="A large machine hall, with the health and armour display"></td>
  </tr>
  <tr><th colspan="3">Blue Shift</th></tr>
  <tr>
    <td><img src="docs/screenshots/bs-title-top.png" width="256" alt="Blue Shift's title, top screen"></td>
    <td><img src="docs/screenshots/bs-lobby-top.png" width="256" alt="Black Mesa's lobby in Blue Shift, with its seal on the floor"></td>
    <td></td>
  </tr>
</table>

Screenshots are real captures of the port, showing art from the owner's copy of the game.

## The games

Each game is a ROM of its own, started from the console's loader.

| Game | ROM | Runs on | Has |
|---|---|---|---|
| Half-Life | `half-life-nds-port.nds` | DS, DSi, 3DS | The campaign, the Hazard Course, Uplink if your copy has it, matches (deathmatch and teamplay, 2 to 8 players), Download Play, achievements |
| Blue Shift | `blue-shift-nds-port.nds` | DS, DSi, 3DS | The campaign and its Hazard Course. No matches, no achievements |
| Opposing Force | `opposing-force-nds-port.nds` | DSi, 3DS in DSi mode | The campaign, Boot Camp, matches (deathmatch and Capture the Flag), Download Play to consoles in DSi mode. No achievements |

Everything above has been played on real DSi and 3DS consoles, in DSi mode and in DS mode. An original DS or DS Lite has not been confirmed yet.

DSi mode has four times a DS's memory, so it gets richer content. A DS with the Memory Expansion Pak gets fuller maps if the card was converted for it, an option in the installer (not yet confirmed on hardware). More detail, and what isn't done yet, is in [docs/TECHNICAL.md](docs/TECHNICAL.md).

## Getting it

Download the converter for your computer from the [download page](https://crowbards.github.io/Half-Life-NDS-Port/download.html), which picks the right file and explains the installation, or from the [Releases](https://github.com/CrowbarDS/Half-Life-NDS-Port/releases) page. It is the only download: the games' ROMs are built into it. It opens on a hub, which:

- **installs the games:** it finds your copy and your SD card, asks which console the card is for, and puts each game you choose and its ROM on the card;
- **looks after the card:** it says which games are behind, updates their programs, and backs up your saved games;
- **shows who is playing online**, in numbers, never names;
- **says when a new version is out**, and updates itself on Windows and as an AppImage.

Half-Life can also come from its PlayStation 2 disc: choose an image of the disc (`.bin`/`.cue` or `.iso`), or a folder with its files. You get that version's own maps, models and music, and Decay with them. It is best on a DSi: a few of its maps are too big for a DS. A card can hold both the PC version and the PlayStation 2 one: install one, then the other, and the title screen lets you change between them. Each has its own saved games and achievements. Decay is different: a card holds only one version of it.

If the card has TWiLight Menu++ or Pico Launcher, the converter also gives each game its cover there, made from the one Steam keeps on your computer. Covers already on the card are left alone. Decay and They Hunger have none, as Steam doesn't sell them.

On the command line, each run converts one game: Half-Life by default, or an expansion with `--game`.

```sh
hlds-convert cook-all <path to>/Half-Life/valve -o <SD card root> --device <dsi|3ds|ds|emulator>
hlds-convert cook-all <path to>/Half-Life/valve --game <bshift|gearbox> -o <SD card root> --device <console>
hlds-convert cook-all <disc image, or a folder with its files> [--game decay] -o <SD card root> --device <console>
```

To convert some maps only:

- `hlds-convert cook <game folder> --maps c1a0,c1a0d -o <SD card root>` adds them to the game's maps already on the card. With `--mode replace`, the card keeps only the maps of this run.
- `hlds-convert remove -o <SD card root> <map>...` takes maps off the card.

The [player guide](https://crowbards.github.io/Half-Life-NDS-Port/guide.html) covers the controls, matches, Download Play, online play and the 3DS's wide screen; the [FAQ](https://crowbards.github.io/Half-Life-NDS-Port/faq.html) covers updating, saves and translations.

## Building from source

The container has everything, pinned to exact versions in [docker/](docker/). Only [Docker](https://docs.docker.com/get-docker/) is needed:

```sh
git clone https://github.com/CrowbarDS/Half-Life-NDS-Port.git
cd Half-Life-NDS-Port
./docker.sh ./make.sh                   # Linux, macOS
docker compose run --rm dev ./make.sh   # Windows PowerShell, or anywhere
```

This builds the three games' ROMs, `half-life-nds-port.nds`, `blue-shift-nds-port.nds` and `opposing-force-nds-port.nds`, and the Download Play children of Half-Life and Opposing Force. `HLDS_GAMES=hl` (or `bshift`, `gearbox`) builds one only. To build the converter and run its tests:

```sh
./docker.sh cmake -S tools/hlds-convert -B build/convert -DHLDS_BUILD_GUI=OFF
./docker.sh cmake --build build/convert -j4
./docker.sh ctest --test-dir build/convert
```

Building without Docker, the DSP toolchain, and the converter's window are all covered in [CONTRIBUTING.md](CONTRIBUTING.md).

## Credits

- **Warioware64:** the port
- **NewGBAXL:** streaming textures, 60 fps character animation, save versioning
- **Teiwazik:** the first CI work
- **Kuratius:** the divide without the divider (its reciprocal method), and pointing us at the ARM9's DSP multiplies
- [BlocksDS](https://blocksds.skylyrac.net/) and the [Wonderful Toolchain](https://wonderful.asie.pl/): the SDK and compilers
- [Nitro Engine](https://github.com/AntonioND/nitro-engine) by Antonio Niño Díaz, through our [Nitro Engine Advanced fork](https://github.com/Warioware64/nitro-engine)
- [dswifi](https://github.com/blocksds/dswifi), through our [fork](https://github.com/Warioware64/dswifi) with Download Play
- [teak-llvm](https://github.com/Gericom/teak-llvm) by Gericom and [libteak](https://github.com/blocksds/libteak), through our forks
- [ptexconv](https://github.com/Garhoogin/ptexconv) by Garhoogin, [meshoptimizer](https://github.com/zeux/meshoptimizer) by Arseny Kapoulkine, [minimp3](https://github.com/lieff/minimp3), [yas](https://github.com/niXman/yas), [Qt](https://www.qt.io/) and [ArchitectDS](https://github.com/AntonioND/architectds)

Half-Life is a trademark of Valve Corporation. The port's game rules and monster behaviour are adapted from the Half-Life SDK, and parts of its engine code follow the structure of Xash3D FWGS.

## Licence

Licence under review. The game code is adapted from the Half-Life SDK and distributed under Valve's [Half-Life 1 SDK licence](LICENSE-HALF-LIFE-SDK) (free, non-commercial). Parts of the engine code are adapted from Xash3D FWGS (GPL-3.0-or-later). The rest is by the authors. The final licence, and rewrites of the adapted parts, will come in a later version.

Each third-party component's licence is in [THIRD_PARTY_LICENSES](THIRD_PARTY_LICENSES).

## Use of AI

This project was developed with the help of AI coding assistants. Every change is reviewed and tested by the author.
