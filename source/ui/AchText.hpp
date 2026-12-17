#pragma once
// The words of the active game's achievements (HlAchievements.hpp: achSet):
// each game's own groups of text/ui/, its names, what each asks, and the
// sheet's chapters. In a ROM only its own game's are linked.

#include "HlAchievements.hpp"
#include "HlGameBuild.hpp"
#include "ui/UiText.hpp"

namespace hlrt::ui::ach
{
#if HLDS_WITH(HALFLIFE)
    static_assert(txt::ach_names::kCount == hldata::kAchievementCount, "a name an achievement");
    static_assert(txt::ach_texts::kCount == hldata::kAchievementCount, "a text an achievement");
    static_assert(txt::ach_chapters::kCount == hldata::kAchChapterCount, "a name a chapter");
    static_assert(txt::ach_chapters::line(hldata::kAchChapterCount - 1).at == txt::ach_chapters::General.at,
                  "the general ones last, as kAchChapterStart has them");
#endif
#if HLDS_WITH(SHIFT)
    static_assert(txt::ach_bs_names::kCount == hldata::kAchShiftCount, "a name an achievement");
    static_assert(txt::ach_bs_texts::kCount == hldata::kAchShiftCount, "a text an achievement");
    static_assert(txt::ach_bs_chapters::kCount == hldata::kAchShiftChapterCount, "a name a chapter");
    static_assert(txt::ach_bs_chapters::line(hldata::kAchShiftChapterCount - 1).at == txt::ach_bs_chapters::General.at,
                  "the general ones last, as kAchShiftChapterStart has them");
#endif
#if HLDS_WITH(OPFOR)
    static_assert(txt::ach_of_names::kCount == hldata::kAchOpforCount, "a name an achievement");
    static_assert(txt::ach_of_texts::kCount == hldata::kAchOpforCount, "a text an achievement");
    static_assert(txt::ach_of_chapters::kCount == hldata::kAchOpforChapterCount, "a name a chapter");
    static_assert(txt::ach_of_chapters::line(hldata::kAchOpforChapterCount - 1).at == txt::ach_of_chapters::General.at,
                  "the general ones last, as kAchOpforChapterStart has them");
#endif

    /// Achievement `id`'s name.
    inline TextRef name(int id)
    {
        const unsigned n = static_cast<unsigned>(id);
#if HLDS_WITH(SHIFT)
        if (hldata::activeGame == hldata::kGameBlueShift)
            return txt::ach_bs_names::line(n);
#endif
#if HLDS_WITH(OPFOR)
        if (hldata::activeGame == hldata::kGameOpFor)
            return txt::ach_of_names::line(n);
#endif
#if HLDS_WITH(HALFLIFE)
        return txt::ach_names::line(n);
#elif HLDS_WITH(SHIFT)
        return txt::ach_bs_names::line(n);
#else
        return txt::ach_of_names::line(n);
#endif
    }

    /// What achievement `id` asks.
    inline TextRef text(int id)
    {
        const unsigned n = static_cast<unsigned>(id);
#if HLDS_WITH(SHIFT)
        if (hldata::activeGame == hldata::kGameBlueShift)
            return txt::ach_bs_texts::line(n);
#endif
#if HLDS_WITH(OPFOR)
        if (hldata::activeGame == hldata::kGameOpFor)
            return txt::ach_of_texts::line(n);
#endif
#if HLDS_WITH(HALFLIFE)
        return txt::ach_texts::line(n);
#elif HLDS_WITH(SHIFT)
        return txt::ach_bs_texts::line(n);
#else
        return txt::ach_of_texts::line(n);
#endif
    }

    /// The sheet's chapter `chapter`'s name.
    inline TextRef chapter(int chapter)
    {
        const unsigned n = static_cast<unsigned>(chapter);
#if HLDS_WITH(SHIFT)
        if (hldata::activeGame == hldata::kGameBlueShift)
            return txt::ach_bs_chapters::line(n);
#endif
#if HLDS_WITH(OPFOR)
        if (hldata::activeGame == hldata::kGameOpFor)
            return txt::ach_of_chapters::line(n);
#endif
#if HLDS_WITH(HALFLIFE)
        return txt::ach_chapters::line(n);
#elif HLDS_WITH(SHIFT)
        return txt::ach_bs_chapters::line(n);
#else
        return txt::ach_of_chapters::line(n);
#endif
    }
} // namespace hlrt::ui::ach
