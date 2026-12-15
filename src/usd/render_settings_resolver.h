#pragma once

// The one reader of a RenderSettings prim's settings: the public
// prism::usd::ResolveRenderSettings and the command line both go through
// Resolve, the CLI with the keys its flags set left unread.

#include "core/internal_export.h"
#include "usd/render_products.h"

#include <prism/usd.h>

#include <pxr/base/vt/dictionary.h>

#include <functional>
#include <optional>
#include <string_view>

namespace prism::usd::detail {

// Keys the host sets itself (the CLI's flags): neither read nor checked.
using OverriddenSetting = std::function<bool(std::string_view key)>;

// The prism:* values of a settings prim's namespaced settings into `out`
// (its optional fields, ignoredSettings and warnings). An attribute no
// setting uses is a warning, or throws with `strict`; an unusable value of a
// read setting throws Error(InvalidArgument).
PRISM_USD_INTERNAL_API void ReadRenderSettings(pxr::VtDictionary const& settings, bool strict,
                                               OverriddenSetting const& overridden, ResolvedRenderSettings& out);

// The public description of a resolved product (or view): what
// ResolveRenderSettings returns for it and what WriteProduct writes.
PRISM_USD_INTERNAL_API RenderProductSpec PublicProduct(prism::output::RenderProductRequest const& request);

struct Resolution {
    // The products and the settings prim's view as the CLI writes them;
    // nullopt when the stage has no settings prim.
    std::optional<prism::output::RenderJob> job;
    ResolvedRenderSettings settings;
};

// ResolveRenderJob, then ReadRenderSettings of its prism:* settings.
PRISM_USD_INTERNAL_API Resolution Resolve(pxr::UsdStageRefPtr const& stage, ResolveRenderSettingsOptions const& options,
                                          OverriddenSetting const& overridden = {});

} // namespace prism::usd::detail
