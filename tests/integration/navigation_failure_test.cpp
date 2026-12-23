#include "earthforge/camera/navigation_runtime.hpp"
#include <gtest/gtest.h>
#include <pybind11/embed.h>
#include <stdexcept>

TEST(NavigationFailure, RejectsInvalidNavigation) {
    namespace py = pybind11;
    using namespace earthforge;
    // An unavailable module must not finalize the caller's interpreter.
    py::scoped_interpreter host;
    auto modules = py::module_::import("sys").attr("modules").cast<py::dict>();
    modules["navigationforge.geospatial"] = py::none();
    std::string error;
    ASSERT_FALSE((NavigationRuntime::start(error) || error.empty() || !Py_IsInitialized()))
        << "case 1";
    ASSERT_THROW(navigation_math().distance_m({}, {}), std::runtime_error) << "case 2";
    ASSERT_FALSE((PyErr_Occurred())) << "case 3";
    VehicleMotion motion(navigation_math());
    motion.update({{}, {}}, 0, 10, true, 0);
    ASSERT_FALSE((motion.sample(1)->position != GeographicPoint{} || !motion.degraded()))
        << "case 4";
    motion.update({{1, 0}, {}}, 0, 10, true, 2);
    ASSERT_FALSE((motion.sample(3)->position.longitude_rad != 1 || !motion.degraded())) << "case 5";
}
