#pragma once
#include "field3d.hpp"
#include "thread_pool.hpp"
#include "vec3.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <thread>
#include <vector>

struct PhysarumParams {
    int grid = 128;               // the field is grid^3 cells
    int agents = 1'200'000;
    float sensorAngle = 0.45f;    // radians between the heading and the four side sensors
    float sensorDist = 9.0f;      // how far ahead the agents look, in cells
    float turnRate = 0.35f;       // how hard they steer toward the best sensor
    float stepSize = 1.0f;        // move per step, in cells (less than the grid)
    float deposit = 5.0f;         // trail dropped per agent per step
    float decay = 0.90f;          // trail multiplier after diffusion
    float jitter = 0.10f;         // random heading wobble
    std::uint64_t seed = 1234567;
};

// Jones' agent-based Physarum model in 3D: every step each agent senses the trail
// ahead, steers toward the strongest scent, moves and drops a little trail; then the
// trail diffuses and decays. The result depends on the parameters only, not on the
// number of threads.
class Physarum {
public:
    explicit Physarum(const PhysarumParams& params, unsigned threads = std::thread::hardware_concurrency());

    // Back to the start: the agents spread through the volume again, no trail.
    void reset();
    void step();

    int gridSize() const { return field_.size(); }
    std::size_t agentCount() const { return agents_.positions.size(); }
    std::span<const Vec3> positions() const { return agents_.positions; }
    // The trail each agent sensed in the last step (for colouring).
    std::span<const float> agentTrail() const { return agents_.trail; }
    const Field3D& field() const { return field_; }

private:
    struct Agents {
        std::vector<Vec3> positions, headings;
        std::vector<float> trail;
        std::vector<std::uint64_t> random;   // a generator per agent, so they can move in parallel

        explicit Agents(std::size_t count) : positions(count), headings(count), trail(count), random(count) {}
    };

    void sortAgents();

    PhysarumParams params_;
    ThreadPool pool_;
    Field3D field_;
    Agents agents_, sorted_;
    std::vector<std::uint32_t> rows_;         // the field row of each agent, for sorting
    std::vector<std::size_t> rowOffsets_;     // per thread and row, for sorting
    unsigned steps_ = 0;
};
