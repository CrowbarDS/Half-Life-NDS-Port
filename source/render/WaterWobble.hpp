#pragma once

// The picture wobbling while the eyes are under water, as the game's
// software renderer warps it (Quake's D_WarpScreen, which it kept): each line
// of the picture moved across by a sine of its height and of the time --
// once round in 128 lines, the sine moving on 20 lines a second.
//
// The game's warp moves each column up and down too; the DS's 3D layer has
// only a horizontal scroll, so here it is the lines' half of it, by up to two
// pixels either way (the game's three, at 320 across). The edge left by a
// moved line shows the backdrop for those pixels.
//
// A DMA started by each horizontal blank writes the 3D layer's horizontal
// scroll (BG0HOFS) from a table of the frame's 192 lines, armed again in
// each vertical blank: no interrupt and nothing of the processor's per line.
// It is on DMA 1. While the geometry FIFO is fed by a DMA that holds the bus,
// DMA 1 misses its line: on a DSi the world's feed goes 16 words at a time
// while this runs (WorldDrawEmit, by scrolling(); 112 otherwise), and NEA's
// display lists always (its NEA_NDMA_GFX_FIFO_BLOCK; measured on the console
// by tools/hwtest/fxprobe). A DSi's only for now: a DS writes its lists into the
// FIFO by the CPU, and tools/hwtest/ndma's run on a DS will say whether DMA 1
// keeps its lines there.

// The same lines, through a security monitor's camera (Blue Shift's, by the
// scan lines its map hangs before it): a picture that is not quite steady --
// each line off by a pixel or none, new every frame, and a band of lines torn
// further across that rolls down the picture, as a monitor's does.

namespace hlrt
{
    class WaterWobble
    {
    public:
        /// Once a game frame: whether the eyes are under water, and whether
        /// the view is a monitor's (which wins). Stops by itself once it is
        /// not called (a menu, a map loading).
        void frame(bool under, bool monitor = false);
        /// From the vertical blank interrupt.
        void onVblank();
        /// Whether the scroll's DMA runs, or will at the next vertical blank.
        bool scrolling() const { return fresh_ > 0 || armed_; }

    private:
        volatile int fresh_ = 0;   ///< vertical blanks it stays armed for without frame()
        volatile int table_ = -1;  ///< which table the next frame shows (-1: none)
        volatile bool armed_ = false; ///< the scroll's DMA set going (the interrupt's)
    };

    extern WaterWobble waterWobble;
} // namespace hlrt
