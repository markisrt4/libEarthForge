# SPDX-License-Identifier: MIT
if(CMAKE_CROSSCOMPILING OR CMAKE_CONFIGURATION_TYPES)
  message(FATAL_ERROR "MathForge qualification requires a native single-config build")
endif()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(mathforge_driver "${CMAKE_CURRENT_SOURCE_DIR}/scripts/sdk/mathforge.py")
set(mathforge_flags "${CMAKE_CXX_FLAGS}")
execute_process(COMMAND "${Python3_EXECUTABLE}" -I "${mathforge_driver}"
  --paths --compiler "${CMAKE_CXX_COMPILER}" "--flags=${mathforge_flags}"
  RESULT_VARIABLE mathforge_status OUTPUT_VARIABLE mathforge_prefix
  OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT mathforge_status EQUAL 0)
  message(FATAL_ERROR "Provision the matching MathForge SDK with scripts/setup_native.sh --mathforge")
endif()
if(TARGET MathForge::Core OR TARGET MathForge::Geometry OR TARGET MathForge::Geodesy)
  message(FATAL_ERROR "Cannot verify pre-existing MathForge targets")
endif()
set(MathForge_DIR "${mathforge_prefix}/lib/cmake/MathForge")
if(NOT EXISTS "${MathForge_DIR}/MathForgeConfig.cmake")
  message(FATAL_ERROR "Verified MathForge package missing")
endif()
find_package(MathForge 0.1.0 EXACT CONFIG REQUIRED COMPONENTS Core Geometry Geodesy
  PATHS "${MathForge_DIR}" NO_DEFAULT_PATH)
file(SHA256 "${mathforge_prefix}/manifest.json" EARTHFORGE_MATHFORGE_MANIFEST_SHA)
set(EARTHFORGE_MATHFORGE_PREFIX "${mathforge_prefix}")
add_custom_target(earthforge_verify_mathforge
  COMMAND "${CMAKE_COMMAND}" -E env "MATHFORGE_SDK_ROOT=${mathforge_prefix}/../../.."
    "${Python3_EXECUTABLE}" -I "${mathforge_driver}" --verify
    --compiler "${CMAKE_CXX_COMPILER}" "--flags=${mathforge_flags}"
  COMMAND "${CMAKE_COMMAND}" "-Dmanifest=${mathforge_prefix}/manifest.json"
    "-Dexpected=${EARTHFORGE_MATHFORGE_MANIFEST_SHA}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/MathForgeReceipt.cmake"
  VERBATIM)
target_compile_definitions(earthforge PRIVATE EARTHFORGE_MATHFORGE)
target_link_libraries(earthforge PRIVATE MathForge::Core MathForge::Geometry MathForge::Geodesy)
add_dependencies(earthforge earthforge_verify_mathforge)
if(BUILD_TESTING)
  add_executable(mathforge_sdk_test tests/integration/mathforge_sdk_test.cpp)
  target_link_libraries(mathforge_sdk_test PRIVATE earthforge MathForge::Core MathForge::Geometry MathForge::Geodesy)
  add_dependencies(mathforge_sdk_test earthforge_verify_mathforge)
  add_test(NAME mathforge_sdk COMMAND mathforge_sdk_test)
endif()

option(EARTHFORGE_BUILD_MOTION_BENCHMARK "Build transitional motion comparison" OFF)
if(EARTHFORGE_BUILD_MOTION_BENCHMARK)
  if(NOT EARTHFORGE_ENABLE_NAVIGATION)
    message(FATAL_ERROR "Motion comparison requires legacy navigation")
  endif()
  add_executable(mathforge_motion_benchmark EXCLUDE_FROM_ALL
    tests/benchmarks/mathforge_motion_benchmark.cpp)
  target_link_libraries(mathforge_motion_benchmark PRIVATE earthforge earthforge_navigation)
endif()

if(BUILD_TESTING AND EARTHFORGE_ENABLE_NAVIGATION)
  add_executable(flight_math_parity_test tests/integration/flight_math_parity_test.cpp)
  target_link_libraries(flight_math_parity_test PRIVATE earthforge_navigation
    MathForge::Geometry GTest::gtest_main)
  add_test(NAME flight_math_parity COMMAND flight_math_parity_test)
endif()

option(EARTHFORGE_BUILD_FLIGHT_BENCHMARK "Build transitional aircraft camera comparison" OFF)
if(EARTHFORGE_BUILD_FLIGHT_BENCHMARK)
  if(NOT EARTHFORGE_ENABLE_NAVIGATION)
    message(FATAL_ERROR "Flight comparison requires legacy navigation")
  endif()
  add_executable(mathforge_flight_benchmark EXCLUDE_FROM_ALL
    tests/benchmarks/mathforge_flight_benchmark.cpp)
  target_link_libraries(mathforge_flight_benchmark PRIVATE earthforge earthforge_navigation)
endif()
