#pragma once

// Class sharing (MaterialOptions::CompileMode::Shared): materials whose
// unfolded MDL class is the same compile into one program. The class
// parameters (and the closure branches they prune) that all of them agree on
// are folded; the others stay arguments. Every material is still compiled
// from its own document, so a program is only ever shared through the program
// cache's own key: a wrong grouping costs programs, never images.

#include "core/internal_export.h"
#include "material/mdl/mdl_material.h"

#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace prism::material {

class PRISM_INTERNAL_API SharedClasses {
public:
    struct Unit {
        const MDLMaterial::ClassProbe* probe = nullptr; // null: a material of its own
        // Uniforms (GeneratedUniform::name) whose values differ among the
        // materials the unit stands for (a template group).
        std::set<std::string> varying;
    };
    // What a unit's compile keeps as arguments: the compiled parameters by
    // uniform name, and the surface inputs pruning treats as varying.
    struct Kept {
        std::set<std::string> uniforms, inputs;
        // The unit has the program of another unit, of this call or earlier.
        bool joined = false;
    };
    // A group never changes once made: a unit joins one whose folded values
    // it agrees with, and otherwise starts another with the units of the same
    // call it can share with.
    std::vector<Kept> assign(std::vector<Unit> const& units);

private:
    struct Group {
        std::vector<char> kept;
        std::vector<std::string> folded;
    };
    std::mutex m_mutex;
    std::map<std::string, std::vector<Group>> m_groups; // by ClassProbe::key
};

// The document's node categories and connected inputs, whatever its names and
// values: only materials with equal signatures may have one class. Empty: the
// document does not load.
PRISM_INTERNAL_API std::string ClassSignature(const std::string& mtlxPath);

} // namespace prism::material
