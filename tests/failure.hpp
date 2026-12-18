#pragma once
#include <iostream>
#include <source_location>
#include <string_view>

namespace earthforge {
/** @brief Print an offline regression failure without exposing machine paths.
 * @param code Stable case number retained for CTest.
 * @param location Call site supplied by the compiler.
 * @return Original nonzero status.
 */
inline int test_failure(int code, std::source_location location = std::source_location::current()) {
    const std::string_view file(location.file_name());
    std::cerr << file.substr(file.find_last_of("/\\") + 1) << " line " << location.line()
              << " failed case " << code << " in " << location.function_name() << '\n';
    return code;
}
} // namespace earthforge
