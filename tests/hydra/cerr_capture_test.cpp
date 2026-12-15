// CerrCapture (cerr_capture.h) under concurrent writers: threads write whole
// lines to std::cerr while the main thread opens and closes capture windows,
// as the delegate's workers do while a Hydra test renders. Every line must
// arrive exactly once and intact, either in a capture or in the forwarded
// stream; a std::ostringstream swapped into std::cerr corrupts the heap here.
//   prism_hydra_cerr_capture
#include "cerr_capture.h"

#include <atomic>
#include <cstdio>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr int kWriters = 8;
constexpr int kLines = 20000;

// Adds each line of `text` to `seen`; false if a line is not one a writer wrote.
bool Count(std::string const& text, std::map<std::string, int>* seen)
{
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        if (line.rfind("writer ", 0) != 0) return false;
        ++(*seen)[line];
    }
    return text.empty() || text.back() == '\n';
}

} // namespace

int main()
{
    // Forwarded writes go here; CerrCapture serialises them, so a plain buffer will do. It stays
    // installed until exit, so it is never destroyed.
    static auto* forwarded = new std::stringbuf;
    std::cerr.rdbuf(forwarded);
    prism_test::CerrCapture::Instance();

    std::atomic<bool> start{false};
    std::vector<std::thread> writers;
    for (int w = 0; w < kWriters; ++w) {
        writers.emplace_back([w, &start] {
            while (!start.load()) std::this_thread::yield();
            for (int i = 0; i < kLines; ++i) {
                const std::string line = "writer " + std::to_string(w) + " line " + std::to_string(i) + "\n";
                std::cerr << line;
            }
        });
    }

    std::map<std::string, int> seen;
    bool wellFormed = true;
    start.store(true);
    for (int window = 0; window < 2000; ++window) {
        prism_test::ScopedCerrCapture capture;
        std::this_thread::yield();
        wellFormed &= Count(capture.End(), &seen);
    }
    for (auto& writer : writers) writer.join();
    wellFormed &= Count(forwarded->str(), &seen);
    size_t missing = 0, repeated = 0;
    for (int w = 0; w < kWriters; ++w)
        for (int i = 0; i < kLines; ++i) {
            const auto found = seen.find("writer " + std::to_string(w) + " line " + std::to_string(i));
            if (found == seen.end()) ++missing;
            else if (found->second != 1) ++repeated;
        }
    const bool ok = wellFormed && missing == 0 && repeated == 0 && seen.size() == size_t(kWriters) * kLines;
    std::fprintf(stdout, "%s: %zu lines, %zu missing, %zu repeated%s\n", ok ? "OK" : "FAILED", seen.size(), missing,
                 repeated, wellFormed ? "" : ", malformed lines");
    return ok ? 0 : 1;
}
