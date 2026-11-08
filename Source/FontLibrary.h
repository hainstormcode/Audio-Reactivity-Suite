#pragma once

#include <juce_graphics/juce_graphics.h>
#include <array>
#include <cstdint>
#include <iterator>
#include "LyricFontsData.h"

// Every typeface a look can use, numbered as the Typeface control
// (font_choice) stores them:
//   0-5   the system's (Default Sans, Courier, Typewriter, Monaco, Impact, Georgia)
//   6     the project's custom font file
//   7...  the fonts bundled in the products (Resources/Fonts, compiled in by
//         juce_add_binary_data in CMakeLists.txt). Each is under the SIL Open
//         Font License or Apache-2.0 and listed in THIRD_PARTY_NOTICES.md.
// Projects and looks save these numbers: add new fonts at the end of
// `bundledFonts`, and never reorder or remove one.
namespace FontLibrary
{
constexpr int systemCount = 6;
constexpr int customChoice = 6;
constexpr int firstBundled = 7;

struct BundledFont
{
    const char* name; // As the Typeface menu shows it.
    const char* file; // In Resources/Fonts.
};

inline constexpr BundledFont bundledFonts[] {
    { "Abril Fatface", "AbrilFatface-Regular.ttf" },
    { "Alfa Slab One", "AlfaSlabOne-Regular.ttf" },
    { "Anton", "Anton-Regular.ttf" },
    { "Archivo Black", "ArchivoBlack-Regular.ttf" },
    { "Audiowide", "Audiowide-Regular.ttf" },
    { "Bangers", "Bangers-Regular.ttf" },
    { "Bebas Neue", "BebasNeue-Regular.ttf" },
    { "Black Ops One", "BlackOpsOne-Regular.ttf" },
    { "Bungee", "Bungee-Regular.ttf" },
    { "Bungee Shade", "BungeeShade-Regular.ttf" },
    { "Calligraffitti", "Calligraffitti-Regular.ttf" },
    { "Cinzel Decorative", "CinzelDecorative-Regular.ttf" },
    { "Courier Prime", "CourierPrime-Regular.ttf" },
    { "Creepster", "Creepster-Regular.ttf" },
    { "DM Serif Display", "DMSerifDisplay-Regular.ttf" },
    { "Faster One", "FasterOne-Regular.ttf" },
    { "Gloria Hallelujah", "GloriaHallelujah.ttf" },
    { "Homemade Apple", "HomemadeApple-Regular.ttf" },
    { "Lilita One", "LilitaOne-Regular.ttf" },
    { "Lobster", "Lobster-Regular.ttf" },
    { "Luckiest Guy", "LuckiestGuy-Regular.ttf" },
    { "Monoton", "Monoton-Regular.ttf" },
    { "Nosifer", "Nosifer-Regular.ttf" },
    { "Pacifico", "Pacifico-Regular.ttf" },
    { "Permanent Marker", "PermanentMarker-Regular.ttf" },
    { "Press Start 2P", "PressStart2P-Regular.ttf" },
    { "Righteous", "Righteous-Regular.ttf" },
    { "Rock Salt", "RockSalt-Regular.ttf" },
    { "Rubik Mono One", "RubikMonoOne-Regular.ttf" },
    { "Rye", "Rye-Regular.ttf" },
    { "Satisfy", "Satisfy-Regular.ttf" },
    { "Shrikhand", "Shrikhand-Regular.ttf" },
    { "Sigmar One", "SigmarOne-Regular.ttf" },
    { "Silkscreen", "Silkscreen-Regular.ttf" },
    { "Space Mono", "SpaceMono-Regular.ttf" },
    { "Special Elite", "SpecialElite-Regular.ttf" },
    { "Staatliches", "Staatliches-Regular.ttf" },
    { "Ultra", "Ultra-Regular.ttf" },
    { "UnifrakturMaguntia", "UnifrakturMaguntia-Book.ttf" },
    { "VT323", "VT323-Regular.ttf" },
    { "Yellowtail", "Yellowtail-Regular.ttf" },
};

constexpr int bundledCount = (int)std::size(bundledFonts);
constexpr int choiceCount = firstBundled + bundledCount;
constexpr int lastChoice = choiceCount - 1;

inline constexpr const char* systemMenuNames[systemCount] {
    "Default Sans", "Courier", "Typewriter", "Monaco", "Impact", "Georgia"
};

constexpr int clampChoice(int choice) { return choice < 0 ? 0 : choice > lastChoice ? lastChoice : choice; }
constexpr bool isBundled(int choice) { return choice >= firstBundled && choice <= lastChoice; }

// The Typeface menu's name for a choice.
inline juce::String menuName(int choice)
{
    choice = clampChoice(choice);
    if (choice < systemCount) return systemMenuNames[choice];
    if (choice == customChoice) return "Custom font";
    return bundledFonts[choice - firstBundled].name;
}

// A bundled font's typeface (nullptr for any other choice, or if its data
// could not be read). All of them are read from the compiled-in data the
// first time any is asked for, once, on whichever thread asks first.
inline juce::Typeface::Ptr bundledTypeface(int choice)
{
    if (!isBundled(choice)) return nullptr;
    struct Loaded
    {
        std::array<juce::Typeface::Ptr, (size_t)bundledCount> typefaces;
        Loaded()
        {
            for (int i = 0; i < bundledCount; ++i)
            {
                const juce::String wanted(bundledFonts[i].file);
                for (int r = 0; r < LyricFonts::namedResourceListSize; ++r)
                {
                    if (wanted != LyricFonts::originalFilenames[r]) continue;
                    int size = 0;
                    if (const auto* data = LyricFonts::getNamedResource(LyricFonts::namedResourceList[r], size);
                        data != nullptr && size > 0)
                        typefaces[(size_t)i] = juce::Typeface::createSystemTypefaceFor(data, (size_t)size);
                    break;
                }
            }
        }
    };
    static const Loaded loaded;
    return loaded.typefaces[(size_t)(choice - firstBundled)];
}

// --- Font spam: a different typeface on every video frame ----------------------

namespace Detail
{
inline std::uint64_t mix(std::uint64_t x)
{
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

// Run `run`'s order of the library (`size` entries), before the fix that keeps
// a run from starting on the font the previous run ended on.
inline void shuffledRun(std::int64_t run, int* order, int size)
{
    for (int i = 0; i < size; ++i) order[i] = i;
    auto state = mix((std::uint64_t)run ^ 0x466f6e7453706d21ull); // "FontSpm!"
    for (int i = size - 1; i > 0; --i)
    {
        state = mix(state);
        const int j = (int)(state % (std::uint64_t)(i + 1));
        std::swap(order[i], order[j]);
    }
}
}

// The font choices Font spam cycles through: the whole library (system
// fonts, bundled fonts, and the custom font when the project has one).
inline int spamLibrarySize(bool withCustom) { return choiceCount - (withCustom ? 0 : 1); }

inline int spamLibraryChoice(int index, bool withCustom)
{
    if (index < systemCount) return index;
    return withCustom ? index : index + 1; // Skips the empty custom slot.
}

// The typeface Font spam shows on step `step` (the video frame, or the frame
// divided by the hold). The same step always gives the same font. Each run of
// N steps (N = the library's size) shows every font of the library once, in
// an order shuffled for that run, and no two steps in a row share a font,
// across runs too.
inline int spamChoice(std::int64_t step, bool withCustom)
{
    const int size = spamLibrarySize(withCustom);
    const std::int64_t run = step >= 0 ? step / size : -((-step - 1) / size) - 1;
    const int position = (int)(step - run * size);
    std::array<int, (size_t)choiceCount> order {}, previous {};
    Detail::shuffledRun(run, order.data(), size);
    if (position <= 1)
    {
        // A run that would start where the last one ended swaps its first two
        // fonts. That never moves a run's last font, so the previous run's
        // last font is its unfixed shuffle's.
        Detail::shuffledRun(run - 1, previous.data(), size);
        if (order[0] == previous[(size_t)(size - 1)]) std::swap(order[0], order[1]);
    }
    return spamLibraryChoice(order[(size_t)position], withCustom);
}
}
