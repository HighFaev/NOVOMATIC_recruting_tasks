#pragma once

/**
 * @file
 * @brief Read and write a Graph in JSON.
 *
 * Expected JSON shape:
 * @code
 *   {
 *     "nodes": [{"id": 1, "name": "...", "x": 0.0, "y": 0.0}, ...],
 *     "edges": [{"from": 1, "to": 2}, ...]
 *   }
 * @endcode
 */

#include "blueprint_autolayout/graph.hpp"

#include <iosfwd>
#include <string>

namespace blueprint_autolayout {

/**
 * @brief Parse a Graph from a JSON string.
 * @throws std::runtime_error if the JSON is malformed or the schema is wrong.
 */
Graph parseGraphFromJson(const std::string& jsonText);

/**
 * @brief Serialise a Graph back to JSON.
 * @param indent Number of spaces per level; 0 means compact one-liner.
 */
std::string serializeGraphToJson(const Graph& graph, int indent = 2);

/** @brief Read JSON from disk and parse it into a Graph. */
Graph loadGraphFromFile(const std::string& path);

/** @brief Serialise a Graph and write it to disk. */
void saveGraphToFile(const Graph& graph, const std::string& path, int indent = 2);

}
