#pragma once

// What the console's side of online play (dll/online/NetRelay.arm.cpp) asks
// of the console, on a computer: the time, the card's folder, the wireless
// library and its IP stack's sockets. test_console.cpp answers for each, with
// the relay's own core at the other end of the "network".
//
// These headers stand in the console's (nds.h, dswifi9.h, <sys/socket.h>...)
// for that one source file, and are seen by nothing else.

#include <cstddef>
#include <cstdint>
#include <string>

#include "HlGame.hpp"

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;

struct Global
{
    static std::uint32_t vblanks();
    std::string dataPath(const char *name) const;
};
extern Global global;

bool isDSiMode();
void cothread_yield();

// ---------------------------------------------------------------- dswifi
struct Wifi_AccessPoint
{
    char ssid[33];
    u8 ssid_len;
};
inline constexpr int INIT_ONLY = 1, WIFI_ATTEMPT_DSI_MODE = 2;
inline constexpr int ASSOCSTATUS_ASSOCIATED = 1, ASSOCSTATUS_CANNOTCONNECT = 2;
inline constexpr int WIFIGETDATA_MACADDRESS = 0;
enum
{
    WSTAT_RXQUEUEDPACKETS,
    WSTAT_RXQUEUEDLOST,
    WSTAT_TXQUEUEDPACKETS,
    WSTAT_TXQUEUEDREJECTED,
    WSTAT_ARM7_UPDATES,
};
bool Wifi_InitDefault(int flags);
int Wifi_GetInitFailStage();
void Wifi_InternetMode();
void Wifi_ScanMode();
bool Wifi_LibraryModeReady();
void Wifi_AutoConnect();
void Wifi_DisconnectAP();
int Wifi_AssocStatus();
int Wifi_GetNumAP();
void Wifi_GetAPData(int index, Wifi_AccessPoint *ap);
void Wifi_SetIP(u32, u32, u32, u32, u32);
int Wifi_ConnectSecureAP(Wifi_AccessPoint *ap, const u8 *key, std::size_t size);
u32 Wifi_GetIP();
int Wifi_GetData(int what, int size, u8 *out);
u32 Wifi_GetStats(int what);
void Wifi_LwipInstall();
int Wifi_LwipResolveBegin(const char *name);
int Wifi_LwipResolvePoll(std::uint32_t *address);
void Wifi_LwipResolveCancel();

// --------------------------------------------------------------- sockets
struct in_addr
{
    std::uint32_t s_addr;
};
struct sockaddr
{
    u8 sa_len, sa_family;
};
struct sockaddr_in
{
    u8 sin_len, sin_family;
    u16 sin_port;
    in_addr sin_addr;
};
using socklen_t = std::uint32_t;
inline constexpr int AF_INET = 2, SOCK_DGRAM = 2, MSG_DONTWAIT = 8;
u16 htons(u16 value);
int socket(int, int, int);
int closesocket(int);
int sendto(int, const void *, std::size_t, int, const sockaddr *, socklen_t);
int recvfrom(int, void *, std::size_t, int, sockaddr *, socklen_t *);
