#include "runtime_style.hpp"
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
