// SPDX-License-Identifier: MIT
#include <OpenThreads/Atomic>
#include <array>
#include <atomic>
#include <barrier>
#include <iostream>
#include <osg/Group>
#include <thread>

#if !defined(_OPENTHREADS_ATOMIC_USE_GCC_BUILTINS) || defined(_OPENTHREADS_ATOMIC_USE_MUTEX) || \
    defined(_OPENTHREADS_ATOMIC_USE_WIN32_INTERLOCKED) || defined(_OPENTHREADS_ATOMIC_USE_SUN) || \
    defined(_OPENTHREADS_ATOMIC_USE_MIPOSPRO_BUILTINS) || defined(_OPENTHREADS_ATOMIC_USE_BSD_ATOMIC)
#error "Unsupported or ambiguous OpenThreads atomic configuration"
#endif

namespace {
constexpr unsigned workers = 8;
constexpr unsigned iterations = 1000000;

template <class Function> void concurrent(Function operation) {
    std::barrier start(workers);
    std::array<std::thread, workers> threads;
    for (unsigned i = 0; i < workers; ++i) {
        threads[i] = std::thread([&, i] {
            start.arrive_and_wait();
            operation(i);
        });
    }
    for (auto& thread : threads)
        thread.join();
}

bool trial() {
    OpenThreads::Atomic count;
    concurrent([&](unsigned) {
        for (unsigned i = 0; i < iterations; ++i)
            ++count;
    });
    const unsigned increments = count;
    concurrent([&](unsigned) {
        for (unsigned i = 0; i < iterations; ++i)
            --count;
    });
    std::cout << "increments=" << increments << " after_decrements=" << unsigned(count) << std::endl;
    if (increments != workers * iterations || unsigned(count) != 0)
        return false;

    // Each slot must have exactly one successful null-to-token transition.
    std::array<OpenThreads::AtomicPtr, 4096> slots{};
    std::array<unsigned, workers> tokens{};
    std::array<std::atomic<unsigned>, 4096> wins{};
    concurrent([&](unsigned id) {
        for (unsigned i = 0; i < slots.size(); ++i) {
            if (slots[i].assign(&tokens[id], nullptr))
                ++wins[i];
        }
    });
    for (unsigned i = 0; i < slots.size(); ++i) {
        auto* winner = slots[i].get();
        if (wins[i] != 1 || !winner || slots[i].assign(nullptr, nullptr) ||
            !slots[i].assign(nullptr, winner) || slots[i].get())
            return false;
    }
    std::cout << "PASS pointer CAS" << std::endl;

    // Hold a permanent owner across both phases. Separate phases expose lost
    // updates even when interleaved ref/unref pairs would cancel each other.
    osg::ref_ptr<osg::Group> owner = new osg::Group;
    auto* node = owner.get();
    constexpr int references = 100000;
    // Also exercise the out-of-line decrement in libosg. A corrected consumer
    // header must not hide a stale Referenced.cpp object in the shared library.
    for (bool library : {false, true}) {
        concurrent([&](unsigned) {
            for (int i = 0; i < references; ++i)
                node->ref();
        });
        if (node->referenceCount() != 1 + int(workers) * references)
            return false;
        concurrent([&](unsigned) {
            for (int i = 0; i < references; ++i) {
                if (library)
                    node->unref_nodelete();
                else
                    node->unref();
            }
        });
        std::cout << (library ? "libosg" : "inline")
                  << " remaining_references=" << node->referenceCount() << std::endl;
        if (node->referenceCount() != 1)
            return false;
    }
    return true;
}
} // namespace

int main() {
    for (int i = 1; i <= 3; ++i) {
        std::cout << "OpenThreads trial " << i << std::endl;
        if (!trial())
            return 1;
    }
    std::cout << "PASS OpenThreads atomic and OSG reference counting" << std::endl;
}
