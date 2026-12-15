#pragma once

// What a compiled material depends on besides its MaterialX document and
// libraries: the renderer's colour management (its working space: colour
// transforms, uniform colours, tagged textures), its SSS fallback and the
// MaterialX repairs it applies. The
// loaders and the material service take it from the renderer context
// (RendererContext::materialSettings) and pass it to every material they
// compile; shared caches of compiled materials key by Identity().

#include "color/color_management.h"
#include "logger.h"
#include "material/materialx/media_units.h"

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>

namespace prism {

class Progress;
class VaryingEmitterSignal;
namespace material {
class ProgramEvents;
}

// How a registered image (Scene::setImage) is named to the material compile:
// `file` replaces the `file` value of the image nodes that name it (it carries
// the image's content, so documents that differ in an image compile and cache
// apart); `colorSpace` tags nodes that name none.
struct ImageReference {
    std::string file;
    std::string colorSpace;
};

// A texture a MaterialX document names, as the compiled document names it.
struct ResolvedMaterialTexture {
    bool keep = false;    // the name is left as it is
    std::string file;     // the name that replaces it; empty: none, the image node uses its default
    std::string problem;  // why there is none
};
// Of the name (file prefixes applied), the file that holds the element naming
// it (an included one; may be empty) and the document.
using MaterialTextureResolver = std::function<ResolvedMaterialTexture(
    std::string const& name, std::string const& source, std::string const& document)>;

struct MaterialSettings {
    std::shared_ptr<const color::ColorManagement> color;
    // The root of the persistent caches; generated documents go to its
    // "materials" directory.
    std::filesystem::path cacheDirectory;
    // Subsurface scattering renders its diffuse lobe (DocumentLoader's
    // fallback_sss_to_diffuse; prism:materials:sssFallback, PRISM_SSS_FALLBACK).
    bool sssFallback = false;
    // The MaterialX repairs DocumentLoader applies, as the canonical spec of
    // MaterialXRepairs ("all" unless some are disabled;
    // prism:materials:materialxRepairs, PRISM_MATERIALX_REPAIRS).
    std::string materialxRepairs = "all";
    // MaterialOptions::generationCache and mdlResourceMode.
    bool generationCache = true;
    std::string mdlResourceMode = "auto";
    // What untagged colours are read as (color/untagged_color.h;
    // MaterialOptions::untaggedColors, prism:materials:untaggedColors,
    // PRISM_UNTAGGED_COLORS): DocumentLoader tags them with its spaces, and
    // the loaders read untagged display colours by it.
    color::UntaggedColorPolicy untaggedColors = color::kDefaultUntaggedColorPolicy;
    // How media lengths are read (material/materialx/media_units.h;
    // MaterialOptions::mediaUnits, prism:materials:mediaUnits,
    // PRISM_MEDIA_UNITS): in auto mode DocumentLoader tags OpenPBR's lengths
    // in centimetres and the generator converts tagged lengths to metres.
    materials::MediaUnits mediaUnits = materials::kDefaultMediaUnits;
    // The scene's registered images by name (not part of Identity: the
    // references carry the content).
    std::map<std::string, ImageReference> images;
    // Resolves the textures of the compiled document (not part of Identity:
    // the names it returns carry the content). Null: the document's names are
    // ones the MDL SDK finds (the loaders' own documents).
    MaterialTextureResolver textureResolver;

    // Where the renderer hears about its materials (not part of Identity):
    // its progress model (phases materials and textures), its logger (bound
    // to the threads that compile), its note of varying emission and its
    // program announcements. Null: none, and the calling thread's logger.
    Progress* progress = nullptr;
    Logger const* logger = nullptr;
    std::shared_ptr<VaryingEmitterSignal> varyingEmitters;
    std::shared_ptr<material::ProgramEvents> programEvents;

    // The colour identity, the SSS fallback, the MaterialX repairs (when not
    // all), the resource mode and the interpretation of
    // untagged colours (UntaggedColorPolicyKey; empty when they are
    // working-space values, as before the policy existed) and the media units
    // (empty in scene mode, which converts no unit): part of every shared
    // cache key of compiled materials.
    std::string Identity() const
    {
        return (color ? color->identity() : std::string()) + (sssFallback ? "|sss-fallback" : "") +
            (materialxRepairs != "all" ? "|repairs=" + materialxRepairs : std::string()) +
            (mdlResourceMode != "auto" ? "|resources=" + mdlResourceMode : std::string()) +
            std::string(color::UntaggedColorPolicyKey(untaggedColors)) +
            (mediaUnits == materials::MediaUnits::Auto ? "|media-units=auto" : "");
    }
};

} // namespace prism
