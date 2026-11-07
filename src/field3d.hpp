#pragma once
#include "thread_pool.hpp"
#include "vec3.hpp"

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// A scalar trail field on a periodic (toroidal) G x G x G grid. Cell (x, y, z) sits at
// those integer coordinates; values are stored x fastest, then y, then z.
class Field3D {
public:
    explicit Field3D(int size);

    int size() const { return size_; }
    std::span<const float> values() const { return values_; }
    float peak() const { return peak_; }   // the largest value, as of the last update

    void clear();

    // Trilinear interpolation, repeating the grid; p may lie up to one period outside it.
    float sample(const Vec3& p) const {
        const float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
        const float tx = p.x - fx, ty = p.y - fy, tz = p.z - fz;
        const int x0 = wrap(static_cast<int>(fx)), y0 = wrap(static_cast<int>(fy)), z0 = wrap(static_cast<int>(fz));
        const int x1 = next(x0), y1 = next(y0), z1 = next(z0);
        auto alongX = [&](int y, int z) {
            const float* row = &values_[index(0, y, z)];
            return row[x0] * (1 - tx) + row[x1] * tx;
        };
        const float c0 = alongX(y0, z0) * (1 - ty) + alongX(y1, z0) * ty;
        const float c1 = alongX(y0, z1) * (1 - ty) + alongX(y1, z1) * ty;
        return c0 * (1 - tz) + c1 * tz;
    }

    // Counts one deposit in the cell nearest to p, which must lie in [0, size] on every
    // axis. Safe to call from several threads at once, while others sample.
    void addDeposit(const Vec3& p) {
        auto nearest = [this](float c) {
            const int i = static_cast<int>(c + 0.5f);
            return i == size_ ? 0 : i;
        };
        std::atomic_ref<std::uint32_t>(deposits_[index(nearest(p.x), nearest(p.y), nearest(p.z))])
            .fetch_add(1, std::memory_order_relaxed);
    }

    // Adds `amount` per counted deposit, blurs along every axis with the binomial kernel
    // (1/4, 1/2, 1/4), multiplies by `decay` and updates peak().
    void update(float amount, float decay, ThreadPool& pool);

private:
    std::size_t index(int x, int y, int z) const {
        return (static_cast<std::size_t>(z) * size_ + y) * size_ + x;
    }
    int wrap(int i) const { return i < 0 ? i + size_ : i >= size_ ? i - size_ : i; }
    int next(int i) const { return i + 1 == size_ ? 0 : i + 1; }

    int size_;
    std::vector<float> values_, scratch_;
    std::vector<std::uint32_t> deposits_;   // per cell, since the last update
    float peak_ = 0;
};
