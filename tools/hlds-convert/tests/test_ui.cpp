// The screens' own things (shared/HlUi.hpp, HlFont.hpp, hlds/UiCook.hpp):
// a font read as the game keeps one and cooked to what the console draws
// with; text measured, fitted to a line and drawn on a canvas of tiles; the
// canvas's rectangles. With HLDS_VALVE_DIR set, the game's own fonts and
// pictures.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "HlFont.hpp"
#include "HlHudLayout.hpp"
#include "HlLevel.hpp"
#include "HlPlayerMove.hpp"
#include "HlLamp.hpp"
#include "HlPickups.hpp"
#include "HlLampPatch.hpp"
#include "HlLampGrid.hpp"
#include "HlLampCheck.hpp"
#include "HlNightVision.hpp"
#include "HlTopLayout.hpp"
#include "HlKeyWords.hpp"
#include "HlSettings.hpp"
#include "HlTouchLayout.hpp"
#include "HlYield.hpp"
#include "TestBspBuilder.hpp"
#include "hlds/UiCook.hpp"
#include "hlds/HudScript.hpp"
#include "hlds/SpriteCook.hpp"
#include "hlds/AtomicWrite.hpp"
#include "hlds/TitlesFile.hpp"
#include "hlds/GxStream.hpp"
#include "hlds/Lz77.hpp"
#include "hlds/PakFile.hpp"

using namespace hlds;
using namespace hldata;
using namespace hldstest;

namespace
{
    /// A font lump of two letters: 'A' three wide (a light letter with a
    /// dark edge), 'B' two wide, each four rows.
    std::vector<std::uint8_t> madeFont()
    {
        const int height = 8;
        std::vector<std::uint8_t> lump(16 + 1024 + 256 * height + 2 + 768 + 64, 0);
        auto put32 = [&](std::size_t at, std::uint32_t v)
        {
            for (int k = 0; k < 4; ++k)
                lump[at + k] = static_cast<std::uint8_t>(v >> (8 * k));
        };
        put32(0, 16);
        put32(4, height);
        put32(8, 2);
        put32(12, 4);
        auto glyph = [&](int c, int x, int y, int w)
        {
            const int start = y * 256 + x;
            lump[16 + 4 * c] = static_cast<std::uint8_t>(start);
            lump[17 + 4 * c] = static_cast<std::uint8_t>(start >> 8);
            lump[18 + 4 * c] = static_cast<std::uint8_t>(w);
        };
        glyph('A', 0, 0, 3);
        glyph('B', 16, 0, 2);
        glyph(' ', 32, 0, 2);
        std::uint8_t *pixels = lump.data() + 16 + 1024;
        std::memset(pixels, 255, 256 * height);
        // A: edge, letter, edge on its first row; letter alone on its second.
        pixels[0] = 32;
        pixels[1] = 192;
        pixels[2] = 32;
        pixels[256 + 1] = 192;
        // B: two of the letter.
        pixels[16] = 192;
        pixels[17] = 192;
        std::uint8_t *palette = lump.data() + 16 + 1024 + 256 * height + 2;
        for (int i = 0; i < 256; ++i)
            palette[i * 3] = palette[i * 3 + 1] = palette[i * 3 + 2] = static_cast<std::uint8_t>(i);
        return lump;
    }

    void testFont()
    {
        QFont font;
        std::string error;
        check(parseQFont(madeFont(), font, error) && font.rowHeight == 4 && font.glyphs['A'].width == 3,
              "a font lump reads: its row height, its glyphs' places and widths");
        std::vector<std::uint8_t> shortLump(100, 0);
        check(!parseQFont(shortLump, font, error), "one cut short is refused");
        parseQFont(madeFont(), font, error);
        const std::vector<std::uint8_t> cooked = cookFont(font, true);
        std::vector<std::uint32_t> aligned((cooked.size() + 3) / 4);
        std::memcpy(aligned.data(), cooked.data(), cooked.size());
        FontView view;
        check(view.open(reinterpret_cast<const std::uint8_t *>(aligned.data()), cooked.size()) && view.height() == 4 &&
                  view.width('A') == 3 && view.width('B') == 2 && view.header->outlined == 1,
              "cooked, it opens as the console opens it");
        check(view.glyph('A') != nullptr && view.glyph('A')[0] == (1u | 3u << 2 | 1u << 4) && view.glyph('A')[1] == (3u << 2),
              "a glyph's rows are its pixels: the edge 1, the letter 3, nothing 0");
        check(view.width(0xBC) == view.width(' ') && view.glyph(0xBC) == view.glyph(' '),
              "a character it has not got, nor a letter like it, moves the pen as a space does");
        check(view.width(0xC0) == 3 && view.glyph(0xC0) == view.glyph('A') && view.glyph(0xC2) == view.glyph('A') &&
                  view.width(0xA0) == view.width(' '),
              "an accented letter it has not got is drawn as its letter (\xC0 and \xC2 as A)");
        check(baseLetter(0xE9) == 'e' && baseLetter(0xE7) == 'c' && baseLetter(0xF1) == 'n' && baseLetter(0xC9) == 'E' &&
                  baseLetter(0x9C) == 'o' && baseLetter(0xAB) == '"' && baseLetter(0xBF) == '?' && baseLetter('q') == 'q',
              "the letters under the accents: e, c, n, E, o, and the marks");
        check(!view.open(reinterpret_cast<const std::uint8_t *>(aligned.data()), cooked.size() - 8),
              "a font file cut short is refused");
        view.open(reinterpret_cast<const std::uint8_t *>(aligned.data()), cooked.size());
        {
            // A font with accented letters of its own (a translated game's):
            // they are kept, and drawn as they are.
            std::vector<std::uint8_t> lump = madeFont();
            lump[16 + 4 * 0xC9] = 16; // (É: drawn as B is)
            lump[18 + 4 * 0xC9] = 2;
            QFont accented;
            parseQFont(lump, accented, error);
            const std::vector<std::uint8_t> withAccents = cookFont(accented, true);
            std::vector<std::uint32_t> words((withAccents.size() + 3) / 4);
            std::memcpy(words.data(), withAccents.data(), withAccents.size());
            FontView wide;
            check(wide.open(reinterpret_cast<const std::uint8_t *>(words.data()), withAccents.size()) &&
                      wide.header->count == 224 && wide.width(0xC9) == 2 && wide.glyph(0xC9) != wide.glyph('E') &&
                      wide.glyph(0xC9)[0] == wide.glyph('B')[0] && wide.width(0xC0) == 3 && view.header->count == 96,
                  "a font with letters of 128..255 keeps them; one without stays at 32..127");
        }

        // Measuring, and fitting to a line.
        check(textWidth(view, "AB") == 5 && textWidth(view, "AB A") == 10 && textWidth(view, "ABAB", 2) == 5,
              "a line is as wide as its letters");
        check(textFit(view, "AB AB AB", 12) == 5 && textFit(view, "AB AB AB", 100) == 8,
              "what fits a line ends at the last space that does");
        check(textFit(view, "ABABABAB", 7) == 2 && textFit(view, "A", 1) == 1,
              "a word too long for the line is cut where it must be");

        // Drawing.
        std::vector<std::uint32_t> tiles(4 * 2 * 8, 0);
        Canvas canvas{tiles.data(), 32, 16};
        const Ink ink = inkFor(view, kUiWhite);
        const int end = drawText(canvas, view, 6, 7, "AB", ink);
        check(end == 11, "the pen ends where the line does");
        check(canvas.at(6, 7) == kUiShadow && canvas.at(7, 7) == kUiWhite + 2 && canvas.at(8, 7) == kUiShadow &&
                  canvas.at(7, 8) == kUiWhite + 2 && canvas.at(6, 8) == 0,
              "letters land on the canvas where they are put, across a tile's edge: the edge dark, the letter bright");
        check(canvas.at(9, 7) == kUiWhite + 2 && canvas.at(10, 7) == kUiWhite + 2 && canvas.at(11, 7) == 0,
              "... one after another");
        drawText(canvas, view, 30, 14, "AB", ink);
        drawText(canvas, view, -2, -1, "AB", ink);
        check(canvas.at(31, 14) == kUiWhite + 2, "what runs off the canvas is cut, not wrapped");
    }

    void testCanvas()
    {
        std::vector<std::uint32_t> tiles(4 * 3 * 8, 0);
        Canvas canvas{tiles.data(), 32, 24};
        canvas.fill(3, 2, 14, 9, 7);
        int inside = 0, outside = 0;
        for (int y = 0; y < 24; ++y)
        {
            for (int x = 0; x < 32; ++x)
            {
                const bool in = x >= 3 && x < 17 && y >= 2 && y < 11;
                inside += in && canvas.at(x, y) == 7;
                outside += !in && canvas.at(x, y) != 0;
            }
        }
        check(inside == 14 * 9 && outside == 0, "a rectangle fills exactly its pixels, whole tiles and parts of tiles");
        canvas.fill(-5, -5, 100, 100, 2);
        check(canvas.at(0, 0) == 2 && canvas.at(31, 23) == 2, "one larger than the canvas fills the canvas");
        canvas.clear();
        canvas.frame(4, 4, 10, 6, 3);
        check(canvas.at(4, 4) == 3 && canvas.at(13, 9) == 3 && canvas.at(5, 5) == 0 && canvas.at(14, 4) == 0,
              "a frame is its edge alone");
        canvas.button(8, 8, 16, 12, true);
        check(canvas.at(8, 8) == kUiBack && canvas.at(9, 8) == kUiEdge && canvas.at(12, 12) == kUiPanelDown,
              "a button: edged, filled, its corners off");
        canvas.clear();
        canvas.line(2, 3, 20, 3, 6);
        canvas.line(5, 20, 5, 6, 7);
        canvas.line(10, 10, 16, 16, 8);
        int level = 0, upright = 0, slant = 0, others = 0;
        for (int y = 0; y < 24; ++y)
        {
            for (int x = 0; x < 32; ++x)
            {
                const int c = canvas.at(x, y);
                level += c == 6 && y == 3 && x >= 2 && x <= 20;
                upright += c == 7 && x == 5 && y >= 6 && y <= 20;
                slant += c == 8 && x == y && x >= 10 && x <= 16;
                others += c != 0;
            }
        }
        check(level == 19 && upright == 15 && slant == 7 && others == 19 + 15 + 7,
              "a line is every pixel from its one end to its other, whichever way it is given");
        canvas.clear(1);
        canvas.plate(4, 4, 20, 14, 3, 5, 9, 2);
        check(canvas.at(4, 4) == 2 && canvas.at(5, 5) == 2 && canvas.at(6, 5) == 9 && canvas.at(7, 4) == 9 &&
                  canvas.at(4, 7) == 9 && canvas.at(23, 17) == 2 && canvas.at(20, 17) == 9 && canvas.at(12, 10) == 5 &&
                  canvas.at(3, 4) == 1 && canvas.at(24, 10) == 1 && canvas.at(23, 10) == 9,
              "a plate: its corners cut at a slant, edged all round, nothing drawn outside it");
        // The tile layout is the hardware's: the leftmost pixel in the
        // lowest four bits of the row's word.
        canvas.clear();
        canvas.pixel(9, 10, 5);
        check(tiles[(1 * 4 + 1) * 8 + 2] == (5u << 4), "a pixel is where the hardware will look for it");
    }

    void testPlain()
    {
        std::uint8_t bits[96 * 8] = {};
        bits[('A' - 32) * 8] = 0x80;
        std::vector<std::uint32_t> words(kPlainFontWords);
        plainFont(bits, true, words.data());
        FontView view;
        check(view.open(reinterpret_cast<const std::uint8_t *>(words.data()), words.size() * 4) && view.height() == 8 &&
                  view.width('z') == 8 && view.glyph('A')[0] == 3u,
              "the console's own 8x8 letters make a font of the same form");
    }

    /// A face of `height` rows whose every letter is `width` across (with
    /// an edge round it, if `outlined`).
    std::vector<std::uint32_t> evenFace(int height, int width, bool outlined = false)
    {
        std::vector<std::uint32_t> words((12 + 96 + 96 * height * 4) / 4, 0);
        FontHeader header{};
        std::memcpy(header.magic, kFontMagic, 4);
        header.version = kFontVersion;
        header.height = static_cast<std::uint8_t>(height);
        header.first = 32;
        header.count = 96;
        header.outlined = outlined ? 1 : 0;
        auto *bytes = reinterpret_cast<std::uint8_t *>(words.data());
        std::memcpy(bytes, &header, sizeof(header));
        std::memset(bytes + sizeof(header), width, 96);
        return words;
    }

    /// What the map writes over the picture: wrapped to the screen, one face
    /// for all of it, the console's letters only for what fits no other.
    void testTopLayout()
    {
        const std::vector<std::uint32_t> words[4] = {evenFace(20, 12), evenFace(16, 9), evenFace(14, 6), evenFace(8, 8)};
        FontView views[4];
        for (int f = 0; f < 4; ++f)
            views[f].open(reinterpret_cast<const std::uint8_t *>(words[f].data()), words[f].size() * 4);
        const FontView *faces[4] = {&views[0], &views[1], &views[2], &views[3]};

        TopBlock title = topLayout(faces, 4, -1, "HAZARD COURSE", -1, 102);
        check(title.face == 0 && title.lineCount == 1 && title.lines[0].x == (256 - 13 * 12) / 2 &&
                  title.top == 102 * 192 / 256,
              "a short title keeps the largest face, in the middle across, as far down as it says");

        const char *move = "MOVE FORWARD BY PRESSING FORWARD KEY\nMOVE BACKWARD BY PRESSING BACKWARD KEY\n"
                           "MOVE LEFT BY PRESSING MOVELEFT\nMOVE RIGHT BY PRESSING MOVERIGHT";
        TopBlock block = topLayout(faces, 4, -1, move, -1, 166);
        bool narrow = true, centred = true;
        int letters = 0;
        for (int l = 0; l < block.lineCount; ++l)
        {
            const int wide = textWidth(*faces[block.face], move + block.lines[l].start, block.lines[l].count);
            narrow = narrow && wide <= 252;
            centred = centred && block.lines[l].x == (256 - wide) / 2;
            letters += block.lines[l].count;
        }
        std::printf("test_ui: the movement text: face %d, %d lines at %d rows apart, from row %d\n", block.face,
                    block.lineCount, block.pitch, block.top);
        check(block.face == 2 && block.lineCount == 4 && narrow && centred,
              "four lines that fit the smallest face keep it, each on its own line, each in the middle");
        check(letters == 36 + 38 + 30 + 32 && block.top + block.lineCount * block.pitch <= 192,
              "... none of its letters left out, and all of it on the screen");

        TopBlock button = topLayout(faces, 4, -1, "PRESS YOUR USE KEY TO PUSH A BUTTON", -1, 77);
        check(button.face == 2 && button.lineCount == 1,
              "a line that fits whole in a smaller face goes in it, rather than wrapped in a larger");

        const char *longer = "PRESS FORWARD KEY TO RUN FORWARD AND THEN PRESS THE JUMP KEY TO JUMP OVER THE GAP, "
                             "AND KEEP RUNNING UNTIL YOU REACH THE FAR SIDE OF IT\n"
                             "PRESS DUCK KEY TO DUCK UNDER IT\nPRESS JUMP KEY TO JUMP";
        block = topLayout(faces, 4, -1, longer, -1, 166);
        bool fits = true;
        int kept = 0, all = 0;
        for (int l = 0; l < block.lineCount; ++l)
        {
            fits = fits && textWidth(*faces[3], longer + block.lines[l].start, block.lines[l].count) <= 252 &&
                   longer[block.lines[l].start] != ' ';
            for (int k = 0; k < block.lines[l].count; ++k)
                kept += longer[block.lines[l].start + k] != ' ' ? 1 : 0;
        }
        for (const char *c = longer; *c != '\0'; ++c)
            all += *c != '\n' && *c != ' ' ? 1 : 0;
        check(block.face == 3 && block.pitch == 9 && block.lineCount * 9 <= 64 && fits && kept == all,
              "what fits none of the game's faces is wrapped in the console's letters, each line starting on a word");

        block = topLayout(faces, 4, 2, "SAVING", 4, 6);
        check(block.face == 2 && block.lines[0].x == 4 && block.top == 6 * 192 / 256,
              "a face asked for is kept, where it is asked for");
        block = topLayout(faces, 4, 2, move, 4, 6);
        check(block.face == 2 && block.lineCount == 4, "... and what it cannot hold is left out, not drawn over");
        check(topLayout(faces, 4, -1, "\n\n", -1, -1).lineCount == 0, "empty lines are no lines");

        // What fits none of the game's faces in a slot: in two, in its small
        // face, its lines closer if they must be; else the console's.
        {
            const std::vector<std::uint32_t> game[5] = {evenFace(19, 12, true), evenFace(14, 9, true),
                                                        evenFace(12, 6, true), evenFace(10, 6), evenFace(8, 8)};
            FontView five[5];
            for (int f = 0; f < 5; ++f)
                five[f].open(reinterpret_cast<const std::uint8_t *>(game[f].data()), game[f].size() * 4);
            const FontView *placeFaces[5] = {&five[0], &five[1], &five[2], &five[3], &five[4]};
            // (Each line 30 letters: whole in all but the larger two faces.)
            const std::string line30(30, 'A');
            auto lines = [&](int n)
            {
                std::string text;
                for (int l = 0; l < n; ++l)
                    text += (l ? "\n" : "") + line30;
                return text;
            };
            bool tall = true;
            TopBlock two = topPlace(placeFaces, lines(4).c_str(), -1, -1, tall);
            check(!tall && two.face == 2 && two.lineCount == 4 && two.pitch == 14,
                  "four lines of the small face fit one slot, with the room between them");
            // (A line that wraps in the small face, two in all: that face,
            // not the console's.)
            two = topPlace(placeFaces, (line30 + line30).c_str(), -1, -1, tall);
            check(!tall && two.face == 2 && two.lineCount == 2, "a line wrapped stays in the small face, in one slot");
            const std::string six = lines(6);
            two = topPlace(placeFaces, six.c_str(), -1, -1, tall);
            check(tall && two.face == 2 && two.lineCount == 6 && two.pitch == 14 && two.top == (192 - 6 * 14) / 2,
                  "six lines take both slots, in the small face, as far apart as ever, in the middle");
            two = topPlace(placeFaces, lines(10).c_str(), -1, -1, tall);
            check(tall && two.face == 2 && two.lineCount == 10 && two.pitch == 12 && two.lines[9].row == 108,
                  "ten take both, their lines closer: as close as the face's rows");
            two = topPlace(placeFaces, lines(11).c_str(), -1, -1, tall);
            check(tall && two.face == 3 && two.lineCount == 11 && two.pitch == 10,
                  "... more than the small face holds go in the console's letters");
            const FontView *noConsole[5] = {&five[0], &five[1], &five[2], nullptr, &five[4]};
            const TopBlock plain = topPlace(noConsole, lines(11).c_str(), -1, -1, tall);
            two = topPlace(placeFaces, lines(13).c_str(), -1, -1, tall);
            check(plain.face == 4 && plain.lineCount == 11 && plain.pitch == 9 && two.face == 4 &&
                      two.lineCount == kTopLines,
                  "... with no console's face, or more again, in the 8x8 letters, as many lines as there can be");
        }

        // A computer's keys, in the DS's: the layout's buttons, else the
        // touch screen's.
        ControlSettings set;
        char said[160];
        set.scheme = kControlsClassic;
        topKeyWords("PRESS YOUR USE KEY TO PUSH A BUTTON", set, said, sizeof(said));
        const bool classicUse = std::strcmp(said, "PRESS TOUCH USE TO PUSH A BUTTON") == 0;
        topKeyWords("MOVE BACKWARD BY PRESSING BACKWARD KEY\nAIM WITH THE MOUSE", set, said, sizeof(said));
        const bool classicPad = std::strcmp(said, "MOVE BACKWARD BY PRESSING DOWN\nAIM WITH THE STYLUS") == 0;
        set.scheme = kControlsModern;
        topKeyWords("PRESS RELOAD KEY TO RELOAD, THEN THE DUCK KEY", set, said, sizeof(said));
        const bool modern = std::strcmp(said, "PRESS Y TO RELOAD, THEN B") == 0;
        topKeyWords("HOLD LOCK-ON KEY", set, said, sizeof(said));
        const bool lock = std::strcmp(said, "HOLD TOUCH LOCK") == 0;
        set.scheme = kControlsButtons;
        topKeyWords("PRESS FORWARD + JUMP TOGETHER,\nTHEN PRESS JUMP", set, said, sizeof(said));
        const bool buttons = std::strcmp(said, "PRESS X + R+UP TOGETHER,\nTHEN PRESS R+UP") == 0;
        topKeyWords("NOTHING OF KEYS HERE", set, said, 8);
        check(classicUse && classicPad && modern && lock && buttons && std::strcmp(said, "NOTHING") == 0,
              "a lesson names the DS's buttons of the player's layout, or the touch screen's; the rest is kept");
    }

    /// A settings file as v0.2.1 wrote it (version 20), with every setting
    /// it had moved off its default: written by that release's own
    /// HlSettings.hpp, and kept here byte for byte.
    const std::uint8_t kSettingsOfV021[] = {
        0x48, 0x4c, 0x53, 0x54, 0x14, 0x00, 0xb0, 0x00, 0x4b, 0xeb, 0xb3, 0x7a, 0x00, 0x00, 0x03, 0x07,
        0x09, 0x02, 0x01, 0x01, 0x01, 0x00, 0x03, 0x08, 0x02, 0x02, 0x00, 0x06, 0x01, 0x02, 0x01, 0x01,
        0x0e, 0x06, 0x01, 0x01, 0x07, 0x02, 0x01, 0x00, 0x02, 0x00, 0x04, 0x00, 0x01, 0x00, 0x02, 0x00,
        0x04, 0x00, 0x01, 0x00, 0x02, 0x00, 0x04, 0x00, 0x01, 0x00, 0x02, 0x00, 0x04, 0x00, 0x01, 0x00,
        0x01, 0x00, 0x00, 0x01, 0x01, 0x46, 0x72, 0x65, 0x65, 0x6d, 0x61, 0x6e, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x02, 0x64, 0xc8, 0x03, 0x04, 0x01, 0x63, 0x72, 0x6f, 0x73, 0x73, 0x66, 0x69, 0x72, 0x65,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1e, 0x0f, 0x01, 0x01, 0x01, 0x01, 0x00, 0x06, 0x00,
        0x14, 0x01, 0x02, 0x02, 0x44, 0x33, 0x22, 0x11, 0x88, 0x77, 0x66, 0x55, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x1e, 0x00, 0x01, 0x01, 0x02, 0x00, 0x00, 0x01,
    };

    /// A player's settings from v0.2.1 come through the upgrade: read as
    /// they were, written again in this version, and read back the same,
    /// with what v0.2.1 did not have at its default.
    void testSettingsFromV021()
    {
        SettingsData read;
        check(readSettings(kSettingsOfV021, sizeof(kSettingsOfV021), read), "v0.2.1's settings file is read");
        auto same = [](const SettingsData &d)
        {
            bool keys = true;
            // (The actions v0.2.1 had; those after are on no button.)
            for (int i = 0; i < kActionCount; ++i)
                keys = keys && d.keys[i] == (i < kActionsBeforeLook ? static_cast<std::uint16_t>(1u << (i % 3)) : 0);
            return d.volume[0] == 3 && d.volume[1] == 7 && d.volume[2] == 9 && d.volume[3] == 2 && d.debugReadout == 1 &&
                   d.leftHanded == 1 && d.viewBob == 1 && d.graphics.fog == 0 && d.graphics.fogStrength == 3 &&
                   d.graphics.fogDistance == 8 && d.graphics.fogColour == 2 && d.graphics.modelDetail == 2 &&
                   d.graphics.worldDetail == 0 && d.graphics.modelLimit == 6 && d.graphics.drawDistance == 1 &&
                   d.controlScheme == 2 && d.padTurns == 1 && d.padLooks == 1 && d.aimSpeed == 14 && d.pitchSpeed == 6 &&
                   d.invertPitch == 1 && d.duckToggle == 1 && d.walkToggle == 1 && d.jumpWalks == 1 && d.tapJump == 0 &&
                   d.tapUse == 1 && d.firmness == 7 && d.firmPress == 2 && keys && d.autoaim == 1 && d.autosave == 0 &&
                   d.achievementPopups == 0 && d.roomEffects == kRoomOff && d.outputMode == kOutputHeadphones &&
                   d.soundQuality == kQualityHigh && std::strcmp(d.name, "Freeman") == 0 && d.playerModel == 2 &&
                   d.topColour == 100 && d.bottomColour == 200 && d.spray == 3 && d.sprayColour == 4 && d.hostMode == 1 &&
                   std::strcmp(d.hostMap, "crossfire") == 0 && d.fragLimit == 30 && d.minuteLimit == 15 &&
                   d.weaponsStay == 1 && d.fallDamage == 1 && d.friendlyFire == 1 && d.flashlight == 1 &&
                   d.hostAutoaim == 0 && d.maxPlayers == 6 && d.allowGuests == 0 && d.chatSeconds == 20 &&
                   d.sessionTotals == 1 && d.nextMode == 2 && d.rotationCount == 2 && d.rotation[0] == 0x11223344u &&
                   d.rotation[1] == 0x55667788u && d.voteSeconds == 30;
        };
        check(same(read), "... with every setting the player had, the volumes among them, as they were");
        check(read.cheats == 0 && read.keyboardLayout == kKeyboardQwerty && read.dialogueFocus == kFocusLight &&
                  read.hideMapName == 1,
              "... and what v0.2.1 had not, at its default (no cheats, QWERTY, dialogue focus light, map name hidden)");
        const std::vector<std::uint8_t> upgraded = writeSettings(read);
        SettingsHeader header;
        std::memcpy(&header, upgraded.data(), sizeof(header));
        SettingsData again;
        check(header.version == kSettingsVersion && upgraded.size() <= kSettingsMostBytes &&
                  readSettings(upgraded.data(), upgraded.size(), again) && same(again) &&
                  again.dialogueFocus == kFocusLight,
              "written again as this version, and read back the same");
    }

    /// The settings the menu changes: there and back, and nothing out of
    /// range believed.
    void testSettings()
    {
        SettingsData data;
        check(data.volume[kVolumeMusic] == 6 && data.volume[kVolumeEffects] == 10 && data.volume[kVolumeVoices] == 10 &&
                  data.volume[kVolumeAmbience] == 7 && data.debugReadout == 0,
              "settings start with the music and the ambience under the rest, and no readout");
        data.volume[kVolumeVoices] = 3;
        data.volume[kVolumeAmbience] = 0;
        data.debugReadout = 1;
        data.renderMode = 3;
        std::vector<std::uint8_t> bytes = writeSettings(data);
        SettingsData back;
        check(bytes.size() <= kSettingsMostBytes && readSettings(bytes.data(), bytes.size(), back) && back.volume[kVolumeVoices] == 3 &&
                  back.volume[kVolumeAmbience] == 0 && back.volume[kVolumeMusic] == 6 && back.debugReadout == 1 &&
                  back.renderMode == 3,
              "settings read back as they were written, the volumes and the readout among them");
        data.volume[kVolumeMusic] = 11;
        bytes = writeSettings(data);
        SettingsData untouched;
        check(!readSettings(bytes.data(), bytes.size(), untouched) && untouched.volume[kVolumeMusic] == 6,
              "a volume out of range is not believed");
        bytes = writeSettings(SettingsData());
        bytes[4] = 7; // (the version before this one)
        check(!readSettings(bytes.data(), bytes.size(), untouched) && untouched.leftHanded == 0,
              "nor a file of the version before: the defaults stand");
        SettingsData left;
        left.leftHanded = 1;
        bytes = writeSettings(left);
        check(readSettings(bytes.data(), bytes.size(), back) && back.leftHanded == 1 && SettingsData().leftHanded == 0,
              "which hand holds the stylus is kept: the right, unless it is said");
        SettingsData bobbing;
        bobbing.viewBob = 1;
        bytes = writeSettings(bobbing);
        check(SettingsData().viewBob == 0 && readSettings(bytes.data(), bytes.size(), back) && back.viewBob == 1,
              "the view does not bob unless it is asked to, and the asking is kept");
        // The sound's: the game's own rooms and the speakers unless asked
        // otherwise; what is asked kept; nothing out of range.
        SettingsData sounding;
        sounding.roomEffects = kRoomOff;
        sounding.outputMode = kOutputHeadphones;
        sounding.soundQuality = kQualityHigh;
        bytes = writeSettings(sounding);
        check(SettingsData().roomEffects == kRoomClassic && SettingsData().outputMode == kOutputSpeakers &&
                  readSettings(bytes.data(), bytes.size(), back) && back.roomEffects == kRoomOff &&
                  back.outputMode == kOutputHeadphones && back.soundQuality == kQualityHigh,
              "the rooms and the speakers unless asked otherwise; what is asked, kept");
        sounding.outputMode = kOutputChoices;
        bytes = writeSettings(sounding);
        check(!readSettings(bytes.data(), bytes.size(), back), "an output there is not: not read");
        // A file of version 12: its DSP switch is the DSP's rooms; off, the
        // game's own.
        for (int dsp = 0; dsp < 2; ++dsp)
        {
            SettingsData twelve;
            twelve.dspAudio = static_cast<std::uint8_t>(dsp);
            twelve.volume[kVolumeMusic] = 5;
            constexpr std::size_t flags = yas::mem | yas::binary | yas::no_header;
            yas::mem_ostream os;
            yas::binary_oarchive<yas::mem_ostream, flags> oa(os);
            twelve.serializeTwelve(oa);
            const auto buf = os.get_intrusive_buffer();
            SettingsHeader header{};
            std::memcpy(header.magic, kSettingsMagic, sizeof(header.magic));
            header.version = kSettingsVersionTwelve;
            header.payloadBytes = static_cast<std::uint16_t>(buf.size);
            header.crc32 = crc32(reinterpret_cast<const std::uint8_t *>(buf.data), static_cast<std::uint32_t>(buf.size));
            std::vector<std::uint8_t> file(sizeof(header) + buf.size);
            std::memcpy(file.data(), &header, sizeof(header));
            std::memcpy(file.data() + sizeof(header), buf.data, buf.size);
            SettingsData read;
            check(readSettings(file.data(), file.size(), read) && read.volume[kVolumeMusic] == 5 &&
                      read.roomEffects == (dsp ? kRoomEnhanced : kRoomClassic) && read.outputMode == kOutputSpeakers,
                  dsp ? "a file of version 12 with the DSP on: the DSP's rooms"
                      : "a file of version 12 with the DSP off: the game's own rooms");
        }
        // A file of version 15 has no vote time: as it is at first.
        {
            SettingsData fifteen;
            fifteen.chatSeconds = 25;
            constexpr std::size_t flags = yas::mem | yas::binary | yas::no_header;
            yas::mem_ostream os;
            yas::binary_oarchive<yas::mem_ostream, flags> oa(os);
            fifteen.serializeFifteen(oa);
            const auto buf = os.get_intrusive_buffer();
            SettingsHeader header{};
            std::memcpy(header.magic, kSettingsMagic, sizeof(header.magic));
            header.version = kSettingsVersionFifteen;
            header.payloadBytes = static_cast<std::uint16_t>(buf.size);
            header.crc32 = crc32(reinterpret_cast<const std::uint8_t *>(buf.data), static_cast<std::uint32_t>(buf.size));
            std::vector<std::uint8_t> file(sizeof(header) + buf.size);
            std::memcpy(file.data(), &header, sizeof(header));
            std::memcpy(file.data() + sizeof(header), buf.data, buf.size);
            SettingsData read;
            check(readSettings(file.data(), file.size(), read) && read.chatSeconds == 25 && read.voteSeconds == kVoteDefault,
                  "a file of version 15 is read, with the vote's time as it is at first");
        }
        // The dialogue focus: light unless asked; kept; nothing out of range;
        // a file of version 21, from before it, read with it light.
        {
            SettingsData focused;
            focused.dialogueFocus = kFocusStrong;
            bytes = writeSettings(focused);
            check(SettingsData().dialogueFocus == kFocusLight && readSettings(bytes.data(), bytes.size(), back) &&
                      back.dialogueFocus == kFocusStrong,
                  "the dialogue focus is light unless asked otherwise, and what is asked is kept");
            focused.dialogueFocus = kFocusChoices;
            bytes = writeSettings(focused);
            check(!readSettings(bytes.data(), bytes.size(), back), "a dialogue focus there is not: not read");
            SettingsData older;
            older.volume[kVolumeMusic] = 8; // (the defaults before)
            older.volume[kVolumeAmbience] = 8;
            older.dialogueFocus = kFocusOff;
            constexpr std::size_t flags = yas::mem | yas::binary | yas::no_header;
            yas::mem_ostream os;
            yas::binary_oarchive<yas::mem_ostream, flags> oa(os);
            older.serializeTwentyOne(oa);
            const auto buf = os.get_intrusive_buffer();
            SettingsHeader header{};
            std::memcpy(header.magic, kSettingsMagic, sizeof(header.magic));
            header.version = kSettingsVersionTwentyOne;
            header.payloadBytes = static_cast<std::uint16_t>(buf.size);
            header.crc32 = crc32(reinterpret_cast<const std::uint8_t *>(buf.data), static_cast<std::uint32_t>(buf.size));
            std::vector<std::uint8_t> file(sizeof(header) + buf.size);
            std::memcpy(file.data(), &header, sizeof(header));
            std::memcpy(file.data() + sizeof(header), buf.data, buf.size);
            SettingsData read;
            check(readSettings(file.data(), file.size(), read) && read.volume[kVolumeMusic] == 8 &&
                      read.volume[kVolumeAmbience] == 8 && read.dialogueFocus == kFocusLight,
                  "a file of version 21 keeps its volumes as they were, and its dialogue focus is light");
        }
        // The map's name on the loading screen: hidden unless asked; kept;
        // nothing out of range; a file of version 22, from before it, read
        // with it hidden.
        {
            SettingsData shown;
            shown.hideMapName = 0;
            bytes = writeSettings(shown);
            check(SettingsData().hideMapName == 1 && readSettings(bytes.data(), bytes.size(), back) &&
                      back.hideMapName == 0,
                  "the map's name is hidden unless asked otherwise, and what is asked is kept");
            shown.hideMapName = 2;
            bytes = writeSettings(shown);
            check(!readSettings(bytes.data(), bytes.size(), back), "a map's name neither hidden nor shown: not read");
            SettingsData older;
            older.dialogueFocus = kFocusStrong;
            older.hideMapName = 0;
            constexpr std::size_t flags = yas::mem | yas::binary | yas::no_header;
            yas::mem_ostream os;
            yas::binary_oarchive<yas::mem_ostream, flags> oa(os);
            older.serializeTwentyTwo(oa);
            const auto buf = os.get_intrusive_buffer();
            SettingsHeader header{};
            std::memcpy(header.magic, kSettingsMagic, sizeof(header.magic));
            header.version = kSettingsVersionTwentyTwo;
            header.payloadBytes = static_cast<std::uint16_t>(buf.size);
            header.crc32 = crc32(reinterpret_cast<const std::uint8_t *>(buf.data), static_cast<std::uint32_t>(buf.size));
            std::vector<std::uint8_t> file(sizeof(header) + buf.size);
            std::memcpy(file.data(), &header, sizeof(header));
            std::memcpy(file.data() + sizeof(header), buf.data, buf.size);
            SettingsData read;
            check(readSettings(file.data(), file.size(), read) && read.dialogueFocus == kFocusStrong &&
                      read.hideMapName == 1,
                  "a file of version 22 keeps its dialogue focus, and the map's name is hidden");
        }
        // A file of version 13 keeps all it had; the profile and the match
        // hosted are as they are at first.
        {
            SettingsData thirteen;
            thirteen.volume[kVolumeMusic] = 4;
            thirteen.roomEffects = kRoomOff;
            thirteen.leftHanded = 1;
            std::memcpy(thirteen.name, "lost", 5);
            constexpr std::size_t flags = yas::mem | yas::binary | yas::no_header;
            yas::mem_ostream os;
            yas::binary_oarchive<yas::mem_ostream, flags> oa(os);
            thirteen.serializeThirteen(oa);
            const auto buf = os.get_intrusive_buffer();
            SettingsHeader header{};
            std::memcpy(header.magic, kSettingsMagic, sizeof(header.magic));
            header.version = kSettingsVersionThirteen;
            header.payloadBytes = static_cast<std::uint16_t>(buf.size);
            header.crc32 = crc32(reinterpret_cast<const std::uint8_t *>(buf.data), static_cast<std::uint32_t>(buf.size));
            std::vector<std::uint8_t> file(sizeof(header) + buf.size);
            std::memcpy(file.data(), &header, sizeof(header));
            std::memcpy(file.data() + sizeof(header), buf.data, buf.size);
            SettingsData read;
            check(readSettings(file.data(), file.size(), read) && read.volume[kVolumeMusic] == 4 &&
                      read.roomEffects == kRoomOff && read.leftHanded == 1 && read.name[0] == 0 &&
                      read.topColour == 30 && read.bottomColour == 6 && read.maxPlayers == 4 &&
                      read.fragLimit == 20 && read.hostMode == kModeDeathmatch,
                  "a file of version 13 keeps its settings, and the profile is as at first");
        }
        // The profile and the match: there and back; a name of any bytes is
        // kept, only ended; a number out of range is not believed.
        {
            SettingsData mine;
            for (std::size_t i = 0; i < kProfileNameBytes; ++i)
                mine.name[i] = static_cast<char>(0x80 + i * 9);
            mine.topColour = 255;
            mine.bottomColour = 0;
            mine.spray = 17;
            mine.sprayColour = kSprayColours - 1;
            mine.hostMode = kModeTeamplay;
            std::memcpy(mine.hostMap, "rocket_frenzy", 14);
            mine.fragLimit = 50;
            mine.minuteLimit = 0;
            mine.weaponsStay = mine.fallDamage = mine.friendlyFire = mine.flashlight = 1;
            mine.hostAutoaim = 0;
            mine.maxPlayers = kPlayersMost;
            mine.allowGuests = 1;
            for (std::uint16_t &key : mine.keys)
                key = kAssignable;
            bytes = writeSettings(mine);
            SettingsData read;
            check(bytes.size() <= kSettingsMostBytes, "settings with every field in use still fit their file");
            check(readSettings(bytes.data(), bytes.size(), read) && read.topColour == 255 && read.bottomColour == 0 &&
                      read.spray == 17 && read.sprayColour == kSprayColours - 1 && read.hostMode == kModeTeamplay &&
                      std::strcmp(read.hostMap, "rocket_frenzy") == 0 && read.fragLimit == 50 &&
                      read.minuteLimit == 0 && read.weaponsStay == 1 && read.fallDamage == 1 &&
                      read.friendlyFire == 1 && read.flashlight == 1 && read.hostAutoaim == 0 &&
                      read.maxPlayers == kPlayersMost && read.allowGuests == 1,
                  "the profile and the match hosted read back as they were written");
            bool same = read.name[kProfileNameBytes - 1] == 0;
            for (std::size_t i = 0; i + 1 < kProfileNameBytes; ++i)
                same = same && read.name[i] == mine.name[i];
            check(same, "a name of any bytes is kept as typed, and never makes the file unread");
            const auto refused = [&](void (*spoil)(SettingsData &), const char *what)
            {
                SettingsData bad = mine;
                spoil(bad);
                const std::vector<std::uint8_t> file = writeSettings(bad);
                SettingsData untouched;
                check(!readSettings(file.data(), file.size(), untouched) && untouched.maxPlayers == 4, what);
            };
            refused([](SettingsData &d) { d.maxPlayers = kPlayersMost + 1; }, "nine players are not believed");
            refused([](SettingsData &d) { d.maxPlayers = 1; }, "nor one alone");
            refused([](SettingsData &d) { d.hostMode = kModeChoices; }, "nor a mode there is not");
            refused([](SettingsData &d) { d.sprayColour = kSprayColours; }, "nor a spray colour there is not");
            refused([](SettingsData &d) { d.friendlyFire = 2; }, "nor a switch that is neither on nor off");
        }
    }

    /// The lamp's rules: the game's.
    // The lamp's light added to a wall (HlLampPatch.hpp): a patch of the
    // wall's own texture, its corners as bright as the game makes them.
    void testLampPatch()
    {
        // The curve, the converter's: a colour put back through it untouched.
        bool same = true;
        for (int c = 0; c < 32; ++c)
            same = same && lampLift(c * 256, 0) == c;
        check(same, "a colour with no light added is the colour it was");
        bool rising = true;
        for (int c = 0; c < 31; ++c)
            rising = rising && lampLift(c * 256, 16) >= c && lampLift(c * 256, 800) >= lampLift(c * 256, 16);
        check(rising, "... and more light makes it no darker");
        // (The tables are the converter's curve: 255 * 338/256 * v^0.8,
        // shifted to five bits.)
        bool table = true;
        for (int i = 0; i < kLampColours; ++i)
        {
            const long v = i == 0 ? 0 : std::lround(255.0 * 338.0 / 256.0 * std::pow(i / 255.0, 0.8));
            table = table && kLampColourOf[i] == (std::min(255L, v) >> 3);
        }
        for (int c = 0; c < 32; ++c)
        {
            const double lm = 255.0 * std::pow((c * 8 + 3.5) / 255.0 / (338.0 / 256.0), 1.0 / 0.8);
            table = table && std::abs(kLampLightOf[c] - lm * 16) <= 1;
        }
        check(table, "the lamp's tables are the converter's light curve");

        // A floor 512 square at z 0, in two triangles, colour 10 all over,
        // its texture 16 sixteenths a unit along x and y; the light 10 above
        // it at the middle.
        auto corner = [](int x, int y) {
            LampCorner c{};
            c.pos[0] = fxFromInt(x);
            c.pos[1] = fxFromInt(y);
            c.colour = static_cast<std::uint16_t>(10 | 10 << 5 | 10 << 10);
            c.texCoord = (static_cast<std::uint32_t>(x * 16) & 0xFFFF) | (static_cast<std::uint32_t>(y * 16) << 16);
            return c;
        };
        const LampCorner first[3] = {corner(-256, -256), corner(256, -256), corner(256, 256)};
        const LampCorner second[3] = {corner(-256, -256), corner(256, 256), corner(-256, 256)};
        const fx up[3] = {0, 0, kFxOne};
        LampLight light{{0, 0, fxFromInt(10)}, 256};
        double area = 0;
        int centreColour = -1, edgeColour = -1, texOff = 0, polygons = 0;
        std::vector<std::array<long, 2>> seam[2];
        int side = 0;
        auto take = [&](const LampCorner *c, int n) {
            ++polygons;
            for (int i = 0; i < n; ++i)
            {
                const double x = c[i].pos[0] / 4096.0, y = c[i].pos[1] / 4096.0;
                const double x1 = c[(i + 1) % n].pos[0] / 4096.0, y1 = c[(i + 1) % n].pos[1] / 4096.0;
                area += (x * y1 - x1 * y) / 2;
                if (std::fabs(x) < 0.01 && std::fabs(y) < 0.01)
                    centreColour = c[i].colour & 31;
                if (std::fabs(std::max(std::fabs(x), std::fabs(y)) + std::min(std::fabs(x), std::fabs(y)) / 2 - 70) < 0.05)
                    edgeColour = c[i].colour & 31;
                const int s = static_cast<std::int16_t>(c[i].texCoord & 0xFFFF), t = static_cast<std::int16_t>(c[i].texCoord >> 16);
                texOff = std::max(texOff, std::max(std::abs(s - static_cast<int>(std::lround(x * 16))),
                                                   std::abs(t - static_cast<int>(std::lround(y * 16)))));
                if (std::fabs(x - y) < 0.0001)
                    seam[side].push_back({c[i].pos[0], c[i].pos[1]});
            }
        };
        const int made = lampPatchTriangle(first, up, light, take);
        side = 1;
        const int made2 = lampPatchTriangle(second, up, light, take);
        // rad = 80 - 10 = 70: the octagon's area is 8/3 of 70 squared.
        check(made > 0 && made2 > 0 && std::fabs(std::fabs(area) - 8.0 * 70 * 70 / 3) < 20,
              "the patch covers the game's octagon of light, 80 less how far the light is off the floor");
        check(texOff <= 1, "... in the floor's own texture, where it was");
        const double lm = kLampLightOf[10] / 16.0 + 70.0 * 255.0 / 264.0;
        const int want = static_cast<int>(std::min(255L, std::lround(255.0 * 338.0 / 256.0 * std::pow(lm / 255.0, 0.8))) >> 3);
        check(centreColour == want, "at its middle, the floor's light and the game's 70 added, through the curve");
        check(edgeColour == 10, "at its edge, the floor as it was: no seam");
        std::sort(seam[0].begin(), seam[0].end());
        std::sort(seam[1].begin(), seam[1].end());
        check(!seam[0].empty() && seam[0] == seam[1], "where the two triangles meet, both cut the light at the same points");
        int none = 0;
        light.at[2] = fxFromInt(81);
        none += lampPatchTriangle(first, up, light, take);
        light.at[2] = fxFromInt(10);
        light.at[0] = fxFromInt(600);
        none += lampPatchTriangle(first, up, light, take);
        check(none == 0, "no patch for a light 80 off the floor, or beside it");
        check(polygons > 8 && made + made2 < 80, "a patch is a few dozen triangles");
    }

    // The lamp's light on the game's grid (HlLampGrid.hpp): squares of the
    // texture's own grid, lit as the game lights its light map, meeting
    // without a gap or a seam however the surface is cut.
    namespace lampgrid
    {
        /// What the builder sent: each polygon (a strip's quads one by
        /// one), its corners with their texture coordinates put back.
        struct Taken
        {
            std::vector<std::vector<LampVertex>> polygons;
            int sent = 0; ///< polygons as the hardware counts them
            bool strip(const LampVertex *const *v, int n, std::int32_t ds, std::int32_t dt)
            {
                for (int i = 0; i + 3 < n; i += 2)
                {
                    std::vector<LampVertex> q = {*v[i], *v[i + 1], *v[i + 3], *v[i + 2]};
                    for (LampVertex &x : q)
                    {
                        x.s += ds;
                        x.t += dt;
                    }
                    polygons.push_back(q);
                    ++sent;
                }
                return true;
            }
            bool polygon(const LampVertex *const *v, int n, std::int32_t ds, std::int32_t dt)
            {
                std::vector<LampVertex> q;
                for (int i = 0; i < n; ++i)
                {
                    LampVertex x = *v[i];
                    x.s += ds;
                    x.t += dt;
                    q.push_back(x);
                }
                polygons.push_back(q);
                ++sent;
                return true;
            }
        };

        /// A floor at z 0, a texel a unit (s = 16 x, t = 16 y), its light
        /// running from 8 at x -256 to 24 at 256 (red only; green 10, blue
        /// 5): one quad per box (x0, y0, x1, y1) given, each moved by
        /// `shift` whole repeats of a 64-texel texture if asked.
        std::vector<std::uint32_t> floorOf(const std::vector<std::array<int, 4>> &boxes, int shiftedBox = -1, int shift = 0)
        {
            GxPacker packer;
            packer.begin(GxPrimitive::Quads);
            int index = 0;
            for (const auto &b : boxes)
            {
                const int xs[4] = {b[0], b[2], b[2], b[0]}, ys[4] = {b[1], b[1], b[3], b[3]};
                for (int i = 0; i < 4; ++i)
                {
                    GxVertex v;
                    v.x = static_cast<std::int16_t>(xs[i] * 4);
                    v.y = static_cast<std::int16_t>(ys[i] * 4);
                    v.z = 0;
                    const int moved = index == shiftedBox ? shift * 64 * 16 : 0;
                    v.s = static_cast<std::int16_t>(xs[i] * 16 + moved);
                    v.t = static_cast<std::int16_t>(ys[i] * 16);
                    const int red = 8 + (xs[i] + 256) * 16 / 512;
                    v.colour = static_cast<std::uint16_t>(red | 10 << 5 | 5 << 10);
                    packer.vertex(v);
                }
                ++index;
            }
            return packer.finish();
        }

        /// The same floor as two triangles, cut corner to corner -- or, with
        /// `tee`, the second cut in two at a point of the diagonal off the
        /// grid's lines (13, 13): a corner in the middle of the first's side.
        std::vector<std::uint32_t> floorOfTriangles(bool tee = false)
        {
            GxPacker packer;
            packer.begin(GxPrimitive::Triangles);
            static const int two[6][2] = {{-256, -256}, {256, -256}, {256, 256}, {-256, -256}, {256, 256}, {-256, 256}};
            static const int three[9][2] = {{-256, -256}, {256, -256}, {256, 256}, {-256, -256}, {13, 13},
                                            {-256, 256},  {13, 13},    {256, 256}, {-256, 256}};
            const int(*corners)[2] = tee ? three : two;
            const int count = tee ? 9 : 6;
            for (int k = 0; k < count; ++k)
            {
                const int *c = corners[k];
                GxVertex v;
                v.x = static_cast<std::int16_t>(c[0] * 4);
                v.y = static_cast<std::int16_t>(c[1] * 4);
                v.s = static_cast<std::int16_t>(c[0] * 16);
                v.t = static_cast<std::int16_t>(c[1] * 16);
                const int red = 8 + (c[0] + 256) * 16 / 512;
                v.colour = static_cast<std::uint16_t>(red | 10 << 5 | 5 << 10);
                packer.vertex(v);
            }
            return packer.finish();
        }

        /// The wall's own light at x (as floorOf makes it), red in 256ths.
        double redAt(double x) { return (8 + (x + 256) * 16 / 512) * 256; }
    } // namespace lampgrid

    void testLampGrid()
    {
        using namespace lampgrid;
        static LampGrid grid; // (as the console has it: not on the stack)
        {
            // A piece sent as a quad must not be one the hardware draws
            // wrongly once rounded to quarter units (GBATEK's prohibited
            // quads): a square is; a side's middle a step inside its line is
            // not (concave); exactly on its line, it is.
            auto quad = [](std::initializer_list<std::array<double, 2>> xy)
            {
                std::array<LampVertex, 4> q{};
                int i = 0;
                for (const auto &p : xy)
                {
                    q[i].pos[0] = static_cast<fx>(p[0] * kFxOne);
                    q[i].pos[1] = static_cast<fx>(p[1] * kFxOne);
                    q[i].pos[2] = 0;
                    ++i;
                }
                return q;
            };
            auto safe = [](const std::array<LampVertex, 4> &q)
            {
                const LampVertex *v[4] = {&q[0], &q[1], &q[2], &q[3]};
                return LampGrid::quadSafe(v);
            };
            check(safe(quad({{0, 0}, {16, 0}, {16, 16}, {0, 16}})), "lamp: a square piece goes as a quad");
            check(!safe(quad({{0, 0}, {8, 0.25}, {16, 0}, {8, 16}})),
                  "lamp: ... not one with a corner a step inside the line of its neighbours");
            check(safe(quad({{0, 0}, {8, 0}, {16, 0}, {8, 16}})),
                  "lamp: ... but one with a corner exactly on that line, yes");
        }
        const fx up[3] = {0, 0, kFxOne};
        const LampPlane floorPlane{{0, 0, kNormalOne}, 0};
        const LampGridTexture texture{64, 64, 64, 64};
        const LampLight light{{fxFromInt(10), fxFromInt(5), fxFromInt(10)}, 256};

        // The game's light, worked out apart: rad 70 (80 less the light's
        // 10 above the floor), dist max + min / 2 in texels from (10, 5),
        // 255 for each unit in a light map counting 264 for 256 of the
        // wall's, in sixteenths -- through the converter's curve.
        auto gameAdd = [](double x, double y) {
            const double a = std::fabs(x - 10), b = std::fabs(y - 5);
            const double over = 70 - (std::max(a, b) + std::min(a, b) / 2);
            return over <= 0 ? 0.0 : over * 255.0 / 264.0 * 16;
        };

        auto run = [&](const std::vector<std::uint32_t> &words, int step, Taken &taken, LampGridCounts &counts,
                       const LampGridTexture &tex) {
            return grid.build(words.data(), static_cast<int>(words.size()), up, floorPlane, light, tex, step, taken, &counts);
        };
        // (Areas in square units: from where the points are.)
        auto areaOf = [](const std::vector<LampVertex> &q) {
            double area = 0;
            for (std::size_t i = 0; i < q.size(); ++i)
            {
                const LampVertex &a = q[i], &b = q[(i + 1) % q.size()];
                area += (static_cast<double>(a.pos[0]) * b.pos[1] - static_cast<double>(b.pos[0]) * a.pos[1]) / 2;
            }
            return std::fabs(area) / (4096.0 * 4096.0);
        };

        // Cut three ways: whole; two quads meeting off the grid; and four,
        // one of whose corners lies in the middle of another's side, on a
        // grid line (y 0) -- a corner a square's side must have too.
        const std::vector<std::vector<std::array<int, 4>>> cuts = {
            {{-256, -256, 256, 256}},
            {{-256, -256, 40, 256}, {40, -256, 256, 256}},
            {{-256, 0, 256, 256}, {-256, -256, 40, 0}, {40, -256, 256, 0}},
        };
        for (int step : {16, 32})
        {
            for (std::size_t cut = 0; cut <= cuts.size() + 1; ++cut)
            {
                Taken taken;
                LampGridCounts counts;
                // (The last two: two triangles, their diagonal across the
                // light; and the same with a T on the diagonal, off the lines.)
                const std::vector<std::uint32_t> words =
                    cut < cuts.size() ? floorOf(cuts[cut]) : floorOfTriangles(cut > cuts.size());
                run(words, step, taken, counts, texture);
                // The lit squares' area, square by square, against what was
                // sent: all of it, nothing twice.
                double want = 0;
                for (int m = 0; m + 1 < grid.columns(); ++m)
                {
                    for (int n = 0; n + 1 < grid.rows(); ++n)
                    {
                        if (grid.addAt(m, n) > 0 || grid.addAt(m + 1, n) > 0 || grid.addAt(m, n + 1) > 0 ||
                            grid.addAt(m + 1, n + 1) > 0)
                            want += (grid.lineU(m + 1) - grid.lineU(m)) / 4096.0 * ((grid.lineV(n + 1) - grid.lineV(n)) / 4096.0);
                    }
                }
                double area = 0;
                for (const auto &q : taken.polygons)
                    area += areaOf(q);
                char what[160];
                std::snprintf(what, sizeof what, "grid %d, cut %zu: the light covers its lit squares, once (%.0f of %.0f)",
                              step, cut, area, want);
                check(want > 0 && std::fabs(area - want) < 0.01, what);

                // Every vertex at one place is the same vertex: one place, one
                // colour, whichever polygon or square made it.
                bool same = true, flat = true, colours = true, rims = true, texels = true;
                std::vector<LampVertex> all;
                for (const auto &q : taken.polygons)
                {
                    for (const LampVertex &v : q)
                    {
                        for (const LampVertex &o : all)
                        {
                            if (o.s == v.s && o.t == v.t)
                                same = same && o.colour == v.colour && o.pos[0] == v.pos[0] && o.pos[1] == v.pos[1];
                        }
                        all.push_back(v);
                        flat = flat && v.pos[2] == 0;
                        // Where it is, by its texture coordinate (a texel a unit).
                        const double x = v.s / 16.0, y = v.t / 16.0;
                        texels = texels && std::fabs(v.pos[0] / 4096.0 - x) < 0.07 && std::fabs(v.pos[1] / 4096.0 - y) < 0.07;
                        // At a grid crossing: the game's light added to the wall's.
                        const bool onGrid = (v.s % (step * 16)) == 0 && (v.t % (step * 16)) == 0;
                        const double add = gameAdd(x, y);
                        if (onGrid)
                        {
                            const int red = lampLift(static_cast<std::int32_t>(std::lround(redAt(x))), static_cast<std::int32_t>(std::lround(add)));
                            colours = colours && std::abs((v.colour & 31) - red) <= 1;
                        }
                        if (onGrid && add == 0)
                            rims = rims && std::abs((v.colour & 31) * 256 - redAt(x)) <= 256;
                    }
                }
                std::snprintf(what, sizeof what, "grid %d, cut %zu: one place, one vertex -- the same colour and position", step, cut);
                check(same, what);
                check(flat, "... on the floor exactly");
                check(texels, "... where its texture coordinate says");
                check(colours, "... at each crossing, the floor's light and the game's added, through the curve");
                check(rims, "... and outside the light, the floor as it was");

                // No vertex in the middle of another polygon's side (the
                // hardware leaves a pixel's gap there).
                bool joined = true;
                for (const auto &q : taken.polygons)
                {
                    for (std::size_t i = 0; i < q.size(); ++i)
                    {
                        const LampVertex &a = q[i], &b = q[(i + 1) % q.size()];
                        const double len = std::hypot(b.s - a.s, b.t - a.t);
                        for (const LampVertex &v : all)
                        {
                            const double cross = (static_cast<double>(b.s) - a.s) * (v.t - a.t) - (static_cast<double>(b.t) - a.t) * (v.s - a.s);
                            const double along = (static_cast<double>(v.s) - a.s) * (b.s - a.s) + (static_cast<double>(v.t) - a.t) * (b.t - a.t);
                            if (std::fabs(cross) <= len * 1.5 && along > len * 1.5 && along < len * len - len * 1.5)
                                joined = false;
                        }
                    }
                }
                std::snprintf(what, sizeof what, "grid %d, cut %zu: no vertex in the middle of a side", step, cut);
                check(joined, what);
                std::printf("test_ui: lamp grid %d, cut %zu: %d polygons (%d whole squares in strips, %d cut)\n", step, cut,
                            taken.sent, counts.cells, counts.pieces);
                std::snprintf(what, sizeof what, "grid %d, cut %zu: %d polygons for a light 140 across", step, cut, taken.sent);
                check(taken.sent > 0 && taken.sent <= (step == 16 ? 150 : 50), what);
            }
        }

        // A face moved by whole repeats (a group too wide for the
        // hardware's coordinates): the same light, its own coordinates.
        {
            Taken plain, moved;
            LampGridCounts counts;
            run(floorOf(cuts[1]), 16, plain, counts, texture);
            run(floorOf(cuts[1], 1, 3), 16, moved, counts, texture);
            bool same = plain.polygons.size() == moved.polygons.size();
            for (std::size_t i = 0; same && i < plain.polygons.size(); ++i)
            {
                for (std::size_t k = 0; same && k < plain.polygons[i].size(); ++k)
                {
                    const LampVertex &a = plain.polygons[i][k], &b = moved.polygons[i][k];
                    const int ds = b.s - a.s;
                    same = a.pos[0] == b.pos[0] && a.pos[1] == b.pos[1] && a.colour == b.colour && a.t == b.t &&
                           (ds == 0 || ds == 3 * 64 * 16);
                }
            }
            check(same, "a face moved by whole repeats gets the same light, in its own coordinates");
        }

        // The grid is the plane's: lines every step units from the world's
        // origin, whatever the texture. A texture cooked at half the game's
        // size has two of the game's texels a unit: the light (70 texels)
        // reaches 35 units, not 70.
        {
            Taken taken;
            LampGridCounts counts;
            run(floorOf(cuts[0]), 16, taken, counts, texture);
            bool onPlane = grid.columns() > 2 && grid.axisU() == 0 && grid.axisV() == 1;
            for (int m = 0; m < grid.columns(); ++m)
                onPlane = onPlane && grid.lineU(m) % fxFromInt(16) == 0;
            check(onPlane, "the grid on the plane's lines, every 16 units from the origin");
            auto reach = [&]()
            {
                double most = 0;
                for (int m = 0; m < grid.columns(); ++m)
                    for (int n = 0; n < grid.rows(); ++n)
                        if (grid.addAt(m, n) > 0)
                            most = std::max(most, std::fabs(grid.lineU(m) / 4096.0 - 10));
                return most;
            };
            const double full = reach();
            run(floorOf(cuts[0]), 16, taken, counts, LampGridTexture{64, 64, 128, 128});
            const double half = reach();
            char what[160];
            std::snprintf(what, sizeof what, "a texture cooked smaller: the light reaches its game texels (%.0f units, not %.0f)", half, full);
            check(full > 50 && full < 70 && half > 20 && half < 35, what);
        }

        // No light: 80 above the floor, or off beside it.
        {
            Taken taken;
            LampGridCounts counts;
            const LampLight high{{0, 0, fxFromInt(81)}, 256};
            const std::vector<std::uint32_t> words = floorOf(cuts[0]);
            grid.build(words.data(), static_cast<int>(words.size()), up, floorPlane, high, texture, 16, taken, &counts);
            const LampLight beside{{fxFromInt(600), 0, fxFromInt(10)}, 256};
            grid.build(words.data(), static_cast<int>(words.size()), up, floorPlane, beside, texture, 16, taken, &counts);
            check(taken.polygons.empty(), "no light 80 off the floor, or beside it");
        }
    }

    // The lamp's grid on thousands of random surfaces: meshes whose
    // neighbouring polygons share their corners exactly -- quads of a
    // jittered lattice, some cut into triangles -- of four kinds: ordinary,
    // tiny, long and thin, and with corners on (or a quarter unit off) the
    // grid's lines. What is made must hold, every time: one vertex at one
    // place whichever polygon or square made it (a shared side cut the same
    // both ways round: no crack), each where its texture coordinate puts it
    // within a unit, and the lit squares covered once.
    void testLampGridRandom()
    {
        using namespace lampgrid;
        static LampGrid grid;
        std::uint64_t seed = 0x51ED27A3C0FFEE11ull;
        auto next = [&seed]()
        {
            seed ^= seed << 13;
            seed ^= seed >> 7;
            seed ^= seed << 17;
            return seed;
        };
        auto upTo = [&next](int n) { return static_cast<int>(next() % static_cast<std::uint64_t>(n)); };
        const fx up[3] = {0, 0, kFxOne};
        const LampPlane floorPlane{{0, 0, kNormalOne}, 0};
        const LampGridTexture texture{64, 64, 64, 64};
        int surfaces = 0, polygonsIn = 0, polygonsOut = 0, badSame = 0, badPlace = 0, badArea = 0, badJoin = 0;
        std::uint64_t sum = 1469598103934665603ull; // (of everything made: FNV-1a)
        auto mix = [&sum](std::int64_t v)
        {
            sum = (sum ^ static_cast<std::uint64_t>(v)) * 1099511628211ull;
        };

        for (int run = 0; run < 3000; ++run)
        {
            const int kind = run % 4; // 0 ordinary, 1 tiny, 2 long and thin, 3 on the grid's lines
            const int step = (run / 4) % 2 ? 32 : 16;
            // The light: over the floor, 5 to 70 units up, about the middle.
            const int lightX = upTo(161) - 80, lightY = upTo(161) - 80;
            const LampLight light{{fxFromInt(lightX), fxFromInt(lightY), fxFromInt(5 + upTo(66))}, 64 + upTo(193)};
            // The lattice, in quarter units (a texel a unit: s = 16 x).
            int columns = 3 + upTo(4), rows = 3 + upTo(4), across = 0, along = 0;
            switch (kind)
            {
            case 0: across = 64 + upTo(193); along = 64 + upTo(193); break;
            case 1: across = 2 + upTo(11); along = 2 + upTo(11); columns = rows = 4 + upTo(5); break;
            case 2: across = 800 + upTo(1201); along = 4 + upTo(9); columns = 2 + upTo(2); rows = 3 + upTo(6); break;
            default: across = step * 4; along = step * 4; break;
            }
            const int x0 = lightX * 4 - columns * across / 2, y0 = lightY * 4 - rows * along / 2;
            std::vector<std::array<int, 2>> at((columns + 1) * (rows + 1));
            std::vector<std::uint16_t> colour(at.size());
            for (int j = 0; j <= rows; ++j)
            {
                for (int i = 0; i <= columns; ++i)
                {
                    int x = x0 + i * across, y = y0 + j * along;
                    if (kind == 3)
                    {
                        // On a line of the grid, or a quarter unit off it.
                        // (Rounded down, below 0 too: no two on one line.)
                        const int line = step * 4;
                        x = (x >= 0 ? x / line : -((-x + line - 1) / line)) * line + upTo(3) - 1;
                        y = (y >= 0 ? y / line : -((-y + line - 1) / line)) * line + upTo(3) - 1;
                    }
                    else if (i > 0 && i < columns && j > 0 && j < rows)
                    {
                        // Inside: moved by up to a fifth of a cell (still convex).
                        x += across >= 10 ? upTo(across / 5 * 2 + 1) - across / 5 : 0;
                        y += along >= 10 ? upTo(along / 5 * 2 + 1) - along / 5 : 0;
                    }
                    at[j * (columns + 1) + i] = {x, y};
                    colour[j * (columns + 1) + i] =
                        static_cast<std::uint16_t>(upTo(32) | upTo(32) << 5 | upTo(32) << 10);
                }
            }
            auto vertexOf = [&](int i, int j)
            {
                const auto &p = at[j * (columns + 1) + i];
                GxVertex v;
                v.x = static_cast<std::int16_t>(p[0]);
                v.y = static_cast<std::int16_t>(p[1]);
                v.z = 0;
                v.s = static_cast<std::int16_t>(p[0] * 4);
                v.t = static_cast<std::int16_t>(p[1] * 4);
                v.colour = colour[j * (columns + 1) + i];
                return v;
            };
            // Each cell a quad, or two triangles cut either way.
            std::vector<int> cut(columns * rows);
            for (int &c : cut)
                c = upTo(3);
            GxPacker packer;
            packer.begin(GxPrimitive::Quads);
            int sentIn = 0;
            for (int j = 0; j < rows; ++j)
                for (int i = 0; i < columns; ++i)
                {
                    if (cut[j * columns + i] != 0)
                        continue;
                    for (const auto &c : {std::array<int, 2>{i, j}, {i + 1, j}, {i + 1, j + 1}, {i, j + 1}})
                        packer.vertex(vertexOf(c[0], c[1]));
                    ++sentIn;
                }
            packer.begin(GxPrimitive::Triangles);
            for (int j = 0; j < rows; ++j)
                for (int i = 0; i < columns; ++i)
                {
                    const int c = cut[j * columns + i];
                    if (c == 0)
                        continue;
                    const std::array<std::array<int, 2>, 6> tri =
                        c == 1 ? std::array<std::array<int, 2>, 6>{{{i, j}, {i + 1, j}, {i + 1, j + 1}, {i, j}, {i + 1, j + 1}, {i, j + 1}}}
                               : std::array<std::array<int, 2>, 6>{{{i, j}, {i + 1, j}, {i, j + 1}, {i + 1, j}, {i + 1, j + 1}, {i, j + 1}}};
                    for (const auto &k : tri)
                        packer.vertex(vertexOf(k[0], k[1]));
                    sentIn += 2;
                }
            const std::vector<std::uint32_t> words = packer.finish();
            Taken taken;
            LampGridCounts counts;
            grid.build(words.data(), static_cast<int>(words.size()), up, floorPlane, light, texture, step, taken, &counts);
            ++surfaces;
            polygonsIn += sentIn;
            polygonsOut += taken.sent;

            // One place, one vertex: two points at the very same place are
            // the same -- texture coordinate and colour -- whichever polygon
            // or square made them. (Not the other way round: two sides of a
            // sliver may cross a grid line within a sixteenth of a texel of
            // each other, distinct points with one coordinate.)
            std::vector<const LampVertex *> all;
            bool same = true, placed = true;
            for (const auto &q : taken.polygons)
            {
                for (const LampVertex &v : q)
                {
                    for (const LampVertex *o : all)
                    {
                        if (o->pos[0] == v.pos[0] && o->pos[1] == v.pos[1] && o->pos[2] == v.pos[2])
                            same = same && o->colour == v.colour && o->s == v.s && o->t == v.t;
                    }
                    all.push_back(&v);
                    // Where its texture coordinate puts it: x = s / 16 units.
                    placed = placed && std::fabs(v.pos[0] / 4096.0 - v.s / 16.0) <= 1.0 &&
                             std::fabs(v.pos[1] / 4096.0 - v.t / 16.0) <= 1.0 && v.pos[2] == 0;
                }
            }
            for (const auto &q : taken.polygons)
                for (const LampVertex &v : q)
                {
                    mix(v.s);
                    mix(v.t);
                    mix(v.pos[0]);
                    mix(v.pos[1]);
                    mix(v.colour);
                }
            badSame += same ? 0 : 1;
            badPlace += placed ? 0 : 1;
            // No vertex in the middle of another piece's side: a side cut
            // the same both ways round (the hardware leaves a pixel's gap
            // at a T).
            for (const auto &q : taken.polygons)
            {
                for (std::size_t i = 0; i < q.size(); ++i)
                {
                    const LampVertex &a = q[i], &b = q[(i + 1) % q.size()];
                    const double dx = static_cast<double>(b.pos[0]) - a.pos[0], dy = static_cast<double>(b.pos[1]) - a.pos[1];
                    const double len = std::hypot(dx, dy);
                    if (len < 4096)
                        continue; // (a side under a unit: nothing to see in it)
                    for (const LampVertex *v : all)
                    {
                        const double cross = dx * (v->pos[1] - a.pos[1]) - dy * (v->pos[0] - a.pos[0]);
                        const double along = (v->pos[0] - a.pos[0]) * dx + (v->pos[1] - a.pos[1]) * dy;
                        // (On the side, to the rounding of a point worked out
                        // on it -- two 4096ths of a unit -- and well inside
                        // its ends.)
                        if (std::fabs(cross) <= len * 2 && along > len * 4096 && along < len * len - len * 4096)
                            ++badJoin;
                    }
                }
            }
            // The light's squares covered once: what was sent of them, their
            // area, against the polygons' area inside the squares lit.
            double want = 0, area = 0;
            for (const auto &q : taken.polygons)
            {
                double a = 0;
                for (std::size_t i = 0; i < q.size(); ++i)
                {
                    const LampVertex &p = q[i], &r = q[(i + 1) % q.size()];
                    a += (static_cast<double>(p.pos[0]) * r.pos[1] - static_cast<double>(r.pos[0]) * p.pos[1]) / 2;
                }
                area += std::fabs(a) / (4096.0 * 4096.0);
            }
            // (Each piece sent lies inside one lit square and inside the
            // mesh: their area is at most the lit squares'. Covered "once"
            // is that it never goes over.)
            for (int m = 0; m + 1 < grid.columns(); ++m)
                for (int n = 0; n + 1 < grid.rows(); ++n)
                    want += (grid.lineU(m + 1) - grid.lineU(m)) / 4096.0 * ((grid.lineV(n + 1) - grid.lineV(n)) / 4096.0);
            if (area > want + 0.01)
                ++badArea;
        }
        std::printf("test_ui: lamp grid on %d random surfaces: %d polygons in, %d out (all made: %016llx)\n", surfaces,
                    polygonsIn, polygonsOut, static_cast<unsigned long long>(sum));
        check(polygonsOut > surfaces, "random surfaces: the light is made on them");
        check(badSame == 0, "random surfaces: one place, one vertex, whichever polygon or square made it");
        check(badPlace == 0, "random surfaces: every vertex within a unit of where its texture coordinate puts it");
        check(badArea == 0, "random surfaces: the light's pieces never cover more than its squares");
        check(badJoin == 0, "random surfaces: no vertex in the middle of another piece's side");
    }

    // How far the lamp's solid light is pulled toward the eye over its wall
    // (lampPull): a pixel's depth, and 8/4096 more -- the probe's "s1px"
    // (tools/hwtest/lamppatch P5) at the angles it was measured at.
    void testLampPull()
    {
        check(lampPull(4096) == 8 && lampPull(5000) == 8, "square on: only the rounding's 8/4096");
        bool same = true, grows = true;
        for (const int grazing : {90, 60, 45, 30, 20, 10})
        {
            const double off = (90 - grazing) * 3.14159265358979 / 180.0;
            const int cosine = static_cast<int>(std::lround(std::cos(off) * 4096));
            const double probe = 8 + std::tan(off) / 128.0 * 4096.0;
            same = same && std::abs(lampPull(cosine) - probe) <= 2;
        }
        int last = 0;
        for (int cosine = 4096; cosine >= 0; --cosine)
        {
            grows = grows && lampPull(cosine) >= last && lampPull(cosine) <= 2048;
            last = lampPull(cosine);
        }
        check(same, "it is the probe's pull at 90 to 10 degrees");
        check(grows && lampPull(0) == lampPull(82), "it grows as the wall is seen edge on, and stops");

        // Edge-on: at 7 degrees off the plane, dark; at 8 and more, lit;
        // the eye over the wall, lit however low (whole units here).
        const auto edgeOn = [](double degrees, double distance)
        {
            const double a = degrees * 3.14159265358979 / 180.0;
            return lampEdgeOn(std::llround(std::sin(a) * distance * 4096), std::llround(std::cos(a) * distance * 4096));
        };
        check(edgeOn(1, 200) && edgeOn(7, 200) && edgeOn(7, 6000), "a wall seen within 7 degrees of edge on is dark");
        check(!edgeOn(8, 200) && !edgeOn(30, 200) && !edgeOn(8, 6000) && !edgeOn(90, 50), "and lit from 8 degrees");
        check(!lampEdgeOn(fxFromInt(2), 0) && !lampEdgeOn(fxFromInt(2), -fxFromInt(40)),
              "lit with the eye over it, however low");
    }

    // The lamp check's sorting of captured pixels (HlLampCheck.hpp), on
    // pictures made up here: a wall A with a panel B in front of its right
    // half, a grate C (see-through texels) in a corner; A's light over both
    // halves, one hole in it, a column the light's pieces missed, a patch of
    // it on the panel and a line along the panel's edge.
    void testLampCheck()
    {
        using namespace hldata::lampcheck;
        constexpr std::uint16_t A = 10, B = 11, C = 12, W = 13;
        std::vector<std::uint16_t> p0(kPixels), p1(kPixels), p2(kPixels), p3(kPixels);
        std::vector<std::uint8_t> classes(kPixels);
        auto at = [](int x, int y) { return y * kWidth + x; };
        for (int y = 0; y < kHeight; ++y)
            for (int x = 0; x < kWidth; ++x)
            {
                const int i = at(x, y);
                p1[i] = 0x8000 | (x < 128 ? A : B);
                if (x <= 20 && y <= 20)
                    p1[i] = 0x8000 | C;
                p3[i] = 0x8000 | kIdWorldFlat;
                p2[i] = 0x8000 | kIdBackdrop;
                if (x >= 40 && x <= 200 && y >= 40 && y <= 120 && x != 60)
                {
                    p2[i] = 0x8000 | A;
                    if (x < 128)
                        p3[i] = 0x8000 | A;
                }
            }
        for (int y = 50; y <= 52; ++y) // a hole in A's light, inside A
            for (int x = 50; x <= 52; ++x)
                p3[at(x, y)] = 0x8000 | kIdWorldFlat;
        for (int y = 80; y <= 85; ++y) // A's light on the panel, inside it
            for (int x = 150; x <= 155; ++x)
                p3[at(x, y)] = 0x8000 | A;
        for (int y = 40; y <= 120; ++y) // ... and along its edge
            p3[at(128, y)] = 0x8000 | A;
        for (int y = 5; y <= 9; ++y) // ... and on the grate: not judged
            for (int x = 5; x <= 9; ++x)
                p3[at(x, y)] = 0x8000 | A;
        std::vector<IdEntry> table(16, IdEntry{});
        table[C].flags = kFlagMasked;
        table[W].flags = kFlagLiquid;

        static LampResult result;
        classifyLamp(p1.data(), p2.data(), p3.data(), table.data(), static_cast<int>(table.size()), classes.data(),
                     result);
        const SurfaceTally *a = nullptr;
        for (int n = 0; n < result.surfaceCount; ++n)
            if (result.surfaces[n].id == A)
                a = &result.surfaces[n];
        check(a != nullptr && result.surfaceCount == 1, "lamp check: one lit surface, the wall");
        if (a != nullptr)
        {
            std::printf("test_ui: lamp check: lit %u depth %u/%u grid %u over %u/%u skipped %u\n",
                        a->count[kClassLit], a->count[kClassDepthHole], a->count[kClassDepthHoleEdge],
                        a->count[kClassGridHole], a->count[kClassOver], a->count[kClassOverEdge],
                        a->count[kClassSkipped]);
            check(a->count[kClassDepthHole] == 9 && a->count[kClassDepthHoleEdge] == 0,
                  "lamp check: the hole in the light, inside the wall");
            check(a->count[kClassGridHole] == 81, "lamp check: the column the pieces missed");
            check(a->count[kClassOver] == 36 && a->count[kClassOverEdge] == 81,
                  "lamp check: the light on the panel, inside it and along its edge apart");
            check(a->onto == B && a->overX == 150 && a->overY == 80, "lamp check: where the light landed, and on what");
            check(a->count[kClassSkipped] == 25, "lamp check: nothing judged on the grate");
            check(a->count[kClassLit] == 87u * 81u - 9u && a->footprint == 87u * 81u,
                  "lamp check: the rest of the light where it should be");
        }

        // Two walls side by side, each lit, a column between their lights
        // (a seam); on the left one a sign on its own plane, which its light
        // took (a fight), and a panel in front of it (paint-over).
        {
            constexpr std::uint16_t L = 10, R = 11, Sign = 12, Panel = 13;
            for (int y = 0; y < kHeight; ++y)
                for (int x = 0; x < kWidth; ++x)
                {
                    const int i = at(x, y);
                    p1[i] = 0x8000 | (x < 128 ? L : R);
                    p2[i] = 0x8000 | kIdBackdrop;
                    p3[i] = 0x8000 | kIdWorldFlat;
                    if (y >= 40 && y <= 120 && x >= 40 && x <= 200 && x != 128)
                    {
                        p2[i] = 0x8000 | (x < 128 ? L : R);
                        p3[i] = p2[i];
                    }
                    if (x >= 60 && x <= 65 && y >= 60 && y <= 65)
                        p1[i] = 0x8000 | Sign; // (p3 still L: L's light over it)
                    if (x >= 80 && x <= 84 && y >= 60 && y <= 64)
                        p1[i] = 0x8000 | Panel;
                }
            std::vector<IdEntry> planes(16, IdEntry{});
            planes[L].plane = 5;
            planes[R].plane = 6;
            planes[Sign].plane = 5;
            planes[Panel].plane = 7;
            std::fill(classes.begin(), classes.end(), std::uint8_t(0));
            classifyLamp(p1.data(), p2.data(), p3.data(), planes.data(), static_cast<int>(planes.size()), classes.data(),
                         result);
            const SurfaceTally *l = nullptr, *r = nullptr;
            for (int n = 0; n < result.surfaceCount; ++n)
            {
                if (result.surfaces[n].id == L)
                    l = &result.surfaces[n];
                if (result.surfaces[n].id == R)
                    r = &result.surfaces[n];
            }
            check(l != nullptr && r != nullptr, "lamp check: two lit walls");
            if (l != nullptr && r != nullptr)
            {
                std::printf("test_ui: lamp check, two walls: seam %u/%u fight %u over %u/%u grid %u/%u\n",
                            l->count[kClassSeamHole], r->count[kClassSeamHole], l->count[kClassFight],
                            l->count[kClassOver], l->count[kClassOverEdge], l->count[kClassGridHole],
                            r->count[kClassGridHole]);
                check(r->count[kClassSeamHole] == 81 && l->count[kClassSeamHole] == 0 &&
                          l->count[kClassGridHole] == 0 && r->count[kClassGridHole] == 0,
                      "lamp check: the column between two walls' lights is a seam, the one in front's");
                check(l->count[kClassFight] == 36, "lamp check: the light over a sign on its own plane is a fight");
                check(l->count[kClassOver] + l->count[kClassOverEdge] == 25,
                      "lamp check: ... over a panel on another plane, paint-over still");
                check(classes[at(128, 80)] == kClassSeamHole && classes[at(62, 62)] == kClassFight,
                      "lamp check: seam and fight marked where they are");
            }
        }

        // Holes: a crack a pixel wide down the wall beside water, a strip
        // three wide, and a wide hole.
        for (int i = 0; i < kPixels; ++i)
            p0[i] = 0x8000 | A;
        for (int y = 10; y <= 60; ++y)
        {
            p0[at(30, y)] = 0x8000 | kIdBackdrop;
            p0[at(31, y)] = 0x8000 | W;
        }
        for (int y = 150; y <= 170; ++y)
            for (int x = 100; x <= 102; ++x)
                p0[at(x, y)] = 0x8000 | kIdBackdrop;
        for (int y = 150; y <= 180; ++y)
            for (int x = 200; x <= 240; ++x)
                p0[at(x, y)] = 0x8000 | kIdBackdrop;
        std::fill(classes.begin(), classes.end(), std::uint8_t(0));
        std::vector<std::uint16_t> stack(kPixels);
        HoleRun runs[8];
        int listed = 0;
        const int found = findHoles(p0.data(), classes.data(), stack.data(), runs, 8, listed);
        check(found == 3 && listed == 3, "lamp check: three holes");
        if (listed == 3)
        {
            bool nearWater = false;
            for (int n = 0; n < runs[0].nearCount; ++n)
                nearWater = nearWater || runs[0].near[n] == W;
            check(runs[0].crack && runs[0].pixels == 51 && nearWater && runs[0].x == 30,
                  "lamp check: the crack listed first, with the water beside it");
            check(!runs[1].crack && !runs[2].crack, "lamp check: three wide is not a crack, nor a wide hole");
            check(classes[at(30, 30)] == kClassCrack && classes[at(220, 160)] == kClassOtherHole &&
                      classes[at(101, 160)] == kClassOtherHole && classes[at(5, 5)] == kClassNone,
                  "lamp check: the holes marked by what they are");
        }

        // The self-test's pattern as captured (colours), decoded, then one
        // cell wrong, and one a colour no ID has.
        for (int y = 0; y < kHeight; ++y)
            for (int x = 0; x < kWidth; ++x)
                p0[at(x, y)] = 0x8000 | colourOf(selfTestId((y / kSelfCellHeight) * kSelfColumns + x / kSelfCellWidth));
        std::vector<std::uint16_t> again = p0;
        decodeCapture(p0.data());
        const int right = selfTestWrong(p0.data());
        p0[at(kSelfCellWidth / 2, kSelfCellHeight / 2)] ^= 1;
        again[at(kSelfCellWidth * 3 / 2, kSelfCellHeight / 2)] |= 31;
        decodeCapture(again.data());
        check(right == 0 && selfTestWrong(p0.data()) == 1 && selfTestWrong(again.data()) == 1 &&
                  again[at(kSelfCellWidth * 3 / 2, kSelfCellHeight / 2)] == kIdInvalid,
              "lamp check: the self-test sees one cell wrong");
        bool inRange = true, noWhite = true;
        for (int cell = 0; cell < kSelfColumns * kSelfRows; ++cell)
            inRange = inRange && selfTestId(cell) >= kIdFirst && selfTestId(cell) < kIdEnd;
        for (int id = 0; id < kIdEnd; ++id)
        {
            const std::uint16_t c = colourOf(id);
            noWhite = noWhite && (c & 31) != 31 && ((c >> 5) & 31) != 31 && ((c >> 10) & 31) != 31;
        }
        std::vector<std::uint16_t> all(kPixels);
        bool roundTrip = true;
        for (int base = 0; base < kIdEnd; base += kPixels)
        {
            for (int i = 0; i < kPixels; ++i)
                all[i] = colourOf((base + i) % kIdEnd);
            decodeCapture(all.data());
            for (int i = 0; i < kPixels; ++i)
                roundTrip = roundTrip && all[i] == (base + i) % kIdEnd;
        }
        check(inRange && noWhite && roundTrip, "lamp check: every ID a colour with no channel at 31, and back");

        // Where a ray meets a plane.
        const hldata::fx origin[3] = {0, 0, 0}, dir[3] = {4096, 0, 0}, normal[3] = {4096, 0, 0};
        hldata::fx along = 0;
        check(rayHit(origin, dir, normal, 100 * 4096, along) && along == 100 * 4096,
              "lamp check: a ray meets a plane 100 units off at 100");
        const hldata::fx across[3] = {0, 4096, 0};
        check(!rayHit(origin, across, normal, 100 * 4096, along), "lamp check: a ray along a plane meets it nowhere");

        std::uint8_t header[54];
        pictureHeader(header);
        check(header[0] == 'B' && header[1] == 'M' && header[18] == 0 && header[19] == 1 && header[22] == 192 &&
                  header[28] == 24,
              "lamp check: the picture's header");
    }

    // A surface's packed geometry read back a triangle at a time, as the
    // lamp's patches read it (lampStreamTriangles): every form of vertex the
    // converter packs, in every kind of run.
    void testLampStream()
    {
        // A strip of quads along x, its vertices on a grid so that the
        // packer takes each of its forms (16-bit, ten-bit, two axes, a
        // difference).
        std::vector<GxVertex> grid;
        for (int k = 0; k < 6; ++k)
        {
            for (int side = 0; side < 2; ++side)
            {
                GxVertex v;
                v.x = static_cast<std::int16_t>(k * (k % 2 ? 37 : 64) * 4);
                v.y = static_cast<std::int16_t>(side * 64 * 4);
                v.z = static_cast<std::int16_t>(k == 3 ? 12 : (k == 4 ? 12 : -64 * 4));
                v.s = static_cast<std::int16_t>(k * 16);
                v.t = static_cast<std::int16_t>(side * 16);
                v.colour = static_cast<std::uint16_t>(k + side * 32);
                grid.push_back(v);
            }
        }
        for (const GxPrimitive type : {GxPrimitive::QuadStrip, GxPrimitive::TriangleStrip, GxPrimitive::Triangles,
                                       GxPrimitive::Quads})
        {
            GxPacker packer;
            packer.begin(type);
            for (const GxVertex &v : grid)
                packer.vertex(v);
            const std::vector<std::uint32_t> words = packer.finish();
            std::vector<GxRun> runs;
            std::string error;
            const bool decoded = decodeGxStream(words.data(), words.size(), runs, error);
            std::vector<std::array<int, 6>> mine;
            const bool read = true;
            lampStreamTriangles(words.data(), static_cast<int>(words.size()), [&](const LampCorner *t) {
                for (int i = 0; i < 3; ++i)
                    mine.push_back({static_cast<int>(t[i].pos[0] >> 10), static_cast<int>(t[i].pos[1] >> 10),
                                    static_cast<int>(t[i].pos[2] >> 10), t[i].colour,
                                    static_cast<std::int16_t>(t[i].texCoord & 0xFFFF), static_cast<std::int16_t>(t[i].texCoord >> 16)});
            });
            // Every corner given is one of the run's own, as it was packed.
            bool same = decoded && read && !mine.empty();
            for (const auto &c : mine)
            {
                bool found = false;
                for (const GxVertex &v : runs[0].vertices)
                    found = found || (c[0] == v.x && c[1] == v.y && c[2] == v.z && c[3] == v.colour && c[4] == v.s && c[5] == v.t);
                same = same && found;
            }
            const int wanted = type == GxPrimitive::QuadStrip ? 10 : type == GxPrimitive::TriangleStrip ? 10 : type == GxPrimitive::Triangles ? 4 : 6;
            check(same && static_cast<int>(mine.size()) == wanted * 3,
                  "a surface's packed geometry is read back a triangle at a time, as it was packed");
        }
    }

    void testLamp()
    {
        LampState lamp;
        check(!lamp.on && lampPercent(lamp) == 99 && !lampToggle(lamp, false) && !lamp.on,
              "the lamp starts out with the game's 99, and without the suit there is none to light");
        check(lampToggle(lamp, true) && lamp.on, "with the suit it lights");
        int ms = 0;
        bool wentOut = false;
        while (ms < 200000 && !wentOut)
        {
            wentOut = lampTick(lamp, 33);
            ms += 33;
        }
        check(wentOut && !lamp.on && lampPercent(lamp) == 0 && ms > 110000 && ms < 130000,
              "alight it lasts about two minutes, and goes out by itself");
        check(lampToggle(lamp, true) && lamp.on && lampTick(lamp, 33) && !lamp.on,
              "with nothing in it, it lights as the game's does -- and is out again at once");
        for (ms = 0; ms < 1000; ms += 33)
            lampTick(lamp, 33);
        check(lampToggle(lamp, true) && lamp.on && lampToggle(lamp, true) && !lamp.on,
              "a second later there is something in it; the switch puts it out as well");
        for (ms = 0; lampPercent(lamp) < 100 && ms < 60000; ms += 33)
            lampTick(lamp, 33);
        check(ms > 15000 && ms < 25000 && lampPercent(lamp) == 100, "out, it is full again in about twenty seconds");
        // The light where it lands: the game's -- the same size however far
        // off, as bright as it gets out to five hundred units, fainter
        // beyond, nothing past its reach.
        check(kLampRadius == 80 && kLampPatchRadius == kLampRadius, "the lamp's light is eighty units across its half");
        check(lampFalloff(60) == 256 && lampFalloff(500) == 256 && lampFalloff(1000) == 64 && lampFalloff(1900) > 0 &&
                  lampFalloff(kLampReach) == 0,
              "as bright at five hundred units as at sixty, a quarter of that at a thousand, nothing at its reach");
    }

    /// What gives way before the world's far end is cut (HlYield.hpp): a
    /// step for each pass cut, in order, past steps that change nothing; the
    /// world only once all have; back a step at a time, only with room for
    /// it, and less readily after going straight back up.
    void testYield()
    {
        const std::uint8_t all = yieldSteps(true, true, true, true);
        const std::uint8_t ds = yieldSteps(false, true);
        const std::uint8_t dark = yieldSteps(false, false);
        YieldReport cut;
        cut.cut = true;
        cut.steps = all;
        {
            YieldState s;
            int order[kYieldMost + 1] = {};
            bool took = true;
            for (int n = 1; n <= kYieldMost; ++n)
            {
                took = took && yieldStep(s, cut);
                order[n] = s.level;
            }
            check(took && order[1] == kYieldOverlay && order[2] == kYieldWater && order[3] == kYieldLampCoarse &&
                      order[4] == kYieldLampCoarsest && order[5] == kYieldMarksHalf && order[6] == kYieldMarksLeast,
                  "cut pass after cut pass: the DSi's light, the water's ripples, the lamp's grid, its coarsest, the "
                  "far marks, fewer");
            check(!yieldStep(s, cut) && s.level == kYieldMost, "... and then the world gives way (nothing left above)");
            check(s.why == kYieldWhyCut, "why it went up is kept");
        }
        {
            // Lines (nearly) left unfinished, nothing cut: the ripples and
            // the rest give way all the same, and it does not come down
            // while the strain lasts, room or not.
            YieldReport strained;
            strained.strain = true;
            strained.steps = all;
            strained.spare = 1000;
            YieldState s;
            const bool took = yieldStep(s, strained) && yieldStep(s, strained);
            check(took && s.level == kYieldWater && s.why == kYieldWhyLines,
                  "unfinished lines: a step a pass, the water still by the second");
            for (int pass = 0; pass < 2000; ++pass)
                yieldStep(s, strained);
            check(s.level == kYieldMost, "... and not down while they are");
        }
        {
            // Decals/debris full: the marks' steps are not there.
            YieldReport fullCut = cut;
            fullCut.steps = yieldSteps(true, true, false);
            YieldState s;
            bool took = true;
            for (int n = 1; n <= 3; ++n)
                took = took && yieldStep(s, fullCut);
            check(took && s.level == kYieldLampCoarsest && !yieldStep(s, fullCut) && s.level == kYieldLampCoarsest,
                  "decals and debris full: the lamp gives way, then the world, never the marks");
            YieldState high;
            high.level = kYieldMarksLeast;
            YieldReport easy;
            easy.steps = fullCut.steps;
            yieldStep(high, easy);
            check(high.level == kYieldLampCoarsest, "... and one on the marks' steps when it is chosen comes off them");
            check(debrisRoom(48, kDebrisReduced, true) == 24 && debrisRoom(48, kDebrisHigh, true) == 48 &&
                      debrisRoom(48, kDebrisFull, true) == 64 && debrisRoom(24, kDebrisFull, false) == 24 &&
                      debrisRoom(30000, kDebrisFull, true) == 40000 && debrisRoom(200, kDebrisReduced, false) == 100,
                  "decals and debris: half, as they were, or a third more on a DSi");
        }
        {
            YieldState s;
            YieldReport r = cut;
            r.steps = ds;
            yieldStep(s, r);
            check(s.level == kYieldLampCoarse, "a DS (no light over the walls) goes to the lamp at once");
            r.steps = dark;
            YieldState t;
            yieldStep(t, r);
            check(t.level == kYieldMarksHalf, "... with no lamp lit, to the marks");
            r.cut = false;
            r.spare = 1000;
            yieldStep(s, r);
            check(s.level == 0, "the lamp put out: its step is not stood on, nor any below that changes nothing");
        }
        {
            // Down: only with room for what the step gave back, and after a
            // wait. (No water: the lamp's step two above none.)
            YieldReport dry = cut;
            dry.steps = yieldSteps(true, true);
            YieldState s;
            yieldStep(s, dry);
            yieldStep(s, dry); // lamp coarse
            YieldReport easy;
            easy.steps = dry.steps;
            easy.spare = 50;
            easy.freed = 80;
            for (int n = 0; n < 4 * kYieldWait; ++n)
                yieldStep(s, easy);
            check(s.level == kYieldLampCoarse, "no room for what a step down gives back: it holds");
            easy.spare = 200;
            for (int n = 0; n < 4 * kYieldWait && s.level == kYieldLampCoarse; ++n)
                yieldStep(s, easy, false);
            check(s.level == kYieldLampCoarse, "... nor while World detail is still under pressure");
            int passes = 0;
            while (s.level == kYieldLampCoarse && passes < 100000)
            {
                yieldStep(s, easy);
                ++passes;
            }
            check(s.level == kYieldOverlay && passes > kYieldWait / 2,
                  "room for it, a while on end: down one step, the one below");
            // Straight back up: the next wait is longer.
            const int wait = s.wait;
            yieldStep(s, dry);
            check(s.level == kYieldLampCoarse && s.wait > wait, "back up straight away: let down less readily");
            int guard = 0;
            for (; s.level != 0 && guard < 1000000; ++guard)
                yieldStep(s, easy);
            check(s.level == 0, "with room all along, everything comes back in the end");
        }
        {
            YieldState s;
            YieldReport over;
            over.overflow = true;
            over.steps = all;
            check(yieldStep(s, over) && s.level == kYieldOverlay && s.why == kYieldWhyOverflow,
                  "the hardware out of room counts as a cut");
        }
        check(yieldLampStep(true, 0) == 16 && yieldLampStep(false, 0) == 32 && yieldLampStep(true, kYieldLampCoarse) == 32 &&
                  yieldLampStep(false, kYieldLampCoarse) == 64 && yieldLampStep(true, kYieldLampCoarsest) == 64 &&
                  yieldLampStep(true, kYieldMost) == 64,
              "the lamp's grid: 16 (32 on a DS), a step coarser, 64 at its coarsest");
        check(yieldLampRoom(200, 0) == 200 && yieldLampRoom(200, kYieldLampCoarse) == 150 &&
                  yieldLampRoom(200, kYieldLampCoarsest) == 100 && yieldMarksRoom(48, kYieldLampCoarsest) == 48 &&
                  yieldMarksRoom(48, kYieldMarksHalf) == 24 && yieldMarksRoom(48, kYieldMarksLeast) == 12,
              "the lamp's room 3/4 then 1/2; the marks' all until their steps, then 1/2 and 1/4");
    }

    /// Draw distance auto (HlFog.hpp): in to the cut after a few passes cut,
    /// out an eighth at a time after a while with room, never nearer than
    /// its least nor farther than the map is seen; out less readily each
    /// time it has to come straight back in.
    void testAutoDistance()
    {
        AutoDistanceState s;
        AutoDistanceReport cut;
        cut.cut = true;
        cut.cutDistance = 2000;
        cut.mapFar = 6000;
        autoDistanceStep(s, cut);
        autoDistanceStep(s, cut);
        check(s.far == 6000, "auto: as far as the map is seen, and not in for a pass or two cut");
        autoDistanceStep(s, cut);
        check(s.far == 2250, "... in to an eighth past the cut on the third");
        AutoDistanceReport yielded = cut;
        yielded.yielded = true;
        yielded.cutDistance = 1500;
        for (int i = 0; i < 6; ++i)
            autoDistanceStep(s, yielded);
        check(s.far == 2250, "... not when something else gave way for it");
        AutoDistanceReport near = cut;
        near.cutDistance = 40;
        for (int i = 0; i < 6; ++i)
            autoDistanceStep(s, near);
        check(s.far == 2250, "... nor for a cut nearer than its least can reach");
        near.brushCut = true;
        for (int i = 0; i < 3; ++i)
            autoDistanceStep(s, near);
        check(s.far == 2250 - 2250 / 8, "... but a brush entity with no room: an eighth in, wherever it is");
        near.brushCut = false;
        near.overflow = true;
        for (int i = 0; i < 3; ++i)
            autoDistanceStep(s, near);
        check(s.far == 1969 - 1969 / 8, "... and the hardware out of room: an eighth in");
        near.overflow = false;
        near.cutDistance = 911;
        for (int i = 0; i < 3; ++i)
            autoDistanceStep(s, near);
        check(s.far == kAutoNearest, "... in to its least for a cut an eighth short of it");
        AutoDistanceReport room;
        room.spare = kAutoSpare;
        room.mapFar = 6000;
        const int wait = s.wait;
        for (int i = 0; i < wait - 1; ++i)
            autoDistanceStep(s, room);
        check(s.far == kAutoNearest, "with room: not out at once");
        autoDistanceStep(s, room);
        check(s.far == kAutoNearest + kAutoNearest / 8, "... out an eighth after its wait");
        AutoDistanceReport little = room;
        little.spare = kAutoSpare - 1;
        for (int i = 0; i < 3 * kAutoWait; ++i)
            autoDistanceStep(s, little);
        check(s.far == kAutoNearest + kAutoNearest / 8, "... not with too little room");
        for (int i = 0; i < 3; ++i)
            autoDistanceStep(s, near);
        check(s.wait == wait * 2, "straight back in after going out: it waits twice as long to go out again");
        for (int i = 0; i < 200 * kAutoWaitMost; ++i)
            autoDistanceStep(s, room);
        check(s.far == 6000, "given room long enough, back out to where the map is seen, no farther");
        check(autoDistanceTop(0) == kAutoFarthest && autoDistanceTop(500) == kAutoNearest &&
                  autoDistanceTop(3000) == 3000,
              "it starts as far as the map is seen (all of it, not known)");
        GraphicsSettings say;
        say.fog = kFogWhenNeeded;
        say.drawDistance = kDistanceAuto;
        const FogWant edge = fogWanted(say, false, 8192, false, 0, 2000);
        check(edge.end == 2000 && edge.hidesEdge, "the fog, when needed, is whole where auto now draws to");
        check(fogWanted(say, false, 8192, false, 0, 0).end == kFogNone, "... none with auto as far as can be");
        say.drawDistance = 0;
        check(fogWanted(say, false, 8192, false, 0, 2000).end == kFogNone, "... and none with draw distance far");
    }

    /// The spare's quarters by the passes' pace (HlFog.hpp sparePaceStep).
    void testSparePace()
    {
        SparePace s;
        sparePaceStep(s, true);
        for (int i = 0; i < 10; ++i)
            sparePaceStep(s, false);
        check(s.quarters == 4, "pace: one slow pass (a long think) takes nothing");
        for (int i = 0; i < 300; ++i)
            sparePaceStep(s, i % 3 == 0);
        check(s.quarters == 4, "... nor one in three, now and then");
        for (int i = 0; i < 4; ++i)
            sparePaceStep(s, true);
        check(s.quarters == 3, "four slow on end: a quarter");
        for (int i = 0; i < 400; ++i)
            sparePaceStep(s, i % 2 == 0);
        check(s.quarters == 0, "one in two for a while: all of them, a quarter at a time");
        for (int i = 0; i < kPaceCalm - 1; ++i)
            sparePaceStep(s, false);
        check(s.quarters == 0, "quick again: not back at once");
        for (int i = 0; i < kPaceCalm * 3 + 1; ++i)
            sparePaceStep(s, i % 4 == 0);
        check(s.quarters == 4, "... a quarter a long while, slow ones now and then not stopping it");
    }

    /// The player's say about the picture (HlFog.hpp): kept, checked, and
    /// what each choice stands for.
    void testGraphics()
    {
        SettingsData data;
        check(data.graphics.valid() && data.graphics.fog == kFogOff && data.graphics.fogStrength == 7 &&
                  data.graphics.fogColour == 0 && data.graphics.modelDetail == 1 && data.graphics.worldDetail == 2 &&
                  data.graphics.modelLimit == 0 && data.graphics.drawDistance == 0 && data.graphics.dsiLight == 0 &&
                  data.graphics.favour == kFavourNpcs && data.graphics.debris == kDebrisHigh,
              "to begin with: no fog (asked for, not quite solid, black); models' detail normal, the world's high; "
              "draw distance far; no DSi light; favour people, decals and debris high");
        data.graphics.fog = kFogAlways;
        data.graphics.fogStrength = 4;
        data.graphics.fogDistance = 9;
        data.graphics.fogColour = 3;
        data.graphics.modelDetail = kDetailFull;
        data.graphics.worldDetail = 0;
        data.graphics.modelLimit = 10;
        data.graphics.drawDistance = 2;
        data.graphics.favour = kFavourWeapon;
        data.graphics.debris = kDebrisFull;
        std::vector<std::uint8_t> bytes = writeSettings(data);
        SettingsData back;
        check(readSettings(bytes.data(), bytes.size(), back) && back.graphics.fog == kFogAlways &&
                  back.graphics.fogStrength == 4 && back.graphics.fogDistance == 9 && back.graphics.fogColour == 3 &&
                  back.graphics.modelDetail == kDetailFull && back.graphics.worldDetail == 0 && back.graphics.modelLimit == 10 &&
                  back.graphics.drawDistance == 2 && back.graphics.favour == kFavourWeapon &&
                  back.graphics.debris == kDebrisFull,
              "every one of them is kept");
        for (int which = 0; which < 7; ++which)
        {
            SettingsData bad;
            (which == 0   ? bad.graphics.fog
             : which == 1 ? bad.graphics.fogStrength
             : which == 2 ? bad.graphics.fogColour
             : which == 3 ? bad.graphics.modelLimit
             : which == 4 ? bad.graphics.drawDistance
             : which == 5 ? bad.graphics.favour
                          : bad.graphics.debris) = which == 3 ? 3 : (which >= 5 ? 3 : 11);
            bytes = writeSettings(bad);
            SettingsData untouched;
            check(!readSettings(bytes.data(), bytes.size(), untouched) && untouched.graphics.fogStrength == 7,
                  "one out of range is not believed");
        }
        // The fog's densities: none at its near edge, the strength at its
        // far one, never falling, slow to begin.
        std::uint8_t whole[32], soft[32], none[32];
        fogTable(10, whole);
        fogTable(7, soft);
        fogTable(0, none);
        bool rising = true, off = true;
        for (int i = 1; i < 32; ++i)
        {
            rising = rising && whole[i] >= whole[i - 1] && soft[i] >= soft[i - 1] && soft[i] <= whole[i];
            off = off && none[i] == 0;
        }
        check(whole[0] == 0 && whole[31] == 127 && soft[0] == 0 && soft[31] == 88 && rising && off && whole[15] < 40,
              "the fog is none at its near edge and as solid as it is set at its far one, coming on slowly");
        {
            // A liquid's fog, as the game's GL renderer lays it: e^(-d z),
            // d its texture's thickness / 40000, from the eye on; over a
            // band that is nearly whole at its end.
            bool near = true, rises = true, whole = true;
            int worst = 0;
            for (const int density : {1, 16, 41, 67, 115, 135, 255})
            {
                std::uint8_t table[32];
                const int shift = liquidFogTable(density, table);
                const int band = 512 << (10 - shift);
                near = near && table[0] == 0 && shift >= 7 && shift <= 10;
                for (int i = 1; i < 32; ++i)
                {
                    const double z = static_cast<double>(i) * band / 32;
                    const int exact = static_cast<int>(std::lround(127 * (1 - std::exp(-density * z / 40000))));
                    worst = std::max(worst, std::abs(exact - table[i]));
                    rises = rises && table[i] >= table[i - 1];
                }
                whole = whole && (density < 39 ? shift == 7 : table[31] >= 120);
            }
            std::printf("liquid fog table: worst %d of 127 off the game's\n", worst);
            check(near && rises && whole && worst <= 2,
                  "a liquid's fog: the game's thickness to within two steps of 127, from none at the eye to nearly "
                  "whole at the band's end");
        }
        {
            std::uint8_t edge[32], noneEdge[32];
            fogTable(7, edge, true);
            fogTable(0, noneEdge, true);
            check(edge[31] == 127 && edge[30] == 127 && edge[29] == soft[29] && noneEdge[31] == 0,
                  "a fog hiding an edge is whole at its end, the rest as it is set");
        }
        {
            GraphicsSettings say;
            say.fog = kFogWhenNeeded;
            say.drawDistance = 0;
            check(fogWanted(say, false, 8192, false, 0).end == kFogNone, "when needed: none on a view seen whole");
            say.drawDistance = 1;
            const FogWant medium = fogWanted(say, false, 8192, false, 0);
            check(medium.end == drawDistanceUnits(1) && medium.hidesEdge,
                  "... but where a nearer draw distance cuts what could be seen, whole there");
            say.drawDistance = 0;
            const FogWant small = fogWanted(say, false, 2048, false, 0);
            check(small.end == 2048 && small.hidesEdge, "... and on a map seen no farther than it is drawn");
            const FogWant cut = fogWanted(say, false, 8192, true, 1600);
            check(cut.end == fogCutEnd(1600, say.fogDistance) && cut.hidesEdge, "... and where the view is cut");
            check(fogWanted(say, false, 8192, true, 100).end == kFogCutNearest * 7 / 8,
                  "... and a cut too near to hide whole: from seven eighths of 512 out");
            say.fog = kFogAlways;
            const FogWant always = fogWanted(say, false, 8192, false, 0);
            check(always.end == fogAlwaysEnd(say.fogDistance, 0) && !always.hidesEdge,
                  "always: at the player's distance, as soft as they have it");
            say.fog = kFogOff;
            check(fogWanted(say, true, 2048, false, 0).end == kFogNone, "off: none on a view not cut");
            const FogWant offCut = fogWanted(say, true, 2048, true, 1600);
            check(offCut.end == kFogNone && !offCut.hidesEdge && !offCut.fromCut, "... nor on one cut: off is off");
            // Every way the player may have fog, every cut: the fog is whole
            // no farther than the cut, and solid there -- no cut is ever an
            // edge seen without fog. With it off (or at nothing), none.
            bool covered = true, none = true;
            for (int fog = 0; fog < kFogTypes; ++fog)
                for (int strength = 0; strength <= kGraphicsMost; ++strength)
                    for (int distance = 0; distance <= kGraphicsMost; ++distance)
                        for (int draw = 0; draw < kDrawDistances; ++draw)
                            for (int heavy = 0; heavy < 2; ++heavy)
                                for (int cutAt : {0, 100, 447, 448, 511, 512, 900, 1600, 4000, 8000})
                                {
                                    GraphicsSettings any;
                                    any.fog = static_cast<std::uint8_t>(fog);
                                    any.fogStrength = static_cast<std::uint8_t>(strength);
                                    any.fogDistance = static_cast<std::uint8_t>(distance);
                                    any.drawDistance = static_cast<std::uint8_t>(draw);
                                    const FogWant w = fogWanted(any, heavy != 0, 8192, true, cutAt);
                                    const int nearest = kFogCutNearest * 7 / 8;
                                    if (fog == kFogOff || strength == 0)
                                        none = none && w.end == kFogNone && !w.hidesEdge;
                                    else
                                        covered = covered && w.end <= (cutAt > nearest ? cutAt : nearest) &&
                                                  w.hidesEdge && w.strength > 0;
                                }
            check(covered, "every mode with fog, strength, distance and cut: the fog is whole by the cut, solid there");
            check(none, "... and with the fog off or at nothing, no fog over any cut");
        }
        check(fogAlwaysEnd(0, 0) == 768 && fogAlwaysEnd(10, 0) == 6144 && fogAlwaysEnd(5, 0) > 3000 &&
                  fogAlwaysEnd(10, 2) == drawDistanceUnits(2) && fogAlwaysEnd(0, 2) == 768,
              "a fog that is always there is from 768 to 6144 units off, and never past what is drawn");
        check(fogCutEnd(1600, 0) == 1400 && fogCutEnd(1600, 10) == 1600 && fogCutEnd(1600, 5) == 1500 &&
                  fogCutEnd(100, 5) == kFogCutNearest * 7 / 8 && fogCutEnd(0, 5) == kFogCutNearest * 7 / 8 &&
                  fogCutEnd(511, 10) == 511 && fogCutEnd(512, 10) == 512 && fogCutEnd(-40, 0) == kFogCutNearest * 7 / 8,
              "one that hides a cut is whole from seven eighths of the way to it to all the way, never nearer than 448");
        check(drawDistanceUnits(0) == 8192 && drawDistanceUnits(1) == 3072 && drawDistanceUnits(2) == 1536,
              "the world is drawn far, less far, or near");
        check(modelDetailWeight(1) == 16 && modelDetailWeight(0) * 2 == 16 && modelDetailWeight(2) == 32,
              "models coarsen where they did, at half the distance, or at twice");
        bool never = true, sooner = true, gently = true;
        for (int p = 0; p <= kPressureMost; ++p)
        {
            never = never && worldDetailRatio(2, p) == 0 && worldDetailRatio(kDetailFull, p) == 0;
            sooner = sooner && worldDetailRatio(0, p) != 0 &&
                     (worldDetailRatio(1, p) == 0 || worldDetailRatio(0, p) < worldDetailRatio(1, p));
            // (Each step leaves out a little more, never a jump: at most a
            // quarter of the ratio at once.)
            if (p > 1)
                gently = gently && worldDetailRatio(1, p) < worldDetailRatio(1, p - 1) &&
                         worldDetailRatio(1, p) * 4 >= worldDetailRatio(1, p - 1) * 3;
        }
        check(never && sooner && worldDetailRatio(1, 0) == 0 && worldDetailRatio(1, kPressureMost) == 22,
              "small far things are left out under load as they were, sooner, or never");
        check(gently, "... a little more at each step of the pressure");
        testAutoDistance();
        testSparePace();

        // Left out or kept with a margin: a surface at the edge is what it
        // was, whichever way the eye moves a step.
        check(detailKeeps(1000, 1, 0, false) && detailKeeps(kDetailNearest, 1, 64, false),
              "no detail, or near: always kept");
        const int ratio = 32, radius = 20; // (kept to 640 units)
        check(detailKeeps(700, radius, ratio, true) && !detailKeeps(740, radius, ratio, true),
              "kept, it goes only past nine eighths");
        check(!detailKeeps(600, radius, ratio, false) && detailKeeps(560, radius, ratio, false),
              "left out, it comes back only within seven eighths");
        bool steady = true;
        bool kept = true;
        for (int step = 0; step < 200; ++step)
        {
            // (The eye at the edge, a few units either way.)
            const int distance = 640 + ((step & 1) ? 30 : -30);
            const bool now = detailKeeps(distance, radius, ratio, kept);
            steady = steady && (step == 0 || now == kept);
            kept = now;
        }
        check(steady, "... at the edge, it does not come and go");

        // The budget the hardware's word leaves: on a console that strains
        // past some number of polygons used, with some part of what is
        // counted off the screen, it settles -- no round of up, strained,
        // down, up -- whatever the two are.
        bool settles = true, gentle = true;
        for (const int off : {20, 30, 40})
        {
            for (const int strainAt : {1400, 1500, 1600})
            {
                BudgetState state;
                int lastLines = 46;
                bool lastUnder = false;
                int strained = 0, jump = 0, before = 0;
                for (int pass = 0; pass < 3000; ++pass)
                {
                    const int budget = 1700 + state.extra;
                    const int used = budget * (100 - off) / 100;
                    BudgetReport report;
                    report.polygons = budget;
                    report.vertices = budget * 3;
                    report.hwPolygons = used;
                    report.hwVertices = used * 3;
                    report.lines = lastLines;
                    report.underflow = lastUnder;
                    const int lines = 46 - (used > strainAt - 300 ? (used - (strainAt - 300)) / 6 : 0);
                    lastUnder = lines < 0;
                    lastLines = lines < 0 ? 0 : lines;
                    budgetStep(state, report);
                    if (pass >= 2400)
                    {
                        strained += report.underflow || report.lines < 6;
                        const int d = budget > before ? budget - before : before - budget;
                        jump = d > jump ? d : jump;
                    }
                    before = budget;
                }
                settles = settles && strained == 0;
                gentle = gentle && jump <= kBudgetClimb;
            }
        }
        check(settles, "the budget settles below where the hardware strains");
        check(gentle, "... and does not jump about once it has (no more than a climb's step a pass)");
        {
            BudgetState state;
            state.extra = 300;
            BudgetReport overflowed;
            overflowed.overflow = true;
            budgetStep(state, overflowed);
            check(state.extra == 60 && state.ceiling == 60, "an overflow takes a step off at once, and marks a ceiling");
        }
        {
            // A pass of quads fills the polygon list at 1706, well before
            // 2048, and a pass sends a little more than was counted (what
            // clipping adds): the budget used to drop, climb back, run out
            // again -- and each time what was sent last (the weapon, the
            // effects) was not drawn. Taught where it ran out, it stays
            // under. (Started at the list's best, not where quads stop.)
            BudgetState state;
            state.listMost = kListMostPolygons;
            int overflows = 0, late = 0;
            for (int pass = 0; pass < 3000; ++pass)
            {
                const int budget = 1700 + state.extra;
                const int used = budget + 100;
                BudgetReport report;
                report.polygons = budget;
                report.vertices = budget * 3;
                report.overflow = used > 1706;
                report.hwPolygons = used > 1706 ? 1706 : used;
                report.hwVertices = report.hwPolygons * 2;
                budgetStep(state, report);
                overflows += report.overflow ? 1 : 0;
                late += report.overflow && pass >= 600 ? 1 : 0;
            }
            check(overflows >= 1 && late <= 1, "a pass of quads stops running out of polygon room once it has");
            // A pass of triangles holds more: one that held 1900 lets the
            // budget have that.
            BudgetState triangles;
            BudgetReport full;
            full.polygons = 2300;
            full.vertices = 6000;
            full.hwPolygons = 1900;
            full.hwVertices = 5000;
            budgetStep(triangles, full);
            check(triangles.listMost == 1900, "... and a pass that held more without running out raises it");
            BudgetState vertices;
            BudgetReport outOfVertices;
            outOfVertices.overflow = true;
            outOfVertices.hwPolygons = 1300;
            outOfVertices.hwVertices = 6144;
            budgetStep(vertices, outOfVertices);
            check(vertices.listMost == kListQuadPolygons, "... and one out of vertices, not polygons, leaves it");
        }
        {
            // Room to spare, a great deal of it off the screen: the budget
            // climbs a step a pass, and no further than the most spare.
            BudgetState state;
            BudgetReport easy;
            easy.polygons = 1900;
            easy.vertices = 5800;
            easy.hwPolygons = 400;
            easy.hwVertices = 1200;
            budgetStep(state, easy);
            budgetStep(state, easy);
            check(state.extra == kBudgetClimb && state.extraVertices == kBudgetClimb * 3,
                  "with room to spare, the budget climbs one step a pass");
            for (int pass = 0; pass < 1000; ++pass)
                budgetStep(state, easy);
            check(state.extra == kBudgetMostSparePolygons && state.extraVertices == kBudgetMostSpareVertices,
                  "... up to the most spare, and no further");
        }
        {
            // A map whose passes are all slow (Blue Shift's canals on a
            // DSi): none of the spare for the world's far end, but all of it
            // for the brush entities -- what is clipped away off the screen
            // costs the hardware nothing either way. Strained, both drop.
            BudgetState state;
            BudgetReport slow;
            slow.polygons = 1900;
            slow.vertices = 5400;
            slow.hwPolygons = 1412; // (488 off the screen, as ba_canal3's cut passes)
            slow.hwVertices = 4000;
            slow.spareQuarters = 0;
            for (int pass = 0; pass < 1000; ++pass)
                budgetStep(state, slow);
            check(state.extra == 0 && state.extraVertices == 0, "slow passes: the world gets none of the spare");
            check(state.extraNear == 366 && state.extraNearVertices == 1050,
                  "... the brush entities all of it (three quarters of what was clipped away)");
            BudgetReport overflowed = slow;
            overflowed.overflow = true;
            budgetStep(state, overflowed);
            check(state.extraNear == state.extra && state.extra == -240, "... and an overflow takes both down alike");
            for (int pass = 0; pass < 100; ++pass)
                budgetStep(state, slow);
            check(state.extraNear <= state.ceiling, "... the near spare no higher than where it strained");
        }
    }

    /// The touch screen's table: every control where the other hand's is
    /// mirrored, none on another, and a touch anywhere on exactly one thing.
    void testLayout()
    {
        const TouchLayout right = touchLayout(false), left = touchLayout(true);
        auto rects = [](const TouchLayout &at)
        {
            std::vector<TouchRect> all = {at.menu, at.use, at.jump, at.duck, at.reload, at.lamp};
            for (int n = 0; n < at.slots; ++n)
                all.push_back(at.slot[n]);
            all.push_back(at.spray);
            all.push_back(at.walk);
            all.push_back(at.longJump);
            // (Slots 6 and 7, by touch number, then LOCK.)
            all.push_back(TouchRect{});
            all.push_back(TouchRect{});
            all.push_back(at.lock);
            return all;
        };
        bool whole = true, apart = true, hits = true;
        for (const TouchLayout &at : {right, left, touchLayout(false, true), touchLayout(true, true),
                                      touchLayout(false, false, true), touchLayout(true, false, true),
                                      touchLayout(false, true, true), touchLayout(true, true, true),
                                      touchLayout(false, false, false, true), touchLayout(true, false, false, true),
                                      touchLayout(false, true, true, true),
                                      touchLayout(false, false, false, false, true), touchLayout(true, false, false, false, true),
                                      touchLayout(false, false, false, true, true), touchLayout(true, false, true, true, true),
                                      touchLayout(false, true, true, false, true)})
        {
            const std::vector<TouchRect> all = rects(at);
            int counts[kTouchLock + 1] = {};
            for (int y = 0; y < 192; ++y)
            {
                for (int x = 0; x < 256; ++x)
                {
                    int on = 0, which = kTouchAim;
                    for (std::size_t i = 0; i < all.size(); ++i)
                    {
                        if (all[i].has(x, y))
                        {
                            ++on;
                            which = static_cast<int>(i) + 1;
                        }
                    }
                    apart = apart && on <= 1;
                    hits = hits && touchHit(at, x, y) == which;
                    ++counts[which];
                    // (Nothing the pad's frame holds is anything but pad.)
                    if (at.pad.has(x, y))
                        apart = apart && on == 0;
                }
            }
            for (std::size_t i = 0; i < all.size(); ++i)
            {
                // (What this layout has not got: SPRAY, JUMP.)
                if (all[i].w == 0)
                    continue;
                whole = whole && all[i].x >= 0 && all[i].y >= 0 && all[i].x + all[i].w <= 256 &&
                        all[i].y + all[i].h <= 192 && counts[i + 1] == all[i].w * all[i].h && all[i].w >= 40 &&
                        all[i].h >= 22;
            }
            whole = whole && counts[kTouchAim] > 256 * 192 / 2;
        }
        check(whole && apart && hits,
              "every control is whole on the screen, big enough for a thumb, apart from the rest, and found by a touch on it");
        check(right.jump.x > right.pad.x + right.pad.w - 1 && left.jump.x + left.jump.w <= left.pad.x &&
                  left.jump.x == 256 - right.jump.x - right.jump.w && left.menu.x == 256 - right.menu.x - right.menu.w &&
                  left.reload.x == 0 && right.reload.x + right.reload.w == 256 &&
                  left.walk.x == 256 - right.walk.x - right.walk.w && right.use.x > right.menu.x + right.menu.w &&
                  right.walk.x > right.use.x + right.use.w && right.walk.x + right.walk.w < right.reload.x &&
                  left.pad.w == right.pad.w && left.duck.y == right.duck.y &&
                  right.jump.y < right.lamp.y && right.lamp.y < right.duck.y && right.lamp.x == right.jump.x &&
                  left.lamp.x == left.jump.x,
              "for the left hand the column and the bar's ends change sides, and USE and WALK change places");
        const TouchLayout walks = touchLayout(false, false, true), walksLeft = touchLayout(true, false, true);
        check(walks.jump.w == 0 && walks.walk.x == right.jump.x && walks.walk.y == right.jump.y &&
                  walks.walk.h == right.jump.h && walksLeft.use.x == walks.use.x && walks.use.w > walks.menu.w &&
                  touchHit(walks, walks.walk.x + 5, walks.walk.y + 5) == kTouchWalk,
              "the jump button asked to walk: WALK is where JUMP was, and USE has the middle of the bar again");
        bool order = true;
        for (int n = 0; n < kTouchSlots; ++n)
        {
            order = order && left.slot[n].x == right.slot[n].x &&
                    touchHit(left, right.slot[n].x + 20, right.slot[n].y + 10) == kTouchSlot + n &&
                    (n == 0 || right.slot[n].x == right.slot[n - 1].x + right.slot[n - 1].w);
        }
        check(order, "... and the weapons stay in their order, side by side");

        // Opposing Force's seven: narrower, in the same row, the last two
        // touched by numbers after all the others.
        const TouchLayout seven = touchLayout(false, false, false, false, false, 7), sevenLeft = touchLayout(true, false, false, false, false, 7);
        bool fits = seven.slots == 7 && right.slots == kTouchSlots && seven.slot[0].x == right.slot[0].x &&
                    seven.slot[6].x + seven.slot[6].w <= kTouchWidth;
        for (int n = 0; n < seven.slots; ++n)
        {
            const int id = touchHit(seven, seven.slot[n].x + seven.slot[n].w / 2, seven.slot[n].y + 10);
            fits = fits && touchHit(sevenLeft, seven.slot[n].x + 5, seven.slot[n].y + 5) == id &&
                   touchSlotOf(id) == n && touchSlotId(n) == id &&
                   (n == 0 || seven.slot[n].x == seven.slot[n - 1].x + seven.slot[n - 1].w);
        }
        check(fits, "seven slots of weapons (Opposing Force's) fit the row, each touched as its own");
        check(kTouchSlot6 > kTouchLongJump && kTouchSpray == kTouchSlot + kTouchSlots && touchSlotOf(kTouchSpray) < 0 &&
                  touchSlotOf(kTouchLongJump) < 0,
              "... and the touches that were there keep their numbers");
    }

    void testGame(const char *dir)
    {
        const std::string valve(dir);
        std::string error;
        for (const char *name : {"FONT0", "FONT1"})
        {
            std::vector<std::uint8_t> lump;
            QFont font;
            const bool read = readWadLump(valve + "/fonts.wad", name, lump, error) && parseQFont(lump, font, error);
            check(read, "the game's menu font reads");
            if (!read)
                continue;
            const std::vector<std::uint8_t> cooked = cookFont(font, true);
            std::vector<std::uint32_t> aligned((cooked.size() + 3) / 4);
            std::memcpy(aligned.data(), cooked.data(), cooked.size());
            FontView view;
            const bool opens = view.open(reinterpret_cast<const std::uint8_t *>(aligned.data()), cooked.size());
            int edge = 0, letter = 0;
            for (int row = 0; opens && row < view.height(); ++row)
            {
                for (std::uint32_t bits = view.glyph('A')[row]; bits != 0; bits >>= 2)
                {
                    edge += (bits & 3) == 1;
                    letter += (bits & 3) == 3;
                }
            }
            std::printf("test_ui: %s: %d high, 'A' %d wide (%d of letter, %d of edge), \"LOADING\" %d wide\n", name,
                        view.height(), view.width('A'), letter, edge, textWidth(view, "LOADING"));
            check(opens && view.height() >= 12 && view.width('A') >= 6 && view.width('i') < view.width('W') &&
                      letter > 10 && edge > letter,
                  "... and cooks: proportional, a light letter in a dark edge");
        }
        {
            // The Hazard Course's writing, in the game's own faces: each
            // lesson in its console's, with the game's own lines, all on
            // the screen -- its key words the DS's or not.
            std::vector<std::uint32_t> aligned[5];
            FontView views[5];
            const char *names[4] = {"creditsfont", "FONT1", "FONT0", "CONCHARS"};
            bool read = true;
            for (int f = 0; f < 4; ++f)
            {
                std::vector<std::uint8_t> lump;
                QFont font;
                read = read && readWadLump(valve + (f == 0 || f == 3 ? "/gfx.wad" : "/fonts.wad"), names[f], lump, error) &&
                       parseQFont(lump, font, error);
                if (!read)
                    break;
                const std::vector<std::uint8_t> cooked = cookFont(font, f == 1 || f == 2, f != 3);
                aligned[f].resize((cooked.size() + 3) / 4);
                std::memcpy(aligned[f].data(), cooked.data(), cooked.size());
                views[f].open(reinterpret_cast<const std::uint8_t *>(aligned[f].data()), cooked.size());
            }
            std::uint8_t bits[96 * 8] = {};
            aligned[4].resize(kPlainFontWords);
            plainFont(bits, true, aligned[4].data());
            views[4].open(reinterpret_cast<const std::uint8_t *>(aligned[4].data()), aligned[4].size() * 4);
            const FontView *faces[5] = {&views[0], &views[1], &views[2], &views[3], &views[4]};
            std::vector<std::uint8_t> titleBytes;
            std::string why;
            read = read && readFile(valve + "/titles.txt", titleBytes, why);
            const TitlesBook book =
                parseTitles(toCp1252(std::string(titleBytes.begin(), titleBytes.end())));
            int lessons = 0, inConsole = 0, ownLines = 0, onScreen = 0, rewrittenFit = 0;
            ControlSettings classic;
            classic.scheme = kControlsClassic;
            ControlSettings buttons;
            buttons.scheme = kControlsButtons;
            for (const auto &[name, title] : book.titles)
            {
                if (!read || name.rfind("HZ", 0) != 0)
                    continue;
                ++lessons;
                const int y = title.y < 0 ? -1 : static_cast<int>(title.y * 256);
                // (As TopText has a lesson: in the console's face.)
                const TopBlock block = topLayout(faces, 5, 3, title.text.c_str(), -1, y);
                int whole = 0;
                for (std::size_t c = 0; c < title.text.size(); ++c)
                    whole += title.text[c] != '\n' && (c == 0 || title.text[c - 1] == '\n') ? 1 : 0;
                if (block.face != 3 || block.lineCount != whole)
                    std::printf("test_ui: %s: face %d, %d lines of %d\n", name.c_str(), block.face, block.lineCount, whole);
                inConsole += block.face == 3;
                ownLines += block.lineCount == whole;
                onScreen += block.top + block.lineCount * block.pitch <= 192;
                // Its keys the DS's, in either layout: still all of it, and
                // still in a game face.
                bool fits = true;
                for (const ControlSettings *set : {&classic, &buttons})
                {
                    char said[320];
                    topKeyWords(title.text.c_str(), *set, said, sizeof(said));
                    const TopBlock again = topLayout(faces, 5, 3, said, -1, y);
                    int kept = 0, all = 0;
                    for (int l = 0; l < again.lineCount; ++l)
                        for (int k = 0; k < again.lines[l].count; ++k)
                            kept += said[again.lines[l].start + k] != ' ' ? 1 : 0;
                    for (const char *c = said; *c != '\0'; ++c)
                        all += *c != '\n' && *c != ' ' ? 1 : 0;
                    fits = fits && kept == all &&
                           again.top + again.lineCount * again.pitch <= 192;
                    if (set == &classic && name == "HZMOVE")
                        std::printf("test_ui: HZMOVE, classic: \"%s\"\n", said);
                }
                rewrittenFit += fits;
            }
            std::printf("test_ui: %d Hazard lessons: %d in the console's face, %d with the game's lines, %d on the "
                        "screen, %d still whole with the DS's keys\n",
                        lessons, inConsole, ownLines, onScreen, rewrittenFit);
            if (read)
            {
                check(lessons >= 25 && inConsole == lessons && ownLines >= lessons - 1 && onScreen == lessons,
                      "every Hazard lesson fits the game's console face, all but the widest with its own lines, on "
                      "the screen");
                check(rewrittenFit == lessons, "... and with the DS's keys named, all of it still fits");
            }
            // Everything else the games write, Boot Camp's lessons and the
            // endings among it: in the game's faces, two slots' rows if it
            // must; the console's letters only for what they cannot hold.
            int others = 0, allShown = 0, inGameFace = 0, bootCamp = 0, bootCampGame = 0;
            for (const char *game : {"valve", "bshift", "gearbox"})
            {
                std::vector<std::uint8_t> bytes;
                if (!read || !readFile(valve + "/../" + game + "/titles.txt", bytes, why))
                    continue;
                const TitlesBook theirs = parseTitles(toCp1252(std::string(bytes.begin(), bytes.end())));
                for (const auto &[name, title] : theirs.titles)
                {
                    if (name.rfind("HZ", 0) == 0)
                        continue;
                    ++others;
                    const int y = title.y < 0 ? -1 : static_cast<int>(title.y * 256);
                    bool tall = false;
                    const FontView *placeFaces[5] = {faces[0], faces[1], faces[2], faces[3], faces[4]};
                    const TopBlock block = topPlace(placeFaces, title.text.c_str(), -1, y, tall);
                    TopBlock wrapped;
                    const int need = hldata::detail::topWrap(*faces[block.face], title.text.c_str(), 252, wrapped);
                    const bool shown = need == block.lineCount && block.top + block.lineCount * block.pitch <= 192;
                    allShown += shown;
                    inGameFace += block.face < 3;
                    if (name.rfind("BC", 0) == 0 && need > 0)
                    {
                        ++bootCamp;
                        bootCampGame += shown && block.face < 3;
                    }
                    if (!shown || block.face >= 3 || name.rfind("BC", 0) == 0)
                        std::printf("test_ui: %s %s: face %d, %d lines of %d, %d apart%s\n", game, name.c_str(),
                                    block.face, block.lineCount, need, block.pitch, tall ? ", both slots" : "");
                }
            }
            std::printf("test_ui: %d other titles: %d in the game's faces, %d all shown\n", others, inGameFace,
                        allShown);
            if (others > 0)
            {
                check(allShown >= others - 1,
                      "every other title the games write is shown whole, but the spectator's help (17 lines)");
                check(bootCamp == 0 || bootCampGame == bootCamp, "each of Boot Camp's lessons is all in the game's faces");
            }
        }
        {
            std::vector<std::uint8_t> lump;
            QFont font;
            check(readWadLump(valve + "/gfx.wad", "creditsfont", lump, error) && parseQFont(lump, font, error) &&
                      cookFont(font, false).size() > 1000,
                  "the game's title font reads, by a name in any case");
            check(!readWadLump(valve + "/gfx.wad", "NOSUCH", lump, error), "a lump that is not there is said not to be");
        }
        {
            std::vector<std::uint8_t> lump;
            IndexedImage picture;
            const bool read = readWadLump(valve + "/cached.wad", "LOADING", lump, error) && parseQPic(lump, picture, error);
            check(read && picture.width == 320 && picture.height == 200, "the game's loading picture reads");
            if (read)
            {
                const RgbaImage texture = loadingTexture(picture);
                bool below = true;
                for (int x = 0; x < 256; ++x)
                    below = below && texture.at(x, 200)[0] == 0 && texture.at(x, 200)[3] == 255;
                int lit = 0;
                for (int x = 0; x < 256; ++x)
                    lit += texture.at(x, 96)[0] + texture.at(x, 96)[1] > 40;
                check(texture.width == 256 && texture.height == 256 && below && lit > 100,
                      "... and becomes a texture: the picture in its top 192 rows, black under it");
            }
        }
        {
            // The weapons' pictures for the touch screen.
            SprFile sheet;
            const bool got = sheet.load(valve + "/sprites/320hud1.spr", error);
            check(got, "the game's sheet of weapon pictures reads");
            if (got)
            {
                const std::vector<std::uint8_t> cooked = weaponIcons(sheet);
                std::vector<std::uint32_t> aligned((cooked.size() + 3) / 4);
                std::memcpy(aligned.data(), cooked.data(), cooked.size());
                IconsView view;
                const bool opens = view.open(reinterpret_cast<const std::uint8_t *>(aligned.data()), cooked.size());
                bool drawn = opens, differ = true;
                int inks[kWeaponIcons] = {};
                for (int n = 0; opens && n < kWeaponIcons; ++n)
                {
                    int bright = 0;
                    for (int y = 0; y < view.height(); ++y)
                    {
                        for (int x = 0; x < view.width(); ++x)
                        {
                            inks[n] += view.level(n, x, y) != 0;
                            bright += view.level(n, x, y) == 3;
                        }
                    }
                    // (A picture: some of it, not all of it, and some of
                    // that as bright as it goes.)
                    drawn = drawn && inks[n] > 30 && inks[n] < view.width() * view.height() * 3 / 4 && bright > 3;
                    std::printf("test_ui: weapon %d's picture: %d of %d pixels\n", n + 1, inks[n],
                                view.width() * view.height());
                    for (int y = 0; y < view.height(); ++y)
                    {
                        char row[kIconMaxWidth + 1] = {};
                        for (int x = 0; x < view.width(); ++x)
                            row[x] = " .+#"[view.level(n, x, y)];
                        std::printf("  %s\n", row);
                    }
                }
                for (int n = 1; opens && n < kWeaponIcons; ++n)
                    differ = differ && std::memcmp(view.rows, view.rows + static_cast<std::size_t>(n) * view.height() *
                                                                                iconRowWords(view.width()),
                                                   static_cast<std::size_t>(view.height()) * iconRowWords(view.width()) * 4) != 0;
                check(opens && view.count() == kWeaponIcons && view.width() == kWeaponIconWidth &&
                          view.height() == kWeaponIconHeight && view.level(0, -1, 0) == 0 &&
                          view.level(kWeaponIcons, 0, 0) == 0,
                      "... and cooks to a picture for each weapon, of the size the slots are");
                check(drawn && differ, "each a picture, and no two the same");
                check(!view.open(reinterpret_cast<const std::uint8_t *>(aligned.data()), cooked.size() - 4),
                      "one cut short is refused");
            }
            SprFile hud, crosshairs;
            const bool read = hud.load(valve + "/sprites/320hud2.spr", error) &&
                              crosshairs.load(valve + "/sprites/crosshairs.spr", error);
            check(read, "the game's head-up display sprites read");
            if (read)
            {
                const RgbaImage atlas = hudAtlas(hud, crosshairs);
                auto solid = [&](UiRect r)
                {
                    int count = 0;
                    for (int y = r.y; y < r.y + r.h; ++y)
                    {
                        for (int x = r.x; x < r.x + r.w; ++x)
                            count += atlas.at(x, y)[3] > 64;
                    }
                    return count;
                };
                bool digits = true;
                for (int n = 0; n < 10; ++n)
                    digits = digits && solid(hudDigit(n)) > 20;
                // (A "1" is less ink than an "8".)
                check(atlas.width == kHudAtlasWidth && atlas.height == kHudAtlasHeight && digits &&
                          solid(hudDigit(1)) < solid(hudDigit(8)),
                      "its digits are in the atlas where the console looks for them");
                check(solid(kHudCross) > 40 && solid(kHudSuitFull) > solid(kHudSuitEmpty) && solid(kHudAmmo9mm) > 20 &&
                          solid(kHudAmmoBuck) > 20 && solid(kHudAmmo357) > 20 && solid(kHudAmmoGrenade) > 20 &&
                          solid(kHudAmmoAr) > 20 && solid(kHudCrosshair) > 4,
                      "... and the cross, the suit, each kind of ammunition, the crosshair");
            }
            SprFile hud7, hud8, hud9, pain;
            const bool read640 = hud7.load(valve + "/sprites/640hud7.spr", error) &&
                                 hud8.load(valve + "/sprites/640hud8.spr", error) &&
                                 hud9.load(valve + "/sprites/640hud9.spr", error) &&
                                 pain.load(valve + "/sprites/640_pain.spr", error) && read;
            check(read640, "the game's 640 head-up display sprites read");
            if (read640)
            {
                const RgbaImage atlas = hudAtlas640(hud7, hud8, hud9, pain, crosshairs);
                auto solid = [&](UiRect r)
                {
                    int count = 0;
                    for (int y = r.y; y < r.y + r.h; ++y)
                    {
                        for (int x = r.x; x < r.x + r.w; ++x)
                            count += atlas.at(x, y)[3] > 64;
                    }
                    return count;
                };
                // Nothing laid out over anything else, nor off the texture.
                std::vector<UiRect> all = {kHud640SuitFull,  kHud640SuitEmpty, kHud640Cross,    kHud640LampEmpty,
                                           kHud640LampFull,  kHud640LampBeam,  kHud640Crosshair, kHud640Solid};
                for (int n = 0; n < 10; ++n)
                    all.push_back(hud640Digit(n));
                for (int n = 0; n < kHudAmmo640Count; ++n)
                    all.push_back(hud640Ammo(n));
                for (int n = 0; n < kHudAmmoMoreCount; ++n)
                    all.push_back(hud640AmmoMore(n));
                for (int n = 0; n < 8; ++n)
                    all.push_back(hud640Hurt(n));
                for (const UiRect &r : kHud640Pain)
                    all.push_back(r);
                bool apart = true;
                for (std::size_t i = 0; i < all.size(); ++i)
                {
                    const UiRect &a = all[i];
                    apart = apart && a.x + a.w <= kHudAtlasWidth && a.y + a.h <= kHudAtlasHeight;
                    for (std::size_t j = i + 1; j < all.size(); ++j)
                    {
                        const UiRect &b = all[j];
                        apart = apart && (a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y);
                    }
                }
                check(apart, "the 640 set's pieces each have their own place in the atlas");
                bool digits = true;
                for (int n = 0; n < 10; ++n)
                    digits = digits && solid(hud640Digit(n)) > 10;
                check(digits && solid(hud640Digit(1)) < solid(hud640Digit(8)),
                      "its digits, 0.4 of the game's 20 by 24, are there");
                bool ammo = true, hurts = true, marks = true;
                for (int n = 0; n < kHudAmmo640Count; ++n)
                    ammo = ammo && solid(hud640Ammo(n)) > 8;
                for (int n = 0; n < 8; ++n)
                    hurts = hurts && solid(hud640Hurt(n)) > 40;
                for (const UiRect &r : kHud640Pain)
                    marks = marks && solid(r) > 40;
                check(ammo && hurts && marks && solid(kHud640Cross) > 20 &&
                          solid(kHud640SuitFull) > solid(kHud640SuitEmpty) && solid(kHud640LampFull) > 10 &&
                          solid(kHud640Crosshair) > 4 && solid(kHud640Solid) == 64,
                      "... and each kind of ammunition, of hurt, the marks of where from, the suit, the lamp, "
                      "the crosshair");
                bool blank = true;
                for (int n = 0; n < kHudAmmoMoreCount; ++n)
                    blank = blank && solid(hud640AmmoMore(n)) == 0;
                check(blank, "Half-Life's leaves Opposing Force's own kinds of ammunition out");
            }
            {
                // What the player takes: every one of Half-Life's weapons and
                // its three items, each in its own cell, against the right.
                std::map<std::string, SprFile> sheets;
                const auto sheetOf = [&](const std::string &name) -> const SprFile *
                {
                    std::string unread;
                    return sheets[name].load(valve + "/sprites/" + name + ".spr", unread) ? &sheets[name] : nullptr;
                };
                const auto script = [&](const std::string &name)
                {
                    std::vector<std::uint8_t> text;
                    std::string unread;
                    return readFile(valve + "/" + name, text, unread) ? parseHudScript(std::string(text.begin(), text.end()))
                                                                      : std::vector<HudPiece>();
                };
                std::vector<HudPiece> weapons(kWeaponCount);
                for (int w = 1; w < kWeaponFirstOpFor; ++w)
                {
                    const std::vector<HudPiece> its = script(kWeaponScripts[w]);
                    if (const HudPiece *piece = hudPiece(its, "weapon", 640))
                        weapons[static_cast<std::size_t>(w)] = *piece;
                }
                int made = 0;
                const RgbaImage pictures =
                    hudPickupPictures(kGameHalfLife, script("sprites/hud.txt"), weapons, sheetOf, made);
                check(made == 14 + 3 && pictures.width == kHudPickupsWidth &&
                          pictures.height == hudPickupsHeight(kGameHalfLife),
                      "each weapon's and item's picture for the list of what is taken");
                bool all = true;
                for (int w = 1; w < kWeaponFirstOpFor; ++w)
                {
                    const UiRect cell = hudPickupCell(hudPickupWeaponCell(kGameHalfLife, w));
                    int lit = 0, right = 0;
                    for (int y = 0; y < cell.h; ++y)
                    {
                        for (int x = 0; x < cell.w; ++x)
                        {
                            if (pictures.at(cell.x + x, cell.y + y)[3] > 64)
                                ++lit, right = std::max(right, x);
                        }
                    }
                    all = all && lit > 40 && right > cell.w / 2;
                }
                check(all, "... each of them there to be seen, at the right of its cell");
            }
            if (read)
            {
                // (The 320 set: Opposing Force's own kinds in a row of their
                // own, under the rest, and nothing there in Half-Life's.)
                const UiRect rest[] = {kHudCross,        kHudSuitFull,     kHudSuitEmpty, kHudAmmo9mm,     kHudAmmo357,
                                       kHudAmmoBuck,     kHudAmmoGrenade,  kHudAmmoAr,    kHudCrosshair,   kHudLampEmpty,
                                       kHudLampFull,     kHudLampBeam,     kHudAmmoBolt,  kHudAmmoSatchel, kHudAmmoTripmine,
                                       kHudAmmoSnark,    kHudAmmoRocket,   kHudAmmoUranium, kHudAmmoHornet};
                const RgbaImage atlas = hudAtlas(hud, crosshairs);
                bool apart = true, blank = true;
                for (int n = 0; n < kHudAmmoMoreCount; ++n)
                {
                    const UiRect a = hudAmmoMore(n);
                    apart = apart && a.x + a.w <= kHudAtlasWidth && a.y + a.h <= kHudAtlasHeight;
                    for (const UiRect &b : rest)
                        apart = apart && (a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y);
                    for (int y = a.y; y < a.y + a.h; ++y)
                    {
                        for (int x = a.x; x < a.x + a.w; ++x)
                            blank = blank && atlas.at(x, y)[3] == 0;
                    }
                }
                check(apart && blank, "the 320 set has room of its own for Opposing Force's kinds, empty in Half-Life's");
            }
            // Opposing Force's own kinds (spores, the shock rifle's charge),
            // from its sheets where its weapons' scripts say.
            const std::string gearbox = valve + "/../gearbox";
            SprFile of320, of7, of8, of9, ofPain;
            if (read && of320.load(gearbox + "/sprites/320hud2.spr", error) &&
                of7.load(gearbox + "/sprites/640hud7.spr", error) && of8.load(valve + "/sprites/640hud8.spr", error) &&
                of9.load(valve + "/sprites/640hud9.spr", error) && ofPain.load(valve + "/sprites/640_pain.spr", error))
            {
                const std::vector<HudAmmoPiece> more320 = {{&of320, 0, 86, 18}, {&of320, 18, 86, 18}};
                const std::vector<HudAmmoPiece> more640 = {{&of7, 200, 48, 24}, {&of7, 224, 48, 24}};
                const RgbaImage at320 = hudAtlas(of320, crosshairs, more320);
                const RgbaImage at640 = hudAtlas640(of7, of8, of9, ofPain, crosshairs, more640);
                auto ink = [](const RgbaImage &atlas, UiRect r)
                {
                    int count = 0;
                    for (int y = r.y; y < r.y + r.h; ++y)
                    {
                        for (int x = r.x; x < r.x + r.w; ++x)
                            count += atlas.at(x, y)[3] > 64;
                    }
                    return count;
                };
                bool drawn = true;
                for (int n = 0; n < kHudAmmoMoreCount; ++n)
                {
                    std::printf("test_ui: Opposing Force ammo %d: %d of 324 at 320, %d of 100 at 640\n", n,
                                ink(at320, hudAmmoMore(n)), ink(at640, hud640AmmoMore(n)));
                    drawn = drawn && ink(at320, hudAmmoMore(n)) > 20 && ink(at640, hud640AmmoMore(n)) > 8;
                }
                check(drawn, "Opposing Force's spores and shock charge are drawn in both sets");
            }
            else
                std::printf("test_ui: no gearbox folder beside the valve one: Opposing Force's ammunition not checked\n");
        }
    }

    /// The spray logos: each picture's brightness its four levels, in order,
    /// with its name; nothing the console cannot trust is opened.
    /// The game's title: its pieces side by side, and a piece marked to
    /// go below on a row of its own under them (Opposing Force's HALF-LIFE
    /// over its OPPOSING FORCE), kTitleHeight a row.
    void testTitleRows()
    {
        RgbaImage sheet;
        sheet.width = 64;
        sheet.height = 32;
        sheet.rgba.assign(64 * 32 * 4, 0);
        // A solid square in each quarter's top left: the pieces' marks.
        for (int q = 0; q < 4; ++q)
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x)
                    sheet.at((q & 1) * 32 + x, (q >> 1) * 16 + y)[3] = 255;
        const std::vector<std::uint8_t> one =
            titlePicture({TitlePiece{&sheet, 0, 0, 32, 16}, TitlePiece{&sheet, 32, 0, 32, 16}}, 1);
        TitlePiece under{&sheet, 0, 16, 32, 16};
        under.below = true;
        const std::vector<std::uint8_t> two =
            titlePicture({TitlePiece{&sheet, 0, 0, 32, 16}, TitlePiece{&sheet, 32, 0, 32, 16}, under,
                          TitlePiece{&sheet, 32, 16, 32, 16}},
                         1);
        std::vector<std::uint32_t> a((one.size() + 3) / 4), b((two.size() + 3) / 4);
        std::memcpy(a.data(), one.data(), one.size());
        std::memcpy(b.data(), two.data(), two.size());
        IconsView first, second;
        const bool opened = first.open(reinterpret_cast<const std::uint8_t *>(a.data()), one.size(), 255) &&
                            second.open(reinterpret_cast<const std::uint8_t *>(b.data()), two.size(), 255, 2 * kTitleHeight);
        check(opened && first.height() == kTitleHeight && second.height() == 2 * kTitleHeight &&
                  first.width() == kTitleWidth && second.width() == kTitleWidth,
              "a title of one row is kTitleHeight high; one with a row below, twice that");
        check(opened && first.level(0, 0, 0) == 3 && first.level(0, 32, 0) == 3 && first.level(0, 4, 0) == 0 &&
                  second.level(0, 0, 0) == 3 && second.level(0, 32, 0) == 3 && second.level(0, 0, kTitleHeight) == 3 &&
                  second.level(0, 32, kTitleHeight) == 3 && second.level(0, 0, kTitleHeight + 4) == 0,
              "... each piece where it goes: side by side on its row, the row below from the left again");
    }

    void testLogos()
    {
        std::vector<NamedPicture> pictures(3);
        for (int n = 0; n < 3; ++n)
        {
            RgbaImage &p = pictures[static_cast<std::size_t>(n)].picture;
            p.width = n == 2 ? 50 : 64; // (one of the player's own, of its own size)
            p.height = 64;
            p.rgba.assign(static_cast<std::size_t>(p.width) * p.height * 4, 0);
            for (int y = 0; y < p.height; ++y)
            {
                for (int x = 0; x < p.width; ++x)
                {
                    // 0: its left half white; 1: grey all over; 2: black.
                    const std::uint8_t v = n == 0 ? (x < p.width / 2 ? 255 : 0) : (n == 1 ? 120 : 0);
                    std::uint8_t *c = p.at(x, y);
                    c[0] = c[1] = c[2] = v;
                    c[3] = 255;
                }
            }
        }
        pictures[0].name = "lambda";
        pictures[1].name = "a_name_far_too_long_for_it";
        pictures[2].name = "black";
        const std::vector<std::uint8_t> cooked = logoAtlas(pictures);
        std::vector<std::uint32_t> aligned((cooked.size() + 3) / 4);
        std::memcpy(aligned.data(), cooked.data(), cooked.size());
        const auto *bytes = reinterpret_cast<const std::uint8_t *>(aligned.data());
        LogosView view;
        check(view.open(bytes, cooked.size()) && view.count() == 3 && view.icons.width() == kLogoSize,
              "the spray logos open, three of them, each the logos' size");
        check(view.level(0, 0, 5) == 3 && view.level(0, kLogoSize - 1, 5) == 0 && view.level(1, 10, 10) == 2 &&
                  view.level(2, 10, 10) == 0,
              "... each as bright as its picture was: white solid, grey half, black nothing");
        check(std::strcmp(view.name(0), "lambda") == 0 && std::strlen(view.name(1)) == kLogoNameBytes - 1 &&
                  std::strcmp(view.name(3), "") == 0,
              "... named, a long name cut to fit with its end, and one there is not none");
        check(!view.open(bytes, cooked.size() - 1), "a logos file short of its names is not opened");
        std::vector<std::uint32_t> spoilt = aligned;
        auto *b = reinterpret_cast<std::uint8_t *>(spoilt.data());
        std::memset(b + cooked.size() - kLogoNameBytes, 'x', kLogoNameBytes);
        check(!view.open(b, cooked.size()) && view.count() == 0, "nor one with a name that never ends");
        IconsView icons;
        check(!icons.open(bytes, cooked.size()), "nor is it taken for the HUD's icons, which are smaller");
    }

    /// Night vision's toon table: green that never falls as the light
    /// rises, from kNightGainDark in the dark to whole; red and blue equal,
    /// half of it (a pale green). Its light near by (the fog): most at the
    /// eye, never rising with distance, none from the light's reach on. A
    /// glow: its brightness in that green.
    void testNightVision()
    {
        constexpr hldata::NightGainTable table;
        bool rising = true, pale = true;
        int last = 0;
        for (int i = 0; i < 32; ++i)
        {
            const int r = table.entry[i] & 31, g = (table.entry[i] >> 5) & 31, b = (table.entry[i] >> 10) & 31;
            rising = rising && g >= last;
            pale = pale && r == b && r == g / 2;
            last = g;
        }
        check(rising && (table.entry[0] >> 5 & 31) == hldata::kNightGainDark && (table.entry[31] >> 5 & 31) == 31,
              "night vision's green rises with the light, from its dark gain to whole");
        check(pale, "... with half as much red and blue: a pale green");
        std::uint8_t fog[32];
        hldata::nightFogTable(512, fog);
        bool falls = fog[0] > 0 && fog[0] <= hldata::kNightLiftMost;
        for (int i = 1; i < 32; ++i)
            falls = falls && fog[i] <= fog[i - 1] && (512 * (i + 1) / 32 < hldata::kNightReach || fog[i] == 0);
        check(falls, "its light near by is most at the eye and none past the game's light's reach");
        check(hldata::nightGlow(31 | 4 << 5 | 2 << 10) == (15 | 31 << 5 | 15 << 10) && hldata::nightGlow(0) == 0,
              "a glow keeps its brightness, in green");
    }

    /// A slider slid: heard once where it rests, not at each step; let go
    /// before it rests, heard then; let go where it was heard, not again.
    void testSettle()
    {
        UiSettle s;
        std::uint32_t blank = 100;
        s.start(40, blank);
        int heard = 0;
        // Swept from 40 to 80, a step a blank: nothing on the way.
        for (int v = 41; v <= 80; ++v)
            heard += s.step(v, ++blank) ? 1 : 0;
        check(heard == 0, "a slider swept across is not heard at each step");
        for (std::uint32_t n = 0; n < kUiSettle + 2; ++n)
            heard += s.step(80, ++blank) ? 1 : 0;
        check(heard == 1 && !s.lift(), "... heard once where it rests, and not again when let go");
        for (int v = 79; v >= 60; --v)
            s.step(v, ++blank);
        check(s.lift() && !s.lift(), "let go while still moving: heard once, then");
        s.start(10, ++blank);
        check(!s.step(10, blank + 50) && !s.lift(), "touched and let go where it was: nothing more");
    }
} // namespace

namespace
{
    /// A HUD script's rows: words between spaces or tabs, the 25th
    /// anniversary's 2560 rows beside the rest, its count not trusted.
    void testHudScript()
    {
        const std::vector<hlds::HudPiece> pieces = hlds::parseHudScript(
            "8\r\nweapon\t\t\t2560 2560/weapon_crowbar_weapon\t0\t0\t510\t135\r\n"
            "weapon          320 320hudof01 80   80   80  20\n"
            "ammo\t\t\t640 640hud7\t144\t72\t24\t24\n"
            "half a row 320\n");
        const hlds::HudPiece *small = hlds::hudPiece(pieces, "weapon", 320);
        const hlds::HudPiece *big = hlds::hudPiece(pieces, "weapon", 2560);
        check(pieces.size() == 3 && small != nullptr && small->sprite == "320hudof01" && small->x == 80 &&
                  small->y == 80 && small->w == 80 && small->h == 20 && big != nullptr && big->w == 510 &&
                  hlds::hudPiece(pieces, "ammo", 640) != nullptr && hlds::hudPiece(pieces, "ammo", 320) == nullptr,
              "a HUD script's rows read, tabs or spaces, each by its name and screen width");
    }

    /// The weapons' scripts, of the game's own folder: Half-Life's put its
    /// pictures exactly where the cook always took them from; Opposing
    /// Force's (beside it) have one for each of its weapons.
    /// They Hunger's pistol and AP9: their scripts start each picture at
    /// x 175 of a sheet with a lit strip down it at 170 to 175. That edge is
    /// not the picture: each comes out as tall as the icon allows, as Half-
    /// Life's do, not squeezed small beside it.
    void testHungerWeaponIcons(const std::string &dir)
    {
        const std::vector<std::filesystem::path> paks = gamePaks(dir + "/../Hunger");
        if (paks.empty())
        {
            std::printf("test_ui: no Hunger beside the game, They Hunger's weapon pictures were not looked at\n");
            return;
        }
        auto readPak = [&](const std::string &path, std::vector<std::uint8_t> &bytes)
        {
            std::string error;
            for (const std::filesystem::path &at : paks)
            {
                PakFile pak;
                if (!pak.open(at, error))
                    continue;
                for (const PakEntry &entry : pak.entries())
                {
                    std::string name = entry.name;
                    for (char &ch : name)
                        ch = ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch;
                    if (name == path && pak.read(entry, bytes, error))
                        return true;
                }
            }
            return false;
        };
        const char *const scripts[] = {"sprites/weapon_9mmhandgun.txt", "sprites/weapon_th_ap9.txt"};
        std::map<std::string, RgbaImage> sheets;
        std::vector<IconSource> sources;
        for (const char *script : scripts)
        {
            std::vector<std::uint8_t> text, bytes;
            if (!readPak(script, text))
                continue;
            const auto pieces = parseHudScript(std::string(text.begin(), text.end()));
            const HudPiece *piece = hudPiece(pieces, "weapon", 320);
            SprFile spr;
            std::string why;
            if (piece == nullptr || !readPak("sprites/" + piece->sprite + ".spr", bytes) || !spr.parse(bytes, why) ||
                spr.frames.empty())
                continue;
            sheets[piece->sprite] = spriteFrameImage(spr, 0, false);
            sources.push_back(IconSource{&sheets[piece->sprite], piece->x, piece->y});
        }
        check(sources.size() == 2, "They Hunger's pistol and AP9 scripts and sheets are read from its paks");
        const std::vector<std::uint8_t> cooked = weaponIcons(sources);
        std::vector<std::uint32_t> aligned((cooked.size() + 3) / 4);
        std::memcpy(aligned.data(), cooked.data(), cooked.size());
        IconsView view;
        bool tall = view.open(reinterpret_cast<const std::uint8_t *>(aligned.data()), cooked.size()) &&
                    view.count() == static_cast<int>(sources.size());
        for (int n = 0; tall && n < view.count(); ++n)
        {
            int top = view.height(), bottom = -1;
            for (int y = 0; y < view.height(); ++y)
                for (int x = 0; x < view.width(); ++x)
                    if (view.level(n, x, y) != 0)
                        top = std::min(top, y), bottom = std::max(bottom, y);
            std::printf("test_ui: They Hunger's weapon picture %d is %d rows tall of %d\n", n, bottom - top + 1,
                        view.height());
            tall = bottom - top + 1 >= view.height() - 3;
        }
        check(tall, "They Hunger's pistol and AP9 pictures are as tall as the icon, the sheet's lit strip left out");
    }

    /// A TGA of 8-bit indices into a colour map, run-length packed (type 9:
    /// They Hunger's game.tga) or not (type 1), read as its colours; and as
    /// the touch screen's emblem, how bright it is becoming how solid.
    void testMappedTga(const std::string &dir)
    {
        // 3 by 2, from the bottom row up: a map of 3 (24-bit, blue first)
        // whose first index is 1; the bottom row black, black, red; the top
        // white, then an index the map has not (nothing).
        auto tga = [](int type)
        {
            std::vector<std::uint8_t> b = {0, 1, static_cast<std::uint8_t>(type), 1, 0, 3, 0, 24, 0, 0, 0, 0,
                                           3, 0, 2,  0, 8, 0};
            const std::uint8_t map[] = {0, 0, 0, 0, 0, 255, 255, 255, 255};
            b.insert(b.end(), std::begin(map), std::end(map));
            if (type == 9)
                b.insert(b.end(), {0x81, 1, 0x00, 2, 0x81, 3, 0x00, 9});
            else
                b.insert(b.end(), {1, 1, 2, 3, 3, 9});
            return b;
        };
        for (const int type : {1, 9})
        {
            RgbaImage image;
            std::string why;
            const bool read = readTga(tga(type), image, why);
            const auto rgba = [&](int x, int y) {
                const std::uint8_t *p = image.at(x, y);
                return static_cast<std::uint32_t>(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3];
            };
            check(read && image.width == 3 && image.height == 2 && rgba(0, 1) == 0x000000FFu &&
                      rgba(2, 1) == 0xFF0000FFu && rgba(0, 0) == 0xFFFFFFFFu && rgba(2, 0) == 0,
                  type == 9 ? "a run-length TGA of a colour map's indices is read as its colours"
                            : "a TGA of a colour map's indices is read as its colours");
        }
        std::vector<std::uint8_t> bytes;
        std::string why;
        RgbaImage picture;
        if (!readFile(dir + "/../Hunger/game.tga", bytes, why))
        {
            std::printf("test_ui: no Hunger beside the game, its game.tga was not read\n");
            return;
        }
        check(readTga(bytes, picture, why) && picture.width == 64 && picture.height == 64,
              "They Hunger's game.tga is read: 64 by 64");
        const std::vector<std::uint8_t> cooked = emblemPicture(picture);
        std::vector<std::uint32_t> aligned((cooked.size() + 3) / 4);
        std::memcpy(aligned.data(), cooked.data(), cooked.size());
        IconsView view;
        int inks = 0;
        if (view.open(reinterpret_cast<const std::uint8_t *>(aligned.data()), cooked.size(), kEmblemSize, kEmblemSize))
            for (int y = 0; y < view.height(); ++y)
                for (int x = 0; x < view.width(); ++x)
                    inks += view.level(0, x, y) != 0;
        std::printf("test_ui: They Hunger's emblem, %d of %d pixels drawn\n", inks, kEmblemSize * kEmblemSize);
        check(view.count() == 1 && view.width() == kEmblemSize && inks > 400 && inks < kEmblemSize * kEmblemSize / 2,
              "... made the touch screen's emblem: its letters drawn, the black round them not");
    }

    void testWeaponScripts(const std::string &dir)
    {
        auto sources = [](const std::string &game, const std::string &base, int weapons,
                          std::map<std::string, RgbaImage> &sheets)
        {
            std::vector<IconSource> out(static_cast<std::size_t>(weapons));
            for (int w = 1; w <= weapons; ++w)
            {
                std::vector<std::uint8_t> text;
                std::string why;
                const std::string name = hlds::kWeaponScripts[w];
                if (!readFile(game + "/" + name, text, why) && !readFile(base + "/" + name, text, why))
                    continue;
                const auto pieces = hlds::parseHudScript(std::string(text.begin(), text.end()));
                const hlds::HudPiece *piece = hlds::hudPiece(pieces, "weapon", 320);
                if (piece == nullptr)
                    continue;
                if (sheets.count(piece->sprite) == 0)
                {
                    SprFile spr;
                    const bool own = spr.load(game + "/sprites/" + piece->sprite + ".spr", why) ||
                                     spr.load(base + "/sprites/" + piece->sprite + ".spr", why);
                    sheets[piece->sprite] = own && !spr.frames.empty() ? spriteFrameImage(spr, 0, false) : RgbaImage();
                }
                out[static_cast<std::size_t>(w - 1)] = IconSource{&sheets[piece->sprite], piece->x, piece->y};
            }
            return out;
        };
        {
            std::map<std::string, RgbaImage> sheets;
            SprFile sheet;
            std::string why;
            const bool got = sheet.load(dir + "/sprites/320hud1.spr", why);
            check(got && weaponIcons(sources(dir, dir, kWeaponIcons, sheets)) == weaponIcons(sheet),
                  "Half-Life's weapon scripts give the very pictures the cook always made");
        }
        const std::string gearbox = dir + "/../gearbox";
        std::vector<std::uint8_t> probe;
        std::string why;
        if (!readFile(gearbox + "/liblist.gam", probe, why))
        {
            std::printf("test_ui: no gearbox beside the game, Opposing Force's weapon pictures were not made\n");
            return;
        }
        std::map<std::string, RgbaImage> sheets;
        // (Made as narrow as its seven slots need: inside a slot's edge.)
        const int wide = touchLayout(false, false, false, false, false, kTouchSlotsMost).slot[0].w - 6;
        const std::vector<std::uint8_t> cooked = weaponIcons(sources(gearbox, dir, kWeaponFirstHunger - 1, sheets), wide);
        std::vector<std::uint32_t> aligned((cooked.size() + 3) / 4);
        std::memcpy(aligned.data(), cooked.data(), cooked.size());
        IconsView view;
        bool drawn = view.open(reinterpret_cast<const std::uint8_t *>(aligned.data()), cooked.size()) &&
                     view.count() == kWeaponFirstHunger - 1 && view.width() == wide && wide < kWeaponIconWidth;
        for (int n = 0; drawn && n < view.count(); ++n)
        {
            int inks = 0;
            for (int y = 0; y < view.height(); ++y)
                for (int x = 0; x < view.width(); ++x)
                    inks += view.level(n, x, y) != 0;
            drawn = inks > 30;
            if (!drawn)
                std::printf("test_ui: Opposing Force's weapon %d has no picture\n", n + 1);
        }
        check(drawn, "Opposing Force's weapon scripts give a picture for each of its 24 weapons, each inside a slot of its seven");
    }
} // namespace

namespace
{
    /// Capture the Flag's pictures for the display: from Opposing Force's
    /// own sheets where its hud.txt has them, each piece drawn, none over
    /// another; and the widest row of them (two figures each team) between
    /// the armour and the ammunition.
    void testCtfPictures(const std::string &dir)
    {
        const UiRect pieces[] = {hudCtfFlag(kHudCtfFlagHome),  hudCtfFlag(kHudCtfFlagTaken),
                                 hudCtfFlag(kHudCtfFlagDropped), hudCtfFlag(kHudCtfFlagMine),
                                 hudCtfBadge(kCtfBlackMesa),   hudCtfBadge(kCtfOpposingForce),
                                 hudCtfPowerup(kPowerupRegeneration), hudCtfPowerup(kPowerupPortableHev),
                                 hudCtfPowerup(kPowerupLongJump), hudCtfPowerup(kPowerupBackpack),
                                 hudCtfPowerup(kPowerupAccelerator)};
        bool apart = true;
        for (const UiRect &a : pieces)
        {
            apart = apart && a.x + a.w <= kHudCtfWidth && a.y + a.h <= kHudCtfHeight;
            for (const UiRect &b : pieces)
                apart = apart && (&a == &b || a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y);
        }
        check(apart, "Capture the Flag's pictures: each in the texture, none over another");
        const int team = hudCtfBadge(1).w + 1 + hudCtfFlag(0).w + 2 + 2 * kHud640DigitWidth;
        const int from = hudDs(kHud640ArmorX) + 3 * kHud640DigitWidth + 1;
        check(from + 2 * team + 3 <= hudDs(kHud640ClipX), "... their widest row between the armour and the ammunition");
        const std::string gearbox = dir + "/../gearbox";
        std::vector<std::uint8_t> text;
        std::string why;
        if (!readFile(gearbox + "/sprites/hud.txt", text, why))
        {
            std::printf("test_ui: no gearbox beside the game, Capture the Flag's pictures were not made\n");
            return;
        }
        std::map<std::string, SprFile> sheets;
        const auto sheetOf = [&](const std::string &name) -> const SprFile *
        {
            std::string error;
            SprFile &sheet = sheets[name];
            return sheet.load(gearbox + "/sprites/" + name + ".spr", error) ? &sheet : nullptr;
        };
        RgbaImage cooked;
        const bool made = hudCtfPictures(parseHudScript(std::string(text.begin(), text.end())), sheetOf, cooked);
        bool drawn = made && cooked.width == kHudCtfWidth && cooked.height == kHudCtfHeight;
        for (const UiRect &r : pieces)
        {
            int ink = 0;
            for (int y = r.y; drawn && y < r.y + r.h; ++y)
            {
                for (int x = r.x; x < r.x + r.w; ++x)
                    ink += cooked.at(x, y)[3] > 64;
            }
            drawn = drawn && ink * 5 > r.w * r.h;
        }
        check(drawn, "... made from Opposing Force's own, each piece drawn");
        const std::vector<HudPiece> none;
        RgbaImage nothing;
        check(!hudCtfPictures(none, sheetOf, nothing), "... and none made from a hud.txt without them");
    }

    /// The animated title (HlUi.hpp, kLogoFile): each picture packed on its
    /// own, where the table says, beginning on a word, saying the size of a
    /// picture (what the console checks before the BIOS unpacks it), and
    /// coming back to its brightness: a dark left half, a light right half,
    /// lighter in each picture after.
    void testLogoFile()
    {
        std::vector<RgbaImage> frames(3);
        for (std::size_t n = 0; n < frames.size(); ++n)
        {
            RgbaImage &frame = frames[n];
            frame.width = kLogoWidth;
            frame.height = kLogoHeight;
            frame.rgba.assign(static_cast<std::size_t>(kLogoWidth) * kLogoHeight * 4, 255);
            for (int y = 0; y < kLogoHeight; ++y)
                for (int x = 0; x < kLogoWidth / 2; ++x)
                    frame.at(x, y)[0] = frame.at(x, y)[1] = frame.at(x, y)[2] = static_cast<std::uint8_t>(n * 32);
        }
        const std::vector<std::uint8_t> file = logoFile(frames, 41667);
        LogoHeader header{};
        std::memcpy(&header, file.data(), sizeof(header));
        check(header.version == kLogoVersion && header.frames == 3 && header.frameMicros == 41667,
              "the title says its pictures and how long each lasts");
        auto word = [&](std::size_t at)
        {
            std::uint32_t value = 0;
            std::memcpy(&value, file.data() + at, 4);
            return value;
        };
        bool whole = word(sizeof(header) + 3 * 4) == file.size(), aligned = true, sized = true, back = true;
        for (int n = 0; n < 3; ++n)
        {
            const std::uint32_t from = word(sizeof(header) + n * 4), to = word(sizeof(header) + (n + 1) * 4);
            aligned = aligned && (from & 3) == 0 && to > from;
            sized = sized && word(from) == (0x10u | static_cast<std::uint32_t>(kLogoWidth * kLogoHeight) << 8);
            std::vector<std::uint8_t> picture;
            std::string why;
            const auto dark = static_cast<std::uint8_t>((n * 32 >> 5) << 5 | (n * 32 >> 3));
            back = back && lz77Decompress(file.data() + from, to - from, picture, why) &&
                   picture.size() == static_cast<std::size_t>(kLogoWidth) * kLogoHeight && picture[0] == dark &&
                   picture[kLogoWidth / 2 - 1] == dark && picture[kLogoWidth / 2] == 0xFF &&
                   picture.back() == 0xFF;
        }
        std::printf("test_ui: a title of 3 pictures: %zu bytes\n", file.size());
        check(whole && aligned, "each picture is where the table says, on a word, the last ending the file");
        check(sized, "each says the size of a picture");
        check(back, "each comes back to its own picture");
    }
} // namespace

int main()
{
    testSettle();
    testFont();
    testCanvas();
    testPlain();
    testTopLayout();
    testSettings();
    testSettingsFromV021();
    testGraphics();
    testYield();
    testLayout();
    testLamp();
    testLampPatch();
    testLampGrid();
    testLampGridRandom();
    testLampPull();
    testLampStream();
    testLampCheck();
    testLogos();
    testTitleRows();
    testLogoFile();
    testNightVision();
    testHudScript();
    const char *dir = std::getenv("HLDS_VALVE_DIR");
    if (dir != nullptr && dir[0] != '\0')
    {
        testGame(dir);
        testWeaponScripts(dir);
        testHungerWeaponIcons(dir);
        testMappedTga(dir);
        testCtfPictures(dir);
    }
    else
        std::printf("test_ui: HLDS_VALVE_DIR not set, the game's own were not read\n");
    if (g_failures == 0)
        std::printf("test_ui: ok\n");
    return g_failures == 0 ? 0 : 1;
}
