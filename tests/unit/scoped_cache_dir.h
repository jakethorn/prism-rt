#pragma once

// A test's own cache folder: created under the temporary directory, named in
// PRISM_CACHE_DIR, and removed when the test ends, also when it ends in a
// failed check (the destructor runs on return and on exceptions caught in
// main) or through std::exit (an atexit hook). PRISM_TEST_KEEP_CACHE=1 keeps
// it for a look. Construct it first in main: the runtime reads
// PRISM_CACHE_DIR at its first use.

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

class ScopedCacheDir {
public:
    explicit ScopedCacheDir(std::string const& name, bool setEnvironment = true)
    {
#ifdef _WIN32
        const auto process = std::to_string(_getpid());
#else
        const auto process = std::to_string(getpid());
#endif
        m_path = std::filesystem::temp_directory_path() / ("prism-test-" + name + "-" + process);
        std::error_code ec;
        std::filesystem::remove_all(m_path, ec);
        std::filesystem::create_directories(m_path, ec);
        if (setEnvironment) {
#ifdef _WIN32
            _putenv_s("PRISM_CACHE_DIR", m_path.string().c_str());
#else
            setenv("PRISM_CACHE_DIR", m_path.string().c_str(), 1);
#endif
        }
        Instance() = this;
        static bool registered = (std::atexit([] { if (Instance()) Instance()->remove(); }), true);
        (void)registered;
    }
    ~ScopedCacheDir()
    {
        remove();
        if (Instance() == this) Instance() = nullptr;
    }
    ScopedCacheDir(ScopedCacheDir const&) = delete;
    ScopedCacheDir& operator=(ScopedCacheDir const&) = delete;

    std::filesystem::path const& path() const { return m_path; }

    void remove()
    {
        if (m_removed) return;
        if (const char* keep = std::getenv("PRISM_TEST_KEEP_CACHE"); keep && *keep == '1') return;
        // Files can stay open for a moment after a service is gone.
        for (int attempt = 0; attempt < 10; ++attempt) {
            std::error_code ec;
            std::filesystem::remove_all(m_path, ec);
            if (!std::filesystem::exists(m_path)) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        m_removed = true;
    }

private:
    static ScopedCacheDir*& Instance()
    {
        static ScopedCacheDir* instance = nullptr;
        return instance;
    }
    std::filesystem::path m_path;
    bool m_removed = false;
};
