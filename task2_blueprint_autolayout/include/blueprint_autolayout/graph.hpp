#pragma once

/**
 * @file
 * @brief Directed graph used by the layout algorithms.
 *
 * Nothing fancy: just nodes and edges with a stable insertion order, plus an
 * id -> index lookup so edges can reference nodes by user-chosen ids.
 */

#include <cstdint>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace blueprint_autolayout {

/** @brief Stable id of a node. Picked by the user, not by the library. */
using NodeId = std::int64_t;

/**
 * @brief One graph node plus its current 2D position.
 *
 * Position is (0, 0) until a layout algorithm fills it in.
 */
struct Node {
    NodeId id{};
    std::string name;
    double x{0.0};
    double y{0.0};
};

/** @brief Directed edge from @c from to @c to. */
struct Edge {
    NodeId from{};
    NodeId to{};
};

/**
 * @brief A directed graph with stable iteration order.
 *
 * Nodes keep their insertion order, so walking nodes() is deterministic. Same
 * for edges(). All lookups go through an internal id-to-index map.
 */
class Graph {
public:
    Graph() = default;

    /**
     * @brief Add a node to the graph.
     * @throws std::invalid_argument if a node with the same id already exists.
     */
    void addNode(Node node);

    /**
     * @brief Add an edge to the graph.
     * @throws std::invalid_argument if either endpoint id is unknown.
     */
    void addEdge(Edge edge);

    const std::vector<Node>& nodes() const noexcept { return nodes_; }
    std::vector<Node>& nodes() noexcept { return nodes_; }

    const std::vector<Edge>& edges() const noexcept { return edges_; }
    std::vector<Edge>& edges() noexcept { return edges_; }

    /**
     * @brief Look up a node's index in nodes() by id.
     * @throws std::out_of_range if the id is unknown.
     */
    std::size_t indexOf(NodeId id) const;

    /**
     * @brief Same as indexOf(), but returns -1 instead of throwing.
     */
    std::int64_t tryIndexOf(NodeId id) const noexcept;

    /** @brief Reset every node's (x, y) back to (0, 0). */
    void resetPositions() noexcept;

private:
    std::vector<Node> nodes_;
    std::vector<Edge> edges_;
    std::unordered_map<NodeId, std::size_t> idToIndex_;
};

}
