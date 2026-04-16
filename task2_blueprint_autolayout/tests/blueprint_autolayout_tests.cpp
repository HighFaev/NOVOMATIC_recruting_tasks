#include "blueprint_autolayout/graph.hpp"
#include "blueprint_autolayout/json_io.hpp"
#include "blueprint_autolayout/layout.hpp"
#include "blueprint_autolayout/svg_renderer.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

using namespace blueprint_autolayout;

namespace {

Graph makeExampleGraph() {
    Graph graph;
    graph.addNode({1, "Event BeginPlay", 0.0, 0.0});
    graph.addNode({2, "Branch", 0.0, 0.0});
    graph.addNode({3, "Play Sound (True)", 0.0, 0.0});
    graph.addNode({4, "Spawn Actor (False)", 0.0, 0.0});
    graph.addEdge({1, 2});
    graph.addEdge({2, 3});
    graph.addEdge({2, 4});
    return graph;
}

const char* kSampleJson = R"json({
  "nodes": [
    { "id": 1, "name": "Event BeginPlay", "x": 0, "y": 0 },
    { "id": 2, "name": "Branch", "x": 0, "y": 0 },
    { "id": 3, "name": "Play Sound (True)", "x": 0, "y": 0 },
    { "id": 4, "name": "Spawn Actor (False)", "x": 0, "y": 0 }
  ],
  "edges": [
    { "from": 1, "to": 2 },
    { "from": 2, "to": 3 },
    { "from": 2, "to": 4 }
  ]
})json";

}

TEST(GraphTest, AddNodeRejectsDuplicateIds) {
    Graph g;
    g.addNode({1, "A", 0.0, 0.0});
    EXPECT_THROW(g.addNode({1, "B", 0.0, 0.0}), std::invalid_argument);
}

TEST(GraphTest, AddEdgeRequiresExistingEndpoints) {
    Graph g;
    g.addNode({1, "A", 0.0, 0.0});
    EXPECT_THROW(g.addEdge({1, 99}), std::invalid_argument);
    EXPECT_THROW(g.addEdge({99, 1}), std::invalid_argument);
}

TEST(JsonIoTest, ParsesSampleBlueprint) {
    Graph g = parseGraphFromJson(kSampleJson);
    ASSERT_EQ(g.nodes().size(), 4u);
    ASSERT_EQ(g.edges().size(), 3u);
    EXPECT_EQ(g.nodes().front().id, 1);
    EXPECT_EQ(g.nodes().front().name, "Event BeginPlay");
    EXPECT_DOUBLE_EQ(g.nodes().front().x, 0.0);
    EXPECT_DOUBLE_EQ(g.nodes().front().y, 0.0);
    EXPECT_EQ(g.edges().back().from, 2);
    EXPECT_EQ(g.edges().back().to, 4);
}

TEST(JsonIoTest, RoundTripPreservesNodesAndEdges) {
    Graph g = makeExampleGraph();
    g.nodes()[0].x = 100;
    g.nodes()[0].y = 300;
    g.nodes()[1].x = 350;
    g.nodes()[1].y = 300;

    const std::string serialized = serializeGraphToJson(g);
    Graph parsed = parseGraphFromJson(serialized);

    ASSERT_EQ(parsed.nodes().size(), g.nodes().size());
    for (std::size_t i = 0; i < parsed.nodes().size(); ++i) {
        EXPECT_EQ(parsed.nodes()[i].id, g.nodes()[i].id);
        EXPECT_EQ(parsed.nodes()[i].name, g.nodes()[i].name);
        EXPECT_DOUBLE_EQ(parsed.nodes()[i].x, g.nodes()[i].x);
        EXPECT_DOUBLE_EQ(parsed.nodes()[i].y, g.nodes()[i].y);
    }

    ASSERT_EQ(parsed.edges().size(), g.edges().size());
    for (std::size_t i = 0; i < parsed.edges().size(); ++i) {
        EXPECT_EQ(parsed.edges()[i].from, g.edges()[i].from);
        EXPECT_EQ(parsed.edges()[i].to, g.edges()[i].to);
    }
}

TEST(JsonIoTest, RejectsMalformedJson) {
    EXPECT_THROW(parseGraphFromJson("not a json"), std::runtime_error);
    EXPECT_THROW(parseGraphFromJson(R"({"nodes": [], "edges": "oops"})"), std::runtime_error);
    EXPECT_THROW(parseGraphFromJson(R"({"nodes": [{"id": "x"}], "edges": []})"), std::runtime_error);
}

TEST(LayeredLayoutTest, AssignsHierarchicalColumnsForDagExample) {
    Graph g = makeExampleGraph();
    LayeredLayoutOptions options;
    options.originX = 100.0;
    options.originY = 300.0;
    options.layerSpacing = 250.0;
    options.nodeSpacing = 100.0;
    applyLayeredLayout(g, options);

    std::unordered_map<NodeId, const Node*> byId;
    for (const auto& n : g.nodes()) byId[n.id] = &n;

    // Layer assignment: 1 -> L0, 2 -> L1, 3 and 4 -> L2.
    EXPECT_DOUBLE_EQ(byId[1]->x, 100.0);
    EXPECT_DOUBLE_EQ(byId[2]->x, 350.0);
    EXPECT_DOUBLE_EQ(byId[3]->x, 600.0);
    EXPECT_DOUBLE_EQ(byId[4]->x, 600.0);

    // Node 1 alone in its layer -> centered on originY.
    EXPECT_DOUBLE_EQ(byId[1]->y, 300.0);
    EXPECT_DOUBLE_EQ(byId[2]->y, 300.0);

    // Nodes 3 and 4 share a layer -> they must be at different Y around origin.
    EXPECT_NE(byId[3]->y, byId[4]->y);
    EXPECT_NEAR((byId[3]->y + byId[4]->y) * 0.5, options.originY, 1e-9);
}

TEST(LayeredLayoutTest, HandlesCyclesWithoutCrashing) {
    Graph g;
    g.addNode({1, "A", 0.0, 0.0});
    g.addNode({2, "B", 0.0, 0.0});
    g.addNode({3, "C", 0.0, 0.0});
    g.addEdge({1, 2});
    g.addEdge({2, 3});
    g.addEdge({3, 1}); // back edge forming a cycle

    applyLayeredLayout(g);

    std::set<std::pair<double, double>> positions;
    for (const auto& n : g.nodes()) {
        positions.emplace(n.x, n.y);
    }
    EXPECT_EQ(positions.size(), g.nodes().size());
}

TEST(LayeredLayoutTest, NodesInSameLayerAreNotCoincident) {
    Graph g;
    g.addNode({1, "root", 0.0, 0.0});
    for (NodeId i = 2; i <= 6; ++i) {
        g.addNode({i, "child", 0.0, 0.0});
        g.addEdge({1, i});
    }
    applyLayeredLayout(g);

    std::set<std::pair<double, double>> positions;
    for (const auto& n : g.nodes()) {
        positions.emplace(n.x, n.y);
    }
    EXPECT_EQ(positions.size(), g.nodes().size());
}

TEST(ForceDirectedLayoutTest, SpreadsCoincidentNodes) {
    Graph g = makeExampleGraph();
    ForceDirectedLayoutOptions options;
    options.iterations = 200;
    options.optimalDistance = 150.0;
    options.seed = 42;
    applyForceDirectedLayout(g, options);

    std::set<std::pair<double, double>> positions;
    for (const auto& n : g.nodes()) {
        positions.emplace(n.x, n.y);
    }
    EXPECT_EQ(positions.size(), g.nodes().size());

    // Adjacent nodes should end up closer than the graph diameter.
    const auto dist = [&](NodeId a, NodeId b) {
        const auto& na = g.nodes()[g.indexOf(a)];
        const auto& nb = g.nodes()[g.indexOf(b)];
        return std::hypot(na.x - nb.x, na.y - nb.y);
    };
    const double d12 = dist(1, 2);
    EXPECT_GT(d12, 1.0);
    EXPECT_LT(d12, 2000.0);
}

TEST(ForceDirectedLayoutTest, DeterministicWithSameSeed) {
    Graph a = makeExampleGraph();
    Graph b = makeExampleGraph();
    ForceDirectedLayoutOptions options;
    options.seed = 123;
    options.iterations = 50;
    applyForceDirectedLayout(a, options);
    applyForceDirectedLayout(b, options);

    ASSERT_EQ(a.nodes().size(), b.nodes().size());
    for (std::size_t i = 0; i < a.nodes().size(); ++i) {
        EXPECT_DOUBLE_EQ(a.nodes()[i].x, b.nodes()[i].x);
        EXPECT_DOUBLE_EQ(a.nodes()[i].y, b.nodes()[i].y);
    }
}

TEST(BoundingBoxTest, ComputesExtents) {
    Graph g;
    g.addNode({1, "", -10.0, 20.0});
    g.addNode({2, "", 30.0, 5.0});
    g.addNode({3, "", 0.0, -5.0});
    const auto box = computeBoundingBox(g);
    EXPECT_DOUBLE_EQ(box.minX, -10.0);
    EXPECT_DOUBLE_EQ(box.maxX, 30.0);
    EXPECT_DOUBLE_EQ(box.minY, -5.0);
    EXPECT_DOUBLE_EQ(box.maxY, 20.0);
}

TEST(SvgRendererTest, ProducesValidSvgDocument) {
    Graph g = makeExampleGraph();
    applyLayeredLayout(g);
    const std::string svg = renderGraphAsSvg(g);
    EXPECT_NE(svg.find("<svg"), std::string::npos);
    EXPECT_NE(svg.find("Event BeginPlay"), std::string::npos);
    EXPECT_NE(svg.find("</svg>"), std::string::npos);
}

TEST(LayeredLayoutTest, LongEdgeGetsWaypoints) {
    // 1 -> 4 short-cuts a chain 1 -> 2 -> 3 -> 4. The chain forces 4 onto
    // layer 3, so the direct edge 1 -> 4 spans 3 layers and should pick up
    // 2 dummy waypoints.
    Graph g;
    g.addNode({1, "a", 0.0, 0.0});
    g.addNode({2, "b", 0.0, 0.0});
    g.addNode({3, "c", 0.0, 0.0});
    g.addNode({4, "d", 0.0, 0.0});
    g.addEdge({1, 2});
    g.addEdge({2, 3});
    g.addEdge({3, 4});
    g.addEdge({1, 4}); // index 3 in graph.edges()

    const auto routing = applyLayeredLayoutWithRouting(g);

    ASSERT_EQ(routing.edgeWaypoints.size(), 4u);
    EXPECT_TRUE(routing.edgeWaypoints[0].empty());
    EXPECT_TRUE(routing.edgeWaypoints[1].empty());
    EXPECT_TRUE(routing.edgeWaypoints[2].empty());
    EXPECT_EQ(routing.edgeWaypoints[3].size(), 2u);
}

TEST(LayeredLayoutTest, DummyNodesPushUnrelatedNodesAside) {
    // The chain 1 -> 5 forces node 5 onto layer 4. An extra leaf "x" hanging
    // off node 1 must NOT land on the same y-coordinate as any of the dummy
    // nodes that route 1 -> 5, otherwise long edges would slice through it.
    Graph g;
    g.addNode({1, "src", 0.0, 0.0});
    g.addNode({2, "a", 0.0, 0.0});
    g.addNode({3, "b", 0.0, 0.0});
    g.addNode({4, "c", 0.0, 0.0});
    g.addNode({5, "dst", 0.0, 0.0});
    g.addNode({6, "leaf", 0.0, 0.0});
    g.addEdge({1, 2});
    g.addEdge({2, 3});
    g.addEdge({3, 4});
    g.addEdge({4, 5});
    g.addEdge({1, 5});  // long edge, gets dummies on layers 1..3
    g.addEdge({1, 6});  // short edge to a leaf

    const auto routing = applyLayeredLayoutWithRouting(g);

    const auto& leafNode = g.nodes()[g.indexOf(6)];
    const auto& longEdgeWaypoints = routing.edgeWaypoints[4];
    ASSERT_EQ(longEdgeWaypoints.size(), 3u);

    // Leaf sits on the same layer (x) as one of the dummies, but at a different
    // y so the dummy edge doesn't cross it.
    bool leafCollides = false;
    for (const auto& [wx, wy] : longEdgeWaypoints) {
        if (std::abs(wx - leafNode.x) < 1e-9 && std::abs(wy - leafNode.y) < 1e-9) {
            leafCollides = true;
            break;
        }
    }
    EXPECT_FALSE(leafCollides);
}
