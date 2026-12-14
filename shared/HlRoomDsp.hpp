#pragma once

// The room the player is in, heard: the game's room DSP (HlRoomPresets.hpp)
// on what the console is playing. The ARM7's audio core runs this on the dry
// mix it captures (arm7/source), and the host tests run the same code: what
// they check is what the console does, sample for sample.
//
// The engine runs its DSP on the whole mix, at 22050 Hz, in stages, in this
// order (measured on the game itself: tools/ref/rooms.sh, roomfit.py):
//  1. the sound's own colour: a lowpass under water (five samples, the second
//     counted twice, a quarter each: half again as loud at the bottom). (The
//     preset's wandering loudness, weirdo 1's, the game does not do: its
//     weirdo 1 is its reverb and nothing more, to 0.06 dB.)
//  2. a reverb: two delay lines fed with the mix in mono, of the room's size
//     and seven tenths of it, each going round with its feedback (and dulled
//     each time, if the room says so: three parts of what comes round to one
//     of the last); what each line takes in -- the mix and what came round --
//     at 11/64, added to both sides;
//  3. an echo: one delay line, up to 0.4 s, fed with the mix and the reverb,
//     its feedback dulled or not (two parts of what comes round to one each
//     of the two before); what it takes in, a quarter, added to both sides;
//  4. the left side a little late (up to a tenth of a second): wider.
// Since the lines give out what they take in, not only what comes back, the
// sound itself is louder in a room: x1.25 with an echo, x1.34 with a reverb,
// x1.68 with both; and each return is one going-round quieter.
//
// Here stages 1 and 4 touch the sound itself, so they run at the output rate
// (32728 or 47605 Hz); 2 and 3 only add to it, so they run at the game's own
// base rate -- the output rate over three or four, about 11 kHz -- on the mix
// averaged down, and what they add is drawn back up in straight lines. What
// of it is the mix at once is the sound's own, made louder at the output
// rate; the lines add only what comes round. The game's filters, at 22 kHz,
// are said again at these rates (the same response up to 4 kHz).
//
// With the DSi's DSP doing the reverb and the echo (the room effects'
// Enhanced: shared/dsp/hl_dsp.h, the same maths), the lines here are left
// out (setLines): stages 1 and 4 still run here, and the sound itself is
// still made louder by what of the lines is the mix at once; the mix at the
// reverb's rate is handed out instead (process's `send`), for the DSP.
//
// A room changed: what the reverb and echo add fades out (a few milliseconds),
// the lines are emptied, the new room's numbers are taken, and it fades back
// in; the left side's lateness slides from the old to the new. Nothing clicks.
//
// Integer only, no division per sample (the ARM7 has none): std-only, for the
// host tests.

#include <cstdint>
#include <cstring>

#include "HlRoomPresets.hpp"

namespace hldata
{
    /// So many milliseconds in samples at `rate`: at least one if any, at
    /// most `most`.
    inline int roomSamples(int ms, int rate, int most)
    {
        if (ms <= 0)
            return 0;
        const int n = (ms * rate + 500) / 1000;
        return n < 1 ? 1 : (n > most ? most : n);
    }

    /// A room's reverb and echo at the reverb's rate `low`: the ARM7's
    /// (RoomDsp) and the DSi's DSP's (HlDspRoom.hpp) alike.
    struct RoomLines
    {
        int rvbLen1, rvbLen2; ///< the two reverb lines (0: none)
        int rvbFb;            ///< ... how much goes round (256ths)
        bool rvbLow;          ///< ... dulled
        int dlyLen;           ///< the echo's line (0: none)
        int dlyFb;            ///< ... how much comes back (256ths)
        bool dlyLow;          ///< ... dulled
        int zeroQ8;           ///< what of the lines is the mix at once (256ths)
    };

    inline RoomLines roomLines(int room, int low, int reverbMost, int delayMost)
    {
        const RoomPreset &p = kRoomPresets[room < 0 || room >= kRoomCount ? 0 : room];
        RoomLines out{};
        out.rvbLen1 = roomSamples(p.reverbMs, low, reverbMost);
        out.rvbLen2 = out.rvbLen1 != 0 ? (out.rvbLen1 * 71 + 50) / 100 : 0;
        out.rvbLen2 = out.rvbLen1 != 0 && out.rvbLen2 < 1 ? 1 : out.rvbLen2;
        out.rvbFb = p.reverbFb * 255 / 1000;
        out.rvbLow = p.reverbLow != 0;
        out.dlyLen = roomSamples(p.delayMs, low, delayMost);
        out.dlyFb = p.delayFb * 255 / 1000;
        out.dlyLow = p.delayLow != 0;
        // What of the lines is the mix at once: 11/64 of each reverb line,
        // a quarter of the echo, which the reverb's feeds too.
        const int reverbAtOnce = out.rvbLen1 != 0 ? 88 : 0;
        out.zeroQ8 = reverbAtOnce + (out.dlyLen != 0 ? (256 + reverbAtOnce) >> 2 : 0);
        return out;
    }

    /// The game's dulling at the reverb's rate: the reverb's a one-pole, of
    /// what comes round (256ths) to the last; the echo's two taps, of what
    /// comes round to the one before (fitted to the game's at 22,050 Hz, at
    /// 10909 or 11901 Hz) -- or, at the fine rate (23,802 Hz: the DSi's
    /// DSP's), the game's own three: half of what comes round, a quarter of
    /// each of the two before (within 1 dB of the game's; two taps can come
    /// no nearer than 4.5).
    inline constexpr int kRoomFineRate = 20000; ///< a reverb's rate above this is the fine one
    inline int roomReverbNewQ8(int low) { return low > kRoomFineRate ? 189 : (low > 11400 ? 223 : 226); }
    inline int roomDelayNewQ8(int low) { return low > 11400 ? 179 : 189; }
    inline bool roomDelayThreeTaps(int low) { return low > kRoomFineRate; }
    /// How much what a room adds fades by each sample of it, on a room
    /// changed (256ths): over 1.3 ms whatever the rate.
    inline int roomFadeStepQ8(int low) { return low > kRoomFineRate ? 8 : 16; }

    /// `ReverbMost`, `DelayMost`: the most the lines hold (100 ms and 400 ms
    /// at the reverb's rate: RoomDsp's, at 11.9 kHz; RoomDspFine's at 23.8).
    template <int ReverbMost, int DelayMost, bool Fine> class RoomDspT
    {
    public:
        static constexpr int kReverbMost = ReverbMost;
        static constexpr int kDelayMost = DelayMost;
        static constexpr int kLeftRing = 4096;   ///< more than 50 ms at 47.6 kHz (the most a room asks)
        static constexpr int kLowpassMost = 11;

        /// `rate`: the output rate (32728, 47605); `factor`: how many output
        /// samples to one of the reverb's (3 or 4; 2 for the DSi's DSP's
        /// rooms, which the ARM7 sends at that rate: Enhanced).
        void init(int rate, int factor)
        {
            std::memset(this, 0, sizeof(*this));
            rate_ = rate;
            factor_ = factor < 1 ? 1 : (factor > 4 ? 4 : factor);
            low_ = rate_ / factor_;
            // (The average of 2 x factor samples, in Q15.)
            meanQ15_ = (32768 + factor_) / (2 * factor_);
            for (int k = 0; k < factor_; ++k)
                stepQ8_[k] = static_cast<std::int16_t>((k + 1) * 256 / factor_);
            // The game's lowpass at this rate: so many samples summed, and one
            // of them again (fitted to its response below 9 kHz, within 5% at
            // 32 kHz, 8% at 47; and the top, which the game's 22 kHz has not,
            // held under a tenth).
            const bool high = rate_ > 40000;
            taps_ = high ? 11 : 7;
            lpBoxQ8_ = high ? 31 : 46;
            lpTap_ = high ? 3 : 1;
            lpTapQ8_ = high ? 56 : 52;
            // ... and its dulling, at the reverb's rate: the reverb's a
            // one-pole, the echo's two taps (three at the fine rate).
            rvbNewQ8_ = roomReverbNewQ8(low_);
            dlyNewQ8_ = roomDelayNewQ8(low_);
            dly3_ = roomDelayThreeTaps(low_);
            fadeQ8_ = roomFadeStepQ8(low_);
            wetGain_ = 256;
            dryQ8_ = 256;
            lines_ = true;
            room_ = 0;
            pending_ = -1;
            apply(0);
        }

        /// The room to go to (0..28; anything else is 0). It is taken a few
        /// milliseconds on, once what the last one added has faded.
        void setRoom(int room)
        {
            room = room < 0 || room >= kRoomCount ? 0 : room;
            if (room != room_ || pending_ >= 0)
                pending_ = room;
        }
        int room() const { return pending_ >= 0 ? pending_ : room_; }

        /// Whether the reverb and the echo are worked out here (Classic) or
        /// not (the DSP's: Enhanced). Before any sound, after init.
        void setLines(bool on) { lines_ = on; }

        /// One sample of the mix (mono, the reverb's rate) through the
        /// reverb and the echo: what they add, faded, less what of it is the
        /// mix at once. (Public for the tests: the DSP's model is held to it.)
        int lowSample(int m)
        {
            // A room changing: what is added fades, the room is taken, it
            // comes back.
            if (pending_ >= 0)
            {
                wetGain_ -= fadeQ8_;
                if (wetGain_ <= 0)
                {
                    wetGain_ = 0;
                    apply(pending_);
                    pending_ = -1;
                }
            }
            else if (wetGain_ < 256)
            {
                wetGain_ += fadeQ8_;
            }
            // (The sound itself, louder by what of the lines is the mix at
            // once: faded with the rest.)
            dryQ8_ = 256 + ((zeroQ8_ * wetGain_) >> 8);
            if (!lines_)
                return 0;
            int added = 0;
            if (rvbLen1_ != 0)
            {
                int d1 = rvb1_[rvbAt1_], d2 = rvb2_[rvbAt2_];
                if (rvbLow_)
                {
                    // (Dulled each time round: mostly what comes round, a
                    // little of the last.)
                    d1 = (rvbNewQ8_ * d1 + (256 - rvbNewQ8_) * rvbLast1_) >> 8;
                    d2 = (rvbNewQ8_ * d2 + (256 - rvbNewQ8_) * rvbLast2_) >> 8;
                    rvbLast1_ = d1;
                    rvbLast2_ = d2;
                }
                const int in1 = clamp(m + ((d1 * rvbFb_) >> 8)), in2 = clamp(m + ((d2 * rvbFb_) >> 8));
                rvb1_[rvbAt1_] = static_cast<std::int16_t>(in1);
                rvb2_[rvbAt2_] = static_cast<std::int16_t>(in2);
                rvbAt1_ = rvbAt1_ + 1 == rvbLen1_ ? 0 : rvbAt1_ + 1;
                rvbAt2_ = rvbAt2_ + 1 == rvbLen2_ ? 0 : rvbAt2_ + 1;
                added += ((in1 + in2) * 11) >> 6;
            }
            if (dlyLen_ != 0)
            {
                int d = dly_[dlyAt_];
                if (dlyLow_)
                {
                    // (Dulled: mostly what comes round, some of the one
                    // before -- or of the two before.)
                    // (The three only where the lines may run at the fine
                    // rate: not the ARM7's, which has no room for them.)
                    const int was = d;
                    if constexpr (Fine)
                    {
                        if (dly3_)
                            d = (2 * d + dlyLast_ + dlyLast2_) >> 2;
                        else
                            d = (dlyNewQ8_ * d + (256 - dlyNewQ8_) * dlyLast_) >> 8;
                        dlyLast2_ = dlyLast_;
                    }
                    else
                    {
                        d = (dlyNewQ8_ * d + (256 - dlyNewQ8_) * dlyLast_) >> 8;
                    }
                    dlyLast_ = was;
                }
                const int in = clamp(m + added + ((d * dlyFb_) >> 8));
                dly_[dlyAt_] = static_cast<std::int16_t>(in);
                dlyAt_ = dlyAt_ + 1 == dlyLen_ ? 0 : dlyAt_ + 1;
                added += in >> 2;
            }
            // (What is the mix at once is the sound's own: dryQ8_.)
            added -= (m * zeroQ8_) >> 8;
            return (clamp(added) * wetGain_) >> 8;
        }

        /// `count` samples of the dry mix in, the room's out (the same
        /// arrays may be given for both); and, if `send` is given, the mix
        /// at the reverb's rate written to it (one for each `factor`
        /// samples, as many as fell in this block): what the DSP is sent.
        /// Returns how many.
        int process(const std::int16_t *inL, const std::int16_t *inR, std::int16_t *outL, std::int16_t *outR,
                    int count, std::int16_t *send = nullptr)
        {
            int sent = 0;
            const RoomPreset *p = &kRoomPresets[room_];
            for (int i = 0; i < count; ++i)
            {
                int l = inL[i], r = inR[i];
                // 1. The sound's own colour.
                if (p->lowpass)
                {
                    sumL_ += l - histL_[lpAt_];
                    sumR_ += r - histR_[lpAt_];
                    histL_[lpAt_] = static_cast<std::int16_t>(l);
                    histR_[lpAt_] = static_cast<std::int16_t>(r);
                    const int back = lpAt_ >= lpTap_ ? lpAt_ - lpTap_ : lpAt_ - lpTap_ + taps_;
                    lpAt_ = lpAt_ + 1 == taps_ ? 0 : lpAt_ + 1;
                    l = clamp((sumL_ * lpBoxQ8_ + histL_[back] * lpTapQ8_) >> 8);
                    r = clamp((sumR_ * lpBoxQ8_ + histR_[back] * lpTapQ8_) >> 8);
                }
                // 2, 3. Down to the reverb's rate, once in `factor_`.
                acc_ += l + r;
                if (++phase_ == factor_)
                {
                    phase_ = 0;
                    wetFrom_ = wetTo_;
                    // (At most 8 x 32768 x 4096: 32 bits are enough.)
                    const int m = (acc_ * meanQ15_) >> 15;
                    if (send != nullptr)
                        send[sent++] = static_cast<std::int16_t>(m);
                    wetTo_ = lowSample(m);
                    acc_ = 0;
                    p = &kRoomPresets[room_]; // (a room may have been taken)
                }
                // ... and what they add, drawn back up (a reverb sample late);
                // what of it is the mix at once, on the sound itself.
                const int wet = wetFrom_ + (((wetTo_ - wetFrom_) * stepQ8_[phase_]) >> 8);
                l = clamp(((l * dryQ8_) >> 8) + wet);
                r = clamp(((r * dryQ8_) >> 8) + wet);
                // 4. The left side late.
                leftRing_[leftAt_] = static_cast<std::int16_t>(l);
                if (leftLen_ != 0 || leftFade_ != 0)
                {
                    const int now = leftRing_[(leftAt_ - leftLen_) & (kLeftRing - 1)];
                    if (leftFade_ != 0)
                    {
                        // (Sliding from the old lateness to the new.)
                        const int was = leftRing_[(leftAt_ - leftOld_) & (kLeftRing - 1)];
                        l = was + (((now - was) * (128 - leftFade_)) >> 7);
                        --leftFade_;
                    }
                    else
                    {
                        l = now;
                    }
                }
                leftAt_ = (leftAt_ + 1) & (kLeftRing - 1);
                outL[i] = static_cast<std::int16_t>(l);
                outR[i] = static_cast<std::int16_t>(r);
            }
            return sent;
        }

    private:
        static int clamp(int v) { return v < -32768 ? -32768 : (v > 32767 ? 32767 : v); }

        /// A room's numbers taken (between samples: not per sample).
        void apply(int room)
        {
            room_ = room;
            const RoomPreset &p = kRoomPresets[room];
            const RoomLines lines = roomLines(room, low_, kReverbMost, kDelayMost);
            rvbLen1_ = lines.rvbLen1;
            rvbLen2_ = lines.rvbLen2;
            rvbFb_ = lines.rvbFb;
            rvbLow_ = lines.rvbLow;
            dlyLen_ = lines.dlyLen;
            dlyFb_ = lines.dlyFb;
            dlyLow_ = lines.dlyLow;
            zeroQ8_ = lines.zeroQ8;
            std::memset(rvb1_, 0, sizeof(rvb1_));
            std::memset(rvb2_, 0, sizeof(rvb2_));
            std::memset(dly_, 0, sizeof(dly_));
            rvbAt1_ = rvbAt2_ = dlyAt_ = 0;
            rvbLast1_ = rvbLast2_ = dlyLast_ = dlyLast2_ = 0;
            std::memset(histL_, 0, sizeof(histL_));
            std::memset(histR_, 0, sizeof(histR_));
            sumL_ = sumR_ = 0;
            lpAt_ = 0;
            const int left = roomSamples(p.leftMs, rate_, kLeftRing - 1);
            if (left != leftLen_)
            {
                leftOld_ = leftLen_;
                leftLen_ = left;
                leftFade_ = 128;
            }
        }

        int rate_, factor_, low_, meanQ15_;
        std::int16_t stepQ8_[4];
        int room_, pending_, wetGain_, zeroQ8_, dryQ8_;
        bool lines_;
        int phase_, acc_, wetFrom_, wetTo_, fadeQ8_;
        // 1.
        std::int16_t histL_[kLowpassMost], histR_[kLowpassMost];
        int sumL_, sumR_, lpAt_, taps_, lpBoxQ8_, lpTap_, lpTapQ8_;
        // 2.
        std::int16_t rvb1_[kReverbMost], rvb2_[kReverbMost];
        int rvbLen1_, rvbLen2_, rvbAt1_, rvbAt2_, rvbFb_, rvbLast1_, rvbLast2_, rvbNewQ8_;
        bool rvbLow_;
        // 3.
        std::int16_t dly_[kDelayMost];
        int dlyLen_, dlyAt_, dlyFb_, dlyLast_, dlyLast2_, dlyNewQ8_;
        bool dlyLow_, dly3_;
        // 4.
        std::int16_t leftRing_[kLeftRing];
        int leftAt_, leftLen_, leftOld_, leftFade_;
    };

    /// The ARM7's (its lines at 11.9 kHz at most: at the fine rate, in
    /// Enhanced, it runs none); and, for the host, the same at the DSi's
    /// DSP's fine rate, 23.8 kHz.
    using RoomDsp = RoomDspT<1200, 4800, false>;
    using RoomDspFine = RoomDspT<2400, 9600, true>;
} // namespace hldata
