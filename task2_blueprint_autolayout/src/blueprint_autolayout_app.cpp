#include "blueprint_autolayout/graph.hpp"
#include "blueprint_autolayout/json_io.hpp"
#include "blueprint_autolayout/layout.hpp"
#include "blueprint_autolayout/svg_renderer.hpp"

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>

namespace {

using blueprint_autolayout::Graph;

void printUsage(const char* argv0) {
    std::cerr <<
        "Usage:\n"
        "  " << argv0 << " [options] <input.json>\n"
        "\n"
        "Options:\n"
        "  --algorithm <layered|force>   Layout algorithm to use (default: layered)\n"
        "  --output    <file.json>       Write resulting JSON to this path (default: stdout)\n"
        "  --svg       <file.svg>        Also render an SVG visualisation\n"
        "  --layer-spacing <px>          Horizontal spacing between layers (layered, default 250)\n"
        "  --node-spacing  <px>          Vertical spacing between nodes (layered, default 100)\n"
        "  --seed <number>               Seed for force-directed algorithm (default 1)\n"
        "  --iterations <n>              Force-directed iteration count (default 300)\n"
        "  --quiet                       Suppress progress messages\n"
        "  -h, --help                    Print this message\n";
}

struct Args {
    std::string input;
    std::string output;
    std::string svgPath;
    std::string algorithm = "layered";
    double layerSpacing = 250.0;
    double nodeSpacing = 100.0;
    std::uint32_t seed = 1u;
    int iterations = 300;
    bool quiet = false;
};

bool parseArgs(int argc, char** argv, Args& out) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&](const char* name) -> const char* {
            if (i + 1 >= argc) {
                std::cerr << "Missing value for " << name << "\n";
                return nullptr;
            }
            return argv[++i];
        };

        if (a == "-h" || a == "--help") {
            return false;
        } else if (a == "--algorithm") {
            const char* v = next("--algorithm");
            if (!v) return false;
            out.algorithm = v;
        } else if (a == "--output") {
            const char* v = next("--output");
            if (!v) return false;
            out.output = v;
        } else if (a == "--svg") {
            const char* v = next("--svg");
            if (!v) return false;
            out.svgPath = v;
        } else if (a == "--layer-spacing") {
            const char* v = next("--layer-spacing");
            if (!v) return false;
            out.layerSpacing = std::stod(v);
        } else if (a == "--node-spacing") {
            const char* v = next("--node-spacing");
            if (!v) return false;
            out.nodeSpacing = std::stod(v);
        } else if (a == "--seed") {
            const char* v = next("--seed");
            if (!v) return false;
            out.seed = static_cast<std::uint32_t>(std::stoul(v));
        } else if (a == "--iterations") {
            const char* v = next("--iterations");
            if (!v) return false;
            out.iterations = std::stoi(v);
        } else if (a == "--quiet") {
            out.quiet = true;
        } else if (!a.empty() && a[0] == '-') {
            std::cerr << "Unknown option: " << a << "\n";
            return false;
        } else {
            if (!out.input.empty()) {
                std::cerr << "Multiple positional arguments; only one input file is expected.\n";
                return false;
            }
            out.input = a;
        }
    }
    return !out.input.empty();
}

}

int main(int argc, char** argv) {
    Args args;
    if (!parseArgs(argc, argv, args)) {
        printUsage(argv[0]);
        return EXIT_FAILURE;
    }

    try {
        auto& log = std::cerr;
        const auto note = [&](const std::string& msg) {
            if (!args.quiet) log << "[autolayout] " << msg << '\n';
        };
        const auto fmtMs = [](auto duration) {
            std::ostringstream os;
            os << std::fixed << std::setprecision(2)
               << std::chrono::duration<double, std::milli>(duration).count() << " ms";
            return os.str();
        };

        const auto t0 = std::chrono::steady_clock::now();
        Graph graph = blueprint_autolayout::loadGraphFromFile(args.input);
        const auto tLoaded = std::chrono::steady_clock::now();
        note("loaded \"" + args.input + "\": "
             + std::to_string(graph.nodes().size()) + " nodes, "
             + std::to_string(graph.edges().size()) + " edges (in "
             + fmtMs(tLoaded - t0) + ")");

        std::optional<blueprint_autolayout::LayeredLayoutResult> routing;

        const auto tLayoutStart = std::chrono::steady_clock::now();
        if (args.algorithm == "layered") {
            blueprint_autolayout::LayeredLayoutOptions options;
            options.layerSpacing = args.layerSpacing;
            options.nodeSpacing = args.nodeSpacing;
            note("running 'layered' (layer-spacing=" + std::to_string(args.layerSpacing)
                 + ", node-spacing=" + std::to_string(args.nodeSpacing) + ")");
            routing = blueprint_autolayout::applyLayeredLayoutWithRouting(graph, options);
        } else if (args.algorithm == "force") {
            blueprint_autolayout::ForceDirectedLayoutOptions options;
            options.seed = args.seed;
            options.iterations = args.iterations;
            note("running 'force' (seed=" + std::to_string(args.seed)
                 + ", iterations=" + std::to_string(args.iterations) + ")");
            blueprint_autolayout::applyForceDirectedLayout(graph, options);
        } else {
            std::cerr << "Unknown algorithm: " << args.algorithm << "\n";
            printUsage(argv[0]);
            return EXIT_FAILURE;
        }
        const auto tLayoutDone = std::chrono::steady_clock::now();

        const auto bbox = blueprint_autolayout::computeBoundingBox(graph);
        std::ostringstream bboxLog;
        bboxLog << std::fixed << std::setprecision(1)
                << "layout done in " << fmtMs(tLayoutDone - tLayoutStart)
                << "; bbox = (" << bbox.minX << ", " << bbox.minY
                << ") .. (" << bbox.maxX << ", " << bbox.maxY
                << "), size " << bbox.width() << " x " << bbox.height();
        note(bboxLog.str());

        if (routing) {
            std::size_t routed = 0;
            for (const auto& wp : routing->edgeWaypoints) {
                if (!wp.empty()) ++routed;
            }
            note("edges with intermediate waypoints (long edges with dummy nodes): "
                 + std::to_string(routed) + " of "
                 + std::to_string(routing->edgeWaypoints.size()));
        }

        const std::string json = blueprint_autolayout::serializeGraphToJson(graph);
        if (args.output.empty()) {
            std::cout << json << "\n";
        } else {
            blueprint_autolayout::saveGraphToFile(graph, args.output);
            note("wrote JSON layout to " + args.output);
        }

        if (!args.svgPath.empty()) {
            const auto tSvgStart = std::chrono::steady_clock::now();
            if (routing) {
                blueprint_autolayout::saveGraphAsSvg(graph, *routing, args.svgPath);
            } else {
                blueprint_autolayout::saveGraphAsSvg(graph, args.svgPath);
            }
            const auto tSvgDone = std::chrono::steady_clock::now();
            std::uintmax_t bytes = 0;
            try { bytes = std::filesystem::file_size(args.svgPath); } catch (...) {}
            note("wrote SVG to " + args.svgPath + " ("
                 + std::to_string(bytes) + " bytes, "
                 + std::to_string(graph.nodes().size()) + " nodes / "
                 + std::to_string(graph.edges().size()) + " edges) in "
                 + fmtMs(tSvgDone - tSvgStart));
        }
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << "\n";
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
