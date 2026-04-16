#include "blueprint_autolayout/svg_renderer.hpp"

#include "blueprint_autolayout/layout.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace blueprint_autolayout {

namespace {

std::string escapeXml(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        switch (c) {
            case '<':  out += "&lt;"; break;
            case '>':  out += "&gt;"; break;
            case '&':  out += "&amp;"; break;
            case '"':  out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default:   out += c; break;
        }
    }
    return out;
}

void writeStraightEdge(std::ostringstream& out,
                       double fx, double fy, double tx, double ty) {
    const double midOffset = std::max(40.0, std::abs(tx - fx) * 0.4);
    out << "  <path d=\"M " << fx << ' ' << fy
        << " C " << (fx + midOffset) << ' ' << fy
        << ", " << (tx - midOffset) << ' ' << ty
        << ", " << tx << ' ' << ty << "\" "
        << "fill=\"none\" stroke=\"#4f5b73\" stroke-width=\"2\" "
        << "marker-end=\"url(#arrow)\"/>\n";
}

// Draw a polyline that respects waypoints. We still kink at every waypoint
// rather than fitting a single bezier through all of them - it stays
// schematic-looking, which is what blueprint editors usually do.
void writeRoutedEdge(std::ostringstream& out, double fx, double fy, double tx, double ty,
                     const std::vector<std::pair<double, double>>& waypoints,
                     double offsetX, double offsetY, double nodeWidth, double nodeHeight) {
    out << "  <path d=\"M " << fx << ' ' << fy;
    double prevX = fx;
    double prevY = fy;
    for (const auto& [wx, wy] : waypoints) {
        const double cx = wx + offsetX + nodeWidth * 0.5;
        const double cy = wy + offsetY + nodeHeight * 0.5;
        const double midX = (prevX + cx) * 0.5;
        out << " C " << midX << ' ' << prevY << ", " << midX << ' ' << cy
            << ", " << cx << ' ' << cy;
        prevX = cx;
        prevY = cy;
    }
    const double midX = (prevX + tx) * 0.5;
    out << " C " << midX << ' ' << prevY << ", " << midX << ' ' << ty
        << ", " << tx << ' ' << ty << "\" "
        << "fill=\"none\" stroke=\"#4f5b73\" stroke-width=\"2\" "
        << "marker-end=\"url(#arrow)\"/>\n";
}

std::string renderImpl(const Graph& graph, const LayeredLayoutResult* routing,
                       const SvgRenderOptions& options) {
    if (options.nodeWidth <= 0 || options.nodeHeight <= 0) {
        throw std::invalid_argument("Node width/height must be positive");
    }

    const auto box = computeBoundingBox(graph);
    const double canvasWidth =
        box.width() + options.nodeWidth + options.padding * 2.0 + options.canvasMargin;
    const double canvasHeight =
        box.height() + options.nodeHeight + options.padding * 2.0 + options.canvasMargin;
    const double offsetX = options.padding - box.minX;
    const double offsetY = options.padding - box.minY;

    std::ostringstream out;
    out << R"(<?xml version="1.0" encoding="UTF-8"?>)" << '\n';
    out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << canvasWidth
        << "\" height=\"" << canvasHeight << "\" viewBox=\"0 0 " << canvasWidth
        << ' ' << canvasHeight << "\">\n";
    out << "  <defs>\n"
        << "    <marker id=\"arrow\" viewBox=\"0 0 10 10\" refX=\"10\" refY=\"5\" "
           "markerUnits=\"strokeWidth\" markerWidth=\"6\" markerHeight=\"6\" orient=\"auto\">\n"
        << "      <path d=\"M 0 0 L 10 5 L 0 10 z\" fill=\"#4f5b73\"/>\n"
        << "    </marker>\n"
        << "  </defs>\n"
        << "  <rect x=\"0\" y=\"0\" width=\"" << canvasWidth << "\" height=\"" << canvasHeight
        << "\" fill=\"#1e1f26\"/>\n";

    const auto& edges = graph.edges();
    for (std::size_t ei = 0; ei < edges.size(); ++ei) {
        const auto fi = graph.tryIndexOf(edges[ei].from);
        const auto ti = graph.tryIndexOf(edges[ei].to);
        if (fi < 0 || ti < 0) continue;

        const auto& from = graph.nodes()[static_cast<std::size_t>(fi)];
        const auto& to = graph.nodes()[static_cast<std::size_t>(ti)];

        const double fx = from.x + offsetX + options.nodeWidth;
        const double fy = from.y + offsetY + options.nodeHeight * 0.5;
        const double tx = to.x + offsetX;
        const double ty = to.y + offsetY + options.nodeHeight * 0.5;

        const bool hasRoute = routing != nullptr
            && ei < routing->edgeWaypoints.size()
            && !routing->edgeWaypoints[ei].empty();

        if (hasRoute) {
            writeRoutedEdge(out, fx, fy, tx, ty, routing->edgeWaypoints[ei],
                            offsetX, offsetY, options.nodeWidth, options.nodeHeight);
        } else {
            writeStraightEdge(out, fx, fy, tx, ty);
        }
    }

    for (const auto& node : graph.nodes()) {
        const double nx = node.x + offsetX;
        const double ny = node.y + offsetY;
        out << "  <g>\n"
            << "    <rect x=\"" << nx << "\" y=\"" << ny << "\" width=\"" << options.nodeWidth
            << "\" height=\"" << options.nodeHeight << "\" rx=\"8\" ry=\"8\" "
            << "fill=\"#2f343f\" stroke=\"#8fb8ff\" stroke-width=\"2\"/>\n"
            << "    <text x=\"" << (nx + options.nodeWidth * 0.5) << "\" y=\""
            << (ny + options.nodeHeight * 0.5 + 5.0) << "\" text-anchor=\"middle\" "
            << "font-family=\"Segoe UI, Arial, sans-serif\" font-size=\"14\" fill=\"#e8ecf3\">"
            << escapeXml(node.name.empty() ? ("#" + std::to_string(node.id)) : node.name)
            << "</text>\n"
            << "  </g>\n";
    }

    out << "</svg>\n";
    return out.str();
}

}

std::string renderGraphAsSvg(const Graph& graph, const SvgRenderOptions& options) {
    return renderImpl(graph, nullptr, options);
}

std::string renderGraphAsSvg(const Graph& graph, const LayeredLayoutResult& routing,
                             const SvgRenderOptions& options) {
    return renderImpl(graph, &routing, options);
}

void saveGraphAsSvg(const Graph& graph, const std::string& path,
                    const SvgRenderOptions& options) {
    std::ofstream file(path);
    if (!file.is_open()) {
        throw std::runtime_error("Could not open SVG output file: " + path);
    }
    file << renderImpl(graph, nullptr, options);
}

void saveGraphAsSvg(const Graph& graph, const LayeredLayoutResult& routing,
                    const std::string& path, const SvgRenderOptions& options) {
    std::ofstream file(path);
    if (!file.is_open()) {
        throw std::runtime_error("Could not open SVG output file: " + path);
    }
    file << renderImpl(graph, &routing, options);
}

}
