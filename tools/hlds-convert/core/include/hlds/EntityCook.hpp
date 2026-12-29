#pragma once

// The map's entities that DO something, turned into logic records.
//
// On the PC an entity is a bag of text keys that the game parses when the map
// loads and keeps consulting as it runs. On the DS none of that happens: this
// reads the keys once, here, and writes down what they amount to -- a door's
// travel as a vector, a wait as milliseconds, a name as a number -- so that
// the console only ever sees fixed records (LogicRecord, shared/HlLevel.hpp)
// and the code that runs them (shared/HlLogic.hpp) never touches a string.
//
// Classes this does not know are COUNTED, not refused. A map with monsters and
// sound entities still cooks; the count is how far the port has to go.

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "HlLevel.hpp"
#include "hlds/SoundCook.hpp"
#include "hlds/TitlesFile.hpp"
#include "hlds/BrushInfo.hpp"
#include "hlds/BspFile.hpp"
#include "hlds/EntityParser.hpp"
#include "hlds/HeldPlaces.hpp"
#include "hlds/LevelWriter.hpp"

namespace hlds
{
    class WadFile;

    struct LogicCook
    {
        /// The map's own decals as the converter laid them (MarkPieces;
        /// `decals` given to cookLogic): how many, how many the game puts
        /// on nothing, how many are cut to the faces under them, into how
        /// many pieces, what those cost drawn, and their bytes.
        int marksLaid = 0, marksNowhere = 0, marksCut = 0, markPieces = 0, markPolygons = 0, markBytes = 0;
        std::vector<hldata::LogicRecord> records;
        std::vector<hldata::LogicAux> aux;
        std::vector<hldata::PathCorner> corners;
        std::vector<std::uint32_t> nameHashes; ///< by name id
        std::vector<hldata::Landmark> landmarks;
        std::vector<char> strings;
        std::vector<hldata::ModelRef> modelRefs;
        std::vector<hldata::ActorRecord> actors;
        /// The sounds the map plays, as the game's own paths under sound/
        /// ("doors/doormove2.wav", lower-case); empty where the map has no
        /// use for a common sound. The index is the index in the level's
        /// Sounds. `soundLoops` says which go round.
        std::vector<std::string> sounds;
        std::vector<bool> soundLoops;
        /// ... and which are a weapon's the map has not (`lazyModels`): read
        /// when first played, out of the common archive, not the map's.
        std::vector<bool> soundLazy;
        std::vector<hldata::LogicSound> logicSounds; ///< parallel to `records`
        /// The sprites the map draws, as the game's own paths
        /// ("sprites/flare1.spr", lower-case), the common ones first; and
        /// whether each is drawn as light, whatever its file says.
        std::vector<std::string> sprites;
        std::vector<bool> spriteLights;
        std::vector<hldata::SentenceRecord> sentences;
        std::vector<hldata::SentenceWord> sentenceWords;
        std::uint16_t powerLines = 0; ///< LevelHeader::powerLines
        std::vector<hldata::RoomRecord> rooms;
        /// What soldiers call out, if the map has any: kSpeechGroups *
        /// kSpeechLines indices into `sentences` (0xFFFF: none).
        std::vector<std::uint16_t> speech;
        /// What the map writes on the screen (their text is in `strings`).
        std::vector<hldata::MessageRecord> messages;
        /// The marks' pictures (HlUi.hpp): the map's own its infodecals
        /// name, by number from kDecalMapFirst (their names in decals.wad,
        /// lower-case), and for each the game's picture it is drawn as if the
        /// map's sheet has no room for it; the game's own pictures its
        /// infodecals name; and whether a fight can crack glass on it.
        std::vector<std::string> markNames;
        std::vector<std::uint8_t> markFallbacks;
        std::vector<std::uint8_t> markGameUsed;
        bool markGlass = false;
        /// The pieces of sprites its ctf_hudicons show, by cell
        /// (kHudIconCells at most).
        std::vector<HudIconPiece> hudIcons;
        /// By entity index: its logic record, or -1.
        std::vector<int> recordOfEntity;
        /// ... and the actor it is, or -1 (one of a maker's or a flock's
        /// many: -1).
        std::vector<int> actorOfEntity;
        int names = 0; ///< distinct target names
        /// Classes with no logic record and no other handling, with how many
        /// entities of each the map has.
        std::map<std::string, int> unsupported;
    };

    /// Whether `name` (lower-case, with its "{") is one of the map's own
    /// marks' pictures -- a hand's print, a pool, a wall's crack or dent:
    /// HlUi.hpp's kDecalMapFirst -- and if so, the game's picture it is drawn
    /// as where the map's sheet has no room for it, and its size (units).
    bool markOwn(const std::string &name, int &fallback, int &size);

    /// The name, in a multiplayer map's models, of the one the other
    /// players are seen as.
    inline constexpr const char *kPlayerModelName = "player";

    /// Whether the map is one for a game between consoles: it has places
    /// for players to come in (info_player_deathmatch).
    bool isMultiplayerMap(const std::vector<Entity> &entities);

    /// In every map, Opposing Force's guns on mounts (func_tank_of...)
    /// become Half-Life's, which they are: the entity's class is changed,
    /// here, before anything is cooked from it.
    void standInEntities(std::vector<Entity> &entities);
    /// A map that begins in the dark (worldspawn's "startdark") is given
    /// what makes it so: a fade from black, held first, set off once as the
    /// map begins.
    void addStartDark(std::vector<Entity> &entities);
    /// The track a map begins with (worldspawn's "sounds"): a music record
    /// fired once as the map starts.
    void addStartMusic(std::vector<Entity> &entities);
    /// They Hunger's end: ten seconds after its credits' last card comes
    /// up, the game goes back to its title.
    void addHungerEnd(std::vector<Entity> &entities);

    /// A model a map needs, and the sequences of it the map plays.
    struct ModelNeed
    {
        std::string name; ///< lower-case, no directory or extension: "scientist"
        std::string file; ///< as the game names it: "models/scientist.mdl"
        std::vector<std::string> clips; ///< sequence labels, lower-case
        std::vector<std::string> dsiClips; ///< ... and a DSi's besides
        /// What a player holds (HlWeaponBundle.hpp): baked to one piece,
        /// relative to the hand.
        bool held = false;
        bool firstSequence = false;     ///< ... and whichever its first sequence is
        /// How far its first attachment is from its origin as its first
        /// sequence begins is wanted (an Opposing Force rope's segment: how
        /// long it is).
        bool reach = false;
        /// ... and every sequence the game's code may choose by what it is for
        /// (its activity): a monster that thinks as the game's do. On a DSi
        /// only (a .dsi.hmd) when `dsActivities` says what the DS keeps.
        bool activities = false;
        /// What a DS keeps of those: for each of these activities the
        /// heaviest clip, unless `clips` has one for it already. (What is left
        /// out the game's code goes without -- a plain death for one by where
        /// the blow landed -- but for a turn: that is kept as the game's code
        /// sees it, played with the idle's frames, "turn>idle", since how
        /// fast a monster turns goes by it.)
        std::vector<std::uint8_t> dsActivities;
        /// The skins its actors start in, a bit each, where each keeps the
        /// one it starts in -- the people's, the dead's (They Hunger's people
        /// have five, each a copy of what it paints otherwise): only those
        /// are cooked (skinsCooked). Unless `skinsChange`: one of them
        /// changes it as it plays (a monster that blinks), or is no person.
        std::uint32_t skins = 0;
        bool skinsChange = false;
        /// The "body" each of the map's actors of it is cooked with
        /// (predictedBody), each once: the heads its skin is laid out for
        /// (ModelLean::keep) -- until the actors are cooked, which say for
        /// certain.
        std::vector<int> bodies;
        /// ... and each of those who may come in from next door
        /// (addVisitorNeeds).
        std::vector<int> visitorBodies;
        /// A soldier among them: one may lead his squad, in head 1.
        bool leader = false;
        /// One whose head changes as it plays (a pit drone's spikes): every
        /// head of it is kept.
        bool bodiesChange = false;
    };

    /// The "body" the cook gives the actor `entity` makes, the `e`-th of its
    /// map (the head a scientist is given where the map says any, a
    /// soldier's by his guns...). 0 for no actor.
    int predictedBody(const Entity &entity, std::size_t e);

    /// The skins `need` is cooked in, a bit each (ModelLean::skinMask), in
    /// a map of `game`: those its people start in and the first (every one,
    /// where one of them changes its skin as it plays).
    std::uint32_t skinsCooked(const ModelNeed &need, hldata::GameId game);

    /// Whether an actor of `kind` keeps the skin it starts in: one of the
    /// people, or the dead.
    bool keepsSkin(hldata::ActorKind kind);

    /// Which of They Hunger's zombies' voices (kZombieVoice) the map's
    /// "message" names: the folder of its sounds, any case; 0 (its own) for
    /// none, "zombie", or one the game has not got.
    int hungerZombieVoice(std::string_view message);

    class MdlFile;

    /// The clips of `mdl` that `need` asks for: what a DS's file has (`ds`),
    /// and a DSi's (`dsi`) -- the DS's first, then the rest of those for an
    /// activity. Equal when there is nothing more for a DSi.
    void modelClips(const MdlFile &mdl, const ModelNeed &need, std::vector<std::string> &ds,
                    std::vector<std::string> &dsi);

    /// What the map's entities need by way of models: every model some actor
    /// is made of, with the clips those actors stand in and are scripted to
    /// play. Nothing is read from the models themselves.
    std::vector<ModelNeed> collectModelNeeds(const std::vector<Entity> &entities);

    /// Add to `needs` what the actors who may ARRIVE from a neighbouring map
    /// need, as the console takes them across (HlTransition.hpp's
    /// makeArrival): whatever thinks near the landmark called `landmark`
    /// there, that it sees (by `bsp`'s visibility, the neighbour's, if given)
    /// in its transition volume if it has one -- the zombie after the player,
    /// the guard who opens the tram's door at the station; whatever has a name
    /// there too; and one of the people, from anywhere, who may be following
    /// the player. This map must have their models, with the clips its
    /// scripts have them play. Not for one that cannot move from where it is
    /// (a turret, a barnacle, a leech): that comes only into a map that has
    /// its model already. `families`, if given, gains the game's families
    /// those actors need (familyBit of each: their code, loaded with the map).
    /// `extra`, if given, gains instead the models (and families) only those
    /// who come along with no name need, that the map had not -- a DS has
    /// those only where its sounds leave room for them (Converter); without
    /// it they are as the rest.
    struct VisitorOnly
    {
        std::string file;        ///< as ModelNeed::file
        std::string name;        ///< ... and ModelNeed::name
        std::uint8_t family = 0; ///< the GameFamily its code is in
    };
    void addVisitorNeeds(const std::vector<Entity> &entities, const std::vector<Entity> &neighbour,
                         const std::string &landmark, std::vector<ModelNeed> &needs,
                         std::uint8_t *families = nullptr, const BspFile *bsp = nullptr,
                         std::vector<VisitorOnly> *extra = nullptr);

    /// Whether the player can come back from `neighbour` to the map called
    /// `map` by the landmark `landmark`: the neighbour has a changelevel to
    /// it, with that landmark, that can fire -- one the player walks into,
    /// or one with a name something can fire it by. (A use-only one with no
    /// name never fires: of1a1's back to of0a0.) Only then may anyone walk
    /// in from there (addVisitorNeeds). `map` empty: back to any map, by
    /// that landmark (the tests' games do not know their own map's name).
    bool wayBackFrom(const std::vector<Entity> &neighbour, const std::string &map, const std::string &landmark);

    /// How near a held place's eye someone must be for their skin to be
    /// one of the last made smaller: across a small room.
    inline constexpr double kHeldSkinReach = 256.0;

    /// The models (by file, as ModelNeed::file) of the actors who are seen
    /// close from a held place (HeldPlaces.hpp): who stands, or is sent by a
    /// script to stand, within kHeldSkinReach of its eye. The Osprey's
    /// soldiers in of0a0, a yard from the player for the whole flight.
    std::vector<std::string> modelsNearHeld(const std::vector<Entity> &entities, const std::vector<HeldPlace> &held);

    /// The held models (v_*) of the weapons a map gives of itself: lying on
    /// it, in what breaks, handed out as its players begin, and left by its
    /// guards and its soldiers. None where the players are alien slaves, who
    /// have their own hands and take up nothing else.
    std::set<std::string> weaponsOnMap(const std::vector<Entity> &entities);

    /// Add to `needs` what a multiplayer map needs besides: the model the
    /// other players are seen as (kPlayerModelName), with what a body does
    /// whole. Nothing, for any other map.
    void addMultiplayerNeeds(const std::vector<Entity> &entities, std::vector<ModelNeed> &needs);

    /// Add to `needs` the spent casings out of the guns (the game's
    /// EjectBrass: models/shell.mdl and shotgunshell.mdl), where something
    /// fires them: the player, if `playerArmed` (the pistol, the MP5 or the
    /// shotgun may be in hand), or a soldier or an assassin among `needs`
    /// (the map's own, or one come from next door). And the M249's case and
    /// link (saw_shell.mdl, saw_link.mdl) where v_saw is among `needs`.
    void addCasingNeeds(bool playerArmed, std::vector<ModelNeed> &needs);

    /// ... and the grenades in flight, as the game's models of them: a hand
    /// grenade (models/w_grenade.mdl, with the "toss" it spins through in
    /// the air and the "roll1" it rolls with) where the player may have one
    /// (`playerGrenades`), and the launcher's (models/grenade.mdl) where the
    /// MP5 may be in hand (`playerLauncher`); both where a soldier is.
    void addGrenadeNeeds(bool playerGrenades, bool playerLauncher, std::vector<ModelNeed> &needs);

    /// `models` are the names of the models that were cooked for this map
    /// (ModelNeed::name), in the order they will be in the level: an actor
    /// whose model is not among them is left out.
    /// `brushRecordOfEntity` gives, by entity index, the Brush record the
    /// cooker made for that entity, or -1.
    /// `book` is the game's sentences.txt, if it was there to be read: the
    /// lines the map speaks are looked up in it. `titles` is its titles.txt,
    /// likewise: what the map's messages say and how they are shown.
    /// `chapter` is the name, in titles.txt, of the title of the chapter the
    /// map is part of (Converter works it out: chapterOf); empty if unknown.
    void cookLogic(const BspFile &bsp, const std::vector<Entity> &entities,
                   const std::vector<int> &brushRecordOfEntity,
                   const std::vector<std::string> &models, LogicCook &out,
                   const SentenceBook *book = nullptr, const TitlesBook *titles = nullptr,
                   const std::string &chapter = std::string(),
                   const std::vector<std::string> &lazyModels = {}, const WadFile *decals = nullptr);

    /// How far a door or button travels: the engine's formula, from the
    /// direction it moves in, the size of its brush and its "lip".
    void moverTravel(const double *direction, const double *size, double lip, double *out);
    /// A brush model's size along `axis` as the game has it (its entity's
    /// pev->size): the map's bounds, spread a unit each way by the engine.
    double engineSize(const BspModel &model, int axis);

    /// An entity's angles (pitch, yaw, roll; degrees) as the engine reads
    /// them: "angle" N is (0, N, 0), and of it and "angles" the one written
    /// last is what counts.
    void entityAngles(const Entity &entity, double *out);

    /// The direction an entity's "angles" / "angle" key means for a mover: -1
    /// is up and -2 is down, anything else is a compass heading.
    void moverDirection(const Entity &entity, double *out);

    /// How an ambient_generic's pitch and volume change as it plays, as the
    /// game reads its keys: its "preset" (which takes the place of all the
    /// rest, "health" too), or its own ramps, fades and wobble. False if it
    /// plays as its record says (none of them, and a pitch the record holds).
    bool ambientRampOfEntity(const Entity &entity, hldata::AmbientRamp &ramp);
} // namespace hlds
