#include "../failure.hpp"
#include "runtime_style.hpp"

int main() {
    using namespace earthforge;
    using namespace mbgl::style;
    LineLayer road("primary-roads", "fixture");
    road.setLineWidth(PropertyValue<float>(6.f));
    road.setLineOpacity(PropertyValue<float>(0.75f));
    road.setVisibility(VisibilityType::Visible);
    runtime_style::Bindings bindings;
    bindings.bind({&road});
    const auto feature = MapFeature::primary;
    if (!bindings.support(feature).width || bindings.support(MapFeature::terrain).color)
        return test_failure(1);
    Theme theme;
    theme.set(feature, {.rgb = 0x183640, .opacity = 0.5});
    theme.set(feature, {.width_px = 2, .visible = false}, 6);
    bindings.apply(theme, 5);
    if (road.getLineWidth().asConstant() != 6.f || road.getLineOpacity().asConstant() != 0.5f)
        return test_failure(2);
    bindings.apply(theme, 6);
    if (road.getLineWidth().asConstant() != 2.f || road.getVisibility() != VisibilityType::None)
        return test_failure(3);
    bindings.apply(theme, 5);
    if (road.getLineWidth().asConstant() != 6.f || road.getVisibility() != VisibilityType::Visible)
        return test_failure(4);
    bindings.apply({}, 5);
    if (road.getLineOpacity().asConstant() != 0.75f)
        return test_failure(5);
}
