#version 450

layout(binding=0) uniform sampler2D raw_irradiance;
layout(binding=1) uniform sampler2D raw_metadata;
layout(binding=2) uniform sampler2D surface_normal;
layout(binding=3) uniform sampler2D surface_motion;
layout(binding=4) uniform sampler2D surface_identity;
layout(binding=5) uniform sampler2D depth0;
layout(binding=6) uniform sampler2D history_irradiance;
layout(binding=7) uniform sampler2D history_moments;
layout(binding=8) uniform sampler2D history_guide;
layout(binding=9) uniform sampler2D history_identity;
layout(std140,binding=10) uniform TemporalConstants
{
    mat4 inverse_projection, previous_inverse_projection, view, previous_view;
    vec4 extent, jitter, options, policy;
} gi;
layout(location=0) out vec4 out_irradiance;
layout(location=1) out vec4 out_moments;
layout(location=2) out vec4 out_guide;
layout(location=3) out vec4 out_identity;

bool finite3(vec3 v) { return !any(isnan(v)) && !any(isinf(v)); }
bool inside(ivec2 p, ivec2 size) { return all(greaterThanEqual(p,ivec2(0))) && all(lessThan(p,size)); }
ivec2 geometry_pixel(ivec2 top)
{
#if !KP_GRAPHICS_API_VULKAN
    top.y=int(gi.extent.y)-1-top.y;
#endif
    return top;
}
ivec2 radiance_pixel(ivec2 top) { return ivec2(top.x,int(gi.extent.w)-1-top.y); }
vec2 sign_nonzero(vec2 v) { return vec2(v.x>=0?1:-1,v.y>=0?1:-1); }
vec2 encode_normal(vec3 n)
{
    n/=abs(n.x)+abs(n.y)+abs(n.z);
    return (n.z<0?(1.0-abs(n.yx))*sign_nonzero(n.xy):n.xy)*.5+.5;
}
vec3 decode_normal(vec2 e)
{
    vec2 f=e*2.0-1.0; vec3 n=vec3(f,1.0-abs(f.x)-abs(f.y));
    if(n.z<0) n.xy=(1.0-abs(n.yx))*sign_nonzero(n.xy);
    return normalize(n);
}
vec3 position_at(vec2 uv,float depth,mat4 inverse_projection)
{
    vec4 p=inverse_projection*vec4(uv.x*2-1,1-uv.y*2,0,1);
    vec3 v=p.xyz/p.w;
    if(gi.policy.x>.5)v.z=-depth;
    else v*=depth/max(-v.z,1e-8);
    return v;
}
float log_luminance(vec3 value) { return log(1.0+dot(max(value,vec3(0)),vec3(.2126,.7152,.0722))); }

bool receiver(ivec2 half_pixel,out ivec2 full,out vec3 position,out vec3 normal,out vec4 identity)
{
    full=ivec2(0);position=normal=vec3(0);identity=vec4(0);
    if(!inside(half_pixel,ivec2(gi.extent.zw)))return false;
    int selection=int(texelFetch(raw_metadata,radiance_pixel(half_pixel),0).r+.5)-1;
    if(selection<0||selection>3)return false;
    full=half_pixel*2+ivec2(selection&1,selection>>1);
    if(!inside(full,ivec2(gi.extent.xy)))return false;
    ivec2 native=geometry_pixel(full);
    vec2 depth=texelFetch(depth0,native,0).rg;
    vec3 n=texelFetch(surface_normal,native,0).xyz;
    if(depth.x<=0||depth.x>depth.y||!finite3(n)||dot(n,n)<1e-8)return false;
    normal=normalize(n);identity=texelFetch(surface_identity,native,0);
    position=position_at((vec2(full)+.5)/gi.extent.xy,depth.x,gi.inverse_projection);
    return finite3(position);
}

void main()
{
    out_irradiance=out_moments=out_guide=out_identity=vec4(0);
    ivec2 half_pixel=ivec2(int(gl_FragCoord.x),int(gi.extent.w)-1-int(gl_FragCoord.y));
    ivec2 full;vec3 position,normal;vec4 identity;
    if(!receiver(half_pixel,full,position,normal,identity))return;
    ivec2 pixel=radiance_pixel(half_pixel),native=geometry_pixel(full);
    vec4 current=texelFetch(raw_irradiance,pixel,0);
    if(!finite3(current.rgb))current=vec4(0);
    float selection=texelFetch(raw_metadata,pixel,0).r;
    out_guide=vec4(encode_normal(normal),-position.z,selection);
    out_identity=identity;out_irradiance=current;
    if(current.a<=0)return;
    float luminance=log_luminance(current.rgb);
    out_moments=vec4(luminance,luminance*luminance,1,0);
    vec4 motion=texelFetch(surface_motion,native,0);
    float expected_depth=texelFetch(surface_normal,native,0).w;
    if(gi.options.x<.5||motion.w<.5||!finite3(motion.xyz)||expected_depth<=0)return;

    // Motion removed jitter once; history guides live on the previous jittered grid.
    vec2 previous_uv=(vec2(full)+.5)/gi.extent.xy-gi.jitter.xy+motion.xy+gi.jitter.zw;
    if(any(lessThan(previous_uv,vec2(0)))||any(greaterThanEqual(previous_uv,vec2(1))))return;
    vec3 expected_position=position_at(previous_uv,expected_depth,gi.previous_inverse_projection);
    vec2 previous_grid=previous_uv*gi.extent.xy*.5-.5;
    ivec2 base=ivec2(floor(previous_grid));vec2 fraction=fract(previous_grid);
    vec3 prior=vec3(0);vec4 moments=vec4(0);float valid_weight=0;bool exact_sample=false;
    for(int y=0;y<2;++y)for(int x=0;x<2;++x)
    {
        if(exact_sample)continue;
        ivec2 tap=base+ivec2(x,y);
        if(!inside(tap,ivec2(gi.extent.zw)))continue;
        ivec2 hp=radiance_pixel(tap);
        vec4 guide=texelFetch(history_guide,hp,0),value=texelFetch(history_irradiance,hp,0);
        if(value.a<=0||guide.z<=0||guide.w<.5||!finite3(value.rgb))continue;
        if(any(notEqual(identity,texelFetch(history_identity,hp,0)))||!any(greaterThan(identity,vec4(0))))continue;
        vec3 previous_normal=decode_normal(guide.xy);
        float depth_tolerance=max(.02,expected_depth*.005);
        if(abs(guide.z-expected_depth)>depth_tolerance||dot(normal,previous_normal)<.9)continue;
        int chosen=int(guide.w+.5)-1;
        ivec2 prior_full=tap*2+ivec2(chosen&1,chosen>>1);
        if(chosen<0||chosen>3||!inside(prior_full,ivec2(gi.extent.xy)))continue;
        vec3 prior_position=position_at((vec2(prior_full)+.5)/gi.extent.xy,guide.z,gi.previous_inverse_projection);
        vec3 previous_view_normal=(gi.previous_view*vec4(previous_normal,0)).xyz;
        if(abs(dot(prior_position-expected_position,previous_view_normal))>max(.03,expected_depth*.005))continue;
        // Selected receivers do not lie at nominal half-cell centers.
        if(all(lessThan(abs(previous_uv*gi.extent.xy-(vec2(prior_full)+.5)),vec2(.001))))
        {
            prior=value.rgb;moments=texelFetch(history_moments,hp,0);valid_weight=1;exact_sample=true;
            continue;
        }
        float weight=(x==0?1-fraction.x:fraction.x)*(y==0?1-fraction.y:fraction.y);
        valid_weight+=weight;prior+=value.rgb*weight;moments+=texelFetch(history_moments,hp,0)*weight;
    }
    if(valid_weight<1e-5)return;
    prior/=valid_weight;moments/=valid_weight;

    vec3 minimum=current.rgb,maximum=current.rgb;
    float mean=0,second=0,count=0;
    vec3 view_normal=(gi.view*vec4(normal,0)).xyz;
    int neighborhood_stride=gi.policy.y>.5 && int(texelFetch(raw_metadata,pixel,0).a+.5)==9 ? 4 : 1;
    for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x)
    {
        ivec2 neighbor=half_pixel+ivec2(x,y)*neighborhood_stride,other_full;
        vec3 other_position,other_normal;vec4 other_identity;
        if(!receiver(neighbor,other_full,other_position,other_normal,other_identity)||any(notEqual(identity,other_identity)))continue;
        if(dot(normal,other_normal)<.9||abs(other_position.z-position.z)>max(.02,-position.z*.03)*float(neighborhood_stride)||
            abs(dot(other_position-position,view_normal))>max(.03,-position.z*.015))continue;
        vec4 value=texelFetch(raw_irradiance,radiance_pixel(neighbor),0);
        if(value.a<=0||!finite3(value.rgb))continue;
        minimum=min(minimum,value.rgb);maximum=max(maximum,value.rgb);
        float l=log_luminance(value.rgb);mean+=l;second+=l*l;count+=1;
    }
    mean/=max(count,1);second/=max(count,1);
    float temporal_variance=max(moments.y-moments.x*moments.x,0);
    float sigma=sqrt(max(second-mean*mean,0)+temporal_variance);
    float prior_luminance=log_luminance(prior);
    float clipped=clamp(prior_luminance,min(mean-3*sigma,luminance),max(mean+3*sigma,luminance));
    float scale=(exp(clipped)-1)/max(exp(prior_luminance)-1,1e-5);
    vec3 margin=max((maximum-minimum)*.1,vec3(max(exp(mean+2*sigma)-exp(mean),.001)));
    prior=clamp(prior*scale,max(vec3(0),minimum-margin),maximum+margin);
    float coverage=clamp(texelFetch(raw_metadata,pixel,0).g,0,1);
    // Revisions reset real lighting changes; random bright samples are not changes.
    float weight=min(gi.options.y,moments.z/(moments.z+1))*clamp(valid_weight,0,1)*(.9+.1*coverage)*
        exp(-length(motion.xy*gi.extent.xy)/32);
    out_irradiance=vec4(clamp(mix(current.rgb,prior,weight),vec3(0),vec3(65504)),current.a);
    out_moments=vec4(mix(vec2(luminance,luminance*luminance),moments.xy,weight),min(moments.z+1,gi.options.z),weight);
}
