#pragma once

#include <prism/session.h>
#include "core/progress.h"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

namespace cli {

// The progress line on stderr: the loading stage, then a bar per colour
// render. A monitor thread prints four times a second what the renderer's
// prism::Progress model (loading) and the session's progress callback
// (rendering) last reported, so nothing in the render path waits on it. On a
// terminal it rewrites one line with \r; otherwise (logs, CTest) it prints a
// plain line per stage and per 10%.
class ProgressPrinter {
public:
    explicit ProgressPrinter(bool enabled);
    ~ProgressPrinter() { Stop(); }

    // The renderer's progress model (its material and texture counts).
    void SetModel(prism::Progress* model);
    // An empty stage clears the line (before other output).
    void Stage(std::string text);
    // With a time limit, the progress is at least its elapsed fraction.
    void BeginRender(bool adaptive, std::string label, double timeLimit);
    // The session's progress callback (on its thread).
    void Update(prism::ProgressInfo const& info);
    void EndRender();
    void Stop();

private:
    static std::string Duration(double seconds);
    // Called with m_mutex held.
    double Fraction() const;
    // Called with m_mutex held. `fraction` overrides the reported one (1 at the end).
    std::string Line(double fraction = -1.0);
    void Print(std::string const& text, bool final);
    void Run();

    bool m_enabled = false, m_terminal = false, m_stop = false, m_adaptive = false, m_rendering = false;
    double m_timeLimit = 0.0;
    // Sample rate for the ETA (samples per second, smoothed).
    double m_rate = 0.0, m_rateSamples = 0.0, m_rateTime = 0.0;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::thread m_thread;
    std::string m_stage;
    prism::ProgressInfo m_info;
    prism::Progress* m_model = nullptr;
    std::chrono::steady_clock::time_point m_renderStart;
    int m_lastDecile = -1;
    size_t m_width = 0;
};

} // namespace cli
