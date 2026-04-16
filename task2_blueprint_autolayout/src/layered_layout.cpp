#include "blueprint_autolayout/layout.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <numeric>
#include <utility>
#include <vector>

namespace blueprint_autolayout {

namespace {

// Returns a flag per edge: true if the edge is a back-edge in the DFS forest
// and should be ignored when computing layer assignment.
std::vector<bool> findBackEdges(const Graph& graph) {
    const auto& nodes = graph.nodes();
    const auto& edges = graph.edges();
    const std::size_t n = nodes.size();

    std::vector<std::vector<std::size_t>> outgoing(n);
    for (std::size_t i = 0; i < edges.size(); ++i) {
        const auto from = graph.tryIndexOf(edges[i].from);
        if (from >= 0) {
            outgoing[static_cast<std::size_t>(from)].push_back(i);
        }
    }

    enum Color : char { White, Gray, Black };
    std::vector<Color> color(n, White);
    std::vector<bool> isBack(edges.size(), false);

    // Iterative DFS to handle deeply nested graphs without stack overflow.
    for (std::size_t start = 0; start < n; ++start) {
        if (color[start] != White) continue;
        std::vector<std::pair<std::size_t, std::size_t>> stack;
        stack.emplace_back(start, 0);
        color[start] = Gray;

        while (!stack.empty()) {
            auto& [node, pos] = stack.back();
            if (pos >= outgoing[node].size()) {
                color[node] = Black;
                stack.pop_back();
                continue;
            }
            const std::size_t edgeIdx = outgoing[node][pos++];
            const auto toIdx = graph.tryIndexOf(edges[edgeIdx].to);
            if (toIdx < 0) continue;
            const auto to = static_cast<std::size_t>(toIdx);
            if (color[to] == White) {
                color[to] = Gray;
                stack.emplace_back(to, 0);
            } else if (color[to] == Gray) {
                isBack[edgeIdx] = true;
            }
        }
    }
    return isBack;
}

// Longest-path layering on the DAG that remains after removing back edges.
std::vector<int> assignLayers(const Graph& graph, const std::vector<bool>& isBack) {
    const auto& edges = graph.edges();
    const std::size_t n = graph.nodes().size();

    std::vector<std::vector<std::size_t>> next(n);
    std::vector<int> indeg(n, 0);
    for (std::size_t i = 0; i < edges.size(); ++i) {
        if (isBack[i]) continue;
        const auto a = graph.tryIndexOf(edges[i].from);
        const auto b = graph.tryIndexOf(edges[i].to);
        if (a < 0 || b < 0) continue;
        next[static_cast<std::size_t>(a)].push_back(static_cast<std::size_t>(b));
        ++indeg[static_cast<std::size_t>(b)];
    }

    std::vector<int> layer(n, 0);
    std::vector<std::size_t> queue;
    queue.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        if (indeg[i] == 0) queue.push_back(i);
    }
    for (std::size_t head = 0; head < queue.size(); ++head) {
        const auto u = queue[head];
        for (const auto v : next[u]) {
            layer[v] = std::max(layer[v], layer[u] + 1);
            if (--indeg[v] == 0) queue.push_back(v);
        }
    }
    return layer;
}

// Reorder `moving` so that the position of each node minimises crossings with
// `reference`, using the average position of its neighbours on `reference` as
// the sort key.
void barycenterSort(std::vector<std::size_t>& moving,
                    const std::vector<std::size_t>& reference,
                    const std::vector<std::vector<std::size_t>>& neighbours) {
    std::vector<int> referenceIndex(neighbours.size(), -1);
    for (std::size_t i = 0; i < reference.size(); ++i) {
        referenceIndex[reference[i]] = static_cast<int>(i);
    }

    std::vector<double> key(moving.size());
    for (std::size_t i = 0; i < moving.size(); ++i) {
        const auto& nb = neighbours[moving[i]];
        double sum = 0.0;
        int matched = 0;
        for (const auto v : nb) {
            const int ri = referenceIndex[v];
            if (ri >= 0) {
                sum += static_cast<double>(ri);
                ++matched;
            }
        }
        key[i] = matched > 0 ? sum / matched : static_cast<double>(i);
    }

    std::vector<std::size_t> order(moving.size());
    std::iota(order.begin(), order.end(), 0u);
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t a, std::size_t b) { return key[a] < key[b]; });

    std::vector<std::size_t> rearranged(moving.size());
    for (std::size_t i = 0; i < order.size(); ++i) rearranged[i] = moving[order[i]];
    moving.swap(rearranged);
}

// Run the layered algorithm and return the final geometry.
//
// `nodeX` / `nodeY` are returned for ALL logical nodes; the first
// graph.nodes().size() entries correspond to real nodes. The trailing entries
// belong to dummy nodes that were inserted to keep long edges from cutting
// through unrelated nodes; their positions become edge waypoints.
struct LayoutGeometry {
    std::vector<double> nodeX;
    std::vector<double> nodeY;
    // edgeChain[i] = list of logical-node indices for edge i (real, then 0+
    // dummies, then real). Empty for back-edges.
    std::vector<std::vector<std::size_t>> edgeChain;
};

LayoutGeometry runLayered(const Graph& graph, const LayeredLayoutOptions& options) {
    LayoutGeometry geom;
    const auto& nodes = graph.nodes();
    const std::size_t n = nodes.size();
    if (n == 0) {
        return geom;
    }

    const auto backFlags = findBackEdges(graph);
    const auto realLayer = assignLayers(graph, backFlags);

    // Build logical nodes: real ones first (indices 0..n-1), dummies appended
    // as we discover long edges.
    std::vector<int> nodeLayer(realLayer);
    const auto& edges = graph.edges();
    geom.edgeChain.assign(edges.size(), {});

    for (std::size_t ei = 0; ei < edges.size(); ++ei) {
        if (backFlags[ei]) continue;
        const auto fi = graph.tryIndexOf(edges[ei].from);
        const auto ti = graph.tryIndexOf(edges[ei].to);
        if (fi < 0 || ti < 0) continue;

        const auto from = static_cast<std::size_t>(fi);
        const auto to = static_cast<std::size_t>(ti);
        geom.edgeChain[ei].push_back(from);
        for (int l = realLayer[from] + 1; l < realLayer[to]; ++l) {
            const std::size_t dummy = nodeLayer.size();
            nodeLayer.push_back(l);
            geom.edgeChain[ei].push_back(dummy);
        }
        geom.edgeChain[ei].push_back(to);
    }

    const std::size_t total = nodeLayer.size();
    const int maxLayer = *std::max_element(nodeLayer.begin(), nodeLayer.end());
    const std::size_t numLayers = static_cast<std::size_t>(maxLayer) + 1;

    std::vector<std::vector<std::size_t>> layerNodes(numLayers);
    for (std::size_t i = 0; i < total; ++i) {
        layerNodes[static_cast<std::size_t>(nodeLayer[i])].push_back(i);
    }

    // Up/down adjacency in the dummy-augmented graph, restricted to consecutive
    // layers — exactly what barycentre ordering needs.
    std::vector<std::vector<std::size_t>> upN(total);
    std::vector<std::vector<std::size_t>> downN(total);
    for (const auto& chain : geom.edgeChain) {
        for (std::size_t k = 0; k + 1 < chain.size(); ++k) {
            downN[chain[k]].push_back(chain[k + 1]);
            upN[chain[k + 1]].push_back(chain[k]);
        }
    }

    for (int sweep = 0; sweep < options.crossingReductionSweeps; ++sweep) {
        for (std::size_t l = 1; l < numLayers; ++l) {
            barycenterSort(layerNodes[l], layerNodes[l - 1], upN);
        }
        for (std::size_t l = numLayers - 1; l > 0; --l) {
            barycenterSort(layerNodes[l - 1], layerNodes[l], downN);
        }
    }

    geom.nodeX.assign(total, 0.0);
    geom.nodeY.assign(total, 0.0);
    for (std::size_t l = 0; l < numLayers; ++l) {
        const auto& row = layerNodes[l];
        const double laneHeight = static_cast<double>(row.size() - 1) * options.nodeSpacing;
        const double topY = options.originY - laneHeight * 0.5;
        const double x = options.originX + static_cast<double>(l) * options.layerSpacing;
        for (std::size_t i = 0; i < row.size(); ++i) {
            geom.nodeX[row[i]] = x;
            geom.nodeY[row[i]] = topY + static_cast<double>(i) * options.nodeSpacing;
        }
    }
    return geom;
}

void writeRealNodes(Graph& graph, const LayoutGeometry& geom) {
    auto& nodes = graph.nodes();
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        nodes[i].x = geom.nodeX[i];
        nodes[i].y = geom.nodeY[i];
    }
}

}

void applyLayeredLayout(Graph& graph, const LayeredLayoutOptions& options) {
    if (graph.nodes().empty()) return;
    const auto geom = runLayered(graph, options);
    writeRealNodes(graph, geom);
}

LayeredLayoutResult applyLayeredLayoutWithRouting(Graph& graph,
                                                  const LayeredLayoutOptions& options) {
    LayeredLayoutResult result;
    if (graph.nodes().empty()) {
        result.edgeWaypoints.assign(graph.edges().size(), {});
        return result;
    }

    const auto geom = runLayered(graph, options);
    writeRealNodes(graph, geom);

    result.edgeWaypoints.assign(graph.edges().size(), {});
    for (std::size_t ei = 0; ei < geom.edgeChain.size(); ++ei) {
        const auto& chain = geom.edgeChain[ei];
        for (std::size_t k = 1; k + 1 < chain.size(); ++k) {
            result.edgeWaypoints[ei].emplace_back(geom.nodeX[chain[k]],
                                                  geom.nodeY[chain[k]]);
        }
    }
    return result;
}

BoundingBox computeBoundingBox(const Graph& graph) noexcept {
    BoundingBox box{};
    if (graph.nodes().empty()) return box;
    double minX = std::numeric_limits<double>::infinity();
    double minY = std::numeric_limits<double>::infinity();
    double maxX = -std::numeric_limits<double>::infinity();
    double maxY = -std::numeric_limits<double>::infinity();
    for (const auto& node : graph.nodes()) {
        minX = std::min(minX, node.x);
        minY = std::min(minY, node.y);
        maxX = std::max(maxX, node.x);
        maxY = std::max(maxY, node.y);
    }
    box.minX = minX; box.minY = minY; box.maxX = maxX; box.maxY = maxY;
    return box;
}

void normalizePositions(Graph& graph, double padding) noexcept {
    if (graph.nodes().empty()) return;
    const auto box = computeBoundingBox(graph);
    const double dx = padding - box.minX;
    const double dy = padding - box.minY;
    for (auto& node : graph.nodes()) {
        node.x += dx;
        node.y += dy;
    }
}

namespace {

class LayeredAlgorithm : public ILayoutAlgorithm {
public:
    explicit LayeredAlgorithm(LayeredLayoutOptions options) : options_(options) {}
    void apply(Graph& graph) override { applyLayeredLayout(graph, options_); }
    const char* name() const noexcept override { return "layered"; }
private:
    LayeredLayoutOptions options_;
};

}

std::unique_ptr<ILayoutAlgorithm> makeLayeredAlgorithm(LayeredLayoutOptions options) {
    return std::make_unique<LayeredAlgorithm>(options);
}

}
