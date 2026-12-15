// The CLI's progress line (progress_printer.h).
#include "progress_printer.h"

#include <algorithm>
#include <iostream>
#include <sstream>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace cli {

ProgressPrinter::ProgressPrinter(bool enabled) : m_enabled(enabled)
{
    if (!m_enabled) return;
#ifdef _WIN32
    m_terminal = _isatty(_fileno(stderr)) != 0;
#else
    m_terminal = isatty(fileno(stderr)) != 0;
#endif
    m_thread = std::thread([this] { Run(); });
}

void ProgressPrinter::SetModel(prism::Progress* model)
{
    std::lock_guard lock(m_mutex);
    m_model = model;
}

void ProgressPrinter::Stage(std::string text)
{
    if (!m_enabled) return;
    std::lock_guard lock(m_mutex);
    m_stage = std::move(text);
    m_rendering = false;
    if (m_stage.empty() && m_terminal && m_width) {
        std::cerr << '\r' << std::string(m_width, ' ') << '\r' << std::flush;
        m_width = 0;
    }
}

void ProgressPrinter::BeginRender(bool adaptive, std::string label, double timeLimit)
{
    if (!m_enabled) return;
    std::lock_guard lock(m_mutex);
    m_rendering = true;
    m_info = {};
    m_adaptive = adaptive;
    m_timeLimit = timeLimit;
    m_rate = m_rateSamples = m_rateTime = 0.0;
    m_stage = std::move(label);
    m_renderStart = std::chrono::steady_clock::now();
    m_lastDecile = -1;
}

void ProgressPrinter::Update(prism::ProgressInfo const& info)
{
    if (!m_enabled) return;
    std::lock_guard lock(m_mutex);
    if (info.phase == "rendering") m_info = info;
}

void ProgressPrinter::EndRender()
{
    if (!m_enabled) return;
    std::lock_guard lock(m_mutex);
    if (m_rendering) Print(Line(1.0), true);
    m_rendering = false;
    m_stage.clear();
}

void ProgressPrinter::Stop()
{
    if (!m_thread.joinable()) return;
    { std::lock_guard lock(m_mutex); m_stop = true; }
    m_wake.notify_all();
    m_thread.join();
    // A render cut short (an error) keeps its last line; end it so the
    // error starts on a line of its own.
    if (m_terminal && m_width) std::cerr << '\n' << std::flush;
    m_width = 0;
}

std::string ProgressPrinter::Duration(double seconds)
{
    const long total = long(std::max(0.0, seconds) + 0.5);
    return std::to_string(total / 60) + "m" + (total % 60 < 10 ? "0" : "") + std::to_string(total % 60) + "s";
}

double ProgressPrinter::Fraction() const
{
    double fraction = m_info.fraction;
    if (m_timeLimit > 0.0)
        fraction = std::max(fraction, std::min(1.0, std::chrono::duration<double>(
            std::chrono::steady_clock::now() - m_renderStart).count() / m_timeLimit));
    return fraction;
}

std::string ProgressPrinter::Line(double fraction)
{
    auto const& p = m_info;
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_renderStart).count();
    // GPU devices compile and upload before their first sample.
    if (fraction < 0.0 && p.samples == 0.0)
        return "Preparing the render device... " + Duration(elapsed);
    if (fraction < 0.0) fraction = Fraction();
    const int width = 20, filled = int(fraction * width + 1e-9);
    std::ostringstream line;
    line << '[' << std::string(filled, '#') << std::string(width - filled, '-') << "] "
         << int(fraction * 100.0) << "%  " << long(p.samples) << '/' << std::max(1, p.targetSamples) << " spp";
    if (m_adaptive) line << "  " << int(p.activeFraction * 100.0 + 0.5) << "% px active";
    line << "  " << Duration(elapsed) << " elapsed";
    // ETA: the samples left at the current rate (adaptive sampling may
    // stop the remaining pixels earlier), within the time limit.
    const double samples = p.samples;
    const double target = std::max(1, p.targetSamples);
    if (samples > m_rateSamples && elapsed > m_rateTime + 0.5) {
        const double rate = (samples - m_rateSamples) / (elapsed - m_rateTime);
        m_rate = m_rate > 0.0 ? 0.7 * m_rate + 0.3 * rate : rate;
        m_rateSamples = samples;
        m_rateTime = elapsed;
    }
    if (fraction < 1.0 && m_rate > 0.0) {
        double eta = (target - samples) / m_rate;
        if (m_timeLimit > 0.0) eta = std::min(eta, std::max(0.0, m_timeLimit - elapsed));
        line << ", ETA " << Duration(eta);
    }
    if (!m_stage.empty()) line << "  " << m_stage;
    return line.str();
}

void ProgressPrinter::Print(std::string const& text, bool final)
{
    if (m_terminal) {
        std::cerr << '\r' << text;
        if (text.size() < m_width) std::cerr << std::string(m_width - text.size(), ' ');
        m_width = final ? 0 : text.size();
        if (final) std::cerr << '\n';
        std::cerr << std::flush;
    } else {
        std::cerr << text << '\n' << std::flush;
    }
}

void ProgressPrinter::Run()
{
    std::string lastStage;
    std::unique_lock lock(m_mutex);
    while (!m_stop) {
        if (m_rendering) {
            const double fraction = Fraction();
            const int decile = int(fraction * 10.0);
            if (m_terminal) Print(Line(), false);
            else if (decile > m_lastDecile && decile < 10) { m_lastDecile = decile; Print(Line(), false); }
        } else if (!m_stage.empty()) {
            // Loading: the CLI's stage, with the material count while the
            // materials compile (prism::Progress, reported by the loaders).
            std::string text = m_stage;
            if (auto* model = m_model) {
                const auto snapshot = model->Read();
                auto const& materials = snapshot.phases[size_t(prism::Phase::Materials)];
                auto const& textures = snapshot.phases[size_t(prism::Phase::Textures)];
                if (materials.active && materials.total)
                    text += " (materials " + std::to_string(materials.done) + "/" + std::to_string(materials.total) + ")";
                else if (textures.active && textures.total)
                    text += " (textures " + std::to_string(textures.done) + "/" + std::to_string(textures.total) + ")";
            }
            if (m_terminal) Print(text + "...", false);
            else if (m_stage != lastStage) Print(m_stage + "...", false);
            lastStage = m_stage;
        }
        m_wake.wait_for(lock, std::chrono::milliseconds(250), [this] { return m_stop; });
    }
}

} // namespace cli
