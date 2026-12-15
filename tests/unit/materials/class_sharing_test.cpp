// SharedClasses (material/class_sharing.h): which class parameters the materials of one class keep as
// arguments, and which group later materials join.
#include "material/class_sharing.h"

#include <cstdio>

namespace {

using Probe = MDLMaterial::ClassProbe;
using prism::material::SharedClasses;

int failures = 0;
void check(bool condition, const char* message)
{
    if (condition) return;
    std::fprintf(stderr, "FAILED: %s\n", message);
    ++failures;
}

Probe probe(const char* key, const char* coat, const char* roughness)
{
    Probe result;
    result.key = key;
    result.parameters = {{"coat", "surface/coat", coat, false},
                         {"roughness", "surface/roughness", roughness, false},
                         {"file", "image/file", "", true}};
    return result;
}

} // namespace

int main()
{
    using Names = std::set<std::string>;
    {
        SharedClasses classes;
        const Probe a = probe("k", "0", "0.1"), b = probe("k", "0", "0.2"), other = probe("l", "0", "0.1");
        auto kept = classes.assign({{&a, {}}, {&b, {}}, {&other, {}}, {nullptr, {}}});
        check(kept[0].uniforms == Names{"file", "roughness"}, "what differs and resources stay arguments");
        check(kept[0].inputs == Names{"file", "roughness"}, "the inputs pruning leaves are the surface's");
        check(kept[1].uniforms == kept[0].uniforms && kept[0].joined && kept[1].joined, "one class, one program");
        check(kept[2].uniforms == Names{"file"} && !kept[2].joined, "another class has a program of its own");
        check(kept[3].uniforms.empty() && !kept[3].joined, "no probe, no sharing");
        // Later materials: the same values of what is folded join, whatever the arguments.
        const Probe c = probe("k", "0", "0.9"), d = probe("k", "1", "0.1"), e = probe("k", "1", "0.3");
        kept = classes.assign({{&c, {}}});
        check(kept[0].joined && kept[0].uniforms == Names{"file", "roughness"}, "a material that agrees joins");
        // A folded value that differs: a group of its own, and the first one is unchanged.
        kept = classes.assign({{&d, {}}, {&e, {}}});
        check(kept[0].joined && kept[0].uniforms == Names{"file", "roughness"}, "the disagreeing ones share");
        kept = classes.assign({{&a, {}}, {&d, {}}});
        check(kept[0].joined && kept[1].joined && kept[0].uniforms == Names{"file", "roughness"},
              "both groups still accept materials");
        // A unit whose own materials differ in what the groups fold cannot join them.
        kept = classes.assign({{&a, {"coat"}}});
        check(!kept[0].joined && kept[0].uniforms == Names{"coat", "file"}, "a varying folded value makes a group");
    }
    {
        // A template group's varying values stay arguments of every unit of the class.
        SharedClasses classes;
        const Probe a = probe("k", "0", "0.1"), b = probe("k", "0", "0.1");
        auto kept = classes.assign({{&a, {"coat"}}, {&b, {}}});
        check(kept[0].uniforms == Names{"coat", "file"} && kept[1].uniforms == kept[0].uniforms,
              "a unit's varying values are kept by all");
    }
    if (!failures) std::printf("PASSED\n");
    return failures ? 1 : 0;
}
