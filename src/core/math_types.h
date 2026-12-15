#pragma once

// The vector types of the public headers live in namespace prism. Internal
// code uses them unqualified: this header brings the names, and the operators
// and functions found through them, into the global namespace. Public headers
// never include it.

#include "prism/math/float2.h"
#include "prism/math/float3.h"
#include "prism/math/float4.h"

using prism::Color3;
using prism::Color4;
using prism::Float2;
using prism::Float3;
using prism::Float4;
