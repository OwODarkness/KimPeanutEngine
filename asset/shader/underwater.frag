#version 450

layout(binding = 0) uniform sampler2D wave_state;
layout(std140, binding = 1) uniform WaterView {
    vec4 sim;
    vec4 motion;
    vec4 fluid;
    vec4 viewport;
    vec4 eye;
    mat4 inverse_vp;
    mat4 vp;
} water;
layout(binding = 2) uniform sampler2D scene_hdr;
layout(binding = 3) uniform sampler2D scene_depth;
layout(binding = 4) uniform sampler2D scene_albedo;
layout(binding = 5) uniform sampler2D scene_normal;
layout(location = 0) in vec2 frag_texcoord;
layout(location = 0) out vec4 out_color;

// Local pool coordinates. The entry pane spans x,y in [-1,1] at z=1.
const float level = .645;
// Representative visible bands, red through blue.
const vec3 water_ior = vec3(1.331,1.335,1.338);
const float ior = water_ior.g;
const vec3 extinction = vec3(.32,.193,.171);
const vec3 lamp = vec3(.025,1.36,.49);
const float tau = 6.2831853;

float sat(float x) { return clamp(x,0.,1.); }
float sq(float x) { return x*x; }
float phase() { return water.sim.x*tau/6.; }

vec2 gbuffer_uv(vec2 uv)
{
#if KP_GRAPHICS_API_VULKAN
    uv.y = 1.-uv.y;
#endif
    return uv;
}

vec3 world_at(vec2 uv)
{
    float z = textureLod(scene_depth,gbuffer_uv(uv),0.).r;
    vec4 p = water.inverse_vp*vec4(uv*2.-1.,z*2.-1.,1.);
    return p.xyz/max(p.w,1e-6);
}

vec2 project_point(vec3 p)
{
    vec4 clip = water.vp*vec4(p,1.);
    return clamp(.5+.5*clip.xy/max(clip.w,.001),vec2(.0001),vec2(.9999));
}

vec2 hash22(vec2 p)
{
    vec3 p3 = fract(p.xyx*vec3(.1031,.1030,.0973));
    p3 += dot(p3,p3.yzx+33.33);
    return fract((p3.xx+p3.yz)*p3.zy);
}

// Short ripples add subgrid slope detail to the transported surface.
vec3 ripple(vec2 p)
{
    vec3 a = vec3(dot(p,vec2(23.,15.)),dot(p,vec2(-29.,34.)),dot(p,vec2(63.,31.)))
             +phase()*vec3(-4.,6.,-8.);
    vec3 c = cos(a)*vec3(.0027,.0016,.00082);
    return vec3(dot(sin(a),vec3(.0027,.0016,.00082)),
                dot(c,vec3(23.,-29.,63.)),dot(c,vec3(15.,34.,31.)));
}

vec4 state_at(vec2 p)
{
    float edge = .5/water.sim.w;
    return textureLod(wave_state,clamp(p*.5+.5,vec2(edge),vec2(1.-edge)),0.);
}

float height_at(vec2 p)
{
    return level+.74*state_at(p).r+ripple(p).x;
}

vec2 slope(vec2 p)
{
    vec2 d = vec2(2./water.sim.w,0.);
    return .37*vec2(state_at(p+d.xy).r-state_at(p-d.xy).r,
                    state_at(p+d.yx).r-state_at(p-d.yx).r)/d.x + ripple(p).yz;
}

// A differential refracted ray bundle estimates the concentration of light.
// The footprint is measured on a plane at the receiver's depth.
vec2 light_footprint(vec2 p, float depth)
{
    vec2 s = slope(p);
    vec3 n = normalize(vec3(-s.x,1.,-s.y));
    vec3 d = refract(normalize(vec3(p.x-lamp.x,level-lamp.y,p.y-lamp.z)),n,1./ior);
    return p + d.xz*depth/max(-d.y,.15);
}

float focus(vec2 p, float depth)
{
    vec2 d = vec2(.013,0.);
    vec2 center = light_footprint(p,depth);
    vec2 du = light_footprint(p+d.xy,depth)-center;
    vec2 dv = light_footprint(p+d.yx,depth)-center;
    return min(3.,sq(d.x)/max(abs(du.x*dv.y-du.y*dv.x),.000025));
}

// A cellular approximation connects the highlights between footprint samples.
float filaments(vec2 q, float distance_to_surface, float width)
{
    float t = phase();
    q += .126*sin(q.yx*4.1 + vec2(t,-t))+.095*cos(q*5.6 + vec2(-2.*t,t));
    q += .038*sin(q.yx*9.7+q*3.7-t*3.);
    vec2 id = floor(q), f = fract(q);
    vec2 closest = vec2(5.);
    for(int j=-1;j<=1;++j)
        for(int i=-1;i<=1;++i)
        {
            vec2 cell = vec2(i,j);
            vec2 offset = .5+.35*sin(t+tau*hash22(cell+id));
            vec2 delta = cell+offset-f;
            float d = dot(delta,delta);
            closest = vec2(min(closest.x,d),min(closest.y,max(closest.x,d)));
        }
    float edge = sqrt(closest.y)-sqrt(closest.x);
    width += .014*min(distance_to_surface,1.6);
    float x = edge/width;
    return exp(-x*x)+.14*exp(-x*x*.049);
}

vec3 caustic(vec3 p, vec3 normal, float submerged)
{
    float d = abs(level-p.y);
    vec2 q = mix(lamp.xz,p.xz,.72/(.72+d*.67));
    vec4 state = state_at(q);
    vec2 grad = slope(q);
    vec2 beam = q+.17*state.gb+.098*grad;
    // A finite lamp still illuminates near-grazing receivers.
    float cosine = dot(normal,normalize(lamp-p));
    float incidence = mix(abs(cosine),sat(.5*(cosine+sqrt(cosine*cosine+.105))),submerged);
    float footprint = .024+.042*sq(1.-incidence)+.012*sat(length(grad)*2.);
    // Approximate the inverse light path for each band about the green ray.
    vec3 incident = normalize(vec3(q.x-lamp.x,level-lamp.y,q.y-lamp.z));
    vec3 n = normalize(vec3(-grad.x,1.,-grad.y));
    vec3 pattern;
    vec3 green = refract(incident,n,1./ior);
    for (int channel=0;channel<3;++channel)
    {
        vec3 ray = refract(incident,n,1./water_ior[channel]);
        vec2 spread = d*(green.xz/max(.15,-green.y)-ray.xz/max(.15,-ray.y));
        pattern[channel] = filaments((beam+spread)*11.6,d,footprint);
    }
    float sharp = focus(q,min(d,.92));
    float strength = mix(.08,1.,submerged)*smoothstep(.0,.59,incidence)*
                     smoothstep(.03,.45,d)*exp(-.61*d);
    return strength*(pattern*(.17+.78*sharp)+.053*sharp);
}

float scatter(vec3 entry, vec3 p)
{
    vec3 dir = p-entry;
    float shafts = 0.;
    for (int i=0;i<10;++i)
    {
        vec3 v = entry+dir*((float(i)+.5)*.1);
        vec2 q = mix(lamp.xz,v.xz,.72/(.72+max(0.,level-v.y)*.67));
        vec4 state = state_at(q);
        q += .14*state.gb;
        vec2 axis = q-lamp.xz;
        float value = sin(dot(axis,vec2(79.,17.))+15.*state.x)
                    + sin(dot(axis,vec2(157.,-9.))-2.*phase())
                    + .41*cos(dot(axis,vec2(214.,48.))+phase());
        value *= .35+.65*sq(cos(12.*axis.x+9.*state.x+phase()));
        shafts += pow(sat(.44+.28*value),4.) * exp(-12.*dot(axis,axis));
    }
    return .1*shafts*length(dir);
}

// Find the first interface along a segment bounded by the opaque depth.
bool interface_hit(vec3 a, vec3 b, bool wet, out vec3 hit)
{
    if (min(a.y,b.y) > level+.19 || max(a.y,b.y) < level-.19) return false;
    float lo = 0.;
    for (int i=1;i<=32;++i)
    {
        float hi = float(i)/32.;
        vec3 p = mix(a,b,hi);
        if ((p.y<height_at(p.xz)) != wet)
        {
            for(int j=0;j<6;++j)
            {
                float mid = .5*(lo+hi);
                p = mix(a,b,mid);
                if ((p.y<height_at(p.xz)) == wet) lo=mid;
                else hi=mid;
            }
            hit = mix(a,b,hi);
            return true;
        }
        lo = hi;
    }
    return false;
}

vec3 interface_light(vec3 p, vec3 dir, bool wet)
{
    vec2 grad = slope(p.xz);
    grad += .32*ripple(p.xz*2.67).yz+.18*ripple(p.zx*5.34).zy;
    vec3 n = normalize(vec3(-grad.x,1.,-grad.y));
    n = faceforward(n,dir,n);
    vec3 reflected = reflect(dir,n);
    vec3 transmitted = refract(dir,n,wet ? ior : 1./ior);
    float f = .0204+.9796*pow(sat(1.+dot(dir,n)),5.);
    if (dot(transmitted,transmitted)<.01) f=1.;
    vec2 uv = project_point(p+reflected*.48);
    vec3 reflection = textureLod(scene_hdr,uv,0.).rgb;
    vec3 through;
    for (int channel=0;channel<3;++channel)
    {
        float band = water_ior[channel];
        vec3 ray = refract(dir,n,wet ? band : 1./band);
        through[channel] = dot(ray,ray)<.01 ? reflection[channel] :
            textureLod(scene_hdr,project_point(p+ray*.55),0.)[channel];
    }
    vec3 c = mix(through,reflection,f);
    c = c/(.8+c);
    float highlight = pow(sat(dot(reflected,normalize(vec3(-.32,wet?-.44:.44,-1.)))),206.);
    float sky = smoothstep(-.75,.1,reflected.y);
    c = c*.25 + vec3(.078,.103,.097)*(.42+sky);
    c += .025*vec3(1.,.06,.03)*smoothstep(.15,.98,-p.x);
    c += .031*vec3(.05,.95,.06)*smoothstep(.15,.98,p.x);
    float glint = pow(sat(dot(reflected,normalize(vec3(.05,-.68,-1.)))),258.);
    c += vec3(2.8,3.1,3.3)*glint;
    c += vec3(1.6,1.65,1.58)*highlight;
    c += .35*state_at(p.xz).w;
    return c;
}

vec3 display_color(vec3 c)
{
    c = max(c,vec3(0));
    return clamp(c*(2.51*c+.03)/(c*(2.43*c+.59)+.14),0.,1.);
}

void main()
{
    vec2 uv = frag_texcoord;
    vec3 p = world_at(uv);
    vec3 eye = water.eye.xyz;
    vec3 dir = normalize(p-eye);
    if (water.eye.w<0.)
    {
        vec4 near_plane = water.inverse_vp*vec4(uv*2.-1.,-1.,1.);
        eye = near_plane.xyz/near_plane.w;
        dir = normalize(p-eye);
    }
    vec3 inv = 1./mix(vec3(1e-6),dir,greaterThan(abs(dir),vec3(1e-6)));
    vec3 a = (-vec3(1)-eye)*inv, b = (vec3(1)-eye)*inv;
    vec3 lo = min(a,b), hi = max(a,b);
    float begin = max(0.,max(lo.x,max(lo.y,lo.z)));
    float end = min(length(p-eye),min(hi.x,min(hi.y,hi.z)));
    vec3 base = textureLod(scene_hdr,uv,0.).rgb;
    if (begin>=end || any(greaterThan(abs(p),vec3(1.04))))
    {
        out_color=vec4(display_color(base),1.);
        return;
    }
    vec3 entry = eye+begin*dir;
    bool wet = entry.y<height_at(entry.xz);
    vec3 ray = dir;
    if (wet && begin>0. && lo.z>=max(lo.x,lo.y))
    {
        ray = refract(dir,vec3(0.,0.,-sign(dir.z)),1./ior);
        // Reproject a short refracted segment into the current depth buffer.
        // Fade the offset at silhouettes where a second layer is unavailable.
        vec2 candidate = project_point(entry+ray*(end-begin));
        vec3 q = world_at(candidate);
        float visibility = 1.-smoothstep(.08,.40,abs(q.z-p.z));
        uv = mix(uv,candidate,visibility*.68);
        p = world_at(uv);
        base = textureLod(scene_hdr,uv,0.).rgb;
    }
    vec3 hit;
    bool crossing = interface_hit(entry,p,wet,hit);
    vec2 guv = gbuffer_uv(uv);
    vec3 albedo = textureLod(scene_albedo,guv,0.).rgb;
    vec3 n = textureLod(scene_normal,guv,0.).xyz;
    n /= max(.0001,length(n));
    vec3 radiance;
    float path = 0.;
    vec3 scatter_start = entry, scatter_end = p;
    if (crossing)
    {
        radiance = interface_light(hit,ray,wet);
        if (wet) scatter_end = hit;
        else scatter_start = hit;
        path = distance(scatter_start,scatter_end);
    }
    else
    {
        float underwater = wet ? 1. : 0.;
        path = underwater*distance(entry,p);
        vec3 concentration = caustic(p,n,underwater);
        float top = smoothstep(-1.,.65,p.y);
        vec3 bleed = vec3(.28,.024,.02)*sat(-n.x)*sat(-p.x+.4)
                   + vec3(.02,.24,.038)*sat(n.x)*sat(p.x+.4);
        vec3 bounce = vec3(.087,.101,.145)*(.14+.96*top)+bleed;
        float key = .13+.115*top;
        if (n.y<-.85) key *= .53;
        radiance = key*base + albedo*(bounce+concentration*vec3(1.32,1.42,1.48));
        radiance *= .12+.88*smoothstep(-1.,-.72,p.y+.33*sat(n.y));
        radiance += (.12+.53*sat(n.y))*albedo*sat(-p.y)*.38;
    }
    if (path>0.)
    {
        vec3 transmit = exp(-extinction*path);
        vec3 ambient = vec3(.081,.15,.202);
        radiance = radiance*transmit+ambient*(1.-transmit);
        radiance += vec3(.19,.222,.245)*scatter(scatter_start,scatter_end);
    }
    // Indirect color leaking into the water is strongest near its boundaries.
    vec3 wall_fill = vec3(.068,.009,.004)*pow(sat(-p.x),3.)+
                     vec3(.004,.055,.009)*pow(sat(p.x),3.);
    radiance += wall_fill*(.42+.58*sat(p.y+.45))*sat(path+.45);
    float rim = exp(-abs(entry.y-height_at(entry.xz))*510.);
    out_color = vec4(display_color(radiance+rim*vec3(.07,.12,.125)),1.);
}
