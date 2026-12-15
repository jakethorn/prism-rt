#pragma once

#include "color/color_management.h"
#include "scene/geometry.h"
#include "material/builtin_materials.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace prism::hydra {

inline float NormalizeFallbackOpacity(float opacity)
{
    return std::isfinite(opacity) ? std::clamp(opacity, 0.0f, 1.0f) : 1.0f;
}

// The material of geometry without one: USD displayColor and displayOpacity.
// Constant values are the texture and the opacity. With primvarColor or
// primvarOpacity, the hit mesh's interpolated `displayColor` / `displayOpacity`
// primvar (Mesh::primvars, any USD interpolation) replaces them where the mesh
// has it. Opaque samples use Diffuse unchanged; transparent samples continue
// the path as null events.
//
// The loaders convert the constant colour into the working space
// (DisplayColorConversion); the varying primvar is read per hit, here and in
// the GPU fallback (shaders/gpu, kPrimvarDisplayColor), and converted there
// through `primvarMatrix`, the same conversion as a matrix.
class FallbackMaterial final : public Diffuse {
public:
    FallbackMaterial(Texture<Float3> *texture, float opacity, bool primvarColor = false,
                     bool primvarOpacity = false, color::Matrix3 const &primvarMatrix = color::kIdentity)
        : Diffuse(texture), _opacity(NormalizeFallbackOpacity(opacity)), _primvarColor(primvarColor),
          _primvarOpacity(primvarOpacity), _primvarMatrix(primvarMatrix),
          _convertPrimvar(primvarMatrix != color::kIdentity) {}

    float cutoutOpacity(const RayHit &hit) override { return opacityAt(hit); }
    bool provenOpaque() const override { return !_primvarOpacity && _opacity >= 1.0f; }
    bool noCutout() const override { return provenOpaque(); }
    // The constant opacity (the value where a mesh lacks the primvar).
    float opacity() const { return _opacity; }
    bool primvarColor() const { return _primvarColor; }
    bool primvarOpacity() const { return _primvarOpacity; }
    // The matrix the varying displayColor converts through into the working
    // space; kIdentity when it is read as authored.
    color::Matrix3 const &primvarMatrix() const { return _primvarMatrix; }

    BRDFSample sample(const RayHit& hit, unsigned int &seed) override
    {
        const float opacity = opacityAt(hit);
        if (opacity < 1.0f && (opacity <= 0.0f || rnd(seed) >= opacity))
            return _NullSample(hit);
        BRDFSample s = Diffuse::sample(hit, seed);
        float color[3];
        if (_primvarColor && _Primvar(hit, "displayColor", color, 3)) s.color = _PrimvarColor(color);
        return s;
    }

    BRDFEvaluation evaluate(const RayHit &hit, const Float3 &wi) override
    {
        BRDFEvaluation e = Diffuse::evaluate(hit, wi);
        float color[3];
        if (_primvarColor && _Primvar(hit, "displayColor", color, 3))
            e.value = e.diffuse = _PrimvarColor(color) * e.pdf; // pdf = cosine / pi
        return e;
    }

    float opacityAt(const RayHit &hit) const
    {
        float value = 0.0f;
        if (_primvarOpacity && _Primvar(hit, "displayOpacity", &value, 1))
            return NormalizeFallbackOpacity(value);
        return _opacity;
    }

private:
    static bool _Primvar(const RayHit &hit, const char *name, float *out, int count)
    {
        auto const *mesh = static_cast<Mesh const *>(hit.primvarMesh);
        return mesh && hit.primid >= 0 &&
            mesh->interpolatePrimvar(name, unsigned(hit.primid), hit.bary_u, hit.bary_v, out, count);
    }

    Color3 _PrimvarColor(float const *rgb) const
    {
        const Color3 authored(rgb[0], rgb[1], rgb[2]);
        return _convertPrimvar ? color::Apply(_primvarMatrix, authored) : authored;
    }

    static BRDFSample _NullSample(const RayHit &hit)
    {
        BRDFSample sample{};
        sample.wi = hit.d;
        sample.color = Color3(1.0f);
        sample.emission = Color3(0.0f);
        sample.scattered = true;
        sample.pdf = 0.0f;
        sample.delta = true;
        sample.null_event = true;
        sample.nee_compatible = false;
        return sample;
    }

    float _opacity;
    bool _primvarColor;
    bool _primvarOpacity;
    color::Matrix3 _primvarMatrix;
    bool _convertPrimvar;
};

// How a USD displayColor reaches the fallback material: read in its
// colour-space tag (USD colorSpace metadata or UsdColorSpaceAPI; empty: none)
// when the colour management knows it, else in the untagged display colour
// space of `policy` (color/untagged_color.h). The constant colour converts
// at load (operator()), the varying primvar per hit through matrix(); both
// leave colours as authored without a colour management. A non-linear space
// converts the primvar through its primaries only.
class DisplayColorConversion {
public:
    DisplayColorConversion(color::ColorManagement const *management, std::string const &tag,
                           color::UntaggedColorPolicy policy)
        : _color(management),
          _space(color::TaggedOrUntaggedColorSpace(management, tag, color::UntaggedColorInput::DisplayColor, policy)),
          _matrix(management ? color::ColorToWorkingSpaceMatrix(*management, _space) : color::kIdentity)
    {
    }
    Float3 operator()(Float3 const &c) const { return _color ? color::ColorToWorkingSpace(*_color, c, _space) : c; }
    color::Matrix3 const &matrix() const { return _matrix; }
    std::string const &space() const { return _space; }

private:
    color::ColorManagement const *_color;
    std::string _space;
    color::Matrix3 _matrix;
};

} // namespace prism::hydra
