cmake_minimum_required(VERSION 3.24)
project(EarthForgeSDKProbe LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
include("${CMAKE_CURRENT_LIST_DIR}/../NativeSDK.cmake")
include(CheckCXXSourceCompiles)
if(BACKEND STREQUAL "maplibre")
  earthforge_maplibre_sdk()
  add_executable(map_probe map_probe.cpp)
  target_link_libraries(map_probe PRIVATE mbgl-core)
  target_compile_options(map_probe PRIVATE -fno-rtti)
  set(CMAKE_REQUIRED_LIBRARIES mbgl-core)
  set(CMAKE_REQUIRED_FLAGS "-fno-rtti")
  check_cxx_source_compiles([=[
    #include <mbgl/gfx/headless_frontend.hpp>
    #include <mbgl/map/map.hpp>
    int main() {
      mbgl::HeadlessFrontend frontend(mbgl::Size{64, 64}, 1.0f);
      mbgl::Map map(frontend, mbgl::MapObserver::nullObserver(),
                    mbgl::MapOptions(), mbgl::ResourceOptions());
      return frontend.render(map).image.bytes() == 0;
    }
  ]=] linked)
elseif(BACKEND STREQUAL "osgearth")
  find_package(OpenSceneGraph 3.6 REQUIRED COMPONENTS osg osgViewer OpenThreads)
  earthforge_osgearth_sdk()
  find_package(Threads REQUIRED)
  try_run(atomic_exit atomic_compiled "${CMAKE_BINARY_DIR}/atomic"
    "${CMAKE_CURRENT_LIST_DIR}/atomic.cpp"
    LINK_LIBRARIES ${OPENSCENEGRAPH_LIBRARIES} Threads::Threads
    RUN_OUTPUT_VARIABLE atomic_report)
  message(STATUS "${atomic_report}")
  if(NOT atomic_compiled OR NOT atomic_exit STREQUAL "0")
    message(FATAL_ERROR "Distribution OpenThreads failed concurrent qualification")
  endif()
  set(CMAKE_REQUIRED_LIBRARIES osgEarth::osgEarth ${OPENSCENEGRAPH_LIBRARIES})
  check_cxx_source_compiles([=[
    #include <osgEarth/MapNode>
    int main() {
      osg::ref_ptr<osgEarth::MapNode> node = new osgEarth::MapNode;
      return !node->open();
    }
  ]=] linked)
elseif(BACKEND STREQUAL "cesium")
  earthforge_cesium_sdk()
  set(CMAKE_REQUIRED_LIBRARIES CesiumGeospatial)
  check_cxx_source_compiles([=[
    #include <CesiumGeospatial/Cartographic.h>
    #include <CesiumGeospatial/Ellipsoid.h>
    int main() {
      return CesiumGeospatial::Ellipsoid::WGS84.cartographicToCartesian(
        CesiumGeospatial::Cartographic(0, 0, 0)).x == 0;
    }
  ]=] linked)
endif()
if(NOT linked)
  message(FATAL_ERROR "Cannot link ${BACKEND} SDK. Inspect ${CMAKE_BINARY_DIR}/CMakeFiles for compiler diagnostics.")
endif()
