#pragma once

// How a link unit reuses an earlier translation: the one kept in this process
// (keyed by its programs' class keys), else the one stored on disk (keyed by
// their structural keys). A translation names database textures, which leave
// the database with earlier scenes, so a candidate the set cannot use (its
// images no longer resolve, or it has another shape) is passed over and the
// programs are translated anew; a kept one is then dropped.

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

namespace prism::material::mdl_gpu {

template <class Unit>
struct LinkUnitStores {
    std::function<std::shared_ptr<const Unit>(std::string const&)> find; // kept in this process
    std::function<std::shared_ptr<const Unit>(std::string const&)> load; // stored on disk
    std::function<void(std::string const&, std::shared_ptr<const Unit>)> keep;
    std::function<void(std::string const&)> drop;
};

// An empty key leaves its store out. `entries` is the size of the unit's
// present table (programs x entry points); `usable` checks a candidate and
// prepares its textures. Null: nothing to reuse, translate.
template <class Unit>
std::shared_ptr<const Unit> ReuseLinkUnit(LinkUnitStores<Unit> const& stores, std::string const& keptKey,
                                          std::string const& storedKey, std::size_t entries,
                                          std::function<bool(Unit const&)> const& usable)
{
    if (!keptKey.empty()) {
        if (auto unit = stores.find(keptKey)) {
            if (unit->present.size() == entries && usable(*unit)) return unit;
            stores.drop(keptKey);
        }
    }
    if (!storedKey.empty()) {
        auto unit = stores.load(storedKey);
        if (unit && unit->present.size() == entries && usable(*unit)) {
            if (!keptKey.empty()) stores.keep(keptKey, unit);
            return unit;
        }
    }
    return nullptr;
}

} // namespace prism::material::mdl_gpu
