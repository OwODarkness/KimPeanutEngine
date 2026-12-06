#ifndef KPENGINE_RUNTIME_RENDER_GEOMETRY_DIAGNOSTIC_VIEW_H
#define KPENGINE_RUNTIME_RENDER_GEOMETRY_DIAGNOSTIC_VIEW_H

#include <cstdint>

namespace kpengine::render
{
    enum class GeometryDiagnosticView : uint8_t
    {
        Lit = 0,
        Clusters = 1,
        Triangles = 2,
        Lod = 3,
    };

    struct GeometryDiagnosticInfo
    {
        GeometryDiagnosticView requested = GeometryDiagnosticView::Lit;
        bool triangles_available = false;
        GeometryDiagnosticView effective = GeometryDiagnosticView::Lit;
        bool clusters_available = false;
    };
}

#endif
