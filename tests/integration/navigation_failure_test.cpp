#include "../failure.hpp"
#include "earthforge/camera/navigation_runtime.hpp"
#include <pybind11/embed.h>
#include <stdexcept>

int main() {
    namespace py = pybind11;
    using namespace earthforge;
    // An unavailable module must not finalize the caller's interpreter.
    py::scoped_interpreter host;
    auto modules = py::module_::import("sys").attr("modules").cast<py::dict>();
    modules["navigationforge.geospatial"] = py::none();
    std::string error;
    if (NavigationRuntime::start(error) || error.empty() || !Py_IsInitialized())
        return earthforge::test_failure(1);
    try {
        navigation_math().distance_m({}, {});
        return earthforge::test_failure(2);
    } catch (const std::runtime_error&) {
    }
    if (PyErr_Occurred())
        return earthforge::test_failure(3);
    VehicleMotion motion(navigation_math());
    motion.update({{}, {}}, 0, 10, true, 0);
    if (motion.sample(1)->position != GeographicPoint{} || !motion.degraded())
        return earthforge::test_failure(4);
    motion.update({{1, 0}, {}}, 0, 10, true, 2);
    if (motion.sample(3)->position.longitude_rad != 1 || !motion.degraded())
        return earthforge::test_failure(5);
}
