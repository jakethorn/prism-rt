#pragma once

// The registry of DocumentLoader's in-memory repairs (loader.h): each repair
// has a stable kebab-case name, a one-line description and the function that
// applies it, in the order load() runs them. MaterialXRepairs is the set of
// repairs a load applies, parsed from the renderer's setting
// (prism:materials:materialxRepairs, PRISM_MATERIALX_REPAIRS):
//
//     all                every repair but the opt-in ones (the default)
//     none               no repair: the document as MaterialX's MDL generator
//                        alone would compile it
//     -name,+name,...    from all (or from a leading all/none), each item
//                        disables (-) or enables (+ or a bare name) one repair
//
// Standard library types only: the renderer and the front ends include it.

#include "core/internal_export.h"

#include <bitset>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace materialx_repairs {

struct RepairContext; // repairs.h

// When load() runs a repair: on the authored document (before the standard
// library is attached), with the library attached (repairs that read
// declared defaults or graph implementations), or after pruning (rewrites
// of the graphs pruning leaves).
enum class RepairStage { Authored, Library, Pruned };

struct Repair {
    std::string_view name;
    std::string_view description;
    RepairStage stage;
    // Without it, documents that need it fail to load or to generate (they
    // render as the error material) rather than rendering differently.
    bool neededToLoad;
    // Applies it. Repairs that share one pass have the same 'run': it runs once,
    // at the first of them that is enabled, and applies those enabled.
    void (*run)(RepairContext& context);
    // Off unless named (+name): not part of the default set, "all" or the
    // empty spec.
    bool optIn = false;
};

// Every repair, in the order load() runs them within a stage.
PRISM_INTERNAL_API std::span<const Repair> Registry();
// The repair named `name`, or null.
PRISM_INTERNAL_API Repair const* FindRepair(std::string_view name);

} // namespace materialx_repairs

// A set of enabled repairs (default: all of them).
class PRISM_INTERNAL_API MaterialXRepairs
{
public:
    static constexpr size_t kMaxRepairs = 64;

    MaterialXRepairs();
    static MaterialXRepairs All();
    static MaterialXRepairs None();
    // The set `spec` names (the syntax above; items are separated by commas,
    // spaces around them are ignored, an empty spec is all). Unknown names are
    // ignored, each with a line in `warnings`.
    static MaterialXRepairs Parse(std::string_view spec, std::vector<std::string>* warnings = nullptr);

    bool enabled(std::string_view name) const;
    void set(std::string_view name, bool enabled);
    bool all() const;
    bool none() const;
    // The canonical spec: "all", "none", the changes from the default set
    // ("-a,+b") or the enabled repairs ("none,+a,+b"), whichever is shorter,
    // in registry order.
    // Equal sets have equal specs; Parse(spec()) is this set.
    std::string spec() const;

    bool operator==(MaterialXRepairs const& other) const { return m_enabled == other.m_enabled; }

private:
    std::bitset<kMaxRepairs> m_enabled;
};
