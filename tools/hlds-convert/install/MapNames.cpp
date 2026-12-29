#include "MapNames.hpp"

#include "HlGame.hpp"
#include "HlLevel.hpp"
#include "HlNet.hpp"

namespace hlds::install
{
    std::string mapNamed(std::uint32_t hash, const std::vector<std::string> &others)
    {
        static constexpr const char *kMaps[] = {
            "boot_camp", "bounce", "contamination", "crossfire", "datacore", "disposal", "doublecross", "frenzy", "gasworks",
            "lambda_bunker", "pool_party", "rapidcore", "rocket_frenzy", "rustmill", "snark_pit", "stalkyard", "subtransit",
            "undertow", "xen_dm",
            "op4_bootcamp", "op4_datacore", "op4_demise", "op4_disposal", "op4_gasworks", "op4_kbase", "op4_kndyone",
            "op4_meanie", "op4_outpost", "op4_park", "op4_repent", "op4_rubble", "op4_xendance", "op4cp_park",
            "op4ctf_biodomes", "op4ctf_chasm", "op4ctf_crash", "op4ctf_dam", "op4ctf_gunyard", "op4ctf_hairball",
            "op4ctf_mortar", "op4ctf_power", "op4ctf_repent", "op4ctf_wonderland", "op4ctf_xendance"};
        if (hash == 0)
            return {};
        for (const char *map : kMaps)
        {
            if (hldata::nameHash(map) == hash)
                return map;
        }
        for (const std::string &map : others)
        {
            if (hldata::nameHash(map.c_str()) == hash)
                return map;
        }
        return {};
    }

    std::string matchKind(int game, int mode, const std::string &map)
    {
        // (Decay is played by two together, whatever the mode says.)
        if (game == hldata::kGameDecay)
            return "Co-op";
        // (The console says teamplay of it, and its map the rest.)
        if (mode == hldata::kNetModeCtf || map.rfind("op4ctf_", 0) == 0)
            return "Capture the Flag";
        if (mode == hldata::kNetModeDeathmatch)
            return "Deathmatch";
        if (mode == hldata::kNetModeTeamplay)
            return "Teamplay";
        return "Match";
    }
} // namespace hlds::install
