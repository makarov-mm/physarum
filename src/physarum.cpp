#include "physarum.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

// Agents are re-sorted by their position every this many steps (see sortAgents).
constexpr unsigned SortInterval = 4;

// xorshift64 with 24 random bits as a float in [0, 1).
float random01(std::uint64_t& state) {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return static_cast<float>(state >> 40) * (1.0f / 16'777'216.0f);
}

// Uniform on the unit sphere, without trigonometry (Marsaglia, 1972).
Vec3 randomDirection(std::uint64_t& state) {
    for (;;) {
        const float a = 2 * random01(state) - 1, b = 2 * random01(state) - 1;
        const float s = a * a + b * b;
        if (s < 1) {
            const float r = 2 * std::sqrt(1 - s);
            return {a * r, b * r, 1 - 2 * s};
        }
    }
}

// splitmix64, to give every agent's generator an unrelated start.
std::uint64_t splitMix(std::uint64_t& seed) {
    std::uint64_t z = seed += 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// Back into [0, size) after a step shorter than the grid.
float wrap(float c, float size) { return c < 0 ? c + size : c >= size ? c - size : c; }

}  // namespace

Physarum::Physarum(const PhysarumParams& params, unsigned threads)
    : params_(params),
      pool_(threads),
      field_(params.grid),
      agents_(static_cast<std::size_t>(params.agents)),
      sorted_(agents_.positions.size()),
      rows_(agents_.positions.size()) {
    reset();
}

void Physarum::reset() {
    field_.clear();
    steps_ = 0;
    std::uint64_t seed = params_.seed;
    const float g = static_cast<float>(params_.grid);
    for (std::size_t i = 0; i < agentCount(); ++i) {
        std::uint64_t state = splitMix(seed) | 1;   // xorshift never leaves 0
        // Uniformly through the volume: seeded in a shell, the agents collapse into a blob.
        agents_.positions[i] = {random01(state) * g, random01(state) * g, random01(state) * g};
        agents_.headings[i] = randomDirection(state);
        agents_.trail[i] = 0;
        agents_.random[i] = state;
    }
}

void Physarum::step() {
    if (steps_++ % SortInterval == 0)
        sortAgents();

    const PhysarumParams& p = params_;
    const float g = static_cast<float>(p.grid);
    const float coneCos = std::cos(p.sensorAngle), coneSin = std::sin(p.sensorAngle);

    // The agents only read the field while they move, so they move in parallel; their
    // deposits are counted and added by the field update.
    pool_.parallelFor(agentCount(), [&](std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i) {
            const Vec3 position = agents_.positions[i], heading = agents_.headings[i];

            // Sense: one sensor straight ahead and four on a cone around the heading
            // (right, up, left, down in a frame around it).
            const Vec3 right = heading.cross(std::fabs(heading.y) < 0.9f ? Vec3{0, 1, 0} : Vec3{1, 0, 0}).normalized();
            const Vec3 up = heading.cross(right);
            const Vec3 ahead = heading * coneCos, aside = right * coneSin, above = up * coneSin;
            Vec3 best = heading;
            float strongest = field_.sample(position + heading * p.sensorDist);
            for (const Vec3& sensor : {ahead + aside, ahead + above, ahead - aside, ahead - above}) {
                const float trail = field_.sample(position + sensor * p.sensorDist);
                if (trail > strongest) {
                    strongest = trail;
                    best = sensor;
                }
            }

            // Steer toward the strongest scent with a little wobble, or wander if there is none.
            std::uint64_t& random = agents_.random[i];
            const Vec3 turned = strongest > 1e-6f
                ? ((heading + (best - heading) * p.turnRate).normalized() + randomDirection(random) * p.jitter).normalized()
                : (heading + randomDirection(random) * 0.5f).normalized();

            // Move, wrapping around the torus, and drop trail.
            const Vec3 moved = position + turned * p.stepSize;
            const Vec3 wrapped = {wrap(moved.x, g), wrap(moved.y, g), wrap(moved.z, g)};
            agents_.positions[i] = wrapped;
            agents_.headings[i] = turned;
            agents_.trail[i] = strongest;
            field_.addDeposit(wrapped);
        }
    });

    // Diffuse and decay: well-travelled paths stay strong, unused ones fade.
    field_.update(p.deposit, p.decay, pool_);
}

// Puts the agents in the order of the field rows they are in, so the agents a thread
// handles one after another read nearby cells: the sensing is far kinder to the caches
// then. They move a cell per step at most, so the order holds up for a few steps. A
// stable counting sort, in parallel: each thread sorts a part of the agents into its
// own slots of every row.
void Physarum::sortAgents() {
    const int g = params_.grid;
    const std::size_t count = agentCount(), rows = static_cast<std::size_t>(g) * g, parts = pool_.size();
    auto partBegin = [&](std::size_t part) { return count * part / parts; };

    rowOffsets_.assign(parts * rows, 0);
    pool_.parallelFor(parts, [&](std::size_t begin, std::size_t end) {
        for (std::size_t part = begin; part < end; ++part) {
            std::size_t* counts = &rowOffsets_[part * rows];
            for (std::size_t i = partBegin(part); i < partBegin(part + 1); ++i) {
                const Vec3& position = agents_.positions[i];   // in [0, g]: g belongs to row 0
                const int y = static_cast<int>(position.y) % g, z = static_cast<int>(position.z) % g;
                rows_[i] = static_cast<std::uint32_t>(z * g + y);
                ++counts[rows_[i]];
            }
        }
    });

    std::size_t offset = 0;
    for (std::size_t row = 0; row < rows; ++row)
        for (std::size_t part = 0; part < parts; ++part)
            offset += std::exchange(rowOffsets_[part * rows + row], offset);

    pool_.parallelFor(parts, [&](std::size_t begin, std::size_t end) {
        for (std::size_t part = begin; part < end; ++part) {
            std::size_t* slots = &rowOffsets_[part * rows];
            for (std::size_t i = partBegin(part); i < partBegin(part + 1); ++i) {
                const std::size_t to = slots[rows_[i]]++;
                sorted_.positions[to] = agents_.positions[i];
                sorted_.headings[to] = agents_.headings[i];
                sorted_.trail[to] = agents_.trail[i];
                sorted_.random[to] = agents_.random[i];
            }
        }
    });
    std::swap(agents_, sorted_);
}
