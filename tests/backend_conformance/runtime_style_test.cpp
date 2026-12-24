#include "runtime_style.hpp"
#include "raster_overlays.hpp"
#include <mbgl/util/run_loop.hpp>
#include <gtest/gtest.h>

TEST(RuntimeStyle, AppliesRoadStyle) {
    using namespace earthforge;
    using namespace mbgl::style;
    LineLayer road("primary-roads", "fixture");
    road.setLineWidth(PropertyValue<float>(6.f));
    road.setLineOpacity(PropertyValue<float>(0.75f));
    road.setVisibility(VisibilityType::Visible);
    runtime_style::Bindings bindings;
    bindings.bind({&road});
    const auto feature = MapFeature::primary;
    ASSERT_FALSE((!bindings.support(feature).width || bindings.support(MapFeature::terrain).color))
        << "case 1";
    Theme theme;
    theme.set(feature, {.rgb = 0x183640, .opacity = 0.5});
    theme.set(feature, {.width_px = 2, .visible = false}, 6);
    bindings.apply(theme, 5);
    ASSERT_FALSE(
        (road.getLineWidth().asConstant() != 6.f || road.getLineOpacity().asConstant() != 0.5f))
        << "case 2";
    bindings.apply(theme, 6);
    ASSERT_FALSE(
        (road.getLineWidth().asConstant() != 2.f || road.getVisibility() != VisibilityType::None))
        << "case 3";
    bindings.apply(theme, 5);
    ASSERT_FALSE((road.getLineWidth().asConstant() != 6.f ||
                  road.getVisibility() != VisibilityType::Visible))
        << "case 4";
    bindings.apply({}, 5);
    ASSERT_FALSE((road.getLineOpacity().asConstant() != 0.75f)) << "case 5";
}

TEST(RuntimeStyle, IncrementalRasterLifecycle) {
    using namespace earthforge;
    using namespace mbgl::style;
    mbgl::util::RunLoop loop;
    Style style(nullptr, 1.f, mbgl::TaggedScheduler(
        mbgl::Scheduler::GetBackground(), mbgl::util::SimpleIdentity::Empty));
    style.loadJSON(R"({"version":8,"sources":{},"layers":[{"id":"base","type":"background"},{"id":"earthforge-overlay-anchor","type":"background"}]})");
    auto* base = style.getLayer("base");
    ASSERT_NE(base, nullptr);
    std::map<std::string, RasterOverlay> requested, applied;
    std::size_t additions = 0, removals = 0, paints = 0;
    auto sync = [&] {
        detail::reconcile_rasters(style, requested, applied, additions, removals, paints);
    };
    RasterOverlay radar;
    radar.id = "radar";
    radar.enabled = true;
    radar.tile_url = "https://example.invalid/radar/{z}/{x}/{y}.png";
    requested.emplace(radar.id, radar);
    sync();
    auto* source = style.getSource("earthforge-raster-radar");
    ASSERT_NE(source, nullptr);
    auto wind = radar;
    wind.id = "wind";
    requested.emplace(wind.id, wind);
    sync();
    EXPECT_EQ(additions, 2u);
    EXPECT_EQ(style.getSource("earthforge-raster-radar"), source);
    requested.at("radar").opacity = 0.25;
    sync();
    EXPECT_EQ(paints, 1u);
    EXPECT_EQ(style.getSource("earthforge-raster-radar"), source);
    EXPECT_FLOAT_EQ(static_cast<RasterLayer*>(style.getLayer("earthforge-raster-radar"))
                        ->getRasterOpacity().asConstant(), 0.25f);
    requested.at("radar").frame_time += 1;
    sync();
    sync();
    EXPECT_EQ(additions, 2u);
    EXPECT_EQ(removals, 0u);
    EXPECT_EQ(paints, 1u);
    auto* wind_source = style.getSource("earthforge-raster-wind");
    requested.at("radar").tile_url += "?frame=2";
    sync();
    EXPECT_EQ(additions, 3u);
    EXPECT_EQ(removals, 1u);
    EXPECT_EQ(style.getSource("earthforge-raster-wind"), wind_source);
    auto layers = style.getLayers();
    ASSERT_EQ(layers.size(), 4u);
    EXPECT_EQ(layers[1]->getID(), "earthforge-raster-radar");
    EXPECT_EQ(layers[2]->getID(), "earthforge-raster-wind");
    requested.erase("radar");
    sync();
    EXPECT_EQ(removals, 2u);
    EXPECT_EQ(style.getSource("earthforge-raster-radar"), nullptr);
    EXPECT_EQ(style.getLayer("earthforge-raster-radar"), nullptr);
    EXPECT_EQ(style.getSource("earthforge-raster-wind"), wind_source);
    EXPECT_EQ(style.getLayer("base"), base);
}
