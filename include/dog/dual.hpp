#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

namespace dog {

template <int K>
struct Dual {
    static_assert(K > 0, "Dual<K> requires K > 0");

    double val = 0.0;
    std::array<double, K> grad{};

    constexpr Dual() = default;
    constexpr Dual(double v) : val(v) {}
    constexpr Dual(double v, std::array<double, K> g) : val(v), grad(g) {}

    static constexpr Dual var(double v, int idx) {
        Dual r(v);
        r.grad[static_cast<std::size_t>(idx)] = 1.0;
        return r;
    }

    constexpr Dual operator+() const { return *this; }

    constexpr Dual operator-() const {
        Dual r(-val);
        for (int i = 0; i < K; ++i) {
            r.grad[static_cast<std::size_t>(i)] = -grad[static_cast<std::size_t>(i)];
        }
        return r;
    }

    constexpr Dual& operator+=(const Dual& o) {
        val += o.val;
        for (int i = 0; i < K; ++i) {
            grad[static_cast<std::size_t>(i)] += o.grad[static_cast<std::size_t>(i)];
        }
        return *this;
    }

    constexpr Dual& operator+=(double s) {
        val += s;
        return *this;
    }

    constexpr Dual& operator-=(const Dual& o) {
        val -= o.val;
        for (int i = 0; i < K; ++i) {
            grad[static_cast<std::size_t>(i)] -= o.grad[static_cast<std::size_t>(i)];
        }
        return *this;
    }

    constexpr Dual& operator-=(double s) {
        val -= s;
        return *this;
    }

    constexpr Dual& operator*=(const Dual& o) {
        for (int i = 0; i < K; ++i) {
            const auto idx = static_cast<std::size_t>(i);
            grad[idx] = grad[idx] * o.val + val * o.grad[idx];
        }
        val *= o.val;
        return *this;
    }

    constexpr Dual& operator*=(double s) {
        val *= s;
        for (int i = 0; i < K; ++i) {
            grad[static_cast<std::size_t>(i)] *= s;
        }
        return *this;
    }

    constexpr Dual& operator/=(const Dual& o) {
        const double inv = 1.0 / o.val;
        const double inv2 = inv * inv;
        for (int i = 0; i < K; ++i) {
            const auto idx = static_cast<std::size_t>(i);
            grad[idx] = (grad[idx] * o.val - val * o.grad[idx]) * inv2;
        }
        val *= inv;
        return *this;
    }

    constexpr Dual& operator/=(double s) {
        const double inv = 1.0 / s;
        return (*this) *= inv;
    }
};

template <int K>
constexpr Dual<K> operator+(const Dual<K>& a, const Dual<K>& b) {
    Dual<K> r = a;
    r += b;
    return r;
}

template <int K>
constexpr Dual<K> operator+(const Dual<K>& a, double b) {
    Dual<K> r = a;
    r += b;
    return r;
}

template <int K>
constexpr Dual<K> operator+(double a, const Dual<K>& b) {
    Dual<K> r = b;
    r += a;
    return r;
}

template <int K>
constexpr Dual<K> operator-(const Dual<K>& a, const Dual<K>& b) {
    Dual<K> r = a;
    r -= b;
    return r;
}

template <int K>
constexpr Dual<K> operator-(const Dual<K>& a, double b) {
    Dual<K> r = a;
    r -= b;
    return r;
}

template <int K>
constexpr Dual<K> operator-(double a, const Dual<K>& b) {
    Dual<K> r(a - b.val);
    for (int i = 0; i < K; ++i) {
        r.grad[static_cast<std::size_t>(i)] = -b.grad[static_cast<std::size_t>(i)];
    }
    return r;
}

template <int K>
constexpr Dual<K> operator*(const Dual<K>& a, const Dual<K>& b) {
    Dual<K> r = a;
    r *= b;
    return r;
}

template <int K>
constexpr Dual<K> operator*(const Dual<K>& a, double b) {
    Dual<K> r = a;
    r *= b;
    return r;
}

template <int K>
constexpr Dual<K> operator*(double a, const Dual<K>& b) {
    Dual<K> r = b;
    r *= a;
    return r;
}

template <int K>
constexpr Dual<K> operator/(const Dual<K>& a, const Dual<K>& b) {
    Dual<K> r = a;
    r /= b;
    return r;
}

template <int K>
constexpr Dual<K> operator/(const Dual<K>& a, double b) {
    Dual<K> r = a;
    r /= b;
    return r;
}

template <int K>
constexpr Dual<K> operator/(double a, const Dual<K>& b) {
    const double inv = 1.0 / b.val;
    const double coeff = -a * inv * inv;
    Dual<K> r(a * inv);
    for (int i = 0; i < K; ++i) {
        r.grad[static_cast<std::size_t>(i)] = coeff * b.grad[static_cast<std::size_t>(i)];
    }
    return r;
}

inline double primal(double x) {
    return x;
}

template <int K>
inline double primal(const Dual<K>& x) {
    return x.val;
}

inline double sqrt(double x) { return std::sqrt(x); }

template <int K>
inline Dual<K> sqrt(const Dual<K>& u) {
    const double s = std::sqrt(u.val);
    const double coeff = 0.5 / s;
    Dual<K> r(s);
    for (int i = 0; i < K; ++i) {
        r.grad[static_cast<std::size_t>(i)] = coeff * u.grad[static_cast<std::size_t>(i)];
    }
    return r;
}

inline double exp(double x) { return std::exp(x); }

template <int K>
inline Dual<K> exp(const Dual<K>& u) {
    const double e = std::exp(u.val);
    Dual<K> r(e);
    for (int i = 0; i < K; ++i) {
        r.grad[static_cast<std::size_t>(i)] = e * u.grad[static_cast<std::size_t>(i)];
    }
    return r;
}

inline double expm1(double x) { return std::expm1(x); }

template <int K>
inline Dual<K> expm1(const Dual<K>& u) {
    const double em = std::expm1(u.val);
    const double e = std::exp(u.val);
    Dual<K> r(em);
    for (int i = 0; i < K; ++i) {
        r.grad[static_cast<std::size_t>(i)] = e * u.grad[static_cast<std::size_t>(i)];
    }
    return r;
}

inline double sin(double x) { return std::sin(x); }

template <int K>
inline Dual<K> sin(const Dual<K>& u) {
    const double s = std::sin(u.val);
    const double c = std::cos(u.val);
    Dual<K> r(s);
    for (int i = 0; i < K; ++i) {
        r.grad[static_cast<std::size_t>(i)] = c * u.grad[static_cast<std::size_t>(i)];
    }
    return r;
}

inline double cos(double x) { return std::cos(x); }

template <int K>
inline Dual<K> cos(const Dual<K>& u) {
    const double c = std::cos(u.val);
    const double ms = -std::sin(u.val);
    Dual<K> r(c);
    for (int i = 0; i < K; ++i) {
        r.grad[static_cast<std::size_t>(i)] = ms * u.grad[static_cast<std::size_t>(i)];
    }
    return r;
}

namespace detail {

template<int K>
inline Dual<K> at_tie(const Dual<K>& a, const Dual<K>& b) {
    Dual<K> r = a;
    for (std::size_t i = 0; i < r.grad.size(); ++i) {
        if (a.grad[i] != b.grad[i]) r.grad[i] = std::numeric_limits<double>::quiet_NaN();
    }
    return r;
}

}

inline double abs(double x) { return std::abs(x); }

template <int K>
inline Dual<K> abs(const Dual<K>& u) {
    if (u.val == 0.0) return detail::at_tie(u, -u);
    return u.val < 0.0 ? -u : u;
}

inline double max(double a, double b) { return std::max(a, b); }

template <int K>
inline Dual<K> max(const Dual<K>& a, const Dual<K>& b) {
    if (a.val == b.val) return detail::at_tie(a, b);
    return a.val > b.val ? a : b;
}

template <int K>
inline Dual<K> max(const Dual<K>& a, double b) {
    return dog::max(a, Dual<K>(b));
}

template <int K>
inline Dual<K> max(double a, const Dual<K>& b) {
    return dog::max(Dual<K>(a), b);
}

inline double min(double a, double b) { return std::min(a, b); }

template <int K>
inline Dual<K> min(const Dual<K>& a, const Dual<K>& b) {
    if (a.val == b.val) return detail::at_tie(a, b);
    return a.val < b.val ? a : b;
}

template <int K>
inline Dual<K> min(const Dual<K>& a, double b) {
    return dog::min(a, Dual<K>(b));
}

template <int K>
inline Dual<K> min(double a, const Dual<K>& b) {
    return dog::min(Dual<K>(a), b);
}

inline double clamp(double x, double lo, double hi) {
    return std::clamp(x, lo, hi);
}

template <int K>
inline Dual<K> clamp(const Dual<K>& x, const Dual<K>& lo, const Dual<K>& hi) {
    if (lo.val == hi.val) return detail::at_tie(lo, hi);
    return dog::min(dog::max(x, lo), hi);
}

template <int K>
inline Dual<K> clamp(const Dual<K>& x, double lo, double hi) {
    return dog::clamp(x, Dual<K>(lo), Dual<K>(hi));
}

inline bool isfinite(double x) {
    return std::isfinite(x);
}

template <int K>
inline bool isfinite(const Dual<K>& x) {
    if (!std::isfinite(x.val)) return false;
    for (int i = 0; i < K; ++i) {
        if (!std::isfinite(x.grad[static_cast<std::size_t>(i)])) return false;
    }
    return true;
}

} // namespace dog
