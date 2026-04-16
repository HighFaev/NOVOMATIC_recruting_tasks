// wxWidgets-based viewer for blueprint graphs. Reuses the same layout and I/O
// code that powers the CLI; this file only handles the UI.

#include "blueprint_autolayout/graph.hpp"
#include "blueprint_autolayout/json_io.hpp"
#include "blueprint_autolayout/layout.hpp"
#include "blueprint_autolayout/svg_renderer.hpp"

#include <wx/wx.h>
#include <wx/dcbuffer.h>
#include <wx/filename.h>
#include <wx/graphics.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

namespace ba = blueprint_autolayout;

namespace {

constexpr double kNodeWidth = 180.0;
constexpr double kNodeHeight = 56.0;

// Custom widget that draws the whole graph inside a wxPanel. We keep a
// non-owning pointer to the graph so a Refresh() is enough to repaint.
class GraphCanvas : public wxPanel {
public:
    explicit GraphCanvas(wxWindow* parent)
        : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                  wxFULL_REPAINT_ON_RESIZE) {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        Bind(wxEVT_PAINT, &GraphCanvas::onPaint, this);
        Bind(wxEVT_SIZE,  [this](wxSizeEvent& e) { Refresh(); e.Skip(); });
    }

    void setGraph(const ba::Graph* g) { graph_ = g; Refresh(); }

private:
    void onPaint(wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        dc.SetBackground(wxBrush(wxColour(30, 31, 38)));
        dc.Clear();
        if (!graph_ || graph_->nodes().empty()) return;

        std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
        if (!gc) return;
        gc->SetAntialiasMode(wxANTIALIAS_DEFAULT);

        double minX = 1e18, minY = 1e18, maxX = -1e18, maxY = -1e18;
        for (const auto& n : graph_->nodes()) {
            minX = std::min(minX, n.x);
            minY = std::min(minY, n.y);
            maxX = std::max(maxX, n.x + kNodeWidth);
            maxY = std::max(maxY, n.y + kNodeHeight);
        }
        const double gw = std::max(1.0, maxX - minX);
        const double gh = std::max(1.0, maxY - minY);
        const wxSize sz = GetClientSize();
        const double margin = 40.0;
        const double sx = (sz.GetWidth()  - 2 * margin) / gw;
        const double sy = (sz.GetHeight() - 2 * margin) / gh;
        const double scale = std::clamp(std::min(sx, sy), 0.05, 5.0);
        const double offX = (sz.GetWidth()  - gw * scale) * 0.5 - minX * scale;
        const double offY = (sz.GetHeight() - gh * scale) * 0.5 - minY * scale;
        gc->Translate(offX, offY);
        gc->Scale(scale, scale);

        const wxColour edgeColor(95, 110, 140);
        const wxColour nodeColor(47, 52, 63);
        const wxColour nodeStroke(143, 184, 255);
        const wxColour textColor(232, 236, 243);

        gc->SetPen(wxPen(edgeColor, 2));
        gc->SetBrush(wxBrush(edgeColor));
        for (const auto& e : graph_->edges()) {
            const auto fi = graph_->tryIndexOf(e.from);
            const auto ti = graph_->tryIndexOf(e.to);
            if (fi < 0 || ti < 0) continue;
            const auto& f = graph_->nodes()[static_cast<std::size_t>(fi)];
            const auto& t = graph_->nodes()[static_cast<std::size_t>(ti)];
            const double x1 = f.x + kNodeWidth;
            const double y1 = f.y + kNodeHeight * 0.5;
            const double x2 = t.x;
            const double y2 = t.y + kNodeHeight * 0.5;
            const double off = std::max(40.0, std::abs(x2 - x1) * 0.4);

            wxGraphicsPath path = gc->CreatePath();
            path.MoveToPoint(x1, y1);
            path.AddCurveToPoint(x1 + off, y1, x2 - off, y2, x2, y2);
            gc->StrokePath(path);

            const double dx = x2 - (x2 - off);
            const double dy = y2 - y2;
            const double len = std::hypot(dx, dy);
            if (len > 1e-3) {
                const double nx = dx / len, ny = dy / len;
                const double px = -ny,       py = nx;
                const double a = 10.0;
                wxGraphicsPath head = gc->CreatePath();
                head.MoveToPoint(x2, y2);
                head.AddLineToPoint(x2 - nx * a + px * a * 0.5,
                                    y2 - ny * a + py * a * 0.5);
                head.AddLineToPoint(x2 - nx * a - px * a * 0.5,
                                    y2 - ny * a - py * a * 0.5);
                head.CloseSubpath();
                gc->FillPath(head);
            }
        }

        gc->SetPen(wxPen(nodeStroke, 2));
        gc->SetBrush(wxBrush(nodeColor));
        wxFont font(wxFontInfo(10).Family(wxFONTFAMILY_SWISS));
        gc->SetFont(font, textColor);
        for (const auto& n : graph_->nodes()) {
            gc->DrawRectangle(n.x, n.y, kNodeWidth, kNodeHeight);
            wxString label = n.name.empty()
                ? wxString::Format("#%lld", static_cast<long long>(n.id))
                : wxString::FromUTF8(n.name.c_str());
            double tw = 0, th = 0, descent = 0, external = 0;
            gc->GetTextExtent(label, &tw, &th, &descent, &external);
            gc->DrawText(label,
                         n.x + (kNodeWidth  - tw) * 0.5,
                         n.y + (kNodeHeight - th) * 0.5);
        }
    }

    const ba::Graph* graph_{nullptr};
};

class MainFrame : public wxFrame {
public:
    MainFrame()
        : wxFrame(nullptr, wxID_ANY, "Blueprint Auto Layout",
                  wxDefaultPosition, wxSize(1100, 720)) {
        CreateStatusBar();
        SetStatusText("Open a blueprint JSON to begin.");

        // Text-only toolbar: no icons, just labels.
        auto* tb = CreateToolBar(wxTB_HORIZONTAL | wxTB_TEXT | wxTB_NOICONS);
        tb->AddTool(wxID_OPEN, "Open", wxNullBitmap);
        tb->AddTool(wxID_SAVE, "Save SVG", wxNullBitmap);
        tb->Realize();

        canvas_ = new GraphCanvas(this);

        Bind(wxEVT_TOOL, &MainFrame::onOpen, this, wxID_OPEN);
        Bind(wxEVT_TOOL, &MainFrame::onSave, this, wxID_SAVE);
    }

    void loadGraph(const wxString& path) {
        try {
            graph_ = ba::loadGraphFromFile(std::string(path.mb_str()));
            currentPath_ = path;
            // Blueprint JSON usually has no coordinates, so without a layout
            // every node would sit at (0, 0). Run the layout immediately so
            // the user sees something meaningful.
            if (!graph_.nodes().empty()) {
                ba::applyLayeredLayout(graph_);
            }
            canvas_->setGraph(&graph_);
            SetStatusText(wxString::Format(
                "Loaded: %s  (%zu nodes, %zu edges)",
                wxFileName(path).GetFullName(),
                graph_.nodes().size(), graph_.edges().size()));
        } catch (const std::exception& ex) {
            wxMessageBox(ex.what(), "Error", wxOK | wxICON_ERROR, this);
        }
    }

private:
    void onOpen(wxCommandEvent&) {
        wxFileDialog dlg(this, "Open blueprint JSON", "", "",
                         "JSON files (*.json)|*.json|All files (*.*)|*.*",
                         wxFD_OPEN | wxFD_FILE_MUST_EXIST);
        if (dlg.ShowModal() == wxID_OK) loadGraph(dlg.GetPath());
    }

    void onSave(wxCommandEvent&) {
        if (graph_.nodes().empty()) {
            wxMessageBox("Nothing to save yet.", "Save",
                         wxOK | wxICON_INFORMATION, this);
            return;
        }
        // Default the save dialog to <currentFile>.svg next to the JSON.
        wxString defaultName = "layout.svg";
        if (!currentPath_.IsEmpty()) {
            wxFileName fn(currentPath_);
            fn.SetExt("svg");
            defaultName = fn.GetFullName();
        }
        wxFileDialog dlg(this, "Save as SVG", "", defaultName,
                         "SVG files (*.svg)|*.svg",
                         wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
        if (dlg.ShowModal() != wxID_OK) return;
        try {
            ba::saveGraphAsSvg(graph_, std::string(dlg.GetPath().mb_str()));
            SetStatusText("Saved SVG: " + dlg.GetPath());
        } catch (const std::exception& ex) {
            wxMessageBox(ex.what(), "Error", wxOK | wxICON_ERROR, this);
        }
    }

    GraphCanvas* canvas_{nullptr};
    ba::Graph graph_;
    wxString currentPath_;
};

class App : public wxApp {
public:
    bool OnInit() override {
        if (!wxApp::OnInit()) return false;
        auto* frame = new MainFrame();
        frame->Show();
        if (argc > 1) frame->loadGraph(argv[1]);
        return true;
    }
};

}

wxIMPLEMENT_APP(App);
