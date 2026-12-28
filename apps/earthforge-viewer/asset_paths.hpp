// SPDX-License-Identifier: MIT
#pragma once
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace earthforge::viewer {
namespace fs = std::filesystem;

struct AssetEnvironment {
    const char* root = std::getenv("EARTHFORGE_ASSET_ROOT");
    const char* archive = std::getenv("EARTHFORGE_ROAD_ARCHIVE");
    const char* xdg = std::getenv("XDG_DATA_HOME");
    const char* home = std::getenv("HOME");
};

struct AssetPath {
    fs::path path;
    std::string source;

    std::string report(const char* name) const {
        std::cerr << "EarthForge " << name << "=" << path << " source=" << source << '\n';
        return path.string();
    }
};

inline AssetPath asset_root(const std::string& cli, const AssetEnvironment& env) {
    if (!cli.empty() || env.root) {
        AssetPath root = cli.empty() ? AssetPath{env.root, "EARTHFORGE_ASSET_ROOT"}
                                     : AssetPath{cli, "--asset-root"};
        std::error_code error;
        fs::directory_iterator entries(root.path, error);
        if (error)
            throw std::invalid_argument(root.source + " requires a readable directory: " +
                                        root.path.string() + " (" + error.message() + ")");
        root.path = fs::absolute(root.path);
        return root;
    }
    const fs::path home = env.home ? env.home : "";
    const fs::path xdg = env.xdg ? env.xdg : "";
    const auto local = home / ".local/share";
    std::error_code error;
    if (xdg.is_absolute() || home.is_absolute()) {
        auto path = (xdg.is_absolute() ? xdg : local) / "earthforge";
        if (fs::is_directory(path, error))
            return {path, xdg.is_absolute() ? "XDG_DATA_HOME" : "XDG default"};
    }
    if (home.is_absolute() && fs::is_directory(local / "openroadcode", error))
        return {local / "openroadcode", "legacy OpenRoadCode"};
    return {{}, "none"};
}

inline AssetPath road_archive(const std::string& cli, const AssetEnvironment& env,
                              const AssetPath& root) {
    AssetPath result;
    if (!cli.empty())
        result = {cli, "--road-archive"};
    else if (env.archive)
        result = {env.archive, "EARTHFORGE_ROAD_ARCHIVE"};
    else if (!root.path.empty())
        result = {root.path / "maps/vector/openroadcode.mbtiles", root.source + " default"};
    else
        throw std::invalid_argument("No road archive found. Set EARTHFORGE_ASSET_ROOT or "
                                    "EARTHFORGE_ROAD_ARCHIVE, or supply --map-pack");
    std::error_code error;
    if (!fs::is_regular_file(result.path, error) || !std::ifstream(result.path, std::ios::binary))
        throw std::invalid_argument(result.source + " requires a readable road archive: " +
                                    result.path.string() + ". Check EARTHFORGE_ROAD_ARCHIVE");
    result.path = fs::absolute(result.path);
    return result;
}
} // namespace earthforge::viewer
