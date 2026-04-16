#pragma once

/**
 * @file
 * @brief Render a laid-out Graph into a self-contained SVG document.
 *
 * Same renderer is used both by the CLI (`--svg`) and by the GUI's "Save SVG".
 */

#include "blueprint_autolayout/graph.hpp"
#include "blueprint_autolayout/layout.hpp"

#include <string>

namespace blueprint_autolayout {

/** @brief Sizes used by the renderer. */
struct SvgRenderOptions {
    double nodeWidth{180.0};
    double nodeHeight{56.0};
    double padding{40.0};      ///< Padding around the bounding box.
    double canvasMargin{40.0}; ///< Margin around the whole canvas.
};

/**
 * @brief Render the graph with straight edges between node centers.
 * @return A complete SVG document as a string.
 */
std::string renderGraphAsSvg(const Graph& graph, const SvgRenderOptions& options = {});

/**
 * @brief Render with routing data (e.g. waypoints from
 *        applyLayeredLayoutWithRouting()).
 *
 * Long edges follow the waypoints so they don't cut through other nodes.
 */
std::string renderGraphAsSvg(const Graph& graph, const LayeredLayoutResult& routing,
                             const SvgRenderOptions& options = {});

/** @brief Render and write the result to disk. */
void saveGraphAsSvg(const Graph& graph, const std::string& path,
                    const SvgRenderOptions& options = {});

/** @brief Render with routing and write the result to disk. */
void saveGraphAsSvg(const Graph& graph, const LayeredLayoutResult& routing,
                    const std::string& path, const SvgRenderOptions& options = {});

}
