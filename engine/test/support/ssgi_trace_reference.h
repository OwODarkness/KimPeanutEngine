#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>
#include "render/gi/hierarchical_depth.h"

namespace kpengine::test
{
    struct SsgiReferenceRay
    {
        std::array<double, 2> start{}, end{};
        double start_depth = .5, end_depth = 10;
        bool perspective = true;
        double Depth(double s) const
        { return perspective ? 1.0 / ((1-s)/start_depth+s/end_depth) : (1-s)*start_depth+s*end_depth; }
        double Crossing(double depth) const
        { return perspective ? (1/depth-1/start_depth)/(1/end_depth-1/start_depth) : (depth-start_depth)/(end_depth-start_depth); }
    };

    struct SsgiReferenceGrid
    {
        uint32_t width = 0, height = 0;
        std::vector<float> depths;
        std::vector<bool> front_facing;
    };

    struct SsgiReferenceHit
    {
        int pixel = -1;
        double parameter = std::numeric_limits<double>::infinity();
        uint32_t inspected = 0;
    };

    inline bool SsgiCellRange(const SsgiReferenceRay &ray, uint32_t x, uint32_t y, uint32_t size,
                             uint32_t width, uint32_t height, double &enter, double &exit)
    {
        enter = 0; exit = 1;
        for (uint32_t axis = 0; axis < 2; ++axis)
        {
            const double delta = ray.end[axis] - ray.start[axis];
            const double dimension = axis ? height : width;
            const double minimum = double(axis ? y : x) * size / dimension;
            const double maximum = std::min(double((axis ? y : x) + 1) * size, dimension) / dimension;
            if (std::abs(delta) < 1e-12)
            { if (ray.start[axis] < minimum || ray.start[axis] >= maximum) return false; continue; }
            double a = (minimum-ray.start[axis])/delta, b = (maximum-ray.start[axis])/delta;
            if (a>b) std::swap(a,b);
            enter = std::max(enter,a); exit = std::min(exit,b);
        }
        return enter <= exit && exit >= 0 && enter <= 1;
    }

    inline double SsgiPixelIntersection(const SsgiReferenceRay &ray, float depth, double enter, double exit)
    {
        if (!std::isfinite(depth) || depth <= 0) return std::numeric_limits<double>::infinity();
        const double thickness = std::min(.1,std::max(.02,.002*double(depth)));
        const double a=ray.Depth(enter), b=ray.Depth(exit);
        if (std::max(a,b)<depth || std::min(a,b)>depth+thickness) return std::numeric_limits<double>::infinity();
        if (a >= depth && a <= depth+thickness) return enter;
        const double crossing=ray.Crossing(a<depth ? depth : depth+thickness);
        return crossing>=enter-1e-9 && crossing<=exit+1e-9 ? crossing : std::numeric_limits<double>::infinity();
    }

    // Enumerating all pixel slabs is independent of a marching cursor and skips.
    inline SsgiReferenceHit SsgiBruteReference(const SsgiReferenceGrid &grid, const SsgiReferenceRay &ray)
    {
        SsgiReferenceHit hit;
        for(uint32_t y=0;y<grid.height;++y) for(uint32_t x=0;x<grid.width;++x)
        {
            const auto pixel=y*grid.width+x; double enter,exit;
            if(!grid.front_facing[pixel] || !SsgiCellRange(ray,x,y,1,grid.width,grid.height,enter,exit)) continue;
            ++hit.inspected;
            const auto s=SsgiPixelIntersection(ray,grid.depths[pixel],enter,exit);
            if(s<hit.parameter) { hit.parameter=s; hit.pixel=static_cast<int>(pixel); }
        }
        return hit;
    }

    inline SsgiReferenceHit SsgiHierarchyReference(const SsgiReferenceGrid &grid, const SsgiReferenceRay &ray)
    {
        std::vector<std::vector<render::DepthInterval>> levels(1);
        for(float depth:grid.depths) levels[0].push_back(render::HierarchicalDepth::Surface(depth));
        uint32_t width=grid.width,height=grid.height;
        while(width>1||height>1)
        { levels.push_back(render::HierarchicalDepth::Reduce(levels.back(),width,height));width=(width+1)/2;height=(height+1)/2; }
        SsgiReferenceHit hit;
        const auto visit=[&](auto &&self,uint32_t level,uint32_t x,uint32_t y)->void {
            const auto w=render::HierarchicalDepth::Dimension(grid.width,level),h=render::HierarchicalDepth::Dimension(grid.height,level);
            if(x>=w||y>=h) return;
            double enter,exit;
            if(!SsgiCellRange(ray,x,y,1u<<level,grid.width,grid.height,enter,exit)||enter>hit.parameter) return;
            ++hit.inspected;
            const auto interval=levels[level][y*w+x];
            if(!interval.Valid()) return;
            const double thickness=std::min(.1,std::max(.02,.002*double(interval.maximum)));
            if(std::max(ray.Depth(enter),ray.Depth(exit))<interval.minimum || std::min(ray.Depth(enter),ray.Depth(exit))>interval.maximum+thickness) return;
            if(level) { for(uint32_t dy=0;dy<2;++dy)for(uint32_t dx=0;dx<2;++dx)self(self,level-1,x*2+dx,y*2+dy); return; }
            const auto pixel=y*grid.width+x;
            if(!grid.front_facing[pixel]) return;
            const auto s=SsgiPixelIntersection(ray,grid.depths[pixel],enter,exit);
            if(s<hit.parameter) {hit.parameter=s;hit.pixel=static_cast<int>(pixel);}
        };
        visit(visit,static_cast<uint32_t>(levels.size()-1),0,0);
        return hit;
    }
}
