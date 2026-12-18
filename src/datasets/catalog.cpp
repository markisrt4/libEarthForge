#include "earthforge/datasets/catalog.hpp"
#include <stdexcept>
#include <utility>

namespace earthforge {
namespace fs = std::filesystem;
Catalog::Catalog(const fs::path& root, std::vector<Dataset> files) {
    const auto base = fs::canonical(root);
    if (!fs::is_directory(base))
        throw std::invalid_argument("Invalid dataset root");
    for (auto& file : files) {
        if (file.id.find_first_not_of(" \t\r\n") == std::string::npos ||
            file.attribution.find_first_not_of(" \t\r\n") == std::string::npos ||
            file.path.is_absolute() || files_.contains(file.id))
            throw std::invalid_argument("Invalid dataset metadata");
        file.path = fs::canonical(base / file.path);
        const auto relative = file.path.lexically_relative(base);
        if (relative.empty() || *relative.begin() == ".." || !fs::is_regular_file(file.path))
            throw std::invalid_argument("Invalid dataset file");
        const auto id = file.id;
        files_.emplace(id, std::move(file));
    }
}
const Dataset* Catalog::preferred(DatasetKind kind) const {
    const Dataset* best = nullptr;
    for (const auto& [id, file] : files_)
        if (file.kind == kind && (!best || file.priority > best->priority))
            best = &file;
    return best;
}
} // namespace earthforge
