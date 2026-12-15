#pragma once

#include <cmath>
#include <iostream>
#include <algorithm>

namespace prism {

class Float4 {
    public:
        float buffer[4];

        Float4() : buffer{0.0f, 0.0f, 0.0f, 0.0f} {}
        Float4(float x)  : buffer{x, x, x, x} {}
        Float4(float x, float y, float z, float w)  : buffer{x, y, z, w} {}

        float x() const { return buffer[0]; }
        float y() const { return buffer[1]; }
        float z() const { return buffer[2]; }
        float w() const { return buffer[3]; }

        float r() const { return buffer[0]; }
        float g() const { return buffer[1]; }
        float b() const { return buffer[2]; }
        float a() const { return buffer[3]; }

        float operator[](int i) const {
            return buffer[i];
        }

        float& operator[](int i) {
            return buffer[i];
        }

        Float4 operator+() const {
            return *this;
        }

        Float4 operator-() const {
            return Float4(-buffer[0], -buffer[1], -buffer[2], -buffer[3]);
        }

        //////////////////////////////////////////////////////////
        // operations with equal
        //////////////////////////////////////////////////////////
        Float4& operator+=(const Float4& v) {
            buffer[0] += v.buffer[0];
            buffer[1] += v.buffer[1];
            buffer[2] += v.buffer[2];
            buffer[3] += v.buffer[3];
            return *this;
        }

        Float4& operator-=(const Float4& v) {
            buffer[0] -= v.buffer[0];
            buffer[1] -= v.buffer[1];
            buffer[2] -= v.buffer[2];
            buffer[3] -= v.buffer[3];
            return *this;
        }

        Float4& operator*=(const Float4& v) {
            buffer[0] *= v.buffer[0];
            buffer[1] *= v.buffer[1];
            buffer[2] *= v.buffer[2];
            buffer[3] *= v.buffer[3];
            return *this;
        }

        Float4& operator*=(const float v) {
            buffer[0] *= v;
            buffer[1] *= v;
            buffer[2] *= v;
            buffer[3] *= v;
            return *this;
        }

        Float4& operator/=(const Float4& v) {
            buffer[0] *= (1.0f / v.buffer[0]);
            buffer[1] *= (1.0f / v.buffer[1]);
            buffer[2] *= (1.0f / v.buffer[2]);
            buffer[3] *= (1.0f / v.buffer[3]);
            return *this;
        }

        Float4& operator/=(const float v) {
            float factor = 1.0f / v;
            buffer[0] *= factor;
            buffer[1] *= factor;
            buffer[2] *= factor;
            buffer[3] *= factor;
            return *this;
        }

        //////////////////////////////////////////////////////////
        // basic operations
        //////////////////////////////////////////////////////////

        Float4 operator+(const Float4& v) const {
            return Float4(x() + v.x(), y() + v.y(), z() + v.z(), w() + v.w());
        }

        Float4 operator-(const Float4& v) const {
            return Float4(x() - v.x(), y() - v.y(), z() - v.z(), w() - v.w());
        }

        Float4 operator*(const Float4& v) const {
            return Float4(x() * v.x(), y() * v.y(), z() * v.z(), w() * v.w());
        }

        Float4 operator/(const Float4& v) const {
            return Float4(x() / v.x(), y() / v.y(), z() / v.z(), w() / v.w());
        }

        //////////////////////////////////////////////////////////
        // other methods
        //////////////////////////////////////////////////////////

        float length_squared() const {
            // length squared of a vector is the dot product of itself
            return x() * x() + y() * y() + z() * z() + w() * w();
        }

        float length() const {
            return std::sqrt(length_squared());
        }

        Float4 sqrt() const {
            return Float4(std::sqrt(x()), std::sqrt(y()), std::sqrt(z()), std::sqrt(w()));
        }

        Float4 gamma_correct() const {
            float temp_buffer[4] = {x(), y(), z()};
            for (int i = 0; i < 4; i++) {
                if (temp_buffer[i] > 0){
                    temp_buffer[i] = std::sqrt(temp_buffer[i]);
                } else {
                    temp_buffer[i] = 0;
                }
            }
            return Float4(temp_buffer[0], temp_buffer[1], temp_buffer[2], temp_buffer[3]);
        }

        Float4 normalize() const {
            float t = 1.0f / length();
            return *this * t;
        }

        Float4 clamp(float min_value, float max_value) const {
            float _x = std::clamp<float>(x(), min_value, max_value);
            float _y = std::clamp<float>(y(), min_value, max_value);
            float _z = std::clamp<float>(z(), min_value, max_value);
            float _w = std::clamp<float>(w(), min_value, max_value);
            return Float4(_x, _y, _z, _w);
        }

        float max_component() const {
            return std::fmax(std::fmax(std::fmax(x(), y()), z()), w());
        }

        float min_component() const {
            return std::fmin(std::fmin(std::fmin(x(), y()), z()), w());
        }

        Float4 max(const Float4& v) const {
            return Float4(
                std::fmax(x(), v.x()),
                std::fmax(y(), v.y()),
                std::fmax(z(), v.z()),
                std::fmax(w(), v.w())
            );
        }

        Float4 min(const Float4& v) const {
            return Float4(
                std::fmin(x(), v.x()),
                std::fmin(y(), v.y()),
                std::fmin(z(), v.z()),
                std::fmin(w(), v.w())
            );
        }

        bool is_zero() const {
            return (x() == 0.0f) && (y() == 0.0f) && (z() == 0.0f) && (w() == 0.0f);
        }

        bool is_near_zero() const {
            auto s = 1e-8;
            return (std::fabs(x()) < s) && (std::fabs(y()) < s) && (std::fabs(z()) < s) && (std::fabs(w()) < s);
        }
};

inline std::ostream& operator<<(std::ostream& os, const Float4& v) {
    return os << "<" << v.x() << "," << v.y() << "," << v.z() << "," << v.w() << ">";
}

inline Float4 operator*(const float t, const Float4& v) {
  return Float4(v.x() * t, v.y() * t, v.z() * t, v.w() * t);
}

inline Float4 operator/(const Float4& v, const float t) {
  return Float4(v.x() / t, v.y() / t, v.z() / t, v.w() / t);
}

inline float dot(const Float4& v1, const Float4& v2) {
    return v1.x() * v2.x() + v1.y() * v2.y() + v1.z() * v2.z() + v1.w() * v2.w();
}

inline Float4 cross(const Float4& v1, const Float4& v2) {
    // The Hamilton product of two quaternions stored as (x, y, z, w) with w
    // the real part; there is no cross product in four dimensions.
    float _x =  v1.w() * v2.x() + v1.x() * v2.w() + v1.y() * v2.z() - v1.z() * v2.y();  // x
    float _y =  v1.w() * v2.y() - v1.x() * v2.z() + v1.y() * v2.w() + v1.z() * v2.x();  // y
    float _z =  v1.w() * v2.z() + v1.x() * v2.y() - v1.y() * v2.x() + v1.z() * v2.w();  // z
    float _w =  v1.w() * v2.w() - v1.x() * v2.x() - v1.y() * v2.y() - v1.z() * v2.z();  // w
    return Float4(_x, _y, _z, _w);
}

// Class alias
using Color4 = Float4;

} // namespace prism
