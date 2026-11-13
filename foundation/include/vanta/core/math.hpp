#pragma once

#include <cmath>

namespace vanta::core {

struct Vec3 {
    float x{0.0F};
    float y{0.0F};
    float z{0.0F};

    friend constexpr Vec3 operator+(const Vec3& lhs, const Vec3& rhs) noexcept {
        return {lhs.x + rhs.x, lhs.y + rhs.y, lhs.z + rhs.z};
    }

    friend constexpr Vec3 operator-(const Vec3& lhs, const Vec3& rhs) noexcept {
        return {lhs.x - rhs.x, lhs.y - rhs.y, lhs.z - rhs.z};
    }

    constexpr Vec3& operator+=(const Vec3& other) noexcept {
        x += other.x;
        y += other.y;
        z += other.z;
        return *this;
    }

    friend constexpr Vec3 operator*(const Vec3& lhs, float scalar) noexcept {
        return {lhs.x * scalar, lhs.y * scalar, lhs.z * scalar};
    }

    friend constexpr bool operator==(const Vec3&, const Vec3&) noexcept = default;

    [[nodiscard]] bool finite() const noexcept {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
    }

    [[nodiscard]] constexpr float length_squared() const noexcept {
        return (x * x) + (y * y) + (z * z);
    }
};

// Large-world/procedural coordinates stay in double precision until a caller
// explicitly converts them to single precision.
struct Vec3d {
    double x{0.0};
    double y{0.0};
    double z{0.0};

    friend constexpr Vec3d operator+(const Vec3d& lhs, const Vec3d& rhs) noexcept {
        return {lhs.x + rhs.x, lhs.y + rhs.y, lhs.z + rhs.z};
    }

    friend constexpr Vec3d operator-(const Vec3d& lhs, const Vec3d& rhs) noexcept {
        return {lhs.x - rhs.x, lhs.y - rhs.y, lhs.z - rhs.z};
    }

    friend constexpr bool operator==(const Vec3d&, const Vec3d&) noexcept = default;

    [[nodiscard]] bool finite() const noexcept {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
    }
};

[[nodiscard]] constexpr Vec3 cross(const Vec3& a, const Vec3& b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

[[nodiscard]] constexpr float dot(const Vec3& a, const Vec3& b) noexcept {
    return (a.x * b.x) + (a.y * b.y) + (a.z * b.z);
}

// Quaternion orientation. Identity is {0,0,0,1}.
struct Quat {
    float x{0.0F};
    float y{0.0F};
    float z{0.0F};
    float w{1.0F};

    [[nodiscard]] static constexpr Quat identity() noexcept { return {}; }

    friend constexpr bool operator==(const Quat&, const Quat&) noexcept = default;

    [[nodiscard]] bool finite() const noexcept {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) && std::isfinite(w);
    }

    [[nodiscard]] constexpr float length_squared() const noexcept { return (x * x) + (y * y) + (z * z) + (w * w); }

    // Finite and not degenerate: a near-zero quaternion cannot be normalized
    // into a meaningful rotation. This is the admission-boundary check;
    // storage normalizes separately (normalized()) rather than silently
    // rescaling an invalid value.
    [[nodiscard]] bool valid() const noexcept { return finite() && length_squared() > 1.0e-8F; }

    // Undefined (returns identity) when !valid(); callers validate first.
    [[nodiscard]] Quat normalized() const noexcept {
        const float length = std::sqrt(length_squared());
        if (!(length > 0.0F) || !std::isfinite(length)) return identity();
        return {x / length, y / length, z / length, w / length};
    }

    // Hamilton product: applying (a * b) to a vector rotates by b first, then a.
    friend constexpr Quat operator*(const Quat& a, const Quat& b) noexcept {
        return {
            (a.w * b.x) + (a.x * b.w) + (a.y * b.z) - (a.z * b.y),
            (a.w * b.y) - (a.x * b.z) + (a.y * b.w) + (a.z * b.x),
            (a.w * b.z) + (a.x * b.y) - (a.y * b.x) + (a.z * b.w),
            (a.w * b.w) - (a.x * b.x) - (a.y * b.y) - (a.z * b.z),
        };
    }

    // Rotates `v` by this quaternion. Assumes a normalized quaternion; callers
    // that store possibly-unnormalized values should call normalized() first.
    [[nodiscard]] constexpr Vec3 rotate(Vec3 v) const noexcept {
        const Vec3 axis{x, y, z};
        const Vec3 t = cross(axis, v) * 2.0F;
        return v + (t * w) + cross(axis, t);
    }
};

} // namespace vanta::core
