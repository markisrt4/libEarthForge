#include "../failure.hpp"
#include "earthforge/layers/theme.hpp"
#include <limits>
#include <stdexcept>
#ifdef EARTHFORGE_THEME_JSON
#include "earthforge/layers/theme_json.hpp"
#endif

using namespace earthforge;
int main() {
    using enum MapFeature;
    Theme theme;
    theme.set(primary, {.rgb = 0x113355, .opacity = 0.4});
    theme.set(primary, {.width_px = 3}, 5);
    theme.set(primary, {.visible = false}, 5);
    if (theme.resolve(primary, 4).width_px || theme.resolve(primary, 5).visible != false ||
        theme.resolve(primary, 9).rgb != 0x113355 || theme.resolve(primary, 5).width_px != 3)
        return test_failure(1);
    for (auto paint :
         {Paint{.rgb = 0x1000000}, Paint{.opacity = -1}, Paint{.opacity = 1.01},
          Paint{.width_px = std::numeric_limits<double>::infinity()}, Paint{.width_px = 0}}) {
        try {
            theme.set(land, paint);
            return test_failure(2);
        } catch (const std::invalid_argument&) {
        }
    }
    try {
        theme.set(count, {.visible = true});
        return test_failure(3);
    } catch (const std::invalid_argument&) {
    }
    try {
        theme.set(water, {.rgb = 0}, -1);
        return test_failure(4);
    } catch (const std::invalid_argument&) {
    }
    if (StyleSupport{}.accepts({.visible = false}) ||
        !StyleSupport{true, true, false, false}.accepts({.rgb = 0, .opacity = 0}))
        return test_failure(5);
    for (auto p : {Palette::TechForge, Palette::Night, Palette::Daylight, Palette::Tactical,
                   Palette::Minimal}) {
        auto preset = Theme::preset(p);
        if (preset.rules().empty() != (p == Palette::TechForge))
            return test_failure(6);
#ifdef EARTHFORGE_THEME_JSON
        if (import_theme(export_theme(preset)) != preset)
            return test_failure(7);
#endif
    }
#ifdef EARTHFORGE_THEME_JSON
    if (import_theme(export_theme(theme)) != theme)
        return test_failure(8);
    for (
        const auto* invalid :
        {"{", R"({"version":2,"rules":[]})",
         R"({"version":1,"rules":[{"feature":"bad","zoom":0,"rgb":0}]})",
         R"({"version":1,"rules":[{"feature":"land","zoom":0,"rgb":4294967296}]})",
         R"({"version":1,"rules":[{"feature":"land","zoom":0,"visible":1}]})",
         R"({"version":1,"rules":[{"feature":"land","zoom":0,"rgb":1},{"feature":"land","zoom":0,"rgb":2}]})"}) {
        try {
            import_theme(invalid);
            return test_failure(9);
        } catch (const std::exception&) {
        }
    }
#endif
    theme.reset(primary, StyleProperty::color);
    if (theme.resolve(primary, 9).rgb || theme.resolve(primary, 9).width_px != 3)
        return test_failure(12);
    theme.reset(primary);
    if (theme.resolve(primary, 9) != Paint{})
        return test_failure(10);
    theme = Theme::preset(Palette::Minimal);
    theme.reset();
    if (!theme.rules().empty())
        return test_failure(11);
}
