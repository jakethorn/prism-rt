#pragma once

// The colour space of colours authored without one (docs/color_management.md,
// "Untagged colours"). Formats that let a colour name its space (MaterialX's
// colorspace, USD colorSpace metadata and UsdColorSpaceAPI, UsdUVTexture's
// sourceColorSpace) leave the rest to the reader; every place that reads such
// a colour asks UntaggedColorSpace instead of deciding on its own, so the
// interpretation is one table below. A tag always wins over it.
//
// Header-only and free of renderer includes: DocumentLoader
// (src/material/materialx/loader.cpp), which the standalone loader tests
// compile on their own, uses it too.

#include <string_view>

namespace prism::color {

// The kinds of colour input whose space can go unnamed.
enum class UntaggedColorInput {
    // color3/color4 values of MaterialX documents and of USD shading networks
    // (UsdShade, UsdPreviewSurface, MaterialX networks in USD), with no
    // colorspace on the input, its node graph or its document.
    MaterialColor,
    // Image files of colour-typed MaterialX image nodes (and of the USD
    // networks converted into them) with no colorspace.
    MaterialImage,
    // The file of a UsdUVTexture with neither sourceColorSpace nor a colour
    // space (a multi-output node, which MaterialImage does not cover).
    PreviewTexture,
    // USD displayColor primvars (the fallback material of geometry without
    // one), constant or varying.
    DisplayColor,
    // UsdLux inputs:color (and shaping:focusTint), with colour temperature,
    // with no colorSpace metadata or UsdColorSpaceAPI.
    LightColor,
    // UsdLux dome and rect-light texture files with no tag, USD's default
    // dome texture and the CLI's --env file (an untransformed dome).
    LightTexture,
};

// What untagged colours are read as (MaterialOptions::untaggedColors;
// --untagged-colors, prism:materials:untaggedColors, PRISM_UNTAGGED_COLORS).
enum class UntaggedColorPolicy {
    // As the USD and MaterialX specifications define them: material colours,
    // material images and display colours are linear Rec.709, a UsdUVTexture
    // file is UsdPreviewSurface's sourceColorSpace "auto" (sRGB for an 8-bit
    // RGB or RGBA file, raw otherwise), UsdLux colours and light textures are
    // linear Rec.709. The default ("lin_rec709").
    LinearRec709,
    // Material colours, material images, UsdUVTexture files and display
    // colours are values in the working space: MaterialX's MDL generator
    // emits no transform for them, and displayColor is used as authored.
    // UsdLux colours and light textures are linear Rec.709. The renderer's
    // reading before LinearRec709 ("working").
    MaterialsInWorkingSpace,
};

inline constexpr UntaggedColorPolicy kDefaultUntaggedColorPolicy = UntaggedColorPolicy::LinearRec709;

// UsdPreviewSurface's sourceColorSpace "auto", which the material service
// resolves from the file (src/usd/material_service).
inline constexpr std::string_view kAutoColorSpace = "auto";

// The colour space an untagged `input` is read in: a MaterialX colour-space
// name (which ColorManagement::Resolve also knows), kAutoColorSpace for a
// PreviewTexture, or empty for the working space itself (no conversion).
constexpr std::string_view UntaggedColorSpace(UntaggedColorInput input,
                                              UntaggedColorPolicy policy = kDefaultUntaggedColorPolicy)
{
    switch (input) {
    case UntaggedColorInput::LightColor:
    case UntaggedColorInput::LightTexture: return "lin_rec709";
    case UntaggedColorInput::MaterialColor:
    case UntaggedColorInput::MaterialImage:
    case UntaggedColorInput::DisplayColor:
        return policy == UntaggedColorPolicy::LinearRec709 ? std::string_view("lin_rec709") : std::string_view();
    case UntaggedColorInput::PreviewTexture:
        return policy == UntaggedColorPolicy::LinearRec709 ? kAutoColorSpace : std::string_view();
    }
    return {};
}

// The policy's setting value: "lin_rec709" or "working".
constexpr std::string_view UntaggedColorPolicyName(UntaggedColorPolicy policy)
{
    return policy == UntaggedColorPolicy::MaterialsInWorkingSpace ? "working" : "lin_rec709";
}

// Parses a setting value (UntaggedColorPolicyName's names); false, leaving
// *policy, for anything else.
constexpr bool ParseUntaggedColorPolicy(std::string_view text, UntaggedColorPolicy* policy)
{
    if (text == "lin_rec709") *policy = UntaggedColorPolicy::LinearRec709;
    else if (text == "working") *policy = UntaggedColorPolicy::MaterialsInWorkingSpace;
    else return false;
    return true;
}

// The policy's part of the shared cache keys of compiled materials
// (MaterialSettings::Identity): what DocumentLoader does with untagged
// colours depends on it. Empty for MaterialsInWorkingSpace, so its keys are
// the ones from before the policy existed (and its materials what those
// caches hold); LinearRec709 compiles apart from them.
constexpr std::string_view UntaggedColorPolicyKey(UntaggedColorPolicy policy)
{
    return policy == UntaggedColorPolicy::LinearRec709 ? std::string_view("|untagged=lin_rec709")
                                                       : std::string_view();
}

} // namespace prism::color
