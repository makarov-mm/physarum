#include "field3d.hpp"

#include <algorithm>
#include <utility>

Field3D::Field3D(int size)
    : size_(size),
      values_(static_cast<std::size_t>(size) * size * size),
      scratch_(values_.size()),
      deposits_(values_.size()) {}

void Field3D::clear() {
    std::ranges::fill(values_, 0.0f);
    std::ranges::fill(deposits_, 0u);
    peak_ = 0;
}

// Each pass works on whole rows of x, which keeps the memory access sequential and the
// inner loops vectorizable; the rows are spread over the threads.
void Field3D::update(float amount, float decay, ThreadPool& pool) {
    const int g = size_;
    const std::size_t rows = static_cast<std::size_t>(g) * g;   // row r is y = r % g, z = r / g

    // x: add the deposits, then blur along the row (values -> scratch).
    pool.parallelFor(rows, [&](std::size_t begin, std::size_t end) {
        for (std::size_t r = begin; r < end; ++r) {
            float* in = &values_[r * g];
            std::uint32_t* deposits = &deposits_[r * g];
            float* out = &scratch_[r * g];
            for (int x = 0; x < g; ++x) {
                in[x] += static_cast<float>(deposits[x]) * amount;
                deposits[x] = 0;
            }
            out[0] = 0.25f * in[g - 1] + 0.5f * in[0] + 0.25f * in[1];
            for (int x = 1; x < g - 1; ++x)
                out[x] = 0.25f * in[x - 1] + 0.5f * in[x] + 0.25f * in[x + 1];
            out[g - 1] = 0.25f * in[g - 2] + 0.5f * in[g - 1] + 0.25f * in[0];
        }
    });

    // y: blur with the rows before and after (scratch -> values).
    pool.parallelFor(rows, [&](std::size_t begin, std::size_t end) {
        for (std::size_t r = begin; r < end; ++r) {
            const int y = static_cast<int>(r % g), z = static_cast<int>(r / g);
            const float* before = &scratch_[index(0, wrap(y - 1), z)];
            const float* row = &scratch_[r * g];
            const float* after = &scratch_[index(0, next(y), z)];
            float* out = &values_[r * g];
            for (int x = 0; x < g; ++x)
                out[x] = 0.25f * before[x] + 0.5f * row[x] + 0.25f * after[x];
        }
    });

    // z: blur with the same row in the slices before and after, and decay (values -> scratch).
    std::atomic<float> peak{0.0f};
    pool.parallelFor(rows, [&](std::size_t begin, std::size_t end) {
        float chunkPeak = 0;
        for (std::size_t r = begin; r < end; ++r) {
            const int y = static_cast<int>(r % g), z = static_cast<int>(r / g);
            const float* before = &values_[index(0, y, wrap(z - 1))];
            const float* row = &values_[r * g];
            const float* after = &values_[index(0, y, next(z))];
            float* out = &scratch_[r * g];
            for (int x = 0; x < g; ++x) {
                out[x] = (0.25f * before[x] + 0.5f * row[x] + 0.25f * after[x]) * decay;
                chunkPeak = std::max(chunkPeak, out[x]);
            }
        }
        for (float seen = peak.load(std::memory_order_relaxed);
             chunkPeak > seen && !peak.compare_exchange_weak(seen, chunkPeak, std::memory_order_relaxed);) {
        }
    });

    std::swap(values_, scratch_);
    peak_ = peak.load(std::memory_order_relaxed);
}
