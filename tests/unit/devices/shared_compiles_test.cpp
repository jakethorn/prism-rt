// Process-wide compile sharing without a device
// (src/device/vulkan/shared_compiles.h): one compile per key across callers,
// results shared, a cancelled or throwing compile not reused, a waiter's
// cancel, distinct keys at once.
//   prism_shared_compiles_test
#include "device/vulkan/shared_compiles.h"

#include <atomic>
#include <chrono>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

int failures = 0;
void check(bool condition, std::string const& message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

using prism::device::vulkan::SharedCompiles;

struct Result {
    bool ok = false;
    bool cancelled = false;
    int value = 0;
};

void Sharing()
{
    using namespace std::chrono_literals;
    auto usable = [](Result const& r) { return r.ok || !r.cancelled; };
    // Two callers, one key: one compile, both get its result.
    {
        SharedCompiles<Result> compiles;
        std::atomic<int> compiled{0};
        auto compile = [&] {
            ++compiled;
            std::this_thread::sleep_for(200ms);
            return Result{true, false, 42};
        };
        bool sharedA = false, sharedB = false;
        auto a = std::async(std::launch::async, [&] { return compiles.run("k", compile, usable, nullptr, &sharedA); });
        std::this_thread::sleep_for(50ms);
        auto b = std::async(std::launch::async, [&] { return compiles.run("k", compile, usable, nullptr, &sharedB); });
        const auto ra = a.get(), rb = b.get();
        check(compiled == 1, "one compile for two callers of a key (" + std::to_string(compiled.load()) + ")");
        check(ra && rb && ra->value == 42 && rb->value == 42, "both callers get the result");
        check(sharedA != sharedB, "exactly one caller got the other's result");
        check(compiles.running() == 0, "no key left running");
        // Later: compiled again (the SPIR-V cache serves later callers, not this).
        (void)compiles.run("k", compile, usable);
        check(compiled == 2, "a finished key compiles again when asked again");
    }
    // A cancelled compile is not reused: the waiter compiles itself.
    {
        SharedCompiles<Result> compiles;
        std::atomic<int> compiled{0};
        auto a = std::async(std::launch::async, [&] {
            return compiles.run("k", [&] {
                ++compiled;
                std::this_thread::sleep_for(200ms);
                return Result{false, true, 0};
            }, usable);
        });
        std::this_thread::sleep_for(50ms);
        bool shared = true;
        const auto rb = compiles.run("k", [&] {
            ++compiled;
            return Result{true, false, 7};
        }, usable, nullptr, &shared);
        a.get();
        check(compiled == 2 && rb && rb->value == 7 && !shared, "a cancelled compile is compiled again by its waiter");
    }
    // A compile that throws: the waiter compiles itself.
    {
        SharedCompiles<Result> compiles;
        auto a = std::async(std::launch::async, [&] {
            try {
                (void)compiles.run("k", [&]() -> Result {
                    std::this_thread::sleep_for(200ms);
                    throw std::runtime_error("expected");
                }, usable);
            } catch (std::runtime_error const&) {
                return true;
            }
            return false;
        });
        std::this_thread::sleep_for(50ms);
        const auto rb = compiles.run("k", [] { return Result{true, false, 9}; }, usable);
        check(a.get(), "a throwing compile throws to its caller");
        check(rb && rb->value == 9, "a throwing compile is compiled again by its waiter");
    }
    // A waiter cancelled while it waits returns nothing.
    {
        SharedCompiles<Result> compiles;
        std::atomic<bool> cancel{false};
        auto a = std::async(std::launch::async, [&] {
            return compiles.run("k", [] {
                std::this_thread::sleep_for(300ms);
                return Result{true, false, 1};
            }, usable);
        });
        std::this_thread::sleep_for(50ms);
        auto b = std::async(std::launch::async, [&] { return compiles.run("k", [] { return Result{}; }, usable, &cancel); });
        std::this_thread::sleep_for(50ms);
        cancel = true;
        check(!b.get(), "a cancelled waiter returns nothing");
        check(a.get().has_value(), "the compile itself finishes");
    }
    // Distinct keys compile at the same time.
    {
        SharedCompiles<Result> compiles;
        std::atomic<int> running{0}, most{0};
        auto compile = [&] {
            const int now = ++running;
            for (int seen = most.load(); now > seen && !most.compare_exchange_weak(seen, now);) {}
            std::this_thread::sleep_for(150ms);
            --running;
            return Result{true, false, 0};
        };
        auto a = std::async(std::launch::async, [&] { return compiles.run("a", compile, usable); });
        auto b = std::async(std::launch::async, [&] { return compiles.run("b", compile, usable); });
        a.get();
        b.get();
        check(most == 2, "distinct keys compile at once");
    }
}

} // namespace

int main()
{
    Sharing();
    if (failures) return 1;
    std::cout << "shared compiles: all checks passed\n";
    return 0;
}
