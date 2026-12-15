// USD's default dome texture (hdx's StinsonBeach.hdr, usdview's default dome
// light), registered with the core when this module loads: scenes whose
// SceneOptions::defaultDomeTexture is empty use it (scene/default_dome.h).

#include "scene/default_dome.h"

#include <pxr/base/plug/plugin.h>
#include <pxr/base/plug/registry.h>

namespace prism::usd {
namespace {

std::string HdxDefaultDomeTexture()
{
    const pxr::PlugPluginPtr hdx = pxr::PlugRegistry::GetInstance().GetPluginWithName("hdx");
    return hdx ? hdx->FindPluginResource("textures/StinsonBeach.hdr", true) : std::string();
}

const bool g_registered = [] {
    SetDefaultDomeTextureProvider(&HdxDefaultDomeTexture);
    return true;
}();

} // namespace
} // namespace prism::usd
