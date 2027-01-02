# Half-Life NDS Port: technical notes

What the port does and how, in detail: what is drawn and how it is made to
fit, how the game's rules were carried over, what the converter writes, and
the tools for measuring and comparing. The [README](../README.md) says how to
build and run it; this is for whoever wants to know why something is the way
it is before changing it.

- [What works](#what-works)
- [The game as a library](#the-game-as-a-library)
- [Not yet](#not-yet)
- [Tests, the DSP program, timing](#tests-the-dsp-program-timing)
- [Comparing with the game](#comparing-with-the-game)
- [What the converter writes](#what-the-converter-writes)

## What works

Milestone 11, "levels of detail".

- Any of the game's maps converts to a cooked level: BSP tree, PVS, clip hulls,
  and the map's faces as ready-made runs of geometry-engine commands with their
  lightmaps baked into vertex colours -- as the game shows them: a third
  stronger than the file has them and lifted by the power 0.8, cut off at
  full (`--light-scale`, `--light-power` for another curve), with its
  textures lifted by the same power. That curve was not read out of
  anything: it was fitted to the real game photographed beside the port at
  the same places (`tools/ref/measure.py`), which brought the mean
  difference over 120 patches of wall on three maps from 15.6 to 5.6 of
  255 (the port now 5% under the game, where it was 18% under).
  A corner's colour is not the lightmap read where the corner lies: it is
  chosen, with every other corner of the faces of its model on its plane,
  to match the lightmap over the whole of each face (`LightFit`: least
  squares, the samples far from the fit counting less, the samples inside
  the world's solid -- a door's edge in its frame -- left out). A door is
  no longer darkened by the strip of it that goes into the wall, and
  faces of one plane meet without a step: against the lightmap the mean
  error falls by a third (c1a0 14.5 to 9.2 of 255) and the mean step where
  faces meet from 14.9 to 1.3 (`light_audit`, which measures both on any
  map). Light that changes (below) is fitted in parts: what a face has
  without it, then what each style adds. Of what a style adds only the
  samples darker than the fit count less, so that a strip in shadow is
  outvoted and a small pool of the light is not. The faces of a curve,
  which turn from each other by less than 45 degrees and read alike where
  they meet, share their corners too, so a round wall has no bands.
  A DSi goes further where a face's corners still cannot carry its
  light -- a pool of lamp light in the middle of a wall:
  it lays the light over the surface, as the lamp lays its own (below).
  The surface is drawn as a DS draws it, then again over itself, cut into
  squares of the lightmap's own grid -- a sample every 16 texels along
  the texture's axes; 32 or 64 where the light is smooth enough -- each
  point inside lit as the lightmap has it there, each point on a face's
  outline as the face's own corners have it, so the overlay ends without
  a step. A square is a quad, which blends as the game blends its
  lightmap between samples only while two of its sides lie level on the
  screen (below); small squares keep the crease that leaves small. It is
  drawn solid where its surface is, as if it were the
  surface, and the surface itself is drawn under it pushed an eighth of
  the way farther from the eye (by scaling the view before the projection:
  every vertex along its own line of sight, nothing moved on the screen),
  so it can never come through: what the overlay misses -- the edge of a
  pixel -- is the wall as a DS draws it, so it may put points anywhere,
  on the edges too, with no crack to open. (It was see-through and drawn
  by the "same depth" test before: that test passes 8 units either side
  of a wall, so it lit what stood in front, and missed a wall seen
  side-on. Pulling the overlay nearer instead would not do: it covers a
  whole floor, seen square on underfoot and side-on far off, and a pull
  enough for the far end lit the feet of what stands near
  (`tools/hwtest/lamppatch` P8: a floor's overlay whole and a box on it
  untouched only so).) (Cutting the faces themselves instead, a point on an edge would
  open a crack against the neighbour that has not got it; kept off the
  edges, the squares covered a third of a face, and the rest was again
  triangles fanned from its corners.) The overlays are a member of the
  map's archive of their own (`dsi.gx`, HlDsiGx.hpp) that a DSi reads
  with the level; each is sent straight after its surface, in the same
  list, and the lamp reads it in its surface's place. A DS never reads
  it, and the level is the same for both. The converter keeps as many as
  leave the DSi's worst view within 150 polygons of the DS's, those that
  put most light right for each polygon first (hldemo2: 34 surfaces,
  +1,215 polygons, their light off by 30.1 of 255 before and 10.8 after;
  its worst view 877 to 993).
  Liquids ripple as the game's do (the Water setting). Watched in the
  game, a liquid is cut on a grid of 64 units, and at each corner its
  texture moves by s += 8 sin(t/8 + time), t += 8 sin(s/8 + time), in the
  face's texture coordinates, the time in seconds (a turn in 2 pi of
  them), straight between corners; those coordinates are 64 to the
  texture whatever its size, so a 128-wide liquid shows twice as dense as
  its scale says. The converter cooks every liquid so (still too), and
  cuts each liquid surface again on that grid, in the model's own space,
  each point of a cut worked out from its edge's ends taken in one order
  so that neighbours meet. Each corner's two angles come from its
  coordinate as it is drawn (to the sixteenth of a texel), not as the
  face has it: two faces' points a hundredth of a texel apart are drawn
  at one place, and must move alike. The runs are a member of their own
  (`water.gx`, HlWaterGx.hpp), read only while Water is Ripple, the
  surfaces' counts made theirs (`Level::setWater`); a DS reads them only
  with 96 KB of its heap left after. A DSi sent the map has them in its
  stream after the level and the marks' sheet, before the textures, of
  the level's kind: it asks for them after `HudDraw::loadDecals`, and a
  guest that does not want them (a DS, Water still) goes past them at
  its first texture. Sent the game, Ripple takes hold from the next map:
  the stream has gone past them. Drawing, each corner's TEXCOORD word
  is moved by a 256-step sine of its angle plus the draw clock (174 turns
  of 65536 a blank), a corner on the same row as the one before using its
  sine again (`HlRipple.hpp`: `rippleCopy` into the DSi's list,
  `rippleSend` to the FIFO); the texture matrix stays still meanwhile.
  What it costs (worst view, polygons/vertices, still to rippling): t0a0b
  997/3306 to 1212/3853, c4a1 988/3276 to 1019/3374, c3a1a 790/2640 to
  1180/3644; on c2a5's dam 1094/3692 to 2651/7630 and Nihilanth's
  c4a3 628/2122 to 3718/8488, more than a pass holds, so the ripples are
  a step of the ladder of what gives way (see "What gives way first").
  `test_cook` checks that where two corners meet they move as one.
  Neighbouring faces share vertices in
  quad strips, and faces are merged only where that provably changes nothing
  on screen (about 12% fewer vertices over the campaign).
  A side that runs past the corner where two of its neighbours meet (a
  T-junction) is given that corner (`weldTJunctions`): the DS fills one
  long side and two short ones differently, and a line of background
  shows along the join. Within a model that is every such corner; between
  models, a corner of a brush entity that stands where it was built (not
  one built to turn, nor a train) where it goes on from the world, or
  from another, in the same plane, facing the same way -- a func_wall or
  a breakable panel flush in a wall -- and, once taken, every side of the
  model it lies on is given it, or the face that meets that side at an
  angle would now run past it. Where two models meet at an angle (a door
  in its frame, a box against a wall) the corners are not given:
  measured, that cost 3 to 7% more of a map's polygons, or more, against
  0.3 to 2.6% in the plane (and 9 to 67 polygons on a map's worst view).
  A step between two walls seen from nearly its own plane cracks
  another way: the near wall's corner and the far wall's edge then fall
  within a pixel of each other on the screen, the DS puts each corner on
  a whole pixel, and a line of background can open between them. The
  step's side lies just there, but is seen from behind and left out. So
  a world surface the eye is behind by less than 16 units is drawn all
  the same (`kSeenBehind`): its corners are the walls', so it fills the
  line exactly, and from behind it is hidden by the solid it bounds --
  except water, sky and see-through textures, which stay out. (Found by
  the lamp check on ba_canal1: three cracks, then none, for 0 to 17
  polygons more on its views; 64 units cost up to a quarter more.)
  What lies under a liquid's top -- a surface only leaves full of liquid
  list -- is not drawn while the eye is out of liquid
  (`kSurfaceUnderLiquid`, marked at load): the game's liquids in the
  world are opaque, so nothing of it could be seen, and drawn, a floor
  just under a shallow pool came through it. The pool and the floor are
  the same kind of polygon to the hardware, each corner put on a whole
  pixel, and on a floor seen aslant a pixel is worth far more depth than
  their gap (of1a4's slime, 2 units over its floor: stripes of floor
  from some 200 units away).
  A thin sheet nothing stands on (a brush at most 4 units thick: a pool of
  oil, wet floor, paper, a sign on a wall) had the same trouble with what
  it lies on: each of its surfaces is drawn nearer the eye by the depth of
  one pixel at its farthest point, less the gap there is (`sheetPull`; two
  pixels under the lamp, whose light on the floor is drawn nearer by one).
  What stands on it is hidden no higher than that pixel (ba_yard2's oil
  and ba_canal1's wet floor, whole in melonDS). A guest's program has no
  room for it.
  The hardware does not draw a quad as two triangles, nor blend it from
  corner to corner: it walks the polygon's left and right sides down the
  screen and blends along each line between them. A triangle, or a quad
  whose four colours lie on one plane, comes out the same from any view;
  any other quad blends evenly only while two of its sides lie level on
  the screen, and seen as a diamond it is two triangles cut on its level
  diagonal: the crease turns as the view turns. So where a face is cut
  into quads and a triangle is chosen by its light: of the cuts fit to
  send, the one whose pieces, filled that way from eight directions, come
  nearest its lightmap (`DrawnLight`; c1a0 10.8 to 9.7 of 255, c2a5 8.9
  to 8.0, ba_tram1 6.0 to 5.6, with no polygon more).
- World textures in the DS's 4x4 compressed format; textures with holes
  (grates, fences) in A3I5, with soft edges. Both are sized per map to fit the
  texture and palette banks. Unless cooked with `--no-stream-textures`,
  the plain opaque ones are cooked at the game's own size (up to 128 on a side,
  where they were halved) and read in from the card as they come into view;
  see "Streaming textures" below.
- The DS renders the world with PVS, frustum and back-face culling
  against a polygon and vertex budget, in one pass, at 60 fps. The converter
  works the holes between the BSP's leaves out again from its tree (a .bsp no
  longer has them: `Portals.cpp`) and floods through them from every leaf,
  looking every way (`shared/HlPortals.hpp`: never less than what is seen --
  tested against lines of sight on the game's maps): what a map's worst view
  is as it is seen, how far it can be seen, and its worst places (`--hotspots`).
  The flood is not done on the console: a pass of it cost about 3 ms on a DSi
  and left out little of what a pass short of room would have cut. A surface
  is never made of faces of two leaves, so that it is drawn only where its
  own leaf is seen (7 to 13% more surfaces). Brush entities that are solid --
  doors, lifts, trains -- are drawn nearest first with all they cost set aside, and once one does not fit
  nothing farther is: a near door is never left out for a far one
  (`shared/HlBrushPlan.hpp`); a list too short for all in view leaves out the
  farthest, and what is left out is counted (the overlay's `cut s b`, perf.txt).
  Each map is drawn no farther than it can be seen from anywhere in it (the
  converter's flood from every leaf: 1536 to 8192 units), the fog whole by
  then. What a view asks for beyond the budget is left out from the far end,
  and a map the converter judged HEAVY (its worst view as it is seen -- from
  every leaf a player's eye can be in, eight ways round and three up and
  down, through the portals -- is over a pass's budget) has the fog on always,
  at the player's distance, unless the fog is set to off or to "always" already.
  In the others it comes in only where a view is cut (see "Fog" below). Back faces
  are rejected on the CPU, surface by surface; the hardware's own test is off,
  because it goes by a polygon's first three vertices and misjudges very thin
  ones; the converter orders every polygon so that those three make a real corner.
- A model in view that is behind a wall is not drawn: a line from the eye to
  its middle, top and bottom, a few a frame, kept per model (hidden after
  two looks in a row, seen again at the first clear one).
- On a DSi the world's surfaces go to the geometry engine as one display
  list, fed by the DSi's own DMA (NDMA) while the processor works out where
  the models' bones are. (Not while the DSP option is on: a DMA to the
  geometry engine and the DSP's traffic do not get on.) NEA's own display
  lists use NDMA there too (`NEA_DisplayListEnableNDMA`).
- A view with too much in it loses what is least seen first. Pressure (0 to
  3; `pN` on the overlay) rises while passes run out of budget and leaves
  out, more with each step, world surfaces and brush entities only a few
  pixels across and all but the nearest models. Only what is still too much
  is cut off at a distance, and the hardware's fog is brought in just short
  of that distance, so the far end fades out instead of ending in a hole.
  A view that fits has neither.
- Brush entities are drawn and solid: opaque, cut-out, see-through (glass),
  flat-colour, and invisible-but-solid. One the game adds to what is behind
  it (render mode 3 or 5: the yellow light cones, a spotlight's beam) wears
  its textures cooked as light, as the sprites are: how bright a texel is
  becomes how solid it is, so its black shows nothing (it was a dark sheet,
  or at full amount an opaque one), and faces whose texture is dark all over
  are not drawn at all (`kTextureLight`, `lightToAlpha`); A3I5 or A5I3, as
  the sprites below. Each surface of one is tested as a world surface is:
  facing the eye, and its ball against the view's planes, which are moved
  into the brush's own space, where it is wherever it has been moved or
  turned to (`WorldDraw::brushPlanes`). What is out of view is neither
  counted nor sent: a lift or a train mostly off the screen counted all its
  faces before, and on a DSi in Blue Shift the brushes, the lamp's light and
  the effects together counted up to 350 polygons a pass more than the
  hardware kept. (A turn that would take a plane past what the test
  multiplies leaves that brush's surfaces all in, as before.)
- Doors (sliding and hinged), buttons, lifts and trains on path corners,
  ladders, walls that switch on and off, and the wiring between them:
  triggers, relays, multi_managers, multisources, delays and killtargets.
  Moving brushes carry and push the player, and turn back when blocked.
  What is fired or taken away by name goes straight to the records of that
  name, in their order (`LogicWorld::byName`, made as the map is loaded:
  two bytes a name and a record). Each fire used to read every record, one
  memory line apiece; in Blue Shift's ba_elevator, during the guard's fight
  by the tram, firing took up to 105 ms of a DSi's frame. A track
  corner is looked for only under a name a corner has.
- Maps chain: level changes with landmarks carry the player (and the tram
  or lift they are riding) into the next map. The opening tram ride runs from c0a0 to
  the station in c0a0e by itself, platforms that lower the tram included.
  A lift goes on along the next map's own path, even where the two maps'
  corners do not line up (c1a3a's and c1a3b's; `liftCornerAhead`).
  A way out whose landmark has trigger_transition volumes goes only while
  the player is in one of them (`LogicKind::Transition`): c2a5c's door that
  shuts behind the arriving player fires the way back, and walking on is
  what keeps them in the map.
- What has a `globalname` is one thing in all the maps that have it
  (`shared/HlGlobalEnts.hpp`): c1a2's crates are c1a2d's, c1a1c's elevator
  doors are c1a2's. As in the game, a table says which map each is in, or
  that it is gone; a map, begun or come back to, goes by it: one gone
  (broken, taken away) is gone there too, one in another map is not there
  (not drawn, not solid, doing nothing). One that the landmark sees, and
  in its transition volume if it has one, goes along: its namesake takes
  its place, open or shut, how far along, where it was pushed to (their
  boxes' low corners lined up, as the game does), and the table has it in
  the new map. A monster with a globalname (Blue Shift's pool barnacles,
  the apache, Otis's body) goes along the same way, not as a visitor. The
  converter cooks each as an `EntityClass::GlobalName` record (level
  version 116; a build before passes over them); the table goes into a
  save after the rest (version 11). Trains are not in it: one the player
  rides goes along its own way. `test_revisit` crosses c1a2 to c1a2d and
  back with a crate pushed and a box broken, and c1a1c's doors into c1a2;
  `tools/ref/diag/cross_c1a2_crates.txt` does the same in the real game
  and the port (`glob` rows; diagcmp's "shared").
- A track train the map lets the player drive (all but those it marks
  NOCONTROL, and those whose track has taken them over) is driven as in the
  game: USE, standing on it -- anywhere in it, or, where the map has a
  `func_traincontrols` (c2a2g's and c2a3's crash train), in that box, cooked
  into the train's record in its own space -- takes the controls, and a
  press of forward or back steps its speed a quarter at a time, through
  stopped to backwards (never backwards for one marked FORWARDONLY). Backing
  up, it runs back along its track, facing as it faced, and a node it backs
  past fires again. USE, a jump, a step aside or getting off lets go; the
  train goes on as it was going. The display shows the game's picture of how
  it goes (back, stopped, three speeds), and the controls are kept across a
  level change and in a save (`trainUse`, `trainControl`,
  `shared/HlLogic.hpp`). Track trains have the game's engine sound, higher
  the faster they go, and brakes.
- A track node used by name is switched as in the game: one with no branch
  on or off (c2a2's lift button opens the track past its gate), one with a
  branch (`altpath`) onto it or back; a branch marked as the way back only
  changes where the track runs backwards (`trackNext`, `trackPrevious`,
  `logicFire` in `shared/HlLogic.hpp`).
- Fans and doors that turn about any axis; boxes that break (with USE, until
  there is a crowbar) and boxes that are pushed; volumes that hurt, push and
  teleport; health, and dying.
- How hard the game is: NEW GAME asks, as the game's does -- EASY, MEDIUM
  or DIFFICULT -- and every number of the game's `skill.cfg` is taken at
  that level (`shared/HlSkill.hpp`, the three columns typed in and checked
  against the file by `test_skill`): the monsters' health and blows, the
  rounds of the soldiers, turrets and tanks, what a health kit, a battery, a
  scientist and a wall charger give. The level is kept with the game's
  switches (`kGlobalSkill`), so it goes into the next map and into a save; a
  save from before there was a choice is MEDIUM, as everything was. A game
  between consoles is played at the host's (its START says which). The
  SDK's own rules by level are kept too: on DIFFICULT a grunt of a squad
  tosses a grenade as he runs for cover and fires his launcher again
  sooner, an assassin standing still fades almost out of sight, an alien
  slave's zap goes half again as fast; on EASY the Apache does not fire its
  rockets with its gun. And autoaim (the OPTIONS' CONTROLS, AUTOAIM, off
  unless asked for: the game's `sv_aim`): on EASY and MEDIUM the pistol, the python, the MP5 and
  the shotgun bend their aim to the monster nearest it within their cone
  (10 or 5 degrees) -- a third of the way on EASY, nine tenths on MEDIUM, as
  the game's GetAutoaimVector has it -- and the crosshair moves with it (red
  while it is on one, on EASY); on DIFFICULT the aim is straight.
- Wall chargers are used for as long as USE is held on them (its button, the
  touch screen's USE), as the game's are: their first sound, then their
  loop while they give, a point a tenth of a second, stopped a quarter of a
  second after USE is let go or as soon as the player is full (to someone
  already full they are silent); empty, or to someone without the suit,
  they refuse, with their own sound. What they
  hold is the level's.
- What crushes: a door or a train with a `dmg` hurts the player who holds it
  up (a door each time it tries, a train every half second, as the game's
  `Blocked` do), and a monster it comes into while it moves -- it does not
  push monsters, so it goes through them instead: c1a1's rising wreckage
  kills the scientists over it. A `multi_manager` taken away by a killtarget
  fires nothing more of what it had still to fire. A `func_pendulum` swings
  as the game's does (pulled to the middle of its distance, never faster
  than its speed), dies down with `damp` until it rests in its middle, and,
  stopped with flag 16, goes back to where it began. An explosion reaches a
  brush as far as where the line to its middle meets it, and only if that
  line gets there: a long pipe is hurt near either end, a box behind a wall
  is not.
- Xen pulls less: a `trigger_gravity` sets how hard the world pulls the
  player who touches it (0.6 of it through most of Xen, 0.3 in the
  Nihilanth's lair), from then on, until another sets it again. It is kept
  with the game's switches (`kGlobalPlayerGravity`), so it goes into the
  next map and into a save. A `trigger_push` is what the game makes of it,
  the player's base velocity: upwards an acceleration, along the ground a
  carry, in the water both (`PlayerState::push`, `shared/HlPlayerMove.hpp`).
  A jump onto one of Xen's pads throws the player high, and they come down
  on it as fast as they went up: unhurt.
- Slippery ground: a `func_friction` is drawn as its render mode says (the
  faint sheets of spilt water in c1a1 and c2a1) and walked through, and
  while the player stands in it the ground holds them only its `modifier`
  in percent of the world's friction (`PlayerState::slip`, set each frame
  as the game's move puts its own back after each).
- Xen's plants (`shared/HlXen.hpp`, `ActorKind::Xen`): the hair and the
  three fungi sway, each at a pace of its own, and the fungi are in the way
  as the game's boxes have them (the big one's cap up on its legs). A light
  on its stalk draws in and goes dark as the player comes near, switching
  off the light it casts, and comes up again five seconds after; its glow is
  drawn at the top of its stalk. A tree strikes at what comes in front of
  it: 25, and a shove.
- Level version 39's: `trigger_counter`, `trigger_changetarget` (a record's
  target, changed, is saved with it: `LogicState::target`),
  `player_weaponstrip` (all but the suit), `player_loadsaved` (the screen
  goes dark, its words, then the last save), `trigger_endsection` (back to
  the title: the end of the training), `trigger_monsterjump` (what fights
  is thrown up as it comes in), `trigger_camera` (the view from somewhere
  else, looking at what it names; the display and the weapon in hand are
  not drawn meanwhile, and with its flag 4 the player is held until it
  ends: nothing they do is taken but looking round, not even their fall, as
  with a `trigger_playerfreeze`; the hold is kept with the game's switches,
  so it goes into the next map and a save, as the game keeps it on the
  player. The console's `map`, `changelevel` and `restart` let them go),
  `speaker` (the announcements of its group, now and then), `func_guntarget`
  (rides its path; shot enough, stops and fires its message),
  `button_target`, `env_blood`, `cycler_sprite`; and `item_antidote`,
  `item_security` (counted, as the game counts them) and `item_airtank`
  (air, again half a minute on). A map's cook report names what it does not
  handle yet ("not handled:").

- A box that is pushed (`func_pushable`, the only brush entity the game
  makes `SOLID_BBOX`) is met as the engine meets it, not by its brush: by a
  box hull made of its bounds grown by a unit each way (the engine's loader
  spreads every brush model's bounds so) and by the size of what moves --
  for the player, another box, a monster. Every box of a size shares one
  set of that hull's planes (`moverMakeBox`, `LogicWorld::boxPlanes`,
  allocated with the map's arrays; at most 6 sizes, 768 bytes, on a map).
  The world meets a box as the engine does anything that is not a brush:
  by the one of the map's hulls its size picks, laid with its lower corner
  on the box's -- the large one (64 each way) for anything wider than 36,
  else a person's, crouched if it is no taller than 36 (`boxWorld`). So a
  box 42 across stays 20 units off a wall on its far side, and one 112
  long goes 50 into one, as in the game. What moves -- a door, a lift, a
  train -- is met by the box as wide as it is, a person-wide shape at each
  of its corners and between. But in a map with a box wider than 36 the
  converter keeps the brushes' large hull as well, and such a box meets
  them by it, at the same corner as the world (`largeBrushes`,
  `boxLargeBrushes`), as the engine does: of1a4b's cart rides hidden
  rails 2 units wide over a pit, which that hull makes 66 wide; between
  person-wide shapes 44 apart it fell through. As the engine links them,
  a brush is asked only once the box's own bounds come within its own
  (each spread a unit), so a box whose hull reaches past it is asked
  late, already inside the brush's hull, and stops there (ba_canal1b's
  crate by the big crate, now where the game's stops). Against other
  boxes it is box against box. As `CPushable::Spawn`
  has it, a box is picked up a unit and settles back, and its first slide
  is not slowed (`LogicState::phase`, reused for a pushable). A box rests
  only on what it touches; with floor a little way under it, it falls.
  Going along, it also stands while a point a unit under any corner of its
  grown bounds is in the world's solid, as the engine's step physics has
  it: pushed over an edge, it falls once its last corner is past it; and,
  stopped so, it stays (the engine moves a box on the ground with no
  speed not at all). (The world's solid only: a ledge that is a brush
  entity is not asked.)
  The player and a box are never left in each other: a box that finds the
  player inside it gets out of them by the shortest way, and if it cannot,
  they are moved out of it. A door, a lift or a train pushes a box in its
  way, or is stopped by it as it is by the player, and carries one that
  stands on it. Its scrape along the floor is the game's.
  A box at rest costs next to nothing: its floor is looked at twice a second,
  not every frame. One on a brush, or held against the side of one, rests the
  same way for as long as that brush stands as it did (`boxHeldAs`), and moves
  on the frame it goes.
  The pusher keeps their own speed, stopped by the box's face (the engine
  puts back the speed of the player's move once its touches are done), so
  they stop when they stop pushing. What is thrown and lies on a door, a
  lift, a train or a box -- a grenade, a satchel, a scrap, the pieces of
  what came apart -- goes where it goes too (`tossedOn`), as the engine's
  pusher moves whatever rests on it. Such a thing meets a brush entity by
  its own faces, turned or not, and a box by its bounds a unit out
  (`traceToss`), as the game moves a point: by the hull a person is met by,
  as the other point lines have it, its fall in short steps began within
  that hull's breadth, where the brush is not looked at, and went through
  lifts, crates and boxes.
  (`shared/HlLogic.hpp`, `pushableTick`; `test_boxes` shoves every box of
  four of the game's maps every way and looks; `tools/ref/diag.sh` holds
  pushes, pulls and jumps against the real game's, frame by frame.)
  Known gap, for the weapons work: a shot meets a box's model box, not the
  grown one the game's `SOLID_BBOX` gives it -- a unit short each way
  (`traceShot`, `boxCentred`). Holding USE on one stops
  the push (as USE was at the touch, as the game's `CPushable::Touch` asks)
  and pulls it instead, after the player's move as the game's
  `PlayerUse` does, from the first frame USE is held: it takes on the
  player's speed a quarter a frame at 60 frames a second. USE held on the ground cuts the player's top
  speed to a third, with or without a box, as the game does. Not in a match, where a
  guest's USE isn't sent while held. In water a box floats as the game's
  do: gravity and a lift as deep as it is in, times its buoyancy by its area,
  its bobbing dying away in about half a second; a swimmer pushes it at a
  tenth. A box meets a brush that is turned (a door on a hinge) with one
  shape at its middle, as the game does with one hull: by its corners, a lid
  stood open would catch c2a3's barrels well clear of it.
- The long jump module (`item_longjump`), for someone in the suit: running,
  with the crouch pressed under a second ago, a jump goes 560 units a second
  along the view, about 450 on the flat with the legs tucked.
- Water: swimming, sinking, jumping out onto a ledge, drowning, slime and
  lava; liquid surfaces sway, or ripple as the game's (the Water setting).
  The sky, as a box of six pictures behind the
  world: the game's `desert` for a map with open sky that names none
  (crossfire), as the game gives it. Its sides are 128 texels across; on a
  DSi the four round the horizon are 256, as their pictures are, where the
  map's video memory has room for them after its textures and skins: the
  converter plans the map again with that room taken, and keeps them only
  if nothing comes out smaller (about a fifth of the maps with a sky, most
  of them in Xen, at night or in They Hunger; the desert ones have no room).
  It stands beyond the hardware's far plane, so its projection gives every
  point of it one z (depth is W), which leaves it a near plane a 32nd of the
  way out and no far one. Each side goes as 4 by 4 tiles, those the view
  meets only (`shared/HlSky.hpp`): a whole side goes behind the eye in most
  views, and a console misplaces what it cuts from one (pictures that do not
  meet at the box's corners; melonDS does not show it). A tile the usual
  view meets is all in front of the eye.
  Water need not stand still, nor be a `func_water`: anything made of
  brushes that can be walked through and whose `skin` says water, slime or
  lava is that, wherever it is -- a map floods a tunnel by sliding a train
  of water up it (c1a1b's valve; Lambda Core's coolant). A valve's wheel
  (`func_rot_button`) is a button that turns: used, it turns its distance,
  fires what it works when it is round, waits, and turns back. A current
  (`trigger_push`) may start switched off and be switched on by whatever
  targets it. A wheel that is HELD (`momentary_rot_button`) turns while USE
  is held, and is let go of when no USE has come for a tenth of a second;
  one the map gives a return speed then goes back by itself. What it moves
  (`momentary_door`) goes as far along as the wheel is round, pushing and
  carrying as a door does, with its move and stop sounds; anything else it
  targets is used as it turns (c3a1's sewer lid). Every wheel that moves the
  same thing goes round with it (t0a0a's bridge, turned by its valve;
  Uplink's dish, whose rails carry the box on them).
- Saving, as the game has it: AUTOSAVE, which the game writes itself at a
  map's own save points and on arriving in a map (the OPTIONS' OTHER, AUTO
  SAVE, turns it off; the hidden save a death falls back to is still made).
  On arriving it is written behind the frozen picture, before the sound
  starts; at a save point a piece a frame, the game and the music going on.
  It only names the maps left, in the run's folder, rather than copying
  them, so it is made again whenever that folder changes. QUICK, the pause menu's
  one-touch save; and **as many of the player's own as they make**, up to
  99 (`save1.sav` ... `save99.sav`: the six slots there used to be are the
  first six), each made new or put in another's place, and each deletable.
  The index beside them (`index.dat`, 'HLS2') holds only the saves there
  are; one from before (the nine slots of 'HLSI') is made again from the
  files, which the console lists with `opendir` rather than asking for a
  hundred names. A save holds **the whole of the map** it was made in --
  every door, lift, train and trigger as it was, every actor where it
  stood and what it was doing, who came into the map with the player,
  what was in flight, the marks on the walls -- so loading goes on from
  that moment, not from the map's beginning (15 to 60 KB a save). At
  start there is a **title**: CONTINUE (the most recent save), LOAD GAME
  (the list, each line with how long was played, the map, the day and
  time by the console's clock, and the chapter -- which the converter
  works out for every map from the game's own: each chapter is named by
  the map that opens it), NEW GAME (which touches none of the player's
  saves: HALF-LIFE, the HAZARD COURSE or UPLINK, as the game's menu offers
  them -- each only if its first map is on the card -- then how hard), OPTIONS.
  A write is said on the screen (SAVED, AUTOSAVED, or that the card would
  not take it) and is safe against the console being switched off in the
  middle of it: each slot has two files (`auto.sav`, `auto.sv2`) written in
  turn, a save going over the older one, so the newer stays whole until the
  index says the new one is; switched off before that, the next start finds
  the newer whole file by its number. Nothing is renamed or removed when a
  save is done: on some cards each change to a folder costs as much as
  writing the save (some 200 ms on a DSpico). Where the card's driver runs
  on the ARM9 (DLDI in ARM9 mode), the game stops while the card is
  written, so the autosave made in play keeps its file in memory and writes
  it only at a quiet moment: the game paused, or three seconds without a
  fight, ten at most; a map's load writes it at once. Elsewhere on a DSi
  (its SD, or a flashcart's driver on the ARM7) the ARM9 only waits for the
  card, and libnds runs the other threads meanwhile: that autosave is
  written on a thread of its own, under the frame and the think worker, and
  the game goes on. (Not on a DS: its heap has no room for the thread's
  stack.) Whichever of the two is in one of FatFs's calls holds the lock
  on the card, and libnds gives up on it after a second, as if the card had
  failed -- closing one file on a card that takes 200 ms a write is that
  long: so the lock is asked for again, for up to a minute
  (`source/platform/CardWait.cpp`). `HLDS_CARD_TEST=1` builds a ROM whose
  saves are slower than any card's, to try it, and some of the loader's reads
  a second late; `2` leaves the lock as
  libnds has it. Which CPU runs a flashcart's driver is the driver's own choice
  (libnds's autodetect).
  How it is made (`shared/HlSaveFiles.hpp`, `shared/HlSaveState.hpp`):
  the state is written with yas a field at a time, never as memory lies;
  no list of fields is kept by hand -- each structure is taken apart
  whole, and one that has gained a field does not build until its count
  is corrected (`shared/HlFields.hpp`), so a new field cannot be left out
  of a save by forgetting; and nothing is read that is not shown first to
  be a writing this build knows, of this map (a fingerprint of the
  layout, the map's counts, the exact length, under the file's own
  checksum). The map may have been converted again since: a conversion
  keeps its doors, its people and the rest in their order, so the state is
  laid over it all the same. Only what points into what a conversion makes
  is the new map's own or let go (`settleConverted`: where a door's
  collision begins, models, clips, names; the marks and effects there
  were), and the monsters think afresh. If the counts differ, as when a
  newer converter adds a brush to the map, the map begins again round the
  player, and the game says so. A console sent the game takes only the
  very map its host has. The test that guards it (`test_savestate`) plays a
  real map for a while with things made to happen, saves, lays the save
  over the same map begun afresh, plays both on, and requires them equal
  to the byte: all 95 maps of the campaign pass it. **The maps left on
  the way are kept as they were left** (`shared/HlMapStore.hpp`): leaving
  one by a way out writes its whole state -- the same as a save's, and its
  monsters' minds -- to a file of its own in a folder of the run beside the
  saves (`saves/run/<map>.mst`, 30 to 50 KB), a piece at a time (a DS has
  no room for it in memory); coming back by a way in lays it back over the
  map begun afresh: the door opened is open, the monster killed lies where
  it fell, the charger is as drained as it was, who went along with the
  player is not there twice. Twelve maps and 640 KB are kept, the oldest
  left let go first; a map let go, or whose counts are no longer those, is
  come back to with only what is broken, killed and picked up there (the saves'
  per-map bits). A save holds them too, copied in after the rest (save
  version 9; the one made coming into a map only names the folder), and
  loading one puts the folder back as it was. What a save does not hold:
  a sound half played and an effect on the screen start again (the music
  goes on from where it was);
  a save and a cooked map each say what format they were written in and the
  oldest build that can read them, and a build knows the newest format it
  writes and the oldest it reads (`HlLevel.hpp`, VERSIONING; `HlSave.hpp`):
  a change that only adds to a map's data, or that no save points at, does not
  stop the saves already made from loading. One outside that range is listed as
  "from another version", not loaded; the saves of the game's earlier builds
  (`slot0.sav`, `slot1.sav`) are not read.
- Models: the game's studio models, cooked to a DS format (one skin texture a
  model, animation as keys) and skinned by the hardware's matrix stack, at
  several levels of detail (below). A bone's place is a 16-bit number, in
  64ths of a unit, which reaches 512 units; a clip that carries a bone
  further (a body thrown down a shaft) has its places in a coarser unit.
  Scientists, guards and props stand and animate in the maps; scripted
  sequences play (an actor goes to its mark as soon as a script takes it,
  waits there, acts when told, and what waits on it happens when it is
  done); actors cross level changes with the player. The crowbar is in hand.
- Monsters: headcrabs run at the player and leap, zombies walk up and swing,
  barnacles hang with their tongues down and pull up what walks into them.
  They move by the game's own rule for things that walk (a step is made if,
  lifted a stair's height, nothing is in the way and there is floor where it
  ends), straight at the player where that can be walked and otherwise from
  path node to path node, by a route the console finds when it needs one
  (Finding the way, below).
  Monstermakers make them.
- Weapons: the crowbar, the pistol and the shotgun, found where the game
  leaves them, with its numbers at the middle difficulty (a zombie shrugs off
  most of a bullet, as it does there). Ammunition, health kits, batteries and
  the wall chargers; armour. What is killed or picked up stays so when a map
  is come back to, and in the save.
- Sound: the game's own, converted to the 4-bit ADPCM the DS's sound chip
  plays by itself. Weapons, monsters, doors, buttons, breakage, footsteps and
  pick-ups; the maps' ambient sounds, louder and to one side as the player
  nears them, and those that spin up, wind down, fade or wobble (an
  ambient_generic's preset or its own keys) doing so in the game's steps,
  five a second, by the channel's own speed and volume -- no more than a
  message to the ARM7 a step, and the sim never sees it
  (`shared/HlSoundRamp.hpp`; a preset's sound is as loud as the preset
  says, whatever the map's volume, as in the game -- and one played once,
  or a line, whose pitch or volume is changed after it has ended is heard
  again from the start, as the game's engine does: c1a0c's broken airlock
  says its warbling "access denied" over and over; a DS that was sent the
  game leaves all this out, for its room, and a DSi's guest has it); a
  fan's hum rising
  and falling with its spin, from 30% of its pitch standing to all of it
  at speed and as loud as it is fast, until it stands still; the announcer
  and the scripted lines of scientists and guards (from the game's
  sentences.txt), and the suit's (how badly you are hurt, how much power
  it has as you take a battery: the last lines of a map that has one,
  `LevelHeader::powerLines`), read off the card as they are spoken --
  three lines at once, each speaker with one voice as each of the game's
  entities has its own voice channel, so a panel's "access denied" said
  beside someone talking leaves them to finish (a panel says its group's
  lines in turn, the last one twice, then no more, as the game's do, and a
  save keeps its place); a line of nobody's (a
  panel's, a speaker's) is the one not heard if all three are people's,
  and a word short of memory first lets go a weapon sound read on demand
  (`hldata::speechSlotFor`, `shared/HlMixer.hpp`); and
  the music, decoded from the game's MP3s and streamed from the card. A map's
  sounds have an allowance of memory (350 KB); the longest are cooked at half
  the rate where a map has more than that.
- On a DSi the sound has more to it. SOUND: Quality high makes all of it at
  47.6 kHz (the ARM7's pipeline above). Room effects: enhanced gives the
  rooms' reverb and echo to the DSi's DSP: the same rooms, worked out the
  same way to the bit (`shared/dsp/hl_dsp.h` against
  `RoomDsp::lowSample`), at twice the ARM7's rate -- 23.8 kHz, near the
  game's own 22 kHz, where the echo is dulled with the game's own three
  taps and the rooms come nearer the game's in level, ring and brightness
  (`tools/ref/roomfit.py`) -- and the ARM7 keeps the rest (the water, the
  sound itself made louder, the left side late). The ARM7 sends the mix as
  it has it, in one channel at 23.8 kHz; every 4 ms a timer's interrupt on
  the ARM9 (timer 1, in ITCM) writes the new part of it straight into the
  DSP's memory through its port (never the DSP's own bus, which jams
  against the display lists' DMA: tools/hwtest/dsp_bus), then where it has
  written to, with no command; and the DSP reads it 238 samples behind the
  newest it was given -- held there, from the most it finds behind over a
  sixth of a second -- so that what it adds leaves the speakers as late
  after the sound itself as the ARM7's own would (the sound is played 512
  samples after it was captured). It puts out the room alone, four times as
  loud: a quarter of the speakers is its, three the ordinary sound's (made
  up for by the ARM7); what is at the limit there is counted in `perf.txt`.
  A room changed fades out and in, as the ARM7's does. The speakers' port
  takes two pairs from the DSP for each of the speakers' samples (95,210 a
  second at 47.6 kHz: measured on a DSi, `perf.txt`'s "pairs a second";
  neither the emulators nor the library say so), so a sample of the room
  is drawn across four of the DSP's. The feed's period is
  a build's (`HLDS_DSP_FEED_US=1300` or `2600`). The music is the ARM7's
  either way.
  The DSP program is in
  `teak/`, and is assembly, all of it: compiled C runs on this chip no
  faster than on the ARM9, and what it is good at -- multiply and add in
  one step, a loop that costs nothing to go round -- a compiler does not
  use. What the program must work out is written in C once, in one header
  (`shared/dsp/hl_dsp.h`, its model, which the host tests run), and
  `tools/dspsim` runs the real program in an emulated DSP and holds every
  pair of samples that comes out against the model's -- a quiet scene, and
  one with everything as loud as it goes, fed as the ARM9 feeds it -- and
  when a room's first return leaves the speakers' port against when it
  should (within 0.1 ms at each period). By the same tool the room costs
  the DSP about 16% of its time. Its lines fill its one slot of memory
  but for the stack, and the send it is fed into is the bottom of the
  stack's own room: the tool checks the stack never comes near it.
  The DSP is built not to make a noise when something goes wrong: its
  interrupt only hands finished samples to the speakers (the working out is
  in its main loop, and a port left short gets the last sample, fading); a
  send found empty -- the ARM7's mix held for a card write, say -- fades
  to silence too, and is never held, which round an echo would build up
  to the limit; a
  room's lengths are each held within their line whatever it is sent; and a
  DSP that stops answering is given up for the session (the game's own
  rooms then), said in `perf.txt`.
  melonDS (1.1) is no judge of it: it runs the DSP only when the game
  touches one of its registers.
- **A home menu over the game** (Porchlight, on a DSi: POWER tapped) stops
  both processors where they are and plays its own sounds through the DSP,
  which it borrows only as the console leaves it: the speakers at 32.7 kHz
  and all theirs the ordinary channels', the DSP off, its memory the ARM9's
  and the memory's windows as the ROM's header sets them. Quality high,
  enhanced rooms or another window each leave it silent. So
  `source/platform/HomePause.cpp` keeps a block the menu's loader finds by
  its tag (`HOME-PAUSE-ASKED`): the loader sets a word there when it is
  about to stop the game, the game puts its rate and its DSP away
  (`Sound::lend`) and sets another, and both are back once the loader clears
  its own. A loader that does not know the block never writes there:
  the menu then has sound over the default settings only. The Download Play
  child has no such block, nor such a menu.
- More to fight: alien slaves zap from a distance and claw up close,
  bullsquids spit, bite and whip, houndeyes run up and let off a blast. Hand
  grenades bounce, and burst after three seconds. Bolts, spit and blasts are
  drawn as plain shapes.
- Turrets, by the game's own rules: the miniturret (on a floor or hung
  from a ceiling), the sentry and the big turret. Folded away until one sees
  someone or is switched on by name (a door, a tripwire's relay); out,
  sweeping and pinging; onto whoever it sees, turning as the game's does and
  firing ten rounds a second with no spread; away again when nobody has
  come. A sentry is woken by a touch or a shot and wakes the others of its
  name; plating turns a bullet; one nearly done for goes wild. The big one
  has to spin up. Their guns are aimed by the models' own bone controllers,
  which the converter now keeps (the barnacle's tongue is one too).
- Round 4 of the monsters, each from its file in the game's code
  (`shared/HlMilitary.hpp`, `shared/HlAliens.hpp`; `test_military` plays each
  on its own map). The osprey flies its path of corners on the game's
  spline, its rotors tipping and heard from far off, and at a corner of
  speed 0 hovers and lets soldiers down on ropes in the places of those of
  the map's who have died; shot down (only a blast, or a hit to the cockpit
  or an engine, counts), it falls burning and goes up. The gargantua is hurt
  only by what burns, crushes or blows up: it swipes up close, sweeps its
  flames a little further off, and from afar stomps, a shock that runs along
  the ground faster and faster; it dies in blasts, and is gone in pieces.
  The ichthyosaur swims its water by the game's steering, circles what comes
  into it, nearer and quicker while it is not looked at, charges, bites, and
  floats belly up when it dies; it is drawn nosed up or down and rolled. The
  assassin leaps, shoots as it falls, throws a grenade once it is frustrated
  and runs for cover; at the game's hard skill it is cloaked, as there.
  The baby crab is a smaller, weaker headcrab that leaps
  from closer; the dead in their suits lie as the game poses them.
- Round 5, the rest of them (`test_bosses`, `test_tanks`). The tentacle
  rises out of its pit to the height of what it hears and strikes there,
  finding its way between its many clips by the model's own graph of them;
  shooting only sends it back down, and the map puts it down. The apache
  flies by its rotor's lift and its tipping, as the game's does, along its
  corners and at the player, with its gun and its rockets in pairs, drawn
  pitched and banked. Big momma walks her path of nodes, given new health at
  each (hurt to nothing she goes on to the next), slashes, spits acid from
  afar and lays baby crabs. The nihilanth floats between the map's heights
  with its twenty spheres about it, which heal it, and goes back to its
  crystals for more; it zaps, throws the ball that takes the player away to
  the map's next arena, calls up slaves and controllers, and is hurt to its
  death only in its head once its crystals are gone and it has opened. The
  flocks of flyers keep together behind a leader that steers off the walls.
  A soldier told to comes down a rope (monster_grunt_repel), as the
  osprey's do; on the way down he looks out, turns on an enemy and shoots,
  and he lands. Soldiers call out at the sight of an alien. The hazard
  course's rats stand about and die, on a DSi: a DS leaves them out.
- Guns on mounts (func_tank, and its laser, rocket and mortar kinds): they
  turn to the player within their reach and at their rates, and fire on
  target for as long as they have lately seen them. At a func_tankcontrols,
  USE takes a gun: it follows the view, fires at the fire button (the
  player's own weapon put away, the crosshair kept), and is let go of by USE
  or by walking off. Firing, a gun shows the map's own flash and smoke
  sprites at the map's scale (the smoke rising), and none if it has none.
  Mortar fields drop their shells on whoever calls them,
  at random, or where two wheels (momentary_rot_button, which turn while USE
  is held, and the momentary_door bars they move) say.
- A hit to the head counts three times, as in the game. Where a shot lands
  is found on the model's own hit boxes, posed as the monster stands; a shot
  that goes through its outline but between the boxes still counts, as a
  hit to the body.
- The bullsquid is as wide as the game has it: the converter cooks the
  world's third clip hull, and it walks only where that has room. So do
  the other large walkers (alien grunt, controller, gargantua, big momma,
  voltigore). Each steps as a person's box does, then asks that hull for
  room where it lands. On a slope the large box rests higher than the
  person's box, its edge further up the slope, so room there is also that
  box let down from a stair above (`largeNoRoom`). A point just over the
  person's feet is inside a ramp, and every ramp stopped them: c2a1's
  gargantua stood halfway up its corridor, short of its trap (issue #21).
- A monster the map marks as a prisoner goes for nobody (what is glimpsed
  during the cascade), and a map's "kill" of a name takes people and
  monsters away as well as brushes.
- The game's sprites. The converter reads its `.spr` files and cooks each
  to one small texture, its frames side by side (`spr/` on the card;
  `shared/HlSprite.hpp`). Most of them are "additive" in the game -- light,
  added to what is behind -- which the DS cannot do: how bright a texel was
  becomes how solid it is. Against the dark that is the same; against
  something bright it is dimmer than the game's. Each is encoded both as
  A3I5 (8 steps of see-through, 32 colours) and as A5I3 (32 steps, 8
  colours), and kept in whichever is nearer its picture blended over black
  and over white (`spriteAtlasError`, `kTextureA5I3`): a glow's falloff in
  A3I5 shows as rings, and most sprites are a few hues fading out, so most
  are A5I3. `--sprite-format <sprite>=<a3i5|a5i3|auto>` forces one.
- Glows are added to the picture, as the game adds them, by the top
  screen's 2D engine (`source/render/GlowLayer`): the display's sprites
  are already blended so that they add to the 3D layer (BLDALPHA 16 and
  16), so a glow put there brightens the wall behind it where a 3D quad
  could only cover it. They follow the engine's rule for render mode 3: no
  depth test, but hidden when the line from the eye stops more than 8
  units short of it (glass and models do not stop it), nothing of it when
  its middle is off the screen, and `glowFalloff`. Room for it: one
  picture, 32 by 32 in sixteen levels, made as the map loads from the
  sprite most of its glows use (cooked as light: its alpha is its
  brightness) and put in a corner of the display's sheet neither layout
  uses; eight affine sprites in a box twice their size (64 pixels across
  at most), behind the display's; palettes 11 to 15, a colour at a
  brightness each, shared by glows near enough alike. The nearest are
  taken first. A glow that does not fit -- another sprite's, too big,
  over the box of what is in hand at rest (the 2D engine is in front of
  all the 3D picture), past the eight or the five -- is a 3D quad as
  before, and so are all of them under a fade's own blend.
- An explosion lights what is round it, as the engine's TE_EXPLOSION does
  with two lights: white (250, 250, 150) of radius 200, gone in a quarter
  of a second, and orange (255, 190, 40) of 150, shrinking 200 a second --
  here gone with the fireball, at 450 ms. Both are a halo of the glows'
  picture where it is (as big as the light reaches, 64 pixels across at
  most; hidden by the glows' rule), and, while the player stands inside
  the light, the whole screen added a little of its colour by the
  display's full-screen sheet that reddens it when hurt. A map without a
  glow of its own draws the halo with the common glow, flare3.spr. (A
  gun's flash lights only models in the game, not the world: it has no
  halo.)
- The gauss leaves the game's glows where it strikes (its hotglow.spr,
  render mode glow, as big in the world near or far: `kEffectGlow`): a
  shot met square on a little glowing bit of 200 for 0.3 s, one off at a
  slant as bright as its damage times how square it met, for a twentieth
  of a second of each; a charged beam through a wall a whole hotglow where
  it goes in and a tenth of one where it comes out, as bright as its
  damage, for six seconds. Each then fades over two seconds (the game's
  FTENT_FADEOUT). They are the glow layer's, in the hotglow's orange, or
  the common glow as a 3D quad when they do not fit. An egon's flare
  keeps its 3D picture and has a core of blue-white light under it.
- Sparks throw streaks of light, as the game's do, on a DSi
  (`kEffectSparks`): env_spark, a beam's sparks, a computer shot at, and
  an explosion's spark showers (none to three, a grenade's and an
  env_explosion's unless it says no sparks). The game's TE_SPARKS is
  something thrown off at up to 300 units a second that, every tenth of a
  second for 0.5 to 1.5 s, throws eight streaks, each falling and fading
  within half a second; a spark shower is thrown off the floor and makes a
  TE_SPARKS each tenth (here one spray each, from where it is). Each streak
  is a line a pixel wide (a triangle with two corners the same), as long as
  a twentieth of a second of its speed, in (255, 167, 17), its polygon
  alpha fading over its last half second; slowed across by 0.9 a second
  and falling at the world's gravity. Nothing of them is kept but the
  effect: each streak is worked out from its seed and the time. Their way
  is worked out the first time they are seen, to the first wall in it,
  which stops them where the game's bounce off. The drawing is in the
  DSi's own memory; a DS makes none (the flash of the spark is on both).
- A round's tracer is a line a pixel wide too, on both consoles, as the
  game's R_TracerEffect: from 20 to 39 units out of the gun, flying at
  6000 units a second, a streak ahead of it of 0.8 of a tenth of a second
  of its speed (480 units, less at its end), in (102, 102, 51) added --
  here its hue at 0.4 of solid; seen for as long as it takes to fly
  (`tracerAdd`). The two short ones thrown off where a round strikes are
  sparks: a line in the sparks' colour, fading.
- Where a round strikes, a spray of dark grit flies off too, as the game's
  impact particles do (a monster's round's as well as the player's; not a
  crowbar's blow, whose mark is a plain decal in the game): four grains a
  hundred units nearer than a thousand, each a square turned to the eye,
  about a unit across and bigger with distance, thrown at 50 to 100 units
  a second and falling at a particle's gravity (40), in the palette's four
  darkest greys, for half a second. Nothing is kept of a grain: one effect
  a strike, and each grain's way worked out as it is drawn from the
  effect's seed (`gritGrain`). At most 8 on a DS and 20 on a DSi, half
  with Decals/debris reduced and fewer as what gives way steps up.
- With the eyes in a liquid, the view is fogged as the game's GL renderer
  fogs it: the liquid texture's palette entry 3 is the colour and entry
  4's red the thickness (1 - e^(-red * z / 40000) of the colour at z
  units), over the sky and what is behind everything too, whatever the
  player's fog. The converter finds each liquid leaf's texture as the game
  does (its own liquid surface, else the nearest liquid leaf's up the
  tree; a func_water's own), keeps a map's three most used fogs in the
  level's header and marks each leaf with its slot; the hardware's table
  is filled once as the eye goes in (`liquidFogTable`). A map cooked
  before has no fog there, and the picture dims instead.
- With the eyes under water the picture wobbles on a DSi, as the game's
  software renderer warps it (Quake's D_WarpScreen): each line moved
  across by a sine of its height and of the time, once round in 128 lines,
  moving on 20 lines a second -- here by up to two pixels either way (the
  game's three at 320 across), and only across: the 3D layer has only a
  horizontal scroll. A DMA started by each horizontal blank (DMA 1) writes
  BG0HOFS from a table of the frame's lines, armed in each vertical blank;
  the edge a moved line leaves shows the backdrop for those pixels. The
  geometry FIFO is fed during the frame, and a feed that holds the bus
  makes DMA 1 miss its line: on a DSi, NDMA 0 in blocks of 112 words of
  commands the engine takes at once kept only 11 to 19 lines of 192 in
  step; in blocks of 16 all of them (tools/hwtest/fxprobe, on the owner's
  DSi). A list of vertices like the world's kept all its lines even in
  blocks of 112, which the engine takes as fast as it can, while 16 feed
  it 54% slower (tools/hwtest/ndma). So the world's feed (WorldDrawEmit)
  moves 112 words at a time, and 16 while the picture wobbles; NEA's
  display lists (its NEA_NDMA_GFX_FIFO_BLOCK) move 16 always.
  Not on a DS yet. There the CPU writes the world and the models into the
  FIFO, and nothing in play draws an NEA list by DMA. Whether DMA 1 keeps
  its lines there waits on the ndma probe's run on a DS. The tables are in
  the DSi's own memory.
  The world's list itself is built in the DSi's NWRAM, slots C1-C3
  (source/platform/NwSlots.hpp sets out all sixteen once, at boot: B0 and
  C0 are the DSP's, its program loaded there alone). NWRAM is uncached
  with the write buffer on, so the list needs only the buffer drained
  before each piece goes, not a cache flush. On the owner's DSi the same
  list took 0.30 us a word to put together and hand over, against 0.41
  from main memory: 0.35 to 0.57 ms a pass on the first maps. No pass has
  filled the list's 96 KB (perf.txt's "world list" line: the most was 24123
  words of 24576, in c0a0a). Where a loader lent NWRAM elsewhere the list
  is in main memory, as before; HLDS_LIST_IN_MAIN=1 builds it there for an
  A/B.
  A console sent the game that runs it in DSi mode has its list there too,
  which leaves 96 KB more of its heap; the code is DSi code, out of a DS
  guest's room. In a match on frenzy, on the owner's DSi: 0.32 us a word
  against 0.40 from main memory.
- What the maps show and shake, from their own entities
  (`shared/HlEffects.hpp`): sprites and glows (`env_sprite`, `env_glow`; a
  glow, render mode 3, by the engine's rule (`glowFalloff`, HlSprite.hpp):
  unless its render fx is 14 it is drawn dist/200 of its size, the same on
  the screen near or far, and only 19000/dist² as bright, from 0.05 up.
  So a ceiling lamp far off is a bright point, as in the game, not a big
  disc), beams and lasers (`env_beam`, `env_laser`: straight or thrown about like
  lightning, striking and striking again as the map times them; a straight
  one has its picture along it once every hundred units, at most eight
  times, moving on at its `TextureScroll` -- tenths of a picture a second,
  as They Hunger's rain falls -- each picture a quad of its own, as the
  sprites' sheet cannot repeat a cell; one whose noise throws it by less
  than half a unit is a straight one; one whose colour takes all the light
  out of its picture -- c1a0a's and c1a0b's, a red picture tinted blue-green
  or blue -- adds nothing in the game, where it would cover what is behind it
  with black here, so the converter leaves it without a picture; one that burns, burns the first thing
  in its way -- the player, a monster, something that breaks -- so c1a1's
  lasers cut through its computers and set off what they fire. An
  `env_laser` stops there, with sparks all the while if the map asks for
  them; an `env_beam` is drawn from end to end all the same (`kBeamWhole`),
  and one that stays on sparks once, as it is switched on. Its light swells and
  fades, or blinks, by its render fx (`beamAlpha`): of1a1's lasers go from
  faint to bright and back in three seconds, each at a moment of its own, and
  one that only kept its light looked stopped), explosions (`env_explosion`: seen,
  heard, felt and hurting), shakes of the view (`env_shake`), sparks
  (`env_spark`), things thrown out (`env_shooter`, `gibshooter`),
  `env_render` making a brush see-through or unseen, and fades of the
  screen (`env_fade`): in their colour and timed as the game's screen fade
  is. A fade from a colour lifts from its first moment, and its hold time
  only matters to a fade into one. White is the hardware's brightness. Any
  other colour, black too, is a see-through quad of that colour, the last
  polygon of the 3D picture: in front of everything in it, the weapon in
  hand too (it is drawn through a projection whose near plane is an eighth
  as far as the world's, nearer than the weapon's own). The HUD and the
  glows, sprites added to the picture, are under it as well: the sprites'
  blend adds only what the fade lets through, set in the blank their
  picture is shown from. The map's writing (TopText) is in front of it,
  drawn solid while it is up. The hardware's 16 steps of either are
  smoothed by showing the step below and the one above in turn, frame by
  frame. (It was a layer of one colour out of Bank D, which is now
  textures: the same picture, within two or three levels of 255.)
- The port's own effects are drawn with the game's pictures: a grenade's
  fireball, an alien slave's lightning, a turret's tracer and muzzle flash,
  a bullsquid's spit, a houndeye's shock wave; a flash at the player's own
  gun, a puff where a shot lands on something that bleeds; the view shakes
  at an explosion near by.
- Explosions leave the game's smoke (`steam1.spr`, a common sprite from
  level version 79): a third of a second after, sized as the game sizes it
  (a grenade's by its damage, an `env_explosion`'s by its magnitude, none
  with its "no smoke" flag or under water), rising 30 units a second while
  its frames play once at 12 a second, in a dark grey. A falling apache or
  osprey smokes as it goes. Its own frames grow and thin out, so it is
  drawn as one quad with no fade of its own; at most a sixth of the effects
  are smoke, and past that the one nearest its end gives way.
- The HEV suit is taken where the game has it (it is what opens the way on),
  and armour is for someone wearing it.
- The seated and the dead are let down onto what is under them, as the game
  lets them down (a scientist at a desk, and an item, in the low box the game
  drops them in, onto what is under them whether it is the world or a brush --
  a chair is often a func_wall, and c1a0d's suit stands in a case too low for
  the player's box; a body, and furniture, as a point); a scientist at a desk
  goes between his five ways of sitting.
- USE takes the first of what is faced as squarely, as the game does: c1a0d's
  microwave is five buttons in one box, each locked until the one before it
  is pressed.
- A `+a` texture has its `+0` pictures as its other face, as a `+0` has its
  `+a` ones, and a brush unseen until an `env_render` shows it is cooked,
  unseen.
- People sent somewhere by a script walk there as the monsters walk: round
  what is in the way, by the map's path nodes. Only those the landmark can
  see cross a level change, and only if there is room for them on the other
  side.
- The renderer listens to the hardware: it reads how many polygons and
  vertices a frame really used, whether any were dropped, and how close the
  rasteriser came to not finishing its lines, and moves its budget by that --
  up, where the hardware throws away what is off the screen (often a fifth of
  what was counted), and down when a frame was too much. The same numbers are
  on the debug overlay and, for each map played, in `perf.txt` on the card --
  with the debug readout on, or in a build with `HLDS_PROFILE`: otherwise
  nothing is written there (a line after every map rewrote the directory of
  the folder the maps are in, the write a failing card can take them with).
- Where the time goes, by function, on the console itself: a build with
  `HLDS_PROFILE` samples where the ARM9 is 4000 times a second (timer 2) and
  writes the busiest 256-byte pieces of code -- ITCM, the program, the game
  library -- and how long it slept, after each `time:` line in `perf.txt`.
  `tools/pcsample.py perf.txt [map]` names them from that build's ELFs. It is
  how the leeches that swam out of sight and the lasers that struck every
  frame were found (c3a1 on a DSi: 11.3 ms a frame down to 7.7).
- Player movement with Half-Life's own numbers: walking, jumping, crouching,
  steps, climbing, sliding along walls, in fixed point throughout (the DS has
  no FPU).
- The arithmetic. Everything that runs every frame is compiled as ARM
  (the build tool had been compiling the `.arm.cpp` files as Thumb, where
  every 64-bit multiply is a call), and the compiler's 64-bit divide and
  the fixed-point square root are the game's own (`source/HwMath.s`; the
  link wraps the library's two divide names, `--wrap`). The divide is
  Kuratius's, by multiplies alone (`shared/HlSoftDiv.hpp`; `test_softdiv`
  holds it to the host's divide): a reciprocal of the divisor by shifts and
  adds and two Newton steps, the quotient from it put right from its
  remainder. It takes every divide whose divisor and quotient fit 32 bits --
  the game's -- and leaves the rest to the library (by zero, the one by -1
  that overflows, a wider quotient: 3 in 1,024 of the probe's mix). It never
  touches the divider, so an interrupt handler or the think worker may divide
  with nothing held off. Written by hand, in bus ticks a call: about 24 on a
  DSi and 47 on a DS in melonDS (the divider took 54 and 62 on the consoles,
  the C++ form of the same 40-45 and 80-91; `tools/hwtest/softdiv/`). The
  root is still the square-root unit's, interrupts held off while it works,
  its answer read after a wait the start finds (Kuratius's idea:
  `source/HwMathTune.arm.cpp` finds the shortest wait that gives every
  root right, then holds the choice to roots of every size, and polls the
  busy bit if one is wrong): 35 bus ticks on a DS and 27 on a DSi, where
  polling took 46 and 37 (`tools/hwtest/divtricks/`). The unit's mode is
  written only when it is not in it already (Kuratius again): nothing else
  in the game takes roots, so the value alone starts it, 27 ticks on a DS
  and 22 on a DSi by the probe's own count, against 31 and 25 with the mode
  written every time; a root that does write it polls, the wait being found
  for one that does not. A DSi takes a root of
  32 bits by multiplies instead (`shared/HlSoftRoot.hpp`, `test_softroot`
  checks every 32-bit value): 17 ticks. `tools/hwtest/divcontract/`
  holds quotients, remainders and roots against the library's, word for
  word.
  A build with `HLDS_PROFILE` checks the hardware's sums against the slow
  way at start-up and says so in `perf.txt`; and it notes where each divide
  and root is asked for (the call's return address, interrupts held off, in
  `hlProfileSite`), and how many divides had both numbers fitting 32 bits,
  in `divsites:` and `rootsites:` lines after each `time:` line.
  `tools/divsites.py perf.txt [map]` names them. c1a3a's fight on a DS
  (2026-11-21, melonDS: the game's own counts) asked for 579 divides a
  frame -- the box traces 174 (`traceBoxes`), a pushed crate's corner
  shapes 139 (`boxTrace`), the tripmines' beams against everyone 72
  (`beamReach`), the world's line traces 62 -- of which only 60 had both
  numbers fitting 32 bits; and 176 roots, 128 of them the bones' turns
  (`sampleTrack`).
  A line or a move tested against a box now passes over a box it lies
  wholly beyond, a face at a time, before the slab test's divides
  (`lineEntersBox`, `traceBoxes`, and a pushed box against the others,
  `boxMeetsBox`): the same answers, bit for bit (`test_divfree` holds each
  to its old self; the diag replays are unchanged), and c1a3a's fight down
  to 166 divides a frame. Only the end of a move may lie on a face: one
  that starts on it is met at once, at a corner.
  How far a speed goes in a frame (`v * ms / 1000`, some forty places:
  what is thrown, gibs, things that fly) is `fxTimesMs`: in 32 bits where
  the product fits, as it nearly always does, else as before -- the same
  answer, and one copy out of line (inline it was more code than the
  divide's call).
  A 64-bit divide by a constant whose numerator fits 32 bits is done in 32
  bits, where the compiler makes it a multiply (the fine sines had eight
  trips to the divider each). Products of two 16-bit values -- a bone's
  rotation, a speed times the time step -- use the ARM9's own 16-bit
  multiplies, which the compiler never picks: `shared/HlDsp.hpp`, checked
  against their definition by `test_dsp` and on the console by
  `tools/hwtest/dspmath/`.
- Where the code runs from. The DS has 32 KB of memory that is always as
  fast as the cache at its best (ITCM). What goes there is chosen by what
  the instruction cache misses, not by time spent: a loop that stays in the
  8 KB cache costs little from main memory, code that is pushed out and
  fetched again costs every time. `HLDS_ITCM_OFF=1 ./make.sh` builds the
  program with nothing of its own in ITCM (but the interrupts' code and the
  hardware divide); `tools/icache/scenes.sh` plays four scenes with it in a
  melonDS of its own that models the cache and counts each 32-byte line's
  misses (`tools/icache/setup.sh`); `tools/icache_rank.py` gives each
  function its misses for each byte of ITCM it would take, names the game's
  families' code from where the measuring build says it loaded them (a
  family is on the heap and cannot be in ITCM), fills the budget best first,
  and says what share of the misses today's ITCM and the fill keep off main
  memory. The profiling melonDS is for choosing only: its times are not the
  console's, and a change is judged by `HLDS_PROFILE` frame times, and on
  the console.
  On 2026-11-18 the layout of before kept 15% of the misses off main memory.
  One round moved in the monsters' thinking that runs every tick on the main
  thread (`aiTick`, `aiLook`, `aiTargetOf`, `aiKindOf`; none that only the
  thinking thread runs), the line test (`lineThrough`), `actorPlaceBox`,
  the sight test of the world's draw (`ballVisible`) and the camera's
  matrix, and moved out the world's draw list and the frame's draw
  (`WorldDrawEmit.arm.cpp`, about 30 us a frame by the profiler's count) and
  `ModelDraw::posed`: 23% of the misses, and in melonDS c1a3a's DS frame
  from 20.8 to 20.0 ms, c3a1's DSi frame from 8.1 to 7.9. A second round had
  no room and too little to gain (some 70 us a frame), and the rounds were
  stopped there. On 2026-11-20, with 16 bytes left, `aiLook` went back out
  (460 bytes): of what is in ITCM it was the least missed for its size by
  the first round's count (375 misses a byte, about 11 us a frame), to make
  room before the next hot code, not in the middle of it. `tools/arm9-report.sh` keeps a list of what must be in
  ITCM (the traces, the hull check, the posing, a walk's step, the world's
  walk, a model's draw): those were chosen by frame time on the console.
  The models' draw and a walk's tick left it in round three (below), on the
  console's frame times. The library's 32-bit divide goes in only if room is left:
  in the cache it is 2 to 4 times quicker than the divider (`tools/hwtest/
  divmath/`), so it is never to be moved to the hardware, and it is under 1%
  of the misses.
  Code swapped into an ITCM region by the part of the frame (the game's side,
  then the drawing's) was weighed on 2026-11-21 and not built: the profiling
  melonDS counts misses by the profiler's sections (a measuring build with
  `HLDS_ICACHE_PHASES` says which part it is in; `icache_rank.py --by-phase`
  models a resident core and a swapped region against one fixed set), and
  the console says what a miss and a copy cost (`tools/hwtest/itcmswap/`, on
  a DSi: a miss 88.8 cycles of 134 MHz, 0.66 us; a copy into ITCM 3.2 a byte,
  main RAM's speed). The parts share little of their best code (a tenth at
  most), but a region copied in twice a frame costs more than it keeps in
  every scene tried (c1a3a, c3a1, c1a0, c2a5f): from 0.13 ms a frame worse
  at 4 KB to 0.6 ms at 16 KB.
  The same counts, the profiler's own code left out, have today's fixed set
  keeping 15 to 27% of a scene's misses. Filled best first from three of the
  four scenes and held to the fourth, the same budget keeps 7 points more:
  0.35 ms a frame on c1a3a's DS, 0.24 on c2a5f, 0.21 on c1a0, 0.16 on c3a1's
  DSi (a DS's miss taken to cost the same time as the DSi's). A third round
  of the fixed set, not a swapped region, is where the room is.
  Round three (2026-11-26) counted again without the profiler: those counts
  had come from a measuring build that also profiled, whose timers, sampler
  and bookkeeping ran every frame and pushed the game's code out of the
  cache. A measuring build without `HLDS_PROFILE` has none of it: it only
  marks each frame for the count (one write to the profiling melonDS's
  register), and a debug start leaves the readout off in it. On those clean
  counts the layout of before kept 19.9% of the four scenes' misses. Filled
  with the required list as it was, the budget kept 21.3% -- about even, and
  512 bytes kept free for the next hot code; with the models' draw and a
  walk's tick out as well, 27.1%, 0.10 to 0.21 ms a frame by the profiler's
  model with each scene held out. The models' draw runs while NDMA feeds the
  geometry FIFO from main memory on a DSi, which the profiling melonDS does
  not model, so the console decided: of two measuring ROMs, the one without
  them was clearly the better on the owner's consoles, and is the layout
  since. What came in: the camera's
  update, its planes and its matrix, the movers near a trace, the monsters'
  thinking and their looking (`aiMonsterThink`, `aiLook`,
  `aiAnimEventsAhead`), a target's box, the textures' and sprites' look-ups,
  the screen's fade, the clocks the frame reads, and the work of the
  vertical blank's interrupt; what went out: the models' draw, a walk's tick,
  the box traces and `aiTargetOf`.
  An ITCM run as a heap was weighed on 2026-12-05 and not built: all but the
  fixed core's 3.6 KB as slots of fixed sizes, code copied in when a sampler
  (timer interrupts, the console having no miss counter) found it busy and
  let go when it went quiet. The profiling melonDS writes its counts every
  k frames with `HLDS_ICACHE_FRAMES=k`, and `tools/icache_dyn.py` plays the
  heap against them, choosing only from what came before. The copies cost
  next to nothing (about 3 us a frame); the choosing is what fails. A sampler
  sees time, and the code that takes the time is the loops that stay in the
  cache, which ITCM helps least: over four scenes the heap kept -0.06 to
  +0.15 ms a frame more than the fixed set then in use, where the same budget
  filled once from the other scenes' misses kept +0.11 to +0.30. Even told
  each function's misses, the heap only drew level with that fixed set.
  Round four (2026-12-05) counted six scenes, Blue Shift's ba_elevator and
  Opposing Force's of1a1 among them (`scenes.sh` takes those games' ROMs,
  and `icache_rank.py --elfs` reads each scene with its own game's
  measuring build), and let the libraries' code compete: `tools/
  itcm_libs.py` copies libnds, NEA and libgcc at build time with the chosen
  functions' sections renamed for ITCM, and the build links those copies
  first (not in a measuring build, nor in the child, whose ITCM has no
  room). With the required list kept, the fill keeps 26.0% of the six
  scenes' misses where the layout of before kept 22.1%: 0.03 to 0.14 ms a
  frame by the model, each scene held out. With the list freed as well it
  keeps 30.5%, but of three measuring ROMs (the layout of before, and the
  fill with and without the list) the one that kept the list did best on
  the owner's console, and is the layout since. What came in: the sine
  table's look-ups, the keys, the threads' switch, the FIFO's interrupt,
  NEA's polygon formats and its frame's work, libgcc's divides, a body
  part's choice, the wait for the screen and the effects' count of pieces
  near; what went out: `aiLook`, `targetBox`, `fxTimesMs32`, the heap's
  room check, a sprite's look-up, the rumble's edge and the models' light.
  The child keeps the first three in its own ITCM (`HL_WARM_HOST`): its
  ITCM has the room, and costs it no main memory.
  `HL_HOT` (shared code) and `HL_ITCM` put a function there; a file named
  `.itcm` is there whole. `HL_ARM` builds one function of a Thumb file as ARM
  (the effects, the head-up display and the other things drawn every frame
  had been Thumb, each product a call). The build's budget is 32,384 bytes
  of the 32 KB (`ITCM_BUDGET`), 384 kept for libnds to grow; what is left is
  libnds's ITCM heap (`itcm_malloc`), which nothing uses: all that is in
  ITCM is placed there when the program is linked, where calls are direct
  and the budget is checked by the build. The fast *data* memory (DTCM)
  keeps 4 KB at its top for its own data and heap (`dtcm_malloc`,
  `DTCM_DATA_SIZE` in `build.py`) -- libnds's thread scheduler and its FIFO
  and sleep threads' stacks, about 2 KB --; over it, the 512 bytes every
  interrupt handler runs on (`IRQ_STACK_ARM9`, 104 bytes deep at most); the
  stack has the 10.9 KB under them. The guard's pattern is DTCM's first
  words, where the stack ends.
  Nothing takes from DTCM's heap: DTCM is the stack's.
  On a DSi, 64 KB more of hot code runs from NWRAM, slots B1-B2, beside
  ITCM. There a cache miss costs 37 cycles against main memory's 89
  (tools/hwtest/nwcode). The build picks ARM functions from
  `tools/nwcode.list` (ranked by misses a byte, like ITCM's), and
  `tools/nwcode.py` links copies of them for B1 into `nwcode.bin`, with a
  table of the calls to aim at them. At boot (source/platform/NwCode.cpp)
  the copies go into NWRAM, those calls are aimed at them, and each moved
  function's main copy starts with a jump to its NWRAM copy, for Thumb
  callers, families and pointers. A function's address stays its main one,
  so the crash screen and the sampler name NWRAM code by its main address.
  The file is checked against the program and refused if it doesn't
  match, and a DS, or a DSi whose loader lent NWRAM elsewhere, runs the
  main copies. On the owner's DSi, in c1a0b standing still, the frame took
  13.49 ms against 13.90 without it (-3%, a quarter fewer slow passes).
  `HLDS_NWCODE_OFF=1` builds without it, for an A/B. `HLDS_NWCODE_KB=128`
  fills B1-B4 instead: there the second 64 KB (18 big functions) saved
  0.05 ms more, inside the spread from block to block, so it stays out.
- traceShot and pointContents are in ITCM (`HL_HOT`), chosen by the
  console's own sampler: from 3.3-4.1% of a DS's time at c1a3a to about 2%.
- A trace no longer asks every brush of the map whether the move comes near
  it. A map has some hundreds, each a hundred bytes of record: now there is
  a table of twelve bytes a brush, read first (`MoverReach`). At the fight
  in c1a2 that took a quarter off the logic's time.
- Nor does it read that whole table: the brushes are set out in groups of
  eight that lie near each other (by their middles, in Morton order, when a
  map is set up), each group with the reach of all its brushes, kept up as
  one moves (`moverReachSet`). A trace asks the groups, then only the
  brushes of those it may touch, in their own order: of two brushes a
  trace meets at once, the same one is said as before. At the fight in
  c1a3a (149 brushes) that took 0.7 ms off a frame of 21.
- `tools/arm9-report.sh` says what the built program is made of: what is in
  the fast memory byte by byte, which of the game's functions still call the
  library's arithmetic, which are Thumb; `--check` fails if one of the
  frame's inner loops has come out of fast memory or calls a routine for a
  multiply. `./make.sh` prints its first line.
- On a DSi the speakers' rate (32.7 or 47.6 kHz) and their share between
  the console's sound and the DSP are asked of libnds
  (`Arm7Audio::setDsiRate`, `setDsiRatio`), both sent every time:
  `soundEnable()` puts them back behind the game's back.
- Soldiers (`shared/HlGrunt.hpp`): the game's human grunt by its rules and
  its numbers. Cooked with the head, gun and skin of what the map has him
  carry (MP5, shotgun, hand grenades, the launcher). He sees what is in
  front of him within 2048 units, and turns to a shot or a blast; fires
  bursts of three rounds a tenth of a second apart, four bursts running
  (a shotgun: a shell of five pellets), standing or crouched, and never
  with one of his own in the line; reloads when the clip is out, behind
  cover if there is any; kicks whoever is within reach; throws a grenade in
  the game's arc, or launches one at where the player will be -- never from
  within 256 units, never onto his own, never twice in six seconds, and
  first of all when the player is out of sight; runs from a grenade that
  lands by him; takes cover nine times in ten when he is hurt, and limps
  under twenty health. His helmet takes twenty off a round, a round in the
  head counts three times, and he dies as he was hit.
  Squads are the game's: by the map's names where it names them and flags
  a leader, else whoever of his kind a soldier can see within 1024 units
  when the map starts. The whole squad learns of the player at once; the
  leader calls it, waves the others on the first time, and opens fire while
  they make for cover; two of a squad fire at once and two may have a
  grenade in hand; the rest hide, or go in for a line of fire. Cover is the
  nearest place the player has no line to: a few steps to one side, or one
  of the map's path nodes. They talk -- the game's own lines for a grenade,
  the alert, cover, a charge, a taunt, and the questions and answers of
  soldiers with nothing to do -- off the card, one line at a time.
  Monstermakers make them, scripts move them, and what a map has one set
  off when he sees the player, is hurt or dies is set off.
- Tripmines: armed two and a half seconds after the map starts (one, where
  the map says), a beam to the first thing in its way; the mine goes off
  when the beam gets shorter or longer by anything -- the player, a
  monster, a door -- or when it is shot or caught in a blast: 150, to 375
  units, so that one sets off the next.
- The MP5 and the .357, found where the game leaves them. The MP5 fires ten
  rounds a second from a clip of fifty (9 mm, which it shares with the
  pistol), and **R** launches a grenade that goes off at what it touches;
  the .357 is six rounds of forty.
- The guns and the hand grenade behave as the game's do, from its own
  weapon source (`helpSrc/`) and its view models: **L** is the trigger and
  **R** the game's second one. The pistol fires every 0.3 s, and every
  0.2 s and ten times as wild on R; its last round and its two reloads
  (with a round still in it, and without) have the hand's own clips. The
  shotgun is pumped half a second after it fires, which is when the spent
  case comes out; R fires both barrels (two shells, twelve pellets, a
  second and a half); it is loaded a shell at a time, half a second each,
  and the trigger breaks that off. The MP5 and the .357 have each their
  two shots at the game's pitches. A hand grenade has its pin pulled by
  the trigger and is thrown when the trigger is let go -- harder the
  higher it is aimed, with one of three throws -- and goes off three
  seconds after the PIN, in the hand if it is still there. Every gun but
  the pistol only clicks under water; an empty one clicks once for a pull
  of the trigger. Rounds go off line by the game's cone (most of them near
  the middle), not anywhere in a square. Left alone, the hand does what
  the game's does, by its odds. A reload's sounds are in the hand's own
  animation, as the game has them -- the magazine out, and in -- and are
  played from there. All of it is in `shared/HlMonsters.hpp`
  (`weaponsTick`), run by the host tests. Reloading is the touch screen's
  RELOAD, a touch on the weapon in hand, or pulling the trigger on an
  empty gun; R reloads only the .357, which has no second trigger.
- What is taken far past dead comes apart: into the game's own pieces (the
  skull and four more for a person, four for an alien), which fly, tumble,
  bounce, lie, and are gone after a while. A body caught in a blast does
  too. What the maps throw out (`env_shooter`) is the model the map names.
- The big turret's eye glows red at each ping, where the model has it.
- Beams whose ends are things that move follow them (the lasers on the
  trains of c1a1, the cascade's); a beam with one end left to chance
  strikes somewhere new each time, as far as the world lets it; one with
  several targets of a name picks among them; rings are rings.
- Everything see-through -- glass, sprites, beams, effects -- is drawn in
  one order, far to near, and what the effects cost is counted against the
  polygon budget with the rest.
- Sound in layers, played by the game's own ARM7 program (`arm7/source`,
  in place of BlocksDS's default with maxmod; it keeps the rest of what that
  did: input, wifi for Download Play, the DSi's card, the clock). The ARM9
  (`source/audio/Arm7Audio`) puts commands -- play this clip, change, stop,
  the music's ring -- into one block of shared memory
  (`shared/HlAudioLink.hpp`); the ARM7 takes them every 2 ms block, plays
  each sound on a free hardware channel straight out of the map's cooked
  sounds in memory (the hardware decodes the ADPCM, loops included), and
  says when each has ended, by the token it was given: a voice is free the
  moment its sound is over, and a spoken line's next word is queued behind
  the word being said, on its channel, to begin in the same 2 ms block
  that word ends (no gap between words; a word the line cuts short is
  still cut by its time). 66 KB of code and 19 KB of data on the ARM7,
  against 110 KB for the default with maxmod; the ARM9 links no maxmod
  either. Every sound is of
  a layer -- the player's own, the world's, the voice, the loops of a
  place, the menu -- and each layer has its share of the fourteen voices
  the hardware really has beside the music (3, 4, 2, 4, 1), which no other
  layer can take from it; over its share a layer has only what is free,
  and gives it back, the quietest first, to whoever is short
  (`shared/HlMixer.hpp`). If the hardware refuses a sound anyway, what
  matters least gives its channel up and the sound is asked for again:
  nothing is counted as played that was not. So a far headcrab does not
  cut off the player's gun.
  **Two people may speak at once**: a line cuts in only on the same
  speaker's last (the same place -- or no place, which is the voice heard
  everywhere), and the next word of a line is read from the card while the
  one before it is said. A scripted line comes from where its speaker
  stands. What has a place goes on being placed as the view moves and
  turns. Sounds are played at the **pitch** the map asks for; up to eight
  looping ambiences run at once where voices are free; what moves (a lift,
  a train, a door, a fan) is heard for as long as it moves, if its sound is
  one that goes round, and a sound whose file has no loop point is played
  once, as the game plays it. Buttons have the whole of the game's list of
  sounds, and a door or button that will not work answers with its locked
  sound and line -- and, the day it works for them, with its unlocked
  one. A line is said word by word as the game's sentences.txt marks it:
  each word at its own pitch and loudness, cut short where it says, with
  the pauses of its commas and full stops. A voice that gives way to
  another sound is faded over a few frames, not cut (a hardware channel
  is kept back for that: thirteen voices and one on its way out). The
  player is heard on ladders, in water and landing, and a step sounds of
  what it lands on -- metal, dirt, a vent, a grate, tiles -- by the game's
  own list of what its textures are made of (`sound/materials.txt`): the
  converter marks each texture, and the console finds the floor under the
  feet once a step (`shared/HlMaterial.hpp`). What the models themselves
  sound like as they move -- a footstep in a walk, a keypad in a scene --
  is in their animations, and is played from where they are, at full
  volume and heard only near, as the game's ATTN_IDLE has it. A body
  hitting the floor is in them too (the game's events 2001 and 2002):
  bodydrop3 or 4, the heavy one at pitch 90, only if there is floor under
  it. A fall that kills, and a snark's burst, add the game's bodysplat.
  **In the pause menu everything stops where it is, music included, and
  goes on from there** (a DS's channel cannot be stopped and continued: it
  is slowed to the slowest the hardware has and silenced, which costs a
  sound a quarter of a second for ten of menu); the menu's clicks are
  heard meanwhile. The music is the track's stereo file (`.hsd`, 23.8 kHz
  IMA, on a DS and a DSi alike: the converter writes nothing else), its
  blocks put into a ring by the ARM9 as they are
  read off the card, decoded on the ARM7 and drawn out to the output rate
  (`shared/HlStereoMusic.hpp`), as loud as the music slider says. A block
  the card fails to give is tried again at the next frames, five times, the
  file opened again (FatFs keeps an error on the file it met it in), while
  the ring plays on: only the file's end is the track's.
  On a DSi whose card is not the ARM9's to read, the ring is a long one
  (5.5 seconds: a save takes a DSpico some four to write, and any read
  meanwhile may wait for it), filled whole as a map's load ends and then 8 KB
  at a time, on the card's sectors (`shared/HlMusicFill.hpp`: a block begins
  on none, and read by itself is two of the card's reads). A thread reads
  them, the loader (`source/data/CardLoader.cpp`), level with the think
  worker: the frame asks, and some frames later tells the ARM7 of the blocks
  that came. The two talk by slots' numbers in two of libnds's message
  queues (`shared/HlLoadSlots.hpp`). The frame opens and closes the file, and
  leaves it alone while a read of it is out: a track stopped then is closed
  once the read is over, and the next one begins after. The loader is waited
  for before a map's own reads, the console's sleep and the way out. While a
  save is written the card is left alone, but with a second left to play; and
  a line's next word is not read ahead while another thread is in the card.
  Where the ARM9 reads the card itself (a DSpico in a DSi), only the title's
  track has the long ring, read in the frame: a lobby plays it while files
  are sent, read and written. Whatever a lobby reads whole, for its checksum
  (the match's map, the files for the guests), it reads one piece of a frame:
  the DSi's SD takes some 1.7 ms to answer the shortest read, and some cards
  far longer. The ARM7 goes on with the sound meanwhile, which takes our
  patch to libnds (`docker/blocksds-libnds-sdmmc-wait.patch`): its driver
  halted the processor until the card answered, and the music broke up on
  each read longer than the pipeline is ahead. In a map a card the ARM9
  reads keeps the short ring, since 8 KB is much for one frame.
  A DS has the short one alone, and its lobby is silent; so is one whose
  players may talk, for the microphones.
- The pipeline (`arm7/source/Pipeline.arm.cpp`): the console's own mixer
  adds up the sounds' channels; its left and right are captured into rings
  in the ARM7's memory, and every 64 samples what was captured, with the
  music added, is written 7.8 ms ahead into the rings channels 1 and 3 play
  -- which the speakers take directly and the mixer, so the capture, does
  not hear: what is added is never captured again (tools/hwtest/routing
  measured it on a DS and a DSi). The room's effect is put on what was
  captured there (`shared/HlRoomDsp.hpp`): the game's 29 rooms
  (`shared/HlRoomPresets.hpp`, its own table of numbers), the lowpass under
  water and the left side's lateness at the output rate, the reverb and the
  echo at about 11 kHz; a room changed fades out and in. Its levels and
  filters are measured on the game itself (`tools/ref/rooms.sh` records
  each room, `roomfit.py` measures it, `roomrender` puts our model through
  the same): the lines give out what they take in, so the sound itself is
  louder in a room (x1.25 with an echo, x1.34 with a reverb), and the
  preset's wandering loudness (weirdo 1) the game does not do. The room is the nearest env_sound the
  player is within, looked at four times a second (under water, 14); the
  music is added after it, as in the game; then the sound is laid out for
  the console's speakers (a little narrower), headphones, or one channel
  (SOUND: Room effects, Output). About a fifth of the ARM7's time. On a
  DSi, Quality: high makes all of it at 47,605 Hz, the rate its speakers
  are fed at (standard: 32,728, and the speakers fed at 32.73 kHz). While a
  save is written the pipeline steps aside (the plain mixer): on a DSi the
  ARM7 does the card's writing and is held up by it; and held up longer
  than the rings are ahead for any other reason, the pipeline empties them
  and goes on from where the channels are -- silence, not the rings played
  round again.
  With the DSi's DSP option on, the DSP has the capture, and the pipeline
  is off.
- The pause menu: RESUME, QUICK SAVE, SAVE GAME, LOAD GAME, NEW GAME (asks
  first), OPTIONS, ACHIEVEMENTS, COMMAND. Buttons act when the stylus is
  lifted from them. The command line has a keyboard of the port's own.
  COMMAND is on the pause page of a mission of Decay's played alone too:
  there `map` and `restart` begin a mission as the list of them does, `load`
  goes back to its last checkpoint, and `save` does nothing (`missionCommand`,
  `source/main.cpp`). Its cheats last from one mission to the next; flying
  (`noclip`), no checkpoint is made and the other woman cannot be taken; and a
  mission won with Cheats on opens the next but is given no grade.
- OPTIONS, the saves and the achievements are **sheets** (`Menu::sheetFrame`,
  `source/ui/Menu.cpp`): a page at a time between < > (OPTIONS: SOUND,
  GRAPHICS, CONTROLS, TOUCH AIM, BUTTONS, OTHER), its rows to touch in a
  list that is slid aside for the next page (or L/R) and dragged up and
  down when it is longer than the room, a box that reads out the row
  touched (what a setting does; a save's chapter, map, health, date and
  play time), and buttons along the bottom that ask "...? YES NO" there.
  - A setting's row changes it when touched (left and right on the pad
    too); a slider follows the stylus on its track. BUTTONS: touch an
    action, then press its button. RESET puts the page shown back as it
    was at first (`Settings::reset`).
  - The saves, newest first: NEW SAVE at the top when saving (none past
    99), a save touched twice (or SAVE, LOAD) to use it -- one put in
    another's place, or loaded in the middle of a game, asks first --
    and DELETE for the player's own.
- The touch screen is laid out as the DS's better first-person games lay
  theirs out (Dementium II is the model), in the suit's amber on dark: a
  bar along the top with MENU, USE in the middle and RELOAD (faint when
  there is nothing to reload; health and the suit's charge are on the top
  screen and not said twice); a framed aim pad; JUMP, the lamp and DUCK in a column beside it; and along the
  bottom a slot for each weapon, always in the same place, with the
  game's own picture of it (cooked from your `sprites/320hud1.spr`), the
  one in hand lit with its rounds under it. A touch on a slot slides up
  the list of that slot's weapons over the pad, as the game's numbered
  menu lists them (`shared/HlWeaponList.hpp`): each its picture and name,
  the one in hand lit, one with nothing to fire grey; a weapon in it
  touched -- or the slot pressed and the stylus slid up onto one and
  lifted -- is taken; a touch elsewhere, the slot again or three seconds
  of nothing puts it away. A slot with one weapon takes it at once. It
  rises out of the pad's bottom edge and stays inside its frame, clear of
  its cut corners, so the pad's own drawing covers everything it leaves; it
  is dropped when the menu opens or a map loads. As it slides, the pad and
  it are drawn off the screen and put on it in the next vertical blank
  (`BottomScreen::present`): never seen half drawn. The top screen's
  display is drawn the same way (`HudDraw::present`), so numbers that
  change (health at a charger) do not flicker. It sounds as the game's menu does
  (`cl_dll/ammo.cpp`): wpn_hudon up, wpn_moveselect from one weapon to
  the next, wpn_select for the one taken (the player's own choice only --
  not when the game puts a spent weapon away), wpn_hudoff away with
  nothing taken. USE says whether it found something: wpn_select, or
  wpn_denyselect, at 0.4 as the game has them.
  DUCK on the screen is held to crouch and can be slid off onto the pad
  to look about still crouched (lifted, the player stands); with the
  crouch a toggle it is tapped once to crouch and once to stand, which
  leaves the stylus free to aim and to touch USE. WALK (the game's +speed,
  three tenths of the speed) works the same way, and can take the jump
  button's place, since two taps jump anyway. As in the game a walk is quiet,
  not silent: footsteps go by time and speed, measured against the real game
  (a run 0.5 each 300 ms, a walk 0.2 each 400 ms, crouched 0.35 of that each
  100 ms later). One table (`shared/HlTouchLayout.hpp`) says where everything
  is, to the code that draws and the code that tests a touch alike. For
  a stylus in the left hand, "Buttons: left" in the options mirrors it.
- **What was just taken** is listed up the right of the top screen, over the
  ammunition, as the game's pickup history has it (`shared/HlPickups.hpp`):
  a line for each kind of ammunition with how much, each new weapon (red
  with nothing to fire), and each medkit, battery and long jump module. A
  line stays five seconds and fades over its last three. There are four at
  most, where the game's own screen has room for more; the fifth goes over
  the first. What came with a new gun has its line first, then the gun.
  - It only reads the game: each frame what the player carries is compared
    with the frame before, and `ActorWorld::got` says which item was taken
    (`kGotPictures`, which nothing but the display looks at). A map just
    come to, a save read, a death and Decay's SWITCH start the comparing
    over, so nothing is listed that was not taken.
  - The pictures are cooked from the game's 640 set (`ui/pickups.htx`), and
    drawn with the 640 display only. A card without the file still lists
    the ammunition, whose pictures the display has anyway.
  - The display's pictures are kept in RAM at four bits a texel. The marks
    of the kinds of hurt share four places in the sprite sheet, so four of
    them at most are seen at once.
- **Decay's stance**: under the lamp, whether the player stands, runs,
  crouches or jumps (`HudStance`), with the suit only. It is drawn at 16
  pixels, a little larger than the game's, which could not be read.
- The weapon in hand is never cut by a wall: the game gives it a depth
  range of its own, which the DS cannot; so it is drawn a quarter of its
  size about the eye -- the same picture, a quarter as near, in front of
  any wall the player can stand against -- through a projection whose near
  plane is a quarter as near too (`ModelDraw::drawHeld`).
- Light that changes. The world's light is baked into its vertices, but
  not all of the game's light is steady: lights a switch turns on and off
  (its "styles" 32 and up) and lights that flicker, pulse or strobe (1 to
  12, the game's own ten-a-second patterns). Where such light reaches a
  face, the converter gives every vertex of it a colour word of its own
  and records what the vertex is without that light and what each style
  adds (`LightPatch`); the console works those words out again, in the
  level's own geometry stream, whenever a style's strength changes
  (`shared/HlLightStyle.hpp`). A vertex carries both from the start
  (`PointLight`), and faces are joined, cut and made into strips by each
  part of their light: a room that is black until its lamps are switched
  on would otherwise be made of the largest faces there are, and lit in
  wedges once they are. A named `light` is a thing the map's
  switches can use. (People standing in such light are not relit by it.)
- More of the game's machinery: a `func_train` keeps the angles it is
  given (the tram's door at the station is a quarter turn round from how
  it was built); `func_plat` and `func_platrot` (the round lift down to
  the test chamber travels and turns, and whoever rides it turns with
  it); lifts and trains have their going and stopping sounds;
  `func_pendulum`; a named `infodecal` leaves its mark when triggered
  (the microwave's last act); `env_beverage` (a can, and a point of
  health, while the machine has any); `env_funnel`.
- The picture is the player's to tune: OPTIONS > GRAPHICS in the pause
  menu (`shared/HlFog.hpp` has what each choice stands for).
  - **Fog**: *off* (none at all: where a view is cut, its edge shows),
    *when needed* (only while a view too heavy to draw
    is being cut short -- what the fog was always for; in a heavy map,
    one whose worst view is over a pass's budget, it is always on,
    for most of its views are cut) or *always* (a steady distance fog).
  - **Strength** is how solid it gets at its far end; it used to be
    solid black right up to the cut, a wall: it now comes on along a
    curve and stops at seven tenths unless asked for more.
  - **Distance** is where an always-fog is whole (768 to 6144
    units) and how close to the cut the other kind is allowed to sit.
  - **Colour**: black, grey, blue, brown or green -- the empty distance
    behind everything takes the same colour, so a cut does not show as
    an edge.
  - **Model detail** (low / normal / high / full): how far off people and
    monsters step down to their coarser meshes -- half, as cooked for,
    or twice the distance. *Full*: never; every model at its finest (the
    game's own mesh too, not kept for the nearest), the frame's pressure
    makes none coarser, the weapon in hand stays whole, and when the
    models are over their share they take the world's far end first --
    as far as the close zone lets them -- and go coarser only after that
    (`kPlanFinest`).
    What the close zone needs (the walls within 512 units of the eye) is
    never the models' to take, whatever this is set to, nor is the room for
    what lies there to be picked up. It is known from the pass before
    (`WorldDraw::nearNeed`), so the walk through the world counts the walls
    it has no room for too, up to 48 in a row. It once stopped at the first:
    a room squeezed out by four soldiers was then found to need nothing, and
    stayed away for as long as they stood there.
  - **World detail** (low / normal / high / full): how readily small far
    surfaces are left out when a frame is heavy -- sooner, as before, or
    never (then the view is cut shorter instead). *Full*: never, and the
    world comes before the models' growth into it: people and enemies over
    their share are all made as coarse as they go before they take any of
    the world's far end, and are left out only after that
    (`kPlanWorldFirst`). With both full, the models win.
  - **Models at once**: 4 to 12, or what the machine is good for (8 on a
    DS, 12 on a DSi).
    Who those are is decided by what they are before how near they are
    (`shared/HlDrawPlan.hpp`): an enemy alive and in view is always drawn,
    limit or no limit, and so are the people of the place; what gives way
    for them is, in order, bodies and furniture, things to pick up, the far
    enemies' detail, the detail of the weapon in hand, and at the last up
    to 300 polygons of the world's far end. When that has had to happen
    the frame's stains, pieces and gibs are cut back as well. Under
    pressure each of the people goes a level coarser first, close or
    nearest too (not while talking), and none is left out while any can
    be made coarser; one drawn keeps its place against a person new in
    view, as a body does, but never against an enemy -- a view turned past
    a crowd does not swap who is drawn pass by pass. (A DS map cooked
    lean has its models at one level: there, nothing to step down to.)
    And "in
    view" follows the shape of the thing: a barnacle is in view by any
    part of its tongue, not only by its mouth on the ceiling -- under a
    high ceiling it used not to be drawn at all unless looked up at. The
    debug overlay says when anything in view was left out, by kind
    (`cut A0 B0 C1 D3`: A, enemies, is never to be anything but 0).
  - **Favour** (balanced / people / weapon): who keeps their detail when
    the models have no room for all of it. *Balanced* is the order above:
    the weapon in hand gives way first when someone is close to the eye,
    after the far ones' detail otherwise. *People*, the default: the weapon
    in hand is made coarser before anyone, close or not. (A card's settings
    already written keep their choice.) *Weapon*: it is
    never made coarser for want of room, and the people and enemies pay
    for it (coarser, then the people left out, then the enemies hidden
    behind walls).
  - **Decals/debris** (reduced / high / full): how many marks on the walls,
    gibs and shells are kept. *Reduced*: half the marks' room and
    the gibs' and shells' allowances. *High*, the default:
    as they always were. *Full*: a third more of each on a DSi (64 marks),
    and they never give way -- not for the people and enemies, nor on the
    ladder of what goes before the world's far end (see "What gives way
    first"): the world is cut first.
  - **Draw distance**: far (8192 units), the default for a new card (a
    card's settings already written keep theirs), medium (3072), near
    (1536) or *auto*. Auto starts each map as far as the map is seen; three
    passes cut on end that the ladder of what gives way first could not
    take, or the hardware's overflow, bring it in to an eighth past where
    the view was cut (never nearer than 1024); after a while with room to
    spare it goes out an eighth, waiting twice as long each time it has to
    come straight back in (`autoDistanceStep`, `WorldDraw::stepAutoDistance`).
    The far plane culls what is past it, so the walk stops sooner, and the
    edge stays put: under fog when there is fog, shown when it is off. The
    debug overlay's `d` is where it is now (0: not auto).
  - **DSi light** (a DSi's alone): the light on the walls drawn finer.
  - **Water** (still / ripple): the liquids still, swaying as they always
    did, or rippling as the game's. Until chosen, as the console is good
    for: a DSi's ripples, a DS's is still (its heap). Each console has its
    own in a match; a DS sent the game has no ripples (DSi only).
  The hardware's fog is 32 steps of density over a band of fixed widths:
  a light or near fog shows its steps.
- Textures that change, the game's four kinds:
  - **Cycling** (`+0name` .. `+9name`): screens and panels that play
    their pictures ten a second. The level lists a cycle's pictures one
    after another, all cooked at one size, and surfaces name the first;
    which is bound is the console's to say (`TextureCache::shown`). The
    geometry carries no texture choice of its own, so it costs nothing to
    draw -- only the pictures' video memory, which the budget counts.
  - **Switched** (`+0name` / `+Aname`): the other face of a brush -- a
    light fixture switched off, a button pressed in, a health or suit
    charger with nothing left -- shown by what the thing is doing
    (`BrushState::frame`, worked out each tick). It is cooked at the size
    of the first face: the surface has one set of coordinates for both.
  - **Sliding**: a `func_conveyor` carries whoever stands on it at its
    speed, runs the other way when used, and its `scroll` texture slides
    with it through the texture matrix. (The same texture on a plain wall
    stays still, as in the game.)
  - **Varied** (`-0name` .. `-9name`): each face wears one of the
    texture's variants, by where the face is, so big floors and walls do
    not visibly repeat. Decided by the converter; at run time they are
    ordinary textures. It costs about a hundredth more surfaces and some
    texture memory; `--plain-tiles` cooks without it. The choice is not
    the game's own (that comes from the C library's random numbers): the
    same idea, another scatter.
- What a shot, a blow and a fall do, as in the game:
  - **Marks on walls**, by the game's own rules (its HLSDK's and its
    engine's; checked against the game with `tools/ref/diag.sh dec_*`):
    - a bullet's hole, and a blow's (the crowbar's, a claw's), is one of
      the game's five holes, 16 units across (DecalGunshot); the MP5 marks
      every other round (the game's tracers leave none); each shotgun
      pellet its own; what a wall is made of changes the sound and the
      sparks, never the picture. Glass that breaks takes one of its three
      cracks, 48 units, from every hit; glass that never breaks, and a
      see-through brush, the small mark of a round that stayed (bproof);
    - blood as the game's TraceBleed: a wound of under 10 throws one line
      of blood on along the shot, under 25 two, else four, each up to 172
      units and a tenth, a fifth or three tenths off the shot's way; where
      one meets a wall or a floor, one of six stains (red for people, the
      barnacle and the player, yellow for the aliens, none for machines),
      48 units across (64 for the fifth; an alien's 48 to 16). The damage
      is after the hit's own multiplier (a round in the head, three
      times). The game puts no blood on the floor under one that dies; a
      piece of someone that bounces leaves a stain under it while it is
      still in the air;
    - a blast's scorch is one of the game's two, 96 units, from 8 over it
      to 40 under (a grenade that flew: where it hit);
    - each lies on its wall's texture as the engine lays a decal: its
      right the texture's s, its rows down the texture's t (worked out
      from the surface's own texture coordinates when the mark's shape is
      made: `MarkAxis.cpp`), at its hit point, on the wall's plane;
    - in the game's colour (each picture's palette's last), from each
      map's own sheet: the pictures a fight there can leave, then the
      game's and the map's own its infodecals name, 256 by 64 or 128 (a
      texture's sides are powers of two)
      (`planMarkSheet`; the cook says how large each map's is and what it
      took off the '{' textures' and sprites' share of bank D). A map's own
      picture the sheet has no room for is drawn as the nearest of the
      game's. Signs (numbers, arrows, letters) are the map's sprites, as
      before. Which of a family's pictures, and where blood flies, come
      from `lookRoll`: the monsters' chances are drawn exactly as often as
      before, so nothing else in the game changes with the marks.

    Kept as they are, for memory, where the game does otherwise:
    - 32 places on a DS and 64 on a DSi (the engine has 4096, 300 in a
      match);
    - a hole goes after twenty seconds and the rest after forty (twice
      that on a DSi), each fading over its last three (the game's stay);
    - when there is no room, what gives way is what is least worth
      keeping -- a hole before blood, blood before a scorch or a crack,
      and the map's own marks never -- not the oldest, so that a burst of
      fire does not wipe the blood off the walls;
    - a new mark that covers more than three fifths of one of its family
      takes that one's place (the engine's: where six lie over it);
    - one that would hang past its wall's edge is made three quarters or
      half as large, or none, not cut to the faces under it;
    - no more are drawn in a pass than cover about three fifths of the
      screen on a DSi (a third on a DS), the nearest first.

    Longer lives would cost nothing in memory -- the places are fixed --
    but more marks on the walls at once, against the pass's share and the
    screen's, and more giving way. More places would: a mark is 36 bytes
    in the game's state (and in every save) and its shape 40 more; 32 more
    places, about 2.4 KB of main memory and 1.1 KB a save -- on a DS,
    against t0a0b's 8 KB to spare.
    Scientists and guards can be hurt and killed, and the scene that needed
    them goes without. The stains the map's makers left (its unnamed
    `infodecal`s) are on the walls near the player: the nearest sixteen on
    a DS (and eight signs more: a letter each) and thirty-two on a DSi
    within 640 units, each as large as its
    picture is in the game, each one itself -- two side by side are never
    made one. Each is drawn as one quad in its wall's plane with the
    hardware's "same depth" test, which is what that test is for -- but
    for one seen at a low angle (under 45 degrees to its wall), which that
    test eats in patches, the far ones whole: it is drawn nearer the eye
    instead, each corner along its own line of sight (the same pixels), by
    as much as the depth changes across two pixels there and 1/128 of the
    distance more, with the ordinary test. It then shows over what stands
    that close in front of its wall: 4 units at 20 degrees, as the test's
    own at 45 (tools/hwtest/markpull, on a DSi). Signs keep the test. One
    on a pane of glass or a grate is always drawn nearer: those are drawn
    after the marks, and glass leaves no depth for the test to find (the
    Hazard Course's BREAKABLE and UNBREAKABLE). One
    on a door or a pane goes with it. What the pass draws of them is
    counted as they are seen, a stain on the floor ahead as the sliver it
    is -- those that the room runs out for, and those far off, thinning out
    rather than going all at once. Dust flies off a wall that is hit, and now and then the
    round whines away.
  - **Fading** -- as in the game (SUB_StartFadeOut), the pieces of a body
    fade over their last two seconds, and so do the bodies the game fades:
    a monster a maker made, and one the map marks to (SF_MONSTER_FADECORPSE),
    over 3.6 seconds once it has fallen; then its place is free. A fading
    model is drawn see-through under a polygon ID of its own, its back
    faces left out.
  - **Breaking** -- what breaks throws the game's own models of pieces:
    its material's (woodgibs, glassgibs ...), or the one its "gibmodel"
    names, a random piece of it each, tumbling, glass see-through, heard
    landing as the game's are. Each comes from a spot of the box that is
    open (debris sunk into a wall or a ceiling throws only from what shows,
    as the game's client tries for it), and moves as a point, as the game's
    pieces do. The converter adds the models a map's breakables need: a
    DSi's, and a DS's too where the map's heap has room for them beside
    every sound it keeps (a DS with an Expansion Pak loads them where it
    has the room). Elsewhere it throws pieces *of itself*: small tumbling patches of the broken brush's own texture
    (glass see-through), as many and as heavy as its material says, which
    fall, lie and go. A sixth of the room for small things is kept for
    casings, so a big crate never hides the next shots'. Neither draws on
    the monsters' chances: a fight goes the same on a DS and a DSi.
    Each piece is
    one triangle; the solid ones are sent in runs that share everything
    (the plain ones in one, each texture's together) and only broken
    glass takes a turn among what is see-through. They are gone in a
    second or two (half as long again on a DSi), sooner once they lie,
    and the far ones are not drawn at all when a frame is heavy.
  - **Being hurt** -- the screen reddens (a red sheet, as the game does
    it), a mark on each side of its middle the blow came from, and the
    head is knocked back. Falls hurt by the game's rule (safe to 580
    units a second, fatal at 1024). Dying, the camera sinks to the floor
    and rolls over before the game goes back.
  - **The view** -- each weapon's own kick when it fires, the bob of a
    walk and the lean into a sidestep (the game's numbers; off unless
    "View bob" in the options turns them on), the dip of a landing, casings thrown
    from the pistol, the MP5 and the shotgun (`shared/HlView.hpp`) -- and
    from the soldiers' guns and the assassins' pistols, as the game's
    EjectBrass throws them. A casing is the game's own model of it
    (`models/shell.mdl`, `shotgunshell.mdl`), tumbling as it flies and lying
    as it rests, with its own ring for each kind; where a frame has no room
    for them (a sixth of the models' share, nothing under pressure) or a map
    has not got them, it is a small triangle in its colour instead. A
    grenade in flight is the game's model of it too: a hand grenade
    (`w_grenade.mdl`, the player's and the soldiers') spinning through its
    "toss" in the air and its "roll1" along the floor as fast as it rolls,
    and the launcher's (`grenade.mdl`, the MP5's and the soldiers') pointed
    along its flight and tumbling end over end.
- Two things that could hold the game for good are closed. A player
  stuck fast in something (nothing got them out but a few units' nudge)
  is, after half a second, put somewhere clear up to 128 units off. And
  dying goes back to the most recent save of any kind -- but three deaths on end, each
  within twenty seconds of going back, go back to the save made on
  coming into the map instead (a second save file), and failing that to
  the map's start: a save made a moment before certain death is no
  longer a loop with no way out.
- The game's writing over the picture: the HALF-LIFE title on the first
  map, the names of the introduction along the tram ride, each chapter's
  name as it begins. The converter reads the game's `titles.txt` (what
  each message says, where, in what colours, how it comes and goes) and
  cooks every `env_message` and the world's `chaptertitle` / `gametitle`
  into the level; the console writes them on sprites of the top screen,
  in front of the 3D picture and added to it as the game adds its own
  (`source/render/TopText.cpp`: video bank G, no texture memory, the same
  in all three rendering modes), faded or written out letter by letter as
  the file asks. Two messages at once, each in 64 rows, in the largest of
  the game's faces it fits whole (`shared/HlTopLayout.hpp`); one that
  needs more (Boot Camp's lessons, the endings' names) takes both slots,
  128 rows, in the game's small face, its lines closer if they must be.
  Only what that cannot hold goes in the console's letters, and the
  Hazard Course's lessons, as the game shows them.
- The suit's lamp, by the game's rules: it wants the suit; two minutes
  alight, twenty seconds to be full again; it starts at 99 of a hundred,
  lights with whatever is in it, and what is in it is kept from map to
  map and in a save. Its light is the game's too (CL_UpdateFlashlight and
  R_AddDynamicLights, as an open re-implementation of the engine has
  them): at the point the middle of the view meets (out to 2000 units),
  full strength to 500 units and fainter beyond, and ADDED to a wall's
  own light, before that is made into what is seen -- 80 units less how
  far the light is off the wall's plane at its middle, less again with
  every unit out, by a distance that is not round but an octagon's
  (max + min/2 of the offsets along the texture). The world's light is
  baked into its vertices and the DS cannot add one picture to another,
  so the lit part of each wall is drawn again, in its own texture, on a
  grid of the wall's plane: lines along the two world axes nearest it,
  every 16 units from the world's origin (32 on a DS, and coarser still
  while the pass is short of room: `HlYield.hpp`; twice as far apart on a
  texture stretched more than 1.125 times, whose light reaches farther),
  cut to the surface's own polygons -- a square of the grid wholly in one
  is sent whole, in strips; one a side crosses is cut to the side, and
  takes any of the surface's corners that lie in the middle of that side
  (where its mesh meets itself in a T: without it, a pixel's crack;
  a DS that was sent the game has no room for those off the grid's lines).
  Every
  surface on a plane has the same lines, so two side by side -- two
  textures, two faces of a floor, a door in its wall -- put the same
  points on the side between them. On the texture's own grid, as it was
  before, two neighbours whose textures lay differently put theirs apart,
  and the hardware left a dot of unlit wall at each (`lamp_audit`, on the
  sides two lit surfaces share: c1a0 had 7,796 such points, now 136, each
  a quarter unit off). Each point is given its colour from its polygon,
  its texture place from the surface's, and the light the game adds there
  -- by the game's rule, in the surface's own texels -- through the
  converter's own curve (`shared/HlLampGrid.hpp`, `WorldDraw::lampPass`).
  Each point is worked out once: a corner of the grid from the plane,
  where a side crosses a line from the side's two ends taken in one
  order, by one divide. A DSi keeps what it sent, surface by
  surface (12 KB of its own memory): a surface whose light has not moved
  -- the same point, as strong, on the same grid -- is sent again as it
  was, not made again, so a player standing still with the lamp on pays
  for the sending alone (in melonDS, c1a2: 9.7 ms a pass made, 0.8 ms
  sent again). So the wall is seen
  brighter and its texture as it is (measured beside the game with
  `tools/ref/measure.py --delta`: the game adds 42.6 a patch of picture
  where the light is, the port 42.1; the old way, which blended towards
  the wall's average colour, 20). The patch is solid, by the ordinary
  depth test, pulled toward the eye by as much as the depth changes
  across a pixel there and 8/4096 of the distance (`lampPull`; by scaling
  the view before the projection, `projectionPull`: moved vertex by
  vertex and rounded to quarter units, a patch close by and square on was
  half lost, P8): its wall
  is under it whichever of the two the hardware draws first (it draws the
  solid in an order of its own, by where they are on the screen), and
  what stands in front of the wall is not lit in the wall's texture. The
  "same depth" test, which it used before, cannot tell them apart: by W
  it passes 8 units either side of a wall, so a button's panel 4 units in
  front of its wall took the wall's light (`tools/hwtest/lamppatch`, P4
  and P5, the same on a DSi as in melonDS). What lies on a lit surface
  nearer than that pull (a sheet of paper on a table) takes its own
  light, pulled as much: the world's surfaces and the brushes' are lit
  in one order, the nearest to the light first, so the one on top comes
  straight after the one under it, not once the world has used the room
  (the lamp check, ba_canal1: 196 pixels of a table's light on its paper
  before, 1 after). A wall seen within about 7 degrees of edge-on even
  at its nearest gets none (`lampEdgeOn`): it covers next to nothing, and
  the pull it would need, up to two fifths of the distance, laid its
  light over what stood in front of it (a barrel's side over its top).
  Once lit, a wall keeps its light to about 5 degrees, so one at that
  edge does not go on and off as the view sways. The light has room for
  600 points on a DSi (240 on a DS), and the cost of each surface moves
  a little with the light: a DSi makes each surface's light into what it
  keeps and sends it only if all of it fits, so a surface is lit whole or
  not at all. A surface lit the pass before sorts as if 16 units nearer,
  may use the room to its end, and is still tried after another was
  refused; a new one must leave 48 points and 16 polygons spare. On
  t0a0 the surfaces that went on and off with the light still, for want
  of room, fell from 99 to 17 in a thousand passes (the owner's DSi). A
  DS sends as it makes, and stops where the room ends. Over a DSi's finer light on a
  surface the same: that light is solid where its surface is, and the
  patch is cut from it. Doors and other solid brushes are lit the same
  way, a rounding's worth nearer (`kLampBrushPull`): where a door lies on
  its wall's plane its light is the one drawn, as the game draws the door
  over the wall, not whichever the hardware takes first. What is lit is
  what the game lights, which is what has a light map: the world's faces
  but not its sky, liquids or other faces with no light map; brushes
  drawn solid, and in the game's "solid" mode (grates); conveyors. Not
  glass and other see-through brushes (the game's texture, additive and
  colour modes), nor what is fullbright. One limit stays: in an inside
  corner, the light of a surface seen at a slant lands on the nearer
  surface across the corner within its pull, a line a pixel wide where
  the two meet. A converter rule to leave such surfaces dark was tried
  and dropped: it missed the lines the lamp check measured (a desk's thin
  edge over the drawer below it). Nor can the "same depth" test take the
  pull's place: cut into the grid's pieces, a wall's light by it missed
  nearly all of its wall (P10). A conveyor's light slides with its belt.
  On a DSi a grate (a brush in the game's
  "solid" mode, holes or see-through texels in its texture) is lit as the
  game lights it: its light, in its own texture, is made with the rest
  and kept, and sent just before the grate, pulled as a brush's and
  setting the depth where its texels are. The grate is see-through to
  the hardware, so drawn in the order sent, and is not drawn under its
  light: each texel there is blended once, lit, over what is behind it,
  which is farther and drawn first (glass behind a grate still shows).
  Laid over the grate by the "same depth" test, the light was blended
  twice: a c1a2 window, see-through all over, went darker in the light.
  The probe (`tools/hwtest/lamppatch` P9, the same on a DSi as in
  melonDS) drew its glass after the light, which this order never does.
  The same test on a solid wall fails outright: solid polygons are drawn
  in the hardware's own order, so the pieces of a wall's light come
  before the wall and find nothing equal (P10). A DS keeps no light to send later, and leaves grates dark. The light's line stops on a monster or one of the people as
  it does in the game (their hit boxes), and the light is then at their
  feet. A model is lit as the game lights one (R_EntityDynamicLight): by
  80 units less how far its origin is from the light, nine tenths of it
  from the light's way and the rest everywhere -- all of it everywhere on
  the one the light is on -- white, with no shine (a scientist in it is
  as much brighter as in the game: 23.4 a patch where it adds 22.8;
  `ModelDraw::lampShade`). The weapon in hand is lit too, when the eye is
  that near the light. What it is not: a caster of shadows. Its button is in the
  touch screen's column between
  JUMP and DUCK, with what is left in it; Select switches it too; the
  game's lamp icon is at the top right of the top screen whenever the
  suit is worn, dim while the lamp is off.
- A model stands in one grey light, wherever it is. The game lights it by
  the floor under it; the port keeps of that only a strong colour, and only
  on a `monster_generic`, which never walks out of it: a tint of three
  channels in place of its brightness (`actorLightChannel`). The converter
  reads the floor's lightmap where the map puts it, or where an idle script
  seats it at once (`tintUnder`): of0a0's four soldiers, red in the cabin's
  lamp.
- Everything on the touch screen is drawn in the game's own fonts, which
  the converter cooks from your `fonts.wad` and `gfx.wad` (`ui/` on the
  card; `shared/HlFont.hpp` draws them on a screen of tiles). The libnds
  text console is gone. A card cooked before this has no fonts: then the
  same code writes in the 8x8 letters that are in the ROM anyway.
- A head-up display on the top screen, as the game has it, in its own
  digits and pictures (its 320-wide set, cooked to one small texture):
  health and armour at the bottom left, what is in the gun and what is
  carried for it at the bottom right, the MP5's grenades above that, a
  crosshair for what is aimed. Nothing, until the suit is worn. It is
  drawn as flat quads six units in front of the eye through the world's
  own projection, which is right in all three rendering modes.
- Loading is still: the last picture of the game stays on the top screen,
  frozen, until the next map's first picture is whole (`FrameFreeze`). The
  3D picture left on the screen is drawn by the hardware again every frame
  out of video memory, and a load writes over video memory: so the screen
  is captured first and the capture shown in front of the 3D layer. That
  takes video memory, Bank D, which in play holds the textures that are
  not 4x4 (see "Bank D" below): it is lent for the capture, and what is
  drawn from it is missing from the kept picture (a texture whose memory is
  not a texture slot reads as nothing, or its palette's colour 0:
  tools/hwtest/slot3, the same on a console). The very first load has no picture to keep and shows
  the game's own loading picture (cooked from your `cached.wad`).
  That first picture is itself captured and its texture let go, so nothing
  drawn out of texture memory is on the screen while a map's textures are
  written into it. A console sent the game does so in DSi mode, which
  keeps the loading picture from the lobby's stream; a DS sent it goes dark
  instead (its memory). (The engine used to switch all four texture banks off
  for every texture it loaded, the one being shown among them: a band
  across the picture a texture. It now switches only the bank it writes.)
  The screen is blacked out for the dozen frames the new map takes to put
  itself in order. One owner of the screen's brightness (`ScreenFade`)
  keeps the map's fades, the dimness of being under water and this
  curtain from undoing each other.
- Levels of detail for models, made with meshoptimizer
  (`thirdparty/meshoptimizer`; `tools/hlds-convert/core/src/ModelMesh.cpp`).
  A person is 600 to 850 triangles in the game and the DS draws 2048 a
  frame, so every model is cooked at three levels: about 350 triangles
  (what it always was thinned to), half of that, and about a third. The
  simplifier weighs texture coordinates and normals with the shape and
  only ever keeps vertices the model has, each on its own bone at its own
  texel, so skinning and the skin's seams are as they were; each level
  records how far it is from the game's own mesh (the distance all but
  three in a hundred of its vertices are within). A model that talks is
  thinned with its mouth open as well as shut: how far each vertex moves
  as the jaw opens is weighed with the shape, so a thinned face does not
  fold across the cheek when it speaks, and its error is the worse of the
  two poses. A seam of the skin is held in place unless letting it go
  keeps clearly more of the outline, or comes clearly nearer: held, it
  could cost a thin arm. The console draws each model at the coarsest
  level whose error is under a pixel and a half at its distance, a level coarser for
  each step of pressure for all but the nearest, and coarser still before
  it gives a model up for want of room: a far soldier costs 120 polygons
  where he cost 350. Whoever is close to the eye, or talking (or was, a
  second ago: `Sound::speaking`), is not made coarser for pressure, and
  for want of room no coarser than level 1 until the enemies themselves
  would have to go. A model small to
  begin with has fewer levels, or the one.
  A DSi's model files have a fourth level on top: the game's own mesh,
  untouched, for the nearest model (and the weapon in hand) in a frame
  with room. A DS has not the memory for a second copy of every mesh.
  (Decay's models are too big for that: see "Decay" below.)
- Strips. The DS has no index buffers: a vertex costs each time it is
  sent. Every model's triangles -- thinned or not -- are made into strips
  afresh, by meshoptimizer's strip builder and by a plain one, and whichever
  sends fewer vertices is kept per mesh (the game's own, with their fans,
  if neither does better). About 1.5 to 1.6 vertices a triangle, where a
  model as the game has it sends 1.6 to 1.9: a tenth to a sixth fewer
  vertices for the same picture.
- One ROM for DS and DSi; DSi mode uses the 134 MHz clock and 16 MB of RAM.
  What a DSi has over a DS, apart from speed: sounds at the rate the game
  has them (up to 22 kHz, two megabytes a map: the converter writes those
  beside the DS's own, and says how many); twice as many effects, things in
  flight and pieces at once; twelve models drawn at once where a DS draws
  eight; the stereo music and room echo of its DSP,
  when that is switched on.
- What a DS gives up on a map too big for it (`shared/HlDsRoom.hpp`,
  `shared/HlDsCut.hpp`). A DS has about 2.2 MB of heap when a map's load
  begins (`kDsMapHeap`, measured with `tools/emu/room.sh ds`), and keeps
  160 KB of it for play. The converter reckons what each map needs of it
  (the level file, the model files, the weapons' skins kept in main memory,
  the game's arrays and families, the sounds kept), prints a `DS:` line per
  map, and while the sounds would have less than 128 KB it gives up, a step
  at a time:
  1. the models with one level of detail;
  2. a little looser animation;
  3. the visibility rows read from the card (`ds.vis`), the camera's
     row on a leaf change; the AI then treats the map as unvised;
  4. the lights that change stay as they were lit (LightPatch left out);
  5. the weapons' skins kept in main memory at 128 x 128 at most;
  6. the geometry read from the card in pages of about 4 KB (`ds.gx`);
     the stream is laid out leaf by leaf for it. The slots kept are those
     the worst view needs, a quarter more, and the pages of the brush
     entities that roam (trains): any other brush entity is counted with
     the views that see one of its leaves, as it is drawn;
  7. the models' animation keys read from the card as a clip is played
     (`kModelKeysApart`): the card's `mdl/<name>.hmd` without them and
     `mdl/<name>.hmk` beside it, stored. `source/data/KeyCache.cpp` keeps
     the clips read lately in one block (three of the map's largest clip,
     96 KB at least: `dsKeyCacheBytes`), taken in turn round it; a clip not
     there is read in the frame that poses it. A pose needs its keys only
     while `poseModel` works it out, so nothing is held across a frame;
  8. looser animation still, then looser still.

  The sounds get what is left, and the console loads them until that runs
  out. Steps 3, 4, 6 and 7 are said in `ds.cut` beside the level. A DSi
  loads the level whole and never reads them, and reads its own whole models
  (`.dsi.hmd`). A DS with an Expansion Pak puts the level's sections read
  least in the Pak (`kPakSections`: the visibility among them, read from
  there rather than the card; the light patches too, unless the geometry is
  paged). Cooked with `--pak-tier` (the installer's option for a DS with a
  Memory Expansion Pak), a map with a DS cut also gets `pak.cut`: the same
  header, reckoned with what the Pak takes off the heap and with the models
  only a DSi's actors wear, which a DS with a Pak loads too -- its flags the
  DS's or fewer, its geometry paged only if it is still short, with the
  DS's pages. A DS with a Pak takes it over `ds.cut`, else `ds.cut` as a DS
  without one: the card plays on both. What it would read from the card in
  play it reads from the Pak, copied there as the map loads: the geometry's
  pages, and the animation keys kept apart; and beside each sound kept there,
  the better copy a DSi plays, played instead when the heap has room for it. A console
  sent the map by Download Play gets whole models. The room line in
  perf.txt gives the heap after each part of the load, the models refused
  (MISSING) and what the key cache holds; the play line the clips read: to
  check the reckoning against, tools/emu/room.sh tabulates it, a map at a
  time from a start or along a walk of maps by their own ways
  (`--walk`, `tools/emu/campaign_walk.py`, debug_start.txt's `go` lines).
  `kDsMapHeap` is the heap measured less a 32 KB margin, and the program's
  end then (`kDsMapHeapProgramEnd`) is beside it: `tools/arm9-report.sh
  --check` fails a build whose program has grown into all but 16 KB of that
  margin. That sees only code and static data, not what is taken of the
  heap at start-up, so room.sh's measure is the reference -- before every
  release and in every full DS sweep -- and ends with what is left of the
  margin and the single-player maps within 4 KB of the 128 KB floor
  (`tools/emu/room_margin.py`).
- Saves on a DS. Arrival, quick and manual saves stream the map's state to
  the card as they are written. The game's own save in play (a
  `trigger_autosave`) is written a step at a time, holding the whole save
  twice over while it is; a DS does that only when the heap's top has three
  times the map's state to spare, and otherwise writes it at once, streamed.
  A save loaded in play -- on a death, or a `player_loadsaved` -- first
  lets the map in play go, all of it, and only then reads the save: read
  beside it, with play's 160 KB already taken by what play reads late
  (characters, sounds, speech), its file and what is made of it ran a DS
  out of memory, and the game stopped where the save before it would have
  done. Only the list of saves, in memory, says first that the save and
  its map are there. Then the save is let go of while its map loads, and
  read again once the game is made, before the sounds and the texture
  copies take the rest; its music waits for the end of the load. A save is
  read only if the heap has room to read and take it apart
  (`guard::roomToRead`); a save that cannot be is passed over, as a missing
  one is, for the next way back (the arrival save, then the map's start).
  To try it, a development build's `debug_start.txt` takes an eleventh
  number, how many times the player dies (each so many seconds, the sixth
  number, after being back), and a twelfth, the KB of heap held once a map
  is up, as play would.
- The controls (`shared/HlControls.hpp`). What is held this frame goes in
  and what the player is doing comes out, by one function for both layouts,
  either hand and the two swaps of pad and stylus; the console's part
  (`source/game/Input.cpp`) only reads the hardware. So the host tests run
  it (`test_controls`): the classic layout is held, frame by frame over
  fifty thousand frames of random pressing and dragging, to the code the
  game had when there was one layout; the modern one, the hand and the
  swaps to what the README says of them. A tap is a touch of the aim pad
  lifted within a fifth of a second that went less than six pixels; it is
  USE as it lifts, without waiting to see whether a second tap makes it a
  jump -- waiting would make every USE a third of a second late. Settings
  saved before there were layouts are still read.
- A game between consoles (`shared/HlNet.hpp`, `shared/HlNetGame.hpp`,
  `source/net/`). Each console runs the whole game for its own player, as it
  does alone, and tells the others; none of the ninety-odd functions that
  take "the player" had to learn that there are several.
  - **The radio** is dswifi's local multiplayer (the fork that also does
    Download Play): one console the host, up to seven its clients. Every
    frame the host sends one frame all clients hear, and each client answers
    with one the host hears. Nothing else is used during a match.
    Files (a map to a console without it, the game's own to a guest) go in
    the same frames, and three things say how fast:
    - After each frame of the host's the radio keeps time for every
      client's answer, as long as an answer might be: 220 bytes. While only
      files go, and every client is a console sent the game, the host asks
      for 64 at most (`netlink::shortAnswers`), and more frames fit.
    - The library sends a queue of frames, one after the other. The host
      keeps eight in it (`netlink::sendRoom`), so that it is never empty
      before the next video frame.
    - A piece that has just gone is not sent again before those it went to
      can have said they have it (`NetSentLately`: 7 to 14 of the host's
      frames, 15 to 30 online). One lost piece used to have everything on
      its way sent twice.

    Measured on a DSi, one guest, its copy of a demo: 102 KB/s before the
    three, 135 with them.
  - **How the others move** (`shared/HlNetBody.hpp`). A console says where
    its player looks, how fast they go and which way, whether they crouch and
    are on the ground; each of the others works out the body from that.
    - The legs face the way they go (backwards when that is mostly behind
      them), and step as far as they go: the clip's `travel` says how far a
      round of it takes them. The spine's four joints, 30 degrees each, turn
      the rest back to where they look. On the spot the feet follow a turn a
      little late.
    - Over the legs, from the spine up, is how they hold their weapon
      (`holdClip`, `overlayAimPose`): one frame, blended by how far up they
      look; or, for as long as it lasts, the shot (`NetEventType::Shot`). A
      jump, a swim and a fall are the whole body's.
    - A player falls by where the blow landed (the head and the stomach have
      their own) and where it came from: `Hit` carries the hit group, `Died`
      the fall.
    - A DSi's `chr/*.dsi.hmd` has all twelve ways of holding, standing and
      crouched, with their shots, and the long jump and the swim. A DS, and a
      console sent the game, has six ways, standing, and the crowbar's swing:
      its other weapons lift the arms a moment as they fire. Of the overlay
      clips only the bones above the spine are kept.
  - **Online** (MULTIPLAYER, ONLINE), **the relay** stands in for the radio
    (`tools/relay`, `shared/HlRelay.hpp`, `dll/online/NetRelay.arm.cpp`).
    A host opens a room on it, a console looking is given the list of rooms
    in place of the beacons it would hear, and asks to join one: the host
    is asked, by name, whether to let it in (the lobby's LET ... IN? YES
    NO; no answer in half a minute is a no); then the relay
    passes the host's frames to each client of the room and a client's to
    the host, saying whose, as the radio does. It never reads them: the
    lobby and the match are the same, and `NetLink` hands its calls to
    `NetRelay` while online, so nothing above it knows which it is. UDP;
    the relay's address is the card's `server.ini`.
    - **A library of its own** (`dsl/online.dsl`, since 2026-11-23): the
      relay's client and the IP stack it talks through, dswifi's lwIP built
      apart (`libdswifi_dl9_lwip.a` in the `dswifi_dl` fork: UDP over IPv4
      with DHCP and DNS, no TCP or IPv6, Thumb, its pools in its own memory).
      It is loaded the first time a console goes online
      (`source/net/OnlineDll.cpp`), with the title's moving picture put away
      first so that it lies low on the heap, and kept until the console is
      turned off: lwIP cannot be stopped once begun. About 100 KB of heap.
      The program links the fork's core without lwIP (`libdswifi_dl9_hook.a`),
      which reaches the stack through a table the library hands it
      (`dswifi_lwip.h`), and keeps `NetRelay.hpp`'s functions
      (`source/net/NetRelay.cpp`), which hand each call to the library
      through `source/net/OnlineApi.hpp`'s table. It is linked against the
      program's ELF and checked as the families are (`tools/dsl_family.py
      --api GetOnlineAPI`); errno, which is each thread's own and which a
      library cannot reach, is set through the core (`dswifi_set_errno`).
      `tools/dsl_family.py` refuses a library with thread-local storage.
    - **Threads and waits.** lwIP runs in a thread of its own. The program's
      calls into it and the packets the wireless thread hands it take one
      lock (lwIP's core locking, as upstream dswifi has it). A thread that
      waits more than 2 s for that lock stops the console with "lwIP core
      lock held too long" instead of hanging it without a word. The relay's
      name is looked up without waiting (the fork's `Wifi_LwipResolveBegin`
      and `Wifi_LwipResolvePoll`): polled once a frame for up to 8 s, lwIP's
      four tries at the network's first DNS server, so the screen and Cancel
      stay live meanwhile. Turning the local wireless off (`Wifi_Deinit`)
      waits at most a second for the ARM7; past that it gives up and frees
      nothing the ARM7 may still write to.
    - **On a DS** too. A DS reaches open and WEP networks only; a DSi in its
      own mode WPA and WPA2 as well. Once the library is loaded on a DS it
      and the IP stack hold more of the heap than the heaviest campaign map
      can spare: NEW GAME, CONTINUE and LOAD GAME say to restart the game
      first, and HOST ONLINE offers only the maps whose room the manifest
      says is twice the library's (format 8's `dsSpareKb`: boot_camp is
      left out). The local wireless needs the game restarted after going
      online, on either console.
    - **The connection.** ONLINE SETTINGS keeps three of the game's own
      Wi-Fi connections (`shared/HlWifiSlots.hpp`, the card's `wifi.ini`, in
      plain text): a network chosen from those heard (the radio in local
      play's mode, let go after) or typed, its key, and an address given by
      the network or typed; or one copied from the console's own saved
      connections, read from its firmware (`Wifi_ReadWfcSlots`). Going
      online, the library scans for two seconds and joins the first of them
      in range; with none, the console's own (`Wifi_AutoConnect`). A WPA
      network's key is made from its password on the ARM9, a few rounds a
      step (`shared/HlWpaKey.hpp`), and kept: left to the library, the ARM7
      made it at every join, ahead of the sound, and the music stuck. Going
      online is a step a frame (CONNECTING), never a frozen menu. SERVER
      SETTINGS changes `server.ini`'s host and port (`HlIni.hpp`'s `iniSet`:
      its other lines as they were); the library reads it again each time it
      goes online. The touch keyboard's #+= key gives every other printable
      character (`HlLineEdit.hpp`'s `kSymbolTable`), for a key or a name.
    - **The threads.** The stack is a thread of the library's, run only when
      the program yields: `swiWaitForVBlank` halts, so `NetRelay` yields
      each frame. On the ARM7 the wireless runs in the library's own thread
      (upstream's since BlocksDS v1.25.0-58), given a stack of the
      program's and priority 10, above the sound's loop, which halts between
      blocks and wakes it after each (`Wifi_SetThreadConfig`, `Wifi_Poll`,
      in the fork). In DSi mode the thread polls the card a few packets each
      way, never from its 1 ms timer or its interrupt: with a game sending
      many packets one of them was always due again, and the ARM7's sound,
      buttons and touch stopped for good. Timer 2 is free.
    - **A network that drops** is joined again (`rejoin`), whatever the
      console was at: looking, hosting, in a room, in a match. The relay
      keeps a console 3.5 minutes, so its room or its place is still there
      when it takes its session up again, on a new socket. The Wi-Fi is
      looked at each second, also while the relay is silent; and a relay
      silent ten seconds has the network joined again whatever the wireless
      library says of itself (its fork up to 94858f0 went on saying
      "associated" for ever). The card is not read, and a password's key is
      not worked out again. It is given up after a minute, and the others
      keep a silent player's place a little longer than that
      (`kNetQuietRejoin`). SEARCH FOR PLAYERS, during a game played alone,
      does none of this: it goes online again in its own time.
    - **What the menus say of it** comes from `netrelay::link`: JOIN tells
      no open games from a relay that does not answer and from a Wi-Fi that
      was lost, and a host's lobby says whether the others can see it. On a
      DSi the same goes in a log (`source/net/NetLog.cpp`), with each half
      minute's round trip and loss and each map's speed. It is written to
      the card's `data/online.log` as online play is left, never in play,
      and holds no player's name and no network's.
    - An online lobby offers nothing by Download Play: no guests, no SEND
      GAME. Not yet: nothing checks who a console is.
  - **The host's map, sent** (`source/net/MapShare.cpp`), on the radio and
    online alike, to a client with a card that has not got it, or has
    another version of it. Maps go by their name's hash, so the host says
    what its map's archive comes to (MapSum: a crc32 of the map's name and
    its `maps/<map>.npac`, worked out a slice a frame in its lobby, with
    each member's own crc32 as it goes by); a client checks its own the same
    way, or finds it among those it was sent before
    (`maps/net/<map>-<crc>.npac`), and says what it has (MapHave). It is
    sent when the match begins, as the game is sent to the consoles given
    it by Download Play: the host stays on its STARTING page ("Sending
    <map> to 1 console: 45%", each player's "receiving") until nobody is
    still getting it -- one silent ten seconds (online, seventy: its
    network may come back) is not waited for -- and
    loads its own after; the client shows what a console given the game
    shows. Most of an archive is not the map's own: the weapons', the
    players' and the monsters' models and sounds are in every map's (bounce
    is 2.4 MB, 2 MB of it found on any card). So the client is sent the
    archive's index first (`FetchFrom::MapIndex`: its tables, read by
    `shared/HlNpacIndex.hpp`, and each member's crc32); reads the indexes
    of the archives on its own card, its own version of that map first;
    copies each member found with the same path, length and packing, and
    keeps it if it comes to the host's crc32 (another map's `level.0` is the
    same length, not the same level); and asks the host for the rest, as
    anything else is asked for (`FetchFrom::MapCard`), its FetchHave saying
    it has the pieces it copied, so that the host's window passes them by.
    What comes is gathered in blocks of 16 KB of the file, each written once
    all that is wanted of it is here (a card takes one long write far faster
    than thirty short ones out of order), and all of it is
    checked once it is whole: wrong, it is sent again whole. A file the
    host's card will not give is tried again for five seconds, then said to
    be not there, so that nobody waits for it for ever. A client
    answers each piece with a small frame of its own (`kNetFrameFetchHave`,
    in place of the game's, as a guest does) rather than an event, which
    would wait behind the game's. What was sent is never put over the
    player's own map: it is played from where it was put
    (`Global::setMapFile`), and kept, one version a map, so the next time
    nothing is sent. **Online**, a piece takes from a twentieth of a second
    to most of one to be answered, so the host keeps a pace for each sending
    (`FetchPace`, `shared/HlAirBank.hpp`): it measures the answers' time,
    takes a piece for lost once eight sent after it have come or its answer
    is long overdue, and has 16 to 256 pieces on their way, more while they
    get through and fewer when over one in eight is lost. The client says of
    256 pieces past the first it lacks instead of 64; an older version reads
    and says the 64, and the two still play together. (Before, a fixed
    quarter of a second sent everything two or three times over a long way.
    `test_airfetch` plays the ways: 250 ms and one in twenty lost went from
    55 to 126 KB/s.) A DSi's alone: the code and its tables are in the
    DSi's memory, and a DS goes by the map's name as before.
  - **A link lost in a match** (the local wireless). The host keeps the
    player's place until the match ends: name, frags, look, known by the
    radio's address. Its body leaves the world and the others read "NAME
    lost the link". A client
    silent ten seconds is let go and kept so; so is the one holding the
    host's events back when they near the most it keeps, rather than every
    console losing them. The console that lost the link looks for its host
    again, by name, on the join page, and joins it (BACK gives up). The
    radio may give it another number: its place moves there, and everyone
    is told who is where. Told the map alone (a Start to it), it loads it;
    meanwhile, once it has gone quiet, the host's events go on without it
    (`NetHost::Client::waitless`), and heard again it follows them from
    there. Ready, it is told to go with the match's time; begun, it is told
    the match as it stands (`netCatchUp`: names, looks, teams, scores, what
    is taken). A console with no place held is told a match is on. Online
    there is no address to know a console by, and the relay takes a session
    up again itself: a player whose link is lost there is gone, as before.
  - **A console sent the game, come into a match under way.** It has no
    map to load, so the host sends it one while it plays (`lateFrame`): the
    streams a match's start sends (the base if it has not got it, the map
    packed for it, who the others chose to be), one after another, two
    pieces a frame at most and only behind the game's own frame. It first
    takes the letters and pictures any console sent the game needs, and is
    asked about once it has them and has said what room it has; a map too
    big for it is refused there. All the rest is a console come back's:
    Start, Ready, Go, Ready. Go waits until all of it is sent, since a
    console that plays takes no stream. The match left meanwhile, the
    sending stops and it waits in the lobby (`lateStop`), told so once it is
    heard again (`lateOutFrame`): the host's events went on without it while
    it loaded. The next match waits for it, twenty seconds at most. A
    console takes no stream before its own Start: those in the match hear
    the pieces too.
  - **Chat** (a DSi's: CHAT in the lobby's bar and on a match's pause
    page, the menu's own keyboard, the match going on meanwhile). A line of
    up to 59 letters goes as Chat events, twelve bytes each, in order and
    once like every event; the host passes a client's on. What was said is
    kept in the DSi's memory (`NetChatLog`, which the match only points to:
    a DS keeps none, offers no CHAT, and ignores what it hears), shown in
    the lobby's box for a while and, in a match, low on the picture as
    "NAME: text", apart from who killed whom. One line every two seconds a
    console.
  - **Watching** (SPECTATE in the lobby or on the pause page, or a match
    joined while it is on). On a console sent the game too. Never the host's
    player, who has neither row and is not let (`netSetWatch`): the others'
    match runs on that console. The touch screen
    shows a panel in place of the player's controls: who plays, by name with
    their frags, along the bottom (grey while dead); BEHIND, EYES and FLY at
    the side, with up and down under FLY; MENU and PLAY in the bar, TALK
    between them where the host allows voice. The sidestep buttons go to the
    player before or after, and fly sideways in FLY. Nothing the player does
    otherwise (fire, jump, use, the lamp) does anything. One table says
    where each is, for the drawing and for the touches (`watchLayout`,
    `shared/HlTouchLayout.hpp`), and `controlsStep` lets nothing else
    through, so the host tests run it (`test_controls`); whose view it is,
    and how, is `shared/HlNetWatch.hpp` (`test_netjoin`). The upper screen
    has the name and health of whoever is followed, and no display of the
    watcher's own.
  - **Spray** (the game's impulse 201). Where it is, is the player's
    choice (CONTROLS, Spray): on the touch bar, on a button of its own
    (BUTTONS, Spray; the bar's place goes back to WALK and USE), or off.
    Away from the bar, or with TALK in its place, the pause page has SPRAY
    (not on a console sent the game, whose pause page has none).
    There is none on the PlayStation 2 version's maps. Others' sprays are drawn whichever.
  - **Voice** (online, a DSi's, if the host turns it on in its match
    sheet: TALK in SPRAY's place on the touch bar, or a key bound to Talk).
    While TALK is held the ARM7 empties the microphone's FIFO into a ring
    in each 2 ms sound block, at a quarter of the output rate (8182 or
    11901 Hz); the ARM9 cuts it into packets of 320 samples, IMA-ADPCM as
    the sound hardware plays it (`shared/HlVoice.hpp`), each with its own
    first sample and step, so a lost one costs only itself. They go
    straight through the relay as Voice datagrams, never in the game's
    frames, to everyone else in the room; the relay passes them on only
    while the room's host allows it, and no more than 45 a second from one
    console. A hearer puts each talker's packets back in order and holds
    about three before it begins (`VoiceJitter`), then plays them one
    after another on a game sound channel, the next queued to begin with
    no gap, at the Voices volume. Two talkers at once at most; who is heard
    is shown faintly in the top left corner.
  - **A state** (sixteen bytes: where, facing, how fast, what in hand,
    standing or crouched or dead) goes whole in every frame, so a lost frame
    is replaced by the next. **An event** (a shot, a hit, a death, a pickup,
    a button used) is numbered, sent in every frame until the other end says
    it has it, and taken in order, once. A client's events go to the host,
    which passes on what the others need in its own, one stream that every
    client follows from where it joined.
  - **A hit is claimed by whoever made it.** The others are actors of a new
    kind (`ActorKind::Player`) on each console, so the game's own
    `fireLine`, hit boxes and `radiusDamage` find them; what is taken off
    such an actor is not a wound but a claim, sent to the console whose
    player it is, which takes it (`playerHurt`). A console's word is taken
    for its own position and its hits: right for friends in a room, and what
    lets the game stay as it is.
  - **The host decides what is shared:** who has a pickup when two reach for
    it (touching one only asks for it), when it is back, the scores, the end.
  - **The map's machinery** runs on every console. Each works out, for every
    player, what they walk into here (`logicGhostTouch`: the triggers,
    the doors and buttons that go at a touch, the lift stood on); what a
    player USES or breaks is an event, done again on the others by someone
    standing where they stand. There is no periodic check yet that the
    consoles' doors and lifts agree.
  - Played also between two linked melonDS instances (`tools/emu`, two
    consoles): lobby, a match, hits and a kill seen and scored on both, the
    respawn, pickups, two minutes of both moving and firing, and each side
    leaving. A hit carries which of the victim's lives it was aimed at, and
    a dead player is not shot at: shots at a body used to be taken by the
    life after it.
  - `test_net` plays it: events through air that loses a fifth of the
    frames and delays the rest, with a client leaving and another coming;
    a lobby with no map loaded; and three whole games on crossfire -- seen
    by each other, hit, killed and scored, back after three seconds, two
    reaching for one shotgun, a button used, a trigger walked into, one
    leaving, the frag limit. Also the sending of a file in pieces (only the
    pieces the other end lacks).

## The game, and its families

The program is cut where Half-Life cuts it, between the engine and
`hl.dll`. The game -- the monsters and their thinking, the weapons, the logic
entities, a map's saved state, the changes of map, the multiplayer match's
rules -- is built from `dll/` (and the shared headers it instantiates).
Its core is linked into the program (`HL_STATIC_GAME`, since 2026-11-16):
as a BlocksDS dynamic library of its own, loaded at startup, it cost a DS
63.5 KB more heap -- the loader's veneer pool (8 bytes a relocation, never
used), code both sides carried, the forwarders between them. The two halves
still speak through two tables (`source/game/GameApi.hpp`; `GetGameAPI`,
asked for in `source/game/GameDll.arm.cpp`):

- `GameFuncs`, what the engine asks of the game (`DLL_FUNCTIONS`): `Game`'s own
  functions -- set a map up, advance it, save it, change it -- each a one-line
  hand-on in `source/game/Game.cpp`; the think worker's question; fall damage;
  `killall`; the match's start, tick, events and USE.
- `EngineFuncs`, what the game may ask of the engine (`enginefuncs_t`): its
  objects, the twenty-odd of their functions the game calls, and the hot
  code in ITCM.

The think worker (`source/game/Think.cpp`, `shared/HlThink.hpp`) is a
thread under the frame's, which answers the monsters' long questions -- a
walk's plan, a way round, a cover spot -- while the frame waits for the
screen. libnds cuts a thread off at any interrupt, so the two share the
world under a mutex: the frame's thread holds it all the time but while it
waits for the screen (`Think::waitForScreen`), the worker while it works a
question out but at its pauses (`thinkYield`). The world so changes only
between the worker's pauses: the frame, woken in the middle of a question,
waits for the next one, a few milliseconds at most. The guard stops the
game if a frame runs without the mutex. A map's leaving lets the worker
finish its question first, without pauses, before what the question reads
goes. The worker sleeps on a semaphore that each question asked counts up
(`ThinkQueue::posted`), rather than waking every frame to find nothing.
A save keeps each monster's question not yet taken up -- asked, or answered
and waiting (one being worked out is asked again) -- and where the worker
looks next, so that a game loaded goes on as it would have; the worker is
woken if one waits (`shared/HlAiSave.hpp`).
What it calls may divide as it likes (the game's divide uses no unit) and
take roots only through `source/HwMath.s`, which holds the interrupts off
while it does: a switch of threads does not save the square-root unit
(`tools/irq-divider.py` checks it).
Who may use the divider and the square-root unit, then: libnds switches
threads only at an interrupt, so a sum with the interrupts held off cannot
be cut into (`hlHwSqrt64`), and what does not hold them off -- Nitro
Engine's divides (`NEA_Viewport`, `NEA_SetAspect`), libnds's
`glFrustumf32`, any inline `divf32`, `div32`, `sqrtf32` -- runs on the
frame's thread only. Nothing that can cut into the frame's thread (an
interrupt handler, the wireless library's thread, the think worker) may
touch a unit but through `source/HwMath.s`; `tools/irq-divider.py` walks
all three and fails the build otherwise (`--uses` lists every user). A new
use of a unit off the frame's thread -- the walk's two divides done by the
divider and the soft divide at once, say -- needs the engine's own uses
held with the interrupts off first. Of the ways measured for libnds issue
#413 (`tools/hwtest/divsafe/`), that one costs least: 2 to 6 bus ticks a
sum, the interrupts off 107 ticks at most (a divide of 64 bits).
libnds's comutex and cosema are not used with the interrupts held off, nor
from an interrupt, where only `cothread_send_signal` is. What the worker
runs touches the world and nothing else: the `LogicWorld` and what it
points to. It never calls the 3D hardware, Nitro Engine or libnds's
videoGL, never uses `divf32`, `sqrtf32` or any inline divide or root of
libnds's (its roots go through `source/HwMath.s`), never allocates or frees
(`malloc`, `new`, `free`) and never prints or touches a file (stdio).
`tools/irq-divider.py` walks what `thinkRunOne` and the worker's loop reach
and fails the build on any of these. At each pause the frame may run a
whole frame, so nothing held over one may go stale: a question is worked
out from where its asker was when it began (a copy, not the actor, who
walks on); the walks look again at what moves near their way after a
stop; a place given to a new actor puts its old question away
(`aiForget`), so no answer reaches the wrong one; and the door a plan
goes through is read again once its way is found. It stays under the frame and shares
no slices with it: a time slice only alternates threads of one priority,
and at the frame's level or above the worker could cut into the frame in
the middle of a Nitro Engine divide, and would only wait for the world
anyway. The wireless library's thread is above the frame (priority 32)
and cuts into it, and into the worker, as an interrupt does. The frame's wait
is for the next VBlank, as ever: libnds remembers a VBlank no thread waited
for and would not sleep for it after, so a thread of the program's does
nothing but wait for VBlank (`Global.cpp`) and there never is one. In a fight its answers are taken up 2 or 3 frames after they are
asked, on a DS and a DSi (`perf.txt`, HLDS_PROFILE: "answers taken",
"woken for none"); its stack, 6 KB of its own, is 4.5 KB deep at most.

What a walker does while its answer is coming matters as much as the
answer. On a DS a monster's walk is asked about after the fights, and its
answer can come seconds later; meanwhile it goes on as it was going.
So no state may leave a walker in its walk going nowhere: a goal it is
already standing on, while where it is going is elsewhere, is never taken
up from the worker (it was worked out on the way there, and is asked
again), and at a corner it went round by it heads on for where it is going
(the corner was chosen with that leg clear, as FTriangulate chooses it)
while its next plan is worked out. A walk that is not getting on counts as
held up, never as moved: held up three seconds, a scripted walker is put on
its mark (out of the player's sight only), which is how a bug here shows --
the scientist faces the wall in his walk, then appears on his mark. A route
is planned round the people in its way as well as the walls, as the game's
BuildRoute (its CheckLocalMove has monsters in it) -- the AI's route
(`aiBuildRoute`) and a scripted walk that has no way at all: c1a0's office
has no path nodes, and the scientist sent from his desk to the light switch
walks round the one standing between. Once on its way, the walker's own
plan made again (`walkPlanInto`) and its look along the way for walls
(`aiWallRound`) see the world only: whoever steps in its way is the AI's
look ahead's to see to (`aiHeldUp`: wait for one on the move, go round one
standing), as the game's Move does. A plan made afresh leaves out the
path node nearest the walker when it can walk to the one after it, as the
game's RouteSimplify does: that nearest node is as often behind it, and one
following the player up c2a4e's stairs, who plans anew each time they have
moved on, went back to the foot of them each time.

A scripted walker looks 200 units along its way for the player ten times a
second, as the game's Move does, and goes round them close by: by a corner of
their box, or the two of one side (`scriptRoundPlayer`), nearer than the
game's FTriangulate tries, whose three widths to the side are often in a
pillar or a wall. With no way round, or the player stood on its mark, it
stops short and stands, for as long as they stay, as the game's does; it is
never put on its mark for that, nor steps into them. It goes by the path
nodes instead only if their last leg is clear of the player, or it would walk
to the node and back for ever. A node the player stands on counts as
reached, and a turn of its way they stand on is left out: from beside them it
makes for its mark. (`test_talk`, `HLDS_TALK_WAY=1`.)

A scientist following the player who comes to see a grunt or another enemy
may stop dead, turned to the player, until it is out of sight. That is the
game's: not frightened for fifteen seconds, he forgets the enemy in the think
he sees it (`DisregardEnemy`), and sees a new one at the next.

The host replays
plan in the frame and never show a late answer: run them with
`DIAG_DEFERRED=ds DIAG_DEFER_EVERY=6 DIAG_DEFER_MOST=1` for a DS's worker
(`dsi` for a DSi's, whose answers are taken at once), and look for anyone
standing in a walk or run; `test_talk` has the office walks both ways.

A scripted walk's way is not taken up when it is ready but on a set frame.
Its question (`kThinkScript`, `walkScriptWay`) is the game's BuildRoute
for it: straight there, round what is in the way, by the path nodes -- and,
with none of those, round whoever stands in it. It is asked with the frame
it is due on: two frames on, and one more for each 64 units to go, twenty
at most (`scriptWayAsk`). On that frame the walker takes the worker's
answer, or, if there is none yet, the frame works it out then and the
worker's is thrown away. It is worked out from where the walker stood and
the node it was on as it asked, so the answer and the frame it lands on
are the same whatever the worker's pace: the host's replays match with no
worker, a DS's and a DSi's. Meanwhile the walker stands in its rest, not
its walk; on from a path node it goes on by the nodes alone (a plan of no
reach: no hull traces, only the lines to the node nearest the mark) until
the answer says otherwise. Such a question is worked out first, with a
fight's: one missed costs the frame up to 2,000 traces (c1a0's lobby
walkers, 60 ms of a DSi's). Until 2026-12-13 the walker took the worker's
plan when it came, and while it waited the frame looked for a way round
itself: that frame took 50 to 63 ms on a DSi.

### The families

What a map can do without is a library of its own in the ROM's NitroFS,
loaded with the map that needs it (`source/game/Families.cpp`), so that a DS
has the heap for the rest:

| Family | What | Heap (2026-11-16) | Maps |
|---|---|---|---|
| `boss` | gargantua, baby crab, ichthyosaur, tentacle, big momma, nihilanth | 70 KB | 13 of 125 |
| `military` | soldiers, assassins, osprey, apache | 60 KB | 37 of 125 |
| `net` | the match's rules | 36 KB | multiplayer (Half-Life's and Opposing Force's) |
| `shift` | Blue Shift's own | 5 KB | every Blue Shift map |
| `ps2` | what Half-Life's PlayStation 2 maps have of their own | 8 KB | that version's with a wall unit, a warp ball or the lesson on Lock-On |
| `opfor` | Opposing Force's own (DSi only) | none on a DS | every Opposing Force map |
| `opforboss` | Opposing Force's great beasts (DSi only) | none on a DS | the maps with one |

Each registers itself with the core when it is loaded (HlAi.hpp's family
tables of kinds and schedules, HlMonsters.hpp's `FamilyHooks`; the net
family fills `GameFuncs`' `net*` entries), and lets go when it is not. The
core never names a family's code: `tools/arm9-report.sh --check` fails the
build if the program has any. Saves are as they were: the save's list of
schedules keeps its order with the families' entries by (family, index),
and a save written before the split loads. The families made after that
list (`shift`, `opfor`, `opforboss`) are not in it: each has a block of
128 places of its own past it, from 1024, which stays where it is however
the list grows (`HlAiSave.hpp`).

**Which are loaded.** A map's header says which families its actors need,
and those of anyone who may follow the player in from a neighbouring map
(`LevelHeader::families`, level format 72; the converter fills it in). A map
cooked before that loads every family. `loadLevel` adds the families of whoever
did come along and, in a match, the rules. It loads them once the old map is
gone and before anything of the new one, so that they sit low on the heap,
and lets go of the families the new map does not need. The match's rules are
also loaded the first time the lobby needs them.

**How a family reaches the core.** A family is linked against the program's
own ELF, which is put first on the link line (`--just-symbols`, build.py):
what it calls of the core, of libc and the rest binds to the program's
copy, at the program's address, and none of it is copied in (an inline
function the program has no body of is; so are the small clones the compiler
makes of one, a few KB in all). It is built `-mlong-calls`, so a call into
the program is through an address in a word, which reaches anywhere. dsltool
does not know about any of this: it lists the program's symbols as the
library's own. `tools/dsl_family.py` therefore:
- marks the program's symbols as the program's;
- leaves a word that holds a program address as the link wrote it (libnds's
  loader would put the bare symbol there and lose `+ 8` of `&table[2]`);
- keeps only the two exports public;
- strips the rest as `tools/dsl_strip.py` does, held to the same loading
  test.

A family has no constructors: the loader runs them at load, before the
family could be checked.

**The program's ID.** Those addresses are right only for the program the
family was linked against, and nothing in the family would say so.
- The program carries an ID: `hlProgramId`, the first 8 bytes of a SHA-1 of
  its ELF, taken with those bytes zeroed. `tools/program_id.py` stamps it as
  part of the link.
- `dsl_family.py` stamps the same ID into each family (`hlFamilyProgramId`).
- The loader refuses a family whose ID is not the program's, before anything
  of it has run, with an error that names the file.
- A debug build (`HLDS_DEBUG=1`) also has the loader's symbol resolver check
  that every address a family is given lies in the program's main RAM, ITCM
  or DTCM.

**The Download Play child** links the core and the match's rules in: every
guest needs the rules from the lobby on, and no map of a match has a
family's monsters. The bosses and the soldiers are apart (`HL_FAMILIES_APART`
without `HL_NET_APART`), which took 92 KB off its image (1,517 KB to 1,425;
`kGuestImageBytes`), so a match's guest has that much more for its map.
- `child/build.py` builds those two again against the child's own ELF, with
  its defines and its own ID, and the parent carries them as
  `dlplay/<family>.dsl`.
- Only Uplink's maps need them (hldemo1 the bosses, hldemo2 and hldemo3 the
  soldiers). Sent a demo as it is played, a console asks the host for one
  once the map's level is read (a guest does not know a map's header before
  that). It comes as a stream of its own (`AirStream::Library`, by the family's name) into a
  block of its own, is loaded from there (`dlopen_FILE` on `fmemopen`), and
  the block is let go.
- `demoBegin` keeps room for it: the received block and the largest family
  beside it.
- Such a demo's music comes as it is played too, never whole (a track is up
  to 3 MB):
  when a map starts a track, the guest asks for it from the block it takes
  it up at, and the host reads it off its card piece by piece (`Music`, by
  "trackNN"; the stream's crc field says the track's pairs). The guest's
  room for it is two rings, 64 pieces as they come and 64 blocks for the
  ARM7 (about 5 s): the guest asks for no more than the first holds, and
  moves a piece on into the second only as it is played, so a track goes no
  faster than it plays, about 24 KB/s
  (`HlDemo.hpp`'s `DemoMusicFeed`). It starts once 12 blocks (a second) are
  in; what has not come is silence and the music goes on when it does. A
  track gives up its stream to a map someone waits for. Each console has a
  stream of its own for its track, as no two are at one place in it; a
  guest's two wants, its map and its track, are kept apart by the server.
- A guest's loading page says where a stream has stopped, once it has not
  moved on for two seconds or was refused (`guest::airStalled`), in its grey
  line: `k<kind> <name> <had>/<pieces> r<refused> c<re-fetches> q<seconds>`.
  The kind is `AirStream`'s number (3 a match's map, 5 a demo's at full
  quality, 8 a track, 9 a family); `c` counts a demo's streams that came wrong
  and were asked for again; `q` is how long the host has been quiet. The page
  is drawn again once a second while it waits, so `q` counts on.
- The progress of a demo sent as it is played is kept on the host's card,
  under `saves/demo/<demo>/<console>/` (`HlDemoSave.hpp`): its own save, its
  arrival save and the state of each map left.
  - The guest has three slots there too, from the pause page's SAVE GAME and
    LOAD GAME, or LOAD GAME on the demo's first page.
  - A slot is the save sent up, plus a copy of the map states the run had
    when it came (`HlDemoSlots.hpp`). Loading it puts those back as the
    run's, and its save becomes the run's own save, so CONTINUE goes on from
    there. The arrival save, of another time, is let go.
  - The guest asks for that before it fetches the slot's save, once all it
    was sending has arrived. A map state queued before a slot's save is never
    replaced by a later one sent after it.
  - RESTART, and the demo's end, let the run go but keep the slots.
  - The host says what each slot holds with its answer to who the console
    is (`DemoHave`): the demo's map and the minutes played. It says it again
    after each slot's save arrives.
  - Uplink's first page also asks how hard a fresh run is; CONTINUE and a
    slot keep their save's difficulty.
  - What a guest sends up never holds its game up. Its saves wait in a 256
    KB block, moved down when its end is reached; a game's own save not yet
    going makes way for a later file, and is made again at the next map.
    Only a map's state (behind the level change's curtain) and a slot's save
    (shown going) wait for room.
  - The host writes a file that has come up 16 KB a frame, outside the frame
    the radio is heard in, then a slot's map states one a frame, and says
    the file has come only then: the others are served meanwhile.
- The host never reads a stream whole in one frame. What a map's stream, or
  a family's, comes to (its checksum, given with it) is worked out 32 KB a
  frame, from when a guest first asks for it; the guest asks again until it
  is known. A DSi host holds the maps it sends whole in memory, read the
  same way (`demoPrepFrame`): the first when the demo begins, then the map
  each guest is on and the next. It keeps 2 MB free besides; a map no guest
  is on or coming to makes way. A map it does not hold, a track and a
  family are read from the card a 16 KB block ahead of what is sent.

**Opposing Force's child** is a program of its own, built from
`roms/gearbox/child/` (links to `child/`'s files, as `roms/gearbox/` is to
the tree's: `child/build.py` takes the game from its folder) as
`of-child.nds`, which Opposing Force's ROM sends as Half-Life's sends
`hl-child.nds`. It is a DSi's, as its ROM is:
- it stops at once in DS mode ("Opposing Force needs a DSi or a 3DS"), so
  it is held only to Download Play's own limit, its image below 0x022C0000
  (`tools/child_size.py --dsi`), not to `kGuestImageBytes`;
- its family is linked in (`HL_OPFOR_LINKED`: every match has its weapons)
  and the great beasts' is left out, as no match map has one, nor Boot
  Camp, its demo; so it is sent no family;
- whether a map fits a guest is judged for a DSi.

**Decay's child** (`roms/decay/child/`, `decay-child.nds`) is the partner's
side of a mission (*Two players in a mission*). It is a DSi's as well, with
the bosses' and the soldiers' families linked in, and it differs from the
other two in what it needs and what it keeps:
- **It plays from its SD card alone.** Nothing of Decay's is sent as it is
  played, so a console whose SD card cannot be read is told so and stops
  there, and NO to the copy leaves the host's game. The converter packs no
  `air/<map>.hgs` for Decay, and its `air/common.hgs` has the lobby's
  pictures and texts, no figure or weapon.
- **One mission at a time is copied**: `common.npac`, the lobby's map and the
  track it plays (`decay::missionTrack`; the child reads it off the card).
  What was copied stays, and the next mission is asked for when it comes. The
  host's START waits for the partner's yes.
- **A link lost** is looked for again by the child itself, as a card's game
  does: it keeps the files of the mission it was in open, so it loads it
  again without the host's list or its keys (`HLDS_COMES_BACK`).
- **Its key, checkpoints and grades** are on its own SD card, in
  `dl_hl_nds/saves/decay/`. The program is not: a console switched off is
  sent it again, for which the host leaves the mission for the lobby, and
  CONTINUE MISSION takes both to the last checkpoint.

**A DSi's guest does what the card's game does.** Half-Life's child is sent
to a DS as well as to a DSi, and a DS has only the program's room for code:
every byte of it is a byte less of a guest's map (`kGuestImageBytes`). So
what the card's game draws and does beyond what play needs is a DSi's in the
child: chrome, sparks and the white bolt of a live wire, the picture's
wobble under water, rippling water, the ambient sounds' and fans' ramps,
the lamp's light mended at its surfaces' T-joins, kept and sent again, on
grates, the long top text with the DS's key words, the loading picture
over a load, and the pistol in the hand of PROFILE's suit (sent in the lobby's stream as `ply/gun.*`; a DS
guest lets it go as it comes); and the game's rules a match has no use
for: what the monsters hear, the monsters' triggers, item makers, a mine's
wall, conveyors and trigger_hurts on boxes, clips by activity, the seated,
lines that pass by a brush's drawn shape, walks deeper into nobody, off
someone's head, a script's people on brushes that move, and what the maps
share across a level change (env_global, visitors' minds).
(`shared/HlFullGuest.hpp`.)
- `tools/dlp_twl_child.py` (which also has the child start in DSi mode, by
  one instruction of libnds's start-up code that it finds or stops the
  build) puts the child's DSi sections after its program,
  where a DS guest's heap begins: the DS never reads them, the DSi gets
  them at no cost to the DS. Code goes there with `HL_FULL_CODE` (a
  function in a source file), `HL_FULL_INLINE` (a header's function: its
  one copy goes there) or `HL_TWL_CODE` (what the card's game keeps for a
  DSi already); its tables with `HL_FULL_RODATA`, its data with
  `HL_FULL_BSS`. `HL_FULL_FLAT` copies what such a function calls into it,
  so that no copy of a header's function stays in the DS's part.
- A DS guest must never call it: `fullGuest()` says whether the child runs
  in DSi mode with its 16 MB (`global.twlChild`), and every call is behind
  it, or behind `isDSiMode()`. In the card's game and Opposing Force's
  child it is a constant true.
- The game's rules are another matter: the game's core is one file (`dll/
  hl/Game.arm.cpp`), and GCC lets a file grow by inlining in proportion to
  all its code -- DSi code in it, measured, had the DS's code inlined more
  by 9 KB. So a rule's DSi part is `HL_FULL_PART` (a block taken out of a
  header's function: put back in its caller anywhere else, so the card's
  game is what it was) or `HL_FULL_APART` (a header's function of its
  own), its body behind `#if HL_FULL_HAS_BODY`: the game's file has its
  declaration only, and `dll/hl/GameFull.arm.cpp` alone, in the child, its
  body. A family calls it in the program as it calls the rest.
  `HL_FULL_GATE` makes one copy of a header's function that only asks
  `fullGuest()` before a part (`aiSound`), so that each of its callers is
  a call alone.
- What the DS still pays for is the calls and their tests, and what they
  move of the inlining: 5.4 KB for the rules above, against nothing for
  what is drawn.
- A test in a hot loop costs the DS too. Better one call into the DSi's
  code than several branches in the DS's: a lambda can go there as well
  (`[&]() HL_TWL_CODE { ... }`).
- What a DSi guest alone ever ran is there too -- its SD card's files and
  their pages, a demo sent as it is played: the DS's part came out smaller
  than before the DSi's guests had any of this.
- `tools/child_size.py` still holds the DS's part to `kGuestImageBytes`;
  compare the child's symbols below `__end__` with the build before to see
  what a change put there.

**A DSi guest's own copy.** A DSi's guest keeps what it is sent on its SD
card and plays from there, as the card's game does: the archives as they are
on the host's card, once, rather than a stream at each map. It is so for a
demo (SEND DEMO) and for a match's maps. The form of it is
`shared/HlDlCache.hpp` and its neighbours (`HlDlCrypt`, `HlDlSend`,
`HlDlStore`, `HlDlShelf`, `HlDlSaves`), which the host tests run over a radio
that loses frames and on a card cut off at any byte (`test_dlcache`,
`test_dlsend`); the host's side is `source/net/DlHost.cpp`, the guest's
`child/dsi/GuestSet.twl.cpp` (its pages, the copying) and
`GuestFiles.twl.cpp` (the files, and play from them).
- **Who gets what.** Both consoles must be in DSi mode, and the guest's SD
  card must answer (`Global::guestCard`).

  | Host | Guest | A demo | A match |
  |---|---|---|---|
  | DSi | DSi, its player says YES | copied, then played alone | the map copied in the lobby |
  | DSi | DSi, NO, no SD card or no room | sent as it is played | the DS's smaller files (`air/<map>.hgs`), each match |
  | DS | DSi | sent as it is played | the DS's smaller files |
  | any | DS | none | the DS's smaller files |

  (Decay has neither demo nor smaller files: a DSi with an SD card, or
  nothing.)

  So the converter still makes a demo's `air/*.dsi.*`, which a demo sent as
  it is played is read from, and no match's (it deletes those of a card
  from before).
- **What is sent.** The host lists its files in the order they are to be had
  (`DlOffer`): what every map shares (`common.npac`), then Uplink whole --
  its maps, the child's families, its tracks -- then the Hazard Course; for
  Opposing Force, Boot Camp. A file the host's card has not got is passed
  over: with no Hazard Course converted, Uplink alone is offered. A match
  offers `common.npac` and the lobby's map, and for Decay its track. What each
  file comes to (a crc32) is worked out while the consoles come, and kept in
  the host's `saves/dlsend/sums`, by length and date.
- **How it is sent.** In pieces, as a map to a console with a card: once for
  all who want it (`FetchFrom::SetList`, `SetFile`). The guest holds a 64 KB
  window of them and writes them in order, 16 KB a frame. A file is in its
  list once it is all written, comes to what the host said, and has been read
  back from the card and found the same, and not
  before: cut off, the copy goes on from the last whole file. A card that
  gets one file wrong three times is not used. A file that
  has changed on the host is sent again, alone.
- **Looked through before play.** What every map shares, and the map, are
  read whole and summed the first time each is played since the program
  began (one just copied was read back already): a map too long for memory
  is read a file at a time, and nothing else would say a block of it is
  wrong. One wrong twice is taken out of its list, so that it is copied
  again when the player joins again.
- **The session of a demo ends with the copy.** Once Uplink is whole it can
  be played, or the Hazard Course waited for. PLAY leaves the host, the
  radio goes off, and the guest is on its own; the host's page ends when all
  who came have gone. The program itself is not kept: to play again, it is
  sent again by the same host, with the keys, and nothing else.
- **The files are encrypted**, so that the card's are of no use without
  their host. ChaCha20 (RFC 8439), a nonce of its own for each file written.
  A key for each content (what is shared, each demo, the matches' maps),
  random, made by the host for each guest and kept on the host's card alone
  (`saves/dlsend/<the guest's radio address>.key`). A session sends the ones
  it needs, and the guest has them in memory only. It is a lock on the
  files, not on the radio: the keys go by it as everything else does.
- **On the card**: `sd:/_nds/dl_hl_nds/<the host's name for this guest>/`,
  a random name, the files numbered (`100.bin`). Each content has a list,
  encrypted, written in two files in turn, so that one is whole whenever the
  power goes. Its head is not encrypted: how much there is and when the host
  was last seen can be read with no key.
- **The player is asked once**, right after which hand: whether the SD card
  may be used. The page stays until it is answered, whatever the host does,
  and the answer is good for every map and demo while the program runs. The
  host's rules say whether it has copies to give (`kRuleCopies`: not a DS),
  the guest says when it is still being asked (Room's `kRoomAsking`), and
  START waits for the answer. Decay is not played without the card: its NO
  says so, and leads back. Files another host sent do not open, and are sent
  again. SD CARD FILES (SELECT in a match's lobby) lists what every host
  left, to be deleted.
- **What goes by itself**: files cut short; the copies of a host not seen
  for 30 days; and, for want of room, the other hosts' oldest, as the
  question says.
- **Play from it.** A map's archive is read and decrypted whole into memory
  as the map loads, checked, and mounted as a bank of the `air:` drive, so
  the loaders are the ones a stream feeds and play does not wait for the
  card. Too long for memory with its files undone beside it (rocket_frenzy),
  its table alone is, and its files are read as they are opened. That is how
  `common.npac` always is. The music is read from the card.
- **In a match** the copying begins in the lobby. The host's Start says who
  loads from a card (its last value, a bit a player), and those are not sent
  the map; one whose copy is not whole yet finishes it, and the others wait
  as they do for any player.
- **A demo's progress** is in `dl_hl_nds/saves/<demo>/`, on the guest's card,
  the files a host would keep, not encrypted: there is nothing of the game's
  in them, and the demo goes on whichever host sent it.
- **None of it is a DS guest's.** libnds's file code is in the child's DSi
  part (`tools/child_fat.py` renames its sections), and libnds asks
  `fat_isdrive()` before any of it; that one is the child's own
  (`source/platform/NoCard.cpp`), and says no until the SD card is mounted.
  Our own code asks `Global::guestCard`. A call that forgets to is no build
  error: a DS runs whatever its heap has there. So a match between two DSs
  is run after any change here.

`./make.sh` builds each net game's child after its parent, and the parent
again with it; CI ships it beside the ROM.

### Overlays

A DS's map heap begins where the program ends (`__end__`), so every byte of
code or static data is a byte less of it. Code only the menus run, and a
buffer only a mounted map uses, are never wanted at once: an **overlay
region** holds one of them at a time, read in from the ROM when its phase
begins. BlocksDS has no overlays; these are the port's own
(`tools/ovl.py`, `source/Overlay.hpp`, since 2026-11-19).

- **The manifest** (`OVERLAYS` in `build.py`) names each region's overlays:
  whole files, or a function or variable put in one with `HL_OVL_CODE(name)`
  / `HL_OVL_BSS(name)`. A region is as large as its largest overlay: the rest
  is what it saves. The manifest may name that one (its *sizer*), and the
  link fails if another outgrows it; region A names none, as which of its two
  is the larger depends on the game.
- **The link.** `tools/ovl.py ld` makes the linker script from the
  installed BlocksDS one, with the regions put just before `__end__` (so the
  report's margin counts them once) and each loaded overlay in a program
  header ndstool leaves out of the ROM's ARM9 image (`make.sh` checks it
  did). An overlay's sources go last on the link line, so the copy of a
  shared inline function the linker keeps is the program's own.
- **The checks** (`tools/ovl.py check`, part of the link, which fails on
  any): the program reaches into an overlay only through a **gate**, a
  function of its own (`HL_OVL_GATED`) that checks the overlay is there or
  halts naming it (`HL_OVL_GATE`); its data never points into one; an
  overlay never refers to another of its region nor loads one; no static
  constructors, exception tables or `atexit` in one; and a sizer that is
  named is the largest. The interrupt walk (`tools/irq-divider.py`) fails a handler that
  reaches a region -- but an overlay's own handler, installed only while it
  is loaded, may reach that overlay (`OVERLAY_HANDLERS`) -- and tells a
  region's overlays apart by their sections, as they share its addresses;
  the families are refused if they would point into one.
- **A library's files** may be an overlay's too, named as the linker names
  them (`*libdswifi_dl9_hook.a:protocol.c.o`; `lib.a(member.o)` in its map).
- **The ROM's own overlay table**: the ARM9 overlay table retail games
  have, after the ARM9 binary and ndstool's 12-byte footer, and one file per
  overlay read from the card (`ovl/overlay_NNNN.bin`), which ndstool makes
  the FAT's first files -- NitroFS's own come after them. A
  zeroed-data overlay has no entry and no file. The files hold the loaded
  bytes alone; their sums are stamped into the program after the link
  (`hlOvlSums`, before its ID, which then covers them). The loader opens each
  by its FAT id once, at start-up, and checks its size; a load is then as
  the pack's. (libnds's `nitroFSOpenById` gives a descriptor without
  NitroFS's mark in its top bits, which `open` adds; the loader adds it.)
  `make.sh`'s `romcheck --mode rom` checks the table, the footer, each file
  and its sum, and that NitroFS's files begin after the overlays'.
  The overlay probe (`tools/hwtest/ovlprobe/`, `make OVL_MODE=rom`) passes
  on a DSi through TWiLight Menu++ (2026-11-21).
- **Or a pack** (`HLDS_OVL_PACK=1 ./make.sh`, as before 2026-11-21:
  `ovl/arm9.ovl` in NitroFS, written by the link) with each overlay's bytes,
  their sums and the program's ID, opened once and checked against the
  program; a load is a seek and a read on that handle, no heap, then the
  caches made to agree, the zeroed data cleared and the sum checked. Never
  from an interrupt (from the table's files neither).
- **Leave checks.** Before an overlay gives its region up, what it holds is
  let go of (or the load refused, or halted on).

| Region | Overlay | What | Size (2026-11-29) |
|---|---|---|---|
| A | `front` | the front end's own: PROFILE's picture (`ProfileViewBody.cpp`), SEND THE GAME (`DlSendBody.cpp`), HOST's and the lobby's work and text, the lobby's map card (`MapCard::show`), the demo server's, ONLINE SETTINGS' pages and `wifi.ini`'s reading and writing (`HL_OVL_CODE(front)`) | 56,800 B |
| A | `map` | the map's archive index (`Global.cpp`'s `mapIndex`) and the display's pictures (`HudDraw.arm.cpp`) | 57,344 B |
| B | `save` | the saves' work (`SaveGameBody.cpp`, with the shared save files' code it brings) | 34,304 B |
| B | `match` (sizer) | a match's scores, vote and end screens (`BottomScreen.cpp`), its vote and next map (`NetGame.cpp`), the host's map picture (`main.cpp`'s `previewPixels`, zeroed) | 38,080 B |
| B | `intro` | the Valve intro (`HudDraw::playIntro`) and the manifest's reading (`ManifestBody.cpp`): at start-up and when the game changes | 7,296 B |
| B | `dlplay` | the radio library's Download Play, code and data (`protocol`, `rom`, `beacon_info` of `libdswifi_dl9_hook.a`): while the game is offered | 13,248 B |

`map` is loaded as a map's archive is mounted; `front`, by its gates, if no
map is mounted (none of it is shown beside one). Leaving `front` closes the
picture and ends a sending; `map` may not leave while its archive is
mounted, and the title lets that go once no level is loaded. The front end
may grow to `map`'s size at no cost to a map; past it, a map pays for it. A switch in a function of an
overlay is built without a table of where its cases are
(`optimize("no-jump-tables")`): that table would be in the program's data,
pointing into the overlay.

Region B is the saves' or a match's: a match between consoles keeps no
saves. `save` is read in by the title's list, a new game, a load and single
play; what is asked every frame or at every map's load (`busy`, `finish`
with nothing being written) is answered from the program, so a match never
reads it. It may not leave while a save is written a step at a time. `match`
is read in by `main.cpp`'s `endScreens` (a match over, or the vote before a
first one, in the lobby), the scores on a match's pause page, each frame of a
vote, END MATCH and the host's map picture; it keeps nothing from one frame
to the next, so it has no leave check, and gives way to `save` whenever that
is wanted. Together they save `save`'s size: the DS map heap's margin went
from 25 KB to 55 KB (2026-11-22). `intro` gives way to either and keeps
nothing; it may call neither (a gate of theirs would put it out of its own
region as it runs), which is why choosing a game, which reads the saves
again, is `front`'s. `dlplay` is read in when an offer begins
(`netlink::dlStart`) and is NetLink's alone; its leave check ends an offer
still going on, and with it the handler of the guests' packets the library
calls from an interrupt. Every `netlink::dl*` reaches it only while an offer
is on, and answers "nobody there" otherwise. The Download Play child has
none: its macros are plain, its gates always open.

A match's exchanges (`hldata::NetLinks`: the host's account and a client's,
8.8 KB) are not the program's either: `NetGame` takes them from the heap
when it hosts or joins -- in the front end, before any map -- and gives them
back when the match is let go; the child keeps its own, static. Asked for
with no match, `NetMatch::host()` and `client()` stop at once. The rules'
family's DS cost counts them (`kDsFamilyBytes`). With these the DS map
heap's margin went from -4 KB to 32 KB, measured again on 2026-11-29.

### Guards, and the crash screen

`source/Guard.hpp`. Added 2026-10-29, after a data abort on a DSi turned out,
with the ELF of that build rebuilt, to be `free()` tripping over a heap
already broken (an archive file being closed: dlmalloc merging with a free
neighbour whose links had been zeroed) -- the culprit long gone.

- **The heap.** Every malloc, calloc, realloc, memalign, aligned_alloc,
  posix_memalign and free -- the program's by `--wrap` (build.py), the
  families' by their link's `--wrap` (build.py) -- goes through the guard.
  - **In every build**, the allocator's own chain is walked at each map load
    (old map gone, new one in) and save: libnds's dlmalloc keeps a size word
    in front of every chunk, chunks follow one another from the heap's start
    to the top chunk, and two free chunks are never side by side. A write
    past a block's end lands on the next chunk's size word, and the chain
    no longer adds up: the game stops on the crash screen with that chunk,
    the word found there and the chunk before it (whose end it was). It costs
    nothing per block. The same walk gives `heapRoom()`, the `room:` line of
    `perf.txt`.
  - **A debug build** (`HLDS_DEBUG=1 ./make.sh`, `HLDS_GUARD_FULL`) adds the
    full guard: a header in front of every block (its size, the address of
    the code that asked for it) and four bytes after its end. Freeing checks
    both; small blocks (up to 4 KB, 32 KB of them in all) are then held a
    while, filled with a pattern that must still be there when they really
    go. A write past a block's end, into one given back, a free of something
    that is not a block or of one twice: the crash screen names the block,
    its size and who asked for it. Cost: 24 + 4 bytes a block and the held
    blocks, 10 to 16 KB on the tightest DS maps, which is why a release
    build is without it.
  - **A development build** (`HLDS_DEV=1 ./make.sh`) has what the
    emulator's tools start and steer the game with: `debug_start.txt` (a
    start, armed, and its `go` walk of the maps), `debug_net.txt`,
    `debug_cut.txt` and `debug_reopen.txt`. A release reads none of them and has none of their
    code: 3.7 KB of a DS's map heap. (The READOUT option, and the `perf.txt`
    lines it writes, are a release's.)
  - NEA's video memory lists take no blocks during play: each
    split of them needs a node, and the nodes come from a reserve of 1,024 set
    aside at start-up (`Global.cpp`; 548 at most were measured, on
    rocket_frenzy on a DSi; not in the Download Play child, whose memory was
    measured without it). One from the heap took 48 bytes and a piece of
    it each time; c2a5e did not start on a DS before.
- **The stack.** Sixteen words at the bottom of the stack's room in DTCM hold
  a pattern, looked at every frame.
- **The crash screen** (in place of libnds's): the build's name
  (`tools/buildid.py`: commit, and `+` the time if the tree was not clean),
  what happened, pc and lr placed (`main`, `dsl+offset`, `itcm+offset`, an
  overlay's `front+offset` -- into its region -- or `ovl?+offset` with
  nothing loaded there), the registers, the code addresses found on the
  stack, the three checks, and what each overlay region holds (`ovl map
  ok`: its code as it was read). An overlay's code written over halts at
  the next map load or save, as a family's does; a gate that finds its
  overlay gone halts naming it, the gate and what was there instead.
  `make.sh` keeps each build's ELFs in `build/elf/<name>/` (the last twelve):
  `arm-none-eabi-addr2line -f -C -e build/elf/<name>/arm9.elf <address>`; an
  address in a family is in its ELF (kept there too) at its offset from where
  the family was loaded. The Download Play child shows the same name (it is
  built from the same tree) and keeps its own in `build/elf/<name>/child/`:
  its `arm9.elf`, `arm9.map` and the families built for it.

## Achievements

Each game has a set of its own:

- Half-Life: the 68 of Half-Life: Legacy (a mod on Steam, app 3619040),
  with the mod's names and descriptions, earned in Valve's own maps;
- Blue Shift: 19 of RetroAchievements' set for the game (made for its
  PlayStation 2 port);
- Opposing Force: the 17 of a player's list on Steam (TheLazyPotato's guide
  "Half-Life Achievements"), with rules of the port's where the list gives
  none.

A game's set is kept for the console in its own folder
(`data/achievements.dat`, `data/bshift/achievements.dat`,
`data/gearbox/achievements.dat`), not one per save: earned once, kept
through every new game, and what counts towards one (500 headcrabs, 250
broken things) adds up across all of them. Each file begins with its set's
own mark, so one is never read as another's. Not in a game between
consoles, nor in a Download Play guest, whose program has none of this.

- **What earns them** is `shared/HlAchievements.hpp`: the file and the
  rules' kinds, and the tracker that applies a set (`AchSet`). Each game's
  table and rules are in a header of its own (`HlAchHalfLife.hpp`,
  `HlAchShift.hpp`, `HlAchOpfor.hpp`), built only into its own program;
  `achSet()` is the one being played. The rules go by map. A chapter is
  done when the way out of its last map is taken into the next chapter's
  first (worldspawn's `chaptertitle` marks those; its `message` is wrong in
  places). The rest is a name used in a map (a button's target, a relay, a
  trigger), a monster killed (by the player,
  for most; with a weapon, a blow or in the head, for some), an item taken,
  or a place stood in. The expansions add:
  - a chapter's end on Hard: Hard as the chapter began and as it ends (after
    a load, the save's skill), or within so many minutes of the save's play
    time;
  - a weapon not used, or no ally dead, from a chapter's start to its end
    with no save loaded in between;
  - a map left with every one of some kinds in it dead (`MapClearRule`:
    judged as the map is let go, with those still standing counted), or with
    someone named still alive (`SurviveRule`);
  - one of each of some kinds killed, in any game: a bit a kind, kept in the
    file;
  - the player's death, of a kind of hurt, in a map; a tripmine of theirs
    set off by them; the player sent away by their displacer.
- **What the game reports** goes through `shared/HlAchEvents.hpp`, a short
  list the logic adds to and the engine empties after each frame: in
  `logicFire` (a name the map's rules listen for, and only when something
  there by that name answered: c5a1's `loser_mm` is still fired at nothing
  after the offer is taken), at a monster's death (`aiTakeDamage`), a
  turret's (`monsterHurt`), a pickup, a break, a soda, a weapon used, a
  tripmine of the player's set off by them, the displacer's other fire.
  `killall` is muted.
- **The engine's half** is `source/Achievements.cpp`: the file read at boot
  and written when one is earned (counts alone at a change of map or the end
  of a pause), the list handed to the logic at each load, and each one earned
  shown on the top screen with a trophy (`TopText::announce`), one at a time.
  The COMMAND line's cheats earn the hidden Cheater and spoil nothing else.
  The pause and title menus have an ACHIEVEMENTS page:
  - a chapter at a time, in the order they are played, then (Half-Life's)
    Uplink, then the general ones (the set's `byChapter`); each game's
    names, texts and chapters are UI text groups of its own
    (`text/ui/ach_*`, `ach_bs_*`, `ach_of_*`; the sheet's own words in
    `ach_ui`)
  - each achievement a row to touch, with its trophy and how far along it
    is; the box under the list reads out the one touched
  - the list slides aside (or < >, L/R) for another chapter, and drags up
    and down when it is longer than the room
  - a slider dragged ticks once where it comes to rest (and on letting go
    before that), not at every step it passes -- the weapon list's rule
    (`hldata::UiSettle`)
  - POP-UPS turns the top screen's pop-ups off: achievements are still
    earned and listed (`settings.dat` version 12)

Where the mod's own maps differ, the original's nearest is used:

- **Hidden places** are boxes, found from what lies in them:
  - Barney's room (c1a2d), the maintenance area's turret room (c1a2a), the
    grenades (c1a2b)
  - the chargers between the conveyors (c1a3a) and by the barnacle (c1a4i)
  - the cache by the lift (c2a2b2), Apprehension's past the grate (c2a3a)
  - the room behind the snark doorway (c3a1)
  - the big lift's foot in Lambda Core (c3a2e)
  - the foot of Interloper's spiral (c4a1e)
  - the scientist on his pillar (c4a3)
- **Signature move** is the room under the stairs in c2a2c, whose wall reads
  RILLER in brushes. No decal is a signature.
- **Defiant** is Barney's telling-off for heading to the test chamber without
  the suit (`hevnotrigger`).
- **Got the Chills** is the wheel that opens the freezer (`freezdor`, c1a2c).
- **Better than a Snake** asks that every tripmine c2a5d lays is still on its
  wall when the lift is called.
- **Owowowowowow!** counts the floor's turret (`monster_sentry`); the others
  hang from ceilings.
- **Marathon** is the Hazard Course, Uplink (hldemo1-3) and the game, each
  to its end, in any order.

**Blue Shift's** chapters end on the ways into ba_security1 (Living
Quarters Outbound), ba_canal1 (Insecurity), ba_yard1 (Duty Calls), ba_xen1
(Captive Freight) and ba_teleport2 from ba_xen6 (Focal Point); A Leap of
Faith begins as ba_teleport2 is come back to from ba_power1, and ends in
ba_outro. Of RetroAchievements' set:

- three are left out: its secret crossbow, its secret Hivehand and its
  Vortigaunt cheat, which the PC's maps have not got;
- **Dishonorably Discharged** is the GAME OVER of Insecurity's maps
  (`reload_game`, fired when one of the player's own side is killed);
- **Hey, Chum.** is the locker broken open in ba_security2
  (`whats_in_the_box`);
- **https://www.injurylawyers4u.co.uk** is a death by a fall in
  ba_security1;
- **Space Oddity** is ba_xen6's way back that fails (`failure_1_loadsaved`);
- **Good, Bad, I'm The Guy With The Gun(s)** is Duty Calls on Hard with the
  crowbar not swung from its start, without a load;
- **I Could Really Use A Beer** is A Leap of Faith on Hard, ended within an
  hour of the save's play since NEW GAME.

**Opposing Force's** list says what to do but rarely how it is judged. The
port's rules:

- **As you can see, you are not dead!** is Boot Camp's end (ofboot4's
  `end`), not its court-martial;
- **No! Stahp! Hack!** is a scientist killed by a blow of the pipe wrench;
  **One Shot; One Kill** counts 15 killed by the Desert Eagle with the last
  hurt in the head;
- **Opposing Force** is a fellow marine (a grunt, medic or engineer of the
  player's side) killed by the player;
- **The One & Only** is Otis (`gleason`) still alive as the player leaves
  of1a5b for of1a6;
- **Foreseen Consequences** is the nuke's casing broken in of2a5
  (`nukeblastmm`);
- **Friendly Fire** is a map left with every Black Ops in it dead, at least
  five; **The Bad Shepherd** one left with every scientist, guard and
  marine of the player's side in it killed by the player, at least four;
- **Follow Freeman!** is the way from of3a1 into of3a1b, Freeman's portal;
  **We Are Not Alone** ("right click instead of left") is the player sent
  away by their displacer's other fire;
- **Natural Born Alien Killer** is one of each of fifteen alien kinds,
  across every game: the bosses, the tentacles and what is born of another
  (shock roaches, snarks) are not asked for;
- **The Good Shepherd** is a chapter played from its start without a load,
  with no scientist, guard or marine dying;
- **In & Out** is the game's end (of6a5 into of7a0) within two hours of the
  save's play.

`test_achievements` tries every rule of each set. With `HLDS_VALVE_DIR`
set, it also checks that every name, monster, place and way is in the map it
is given for (the expansions' with `bshift` and `gearbox` beside it), and
plays a few: the hand dryer, `loser_mm` after the offer, the guard in c1a1.

## Widescreen on a 3DS

On a 3DS, a DS(i) program's screens are shown by TwlBg, a 3DS-side module
loaded from the console's own firmware.

**The wide TwlBg.** TWPatch makes one from the owner's firmware. It shows
the top screen's 256 by 192 pixels at 384 by 240 (×1.5 across, ×1.25 down),
a 16:10 picture. TWiLight Menu++ swaps it in for one launch, and only if two
things hold:

- the ROM is a homebrew marked as able to draw for it, by the game code's
  first letter `W` or ROM version `0x57` (`build.py`: `WHLD`, `0x57`);
- its per-game Screen Aspect Ratio is 16:10.

**Drawing for it.** The game draws through a 1.6 projection
(`NEA_SetAspect`, in the Nitro Engine fork) and keeps the 4:3 picture's
height, so a field of view of 90 shows 101 degrees across
(`Camera::setWide`). The rest follows the projection:

- **cull planes:** worked out in fixed point, with no double-precision
  library, which would cost a Download Play guest 3 KB;
- **crossbow sight:** its planes are widened the same way;
- **crosshair autoaim shift:** follows the wider view;
- **flat pictures drawn in 3D** (loading screen, logo): drawn with a
  horizontal pixel 6/5 of the vertical one, so they cover the same pixels as
  on 4:3.

The HUD's sprites and the 2D menus are stretched with the rest of the
screen, as in retail widescreen patches.

**Knowing which TwlBg is loaded.** TWiLight puts the files back before the
game starts and tells a homebrew nothing. The game asks the 3DS instead,
through TWPatch's **rtcom**: the TwlBg's per-frame hook reads two of the
emulated clock's registers, which the ARM7 reaches through the clock's
serial port with commands sent high bit first. The ARM7 does this once at
start, before the sound (`arm7/source/Rtcom.cpp`):

1. TWiLight's MCU test (register `0x71` does not keep a write on a 3DS). It
   runs in DSi mode only: a DSi's or a DS's clock is a real chip and is
   never sent rtcom commands.
2. An unknown command, which a TwlBg with rtcom answers `0x82`.
3. An upload of `Peek11.s`, 88 bytes of ARMv4 that the ARM11 also runs.
4. A read of the top screen's window edges at `0x1ED02218`/`0x1ED0221C`
   on the ARM11's side: 320 pixels wide on the plain TwlBg (measured on an
   Old 3DS: `0x28`..`0x167`), 384 on the wide one.

The answer goes to the ARM9 once, on `FIFO_USER_02`. The screen setting's
"auto" follows it, and "4:3" and "16:10" override it. The probe that found
all this is `tools/hwtest/rtcom`. The wide TwlBg's window has not yet been
read on hardware; the 384 comes from TWPatch's source.

## Blue Shift and Opposing Force

A card may hold Half-Life's two expansions beside it (`shared/HlGame.hpp`
lists the three games: their folders, their first maps, their colours, and
which is a DSi's only). Blue Shift is played on a DS too; Opposing Force
is a DSi's only, and the installer does not offer it for a DS.

**The converter** is given the expansion's own folder (`bshift`,
`gearbox`) and reads it as the game does: a file the expansion has is its
own, one it has not is Half-Life's from `valve` beside it (and a
translation's before either: `gameFolders`). The WADs a map names are found
the same way, so Blue Shift's own `halflife.wad` is the one its maps get.
Its maps are only its own, never Half-Life's. An expansion's title has
no animated logo but its own, and its menu picture is its own: Half-Life's
wide one is not taken from `valve` for it. A game whose menu picture names
it already (They Hunger's: `GameInfo::menuHasTitle`) has no logo laid over
it. The title plays the game's start-up music, `media/gamestartup.mp3`,
round and round while it is up (cooked as track 99, which no map can ask
for, and kept when the music no map starts is cleared off the card).
Steam's Half-Life has none, and its title never plays any
(`titleHasMusic`): the PlayStation 2 version's was once converted into the
same folder, and cards from then still have it.

**On the card** Half-Life's files are in `data/` as they always were;
an expansion's are in a folder of its own under it, `data/bshift/` or
`data/gearbox/`, laid out the same way: its own `common.npac`, maps,
music, intro, saves and manifest. The manifest says which game it is
(format 7; a format 6 manifest is Half-Life's). What is the console's
rather than a game's -- the settings, `perf.txt`, `server.ini` -- stays
in `data/`. The stage has a folder for each game too, so that two games'
files of the same name (each has its own `v_9mmhandgun.mdl`: its own hands)
never take each other's place. Half-Life's PlayStation 2 version is in
`data/ps2/`, beside the PC's (`cardFolder`, `HlGame.hpp`).

**On the console**, each game is a ROM of its own (below), picked in the
launcher: its program plays that game alone, fixed when it is built
(`hldata::activeGame` is a constant there, a variable only in the converter
and the host suites). There is no choosing on the console and no CHANGE
GAME; QUIT goes back to the launcher. Opposing Force's ROM started on a DS
stops at once and says it needs a DSi or a 3DS. The settings' `lastGame`,
from when one ROM held every game, is still read and written back, so the
file stays the same. Blue
Shift has no matches between consoles; Opposing Force's demo is its Boot
Camp (SEND DEMO), Blue Shift has none; each has achievements of its own
(Achievements), and its display and menus are in its
own colour: Blue Shift's blue, Opposing Force's green.

**One ROM a game** (being made, December 2026). `build.py` builds
Half-Life's program at the top of the tree, and Blue Shift's and Opposing
Force's in `roms/bshift/` and `roms/gearbox/`: folders of links to the
tree's sources, so that each has a build tree of its own, as `child/` has.
`./make.sh` builds all three, one after another (`HLDS_GAMES=bshift`, for
example, builds one), as `blue-shift-nds-port.nds` and
`opposing-force-nds-port.nds` beside Half-Life's. Each is a program of its own (`HLDS_GAME`, its game's
number), with its own families built against it, its own title and game
code (`WHLB`, `WHLO`). The converter can carry every game's (CMake's `HLDS_BUNDLED_ROM`,
`_BSHIFT`, `_GEARBOX`, `_HUNGER`, `_DECAY`). It puts a game's ROM on the card with that
game's data, and only for a game being installed: Half-Life is not needed
for an expansion, and a game left out is left as it is on the card. Opposing
Force's is never put on a card for a DS. An expansion's ROM left on a card
without its game's data is removed. CI builds each game's ROM in a job of
its own, and the converter it makes carries them all. Half-Life's ROM no
longer has the expansions' families.

Code of one game's only is compiled into that game's program alone:
`#if HLDS_WITH(OPFOR)` (`shared/HlGameBuild.hpp`; also `HALFLIFE`, `SHIFT`,
`NET`, `ACHIEVEMENTS`). The converter and the host suites are built with
every game. Half-Life's Download Play child counts as Half-Life's, so what it left
out before -- Opposing Force's kinds, weapons, sounds and sides -- is what
Half-Life's and Blue Shift's programs now leave out too. `HLDS_CHILD` is
kept for what a console with no card lacks. A save and the settings are the
same bytes in every program: `test_gameflags_*` builds the shared code each
game's way and compares what each writes. Each game's program has the
families of its own maps (`kGameFamilies`, `shared/HlLevel.hpp`, the same
as `build.py`'s): a map that needs another is another game's, whose kinds
are not in this program, and is refused before anything of it is read
("Map made for another game."). `test_gameflags_*` checks that the kinds a
program leaves out are exactly those of the families it refuses.

**Opposing Force's night vision** takes the lamp's place: the same switch,
battery and sound, and no beam (the world keeps the lamp's room for itself
then: `HudDraw::lampAlight`). The game lights everything within 400 units of
the player (`EF_BRIGHTLIGHT`, added to what is lit already) and adds a green
over the whole screen: a pale green picture, near walls washed out bright.
The console has no light for its walls; three things of its own do it
(`shared/HlNightVision.hpp`):

- Toon shading (`WorldDraw::nightVisionToon`): a texel is drawn times the
  toon table's entry at its vertex's red, how lit it is. The entries are
  green, with half as much red and blue, rising with the light: the world
  in pale green, as lit as it is. Everything drawn with `polygonMode()`,
  and the sky, goes through it; a hologram's own table waits.
  Highlight shading was the first way: its entry is both multiplied and
  added, so an entry of 0 draws black on a console (melonDS does it
  otherwise and shows no fault: tools/hwtest P7).
- The fog, the other way round (`WorldDraw::nightFog`): a pale green, most
  at the eye and falling to none at 400 units: the light the game adds,
  less with distance. A fog the player has chosen keeps the hardware's fog,
  without it.
- HudDraw's wash: twelve sprites of a green grain added over the screen,
  their fifteen colours new each frame, and turned another way each frame.

The display's glows, which are 2D sprites the table never reaches, take
the same green (`hldata::nightGlow`). Models near the player are lit by
emission (`ModelDraw::nightShade`), which raises their red and so their
entry. None of it costs a polygon or a CPU pass over the picture; the DSi's
DSP has nothing to do in it.

Games between consoles are Half-Life's and Opposing Force's
(`HLDS_WITH(NET)`, below). Blue Shift's program has no matches, no Download
Play and no online play: no `net` or `online` library, no `match` or `dlplay`
overlay, and none of the radio library. Their `NetGame` is
`net/NetGameOff.hpp`: the same calls, each question answered false when the
program is compiled, so whatever asks -- the game, the display, the menus --
leaves the rest out. It holds no match: a call for one outside
`HLDS_WITH(NET)` fails at the link. `net/NetOff.cpp` answers the radio's,
the voices' and SEND THE GAME's calls with nothing, and PROFILE's model and
the lobby's map card (`ProfileView`, `MapCard`) are empty classes. The
menu's pages of matches, the lobby, PROFILE and ONLINE are not built:
`Menu::onPage` is false for a page its program has not (`Menu::built`).
Blue Shift's DS has
about 145 KB more for a map than when it carried them.

**Opposing Force's matches** are Half-Life's, with the game's own maps,
people and weapons, and a mode of their own: Capture the Flag.
- **Each game apart.** A game's radio beacon carries an id of its own
  (`NetLink.hpp`'s `kGameId`), so a console hears only its own game's
  hosts. Online, a room's card says its game (`NetRoom::game`, beside
  whether guests are let in), which the relay reads: a console asking for
  the rooms says its game and is given that game's alone (`List`'s byte),
  and one asking into another game's room is refused (`Join`'s byte,
  `RelayRefuse::OtherGame`). An older console that says no game is listed
  every room and filters them itself. A host sends files from its
  game's own folder, and offers its own demos: Half-Life's ROM the Hazard
  Course and Uplink, Opposing Force's its Boot Camp (ofboot0-4, the air
  group `bootcamp`).
- **The maps.** The installer keeps the deathmatch maps (`op4_*`) and the
  Capture the Flag ones (`op4ctf_*`, and `op4cp_park`, whose points are
  held rather than flags taken) as Opposing Force's multiplayer part,
  sent through the air groups under `data/gearbox/air/`. op4cp_park runs
  on its own map logic: a point's trigger (`LogicKind::CtfGeneric`) fires
  for a player of its team, and its clock gives the holders their points,
  which only the host's count. Its pictures on the screen
  (`ctf_hudicon`, `LogicKind::HudIcon`) are the place names, coloured by
  holder: the converter cuts them into the map's own sheet
  (`hudicons.htx`), and the host says which is shown in each slot (the
  `Icon` event), so every console shows what the scores are counted from.
  They are drawn as flat quads in the 3D pass, with the 640 display only,
  as the sniper's sight is: the display's sprite sheet has no room left.
  A player is seen
  as one of Opposing Force's own characters (`HlCharacters.hpp`, from the
  game's `models/player/`).
- **The weapons.** Each of the game's guns is heard on the other consoles
  as itself; spores, the displacer's ball and the penguin's burst are seen
  and heard by all. The penguin is a weapon of its own (`weapon_penguin`,
  a snark's ways). A map's `game_player_equip` is what each life starts
  with (`LogicKind::PlayerEquip`, for one team or for all); without one,
  the crowbar and the pistol. The displacer's second trigger takes its
  player to one of the spawn spots, not to Xen, and its ball sends whom it
  hits to one, rather than killing them.
- **Capture the Flag** (`kNetModeCtf`): a match on an op4ctf_ map is
  that, whatever was chosen. Two teams, Black Mesa (1) and Opposing Force
  (2), each come in at their own `info_ctfspawn` spots with their own
  equipment; a player whose character is not their team's is seen as one
  of the team's.
  - The flags (`ActorKind::CtfFlag`, on a `CtfBase` stand) are the host's
    to decide, as a pickup is (`netCtfHost`): an enemy who touches one,
    at home or lying, takes it; its own team, touching it where it lies,
    sends it home; its carrier, at their own stand while their own flag is
    home, captures it. It falls where its carrier dies or leaves, and goes
    home after the map's time. Each change is a `Flag` event to all.
  - The team with more captures wins; the frag limit counts captures, no
    higher than the map's own (`item_ctfdetect`: its return time, power-up
    time and limit).
  - The power-ups -- regeneration, portable HEV, long jump, backpack,
    accelerator -- are carried one at a time, until death: the first two
    give health or armour back, a point every 250 ms up to 150; the
    backpack fills the ammunition every five seconds; the accelerator's
    hits take half as much again. A dead carrier's comes back after the
    map's time at one of its `info_ctfspawn_powerup` places, chosen by
    the host.
  - The display, in its bottom row between armour and ammunition: each
    team's badge, where its flag is and its captures; the power-up held
    over the health. Its pictures are cooked from the game's own
    (`ui/ctf.128x32.htx`, from the pieces its `hud.txt` names).
- **The mortar** (`op4mortar`, `shared/HlOpforMortar.hpp`: in of6a2 and
  op4ctf_mortar). It is a record of the map's logic (`LogicKind::Mortar`:
  its settings, whether it is on) and the model of the same name
  (`ActorKind::Mortar`, its gun's two angles the model's controls). Its
  wheels (`func_op4mortarcontroller`, `LogicKind::MortarWheel`: one for
  the height, one for the side) turn the gun while USE is held, three
  degrees each 60 ms at most, the other way once let go for half a
  second; using the mortar fires it, as its map's button does. Set to aim
  by itself, it turns three degrees a tenth of a second toward the player
  while they are in its range, and fires as hard as it takes to reach
  them. Its shell falls as a grenade does, whistles once on its way down,
  and bursts at twice a rocket's damage, with a shake as it fires.
  In a match no mortar aims by itself: whoever turns a wheel sends where
  the gun points (an `Aim` event, ten a second at most), and a mortar
  used fires on every console, but only the shell of the console whose
  player used it hurts; the others' are only seen and heard. A console
  that joins late sees the gun as the map set it until someone turns it.

**Blue Shift's own entities** are a family of the game's (`shift`,
`shared/HlShift.hpp`), loaded with every Blue Shift map (5 KB of a DS's
heap, counted in its maps' DS cost):
the core reaches them only through `expansionHooks`. Its armour
(`item_armorvest`, 60; `item_helmet`, 40; for someone in the suit, up to
100) and its batteries (20 at every level, its `skill.cfg`'s only
difference); its map rules (`game_counter`, `game_counter_set`,
`trigger_playerfreeze`); its warp balls (`env_warpball`: a green flare and
glow for 1.9 s, lightning striking the world within its radius, a shake, its
sound, a shock at its middle); and a `monster_generic` of spawnflag 8 that
turns its head to whom it talks to. Rosenberg is a scientist with twice the
health whom the player cannot provoke; his voice is the converter's: in his
one map, where he is the only scientist, the scientists' lines are his
(RO_). The level format is Half-Life's (76).
Its controllers fly by the map's air nodes (`info_node_air`: see Finding
the way), as Half-Life's do. A `func_monsterclip` stops only the monsters
the map marks for it (their spawnflag 4, or their monstermaker's 8) and lets
the player through, in this game's maps and in Half-Life's (soldiers,
leeches, roaches).
On a DS without a Pak, 34 of its 37 maps fit with room for their sounds
(cooked 2026-11-29); ba_canal2 and ba_power1 are short of the heap even
with every cut, and ba_power2 has less than the 128 KB floor for its sounds.

## Decay

Half-Life: Decay's twelve maps, from its PC
version's folder `decay` beside `valve` or from the PlayStation 2 disc
(below), are a game of their own (`kGameDecay`, `roms/decay/`,
`HLDS_WITH(DECAY)`), a DSi's only. The installer offers it only if it has its
program, which CI builds into it. Its families are the bosses', the
soldiers' and the matches'; what only its maps have is in the program itself
(`shared/HlDecay.hpp`), not in a family of its own.

Most of what its maps call by names of their own is made one of the port's
own entities as they are converted (`decayEntities`, `EntityCook.cpp`), so
the console knows nothing of it:

- `env_warpball` lets monsters in out of a ball of light. It becomes a
  monstermaker, whose target is a warp ball of its own; that ball fires what
  the map wanted fired.
- `info_player_coop` are the two players' places, the first player's first;
  the map's other starts were for trying it alone.
- `env_model` and `object_model` are scenery, held in their sequence. They
  stay where the map has them (`PosePart::Hangs`): a pipe under a ceiling, a
  book on a shelf. (What the first game leaves about as a model, its dead, is
  let down onto the floor instead.)
- `monster_modeltrain` (the helicopters over dy_dampen) is a model that is
  only seen, and a `ModelTrain` record that flies it from the first place of
  its path to the second and back.
- A light that is out a second after it is lit is left out.

- The parts of `env_mirroredlaser`, of the slave's collar and of the flyer
  that are beams become beams by a name of their own, which the console puts
  in place each frame.
- The corners a sprite's route is laid with are a track train's in these maps,
  and become a `func_train`'s, as `HlSpriteTrain.hpp` goes by.

New kinds of record: `TriggerRandom`, `TriggerBit` and `BitCounter`,
`EyeScanner`, `MissionEnd`, `ModelTrain`, and those of the pieces below. A mission's end holds the
player, fades, and goes on to the next mission, or begins the same one again
if it was lost. The wall units for health and the suit are models here, not
brushes, so what USE finds is the record's own box.

Those models move (`HlUnits.hpp`). A charger wakes for a player within 64
units, unfolds its arm, turns it to them, holds it out while USE is held, and
folds it away when they leave. The health one's tank sinks as it empties; the
suit one's arm has an arc between its prongs and two rings that turn. Empty, a
charger is dark and wakes for nobody. An eye scanner opens while it looks, and
shows its three pictures in turn. What USE gives, and when, does not go by any
of it. The clip a unit is in is all it remembers, so a save keeps nothing more;
and of two consoles the host's picks the clips, while where an arm points and
how full a tank is are worked out on each. The tank and the suit one's pane
are models of their own, seen through. The classic pack has Half-Life's still
chargers for these and plainer eye scanners, so all six models are always the
mod's own. A unit is ranked with what there is to pick up (`poseIsUnit`): in a
full frame it is drawn more simply, never left out. It had the rank of a body,
and a crowd could take it off its wall. An eye scanner's plate is 28 to 72 over
its place, and so is its box, which USE and the brackets go by; the PC mod's
maps converted up to v0.8.1 have it by the floor (`usableBox` mends them).

Some of the game's own entities do more in this mod, and its missions hang on
it. All of these are under `HLDS_WITH(DECAY)` and the game being Decay:

- A `multi_manager` with flag 2 takes away what it names, each at its time,
  and uses none of it (`kLogicTakesAway`). Nine of the twelve maps have one.
- A door that stays where it is sent, told to open or to shut, does nothing if
  it is so already.
- A wheel fires its `endlocktarget` when it is let go of all the way round, and
  stays there. The end of dy_dampen hangs on three.
- A monster that is let in touches the triggers it falls into.
- A pushed box meets a trigger with the first 64 units of it, as the engine's
  own hull does; and a door that comes down on top of a long one does not hold
  it. (That last is this port's, so that dy_accident1's cart cannot be stuck.)
- A second use of an eye scanner does not break off its look at the one it
  knows. (This port's too: in the mod it does, and the door stays shut.)
- A turret whose `TriggerCondition` is 4 fires its `TriggerTarget` when it is
  destroyed, and only then: not as it comes out or goes back in.

In dy_lasers, dy_fubar and dy_outro the two wait for each other in a black
room, and are let out to `levelstart1`. The converter gives those maps an
`info_intermission` there, or at the map's camera, for the lobby's picture.

`test_missions` plays each mission through, from its start to its end, with two
consoles' worth of the game and the link between them (`MissionPlayer.hpp`): two
players who look for what can be reached, press, shoot, push and ride it until
the mission is won. A few steps of each map are told to them (`kSteps`). It
needs the game's files. It shows that a mission can be won, not that it plays
well, nor that a console draws it in time.

Dr. Keller and Dr. Rosenberg are scientists with a mark each (`kPerson*`),
a guard's health and voices of their own (`kVoiceKeller`,
`kVoiceRosenberg`), which may be in a map beside other scientists. What they
say of being hurt has no line in the game's `sentences.txt`: the converter
makes one of each sound. A mission is lost as soon as one of them is hurt,
by the maps' own triggers.

The PC version's models are the game's high-definition ones: twice the
triangles of the older kind, and up to four times. The players' "Classic" pack
for it brings the older ones back, in a folder `decay_addon` beside `decay`,
where the game itself looks first when it is let use add-ons. So does the
converter (`addonFolder`), for every file, unless it is told not to: a box
under Decay in the installer, `--no-addon` for `hlds-convert`. The installer
converts the maps again when that choice changes, or when the pack comes, goes
or changes. The stage then starts again empty (`startStageOfAddon`), and the
common archive lets go of what it had once every map is made again: some files
are made only with the pack, or only without it, and would stay. Another game's add-on is left alone, as it may be
there for a finer picture. The pack has its models' animations in the game's
order but gives some another name (`attack3_1`); each takes the name it has in
the model it stands in for (`nameSequencesAs`), which is what the game and the
maps ask for.

Half-Life, Blue Shift and Opposing Force have such finer models too, in a folder
beside each (`valve_hd`, `bshift_hd`, `gearbox_hd`: `hdFolder`). They are used
only when asked for: a box in the installer, `--hd-models` for `hlds-convert`.
Their models alone are taken, and an expansion without one of its own takes
Half-Life's. They have twice the triangles, so they are thinned to cost what the
games' own do (`ModelLean::hd`): on a DS 350 at most, on a DSi a quarter more
than the model they stand in for when near, 850 at most, or 900 in hand. Both consoles have them or neither, as a
map has one skin for each model. One that lacks an animation the map plays (the
scientists' crash) leaves its place to the game's own on that map.

The high-definition people list coarser versions of each part (`..._LOD1`) as
more choices beside it, and the pack the same part over again in their place.
Taken as choices, the guard's pistol was one of his holster's versions. So they
are gathered under the part they belong to (`gatherVersions`), and the guard's
gun is holstered, drawn or gone, 0, 1 and 2, as in Half-Life. The versions were
made by hand and keep what a simplifier loses, a collar or a badge: each level
is thinned from the coarsest one that has triangles enough.

They have two to four thousand triangles, where Half-Life's have six to eight
hundred. A quarter of that, the rule for other models, was up to 965 for a
person near the eye, and a pass draws 1200 of models at most, the weapon in
hand (up to 1390) included: two people and a pistol, and the walls were left
out. So one of more than 750 has levels of its own: 500, 300 and 180 for one
who talks (`kHeavyTalking`; under 500 the doctors' coats open at the back), and
400, 240 and 150 for the rest (`kHeavyLevels`), who come four at a time. In
place of the original above them, which no frame had room for, is one of 750,
or 600 for a weapon in hand. A talking head counts double when they are shared
out, and a soldier's mask three times, or he loses his goggles.

### Its two doctors

Keller and Rosenberg are who the missions are about, and in some maps each is
a `monster_generic`, which is drawn as furniture is: the first left out of a
crowded view. The converter marks them (`kGenericDoctor`), and they are drawn
as people are. Before one is taken to be behind a wall, one more line is
looked along, to the face.

Keller's wheelchair is 44 loose pieces and as many triangles as the person in
it, and a simplifier cannot take a loose piece away: thinned as one, the chair
kept what it had and the person paid. So each has a budget of its own
(`chairLevels`, `ModelCook.cpp`): the smallest pieces of the chair go first and
the wheels stay. His head has one too, as he is there to be listened to: with
the body's it lost its eyes before the hands lost a finger. The mod's model is
3092 triangles, more than a frame has for people, and was never drawn whole. He
is made from its coarsest version, which at 850 is also what he is when near,
and the chair from the one before that, as the coarsest chair is open on its
right side. Its textures have a third of the texels for their size, and the
person the rest.

### Its textures

Decay's maps are crowded with models that have large skins, so their textures
are planned by rules of their own. The PlayStation 2 disc's Half-Life and any
game converted with its high-definition models have the same crowd and the same
rules (`tight` in `Converter.cpp`). The weapons' rule and the sharper signs are
Decay's alone. Other maps come out as they did:

- The budget is what banks A and C hold less what the console was measured to
  keep of them (`kDecayTexelBudget`). The player's skin is not counted, as it
  is in Bank D; the weapon in hand is counted twice, for its two slots.
- A map holds only the weapons it gives of itself (`weaponsOnMap`): lying
  there, in a crate, handed out at the start, or left by a guard or a soldier.
  Any other is loaded when it is taken up, as a weapon always could be.
- Colours are counted by what is seen all round, as sizes are, and not by the
  PVS. Skins of 64 by 64 or less have 128 colours at most, and the larger ones
  give up half of theirs before the walls go with fewer.
- A side of the sky that is all one colour is cooked at 16 by 16. Three maps
  have a sky that is only black.
- Seven signs and dy_dorms' map of the tram have a finer copy
  (`kSharpTextures`). dy_dorms' own signs have none: with those too, what is
  wanted round them no longer fits, textures take each other's place every
  frame, and walls are drawn flat.

Textures that look nearly alike were measured too, to be cooked as one: true
copies save nothing in any map's worst view, and loose ones, which join pictures
that are not the same, under 3 percent on nine maps of the twelve. So nothing is
merged.

### The pieces only one mission has

- **The lasers** (dy_lasers, `HlDecay.hpp`). A `MirroredLaser` goes from
  mirror to mirror (`LaserMirror`) for as long as each is turned to send it
  on; its beams are placed again only when a mirror or its colour has changed.
  Each `LaserColour` that is on adds its colour to it. The host says which
  mirrors and colours are on, and each console works out the beams.
- **The flyer and the emitter** (dy_fubar, `HlDecayBoss.hpp`). The boss flies
  its route as an Apache does and strikes what is under it with two beams:
  the players, and the emitter it goes for. That one (`FocusEmitter`) is an
  actor, whose lens turns to the `EmitterTarget` it is told of.
- **The displacer** (dy_dorms, `HlDecayWeapons.hpp`) is not Opposing Force's:
  its ball takes nobody away, but hurts all round where it lands, and the
  other trigger takes each player to a place in Xen of their own
  (`info_displacer_xen_target`, by its `player_index`). A weapon the map
  leaves for one of the two can only be taken by that one.
- **The end** (dy_outro). Each player looks through a camera of their own: the
  partner's is the host's to choose, and told as it changes.
- **The alien slaves** (dy_alien). Its world says its players are slaves
  (`slavecoop`): the converter marks its `PlayerEquip` record and brings the
  slave's player model and hands, and `slavePlayers` is set as the mission
  starts. They have their own hands and nothing else (`kWeaponVorti`): claws,
  which give back health as they strike, and a beam that is charged for a
  second at least and three at most, through as many as ten. No suit, so no
  charger works for them, and nothing that lies about is taken. Their display
  is a sight that says how far the charge has come, and a bar of health
  (`HudDraw::drawSlave`; its pictures are in the map's archive).

### Two players in a mission

A mission is a match of two with the monsters left in (`NetMatch::coop`). The
host runs the map: monsters, scripts, triggers, doors, items. The partner's
console runs its own player only -- walking, weapons, what hurts or pushes
whoever stands in it -- and shows the rest as the host tells it
(`LogicWorld::guest`).

- **Whom a monster is after** (`HlCoop.hpp`). The monsters' code knows one
  player, `kAiPlayer`. The host keeps a second `PlayerState` for the partner,
  and each monster *minds* one of the two: for its turn that one is "the
  player", and the other is an actor like any other. One that is after
  somebody goes on minding them; any other minds whoever living is nearer.
- **What the partner is told** (`HlCoopSync.hpp`). A block at the end of each
  of the host's frames holds the actors, movers and shots that differ from what
  the partner last said it had, the nearest first. What does not fit waits for
  the next frame. Nothing is said of what is at rest and known, and all of it
  is said anew to a partner who comes in late.
- **Blows and hits** (`HlCoopGame.hpp`) are events that arrive once and in
  order. A monster's blow on the partner is worked out by the host and taken
  by the partner's own console, armour and push included; the partner's hits
  on a monster are claims that the host carries out.
- **What the partner's hands are on** goes to the host with each of their
  frames: a box they walk into, or one they pull or a wheel they turn with USE
  held. The host moves it. A door, a lift or a train is stopped by either
  player (`detail::partnerCaught`: the partner's place is a little old and
  rounded, so a box they push is not taken for one they are caught by).
- **Triggers for one of them.** A trigger or a teleport can be the first
  player's, the second's, or want both inside at once (`kForFirst`,
  `kForSecond`, `kForBoth`; the converter reads them off the map).
- **The map's hold on a screen** -- its messages, fades, shakes, cameras, a
  track of the music, a player held still or stripped of all they carry -- is
  told the partner as it begins (`CoopScreen`), and runs on by itself there.
- **Out of touch** (`CoopHold`). A console that has not heard the other for
  half a second runs no step of the mission until it does, and says so in its
  frames, so that the other stops too when only one way of the link is down.
  `NetGame::heldTick` is called in the place of `Game::frame`: the link, the
  menu and who comes and goes, and nothing of the map. What was said of the map
  meanwhile waits in its order (`NetInbox::takeIf`).
- **Coming back** (`HlMission.hpp`, `NetMission.cpp`). A link that is lost
  altogether leaves the host standing still for as long as it takes
  (`CoopHold::waiting`). As a mission begins the host tells the partner a
  secret, which the partner keeps on its card (`mission.key`) and says
  whenever it joins: a console whose secret is another, or by local wireless
  one with another radio address, is turned away. The right one is sent the
  mission as it stands: a save's bytes, and the partner's place, health and
  what they carried, which their console tells the host as it changes
  (`CoopCarry`). It loads the map, lays the state over it and says what its map
  now comes to (`Game::stateDigest`). If that is not the host's own the mission
  is sent again, three times at the most, and never goes on unlike. Then both
  go on together. A mission does not begin with one player either: the host
  waits for the partner's map, and goes back to the lobby if they are gone.
- **Checkpoints** (`CoopCalm`, `MissionSlots`). The host makes one at a quiet
  moment that has lasted three seconds: both alive and on their feet, nobody
  after either, nothing in the air, no camera, fade or script with a hold on
  them. The first comes as the mission begins, the others three minutes apart
  at least, and only if one of the two has got somewhere since. It is the same
  bytes as a partner coming back is sent, numbered. Each card has two files
  (`mission.0`, `mission.1`) written in turn, so that a console switched off in
  the middle of one still has the other. The save thread writes the host's; the
  partner fetches it while they play, a piece a frame, and writes its own.
- **Going back.** A mission lost begins again from the last checkpoint. Lost
  three times running, each within twenty seconds, it goes back to the one
  before, and then to the mission's start (`deathChoice`, the campaign's rule).
  The host's `Start` says which checkpoint; the partner reads it from its own
  card, or is sent it. Both lay it over the map and compare what they come to:
  unlike, the mission begins from its start.
- **Continue mission.** After giving up, a lost host or a console switched
  off, the host's lobby offers its card's last checkpoint (the first row of
  MATCH), and START goes on from it. The partner says in the lobby what its own
  card has (`CoopOffer`); one made later than the host's is said on the host's
  screen, and chosen, it is sent up in small pieces (`DemoUpSender`) and
  becomes the host's last. A mission won takes its checkpoints off both cards,
  and one still on its way to the partner's is let go.
- **The end.** Either player's death sets off the end the map has for it
  (`coopDied`): the mission is lost, on both screens, and nobody comes back
  into it. The host then takes both consoles to the lobby and on, to the next
  mission or to this one again (`NetGame::missionOver`, `missionLost`). The rules are the
  campaign's, whatever the host has set for its matches: falls, the lamp,
  weapons taken. What lies about is taken once, by whoever comes first, and a
  wall charger does not fill again.
- **Grades** (`HlMissionGrade.hpp`). A mission won says how each of the two
  did: the damage they took, before their armour; the monsters they killed;
  how many of their shots hit something other than the map. Each is an A to a
  D by the figures of the map's own end, and the grade is the mean of the
  three, a whole number (two A's and a C are an A). A console counts its own
  player's damage and shots (`MissionTally`); the partner's come to the host
  with what they carry, and the host counts the kills. All of it is in a
  checkpoint, so that what is played again is not counted twice. The host
  works the grades out and tells them, and both consoles show the same page
  until the host goes on.
- **What was won** (`MissionBook`, `missions.dat` on each card): the missions
  done, and the best grade of each player in each. A mission opens the one
  after it; the bonus opens once both have an A in all nine that are graded,
  not always in the same go, nor with the same partner. It is looked at after
  each mission.
- **The lobby** has the missions in place of a match's settings, with what
  each is about and why one is locked: the host's card says so. The host
  plays Gina and whoever joins plays Colette, unless either of them changes it
  there. Each has a colour of their own,
  for their display too (`decay::kSeatColour`).
- **Which woman, apart from which console** (`NetMatch::seat`). Console 0 is
  the host's; seat 0 is Gina. The two are the same unless the rules say they
  are changed over (`kRuleSwapped`): where each begins, whom a trigger is for,
  colours, bodies, deaths and grades all go by the seat. In the lobby the
  Character row changes them over, from the host's page or by the partner's
  asking (`NetEventType::CoopSeat`), until START. A mission gone on with keeps
  the women of its checkpoint.

### A mission played by one

NEW GAME is the host's page with no radio (`NetGame::hostSolo`). The mission is
the one two consoles play, with its checkpoints, results and grades, but the
host has nobody to tell: no blocks, no waiting for a partner, and the pause
menu holds the game.

- **The other woman** (`HlCoopSolo.hpp`) is the host's second `PlayerState`,
  kept from frame to frame instead of made from what a console says. The map's
  tick is run once, for the player. `coopSoloStep` then does for her what her
  own console would: she falls, rides lifts and trains, and is hurt, pushed and
  sent off by the places she is in. Standing still on something still, she is
  moved every 60 ms only, and of the brushes only those placed since the last
  frame are looked at (`LogicWorld::Coop::placed`).
- **She never walks, but defends herself** (`detail::soloFight`). Five times a
  second she looks for the nearest monster that is already after either of the
  two, with a clear line to it and nobody of theirs on that line. She turns to
  it and fires with `weaponsTick`, from her own rounds. She uses nothing that
  explodes, and leaves alone what has not noticed them and what a scene has
  hold of. Her kills and shots count for her grade.
- **Changing over** (`coopSoloSwitch`, `NetGame::soloSwitch`) is done between
  two frames, when the think worker holds nothing. The two `PlayerState`s, what
  they carry, the view, the lamp and the counts change places, and every
  monster goes on after the woman it was after. It is refused while either is
  dead, and during a camera, a fade or a scene that holds the player still.
- **Its button** (`kActionSwitch`) has the spray's place in the settings, as a
  mission has no spray, and SWITCH the spray's place on the touch screen. It is
  Select unless the player chose another; the lamp is then the touch screen's
  (`soloKeys`). With two players Select is the lamp's.
- **The display** has her name and health at the top left, in her colour, red
  when low.

Development builds: `HLDS_COOP_BENCH=1` measures what a second player costs
the host, and `test_coop` plays the real maps between two consoles over a link
that loses one frame in ten. In `data/`, `debug_lose.txt` (seconds, one for
each time the mission begins) loses the mission, or on the partner's card
forgets its checkpoints; `mission.txt` says what became of them. `debug_fire.txt` has
lines of a second and what is done then: a name the host's map is told of,
`@ x y z yaw pitch` to be put there, `god`, or `attack`/`attack2` and how many
tenths of a second that trigger is held.

## The PlayStation 2 disc

Half-Life's PlayStation 2 version, and Decay, which was made for it, are read
from its disc: an image of it (`.bin` with its `.cue`, or `.iso`) or a folder
with its files. It is known by what is in it, `VALVE/PAK0.PAK` with that
console's maps, not by its number; only the American one has been tried.

All its files are made into the PC's kinds once, in the converter's cache,
`valve` and `decay` side by side (`unpackedPs2`, `Ps2Disc.cpp`), and
everything after that reads them as it reads any other copy:

| On the disc | Made into | |
|---|---|---|
| `.PAK`, plain or packed whole with zlib | files | `Ps2Disc.cpp`, `Inflate.cpp` |
| `.bs2` maps, the engine's structures as they are in memory | `.bsp`, with their textures inside | `Ps2Map.cpp` |
| `.dol` models | `.mdl` | `Ps2Model.cpp` |
| `.spz` sprites, `.psi` pictures, the marks | `.spr`, `.tga`, `decals.wad` | `Ps2Picture.cpp` |
| `.vag` music | `.wav`, by the PC's names for the tracks | `Ps2Disc.cpp` |
| sounds, sentences, titles | as they are | |

A picture's palette is in that console's own order. The walls', sprites' and
menus' colours are half as strong as the PC's, and are doubled; the models' and
the liquids' are whole already, and are kept (`ps2Palette`). Doubled too, a white
coat has no folds left. Decay's maps take the names the PC version gave them
(`ht01accident`, `dy_accident1`: `ps2MapName`), which the game's rules go by.

**Editions.** Its maps are not the PC's: a save of one can't be loaded on the
other. So a card's manifest says whose maps it holds (`Manifest::edition`,
`kEditionPc` or `kEditionPs2`), each save says whose it was made on, and one of
the other is refused with a sentence. A PC game's manifest is written as it was
before there were two.

Half-Life's two versions may share a card, each in a folder of its own with its
maps, music, saves and achievements: `data/` and `data/ps2/`. Installing one
leaves the other as it is (`placeOf`, `Install.hpp`). Decay's two have one
folder, so the installer and `hlds-convert` put one in the place of the other,
or do nothing.

Half-Life's program looks for both at start-up (`game/Version.cpp`). With both
there, the title has a row that goes over to the other: it mounts that one's
common archive, reads its manifest, and loads its letters, pictures, saves and
achievements. The one played last is started with (`SettingsData::halfLifePs2`),
or the other if that one can't be read. The settings are the same for both.

**How far its doors and buttons go.** By the PC's rule, the brush's size less 2
and less its `lip`, but of the size as built: the PC's engine adds 2 to that
size, this one doesn't (`engineSize`). By the PC's size, a drinks machine's
button went into the wall behind it.

**No sprays.** It had none, so neither has a match on its maps: no button, no
settings (`Input::sprayWay`). The host says so in the rules (`kRulePs2`) for
a console sent the game, which isn't told whose maps they are.

**What its Half-Life has of its own** is a family of the program's
(`kFamilyPs2`, `HlPs2.hpp`), in the ROM and loaded only with the maps that need
it: the chargers and eye scanners that are models (`HlUnits.hpp`, Decay's), the
warp balls its monsters come out of, a figure that counts the shots it takes
(`HitCounter`, the Hazard Course's lesson on Lock-On). A card made from the PC's
game has none of it in memory. Its ten multiplayer maps are in the match list.

**What its Decay does otherwise** than the PC version, told apart by the
edition:

- `trigger_bit`'s `skin` is a mask, not the number of a bit.
- Only a door with spawnflag 65536 heeds being told to open or to shut.
- A `multisource` with spawnflag 2 keeps no inputs. It is a plain test: each
  use fires its target if its global state is on. (dy_lasers' puzzle.)
- Its helicopters and the outro's sprite (`monster_modeltrain`) go by
  `path_corner`s, the mod's by `path_track`s.
- Where dy_fubar's flyer lights its beams and strikes, and where the emitter's
  beam comes from, its program knew and the mod's map says. The converter says
  it for the disc's (`discEntities`): beams at a corner that sets off a warp
  ball, a strike at one with no speed that sets something off.

**A DS.** The maps carry more than the PC's. Four of Half-Life's do not fit one
even with everything cut that can be: c2a1, c2a4e, c2a5e and c2a5f.

## USE brackets and Lock-On

Two aids of the PlayStation 2 version, in OPTIONS. Until they are chosen they
are on in Decay and in Half-Life made from the disc, and off in the rest
(`aidOn`, `HlSettings.hpp`). A console sent the game by Download Play has the
brackets, not Lock-On, and is told by the match's rules (`kRulePs2`) whether they
are on until chosen (`Input::marksUse`).

The brackets are round what a press of USE would take, asked of the same
functions the press goes by (`useMark`, `HlAimMarks.hpp`), eight times a
second; where its box is, is worked out each frame.

Lock-On holds the view on an enemy while its button is held. Whom it takes is
autoaim's choice (`aimNearest`) in a cone nearly as wide as the picture, and it
works on HARD. It lets go of one who dies, or is out of sight for half a second,
and takes nobody else until the button is pressed again. It is for playing
alone and for Decay's missions, not for matches. LOCK is where CONTROLS' LOCK
button says: in the touch screen's column, over the lamp (the default); on the
bar at its top, where a match has SPRAY (not in Decay played by one, where that
place is SWITCH's); or on a button only.

Both are drawn as sprites of the display (`AimMarks`), four corners each, with
no polygon spent. Opposing Force's Capture the Flag has them off, as it uses
their place on the sheet.

## Not yet

A roach measures the one light that changes most over its floor --
switched, or flickering by itself (the converter notes it) -- not all the
light there. Monsters the game has but no stock map places, and whose
models the game does not ship, are left out by the converter:
`monster_bloater`, `monster_tentaclemaw` and the `monster_cine*` actors.
A walker looks ahead for a wall once a route; one it meets after that it goes
round at its nose. On a console sent the game, walkers only go round a
wall at their nose. A roach maker keeps at most three of its swarm alive
at once. On a DS map with no room to spare, what breaks comes apart into
patches of its own texture, not the game's models of pieces. A script whose actor this port does not have
is taken as played after a few tries, so that what waits on it still
happens. The converter counts what it does not handle rather than refusing
a map.

## Tests, the DSP program, timing

Set `HLDS_VALVE_DIR` to a Half-Life `valve` folder to make the tests also
check collision and movement on a real map, run the whole tram ride through
its six maps, play the resonance cascade through to the map after it, fight
headcrabs and zombies in theirs, check that nobody in twenty-three maps
stands or walks inside the world, and pack every common sound (under a
minute, nothing is drawn or heard).

The DSP program needs the Teak LLVM toolchain and libteak in `$BLOCKSDSEXT`
(`llvm-teak/`, `libteak/`); `./make.sh` builds it and links it into the ROM,
and without them builds a ROM with no DSP audio. It is in the ROM's DSi part
(`TWL_DATA`), with the code that drives it (`source/audio/DspAudio.cpp`'s
`HL_TWL_CODE`): a DSi loads them, a DS never does, and has 8.5 KB more of its
map heap. A DS stops at `DspAudio::available()` or the DSP not being up,
before any of it. `tools/dspsim/run.sh` runs it
against its model (it needs teakra, built: see the script), and says how much
of the processor it uses; it is one of the test suites, skipped where teakra
is not built.

A ROM built with `HLDS_PROFILE=1` shows where each frame's time went on the
debug overlay and, every 512 frames, writes a line to `perf.txt` on the card:
the mean and the worst frame of each part (logic, movement, choosing the
world's surfaces, sending them, posing and drawing the models, the whole
frame) in microseconds, how deep the stack has been, and how many divides
and square roots a frame asked of the hardware. An emulator's times are
only a guide: it does not have the console's caches, which is what the
placing of code in fast memory is about. The console's own `perf.txt` is
the number.

`tools/emu/` has scripts that run the ROM in melonDS without a display, for
looking at a change on the console's own renderer -- and, with `EMU_AUDIO`,
for writing what it would have played to a file.

## Comparing with the game

`tools/ref/` runs the real Half-Life -- your own Steam copy -- without a
screen, with the player put at a place and the game driven by the same kind
of script that drives the port in the emulator, and lays the two pictures
side by side:

```sh
tools/ref/compare.sh scientist c1a0 "-768 104 -180 0" "shot; key a 0.1; sleep 0.15; shot"
```

It runs the game out of a folder of its own beside `valve` (made by
`tools/ref/setup.sh`, removed by `remove.sh`), so your game's config and
saves are not touched. See `tools/ref/README.md`.

The crowbar was the first thing checked this way, and is now the game's: its
three swings at the air in turn and its two that land turn about, a blow on
a wall counted as a blow (it was a miss), every swing heard through the air,
a swing that meets nothing made again a tenth of a second on, a whole blow
after a second's rest and half of one on the heels of the last, three thuds
on flesh and two rings on a wall -- as loud as what the wall is made of lets
them be, with that material's own sound -- the dent a fifth of a second after
the blow, and the hand left as its last swing left it
(`shared/HlMonsters.hpp`, `crowbarBlow`). Another weapon comes out as it is
put away, as the game's does: half a second in all.

### Frame by frame

`tools/ref/diag.sh` plays a scenario in the real game, under a diagnostic
build of the game's code that logs what moves each frame, and in the port's
own code on the host, and holds the two logs together (`tools/ref/README.md`
says how). Pushed boxes, ladders, the weapons' rounds and spread, what is
thrown and fired, blasts, the player's hurts and pushes, and turning brushes
have been brought to the game's this way. What is still apart, and why:

- **Half-second waits finish one frame early.** Taking out a weapon, a hand
  grenade's throw: the game counts these down in floats, by each command's
  own length (16 or 17 ms), and what is left of half a second after thirty
  frames is a hair over nothing, so it fires on the thirty-first. The port
  counts whole milliseconds and fires on the thirtieth. Not followed: it is
  rounding, not a rule, and at the console's 30 a second it is a tick either
  way.
- **The player starts a unit higher in the game.** Its player is put at a
  spawn point's height plus one; the port's at the spawn point. Left out on
  purpose: it changes where every match's players start, so it waits for
  the next change to the match protocol (`kNetVersion`), to go in with it.
- **A monster's think now and then comes a frame later in the game.** Its
  `nextthink = time + 0.1` is a float on frames of a sixtieth, so once in a
  while the tenth of a second is seven frames, not six; the port's clock of
  whole milliseconds makes it six every time. Not followed, for the
  half-second waits' reason. The comparison pairs thinks in order, not by
  frame.
- **What a monster began before the scenario.** The two sides load the map
  at moments they do not share, and an idle monster's waits (IdleStand's
  wait, say) run out at different frames. The replay sets each monster's
  think to fall where the game's first did, and gives it the game's own
  random draws, but not what it was in the middle of: the comparison
  reports such an event as one side's alone and pairs the rest.

A body stops a round as the game's does (`mon_hitscan`): one still falling
takes it as the living do -- a headcrab's 5 goes to -3, then -11, with no
cry, and a round never tears it apart -- and one lying bleeds but takes
nothing. A body that has fallen has the game's thin box, a unit high at its
feet, which the engine tries before the hit boxes: a round that ends on a
wall above its feet passes it by (`roundNearBody`). The player's rounds and
blows, the beams and the monsters' own rounds all meet bodies; a bolt or a
hornet does not, and a body that fades is no longer met.

A frame runs in the game's order: the player's move and weapons first,
then the monsters and what is thrown or fired (the game's server runs each
player's command, then its entities' thinks). So a monster hears and sees
where the player is now, and a grenade or a rocket let go this frame moves
in it -- its fuse and thinks counted from the next, as the game's
`nextthink = time + ...`.

The monsters (`mon_*` scenarios) brought the port's to the game's in three
places: a turn is the game's monsteryawspeedfix one, done in the think
that asks for it, so a facing task ends in that think (the port shows it
over the frames that follow); an ideal yaw is the engine's VecToYaw,
whole degrees cut toward zero (`fxVecToYawTurns`); and a clip's events --
a bite, a leap -- are given at the think, for the tenth of a second of the
clip ahead (the game's DispatchAnimEvents), with whether the clip ends in
it, not as its frames pass. (A kind that thinks its own way still gives
them as they pass.) The clip's frames go by the milliseconds exactly, what
is left below a Q8 frame carried from one to the next (`advanceClip`'s
`rest`, `ActorState::frameRest`), so each think's tenth starts where the
last ended and no event is given twice. An event right on the line between
two tenths still falls either side of it by a hair: a grunt's kick (frame
14 of a 35-frames-a-second clip, 3.5 frames a tenth) is one of them. The
game's float clock puts it in the earlier tenth until its time passes 32
seconds and in the later one after; the port, on the console's vblank
(59.83 a second, a hair over a tenth every six frames), in the earlier.
Its kicks are on the game's frames in a map's first half minute and a
think early after it. A monster in the air (a leap, a hop) falls as the
engine's step monsters do: gravity, then the move, sliding along what it
meets (SV_FlyMove), and on landing it goes on, slowing to a stop, rather
than stopping dead -- a headcrab's leap lands where the game's does.

The engine traces a monster narrower than its hull -- a headcrab, 24 units
across, in the 32-unit crouching hull -- with the hull set at its least
corner, not about its middle (SV_HullForBsp), so its box runs 4 units
further one way than the other; the port's does too (`monsterHullShift`).
Against another monster the engine uses no hull at all but the mover's own
box (SV_HullForBox), so two headcrabs stop 24 apart, not 32. And what a
push carries (a trigger_push, the engine's basevelocity) slides along what
it meets but never steps up: c1a1c's crabs are held by the parked lift's
6-unit lip, and one stands under hck4, which therefore makes none
(`mon_crabmaker`). Still apart there: the game's crabs stop 4.8 units
further on than the port's, and why is not known yet.
What the engine moves as a point (hull 0, for what is 8 units across or
less) the port moves as one too: a roach, a leech and a snark their own
ways, and a rat -- which has no size, and walks as a monster -- by the
walk's point trace (`monsterIsPoint`).
A step is kept off a drop as the engine's SV_CheckBottom keeps it: a point
let fall under the middle and each corner of the walker's box finds floor
within a stair of its feet. A brush entity there is met by its own tree,
as that point trace meets it, not as its box (`moverFloorUnder`): one
func_wall can be two railings either side of a walkway, and its box across
the way is no floor. Taken as one, at ba_canal3's walkway end, it barred
the straight way to the player from some spots and not others, and the
zombies paced short of the player (`mon_zombie_pair`); a grunt of c2a5's
stood still on its way to a script.
A move ends as the game's Move ends it: at a think, by where the monster
was when that think began -- within 8 units of its goal
(MONSTER_CUT_CORNER_DIST) and nearer than a fifth of a second of its pace
-- and the walk goes right onto the goal, not a few units short. A soldier
sent to cover (`mon_squad`) stops on the game's spot, and its next
schedule starts at the think the game's does. On its way it goes on to the
next path node at a think, within 8 units of the last
(MONSTER_CUT_CORNER_DIST, the game's ShouldAdvanceRoute): a wider corner
cut can take it into the wall the way turns by. A think's move goes no
further than the waypoint it began with, 200 units at most (Move's
flCheckDist), spread over the frames until the next think
(`AiMonster::moveBudget`, `aiMoveThink`): so it walks onto each waypoint,
stands there a think while its next think moves it on, and sets off at the
one after, as the game's monsters do. A first plan by the nodes does not
make for the node it stands on when the next is a walk from there, as the
game's RouteSimplify leaves that one out.
A route's first plan looks for a straight walk along the whole way, as far
as a monster looks (2048), as the game's BuildRoute tries the straight line
at any length; the plans made again on its way look no further than the
walk's own reach (480, a DSi's too), which keeps their cost down. A grunt
500 units from the player runs straight at him, as the game's does, not
round by the nodes. Held up with no way round -- by another, the player
or a wall -- it does as the game's Move: makes its route again once, and
held up again at its next think, fails the task.
A grunt holds its fire while a squadmate stands in the game's NoFriendlyFire
volume, which leans the wrong way: its "ahead" comes from UTIL_VecToAngles
and goes back through UTIL_MakeVectors, which read pitch the opposite way
up, so with its enemy's middle above its feet it tilts down, and a squadmate
in cover on the floor below, even a little behind, is in the way. In
`mon_squad` that keeps the game's grunt running in to kick the player,
rather than stopping to fire as soon as it has passed its squadmate.

## The DSi's mended circuits

A DSi keeps the DS's hardware bugs unless told otherwise. `SCFG_EXT` bits
0-7 are the circuit revisions, and no
loader sets them: as the launcher leaves the ARM9's register (`8307F100`),
every one is off. The game sets them at its start, in DSi mode and only
while SCFG is open (a loader that locked it reads 0):

- **ARM9** (`Global::Init`, before the clock, the divider, the 3D or any DMA
  start): DMA, geometry, renderer, 2D, divider, card.
- **ARM7** (`main`, before the sound starts): DMA, sound DMA, sound, card.
  libnds's `irqInit` sets its DMA bit as well, later.

What the ARM9's mend:

- **Geometry.** A clipped polygon whose vertex colour comes to 31 no longer
  loses its green and blue (the reddish edges near the camera). Without
  the mend -- a DS, or a loader that locked SCFG -- the effects and the sky
  are sent at (31, 30, 30) instead of full white (`Global::clipWhite`),
  which a clip keeps. The box test is right when the view is inside
  the box. TexImageParam between Begin and End no longer changes the polygon
  before. Packed FIFO commands no longer gain stray ones. Leaving out 1-dot
  polygons no longer stops a strip sharing its corners.
- **Renderer.** 4x4 texels with their colours interpolated are no longer a
  little darker than the same colour plain (our world and skins: a DSi now
  shows them a shade lighter, as the converter made them). Shadow polygons
  for masks and for drawing match.
- **DMA.** Two DMAs started at once on the ARM9's bus (the geometry FIFO's,
  an HBlank one) no longer run away; DMA 0 may read an I/O register.
- **2D.** A window starting at line 6 or above no longer grows down; a
  window may cover the screen's whole width.
- **Divider.** Its divide-by-zero flag works for any zero divisor (nothing
  here reads it).
- **Card.** Writing several pages, or 32-bit data of unknown length.

`HLDS_SCFG_REV=0 ./make.sh` builds a ROM that sets none, as before;
`HLDS_SCFG_REV=<arm9>,<arm7>` (hex) sets those, to tell on a DSi which bit a
difference comes from (all: `9f,87`). The card screen ("DSi mode, SCFG
before>after") shows what the loader left and what the game made of it.
melonDS does not emulate the revisions: only a DSi tells.

## The pass's budget

The hardware holds 2048 polygons and 6144 vertices a frame, counted after
clipping. Once full it drops every polygon sent after, and says so only at
the next blank (`DISP3DCNT` bit 13). The walk counts before clipping, and a
surface whole, however little of it is on the screen. So the two counts
differ, and the renderer has to live with both.

**Near first, far last.** The walk marks each surface it takes as near or
far: far when its nearest point (its middle along the view, less its radius)
is past half of how far the view reaches -- where the fog was whole last
pass, or, with no fog, the map's own farthest (`WorldDraw::kNearShift`).
The send goes through the near ones by texture, then the far ones by
texture (`emit`, `emitList`). An overflow then takes what is far, which the
fog is already fading, and never a near ceiling that happened to have the
last texture. What is sent after the world -- models, brushes, effects --
still comes after both, so an overflow in the far half takes them too: as
it did before. It costs an extra texture bind for a texture worn on both
sides of the line, and nothing measurable in the walk or the send.

**What the hardware really holds.** `perf.txt` gives, for each map, the
hardware's count less the walk's -- the most of it, and nineteen passes in
twenty -- and the most the hardware held on a pass the walk had filled
(`excess-poly-most`, `full-poly-most` and the like). In melonDS, over the
c1a0 hall, the c1a2 fight and c2a5's worst place (DSi; DS for c1a0), the
hardware held less than the walk counted on every pass: at least 155
polygons and 336 vertices less. At c1a2, cut and pressed on almost every
pass with the old budget, it never held more than 1562 polygons and 3883
vertices. So the pass's budget is the level's (`kPassPolygons`, 1700 and
5200) and 200 polygons and 600 vertices more at run time
(`WorldDraw::kHeadroomPolygons`): with them, c1a2's cut passes went from 19
to 9 of 1536, c2a5's pressure went away, and the most the hardware held
anywhere was 1778 polygons and 4149 vertices -- 270 and 2000 short of
full. `kPassPolygons` itself is left alone: it is what the converter calls
a map heavy by, and changing it would change which maps have the fog on
always. These are emulator figures: a console's own may differ, and are
what to set the headroom by.

The other way round, `gap-poly-*` is what the walk counted and the
hardware clipped away: room a tighter cull could give back. Only the
passes the walk filled are short of room, so `full-gap-mean` is the gap
over those alone, beside `full-cut-poly-mean`, what they left out for
room (counted each time a surface did not fit). `box-out-poly-mean`, in a
box-test build, is what the box test took out after the balls: about what
any finer test of a whole surface could save. `perf.txt`'s `time:` line
has `tree`, the walk of the tree alone, without the planning of models,
effects and brushes that `walk` also holds.

**Full is not 2048.** The polygon list is 40 KB: 20 bytes a triangle, 24 a
quad, and 4 more for each clip. A pass
of quads -- most of the world -- fills it at 1706, fewer when much is
clipped; and once it is full, the polygon that did not fit and every one
sent after it are dropped. Those are the last sent: the see-through
brushes, the effects, the weapon in hand -- what vanished when lightning
or a beam came on. The governor (`budgetStep`) took 2040 for full and
climbed while the hardware held under 1900, so with much counted off the
screen it climbed until the list ran out, dropped, and climbed again. Now
the most the hardware is let hold starts at a pass of quads' (1690), is
set 16 under wherever a pass ran out of polygon room (the registers stop
where the list was full), rises to what a pass held without running out,
and creeps up a polygon every 64 passes; the budget climbs only while the
hardware holds 140 under it. The sky's tiles, cut by the screen on
every pass, and the glows models add once the pass is costed, are counted
now too. A beam is cut where it comes within 6 units of the eye, before it
is sent (`EffectDraw` `ribbon`): the hardware would cut it at the near plane
on every pass, a polygon list entry's worth more each time; and its pieces
are one quad strip, sharing their joints. In a profiling build
`perf.txt`'s `overflow-pass` line says, for the pass that ran out holding
fewest, what it held and counted, by part, and how many see-through things,
late glows and near beam pieces it had.

**The weapon in hand.** Most of that gap, measured, was not the world's at
all: in melonDS at c1a0 the world's share was 12 to 46 polygons a pass,
and the crowbar in hand sent 329 polygons of which the hardware kept 48.
The game's weapons are modelled with the arms that hold them, mostly
below the picture. The converter now does two things with a first-person
model (`ViewModelTrim`, `shared/HlView.hpp`):

- It leaves out every triangle the widest view never shows (the fov
  command's 110 on a 16:10 screen) in any frame of any sequence, with
  4 degrees more on every edge and the bob's forward push and 2 units
  more. The model is drawn at the eye and turned as the view is, so the
  kick, the lean and the bob of the eye move it with the picture. What is
  left is thinned as before. This saves little: a swing brings the whole
  arm up (the crowbar keeps all 329), and only the 9mmAR and the hornet
  gun lose more than a few.
- It counts, for each clip, the most of the model on the screen in any of
  the clip's frames, at any level, in the usual view (90 or less on 4:3)
  and the widest (`kModelScreenCounts`, model version 9). The pass's budget
  counts the clip in hand's at the view there is (`ModelDraw::plan`). A
  clip that does not loop, once done, stays on its last frame: the game
  gives the crowbar no idle, so it rests at the end of its draw. Each clip
  therefore also says what that last frame shows, and that is what is
  counted once the clip is over. The crowbar at rest counts 48 and not
  329. At rest at the usual view, the gauss, the grenade, the snark and the
  .357 count 90 to 130 fewer than before. The port never blends from one
  clip into the next, so the one clip's count is the whole of it.

A profiling build counts what the hardware keeps of the weapon in hand
(`held-kept-mean`, beside `held-counted-mean`). `held-over` is the passes
it kept more than was counted, and `held-over-most` the most by which it
did: either a count too low or a triangle left out that is seen. Both
should be 0. `test_viewmodel` holds the counts to what each clip shows
with no margin, halfway between frames too, and prints each weapon's
polygons before and after. The debug readout's first row ends in `OLD`
when any model of the map is of an older format than the program's: a
card not cooked again since, whose weapons are still counted whole.

**The governor's climb and the pressure's wait** were tried faster, and
are left as they were, as named numbers to try again on a console: the
climb towards what was counted and not used (`kBudgetClimb`, 10 polygons a
pass; tried at 30, with up to 900 polygons and 2200 vertices added in
place of 600 and 1500: `kBudgetMostSpare*`), and the most the pressure's
wait to come down may grow to (`WorldDraw::kRelaxWaitMost`, sixteen times
its start; tried at four). Neither measured any different at these places.
What the climb aims at is three quarters of what was counted and not used,
and that is small where a view is heavy; a faster climb only gets there
sooner. And at c1a2 the pressure stays because what is counted, with what
it leaves out, never fits in fifteen sixteenths of the budget: the wait
never starts.

**Slow passes** take the spare away a quarter at a time, by their pace
(`sparePaceStep`, `HlFog.hpp`): a slow pass counts two, a quick one takes
one back, and a quarter goes at eight -- four slow on end, or more than one
in three for a while. 120 passes with the count low give one back. (It was a
quarter for every slow pass and one back for 60 quick on end: on a DS in
c1a2 the first passes of the map, slow, took all four, and a view that took
three blanks every few passes never gave them back.) A pass is slow when it takes
longer than the game's pace, two blanks (30 a second:
`GpuStats::kTargetBlanks`), not longer than one. On a DSi in Blue Shift
nearly every pass took two blanks, so the spare was never added and those
views were cut by a few polygons and kept under pressure. Measured on a
DSi after the change: in ba_elevator the spare came back (up to 359
polygons a pass) and the cuts and the pressure went. ba_canal1 still
misses 30 a second on 20 to 58% of its passes, so it still cuts there.
`perf.txt` gives `over-target`, the passes under 30 a second, and
`spare-mean`.
The brush entities -- walls, floors, lifts, water, drawn after the world --
are not paced: they fit against the budget with all of the spare
(`BudgetState::extraNear`, `WorldDraw::nearPolygonBudget`). What is counted
and clipped away off the screen costs the hardware nothing either way, and
those are what the eye is on; only the world's far end waits for quick
passes. On a DSi, ba_canal3 (94% of passes slow) had 356 polygons a pass
counted off the screen against a spare of 93, and left a brush entity out
on 119 passes, near ones among them; of1a6, 500. A strain still takes
both down alike.

**Where a slow pass goes** (a profiling build). The game simulates as much
time as the last pass took, up to four blanks, so a pass after a slow one
has more to do: more thinks come due, more is said, moves go further. That
can feed itself. So `perf.txt` sums each section by the blanks a pass was
given (`pace in 2`, `in 3`, `in 4+`), and within each by whether the pass
was slow itself (`slow/quick`). At the same time given, what a slow pass
spends more on is a cause; what only grows with the time given is a
consequence. `onset:` is each section's mean over the first slow pass
after at least eight quick ones given no more than the pace. Logic is
split into its parts (`fires`, `marks`, `links`, `clips`, `movers`,
`lights`, `hazards`, `aiworld`, `pieces`, `makers`, `actors`, `shots`:
`HlProfileParts.hpp`; and `weapons`). Sound is split into `sndstart`, the
sounds started, `speech`, `sndroom` and `sndloops`. `speech:` is the
samples the mouths' meter decodes a pass, and what a thousand of them
cost. `movers by kind:` splits the movers' part by the kind of record,
the costliest ten: each one's mean over every pass, then over the slow and
the quick given no more than the pace; and the one record that took
longest. `fires:` counts what was fired by name: how many in the window,
the most in one pass, how deep the uses went and how many were turned
away for going too deep, the rounds the due fires took, and the worst
pass's names fired most, each with who fired it. Names are written as
the map's name hashes: `tools/firenames.py <perf.txt> <map.bsp>` puts the
entities' names back. The worker's answers are given by kind of question too (`plan`,
`detour`, `look`, `cover`, `route`): how many were taken up, their mean and
longest wait, and the oldest still waiting, in passes. `world back` is
how long the frame, woken by the screen, waited for the worker's next
pause, in microseconds: the worst in the window and since the map was set
up, with the kind of question and the actor that kept it, and how many
waits were over a millisecond. `stretch` is the worker's longest run
between two pauses by kind, wall time, in the window and on the map: what
the frame would wait had the screen woken it at the start of one. A kind
whose stretch is long wants another `thinkPoint`. The `radio` section is
the wireless library's thread (`Wifi_Update`, wrapped in a profiling
build; online, lwIP's turn is not in it). It is above the frame and cuts
into the worker too, so each wait gives the radio's share of it, and
`radio on world back` is the worst wait while the radio is on (a match,
Download Play). The stretches leave the radio's time out.

**Timed jobs, one a pass.** Four things are looked at every so often
rather than every pass: the map's own marks (every 500 ms) and the ways
between the nodes (250 ms) in the logic, the room the player is in
(250 ms) and the loops and placed sounds (100 ms) in the sound. Their
periods divide each other, so they used to land on the same pass. Now one
runs a pass at most and any other due waits for the next: the logic looks
at marks before links, and the sound waits a pass when the logic ran one
(a count put back up to its full period since the last pass).

**The box test** (an experiment: `HLDS_BOX_TEST=1 ./make.sh`). The geometry
engine can say whether a box is inside the view as it clips (`BOX_TEST`),
which for a flat surface is much tighter than its ball against five planes.
Each surface's box is worked out at load from its own commands
(`shared/HlGxBounds.hpp`), so the cooked level is as it was. It is in the
vertices' own numbers -- quarter-units, read as 4.12 under the world's own
matrix -- so the test is asked in the same space the polygons are drawn
in. Its corners are vertices, so they fit the test's 16 bits; only its
size might not, and on c1a0, c1a2, c2a5, c2a5x and c4a1 the widest is 4300
of 32767 (`test_gxbounds`). The test needs far-plane-crossing and one-dot
polygons kept, so the walk sets that format with an empty begin and end,
and puts the world's back after. It waits for the answer, so it is not
asked while a DSi's DMA may be feeding the geometry engine: `finishList`
has always waited for the list before the walk comes round, and the walk
checks the DMA as well (skipped: never, in every run). In melonDS it left
out 9 to 42 more surfaces a pass than the balls did, 2 to 5% of the
polygons counted, with the hardware drawing the same -- and the walk took
2.5 to 4 ms longer a pass on a DSi. It is off: melonDS is not the
console's clock for the geometry engine, and only a console's numbers
(the walk's time on the overlay, `perf.txt`'s `box-out-mean`) can say
whether it should be on.

**The lamp check** (`HLDS_DEV=1 HLDS_LAMPCHECK=1 ./make.sh`, a DSi; how to
run it: `tools/emu/README.md`). It answers two questions about what the
hardware drew: does the lamp's light land on its wall and only there, and do
liquids meet what is round them with no crack? Neither the box test nor the
position test can answer them. Both work on geometry against the view, and
neither sees the depth buffer, which decides who wins a pixel. A capture of
the 3D picture can, if each pixel's colour says whose it is. So the pass just
drawn is sent again four times with each surface in a flat colour of its own
(its ID: no texture, no fog, no antialiasing, nothing blended), and each
picture is captured through bank D, lent as for a map's picture:

- P0: the world, its brushes and the sky, then the see-through brushes as solid.
- P1: the same without the see-through brushes (the lamp is drawn before them).
- P2: the lamp's light alone, each piece in its surface's ID.
- P3: the world in one colour, then the lamp's light in its surfaces' IDs, with
  its real format and pull.

Comparing pictures pixel by pixel finds:
- where a surface's light lost to the surface itself (depth hole);
- where its pieces leave a gap (grid hole);
- where two surfaces' lights leave a gap where the surfaces meet, the
  pixel being one of the two (seam hole: the dots of unlit wall the plane
  grid closed, c1a2's eight views 62 before it, 9 after);
- where it landed on what stands in front (paint-over), or on another
  surface on its own plane (fight: two at one depth, which shows decided
  by the hardware's order);
- in P0, runs of the clear colour at most two pixels across (cracks).

A pixel on the surface's outline is counted apart: there, one pixel either
way is the rasteriser's doing, not the depth's. Next to a hole, the box test
names the liquids round it. The view is blown up through the projection
until a few pixels round the hole fill it, and each liquid surface's box is
tested against that.

An ID is three digits of 0 to 30, never 31 in a channel: on a geometry engine
that is not mended, a clipped vertex with a channel at 31 changes colour. A
self-test of 1024 flat cells checks once a run that every colour comes back
as drawn. If it does not, nothing is checked.

What it changes is put back: the pass's counts, the lamp's last use, the
picture's settings and the clear colour. The lamp's kept light is not reused
during a check. What it does not see: models (not drawn in it), and the light
on see-through-texel surfaces (with no texture they are solid, so they are
skipped; a DSi's grates are lit in play, not in a check).

**What gives way first.** A pass with no room for everything gives up what
is only there to look better before the world's far end is cut, a step at
a time (`shared/HlYield.hpp`, stepped in `govern` by `WorldYield.cpp`):

1. a DSi's finer light over the walls, when the player turned it on (its
   cost is held apart from the surfaces' while it is off: `Level::
   holdDsiLight`);
2. the water's ripples, when it ripples: still and swaying instead
   (`Level::holdWater`);
3. the lamp's light on a grid a step coarser (16 to 32 units on a DSi,
   32 to 64 on a DS), with three quarters of its room;
4. ... on its coarsest (64), with half;
5. the far marks on the walls and the far pieces: half the marks' share
   (`markChoose` keeps the nearest), half the gibs' and casings' allowances
   (now filled nearest first: `fitNearest`), pieces within 150
   units;
6. ... a quarter, pieces within 75 (neither 5 nor 6 with Decals/debris
   full);

and only then the world: World detail's pressure (small, far surfaces),
and last the cut at a distance. The ladder goes up a step for each pass
cut (or overflowed), or whose lines the rasteriser left unfinished or
nearly (a lead under 6 of its 46: `kBudgetLowLines`), before the pressure
may: rippling water and the lamp's grid are many small polygons across a
line, which is what runs it short, and cutting the world's far end barely
eases it (ba_canal3 on a DSi left lines unfinished 7 times); it comes down a step only
after passes on end that would have had room for what that step gave back
(each reader counts it: `WorldDraw::yieldGave`) -- let down less readily
each time it has to go straight back up, as the pressure is. (It does not
wait for the pressure to go first: on c1a2 the pressure never relaxes,
and the ladder sat at its top with nothing cut.) Steps that change nothing (no DSi light, still
water, no lamp lit) are passed over.

**A cut is fogged while there is fog.** With the fog off (the default) or
at nothing there is no fog at all, cut or not: the player said so, and the
edge of a cut shows. With it there when needed, or always: a cut nearer
than 512 units is fogged from 448 out (nearer, the screen is all fog); a
brush entity left out for room, or cut short by it partway through its
own surfaces, brings it in from the nearest one so;
the pass that is cut is fogged itself (the walk sets the fog before the
world is sent: `fogTake`), not the one after; the sky is not fogged with
it (cuts come and go from one frame to the next, and the whole sky changed
colour with them), so what is left out shows the sky behind it; and
a fog nearer than the cut is solid at its end while there is a cut (and a
second after, so that a view on the edge does not make it flicker). What
the hardware itself drops on an overflow is the one thing no fog can hide.
`test_ui` checks every mode, strength, distance and cut.

`perf.txt` says what gave way: `yield-1` to `yield-6` (passes at each
step), `cut-while-optional` (passes cut while something was still left to
give way: the pass before the ladder climbs), `cut-at-yield-top` (cut with
nothing left to give), `yield-rise-cut`/`yield-rise-overflow` (why the
ladder went up), `overlay-held-poly-mean` (what the DSi light held back
would have cost), `yield-freed-mean` (what the step gave back) and
`marks-cut-mean` (marks in view not drawn).

**Maps made for a PC.** Four of the game's deathmatch maps came with its
anniversary update and were never meant for a small machine: `pool_party`,
`contamination`, `disposal` and `rocket_frenzy`. A leaf of theirs sees some
ten times what one of the older maps' does, and much of what is seen is
furniture kept as entities, and glows. Six of Decay's twelve maps are on the
list too: nothing like as heavy, but each has a view that misses 60 pictures a
second on a DSi with one player, and they are played by two. The converter goes
further for these alone (`HeavyMaps.hpp`; a list by name). What is solid is not
touched.

- *What a leaf sees* is worked out again (`StrictVis.cpp`). The map's own
  lists give way wherever its compiler could not tell; here straight lines
  are tried from the holes of one leaf to those of the other, and two leaves
  no line joins are taken off each other's lists. Where the leaf next door
  does see it, more lines are tried round the one that got through, until a
  round finds nothing new. Leaves that see all but the same then share one
  list: thousands of long lists were over a megabyte. (Decay's maps have
  nothing to take off: they keep their own lists.)
- *Fixed furniture* (a `func_wall` or `func_illusionary` nothing can name) is
  drawn as part of the world, so the walk finds it with the walls. It is
  still its own brush for whoever walks into it.
- *Far copies* (`FarCells.cpp`): each part of the map -- a branch of the
  render tree -- has one or two simpler copies, its small surfaces joined and
  thinned, in the texture's average colour. A copy is a leaf after the map's
  own (`kLeafFar`) that lists its surfaces. Before the walk, the copy of a
  part far enough off is hung in the tree in the branch's place, and after it
  the branch is put back: the walk itself knows nothing of it. How far off
  the parts are is looked at an eighth of them a pass.
- *Glows*: two alike, close together with nothing solid between, become one;
  and each has a distance past which it is not drawn (`thinGlows`), where it
  is down to the faintest there is. The console asks that before anything
  else about it.
- The console keeps the leaves of the places it asked about last
  (`WorldDraw::keptLeaf`): these maps' things to pick up and glows stand
  still, and the way down their trees is long.
- A surface joined from several, and a far copy, faces several ways, so the
  walk can't leave out its backs. The hardware is told to, for those alone
  (`manyPlanes_`): kept, they took the room the walk had counted as free, and
  the farthest walls were dropped for it. A plain wall is still drawn from
  both sides, as an eye just behind it is to see it.

Two things every map gains from, these the most:

- *The records are listed by what a frame does with them* (`RecordWalk`,
  `recordsOf`). Of `disposal`'s 609, 381 are glows, and a dozen loops a frame
  each went through all of them for the few they were after, missing the cache
  at every one. The lists are made at `logicInit` from what the map says of a
  record alone, never from how it is just now, so nothing has to keep them up
  to date: a kind that begins to use a timer or to be touched has to be let
  into `kWalkTick`. A DSi's; a DS, and a Download Play guest, look at every
  record.
- *A changing light is worked out on what is drawn* (`LightSurfaces`). One
  pulsing style of `disposal`'s reaches 5,758 vertices, ten times a second.
  Now a change only marks the surfaces it reaches; those the walk has chosen
  are worked out before they are sent, a brush's as it is drawn, and the rest
  stay marked. It needs the patches in the converter's order (by the styles
  that reach them, then as the stream has them); without it, every vertex is
  worked out at the change, as before.

## Bank D

Texture memory is Banks A to D, 128 KB each. A 4x4 texture's texels can only
be in A or C, its index in B. Every other texture (the marks, the sprites,
see-through and light textures, the flat stand-ins of streamed ones,
players' skins and sprays: 45 to 57 KB on the maps measured) used to go in
there too, in B's free index first and then from the top of C, where it
took 4x4 room and its index's share. Now, in play, Bank D is texture slot 3
and holds all of them (`render/BankD.hpp`; NEA's
`NEA_TextureSetPlainBanks`), and banks A to C are the 4x4 textures' alone.
What that gives goes to the streamed textures by itself (their room is what
NEA has left once the map is in): on c1a0, 166 KB became 197 KB.

Bank D is also the only bank a display capture can write that is not in
use: the frozen picture of a map change and the map's picture
(`HlPreview.hpp`) are taken through it. While it is lent so:

- it is in LCD mode, and what is drawn from it is missing from the picture
  (tools/hwtest/slot3: the same on a console);
- a texture that is not 4x4 loaded meanwhile (all of them, while a map
  loads) is given its place there, but not written
  (`NEA_TextureSetPlainDeferred`);
- when it comes back, behind the curtain, every texture in it is written
  again: read again off the card from the very member and offset it was
  read from (or made again, for the flat stand-in and the sprays), through
  the streaming's staging buffer. That is why sprites, the marks' sheet and
  players' skins are stored uncompressed in the archives, as the map's
  textures are (a card packed before reads a compressed one whole). perf.txt
  (`HLDS_PROFILE`) says how many were written again and how many failed.

In the menus Bank D is no texture slot and such textures go to A to C as
before: the menus have room, and the title's picture, held over the first
load, is drawn from neither. A console sent the game keeps Bank D out of
the texture memory: its maps were measured without it, and it has no card
to read a texture again from.

## Streaming textures

A map cooked without `--no-stream-textures` (streaming is the default) has its plain opaque textures (one
picture, no holes, not a liquid, belt, or similar) sized for what **one view**
of the map lists and not for the whole map. They are cooked at the game's own
size (each side the nearest power of two, 128 at most) and marked `kTextureStreamed`.
If the worst view still does not fit what the 4x4 bank pair has left (after the
sky, the models' skins and the textures that are resident), the ones doing least
in that view are halved until it does (`TextureBudget.cpp`, `StreamOptions`).
The report says how many there are, how much they come to in all, what the worst view
lists of them and how much room they have. Everything else is planned as
before, within 40 percent of the texel budget.
`hlds-convert cook ... --texture-report` prints what each map's plan was made
from: what the sky, the skins and the weapon in hand take of the video memory,
the worst view before and after the halving and where it is, how many textures
were halved, the colours, and the textures and skins by name.

The level (format version 27+) carries what the console needs: each texture's
**average colour** (`TextureRef::average`), the **share** of the map's
leaves that see it (`TextureRef::share`), and the most texels one leaf's view
lists (`LevelHeader::worstTexels`). Since format 50 each texture's record also
says how many **colours its palette** has (`TextureRef::paletteColours`), and a
streamed texture is given exactly that much palette memory. It is written when
the map is packed, from the very texture file packed beside it (which one, of
those the stage has: "Palette colours" below). Before, it was given what a texture of
its size might have at most, one colour for every 16 texels: on c2a5e that was
83 KB for palettes that come to 15 KB, in a palette area of 26 KB, and an
in-view texture could stay flat for seconds for want of a piece of it big
enough. A record that says nothing believable (not 1 to 512) gets the old
guess, and perf.txt says how many did.

On the console `TextureCache` does not load a streamed texture. It draws it
as a flat colour and `TextureStream` reads the real one in and out of video memory
as described in `shared/HlTextureStream.hpp`, testable on PC (`test_texturestream`).

- Every surface drawn notes its texture (`noteTextureDrawn`). One drawn in
  the last six frames is wanted above all else; one drawn in the last
  hundred and twenty a little. One on a world surface the eye's leaf can see
  (its PVS) is wanted a little less again. It is read ahead if there is room,
  and what cannot be seen from here makes way first. The PVS's textures are
  found again each time the eye enters another leaf, a piece a frame
  (`PvsTextureWalk`), from the leaves the renderer has just marked visible.
- What there is room for is found when the map has loaded (`begin`): what NEA
  has left after everything that is not streamed. The textures most leaves see
  (a share of 60 and up, as much as a third of the room) are put there for good,
  then the rest by share. A map whose streamed textures all fit has all of them
  there, for good, and never streams.
- Before any of them goes in video memory, a DSi and a DS with an Expansion
  Pak read every streamed texture of the map and every model's finer skin,
  each file whole in one read, to where it is kept (`preload`, in `begin`):
  a DSi's in one block of the heap, if what is left past play's reserve and
  3 MB for the sounds holds all of them (a map's come to 0.1 to 0.6 MB); a
  Pak's in the Pak, before the sounds are put there, as far as it goes.
  Video memory is filled from there, so nothing is read twice, and play never
  reads a texture off the card. Without that (a DS without a Pak, or a DSi
  short of room) only the pictures of cycles and the variants of tiled
  floors are copied to main memory, last in the load, from a third of what
  the heap has left, 1 MB at most (`makeCopies`). perf.txt's `copies` line
  says how many were kept, and where.
- At the end of each frame (`update`) the best-wanted textures that are not in
  memory are read from the card, a few kilobytes a frame (4 KB on a DS, 8 on a
  DSi). When there is no room, a resident texture makes way for one wanted
  more than twice as much; what is nearly as wanted is left alone, so that two
  textures cannot take each other's place for ever.
- Palette memory is not moved about to join its free pieces. A texture
  whose palette finds no piece big enough, even with what may make way let
  go, waits (drawn flat) until the view changes. How often that happened
  although the pieces came to enough in all is counted ("refused in pieces"
  in perf.txt, beside how full palette memory was at most). Measured on a DS
  on the maps with the most palette to stream (c1a1a, c1a0d, c1a3, c1a1f,
  c1a0b, t0a0b, c2a2b1, c2a5e: up to 99% full), it never happened once
  palettes were given their real size (format 50), so joining the pieces is
  left undone until a map shows it is needed.
- What is read is written to video memory by `VramWriter`, in the vertical
  blanks, when the 3D engine is not reading it, and each texture is drawn as
  soon as its own writes are done. Reading goes on every frame while earlier
  textures wait to be written, as far as the 32 KB staging buffer goes. A
  texture placed where another was let go waits two frames first, since the
  picture on the screen until then may still be drawn from there. One placed
  in memory free for longer is written at the next blank (the plan remembers
  when each piece was let go: `readyAt`).
- Its clocks are the screen's, not time. `VramWriter` starts a piece only
  before line 206, the waits before a place is used again count frames (the
  picture on the screen stops drawing from it when the next is swapped in),
  and a card read is the frame's own: on a DS the ARM9 polls the card, so
  there is no idle time another thread could use. Only the frame reads the
  archives in play and queues writes, so there is no lock to wait on with a
  time limit either. The one wait is a DSi's that did not keep every texture
  in memory: there a read can wait behind a save's write in the card layer,
  which nothing above it can shorten. libnds's timed tasks (waits with a time
  limit, the profiler's sampler, online play's IP stack) run in the timer 2
  interrupt: kept short, since one running as the blank begins holds up
  `VramWriter` and shortens its window.
- The menus write through it too, since the 3D engine draws the title and
  the lobby while they change. The title's moving logo sends each frame as
  a write and starts the next only when it is done. PROFILE's figure, its
  colours and the lobby's map card (`render/LobbyVram.hpp`) take their
  place in video memory at once, are written in the blanks, and are drawn
  only once their writes are done; a palette is let go only after its
  writes. A DS guest has no room for the bookkeeping and writes them at
  once, as before.

The debug readout shows it: `tex 72/75 +63 -0 flat 0 210/211K` is textures
in memory of those streamed, loaded and let go since the map began, how many
seen lately are being drawn flat, and the room the plan counts in use of what
it counts there is.

## Palette colours

A 4x4 texture's palette is as big as the encoder is allowed (ptexconv's
`-cm`). The cook's own rule gives a texture one colour for every 16 texels
(16 to 512), fewer across a map that has not the room (`coloursFor`,
`TextureBudget.cpp`). That gives a big floor as many colours as it can use,
while a sign or a small screen -- few texels, much detail -- has 16 to 40.

So each map's palette memory is shared out again (`rebalanceColours`). Each
4x4 world texture is encoded at half, at, and twice the rule's colours, and
how far each is from the picture is measured: its curve
(`measureColourCurves`). None is under 16 colours, nor over 512 (what the
console believes of a record: `TextureStream::infoFor`), nor past four a
block. From each texture's least -- half, unless that is more than 1 dB worse
than the rule's -- the step that cuts the most error for the bytes it costs
is taken first, every texel counting alike, until no more fits. The streamed
palettes come to no more bytes than with the rule, nor the resident ones,
and the plan's colour budget (resident and the worst view) still holds. A
map whose plan does not fit keeps the rule's colours. The report says, map
by map, how many textures have more and fewer, the most one lost and gained,
and the palettes' bytes before and after.

Measured on c2a5e, c1a0d and c3a1 (29 Nov 2026, `palette_study`, and the
cook): 50 to 69 textures given more, signs and screens up to 2.4 dB better,
none worse by more than 0.7 dB, 0.1 to 0.25 dB better over every texel, in
the same palette bytes. Weighing the error by the area a texture is drawn on
instead spent the colours on floors for 0.1 dB each; three more points to
each curve (x0.75, x1.5, 512) bought a quarter more of the gain for twice
the encoding. A first cook takes about 1.65 times as long (four maps through
the installer: 171 to 283 s), and the stage holds about 1 MB more a map.

One palette for all of a map's 4x4 textures, each block's offset rewritten
into it, was measured too (`pack --palettes`, `PaletteStudy.hpp`): it saves
0.2% over the campaign -- the encoder already lays a palette's entries over
each other, and no two textures share much -- and was not made.

**In the stage**, two maps may want a texture with different palettes, so a
4x4 world texture is there under a name that says its colours
(`crate_64x64.c88.htx`), and each map lists the ones it uses
(`maps/<map>.tcol`, `TextureVariants.hpp`): **card**, what its archive packs;
**base**, the rule's colours, what a console sent a demo as it is played
gets; **guest**, a guest's smaller copies, with the rule's colours too. In
the archive the member is still `tex/crate_64x64.htx`. Before, the shared
file was the last map cooked's, and a map packed after had that map's
palettes. A stage from before is taken over, its files linked under their
new names, not encoded again.

## Weapon skins

Each map holds the skins of every weapon the player can hold, but only one
is in hand at once. They are loaded as RAM-backed NEA materials; the texture
is resident in main memory, and the palette stays in palette memory.
When the player takes up a weapon, `Game::takeInHand` asks `ModelCache::wield`
for it, and `ModelCache::apply` loads that skin into video memory, letting go
of the previous one. Weapons whose skins is not in video memory yet are not drawn.
Ones that do not fit are drawn bare, as any other skins that do not fit.

Skins' sizes are worked out per map. Each skin is cooked at the smallest
power-of-two atlas that holds its textures at three quarters of their width and
height or better, then the largest are halved until what resident in video memory
together fits `kMapSkinTexels`. When streaming, that limit then grows
by what the worst view leaves of the room for the streamed textures.
Across the campaign and test maps this took the models from about a third of
their source texels (58% of the width and height) to about 72% (85%).
Since banks A to C hold 4x4 textures alone (see "Bank D"), the 4x4 budget
(`kSinglePassTexelBudget`) and `kMapSkinTexels` are both 112K texels
(28 KB) larger than they were: on c2a5e the skins went from 205K texels to
309K, on c3a1 from 261K to 373K; a map whose skins were not made smaller
(c1a0) leaves it to the streamed textures. Bank D's spare room went to the
sprites (24K texels to 48K) and the '{' textures (24K to 40K). A map a
console may be sent (`kSent...`) keeps every budget it had: its guest has
no Bank D, and plans with 720K texels (`kGuestTexelBudget`).

How a skin's textures are laid out in its atlas (`ModelAtlas.hpp`): by free
rectangles, a texture lying on its side where that fits it better, all at the
one scale (in 1024ths, found by halving the gap) that fills the atlas best.
Each rectangle starts on 8 texels and is a whole number of 8 across, so the
atlas halved is in whole 4x4 blocks too, and no block holds two textures; the
border of a texture's own edge is 2 texels. On the models of c1a0, c2a5,
ba_tram1 and of0a0 that keeps about a third more of the texels the meshes
reach than rows of textures at fixed steps of scale did (the atlas packing
study, `tests/atlas_study.cpp`: 0.7 dB nearer the game's textures where they
are seen). Cutting a texture to the box its coordinates reach, scaling each
texture by how much of the model it covers, and keeping a repeated or mirrored
texture once were measured too and gained nothing worth having (the third
found no texture to merge). It is all done in integers, the brightening by a
written-out table: the same atlas on every machine (`test_atlas`).

For a map, a skin holds only what its people wear there, and each texture as
many texels to a unit of the model as the next, the head's twice as many
(`AtlasDensity`), where that gives the body more than the one scale does. What
a texture covers is measured on the model as it stands, triangles from one
bone to the next included: those are nearly all of a shirt.

**Skins in two sizes.** A person's or a monster's skin, and anything else's
that stands about (not a weapon, nor what lies about to be picked up, nor the
pieces things come apart into; on no map a console may be sent), comes in two
sizes once it is larger than 64x64 (`kModelSkinHalved`, model files from
version 10). The atlas is laid out once, at its full size of up to 256x256,
and its texture coordinates are for that. Its half, each texel the average of
the four under it, is in video memory while the map is: the header gives
that size, and its material takes its coordinates through the texture matrix,
which `ModelDraw::draw` sets to a half for the models and puts back to the
liquids' sway after. The whole is a file of its own beside it
(`modelSkinFull`), read in by `TextureStream` while the model is drawn as tall
on the screen as the half is wide: plan ids after the map's own textures,
wanted with `kStreamSkinScore` and the nearer the more. That is under half a
wall drawn in the last few frames and over twice what is only remembered:
walls first, so a wall in view takes a skin's place and never the other way
round, and the model is drawn with its half again. `fitSkins` counts the
halves; the world's plan, and the region `begin` reserves, keep room for the
two largest wholes and their palettes.

**Chrome.** A texture the game marks chrome (the gloves of every view
model, a scientist's glasses, the hologram, metal on weapons and props) is a
picture of what is round the model, which slides over it as each bone turns
against the eye. The game gives each vertex its coordinates afresh every
frame: for each bone, `ahead` from the eye to the bone, "up" as ahead crossed
with the view's right, "right" as ahead crossed with that up, both turned into
the bone's space; across = (n . right + 1) / 2 of the texture, down = (n . up
+ 1) / 2. Since n is a unit the coordinates never leave the picture, so it
needs no repeating: it is laid out in the model's skin like any other texture,
at the skin's scale (`ModelAtlas`), and costs the skin that room -- 41K to 63K
texels on each hazard course map. The model's chrome parts are batches of
their own (`kModelBatchChrome`, model files from version 11), one per picture,
whose streams have no texture coordinates but one, the picture's middle, then
a run under each bone, each packed apart so that it starts a command word;
the section after the rest (`ModelChrome`) gives the picture's middle and half
size in the skin and where each run starts. `ModelDraw` draws such a batch
with the skin's texture coordinates made from normals: the hardware gives
each NORMAL S + n . (m0 m4 m8) and T + n . (m1 m5 m9), the TEXCOORD sent being
the middle, so a bone's texture matrix (`chromeMatrix`, `shared/HlChrome.hpp`)
holds right and up in its space times the picture's half size, and is loaded
before its run. Normals are said again under each new bone, since the
coordinates are made at the NORMAL. That code is out of ITCM, and a DS that
was sent the game has none of it: it draws the batch as any other, the
middle's one colour for all of it, as every console drew chrome before. A
DSi's guest draws it as the card's game does. `test_chrome`
holds the matrix to the game's sum within 3/16 texel.

**Glow shells.** Of the three games only Opposing Force gives anything a
glow shell (renderfx 19): a shock bolt that strikes someone living, half a
second for each bolt, added up, gone at once when they die
(`ActorState::shellMs`, `shared/HlOpforShock.hpp`). No map sets one. The game
draws the model again, every mesh as chrome in `sprites/shellchrome.spr`,
unlit, in (63, 152, 208), added to the picture, each vertex pushed out along
its normal by under a pixel; its chrome's "eye" is a point going round the
world's origin 4000 units off, (cos 2.2t, sin 2.2t, cos 0.73t), so the
picture slides over the body. Its coordinates are the chrome's 0 to 64 over
the mesh's own skin size, so a 256-wide skin shows a 16-texel corner of the
picture: broad pale washes, not its thin lines. The converter puts in each
batch's flags the size of the skin most of its triangles were on, as powers
of two (`kModelBatchSkinWidth`). `ModelDraw::drawShell` leaves the push out:
after the model it sends the same vertices through the same bone matrices,
drawn only where their depth equals the model's and on the faces turned to
the eye, unlit, under a polygon ID of their own (`kIdShell`), half solid
in a brighter blue of the same hue, so the body shows through as it does
under the game's added shell. The picture is
a common sprite (`CommonSprite::ShellChrome`, cooked for Opposing Force's
maps only, as light, like the other sprites); the coordinates are the
chrome's, from that point, through each bone's texture matrix, spread as
the batch's skin size says. A batch's own
texture coordinates would be added to the chrome's, so its commands are sent
one at a time without them, and a normal is said again after each new bone.
`ModelDraw::plan` counts a shell as the model again and gives it only what
room is left after every model has its own: the first thing to go when a
pass is full. In a match the shooter's console, where the bolt strikes, says
how long the shell lasts with its hit (`NetEventType::Hit`); the struck
player's console then tells everyone (`kNetShocked`). It is out of the ITCM
and out of the Download Play child, and no view model takes the shell, as in
the game.

`TextureStream::begin` leaves room for the largest weapon skin
(`ModelCache::reservedBytes`) before it shares out the rest. The converter counts
in a parallel way: models' video memory total is all base skins plus the largest
weapon's, so the "skins" figure in its report is what is in video memory together.

**Weapons a map has not.** The converter gives a map the view models of
what the player can hold by then (c1a1 has no MP5). A cheat, `give` or a
debug start can hand over any of them, so every map also names the view
models it lacks (`kModelRefLazy`, the last byte of the ref's name). Those
are cooked once, with the clips the game plays and a skin of at most
128x128 (`kLazySkinTexels`), and packed into `common.npac` under `wpn/`
(`wpn/<name>.hmd`, `.dsi.hmd`, the skin), not into any map's archive.
`ModelCache::wield` (an engine call from the game library, `modelWield`)
reads one when it is taken up, letting go of the one before (not the
tripmine's, which may be on a wall); with too little memory it stays
undrawn. The skin goes through the weapon slots as any weapon's: a map
naming one sizes its slots for `kLazySkinTexels`, and one more palette is
kept free for it. Its sounds -- the clips' (reload clicks) and the
weapon's own common sounds (an MP5's shot where the map has no MP5) --
are named in the map with `kSoundLazy` (the top bit of `SoundRef::twin`):
not loaded with the map nor in its archive, but read out of `common.npac`
the first time each is played, into one of four places (`Sound::lazyTouch`).
That first time may be a frame late. What a lazy weapon throws (a rocket,
a bolt, a snark, a satchel) is still the map's to have.

## What the converter takes of the computer

Converting is long and heavy, on an old computer most of all, so the
converter looks at what it runs on (`WorkPlan.hpp`): the processor's threads
and the memory free. It keeps all the threads busy but one (a processor of
one or two gives both), and converts up to six maps at once, three in a
32-bit program. Most maps take 200 to 400 MB and the largest near 1 GB, which
isn't known beforehand: the run is planned with 600 MB for each, and another
map begins only if 1 GB is still free, plus 1 GB for each begun in the last
15 seconds. The first never waits, so a run always ends. Maps are converted
at a low priority, so other programs go first. The installer says what it
found, what it will use and about how long that takes; a number of threads
chosen there, or `--jobs`, is used in place of its own, but memory still holds
the maps back. What is made is the
same whatever the plan.

## What the converter writes

**On the card** a map is one file, `maps/<map>.npac`: an archive (Nitro
Engine Advanced's NPAC, mounted by the console as a drive) holding all that
the map loads -- its level, textures, sprites, models and sounds -- in the
order it loads them. Opening a file is the slow part of reading a card, and a
map used to be between one and five hundred of them. `common.npac` holds
what belongs to no map (the letters, the head-up display, the menu's
sounds, the weapons some map has not and their sounds). Loose beside them: the music, which is played off the card as it
goes, the manifest, and what the game itself writes.

**The game's icon.** Beside the manifest the converter writes `icon.bin`:
the 32x32 picture of the player's own `game.ico` (of those it has, the one
of most colours) as a ROM's banner holds an icon (`shared/HlIcon.hpp`),
cut down to 15 colours and a see-through one when it has more (Blue
Shift's has some 200). Decay has no `game.ico`: its icon is the picture of
the two players in its manual (`manual/gfx/decay_girls.gif`), or, without
that, Half-Life's. When the installer, or `put-rom`, puts a game's ROM
on the card, it puts that icon in the ROM's banner and puts the banner's
checks right, so each game shows its own in a launcher. The DSi's hash of
the banner (header 0x33C) is left as it was: no launcher of a homebrew
reads it. Without the file a ROM keeps its own icon. A host offering the
game by Download Play sends the same icon in its beacons, in place of the
guest program's.

**The games' covers** (`install/BoxArt.cpp`). A card with TWiLight Menu++
(`_nds/TWiLightMenu/`) or Pico Launcher (`_pico/`) is given a cover for each
game whose ROM is at its root; a card with neither gets nothing. The
picture is the tall one Steam keeps of the game on the computer
(`appcache/librarycache`: three layouts, by Steam's version; a JPEG, or a
PNG under the same name, read by `thirdparty/stb`), so none is in this
repository. It is cut to a DS cover's shape, all of its width and the part
with the emblem and the name: 128x115 as a PNG for TWiLight, under the
44 KB it can keep in memory, and 106x96 of a 128x96 BMP of 256 colours for
Pico. Both go by the ROM's file name (`boxart/<name>.nds.png`,
`covers/user/<name>.nds.bmp`), which both menus look for first: a ROM not
made for a 3DS has the game code `####`, which says nothing. A ROM renamed
loses its cover. One already there, by name or by code, is never written
over.

Inside an archive, what shrinks well is LZ77-compressed (the DS's own BIOS
format, undone by the engine as the member is read): levels and models
come to about half. A member is compressed only if it is a kilobyte or more
and comes down to three quarters of itself; sounds, which are compressed as
sound already, are stored as they are, and so are a map's textures, which
are read during play as they come into view: the engine reads one straight
from the archive into where it goes, found in the archive's index with no
file opened (`NEA_NpacMemberRead`). LZ77 would bring a map's textures
to 89 to 93% of themselves (4x4 texels to 92%, their index to 76%, palettes
to 93%: the texels are compressed already), too little for the time spent
undoing it, and a packed member can only be read whole. Maps from before level format 49
compressed them; maps from before format 50 do not say their textures'
palette sizes. Both are refused: the console says so before anything is
loaded, and asks for the converter to be run again. So are maps from before
format 76, which named every common sound in full, 48 bytes each: a level
now has each common sound as its rate alone, two bytes, and the console
makes its name again from its path (`soundCardName`, the converter's own
way of naming) -- some 13 KB less of a DS's heap, every map.
The map being played is mounted with its archive's index -- its files,
their names and how each is packed, 6 to 31 KB -- in a fixed buffer of 32 KB
(`shared/HlArchive.hpp`), not on the heap: one map after another goes into
the same memory. The converter warns about an archive whose index would not
fit, which is then mounted on the heap. Another map's header (for a save,
the menu's games, a change of level) is read from its archive without
mounting it (`NEA_NpacPeek`).
A level is in pieces of 256 KB at most, each compressed on its own, because
a member is inflated whole beside where it is going and a DS has not the
memory to do that to a level. `--no-compress` stores everything.

**Finding the way.** The game works out, the first time a map is run,
which of its path nodes can be walked between, by what size of creature and
through which doors, and writes that beside the map
(`maps/graphs/<map>.nod`); those files come with the game, and the converter
reads them (`NodGraph`): the nodes, the links for small things, people and
large things, and the door or breakable thing each link passes through. A
link's length is kept in sixteenths of a unit (`kPathLinkShift`; c1a4's
longest, 3,544 units, is 56,697 of them), and a route adds them as they
are, as the game's FindShortestPath adds its float lengths -- no more for a
node passed -- so of two ways nearly as long it takes the game's. A map
without the game's graph has its nodes joined by the converter, which then
adds ways DOWN from ledges as well; with the game's graph there are none
of those, as its monsters have none. A map with something that flies (an
alien controller, placed or made) keeps the nodes in the air as well
(`info_node_air`), joined only to each other: from the game's graph, or,
without one (an install that never ran the map: of3a1, c4's controllers),
joined as the game joins them, where the line between is clear and a box
64 across goes from 32 over the one to 32 over the other. There is no table
of routes on the card: the console finds a route when it needs one
(`shared/HlWalk.hpp`, `pathStep`), over the links as they are at that
moment, read as the game's routing tables read them: a shut door is a way
for whoever opens doors (the SDK's bits_CAP_OPEN_DOORS: barney, the
scientist, the zombie, the vortigaunt, the soldier and the assassin), at
a small cost -- one a button opens too, and one the monsters may not open
(SF_DOOR_NOMONSTERS). Whoever comes up to it on its way opens it and the
others of its name, as the game's OpenDoorAndWait does, unless the
monsters may not open it: then it finds it shut, as it finds a crate (a
func_breakable is a way in the tables, too), and its task fails and it
routes again (`tools/ref/diag/route_*.txt`, `tools/ref/nodroutes.py`).
A door held shut by its master, or a box to push, is no way. Monsters go to where
they last saw the player, give up after a while and go home; soldiers take
cover they can reach. Scientists and guards follow the player on USE and
stay on USE again; a scientist runs out of sight of what would kill him.
A guard fights it, after the game's own guard: he keeps the enemy he has
until it is dead or six seconds out of sight (and takes another only in
place of none, of one he cannot see, or of one twice as far off); he
turns to it as fast as the game turns him, draws, and fires only when he
faces it with nothing in the way -- not the player, not a wall -- a real
round with the game's two degrees of wander, one to each of his firing
clips; hidden from him, he goes to where he saw it last; he follows only
when he has nothing to fight, and a standing guard stands again
afterwards. He leaves alone what a scene is playing and what the map
keeps caged. The player's rounds turn him by the game's rule: in a fight
they are strays; with no enemy about, one plainly aimed at him -- or a
second of any kind -- makes him an enemy, who follows nobody
(`shared/HlPeople.hpp`, `test_people`). Monsters see him as the game's do,
by its table of who hates whom (`shared/HlRelation.hpp`), and fight him
back; he talks as the game's guards do (`shared/HlAiTalk.hpp`). (A save keeps his grudge and
his drawn pistol with everything else.) People stand on what is under them, brushes included, go where a
lift they stand on goes, and fall when it breaks or is gone; the places
that hurt hurt them as they hurt the player -- which is what c1a1's
falling lift is made of: three scientists on a floor that breaks. The map's entity text, which the console never
read, stays in the stage (`maps/<map>.ent`) instead of in the level.

The loose files the archives are made from stay on the PC, in a **stage**
folder (`--stage <folder>`; by default a folder for that card in the user's
cache -- `~/.cache/hlds-convert/stage-<hash of the card's path>`, macOS's
`~/Library/Caches`, Windows' `%LOCALAPPDATA%` -- or `<card root>-stage` where
a card has one there already from before; the installer's window keeps its
own in its cache folder): a texture or a sound shared by fifty maps is made
once there and found again by the next run.

**The hub** (`tools/hlds-convert/gui/Hub.cpp`) is the converter's window: a
menu, and a page each for installing games, the card, who is online, help
and settings. What decides anything is in `install/`, which knows nothing of
Qt and is tested without it (`test_install`, `test_hub`).
- *Installing* is the installer below, a child of the hub, made anew for each
  use. The rest of the hub works while it converts; nothing else writes to a
  card then.
- *My card* reads each game's `manifest.bin` (`install/CardState.cpp`).
  Whether a game's program is this version's is told by its bytes, not by the
  manifest, which keeps the version that converted the maps. Updating it is
  `put-rom`'s own code. Installing a game again does no more than that when
  its maps on the card stand (`mapsStand`): all those chosen, by a release
  from `kMapsSince` on (`Converter.hpp`), in this version's format. The card
  does not say which language or models its maps were made with, so the Ready
  page says what it leaves out and has a box to convert them all the same.
  **A change that makes maps, or what they share, come out otherwise sets
  `kMapsSince` to the next release**, or players keep the old ones. Saved games
  are copied to the player's documents and
  back (`install/SaveBackup.cpp`), without `wifi.ini`: it has the network's
  key in it.
- *Online* reads the relay's `status.json` every 30 s while the window is
  shown. A room says its map as a hash, so a map of the player's own is named
  only if it is in their game folder.
- *New versions* (`gui/Updater.cpp`): GitHub's latest release, asked once a
  day unless turned off. The hub says it is out and opens the download page.
  Only the AppImage can put it in, after a click: the file must have the
  SHA-256 the release's `SHA256SUMS.txt` gives, and is written beside the old
  one and renamed over it, under the old one's name. That catches a damaged
  download, not a release somebody else made: nothing is signed. On Windows
  v0.8.0 fetched the next setup and ran it with no questions. A program that
  fetches another and runs it is what virus scanners look for, and its setup
  was flagged, so none of that is compiled there any more.
- *Secure connections* are the system's: Windows' Schannel, macOS's own, and
  on Linux the system's OpenSSL, which Qt opens as it runs. The packages'
  scripts cannot see that need in the programs, so they name it themselves.
  `hlds-convert-gui --version` says which was found, and CI wants one in every
  package.

**The Windows setup** (`tools/package/windows/hlds-convert.iss`, Inno Setup)
goes into the player's own programs, so that neither it nor an update asks
for an administrator. The uninstaller asks before it deletes what was
converted or the settings, and keeps both if run silently. It does not touch
a card or the backups. `check-setup.sh` installs it, installs it again over
itself and uninstalls it, on each processor's CI.

**The installer** (`tools/hlds-convert/gui/Installer.cpp`) asks which games to install
after the console: Half-Life in its four parts, Blue Shift, Opposing Force
(not for a DS), in any mix. An expansion needs Half-Life's `valve` folder
beside it, for what it has not got of its own, but not Half-Life converted:
a `valve` folder without Half-Life's maps will do. Each game is converted
into the cache's card folder, then copied (`planCopy`, `install/`) game by
game: only the games chosen are copied, and only their files no longer
wanted are removed, after the new manifests are in place (before, only
when the card would not have the room otherwise), so a copy stopped part
way leaves each old manifest with every map it lists.

**A game's maps on the card** are replaced by those chosen (the default),
added to, or the chosen are taken off (`install::CardMode`; the command
line's `cook --maps a,b --mode add|replace` and `remove`). Whatever the
mode, what the maps share is made again from the maps the card ends with,
whichever run, computer or stage cooked them (`Converter::finishCard`):
- the common archive gathers the words and weapons of those maps' levels,
  read from the stage or, when it has not got one, out of the map's own
  archive; a member the stage has not got is taken from the common archive
  the card had;
- a Download Play group is made again only if the stage has every map of
  it; else it is kept as the card has it, and the converter says so;
- a track no map left starts goes, the intro's apart;
- the manifest keeps what it said of a map the stage has not reckoned (a
  DS's room, what a guest has room for).

The installer cooks into its cache and copies that as it stands, so it
first makes the cache hold the card's maps: a map the card keeps that this
computer has not converted (a card converted on another) is converted
again if it is in the game folder, or copied off the card if it is not.
Taking maps off cooks nothing else, and never every map of a game.

Each map is converted by the installer's program started again for it
(`--cook-one`), so a map that brings the converter down takes nothing else
with it. **Stop** tells each of those programs, by closing what it reads
(as also happens when the installer itself is gone, so none is left
converting alone); a map stops between two of its textures or two stages
of its cook, and its files are whole files or none (`writeFileAtomic`). One
that has not stopped ten seconds later is ended. The run ends on a page that
says it stopped, with a button to delete what was converted.

**Numbers whatever the locale.** Qt puts the C library in the system's
locale at start, and C's `atof`, `strtod`, `sscanf` and `printf` then read
and write numbers with that locale's decimal point: on a French or German
system `atof(".2")` was 0 and `atof("1.5")` 1, so the installer cooked a
multi_manager's 0.2 s waits as none (of1a2's lights then fired each other
hundreds of times a frame) and an angle of 22.5 as 22. The converter reads
and writes every number through `hlds/NumberText.hpp` (`readNumber`,
`fixedText`), which keep C's own rules with a '.', whatever the locale;
the installer's programs also put `LC_NUMERIC` back to "C" after Qt
starts. Floating-point `std::from_chars` would do it too, but Apple's
library has none for the macOS versions the converter is built for.
`test_locale` cooks c1a0 and of1a2 under C and under fr_FR and wants the
same bytes. `kCookRecipe` (`Converter.hpp`) is in each map's stamp: raising
it makes the installer cook every map again.

A run in progress is noted in the cache (`install.ini`: the games, their
maps, the card, the console, the options), and the note goes once the run
has finished. With one there, the hub's first page says what it was, how
far it got (the maps whose stamps this program would keep) and how much it
holds on the computer, and offers to carry on (the installer's pages filled
in, up to Ready) or to start over (the converted files deleted, a disc
image's copy kept).

`build/convert/hlds-testmap <folder>` writes a small synthetic map -- one room
with a door, a button, a lift and one brush of each drawing class -- that can
be cooked and booted in seconds and contains no game data. It is the quickest
way to look at a rendering or logic change on the console.
