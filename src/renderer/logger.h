#pragma once

// A renderer's diagnostics: warnings and debug
// output go to its sink (the CLI's standard error, the Hydra delegate's
// TF_WARN, later Python's logging), with debug output per category ("mdl",
// "gpu", "lights") and warnings that should appear once deduplicated per
// renderer, not per process.
//
// Code that has its renderer's logger at hand uses it; deep code (MDL
// compilation, device internals) uses logging::Current(), the logger bound
// to the calling thread (logging::Bind, which renderers install on the
// threads they run) or else the process default, which writes to standard
// error with the environment's debug categories (PRISM_MDL_VERBOSE and so on).

#include "core/internal_export.h"
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// LogLevel and LogSink are public (the renderer's options).
#include "prism/options.h"

namespace prism {

// A failure that leaves a material rendering wrong without failing the
// load: the material failed to compile (magenta), or a texture it names
// cannot be found or read. Strict mode (SceneOptions::strict)
// turns them into an error. `material` names the material (a USD
// prim path, a glTF or OBJ material, a MaterialX document), `file` the
// texture (empty: none is involved).
struct MaterialProblem {
    std::string material, file, reason;
    // Only strict mode counts it: something that is normal without it (an
    // optional texture pack that is not installed) or that a scene with the
    // default settings has always rendered around (a dome texture that is
    // missing renders a white dome). Without strict mode it is not reported.
    bool strictOnly = false;
};

class PRISM_INTERNAL_API Logger {
public:
    // An empty sink writes to standard error (debug output to standard
    // output, as the verbose switches always did).
    explicit Logger(LogSink sink = {}, LogLevel level = LogLevel::Warning,
                    std::vector<std::string> debugCategories = {});

    // Messages below `level` are dropped, except debug messages of the
    // debug categories.
    bool enabled(LogLevel level, std::string_view category) const;
    void log(LogLevel level, std::string_view category, std::string_view message) const;
    void debug(std::string_view category, std::string_view message) const { log(LogLevel::Debug, category, message); }
    void warning(std::string_view category, std::string_view message) const
    {
        log(LogLevel::Warning, category, message);
    }
    // True the first time this logger sees `key`.
    bool once(std::string_view key) const;
    // A warning this logger reports once per `key`.
    void warnOnce(std::string_view category, std::string_view key, std::string_view message) const;

    // Material problems of this renderer (see MaterialProblem), recorded by
    // the code that finds them (deep code through logging::ReportProblem) and
    // taken by Scene::commit. The same problem is recorded once.
    void reportProblem(MaterialProblem problem) const;
    std::vector<MaterialProblem> takeProblems() const;
    // `published` (the name a texture has in the material cache) stands for
    // the file the scene authored, in problems that only know the former.
    void aliasFile(std::string published, std::string authored) const;
    std::string authoredFile(std::string const& published) const;

    // Standard error (debug: standard output) with a "PrismRT: " prefix.
    static void StandardSink(LogLevel level, std::string_view category, std::string_view message);

private:
    LogSink m_sink;
    LogLevel m_level;
    std::vector<std::string> m_debugCategories;
    mutable std::mutex m_mutex;
    mutable std::set<std::string, std::less<>> m_seen;
    mutable std::vector<MaterialProblem> m_problems;
    mutable std::set<std::string> m_problemKeys;
    mutable std::map<std::string, std::string> m_aliases;
};

namespace logging {

// The logger bound to the calling thread, else the process default.
PRISM_INTERNAL_API Logger const& Current();
// The process default: standard error, the environment's debug categories.
PRISM_INTERNAL_API Logger const& Default();

// Binds a logger to the calling thread for a scope.
class PRISM_INTERNAL_API Bind {
public:
    explicit Bind(Logger const* logger);
    ~Bind();
    Bind(Bind const&) = delete;
    Bind& operator=(Bind const&) = delete;

private:
    Logger const* m_previous;
};

// Names the material the calling thread is loading, for the problems found
// below it (ReportProblem, the MDL compiler's resource messages). Scopes nest;
// the innermost label wins.
class PRISM_INTERNAL_API ProblemScope {
public:
    explicit ProblemScope(std::string label);
    ~ProblemScope();
    ProblemScope(ProblemScope const&) = delete;
    ProblemScope& operator=(ProblemScope const&) = delete;
    // The calling thread's label (empty: none).
    static std::string const& Label();
    // Whether a scope is active on this thread.
    static bool Active();

private:
    std::string m_previous;
    bool m_previousActive;
};

// Records a problem of the calling thread's material on its logger.
PRISM_INTERNAL_API void ReportProblem(std::string file, std::string reason, bool strictOnly = false);

// Debug output of `category` is enabled for the calling thread's logger.
inline bool Debug(std::string_view category) { return Current().enabled(LogLevel::Debug, category); }

} // namespace logging
} // namespace prism
