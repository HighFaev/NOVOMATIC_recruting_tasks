#include "blueprint_autolayout/layout.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <random>
#include <vector>

namespace blueprint_autolayout {

namespace {

constexpr double kPi = 3.14159265358979323846;

}

void applyForceDirectedLayout(Graph& graph, const ForceDirectedLayoutOptions& options) {
    auto& nodes = graph.nodes();
    const std::size_t n = nodes.size();
    if (n == 0) return;

    std::mt19937 rng(options.seed);
    const double radius = options.optimalDistance * std::sqrt(static_cast<double>(n));
    std::uniform_real_distribution<double> angleDist(0.0, 2.0 * kPi);
    std::uniform_real_distribution<double> radiusDist(0.0, radius);
    for (auto& node : nodes) {
        const double a = angleDist(rng);
        const double r = radiusDist(rng);
        node.x = options.originX + r * std::cos(a);
        node.y = options.originY + r * std::sin(a);
    }

    const double k = options.optimalDistance;
    const double kSq = k * k;

    std::vector<double> dispX(n, 0.0);
    std::vector<double> dispY(n, 0.0);

    std::vector<std::pair<std::size_t, std::size_t>> edgeIndices;
    edgeIndices.reserve(graph.edges().size());
    for (const auto& edge : graph.edges()) {
        const auto fi = graph.tryIndexOf(edge.from);
        const auto ti = graph.tryIndexOf(edge.to);
        if (fi < 0 || ti < 0 || fi == ti) continue;
        edgeIndices.emplace_back(static_cast<std::size_t>(fi),
                                 static_cast<std::size_t>(ti));
    }

    double temperature = options.initialTemperature;
    const double cooling =
        options.iterations > 0
            ? std::pow(options.minTemperature / std::max(1.0, options.initialTemperature),
                       1.0 / static_cast<double>(options.iterations))
            : 1.0;

    for (int iter = 0; iter < options.iterations; ++iter) {
        std::fill(dispX.begin(), dispX.end(), 0.0);
        std::fill(dispY.begin(), dispY.end(), 0.0);

        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = i + 1; j < n; ++j) {
                double dx = nodes[i].x - nodes[j].x;
                double dy = nodes[i].y - nodes[j].y;
                double distSq = dx * dx + dy * dy;
                if (distSq < 1e-6) {
                    // Nudge perfectly overlapping nodes apart deterministically
                    // so the simulation can take it from there.
                    dx = 0.01 * (static_cast<double>(i) - static_cast<double>(j));
                    dy = 0.01;
                    distSq = dx * dx + dy * dy;
                }
                const double dist = std::sqrt(distSq);
                const double f = kSq / dist;
                const double fx = dx / dist * f;
                const double fy = dy / dist * f;
                dispX[i] += fx;
                dispY[i] += fy;
                dispX[j] -= fx;
                dispY[j] -= fy;
            }
        }

        for (const auto& [from, to] : edgeIndices) {
            const double dx = nodes[from].x - nodes[to].x;
            const double dy = nodes[from].y - nodes[to].y;
            const double dist = std::max(std::sqrt(dx * dx + dy * dy), 1e-6);
            const double f = (dist * dist) / k;
            const double fx = dx / dist * f;
            const double fy = dy / dist * f;
            dispX[from] -= fx;
            dispY[from] -= fy;
            dispX[to] += fx;
            dispY[to] += fy;
        }

        for (std::size_t i = 0; i < n; ++i) {
            const double dist = std::max(std::sqrt(dispX[i] * dispX[i] + dispY[i] * dispY[i]),
                                         1e-6);
            const double step = std::min(dist, temperature);
            nodes[i].x += dispX[i] / dist * step;
            nodes[i].y += dispY[i] / dist * step;
        }

        temperature = std::max(temperature * cooling, options.minTemperature);
    }
}

namespace {

class ForceDirectedAlgorithm : public ILayoutAlgorithm {
public:
    explicit ForceDirectedAlgorithm(ForceDirectedLayoutOptions options) : options_(options) {}
    void apply(Graph& graph) override { applyForceDirectedLayout(graph, options_); }
    const char* name() const noexcept override { return "force-directed"; }
private:
    ForceDirectedLayoutOptions options_;
};

}

std::unique_ptr<ILayoutAlgorithm> makeForceDirectedAlgorithm(ForceDirectedLayoutOptions options) {
    return std::make_unique<ForceDirectedAlgorithm>(options);
}

}
