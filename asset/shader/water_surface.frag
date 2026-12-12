#version 450

layout(binding = 0) uniform sampler2D wave_state;
layout(std140, binding = 1) uniform Tank {
    vec4 sim;
    vec4 motion;
    vec4 fluid;
    vec4 viewport;
    vec4 view_eye;
} tank;
layout(location = 0) in vec2 frag_texcoord;
layout(location = 0) out vec4 out_color;

const vec3 low = vec3(-1.0, -0.8, -1.0);
const vec3 high = vec3(1.0, 1.06, 1.0);
const vec3 sun = vec3(-0.51084, 0.79819, 0.31928);
const float far_t = 100.0;

float sq(float x) { return x*x; }
float sat(float x) { return clamp(x, 0.0, 1.0); }

float hash(vec2 p)
{
    vec3 q = fract(p.xyx * vec3(.1031, .1030, .0973));
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f*f*(3.0-2.0*f);
    return mix(mix(hash(i), hash(i+vec2(1,0)), f.x),
               mix(hash(i+vec2(0,1)), hash(i+vec2(1,1)), f.x), f.y);
}

vec2 interval(vec3 origin, vec3 ray, vec3 a, vec3 b)
{
    vec3 inv = 1.0 / mix(vec3(.000001), ray, greaterThan(abs(ray), vec3(.000001)));
    vec3 t0 = (a-origin)*inv, t1 = (b-origin)*inv;
    vec3 near_hit = min(t0,t1), far_hit = max(t0,t1);
    return vec2(max(max(near_hit.x,near_hit.y),near_hit.z),
                min(min(far_hit.x,far_hit.y),far_hit.z));
}

vec3 wall_normal(vec3 p)
{
    vec3 edge = min(abs(p-low),abs(p-high));
    if (edge.x < edge.y && edge.x < edge.z) return vec3(sign(p.x),0,0);
    if (edge.z < edge.y) return vec3(0,0,sign(p.z));
    return vec3(0,sign(p.y),0);
}

// Distance to the second closest pane gives a consistent glass seam on all 12 edges.
float seam(vec3 p)
{
    vec3 v = min(abs(p-low),abs(p-high));
    return min(max(v.x,v.y),max(v.z,min(v.x,v.y)));
}

vec3 studio(vec3 d)
{
    vec3 c = mix(vec3(.13,.18,.34), vec3(.41,.48,.62), smoothstep(-.45,.42,d.y));
    c += .065 * noise(d.xy*22.0 + d.z*4.0);
    c += .11 * noise(d.xy*9.4 - d.z*6.0);
    vec2 uv = d.xy / max(abs(d.z),.1);
    vec2 window = abs(uv - vec2(-.54,.6));
    float softbox = (1.0-smoothstep(.29,.36,window.x)) * (1.0-smoothstep(.6,.67,window.y));
    c += softbox * vec3(2.4,2.6,2.7) * smoothstep(.35,.8,d.z);
    vec2 strip = abs(uv-vec2(.38,.52));
    c += vec3(4.2,4.5,5.1)*smoothstep(.55,.85,-d.z)
        * (1.-smoothstep(.32,.38,strip.x))*(1.-smoothstep(.038,.081,strip.y));
    c += vec3(6.5,5.9,4.7) * pow(max(0.0,dot(d,sun)),110.0);
    c += vec3(1.2,1.3,1.6) * exp(-sq((d.y-.22)*19.0))*smoothstep(.28,.83,abs(d.x));
    return c;
}

vec3 oak(vec2 p)
{
    vec2 q = vec2(p.x-.14*p.y,p.y+.14*p.x);
    float plank = floor(q.x*1.22);
    q.x += .021*noise(q*vec2(7.,1.15))+.016*sin(q.y*3.+plank);
    float fiber = noise(q*vec2(233.,4.))*.44 + noise(q*vec2(74.,1.7))*.56;
    float rings = sin(q.x*105.0+6.0*noise(q*vec2(9.0,.85)));
    vec3 c = mix(vec3(.57,.30,.115),vec3(.98,.71,.39), .33+.49*fiber+.085*rings);
    c *= .91+.11*hash(vec2(plank,77.0));
    // Soft shadow of the water volume on the table.
    vec2 delta = abs(p-vec2(.30,-.18))-vec2(1.12,1.055);
    float shadow = 1.0-smoothstep(-.025,.043,max(delta.x,delta.y));
    return c * mix(vec3(1.19,1.23,1.22), vec3(.34,.41,.56),shadow);
}

vec3 environment(vec3 p, vec3 ray)
{
    if (ray.y < -.001)
    {
        float t = (-.85-p.y)/ray.y;
        vec3 hit = p+t*ray;
        if (t>0.0 && hit.z > -3.65 && hit.z < 3.2) return oak(hit.xz);
    }
    return studio(ray);
}

float unite(float a, float b, float width)
{
    float h = max(width-abs(a-b),0.0);
    return min(a,b)-.25*h*h/width;
}

float ellipsoid(vec3 p, vec3 r)
{
    float d = length(p / r);
    return d*(d-1.0)/max(length(p/(r*r)), .00001);
}

// Local-space ceramic sculpture. The body follows the same collider as the pressure field.
float rabbit(vec3 p)
{
    float d = ellipsoid(p,vec3(.438,.268,.284));
    d = unite(d,ellipsoid(p-vec3(.19,.023,-.018),vec3(.276,.295,.28)),.105);
    d = unite(d,ellipsoid(p-vec3(-.22,.108,.056),vec3(.195,.21,.208)),.078);
    vec3 h = p-vec3(-.324,.235,.122);
    d = unite(d,ellipsoid(h,vec3(.184,.192,.174)),.074);
    d = unite(d,ellipsoid(h-vec3(-.112,-.036,.095),vec3(.113,.094,.104)),.048);
    if (p.y > .19)
    {
        vec3 a = h-vec3(.116,.278,.047);
        a.xy = mat2(.812,.584,-.584,.812)*a.xy;
        float ear = ellipsoid(a,vec3(.066,.255,.061));
        ear = max(ear,-ellipsoid(a-vec3(-.017,.018,.066),vec3(.049,.202,.030)));
        vec3 b = h-vec3(-.009,.267,-.092);
        b.yz = mat2(.96,.28,-.28,.96)*b.yz;
        d = unite(d,min(ear,ellipsoid(b,vec3(.055,.217,.068))),.034);
    }
    if (p.y < .14)
    {
        vec3 paw = vec3(p.x+.30,p.y+.108,abs(p.z-.058)-.145);
        d = unite(d,ellipsoid(paw,vec3(.172,.103,.078)),.045);
        vec3 leg = vec3(p.x-.157,p.y+.103,abs(p.z)-.19);
        d = unite(d,ellipsoid(leg,vec3(.206,.146,.106)),.052);
    }
    return unite(d,length(p-vec3(.458,.112,-.032))-.101,.04);
}

float hit_rabbit(vec3 origin, vec3 dir, float limit)
{
    vec3 ro = origin-tank.motion.xyz;
    vec2 span = interval(ro,dir,vec3(-.58,-.32,-.34),vec3(.58,.79,.38));
    float t = max(.0002,span.x);
    float end = min(limit,span.y);
    for (int i=0; i<54 && t<end; ++i)
    {
        float d = rabbit(ro+dir*t);
        if (d<.00065) return t;
        t += d*.78;
    }
    return far_t;
}

vec3 porcelain(vec3 hit, vec3 dir)
{
    vec3 p = hit-tank.motion.xyz;
    vec2 e = vec2(.001,0);
    vec3 n = normalize(vec3(rabbit(p+e.xyy)-rabbit(p-e.xyy),rabbit(p+e.yxy)-rabbit(p-e.yxy),
                            rabbit(p+e.yyx)-rabbit(p-e.yyx)));
    float ao = sat(.31+5.9*rabbit(p+n*.13));
    float light = max(0.0,dot(n,sun));
    vec3 tint = mix(vec3(.16,.29,.42),vec3(.64,.76,.92),n.y*.5+.5);
    vec3 c = .55*tint + vec3(.94,.88,.81)*light;
    vec3 r = reflect(dir,n);
    c += .18*studio(r)*(.38+.62*pow(sat(1.+dot(n,dir)),3.0));
    c += .7*pow(max(0.0,dot(r,sun)),65.0);
    float eye = length((p-vec3(-.389,.273,.281))*vec3(1,1,.52));
    c *= mix(.11,1.0,smoothstep(.012,.016,eye));
    return c*(.29+.71*ao)*mix(.62,1.,smoothstep(-.045,.13,hit.y));
}

vec4 sample_state(vec2 xz)
{
    vec2 uv = clamp(xz*.5+.5,vec2(.5/tank.sim.w),vec2(1.0-.5/tank.sim.w));
    return textureLod(wave_state,uv,0.0);
}

float height_at(vec2 p) { return sample_state(p).x; }

vec3 surface_normal(vec2 p)
{
    vec2 d = vec2(2.0/tank.sim.w,0);
    vec2 slope = vec2(height_at(p+d.xy)-height_at(p-d.xy),
                      height_at(p+d.yx)-height_at(p-d.yx));
    return normalize(vec3(-slope.x,2.0*d.x,-slope.y));
}

// Bracket the first air-to-water transition within the bounded elevation band.
float surface_hit(vec3 p, vec3 dir, float limit)
{
    vec2 span = interval(p,dir,vec3(-1,-tank.fluid.w,-1),vec3(1,tank.fluid.w,1));
    float begin = max(span.x,0.0), end = min(span.y,limit);
    if (begin >= end) return far_t;
    float prev = begin;
    for (int i=1; i<=70; ++i)
    {
        float t = mix(begin,end,float(i)/70.);
        vec3 q = p+t*dir;
        if (q.y <= height_at(q.xz))
        {
            for (int j=0; j<6; ++j)
            {
                float mid = (prev+t)*.5;
                vec3 center = p+mid*dir;
                if (center.y > height_at(center.xz)) prev = mid;
                else t = mid;
            }
            return t;
        }
        prev = t;
    }
    return far_t;
}

float fresnel(float cosine, float normal_reflectance)
{
    float v = 1.-sat(cosine);
    return normal_reflectance + (1.-normal_reflectance)*v*v*v*v*v;
}

// Project the refracted sunlight footprint onto the tank floor.
float caustic(vec2 p)
{
    vec2 q = p+sun.xz*.56;
    vec2 d = vec2(.027,0);
    vec2 slope = surface_normal(q).xz;
    vec2 u = (surface_normal(q+d.xy).xz-slope)*.12+d.xy;
    vec2 v = (surface_normal(q+d.yx).xz-slope)*.12+d.yx;
    float area = abs(u.x*v.y-u.y*v.x);
    return .7+.3*min(3.0,sq(d.x)/max(area,.0001));
}

vec3 underwater(vec3 p, vec3 ray)
{
    float end = max(.0,interval(p,ray,low,high).y);
    float rabbit_t = hit_rabbit(p,ray,end);
    vec3 color;
    float path = min(end,rabbit_t);
    vec3 q = p+ray*path;
    if (rabbit_t < end)
    {
        color = porcelain(q,ray) * vec3(1.,1.04,1.06) * mix(1.,caustic(q.xz),.47);
    }
    else
    {
        vec3 n = wall_normal(q);
        vec3 outgoing = refract(ray,-n,1.333);
        float light = caustic(q.xz);
        float occlusion = 1.-.55*exp(-dot(q.xz,q.xz)*4.4);
        if (n.y < -.5)
        {
            // The base plate transmits the grain and collects focused light.
            color = mix(oak(q.xz),vec3(.16,.26,.49),.86)*light*occlusion;
            color += vec3(.045,.063,.09)*smoothstep(.9,1.,max(abs(q.x),abs(q.z)));
        }
        else if (dot(outgoing,outgoing) < .1)
        {
            vec3 bounced = reflect(ray,n);
            float reflected = hit_rabbit(q,bounced,interval(q,bounced,low,high).y);
            color = vec3(.14,.24,.48)*light;
            if (reflected < far_t)
                color = mix(color,porcelain(q+bounced*reflected,bounced),.55);
        }
        else
        {
            color = environment(q,outgoing);
            color = mix(color,vec3(.18,.32,.58),.28);
        }
        color *= .28+.72*smoothstep(.0,.014,seam(q));
    }
    vec3 transmission = exp(-vec3(.47,.38,.24)*path);
    return color*transmission + vec3(.11,.19,.37)*(1.-transmission);
}

vec3 water_light(vec3 p, vec3 ray)
{
    vec3 n = surface_normal(p.xz);
    if (dot(n,ray)>0.) n = normalize(n-ray*(dot(n,ray)+.025));
    vec3 r = reflect(ray,n);
    vec3 t = refract(ray,n,1./1.333);
    vec3 reflected = studio(r);
    float hit = hit_rabbit(p+.001*n,r,1.5);
    if (hit<far_t) reflected = porcelain(p+.001*n+hit*r,r);
    if (r.y < -.05 && hit>=far_t) reflected *= vec3(.23,.42,.61);
    float f = fresnel(-dot(ray,n),.0204);
    vec3 color = mix(underwater(p-.001*n,t),reflected,f);
    color += vec3(3.7,3.3,2.9)*pow(max(dot(r,sun),0.),220.);
    float foam = sample_state(p.xz).w;
    float flecks = noise(p.xz*227.)*.65+noise(p.xz*75.)*.35;
    color = mix(color,vec3(.89,.97,1.),sat(foam*(.33+flecks*1.3)));
    float contact = 1.0-smoothstep(.0,.018,abs(rabbit(p-tank.motion.xyz)));
    return color+vec3(.13,.20,.22)*contact;
}

// Spray follows ballistic arcs off the contact ring. Test only the portion
// of the view ray in front of the resolved water surface or sculpture.
vec3 spray(vec3 p, vec3 ray, float limit, vec3 background)
{
    float age = tank.sim.x;
    if (age > .81) return background;
    vec2 span = interval(p,ray,vec3(-.93,-.04,-.83),vec3(.93,.45,.83));
    if (span.y <= max(0.,span.x) || span.x > limit) return background;
    vec3 color = background;
    for (int i=0; i<36; ++i)
    {
        vec2 seed = vec2(float(i),2.);
        float t = age - .115*hash(seed+1.);
        float h = .045+t*(1.08+.91*hash(seed+2.)-3.1*t);
        if (t<0. || h<-.03) continue;
        float angle = (float(i)+hash(seed))*.17453;
        vec2 outward = vec2(cos(angle),sin(angle));
        vec2 xz = outward*(vec2(.52,.39)+t*(.28+.34*hash(seed+3.)));
        float radius = .005+.012*hash(seed+4.);
        vec3 center = vec3(xz.x,h,xz.y);
        float along = dot(center-p,ray);
        vec3 offset = p+along*ray-center;
        float chord = radius*radius-dot(offset,offset);
        if (chord<=0. || along<=0. || along>=limit) continue;
        limit = along-sqrt(chord);
        vec3 n = (offset-sqrt(chord)*ray)/radius;
        vec3 r = reflect(ray,n);
        vec3 drop = mix(vec3(.10,.19,.34),studio(r),fresnel(-dot(n,ray),.26));
        drop += 3.5*pow(sat(dot(r,sun)),8.);
        color = mix(background,drop,.86);
    }
    return color;
}

vec3 above_water(vec3 p, vec3 ray, float end)
{
    float body = hit_rabbit(p,ray,end);
    float t = surface_hit(p,ray,min(end,body));
    if (t < far_t) return spray(p,ray,t,water_light(p+t*ray,ray));
    if (body < end) return spray(p,ray,body,porcelain(p+body*ray,ray));
    vec3 exit_p = p+end*ray;
    vec3 c = environment(exit_p,ray);
    if (exit_p.y < high.y-.001)
    {
        c = mix(c,vec3(.23,.44,.78),.19);
        c *= .45+.55*smoothstep(.001,.009,seam(exit_p));
    }
    return spray(p,ray,end,c);
}

vec3 render_tank(vec3 eye, vec3 ray)
{
    vec2 span = interval(eye,ray,low,high);
    float entry = max(span.x,0.);
    if (span.y <= entry) return environment(eye,ray);
    vec3 p = eye+ray*entry;
    vec3 n = wall_normal(p);
    bool glass = entry>0. && n.y < .5;
    float edge = seam(p);
    float level = height_at(p.xz);
    bool submerged = p.y < level;
    vec3 color;
    if (submerged)
    {
        vec3 d = glass ? refract(ray,n,1./1.333) : ray;
        color = underwater(p+.0001*d,d);
        color += vec3(.075,.088,.12)*exp(-abs(p.y-level)*175.);
    }
    else color = above_water(p,ray,span.y-entry);
    if (glass)
    {
        vec3 r = reflect(ray,n);
        float f = fresnel(-dot(n,ray),.042);
        color = mix(color,studio(r),min(f,.68));
        color *= vec3(.96,.99,1.);
        float rim = 1.-smoothstep(.005,.010,edge);
        float glint = exp(-sq((edge-.012)/.003));
        color = mix(color,vec3(.023,.048,.071),rim*.88);
        color += glint * vec3(.37,.48,.56);
        color += .055*vec3(.67,.84,1.)*exp(-sq((p.x+.80+.09*p.y)/.047));
    }
    else if (entry>0. && n.y>.5)
    {
        color = mix(color,vec3(.55,.69,.81),.83*(1.-smoothstep(.002,.013,edge)));
    }
    return color;
}

void main()
{
    vec2 screen = frag_texcoord*2.-1.;
    screen.x *= tank.viewport.x/tank.viewport.y;
    float yaw = tank.viewport.z, pitch = tank.viewport.w;
    vec3 forward = vec3(cos(pitch)*cos(yaw),sin(pitch),cos(pitch)*sin(yaw));
    vec3 right = vec3(-sin(yaw),0.,cos(yaw));
    vec3 up = cross(right,forward);
    vec3 offset = abs(tank.view_eye.w)*(right*screen.x+up*screen.y);
    bool ortho = tank.view_eye.w < 0.;
    vec3 eye = ortho ? tank.view_eye.xyz+offset : tank.view_eye.xyz;
    vec3 ray = ortho ? forward : normalize(forward+offset);
    vec3 c = max(vec3(0),render_tank(eye,ray));
    c *= 1.0-.055*dot(screen,screen);
    // Soft shoulder, with the final sRGB encoding performed by the attachment.
    vec3 shoulder = max(c-.72,vec3(0));
    c = min(c,vec3(.72))+.28*shoulder/(shoulder+.28);
    out_color = vec4(c,1.);
}
