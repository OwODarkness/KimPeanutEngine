#version 450

#if KP_PROBE_PASS == 0
layout(binding=0) uniform sampler2D depth0;
layout(binding=1) uniform sampler2D surface_normal;
layout(binding=2) uniform sampler2D surface_identity;
layout(location=1) out vec4 out_identity;
layout(std140,binding=3) uniform ProbeConstants
#elif KP_PROBE_PASS == 1
layout(binding=0) uniform sampler2D atlas;
layout(std140,binding=1) uniform ProbeConstants
#elif KP_PROBE_PASS == 2
layout(binding=0) uniform sampler2D atlas;
layout(binding=1) uniform sampler2D ray_work;
layout(binding=2) uniform sampler2D anchors;
layout(std140,binding=3) uniform ProbeConstants
#elif KP_PROBE_PASS == 3
layout(binding=0) uniform sampler2D surface_normal;
layout(binding=1) uniform sampler2D surface_identity;
layout(binding=2) uniform sampler2D surface_albedo;
layout(binding=3) uniform sampler2D surface_material;
layout(binding=4) uniform sampler2D depth0;
layout(binding=5) uniform sampler2D diffuse_fallback;
layout(binding=6) uniform sampler2D anchors;
layout(binding=7) uniform sampler2D anchor_identity;
layout(binding=8) uniform sampler2D coefficients;
layout(location=1) out vec4 out_metadata;
layout(location=2) out vec4 out_unknown;
#if KP_WORLD_GI
layout(binding=9) uniform sampler2D world_irradiance;
layout(std140,binding=10) uniform ProbeConstants
#else
layout(std140,binding=9) uniform ProbeConstants
#endif
#else
layout(binding=0) uniform sampler2D gathered;
layout(std140,binding=1) uniform ProbeConstants
#endif
{
    mat4 projection, inverse_projection, view;
    vec4 extent, trace_settings, depth_levels, policy, filter_settings;
    vec4 probe_extent, output_extent;
    vec4 directions[256];
    vec4 normalization[3];
} gi;
layout(location=0) out vec4 output_value;
const float PI = 3.14159265358979323846;
ivec2 top_pixel() { return ivec2(int(gl_FragCoord.x), int(gi.output_extent.y)-1-int(gl_FragCoord.y)); }
ivec2 image_pixel(ivec2 top, ivec2 size) { return ivec2(top.x,size.y-1-top.y); }
ivec2 geometry_pixel(ivec2 top)
{
#if !KP_GRAPHICS_API_VULKAN
    top.y=int(gi.extent.y)-1-top.y;
#endif
    return top;
}
bool finite3(vec3 v) { return !any(isnan(v)) && !any(isinf(v)); }
bool interval_valid(vec2 d) { return !any(isnan(d)) && !any(isinf(d)) && d.x>=0 && d.y>0 && d.x<=d.y; }
vec3 oct_decode(vec2 e)
{
    vec3 n=vec3(e,1-abs(e.x)-abs(e.y));
    if(n.z<0) n.xy=(1-abs(n.yx))*mix(vec2(-1),vec2(1),greaterThanEqual(n.xy,vec2(0)));
    return normalize(n);
}
vec2 oct_encode(vec3 n)
{
    n/=abs(n.x)+abs(n.y)+abs(n.z);
    return n.z>=0 ? n.xy : (1-abs(n.yx))*mix(vec2(-1),vec2(1),greaterThanEqual(n.xy,vec2(0)));
}
vec3 position_at(ivec2 top,float depth)
{
    vec2 uv=(vec2(top)+.5)/gi.extent.xy;
    vec4 p=gi.inverse_projection*vec4(uv.x*2-1,1-uv.y*2,0,1);
    vec3 v=p.xyz/p.w;
    if(gi.policy.z>.5) v.z=-depth; else v*=depth/max(-v.z,1e-8);
    return v;
}
float sh(int k,vec3 n)
{
    if(k==0)return .2820947918;
    if(k==1)return .4886025119*n.y;
    if(k==2)return .4886025119*n.z;
    if(k==3)return .4886025119*n.x;
    if(k==4)return 1.0925484306*n.x*n.y;
    if(k==5)return 1.0925484306*n.y*n.z;
    if(k==6)return .3153915653*(3*n.z*n.z-1);
    if(k==7)return 1.0925484306*n.x*n.z;
    return .5462742153*(n.x*n.x-n.y*n.y);
}
vec3 probe_local(vec3 n,ivec2 tile)
{
    uint v=uint(tile.x)*0x9e3779b9u ^ uint(tile.y)*0x85ebca6bu;
    v^=v>>16;v*=0x7feb352du;v^=v>>15;
    float angle=-2*PI*float(v&65535u)/65536;
    return vec3(mat2(cos(angle),sin(angle),-sin(angle),cos(angle))*n.xy,n.z);
}
float cosine_band(int k) { return k==0 ? PI : k<4 ? 2*PI/3 : PI/4; }
ivec2 wrap_oct(ivec2 p)
{
    int size=int(gi.probe_extent.w);
    if(p.x<0) {p.x=-p.x-1;p.y=size-1-p.y;} else if(p.x>=size) {p.x=2*size-1-p.x;p.y=size-1-p.y;}
    if(p.y<0) {p.y=-p.y-1;p.x=size-1-p.x;} else if(p.y>=size) {p.y=2*size-1-p.y;p.x=size-1-p.x;}
    return p;
}

void main()
{
    output_value=vec4(0);
    ivec2 pixel=top_pixel();
#if KP_PROBE_PASS == 0
    out_identity=vec4(0);
    if(gi.output_extent.w<.5)return;
    ivec2 origin=pixel*16, selected=ivec2(0); float closest=3.402823e38; bool found=false;
    // Fixed real-pixel candidates avoid anchors interpolated through silhouette edges.
    for(int y=2;y<16;y+=4)for(int x=2;x<16;x+=4)
    {
        ivec2 top=min(origin+ivec2(x,y),ivec2(gi.extent.xy)-1);
        vec2 d=texelFetch(depth0,geometry_pixel(top),0).rg;
        vec3 n=texelFetch(surface_normal,geometry_pixel(top),0).xyz;
        if(interval_valid(d)&&finite3(n)&&dot(n,n)>1e-8&&d.x<closest) {selected=top;closest=d.x;found=true;}
    }
    if(!found)return;
    vec3 n=normalize(texelFetch(surface_normal,geometry_pixel(selected),0).xyz);
    ivec2 local=selected-origin;
    output_value=vec4(float(local.y*16+local.x+1),closest,oct_encode(n));
    out_identity=texelFetch(surface_identity,geometry_pixel(selected),0);
#elif KP_PROBE_PASS == 1
    int size=int(gi.probe_extent.w);
    ivec2 tile=pixel/size, local=pixel%size; float total=0;
    for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x)
    {
        float w=float((x==0?2:1)*(y==0?2:1));
        output_value+=w*texelFetch(atlas,image_pixel(tile*size+wrap_oct(local+ivec2(x,y)),ivec2(gi.probe_extent.xy)*size),0);total+=w;
    }
    output_value/=total;
#elif KP_PROBE_PASS == 2
    ivec2 tile=pixel/ivec2(4,3), local=pixel%ivec2(4,3); int k=local.y*4+local.x;
    vec4 anchor=texelFetch(anchors,image_pixel(tile,ivec2(gi.probe_extent.xy)),0);
    if(anchor.r<.5||k>9)return;
    vec3 normal=probe_local(oct_decode(anchor.ba),tile); float total=0;
    int size=int(gi.probe_extent.w);
    for(int i=0;i<size*size;++i)
    {
        ivec2 at=image_pixel(tile*size+ivec2(i%size,i/size),ivec2(gi.probe_extent.xy)*size);
        if(k<9) output_value+=texelFetch(atlas,at,0)*(gi.directions[i].w*sh(k,gi.directions[i].xyz));
        else
        {
            int outcome=int(texelFetch(ray_work,at,0).g+.5);
            float w=gi.directions[i].w*max(0,dot(normal,gi.directions[i].xyz)); total+=w;
            if(outcome>1) {int group=outcome==2?0:(outcome==3||outcome==8)?1:(outcome==4||outcome==6)?2:3;output_value[group]+=w;}
        }
    }
    if(k==9) output_value/=max(total,1e-6);
#elif KP_PROBE_PASS == 3
    out_metadata=out_unknown=vec4(0);
    if(gi.output_extent.w<.5)return;
    ivec2 receiver=pixel*2; int selection=-1; float depth=3.402823e38;
    for(int y=0;y<2;++y)for(int x=0;x<2;++x)
    {
        ivec2 top=pixel*2+ivec2(x,y);if(any(greaterThanEqual(top,ivec2(gi.extent.xy))))continue;
        vec2 d=texelFetch(depth0,geometry_pixel(top),0).rg;
        if(interval_valid(d)&&d.x<depth) {receiver=top;selection=y*2+x;depth=d.x;}
    }
    if(selection<0)return;
    ivec2 native=geometry_pixel(receiver);
    vec3 normal=texelFetch(surface_normal,native,0).xyz;
    if(!finite3(normal)||dot(normal,normal)<1e-8)return;
    normal=normalize(normal);vec3 view_normal=normalize((gi.view*vec4(normal,0)).xyz);
    vec3 position=position_at(receiver,depth);vec4 identity=texelFetch(surface_identity,native,0);
    vec2 grid=(vec2(receiver)+.5)/16-.5;ivec2 base=ivec2(floor(grid));vec2 fraction=fract(grid);
    vec3 sum=vec3(0);float weight_sum=0,coverage_sum=0;vec4 unknown_sum=vec4(0);
    for(int y=0;y<2;++y)for(int x=0;x<2;++x)
    {
        ivec2 tile=base+ivec2(x,y);if(any(lessThan(tile,ivec2(0)))||any(greaterThanEqual(tile,ivec2(gi.probe_extent.xy))))continue;
        ivec2 anchor_pixel=image_pixel(tile,ivec2(gi.probe_extent.xy));vec4 a=texelFetch(anchors,anchor_pixel,0);
        int code=int(a.r+.5)-1;if(code<0||any(notEqual(identity,texelFetch(anchor_identity,anchor_pixel,0))))continue;
        vec3 anchor_normal=oct_decode(a.ba);if(dot(normal,anchor_normal)<.95)continue;
        vec3 delta=position_at(tile*16+ivec2(code%16,code/16),a.g)-position;
        if(abs(dot(delta,view_normal))>min(.1,max(.02,depth*.002))||length(delta)>min(1.0,max(.05,depth*.04)))continue;
        vec3 local_normal=probe_local(normal,tile);vec4 integrated=vec4(0);float kernel=0;
        for(int k=0;k<9;++k)
        {
            float factor=sh(k,local_normal)*cosine_band(k);
            integrated+=texelFetch(coefficients,image_pixel(tile*ivec2(4,3)+ivec2(k%4,k/4),ivec2(gi.probe_extent.xy)*ivec2(4,3)),0)*factor;
            kernel+=gi.normalization[k/4][k%4]*factor;
        }
        if(kernel<1e-5)continue;
        float w=(x==0?1-fraction.x:fraction.x)*(y==0?1-fraction.y:fraction.y);
        float reconstructed_coverage=integrated.a/kernel;
        float coverage=clamp(reconstructed_coverage,0,1);
        // Bound known energy and coverage together when the SH mask overshoots.
        float energy_scale=reconstructed_coverage>0 ? coverage/reconstructed_coverage : 0;
        sum+=max(vec3(0),integrated.rgb*(PI/kernel))*energy_scale*w;
        coverage_sum+=coverage*w;weight_sum+=w;
        unknown_sum+=texelFetch(coefficients,image_pixel(tile*ivec2(4,3)+ivec2(1,2),ivec2(gi.probe_extent.xy)*ivec2(4,3)),0)*w;
    }
    if(weight_sum<1e-5)return;
    float coverage=coverage_sum/weight_sum;if(coverage<.05)return;
    vec3 albedo=max(texelFetch(surface_albedo,native,0).rgb,vec3(0));float metal=clamp(texelFetch(surface_material,native,0).r,0,1);
    vec3 rho=(1-mix(vec3(.04),albedo,metal))*(1-metal)*albedo;
    vec3 fallback=max(texelFetch(diffuse_fallback,image_pixel(receiver,ivec2(gi.extent.xy)),0).rgb,vec3(0));
    vec3 fallback_e=PI*vec3(rho.r>1e-5?fallback.r/rho.r:0,rho.g>1e-5?fallback.g/rho.g:0,rho.b>1e-5?fallback.b/rho.b:0);
#if KP_WORLD_GI
    vec4 world=texelFetch(world_irradiance,image_pixel(pixel,ivec2(gi.extent.zw)),0);
    fallback_e=mix(fallback_e,max(world.rgb,vec3(0)),clamp(world.a,0,1));
#endif
    vec3 irradiance=sum/weight_sum+(1-coverage)*fallback_e;
    if(!finite3(irradiance))return;
    output_value=vec4(min(irradiance,vec3(65504)),1);
    out_metadata=vec4(float(selection+1),coverage,0,9);
    float unknown_total=dot(unknown_sum,vec4(1));
    out_unknown=unknown_total>1e-6?unknown_sum*((1-coverage)/unknown_total):vec4(0,0,1-coverage,0);
#else
    output_value=vec4(texelFetch(gathered,image_pixel(pixel,ivec2(gi.extent.zw)),0).a>.5?1:0,0,0,0);
#endif
}
