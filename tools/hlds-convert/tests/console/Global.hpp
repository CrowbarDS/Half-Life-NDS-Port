#pragma once

// The console's Global, and what little of libnds its map files' code
// (source/net/MapShare.cpp) asks for, on a computer: for test_mapshare.cpp,
// which answers for each, and seen by nothing else. (The card is a folder.)

#include <cstdint>
#include <string>

#define HL_TWL_CODE
#define TWL_CODE
#define TWL_DATA
#define TWL_BSS

struct Global
{
    static std::uint32_t vblanks();
    std::string gameDir() const;
    bool ps2Folder = false;
};
extern Global global;
