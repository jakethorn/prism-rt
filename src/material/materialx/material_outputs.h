#pragma once

// Material outputs as AOVs (MaterialDesc::outputs):
// the MaterialX side. A declared output's source is resolved in the loaded
// (repaired) document and becomes a MaterialX output element of its own,
// which the MDL generator wraps as an emission-only material; its compiled
// surface.emission.intensity is the value (src/material/material_output_values.h evaluates
// it). MaterialX headers only.

#include "core/internal_export.h"

#include <MaterialXCore/Document.h>

#include <string>

namespace prism::materialx {

// An output element added for a declared output.
struct OutputElement {
    MaterialX::OutputPtr output;
    std::string type;       // the source's MaterialX type ("float", "color3", ...)
    unsigned channels = 0;  // of the value: 1, 2 or 3
};

// The channels of a supported value type: float, integer and boolean 1,
// vector2 2, vector3 and color3 3; 0 for anything else (closures, shaders,
// strings, filenames, matrices; color4 and vector4 are not supported yet).
PRISM_INTERNAL_API unsigned OutputChannels(std::string const& type);

// Resolves `source` in `doc` and adds an output element named `elementName`
// for it. `source`: an input of the surface shader of the material node
// `materialName`, by name ("base_color"), or the element path of a nodegraph
// output or of a node input ("NG_bake/out_rough", "NG_bake/normalmap1/in").
// Unconnected values become constant nodes, unauthored shader inputs their
// definition's default (a value or a default geometric property such as
// Nworld), and integers and booleans are converted to float. Returns an
// empty string, or why the source cannot be an output.
PRISM_INTERNAL_API std::string AddOutputElement(MaterialX::DocumentPtr const& doc, std::string const& materialName,
                                                std::string const& source, std::string const& elementName,
                                                OutputElement& added);

// Whether `doc` has `source` at all (an output declared for every material,
// SceneOptions::materialOutputs, applies only where it does): an input the
// surface shader of `materialName` has or its definition declares, or an
// element at the path. It says nothing about whether the source can be an
// output (AddOutputElement decides that).
PRISM_INTERNAL_API bool HasOutputSource(MaterialX::DocumentPtr const& doc, std::string const& materialName,
                                        std::string const& source);

// MaterialX's MDL generator emits a non-shader output as the radiant
// exitance of a diffuse emitter, `intensity : finalOutput__ * math::PI,`
// (MaterialX 1.39.3 to 1.39.5): this makes the intensity the value itself.
// False, with the source unchanged, when that text is not there exactly once
// (another MaterialX version): the output then fails instead of reading pi
// times its value.
PRISM_INTERNAL_API bool UnscaleOutputIntensity(std::string& mdlSource);

} // namespace prism::materialx
