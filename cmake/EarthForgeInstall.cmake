# SPDX-License-Identifier: MIT
include(CMakePackageConfigHelpers)
set(earthforge_exports earthforge earthforge_geography)
set_target_properties(earthforge PROPERTIES EXPORT_NAME EarthForge)
set_target_properties(earthforge_geography PROPERTIES EXPORT_NAME Geography)
add_library(EarthForge::EarthForge ALIAS earthforge)
add_library(EarthForge::Geography ALIAS earthforge_geography)
foreach(component IN ITEMS vector geojson orc)
  if(TARGET earthforge_${component})
    if(component STREQUAL "vector")
      set(export_name Vector)
    elseif(component STREQUAL "geojson")
      set(export_name GeoJSON)
    else()
      set(export_name ORC)
    endif()
    set_target_properties(earthforge_${component} PROPERTIES EXPORT_NAME ${export_name})
    add_library(EarthForge::${export_name} ALIAS earthforge_${component})
    list(APPEND earthforge_exports earthforge_${component})
  endif()
endforeach()
set(EARTHFORGE_PACKAGE_JSON OFF)
if(TARGET nlohmann_json::nlohmann_json)
  set(EARTHFORGE_PACKAGE_JSON ON)
endif()
set(EARTHFORGE_PACKAGE_GDAL OFF)
if(TARGET earthforge_vector AND EARTHFORGE_GDAL_REFERENCE)
  set(EARTHFORGE_PACKAGE_GDAL ON)
endif()
set(package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/EarthForge")
install(TARGETS ${earthforge_exports} EXPORT EarthForgeTargets
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(DIRECTORY include/earthforge DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
  FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h")
install(EXPORT EarthForgeTargets NAMESPACE EarthForge:: DESTINATION "${package_dir}")
configure_package_config_file(
  "${CMAKE_CURRENT_LIST_DIR}/EarthForgeConfig.cmake.in"
  "${CMAKE_CURRENT_BINARY_DIR}/EarthForgeConfig.cmake"
  INSTALL_DESTINATION "${package_dir}")
write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/EarthForgeConfigVersion.cmake"
  VERSION "${PROJECT_VERSION}" COMPATIBILITY ExactVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/EarthForgeConfig.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/EarthForgeConfigVersion.cmake" DESTINATION "${package_dir}")
