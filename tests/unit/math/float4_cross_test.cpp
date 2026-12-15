// cross(Float4, Float4) is the Hamilton product of two quaternions stored as
// (x, y, z, w), with w the real part. These cases pin that behaviour: the unit
// products i*j = k and its cyclic permutations, i*i = -1, the identity,
// associativity and the multiplicativity of the length. The component-wise
// operators, the length and the component extrema are checked on the same
// values, w included.

#include "prism/math/float4.h"

#include <cmath>
#include <iostream>

using namespace prism;

namespace {

int failures = 0;

bool Equal(const Float4& a, const Float4& b)
{
    for (int i = 0; i < 4; ++i)
        if (a[i] != b[i]) return false;
    return true;
}

bool Near(float a, float b) { return std::abs(a - b) <= 1.0e-4f * std::max(1.0f, std::abs(b)); }

void Check(bool ok, const char* what)
{
    if (!ok) {
        std::cerr << "FAIL: " << what << "\n";
        ++failures;
    }
}

} // namespace

int main()
{
    const Float4 i(1, 0, 0, 0), j(0, 1, 0, 0), k(0, 0, 1, 0), one(0, 0, 0, 1);

    Check(Equal(cross(i, j), k), "i * j = k");
    Check(Equal(cross(j, k), i), "j * k = i");
    Check(Equal(cross(k, i), j), "k * i = j");
    Check(Equal(cross(j, i), -k), "j * i = -k");
    Check(Equal(cross(k, j), -i), "k * j = -i");
    Check(Equal(cross(i, k), -j), "i * k = -j");
    Check(Equal(cross(i, i), -one), "i * i = -1");
    Check(Equal(cross(j, j), -one), "j * j = -1");
    Check(Equal(cross(k, k), -one), "k * k = -1");
    Check(Equal(cross(cross(i, j), k), -one), "i * j * k = -1");

    const Float4 p(1, 2, 3, 4), q(-2, 0, 5, 1), r(3, -1, 2, -2);
    Check(Equal(cross(one, p), p), "1 * p = p");
    Check(Equal(cross(p, one), p), "p * 1 = p");
    Check(Equal(cross(cross(p, q), r), cross(p, cross(q, r))), "associativity");
    Check(!Equal(cross(p, q), cross(q, p)), "p * q differs from q * p");
    Check(Near(cross(p, q).length_squared(), p.length_squared() * q.length_squared()), "|p q|^2 = |p|^2 |q|^2");

    // A fixed product: (1,2,3,4) * (-2,0,5,1).
    //   x = 4*-2 + 1*1 + 2*5 - 3*0 = 3
    //   y = 4*0 - 1*5 + 2*1 + 3*-2 = -9
    //   z = 4*5 + 1*0 - 2*-2 + 3*1 = 27
    //   w = 4*1 - 1*-2 - 2*0 - 3*5 = -9
    Check(Equal(cross(p, q), Float4(3, -9, 27, -9)), "fixed product");

    // Component-wise operations use all four components.
    Check(Equal(p * q, Float4(-2, 0, 15, 4)), "component-wise product");
    Check(Equal(p / Float4(1, 2, 3, 4), Float4(1, 1, 1, 1)), "component-wise quotient");
    Check(p.length_squared() == 30.0f, "length_squared");
    Check(Near(Float4(0, 0, 0, 3).length(), 3.0f), "length of a w-only vector");
    Check(Float4(4, 1, 3, 2).min_component() == 1.0f, "min_component");
    Check(Float4(4, 3, 2, 1).min_component() == 1.0f, "min_component in w");
    Check(Float4(1, 3, 2, 4).max_component() == 4.0f, "max_component");

    if (failures == 0) std::cout << "float4 cross test passed\n";
    return failures == 0 ? 0 : 1;
}
