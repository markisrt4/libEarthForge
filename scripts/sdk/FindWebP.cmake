# SPDX-License-Identifier: MIT
# Debian releases without WebPConfig.cmake ship libwebp.pc.
find_package(WebP CONFIG QUIET)
if(NOT TARGET WebP::webp)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(WEBP REQUIRED IMPORTED_TARGET libwebp)
  add_library(WebP::webp ALIAS PkgConfig::WEBP)
endif()
set(WebP_FOUND TRUE)
