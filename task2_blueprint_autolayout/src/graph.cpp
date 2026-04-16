#include "blueprint_autolayout/graph.hpp"

namespace blueprint_autolayout {

void Graph::addNode(Node node) {
    if (idToIndex_.find(node.id) != idToIndex_.end()) {
        throw std::invalid_argument("Graph::addNode: duplicate node id");
    }
    const std::size_t index = nodes_.size();
    idToIndex_.emplace(node.id, index);
    nodes_.push_back(std::move(node));
}

void Graph::addEdge(Edge edge) {
    if (idToIndex_.find(edge.from) == idToIndex_.end()) {
        throw std::invalid_argument("Graph::addEdge: unknown 'from' node id");
    }
    if (idToIndex_.find(edge.to) == idToIndex_.end()) {
        throw std::invalid_argument("Graph::addEdge: unknown 'to' node id");
    }
    edges_.push_back(edge);
}

std::size_t Graph::indexOf(NodeId id) const {
    auto it = idToIndex_.find(id);
    if (it == idToIndex_.end()) {
        throw std::out_of_range("Graph::indexOf: node id not found");
    }
    return it->second;
}

std::int64_t Graph::tryIndexOf(NodeId id) const noexcept {
    auto it = idToIndex_.find(id);
    if (it == idToIndex_.end()) {
        return -1;
    }
    return static_cast<std::int64_t>(it->second);
}

void Graph::resetPositions() noexcept {
    for (auto& node : nodes_) {
        node.x = 0.0;
        node.y = 0.0;
    }
}

}
