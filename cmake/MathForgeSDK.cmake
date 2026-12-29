# SPDX-License-Identifier: MIT
if(CMAKE_CROSSCOMPILING OR CMAKE_CONFIGURATION_TYPES)
  message(FATAL_ERROR "MathForge qualification requires a native single-config build")
endif()
# SDK verification needs only a host interpreter, not Python development files.
# Do not inherit an unrelated virtual environment through PATH.
set(EARTHFORGE_SDK_PYTHON "" CACHE FILEPATH "Explicit Python interpreter for MathForge SDK verification")
if(EARTHFORGE_SDK_PYTHON)
  set(mathforge_python "${EARTHFORGE_SDK_PYTHON}")
else()
  set(mathforge_python_paths /usr/bin /usr/local/bin)
  if(DEFINED ENV{PREFIX} AND NOT "$ENV{PREFIX}" STREQUAL "")
    list(PREPEND mathforge_python_paths "$ENV{PREFIX}/bin")
  endif()
  unset(mathforge_python CACHE)
  find_program(mathforge_python NAMES python3
    PATHS ${mathforge_python_paths} NO_DEFAULT_PATH REQUIRED)
endif()
if(NOT IS_ABSOLUTE "${mathforge_python}" OR NOT EXISTS "${mathforge_python}")
  message(FATAL_ERROR "Set EARTHFORGE_SDK_PYTHON to an existing absolute interpreter path")
endif()
message(STATUS "MathForge SDK Python: ${mathforge_python}")
set(mathforge_driver "${CMAKE_CURRENT_SOURCE_DIR}/scripts/sdk/mathforge.py")
set(mathforge_flags "${CMAKE_CXX_FLAGS}")
execute_process(COMMAND "${mathforge_python}" -I "${mathforge_driver}"
  --paths --compiler "${CMAKE_CXX_COMPILER}" "--flags=${mathforge_flags}"
  RESULT_VARIABLE mathforge_status OUTPUT_VARIABLE mathforge_prefix
  OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT mathforge_status EQUAL 0)
  message(FATAL_ERROR "Provision the matching MathForge SDK with scripts/setup_native.sh --mathforge")
endif()
if(TARGET MathForge::Core OR TARGET MathForge::Geometry OR TARGET MathForge::Geodesy
   OR TARGET MathForge::Statistics)
  message(FATAL_ERROR "Cannot verify pre-existing MathForge targets")
endif()
set(MathForge_DIR "${mathforge_prefix}/lib/cmake/MathForge")
if(NOT EXISTS "${MathForge_DIR}/MathForgeConfig.cmake")
  message(FATAL_ERROR "Verified MathForge package missing")
endif()
find_package(MathForge 0.2.0 EXACT CONFIG REQUIRED COMPONENTS Core Geometry Geodesy Statistics
  PATHS "${MathForge_DIR}" NO_DEFAULT_PATH)
file(SHA256 "${mathforge_prefix}/manifest.json" EARTHFORGE_MATHFORGE_MANIFEST_SHA)
set(EARTHFORGE_MATHFORGE_PREFIX "${mathforge_prefix}")
file(WRITE "${CMAKE_BINARY_DIR}/mathforge-package-provenance.txt"
  "${mathforge_prefix}\n${EARTHFORGE_MATHFORGE_MANIFEST_SHA}\n")
add_custom_target(earthforge_verify_mathforge
  COMMAND "${CMAKE_COMMAND}" -E env "MATHFORGE_SDK_ROOT=${mathforge_prefix}/../../.."
    "${mathforge_python}" -I "${mathforge_driver}" --verify
    --compiler "${CMAKE_CXX_COMPILER}" "--flags=${mathforge_flags}"
  COMMAND "${CMAKE_COMMAND}" "-Dmanifest=${mathforge_prefix}/manifest.json"
    "-Dexpected=${EARTHFORGE_MATHFORGE_MANIFEST_SHA}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/MathForgeReceipt.cmake"
  VERBATIM)
target_link_libraries(earthforge_geography PRIVATE MathForge::Geodesy)
add_dependencies(earthforge_geography earthforge_verify_mathforge)
target_link_libraries(earthforge PRIVATE MathForge::Core MathForge::Geometry MathForge::Geodesy)
add_dependencies(earthforge earthforge_verify_mathforge)

# Attach verified MathForge Core to a direct native consumer.
function(earthforge_link_mathforge_core target)
  target_link_libraries(${target} PRIVATE MathForge::Core)
  add_dependencies(${target} earthforge_verify_mathforge)
endfunction()
if(BUILD_TESTING)
  add_executable(mathforge_sdk_test tests/integration/mathforge_sdk_test.cpp)
  target_link_libraries(mathforge_sdk_test PRIVATE earthforge MathForge::Core MathForge::Geometry
    MathForge::Geodesy MathForge::Statistics)
  add_dependencies(mathforge_sdk_test earthforge_verify_mathforge)
  add_test(NAME mathforge_sdk COMMAND mathforge_sdk_test)
endif()

if(BUILD_TESTING)
  add_executable(native_flight_math_test tests/integration/flight_math_parity_test.cpp)
  target_link_libraries(native_flight_math_test PRIVATE earthforge
    MathForge::Geometry GTest::gtest_main)
  add_dependencies(native_flight_math_test earthforge_verify_mathforge)
  add_test(NAME native_flight_math COMMAND native_flight_math_test)
endif()
