// A link unit's reuse of earlier translations (link_unit_reuse.h), without
// the SDK: the one kept in this process first, then the one stored on disk;
// either is passed over when its images no longer resolve, a kept one is then
// dropped, and a usable stored one is kept for later sets.
//   prism_link_unit_reuse_test
#include "material/mdl/gpu/link_unit_reuse.h"

#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {

int failures = 0;
void check(bool condition, std::string const& message)
{
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

using prism::material::mdl_gpu::LinkUnitStores;
using prism::material::mdl_gpu::ReuseLinkUnit;

struct Unit {
    std::string origin;
    std::vector<unsigned char> present;
    bool imagesResolve = true;
};

struct Stores {
    std::map<std::string, std::shared_ptr<const Unit>> kept, stored;
    int loads = 0, drops = 0, keeps = 0;

    LinkUnitStores<Unit> view()
    {
        return {
            [this](std::string const& key) -> std::shared_ptr<const Unit> {
                auto found = kept.find(key);
                return found == kept.end() ? nullptr : found->second;
            },
            [this](std::string const& key) -> std::shared_ptr<const Unit> {
                ++loads;
                auto found = stored.find(key);
                return found == stored.end() ? nullptr : found->second;
            },
            [this](std::string const& key, std::shared_ptr<const Unit> unit) {
                ++keeps;
                kept[key] = std::move(unit);
            },
            [this](std::string const& key) {
                ++drops;
                kept.erase(key);
            },
        };
    }
};

std::shared_ptr<const Unit> MakeUnit(std::string origin, bool imagesResolve, size_t entries = 4)
{
    return std::make_shared<const Unit>(Unit{std::move(origin), std::vector<unsigned char>(entries, 1), imagesResolve});
}

std::shared_ptr<const Unit> Reuse(Stores& stores, std::string const& keptKey, std::string const& storedKey,
                                  size_t entries = 4)
{
    return ReuseLinkUnit<Unit>(stores.view(), keptKey, storedKey, entries,
                               [](Unit const& unit) { return unit.imagesResolve; });
}

} // namespace

int main()
{
    {
        Stores s;
        s.kept["k"] = MakeUnit("kept", true);
        s.stored["d"] = MakeUnit("stored", true);
        auto unit = Reuse(s, "k", "d");
        check(unit && unit->origin == "kept", "a usable kept translation comes first");
        check(s.loads == 0, "the disk is not read when a kept translation serves");
    }
    {
        Stores s;
        s.kept["k"] = MakeUnit("kept", false);
        s.stored["d"] = MakeUnit("stored", true);
        auto unit = Reuse(s, "k", "d");
        check(unit && unit->origin == "stored", "a kept translation naming a missing image falls to the stored one");
        check(s.drops == 1, "the unusable kept translation is dropped");
        check(s.kept.count("k") && s.kept["k"]->origin == "stored", "the stored translation is kept in its place");
    }
    {
        Stores s;
        s.stored["d"] = MakeUnit("stored", false);
        auto unit = Reuse(s, "k", "d");
        check(!unit, "a stored translation naming a missing image is translated anew");
        check(s.keeps == 0 && s.kept.empty(), "the unusable stored translation is not kept");
    }
    {
        Stores s;
        s.kept["k"] = MakeUnit("kept", false);
        s.stored["d"] = MakeUnit("stored", false);
        auto unit = Reuse(s, "k", "d");
        check(!unit, "both caches naming missing images: translated anew");
        check(s.kept.empty(), "nothing unusable stays kept");
    }
    {
        Stores s;
        s.kept["k"] = MakeUnit("kept", true, 8);
        s.stored["d"] = MakeUnit("stored", true, 8);
        auto unit = Reuse(s, "k", "d", 4);
        check(!unit, "translations of another shape are not reused");
    }
    {
        Stores s;
        s.stored["d"] = MakeUnit("stored", true);
        auto unit = Reuse(s, "", "d");
        check(unit && unit->origin == "stored", "a set without class keys still reuses the stored translation");
        check(s.keeps == 0, "a set without class keys keeps nothing");
    }
    {
        Stores s;
        s.kept["k"] = MakeUnit("kept", true);
        s.stored["d"] = MakeUnit("stored", true);
        auto unit = Reuse(s, "", "");
        check(!unit && s.loads == 0, "a set without keys uses neither cache");
    }
    {
        Stores s;
        s.kept["k"] = MakeUnit("kept", false);
        auto unit = Reuse(s, "k", "");
        check(!unit && s.loads == 0 && s.kept.empty(),
              "a set without structural keys drops an unusable kept translation and reads no disk");
    }
    if (failures) return 1;
    std::cout << "link unit reuse: ok\n";
    return 0;
}
