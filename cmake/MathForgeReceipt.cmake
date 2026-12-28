# SPDX-License-Identifier: MIT
file(SHA256 "${manifest}" actual)
if(NOT actual STREQUAL expected)
  message(FATAL_ERROR "MathForge SDK manifest changed since configuration")
endif()
