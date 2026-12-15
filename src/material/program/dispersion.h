#pragma once

// RGB dispersion (shaders/integrator/dispersion.h): a dispersive material's
// document reads the wavelength it refracts with as scene data under this
// name (DocumentLoader's dispersion repair). The CPU renderer answers it on
// each thread with the wavelength of the path being shaded; without one (0)
// the lookup returns its default, the IOR at 587.6 nm.
//
// No renderer or MDL includes: the MaterialX repairs include it.

#include "core/internal_export.h"

namespace prism {

inline constexpr const char* kDispersionWavelengthName = "prism:dispersion_wavelength";

// The wavelength (micrometres) the materials shaded next on this thread
// refract with; 0: none.
PRISM_INTERNAL_API void SetDispersionWavelength(float micrometres);

} // namespace prism
