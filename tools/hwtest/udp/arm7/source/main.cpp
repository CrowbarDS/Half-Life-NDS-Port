// The UDP probe's ARM7: the buttons, the card and the Wi-Fi, run as the
// game's ARM7 program runs them (arm7/source/main.cpp) -- the wireless in a
// thread of its own, woken every 2 ms, and the buttons read by the loop and
// not by the interrupt -- so that what is measured holds for the game.

#include <cstdint>

#include <dswifi7.h>
#include <nds.h>

namespace
{
    constexpr int kTimer = 0; // (2 and 3 are libnds's clock)
    constexpr int kTurnsPerSecond = 500;
    volatile bool leaving = false;
    volatile bool vblankDue = false;
} // namespace

int main()
{
    enableSound();
    readUserSettings();
    ledBlink(LED_ALWAYS_ON);
    touchInit();
    irqInit();
    fifoInit();
    systemCounterSetup();
    Wifi_SetThreadConfig(10, nullptr, 3072);
    installWifiFIFO();
    installSoundFIFO();
    installSystemFIFO();
    setPowerButtonCB([] { leaving = true; });
    initClockIRQSystemTask();
    irqSet(IRQ_VBLANK, [] { vblankDue = true; });
    irqEnable(IRQ_VBLANK);
    timerStart(kTimer, ClockDivider_64, static_cast<u16>(TIMER_FREQ_64(kTurnsPerSecond)), [] {});
    for (std::uint32_t turns = 0; !leaving; ++turns)
    {
        cothread_yield_irq(IRQ_TIMER(kTimer));
        if (vblankDue)
        {
            vblankDue = false;
            const int ime = enterCriticalSection();
            inputGetAndSend();
            leaveCriticalSection(ime);
        }
        Wifi_Poll();
        // (That this loop still goes round, for the ARM9 to tell.)
        if (turns % kTurnsPerSecond == 0)
            fifoSendValue32(FIFO_USER_01, turns / kTurnsPerSecond);
    }
    return 0;
}
