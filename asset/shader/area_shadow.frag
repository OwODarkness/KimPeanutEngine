#version 460
#if KP_AREA_TRACE && KP_GRAPHICS_API_VULKAN
#extension GL_EXT_ray_query : require
layout(binding=9) uniform accelerationStructureEXT scene_tlas;
#endif
layout(binding=0) uniform sampler2D depth0;
layout(binding=1) uniform sampler2D normals;
#if !KP_AREA_TRACE
layout(binding=2) uniform sampler2D motion_texture;
layout(binding=3) uniform sampler2D identities;
layout(binding=4) uniform sampler2D raw_visibility;
layout(binding=5) uniform sampler2D previous_visibility;
layout(binding=6) uniform sampler2D previous_guide;
layout(binding=7) uniform sampler2D previous_identity;
layout(location=1) out vec4 guide_output;
layout(location=2) out vec4 identity_output;
#endif
layout(std140,binding=8) uniform AreaConstants
{
    mat4 inverse_projection, previous_inverse_projection, inverse_view, view, previous_view;
    vec4 extent, jitter, options, position_range, light_normal, light_u, light_v, sampling;
} area;
layout(location=0) out vec4 result;
bool inside(ivec2 p,ivec2 size){return all(greaterThanEqual(p,ivec2(0)))&&all(lessThan(p,size));}
bool finite3(vec3 v){return !any(isnan(v))&&!any(isinf(v));}
ivec2 native_pixel(ivec2 p)
{
#if !KP_GRAPHICS_API_VULKAN
    p.y=int(area.extent.y)-1-p.y;
#endif
    return p;
}
ivec2 image_pixel(ivec2 p){return ivec2(p.x,int(area.extent.w)-1-p.y);}
vec2 sign_nonzero(vec2 v){return vec2(v.x>=0?1:-1,v.y>=0?1:-1);}
vec2 encode_normal(vec3 n){n/=abs(n.x)+abs(n.y)+abs(n.z);return (n.z<0?(1-abs(n.yx))*sign_nonzero(n.xy):n.xy)*.5+.5;}
vec3 decode_normal(vec2 uv){vec2 f=uv*2-1;vec3 n=vec3(f,1-abs(f.x)-abs(f.y));if(n.z<0)n.xy=(1-abs(n.yx))*sign_nonzero(n.xy);return normalize(n);}
vec3 position_at(vec2 uv,float depth,mat4 projection)
{
    vec4 p=projection*vec4(uv.x*2-1,1-uv.y*2,0,1);vec3 v=p.xyz/p.w;
    if(area.options.w>.5)v.z=-depth;else v*=depth/max(-v.z,1e-8);
    return v;
}
bool receiver(ivec2 half_pixel,out ivec2 full,out vec3 position,out vec3 normal,out int selection)
{
    full=ivec2(0);position=normal=vec3(0);selection=0;float nearest=3.402823e38;
    if(!inside(half_pixel,ivec2(area.extent.zw)))return false;
    for(int y=0;y<2;++y)for(int x=0;x<2;++x)
    {
        ivec2 p=half_pixel*2+ivec2(x,y);if(!inside(p,ivec2(area.extent.xy)))continue;
        vec2 d=texelFetch(depth0,native_pixel(p),0).rg;
        if(d.x>0&&d.x<=d.y&&d.x<nearest){nearest=d.x;full=p;selection=y*2+x+1;}
    }
    if(selection==0)return false;
    normal=texelFetch(normals,native_pixel(full),0).xyz;
    if(!finite3(normal)||dot(normal,normal)<1e-8)return false;
    normal=normalize(normal);position=position_at((vec2(full)+.5)/area.extent.xy,nearest,area.inverse_projection);
    return finite3(position);
}
#if KP_AREA_TRACE
float visibility(vec3 world,vec3 normal,vec3 emitter)
{
#if KP_GRAPHICS_API_VULKAN
    vec3 delta=emitter-world;float distance=length(delta);if(distance<=.001)return 1;
    rayQueryEXT query;
    rayQueryInitializeEXT(query,scene_tlas,gl_RayFlagsTerminateOnFirstHitEXT|gl_RayFlagsOpaqueEXT,
        0xff,world+normal*.001,.001,delta/distance,distance-.001);
    while(rayQueryProceedEXT(query)){}
    return rayQueryGetIntersectionTypeEXT(query,true)==gl_RayQueryCommittedIntersectionNoneEXT?1:0;
#else
    return 1;
#endif
}
#endif
void main()
{
    result=vec4(0);
#if !KP_AREA_TRACE
    guide_output=identity_output=vec4(0);
#endif
    ivec2 pixel=ivec2(int(gl_FragCoord.x),int(area.extent.w)-1-int(gl_FragCoord.y));
    ivec2 full;vec3 position,normal;int selection;
    if(!receiver(pixel,full,position,normal,selection))return;
#if KP_AREA_TRACE
    vec3 world=(area.inverse_view*vec4(position,1)).xyz;
    uint seed=uint(pixel.x)*0x9e3779b9u^uint(pixel.y)*0x85ebca6bu;seed^=seed>>16;
    uint phase=(uint(area.options.z)+seed)%4u;float sum=0,weight=0;
    for(uint sample_index=0u;sample_index<uint(area.sampling.x);++sample_index)
    {
        uvec2 cell=area.sampling.y>.5 ? uvec2(sample_index%8u,sample_index/8u) :
            uvec2((sample_index%4u)*2u+phase%2u,(sample_index/4u)*2u+phase/2u);
        vec2 square=2*(vec2(cell)+.5)/8-1;
        vec3 emitter=area.position_range.xyz+square.x*area.light_u.xyz+square.y*area.light_v.xyz;
        vec3 delta=emitter-world;float d2=dot(delta,delta),distance=sqrt(d2);
        if(distance<=1e-4||distance>=area.position_range.w)continue;
        vec3 direction=delta/distance;
        float w=max(dot(normal,direction),0)*max(dot(area.light_normal.xyz,-direction),0)/max(d2,1e-8);
        if(w<=0)continue;sum+=visibility(world,normal,emitter)*w;weight+=w;
    }
    float value=weight>0?sum/weight:1;
    result=vec4(value,value*value,weight>0?1:0,float(selection));
#else
    vec4 identity=texelFetch(identities,native_pixel(full),0);
    guide_output=vec4(encode_normal(normal),-position.z,float(selection));identity_output=identity;
    float sum=0,second=0,total=0,minimum=1,maximum=0;
    vec3 view_normal=(area.view*vec4(normal,0)).xyz;
    for(int y=-2;y<=2;++y)for(int x=-2;x<=2;++x)
    {
        ivec2 other_full;vec3 p,n;int code;ivec2 at=pixel+ivec2(x,y);
        if(!receiver(at,other_full,p,n,code))continue;
        if(any(notEqual(identity,texelFetch(identities,native_pixel(other_full),0)))||dot(normal,n)<.95)continue;
        if(abs(p.z-position.z)>max(.02,-position.z*.005)||abs(dot(p-position,view_normal))>max(.02,-position.z*.005))continue;
        vec4 raw=texelFetch(raw_visibility,image_pixel(at),0);if(raw.a<.5)continue;
        float w=exp(-float(x*x+y*y)*.35);sum+=raw.r*w;second+=raw.g*w;total+=w;
        minimum=min(minimum,raw.r);maximum=max(maximum,raw.r);
    }
    if(total<=0)return;
    float value=sum/total,moment=second/total;result=vec4(value,moment,1,1);
    vec4 motion=texelFetch(motion_texture,native_pixel(full),0);float expected_depth=texelFetch(normals,native_pixel(full),0).w;
    if(area.options.x<.5||motion.w<.5||!finite3(motion.xyz)||expected_depth<=0)return;
    vec2 uv=(vec2(full)+.5)/area.extent.xy-area.jitter.xy+motion.xy+area.jitter.zw;
    if(any(lessThan(uv,vec2(0)))||any(greaterThanEqual(uv,vec2(1))))return;
    vec3 expected=position_at(uv,expected_depth,area.previous_inverse_projection);
    vec2 grid=uv*area.extent.xy*.5-.5;ivec2 base=ivec2(floor(grid));vec2 f=fract(grid);
    vec4 history=vec4(0);float weights=0;bool exact_sample=false;
    for(int y=0;y<2;++y)for(int x=0;x<2;++x)
    {
        if(exact_sample)continue;
        ivec2 at=base+ivec2(x,y);if(!inside(at,ivec2(area.extent.zw)))continue;
        ivec2 hp=image_pixel(at);vec4 guide=texelFetch(previous_guide,hp,0),h=texelFetch(previous_visibility,hp,0);
        if(h.a<.5||guide.z<=0||guide.w<.5||any(notEqual(identity,texelFetch(previous_identity,hp,0))))continue;
        vec3 previous_normal=decode_normal(guide.xy);
        if(abs(guide.z-expected_depth)>max(.02,expected_depth*.005)||dot(normal,previous_normal)<.9)continue;
        int code=int(guide.w+.5)-1;ivec2 prior_full=at*2+ivec2(code&1,code>>1);
        if(code<0||code>3||!inside(prior_full,ivec2(area.extent.xy)))continue;
        vec3 p=position_at((vec2(prior_full)+.5)/area.extent.xy,guide.z,area.previous_inverse_projection);
        if(abs(dot(p-expected,(area.previous_view*vec4(previous_normal,0)).xyz))>max(.03,expected_depth*.005))continue;
        // Keep stationary selected receivers on their own history sample.
        if(all(lessThan(abs(uv*area.extent.xy-(vec2(prior_full)+.5)),vec2(.001))))
        { history=h;weights=1;exact_sample=true;continue; }
        float w=(x==0?1-f.x:f.x)*(y==0?1-f.y:f.y);history+=h*w;weights+=w;
    }
    if(weights<=1e-6)return;history/=weights;
    float sigma=sqrt(max(0,moment-value*value)+max(0,history.g-history.r*history.r));
    float previous_value=clamp(history.r,max(0,minimum-max(.05,2*sigma)),min(1,maximum+max(.05,2*sigma)));
    float blend=min(area.options.y,history.b/(history.b+1))*clamp(weights,0,1)*exp(-length(motion.xy*area.extent.xy)/32);
    result=vec4(mix(value,previous_value,blend),mix(moment,history.g,blend),min(16,history.b+1),1);
#endif
}
