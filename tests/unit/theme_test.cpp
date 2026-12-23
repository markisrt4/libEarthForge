#include "earthforge/layers/theme.hpp"
#include <gtest/gtest.h>
#include <limits>
#include <stdexcept>
#ifdef EARTHFORGE_THEME_JSON
#include "earthforge/layers/theme_json.hpp"
#endif

using namespace earthforge;
TEST(Theme, AppliesLayerStyles) {
    using enum MapFeature;
    Theme theme;
    theme.set(primary, {.rgb = 0x113355, .opacity = 0.4});
    theme.set(primary, {.width_px = 3}, 5);
    theme.set(primary, {.visible = false}, 5);
    ASSERT_FALSE(
        (theme.resolve(primary, 4).width_px || theme.resolve(primary, 5).visible != false ||
         theme.resolve(primary, 9).rgb != 0x113355 || theme.resolve(primary, 5).width_px != 3))
        << "case 1";
    for (auto paint :
         {Paint{.rgb = 0x1000000}, Paint{.opacity = -1}, Paint{.opacity = 1.01},
          Paint{.width_px = std::numeric_limits<double>::infinity()}, Paint{.width_px = 0}}) {
        ASSERT_THROW(theme.set(land, paint), std::invalid_argument) << "case 2";
    }
    ASSERT_THROW(theme.set(count, {.visible = true}), std::invalid_argument) << "case 3";
    ASSERT_THROW(theme.set(water, {.rgb = 0}, -1), std::invalid_argument) << "case 4";
    ASSERT_FALSE((StyleSupport{}.accepts({.visible = false}) ||
                  !StyleSupport{true, true, false, false}.accepts({.rgb = 0, .opacity = 0})))
        << "case 5";
    for (auto p : {Palette::TechForge, Palette::Night, Palette::Daylight, Palette::Tactical,
                   Palette::Minimal}) {
        auto preset = Theme::preset(p);
        ASSERT_FALSE((preset.rules().empty() != (p == Palette::TechForge))) << "case 6";
#ifdef EARTHFORGE_THEME_JSON
        ASSERT_FALSE((import_theme(export_theme(preset)) != preset)) << "case 7";
#endif
    }
#ifdef EARTHFORGE_THEME_JSON
    ASSERT_FALSE((import_theme(export_theme(theme)) != theme)) << "case 8";
    for (
        const auto* invalid :
        {"{", R"({"version":2,"rules":[]})",
         R"({"version":1,"rules":[{"feature":"bad","zoom":0,"rgb":0}]})",
         R"({"version":1,"rules":[{"feature":"land","zoom":0,"rgb":4294967296}]})",
         R"({"version":1,"rules":[{"feature":"land","zoom":0,"visible":1}]})",
         R"({"version":1,"rules":[{"feature":"land","zoom":0,"rgb":1},{"feature":"land","zoom":0,"rgb":2}]})"}) {
        ASSERT_THROW(import_theme(invalid), std::exception) << "case 9";
    }
#endif
    theme.reset(primary, StyleProperty::color);
    ASSERT_FALSE((theme.resolve(primary, 9).rgb || theme.resolve(primary, 9).width_px != 3))
        << "case 12";
    theme.reset(primary);
    ASSERT_FALSE((theme.resolve(primary, 9) != Paint{})) << "case 10";
    theme = Theme::preset(Palette::Minimal);
    theme.reset();
    ASSERT_FALSE((!theme.rules().empty())) << "case 11";
}
