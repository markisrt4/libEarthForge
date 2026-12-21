#include "earthforge/datasets/residency.hpp"
#include <stdexcept>

using namespace earthforge;
namespace {
void check(bool value) {
    if (!value)
        throw std::runtime_error("Residency invariant failed");
}
} // namespace
int main() {
    Dataset a{"a", "credit", DatasetKind::imagery, "a"};
    Dataset b{"b", "credit", DatasetKind::imagery, "b"};
    a.decoded_bytes = 80;
    b.decoded_bytes = 40;
    Residency residency(100);
    check(residency.admit(a));
    check(!residency.admit(a));
    check(!residency.admit(b));
    check(residency.release("a"));
    check(!residency.loaded("a"));
    check(!residency.admit(b));
    check(residency.used_bytes() == 80);
    residency.retired("a");
    check(residency.admit(b));
    check(residency.loaded("b"));
    check(residency.phase("b") == ResidencyPhase::resident);
    check(residency.release("b"));
    check(!residency.release("b"));
    residency.retired("b");
    check(residency.used_bytes() == 0);
    check(residency.admit(a));
    residency.retired("a");
    check(residency.used_bytes() == 0);
}
