#pragma once

/**
 * @file
 * @brief Two layout algorithms for blueprint graphs.
 *
 * - A layered (Sugiyama-style) layout: best for flow-like graphs.
 * - A force-directed (Fruchterman-Reingold) layout: best for dense graphs.
 *
 * Both of them write the resulting positions back into the Graph in place.
 */

#include "blueprint_autolayout/graph.hpp"

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace blueprint_autolayout {

/** @brief Axis-aligned box around all node positions. */
struct BoundingBox {
    double minX{0.0};
    double minY{0.0};
    double maxX{0.0};
    double maxY{0.0};

    double width() const noexcept { return maxX - minX; }
    double height() const noexcept { return maxY - minY; }
};

/** @brief Compute the bounding box of every node position. */
BoundingBox computeBoundingBox(const Graph& graph) noexcept;

/**
 * @brief Shift all nodes so the bounding box starts at (padding, padding).
 * @param padding Extra space left to the top and to the left of the graph.
 */
void normalizePositions(Graph& graph, double padding = 0.0) noexcept;

/** @brief Tunables for the layered layout. */
struct LayeredLayoutOptions {
    double layerSpacing{250.0};      ///< Horizontal gap between layers.
    double nodeSpacing{100.0};       ///< Vertical gap between nodes in the same layer.
    double originX{100.0};           ///< X of the leftmost layer.
    double originY{300.0};           ///< Y center of the layout.
    int crossingReductionSweeps{12}; ///< How many barycenter passes to run.
};

/**
 * @brief Routing waypoints produced by the layered layout.
 *
 * edgeWaypoints[i] holds the (x, y) of every dummy node that was added
 * between the source and target layers of edges()[i]. An empty entry means
 * a straight edge (or a back-edge we don't try to route).
 */
struct LayeredLayoutResult {
    std::vector<std::vector<std::pair<double, double>>> edgeWaypoints;
};

/**
 * @brief Run the layered layout in place.
 *
 * Any routing data is thrown away. Use applyLayeredLayoutWithRouting() if you
 * care about bent long edges.
 */
void applyLayeredLayout(Graph& graph, const LayeredLayoutOptions& options = {});

/**
 * @brief Same as applyLayeredLayout() but also returns the waypoints,
 *        so the SVG renderer can bend long edges around unrelated nodes.
 */
LayeredLayoutResult applyLayeredLayoutWithRouting(
    Graph& graph, const LayeredLayoutOptions& options = {});

/** @brief Tunables for the force-directed layout. */
struct ForceDirectedLayoutOptions {
    double optimalDistance{200.0};  ///< Target edge lenght.
    int iterations{300};            ///< Total number of update steps.
    double initialTemperature{200.0};
    double minTemperature{1.0};
    std::uint32_t seed{1u};         ///< RNG seed, so runs are reproducible.
    double originX{500.0};
    double originY{500.0};
};

/** @brief Run the force-directed layout in place. */
void applyForceDirectedLayout(Graph& graph, const ForceDirectedLayoutOptions& options = {});

/**
 * @brief Small strategy interface so callers can swap algorithms at runtime.
 */
class ILayoutAlgorithm {
public:
    virtual ~ILayoutAlgorithm() = default;
    /** @brief Run the algorithm in place on @p grah. */
    virtual void apply(Graph& graph) = 0;
    /** @brief Short human-readable name for logs. */
    virtual const char* name() const noexcept = 0;
};

/** @brief Wraps the layered layout in an ILayoutAlgorithm. */
std::unique_ptr<ILayoutAlgorithm> makeLayeredAlgorithm(LayeredLayoutOptions options = {});

/** @brief Wraps the force-directed layout in an ILayoutAlgorithm. */
std::unique_ptr<ILayoutAlgorithm> makeForceDirectedAlgorithm(ForceDirectedLayoutOptions options = {});

}
