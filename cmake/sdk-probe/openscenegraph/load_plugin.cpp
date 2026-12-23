// SPDX-License-Identifier: MIT
#include <dlfcn.h>
#include <filesystem>
#include <iostream>
#include <link.h>
#include <string>

// Link only to the dynamic loader so a consumer cannot mask a missing dependency.
int main(int argc, char** argv) {
    if (argc < 3)
        return 2;
    if (!dlopen(argv[1], RTLD_NOW | RTLD_LOCAL)) {
        std::cerr << dlerror() << '\n';
        return 1;
    }
    return dl_iterate_phdr(
        [](dl_phdr_info* entry, std::size_t, void* data) {
            const std::filesystem::path file(entry->dlpi_name);
            const auto name = file.filename().string();
            if (!name.starts_with("libosg") && !name.starts_with("libOpenThreads") &&
                !name.starts_with("osgdb_"))
                return 0;
            for (auto** path = static_cast<char**>(data); *path; ++path) {
                const auto relative = file.lexically_relative(*path);
                if (!relative.empty() && *relative.begin() != "..")
                    return 0;
            }
            std::cerr << "Unexpected library outside the selected SDKs: " << file << '\n';
            return 1;
        },
        argv + 2);
}
