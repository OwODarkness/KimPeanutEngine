#version 450
layout(binding=0) uniform sampler2D input0;
layout(binding=1) uniform sampler2D input1;
layout(binding=2) uniform sampler2D input2;
layout(binding=3) uniform sampler2D input3;
layout(std140,binding=4) uniform WorldConstants
{
    mat4 inverse_projection,inverse_view;
    vec4 extent,origin_spacing,policy;
    uvec4 update,age;
} gi;
layout(std430,binding=5) readonly buffer ProbeMetadata { uvec4 records[]; };
layout(location=0) out vec4 result;
const float PI=3.141592653589793;
vec3 direction_at(uint ray)
{
    float z=1-2*(float(ray)+.5)/float(gi.update.z);
    float angle=2*PI*fract(float(ray)*.61803398875+float(gi.update.w%1024u)*.41421356237);
    return vec3(sqrt(max(0,1-z*z))*cos(angle),sqrt(max(0,1-z*z))*sin(angle),z);
}
vec3 oct_decode(vec2 uv)
{
    vec3 n=vec3(uv,1-abs(uv.x)-abs(uv.y));
    if(n.z<0)n.xy=(1-abs(n.yx))*mix(vec2(-1),vec2(1),greaterThanEqual(n.xy,vec2(0)));
    return normalize(n);
}
vec2 oct_encode(vec3 n)
{
    n/=abs(n.x)+abs(n.y)+abs(n.z);
    return n.z>=0?n.xy:(1-abs(n.yx))*mix(vec2(-1),vec2(1),greaterThanEqual(n.xy,vec2(0)));
}
ivec2 border_source(ivec2 p,int tile)
{
    bool x=p.x==0||p.x==tile-1,y=p.y==0||p.y==tile-1;
    if(x&&y)return ivec2(p.x==0?tile-2:1,p.y==0?tile-2:1);
    if(x)return ivec2(p.x==0?1:tile-2,tile-1-p.y);
    if(y)return ivec2(tile-1-p.x,p.y==0?1:tile-2);
    return p;
}
vec2 atlas_uv(uint probe,vec3 direction,int tile)
{
    vec2 base=vec2(probe%128u,probe/128u)*tile;
    return (base+1+(oct_encode(direction)*.5+.5)*float(tile-2))/vec2(128*tile,96*tile);
}
void main()
{
    result=vec4(0);
    ivec2 pixel=ivec2(gl_FragCoord.xy);
#if KP_WORLD_PASS < 2
    const int tile=KP_WORLD_PASS==0?8:16;
    ivec2 cell=pixel/tile;
    uint probe=uint(cell.y*128+cell.x);
    uvec4 record=records[probe];
    if(record.y==0xffffffffu)
    {
        if(record.x!=0u)result=texelFetch(input1,pixel,0);
        return;
    }
    ivec2 local=border_source(pixel%tile,tile);
    vec3 direction=oct_decode((vec2(local)-1+.5)/float(tile-2)*2-1);
    vec3 energy=vec3(0);vec2 moments=vec2(0);float weights=0,backfaces=0;
    for(uint ray=0u;ray<128u;++ray)
    {
        if(ray>=gi.update.z)break;
        vec4 sample_value=texelFetch(input0,ivec2(ray,record.y),0);
        float cosine=max(0,dot(direction,direction_at(ray)));
        backfaces+=sample_value.a<0?1:0;
#if KP_WORLD_PASS == 0
        energy+=max(sample_value.rgb,vec3(0))*cosine;weights+=cosine;
#else
        float w=pow(cosine,50),distance=clamp(abs(sample_value.a),0,gi.policy.x);
        moments+=vec2(distance,distance*distance)*w;weights+=w;
#endif
    }
    float history=record.z==0u?0:gi.policy.y;
#if KP_WORLD_PASS == 0
    result=vec4(min(energy*(PI/max(weights,1e-8)),vec3(65504)),backfaces/float(gi.update.z)>.25?0:1);
    if(history>0&&result.a>.5)
    {
        vec4 previous=texelFetch(input1,pixel,0);
        if(previous.a>.5)result.rgb=mix(result.rgb,previous.rgb,history);
    }
#else
    moments/=max(weights,1e-8);
    result=vec4(moments,0,0);
    if(history>0)result.rg=mix(result.rg,texelFetch(input1,pixel,0).rg,history);
#endif
#else
    ivec2 half_pixel=ivec2(pixel.x,int(gi.extent.w)-1-pixel.y),receiver=half_pixel*2;
    float depth=3.402823e38;
    for(int y=0;y<2;++y)for(int x=0;x<2;++x)
    {
        ivec2 p=half_pixel*2+ivec2(x,y);
        if(any(greaterThanEqual(p,ivec2(gi.extent.xy))))continue;
        vec2 d=texelFetch(input3,p,0).rg;
        if(d.x>=0&&d.y>0&&d.x<=d.y&&d.x<depth){depth=d.x;receiver=p;}
    }
    if(depth==3.402823e38)return;
    vec3 normal=texelFetch(input0,receiver,0).xyz;
    if(any(isnan(normal))||any(isinf(normal))||dot(normal,normal)<1e-8)return;
    normal=normalize(normal);
    vec2 uv=(vec2(receiver)+.5)/gi.extent.xy;
    vec4 p=gi.inverse_projection*vec4(uv.x*2-1,1-uv.y*2,0,1);
    vec3 view=p.xyz/p.w;
    if(gi.age.z!=0u)view.z=-depth;else view*=depth/max(-view.z,1e-8);
    vec3 world=(gi.inverse_view*vec4(view,1)).xyz;
    vec3 view_direction=normalize((gi.inverse_view*vec4(0,0,0,1)).xyz-world);
    vec3 point=world+normal*gi.policy.z+view_direction*gi.policy.w;
    vec3 grid=(point-gi.origin_spacing.xyz)/gi.origin_spacing.w;
    vec3 maximum=vec3(31,11,31);
    if(any(lessThan(grid,vec3(0)))||any(greaterThan(grid,maximum)))return;
    ivec3 base=min(ivec3(floor(grid)),ivec3(30,10,30));vec3 f=clamp(grid-vec3(base),0,1);
    vec3 energy=vec3(0);float total=0;
    for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x)
    {
        ivec3 q=base+ivec3(x,y,z);uint index=uint(q.x+32*q.y+384*q.z);
        uvec4 record=records[index];
        uint updated=record.y!=0xffffffffu?gi.update.w:record.x;
        if(updated==0u||gi.update.w-updated>gi.age.x)continue;
        vec3 center=gi.origin_spacing.xyz+vec3(q)*gi.origin_spacing.w;
        vec3 delta=point-center;float distance=length(delta);
        vec3 direction=distance>1e-6?delta/distance:normal;
        vec4 irradiance=texture(input1,atlas_uv(index,normal,8));
        if(irradiance.a<.99)continue;
        vec2 moments=texture(input2,atlas_uv(index,direction,16)).rg;
        float variance=max(0,moments.y-moments.x*moments.x),d=max(0,distance-moments.x);
        float visibility=d==0?1:variance/(variance+d*d+1e-6);
        visibility=visibility*visibility*visibility;
        vec3 axis=mix(1-f,f,vec3(x,y,z));
        vec3 to_probe=center-world;
        vec3 facing_direction=length(to_probe)>1e-6?normalize(to_probe):normal;
        float facing=pow(max(.05,(dot(normal,facing_direction)+.5)/1.5),2);
        float w=axis.x*axis.y*axis.z*visibility*facing*(1-float(gi.update.w-updated)/float(gi.age.x));
        energy+=irradiance.rgb*w;total+=w;
    }
    if(total<1e-6)return;
    float fade=clamp(min(min(min(grid.x,maximum.x-grid.x),min(grid.y,maximum.y-grid.y)),min(grid.z,maximum.z-grid.z)),0,1);
    result=vec4(energy/total,fade*clamp(total*4,0,1));
#endif
}
