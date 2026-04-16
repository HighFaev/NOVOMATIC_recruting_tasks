#include "blueprint_autolayout/json_io.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <sstream>
#include <stdexcept>

namespace blueprint_autolayout {

namespace {

using Json = nlohmann::json;

double readCoord(const Json& value, const char* field, NodeId id) {
    if (!value.contains(field)) {
        return 0.0;
    }
    const auto& coord = value.at(field);
    if (coord.is_number()) {
        return coord.get<double>();
    }
    std::ostringstream oss;
    oss << "Node id=" << id << ": field '" << field << "' must be a number";
    throw std::runtime_error(oss.str());
}

}

Graph parseGraphFromJson(const std::string& jsonText) {
    Json root;
    try {
        root = Json::parse(jsonText);
    } catch (const Json::parse_error& ex) {
        throw std::runtime_error(std::string("Invalid JSON: ") + ex.what());
    }

    if (!root.is_object()) {
        throw std::runtime_error("Blueprint JSON root must be an object");
    }
    if (!root.contains("nodes") || !root["nodes"].is_array()) {
        throw std::runtime_error("Blueprint JSON must contain a 'nodes' array");
    }
    if (!root.contains("edges") || !root["edges"].is_array()) {
        throw std::runtime_error("Blueprint JSON must contain an 'edges' array");
    }

    Graph graph;

    for (const auto& jnode : root["nodes"]) {
        if (!jnode.is_object()) {
            throw std::runtime_error("Each node must be an object");
        }
        if (!jnode.contains("id") || !jnode["id"].is_number_integer()) {
            throw std::runtime_error("Each node must have an integer 'id'");
        }

        Node n;
        n.id = jnode["id"].get<NodeId>();
        n.name = jnode.value("name", std::string{});
        n.x = readCoord(jnode, "x", n.id);
        n.y = readCoord(jnode, "y", n.id);
        graph.addNode(std::move(n));
    }

    for (const auto& jedge : root["edges"]) {
        if (!jedge.is_object()) {
            throw std::runtime_error("Each edge must be an object");
        }
        if (!jedge.contains("from") || !jedge["from"].is_number_integer()) {
            throw std::runtime_error("Each edge must have an integer 'from'");
        }
        if (!jedge.contains("to") || !jedge["to"].is_number_integer()) {
            throw std::runtime_error("Each edge must have an integer 'to'");
        }

        Edge e;
        e.from = jedge["from"].get<NodeId>();
        e.to = jedge["to"].get<NodeId>();
        graph.addEdge(e);
    }

    return graph;
}

std::string serializeGraphToJson(const Graph& graph, int indent) {
    Json root;
    root["nodes"] = Json::array();
    for (const auto& n : graph.nodes()) {
        Json jnode;
        jnode["id"] = n.id;
        if (!n.name.empty()) {
            jnode["name"] = n.name;
        }
        jnode["x"] = n.x;
        jnode["y"] = n.y;
        root["nodes"].push_back(std::move(jnode));
    }

    root["edges"] = Json::array();
    for (const auto& e : graph.edges()) {
        Json jedge;
        jedge["from"] = e.from;
        jedge["to"] = e.to;
        root["edges"].push_back(std::move(jedge));
    }

    return root.dump(indent);
}

Graph loadGraphFromFile(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        throw std::runtime_error("Could not open input file: " + path);
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    return parseGraphFromJson(ss.str());
}

void saveGraphToFile(const Graph& graph, const std::string& path, int indent) {
    std::ofstream file(path);
    if (!file.is_open()) {
        throw std::runtime_error("Could not open output file for writing: " + path);
    }
    file << serializeGraphToJson(graph, indent);
}

}
