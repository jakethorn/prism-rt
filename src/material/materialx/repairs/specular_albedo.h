#pragma once

// The MDL function prism_specular_albedo nodes call (layer_split_helpers.h):
// the measured directional albedo of the specular-layering repair's lobe
// (specular_albedo_table.h). MaterialX inline implementations are
// expressions, so the table and its lookup are a module-level constant and
// function the generator adds to each module that calls them.

#include <string>

namespace materialx_repairs {

// Adds the lookup's definition (and those of prism_specular_albedo_alpha, the
// roughness of an anisotropic lobe along k1, and prism_specular_albedo_aniso,
// its measured correction) after the imports of a generated
// module that calls it, and likewise prism_coat_albedo_lookup's (the coat's
// measured albedo, coat_albedo_table.h); other modules are unchanged. Returns
// whether it added one.
bool DefineSpecularAlbedo(std::string& source);

// A digest of everything DefineSpecularAlbedo adds: the specular, coat and
// anisotropic correction tables, their lookups and the anisotropic roughness
// function. The
// generated-MDL cache stores modules with that text in them, so its key
// includes the digest: modules written with another table or function miss.
// Test hooks (they change the text as a regeneration or an edit would):
// PRISM_TEST_SPECULAR_ALBEDO_SCALE, PRISM_TEST_COAT_ALBEDO_SCALE and
// PRISM_TEST_SPECULAR_ANISOTROPY_SCALE scale a table; PRISM_TEST_SPECULAR_ALBEDO_ALPHA_VARIANT marks the roughness
// function as another version.
const std::string& SpecularAlbedoDigest();

} // namespace materialx_repairs
