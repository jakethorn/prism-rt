#pragma once

#include "core/internal_export.h"
#include <MaterialXCore/Document.h>

#include <array>

namespace prism::materialx {

// MaterialX 1.39's colour management library (cmlib) only decodes ACEScg,
// Adobe RGB, Display P3 and the Rec.709 curves. This adds the matching
// ND_<space>_to_lin_rec709_color3/4 nodedefs and graphs for the other
// standard linear spaces assets tag colours with (lin_rec2020, lin_ap0) to a
// loaded standard library, so the generator converts them like cmlib's own
// (constants and textures alike).
PRISM_INTERNAL_API void AddStandardColorSpaces(MaterialX::DocumentPtr const& library);

// Row-major matrix (column vectors) from the linear space's RGB to linear
// Rec.709 with Bradford adaptation between the white points; the transpose is
// what the library graphs store. False for an unknown space. The standard
// library loads before any colour configuration exists, so the matrices are
// derived here from the standards' primaries (ITU-R BT.2020; ACES AP0 with its
// D60 white, Bradford-adapted to D65); a test compares them with the OCIO
// config's (prism_standard_color_matrices).
PRISM_INTERNAL_API bool StandardColorSpaceToRec709(std::string const& space, std::array<double, 9>& matrix);

} // namespace prism::materialx
