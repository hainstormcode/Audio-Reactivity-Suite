#pragma once

#include "Edition.h"
#include <array>
#include <string_view>

// Snapshot of the user's defaultIdea preset. Compiled in so fresh instances
// behave identically without depending on a local preset file. State loading
// and legacy-effect fallbacks remain separate from these startup defaults.
struct StartupDefault
{
    std::string_view id;
    float value;
};

inline constexpr std::array<StartupDefault, 45> startupDefaults {{
    { "glow", 0.02f }, { "bloom", 0.13f }, { "scanlines", 0.6f },
    { "warp", 0.86f }, { "noise", 0.0f }, { "chromatic", 0.07f },
    { "text_size", 178.69f }, { "opacity", 1.0f },
    { "sensitivity", 1.0f }, { "text_hue", 0.0f },
    { "text_saturation", 0.0f }, { "text_brightness", 0.25f }, { "tracking", -0.34f },
    { "crt_static", 0.3f }, { "static_brightness", 0.3f }, { "camera_zoom", 1.37f },
    { "camera_rotation", 0.0f }, { "bass_sens", 1.0f }, { "mid_sens", 1.0f },
    { "treble_sens", 1.0f }, { "bg_rotation", 0.0f },
    { "bg_scale", 1.0f }, { "bg_blur", 0.0f }, { "shadow_offset_x", -0.14f },
    { "shadow_offset_y", 6.81f }, { "shadow_blur", 20.0f }, { "shadow_brightness", 0.59f },
    { "film_grain", 0.0f }, { "light_leak", 0.0f }, { "light_leak_hue", 144.16f },
    { "color_tint", 0.0f }, { "line_spacing", 1.71f },
    { "grade_exposure", 0.0f }, { "grade_contrast", 1.0f }, { "grade_saturation", 1.0f },
    { "grade_warmth", 0.0f }, { "prism_amount", 0.0f }, { "prism_angle", 0.0f },
    { "echo_amount", 0.3049256801605225f }, { "echo_spread", 0.2230373471975327f },
    { "gradient_amount", 0.0f }, { "gradient_hue", 0.0f },
    { "gradient_angle", 237.8277435302734f }, { "vignette_amount", 1.0f }, { "letterbox_amount", 0.0f }
}};

// Audio Playground starts clean, at full brightness, with no visualizer shown
// (Lyric Video Maker's defaults dim the light for words); a spectrum turned up gets a
// glowing colour. Controls not listed keep their own defaults.
inline constexpr std::array<StartupDefault, 11> audioLabStartupDefaults {{
    { "glow", 0.25f }, { "bloom", 0.15f }, { "scanlines", 0.0f }, { "warp", 0.0f },
    { "noise", 0.0f }, { "chromatic", 0.0f }, { "crt_static", 0.0f }, { "text_brightness", 1.0f },
    { "vignette_amount", 0.35f }, { "sp_colour", 0.8f }, { "sp_width", 0.35f }
}};

// Either product's startup default (Timing Lab's visualizer tracks start as
// Audio Playground does).
inline float startupDefaultValueOf(bool audioLabEdition, std::string_view id, float fallback)
{
    if (audioLabEdition)
    {
        for (const auto& parameter : audioLabStartupDefaults)
            if (parameter.id == id)
                return parameter.value;
        return fallback;
    }
    for (const auto& parameter : startupDefaults)
        if (parameter.id == id)
            return parameter.value;
    return fallback; // Font and preview quality are not part of visual presets.
}

inline float startupDefaultValue(std::string_view id, float fallback)
{
    return startupDefaultValueOf(Edition::audioLab, id, fallback);
}
