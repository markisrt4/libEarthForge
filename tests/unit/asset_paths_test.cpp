// SPDX-License-Identifier: MIT
#include "../../apps/earthforge-viewer/asset_paths.hpp"
#include <gtest/gtest.h>

namespace {
using namespace earthforge::viewer;

class AssetPaths : public testing::Test {
  protected:
    fs::path home, legacy, xdg, configured;
    AssetEnvironment env{nullptr, nullptr, nullptr, nullptr};

    void SetUp() override {
        auto pattern = (fs::temp_directory_path() / "earthforge paths-XXXXXX").string();
        ASSERT_NE(nullptr, mkdtemp(pattern.data()));
        home = pattern;
        legacy = home / ".local/share/openroadcode";
        xdg = home / "data";
        configured = home / "configured";
        env.home = home.c_str();
        env.xdg = xdg.c_str();
    }

    void TearDown() override {
        if (!home.empty())
            fs::remove_all(home);
    }
};

TEST_F(AssetPaths, PriorityAndXdgDefaults) {
    EXPECT_TRUE(asset_root("", env).path.empty());
    fs::create_directories(legacy);
    EXPECT_EQ(asset_root("", env).path, legacy);
    fs::create_directories(xdg / "earthforge");
    EXPECT_EQ(asset_root("", env).path, xdg / "earthforge");
    fs::create_directories(configured);
    env.root = configured.c_str();
    EXPECT_EQ(asset_root("", env).path, configured);
    EXPECT_EQ(asset_root(legacy.string(), env).source, "--asset-root");
    env.root = nullptr;
    env.xdg = "relative";
    fs::create_directories(home / ".local/share/earthforge");
    EXPECT_EQ(asset_root("", env).path, home / ".local/share/earthforge");
    env.home = nullptr;
    EXPECT_TRUE(asset_root("", env).path.empty());
}

TEST_F(AssetPaths, ExplicitErrorsNeverFallBack) {
    fs::create_directories(legacy);
    env.root = configured.c_str();
    EXPECT_THROW(asset_root("", env), std::invalid_argument);
    EXPECT_EQ(asset_root(legacy.string(), env).path, legacy);
    env.root = "";
    EXPECT_THROW(asset_root("", env), std::invalid_argument);
    env.root = legacy.c_str();
    EXPECT_THROW(asset_root(configured.string(), env), std::invalid_argument);
    std::ofstream(configured) << "file";
    EXPECT_THROW(asset_root(configured.string(), env), std::invalid_argument);
}

TEST_F(AssetPaths, IndependentArchiveOverrides) {
    const auto archive = configured / "maps/vector/openroadcode.mbtiles";
    fs::create_directories(archive.parent_path());
    const auto root = asset_root(configured.string(), env);
    EXPECT_THROW(road_archive("", env, root), std::invalid_argument);
    std::ofstream(archive) << "fixture";
    EXPECT_EQ(road_archive("", env, root).path, archive);
    env.archive = home.c_str();
    EXPECT_THROW(road_archive("", env, root), std::invalid_argument);
    EXPECT_EQ(road_archive(archive.string(), env, root).source, "--road-archive");
    const auto other = home / "other.mbtiles";
    std::ofstream(other) << "override";
    env.archive = other.c_str();
    EXPECT_EQ(road_archive("", env, {}).path, other);
    EXPECT_EQ(road_archive("", env, root).path, other);
    EXPECT_THROW(road_archive(legacy.string(), env, root), std::invalid_argument);
}
} // namespace
