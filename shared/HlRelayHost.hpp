#pragma once

// The project's relay (tools/relay), which the converter writes into a card's
// server.ini; and where it was before, which a card the converter gave then
// still says, and which is read as the new one. (Words, not arrays: the online
// library keeps its own copy of each.) On its own, without HlRelay.hpp's
// protocol, for the converter's installer.
#define HL_RELAY_HOST "vps-9c7b89aa.vps.ovh.net"
#define HL_RELAY_OLD_HOST "164.132.255.209"
