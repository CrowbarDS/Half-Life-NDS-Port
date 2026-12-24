#include "hlds/HeavyMaps.hpp"

#include <string>

namespace hlds
{
    bool isHeavyMap(std::string_view name)
    {
        std::string lower(name);
        for (char &c : lower)
            c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
        for (const char *map : {"pool_party", "contamination", "disposal", "rocket_frenzy"})
        {
            if (lower == map)
                return true;
        }
        return false;
    }
} // namespace hlds
