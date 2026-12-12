#version 450

layout(binding = 0) uniform sampler2D previous_state;
layout(std140, binding = 1) uniform Water
{
    vec4 sim;
    vec4 motion;
    vec4 fluid;
} water;
layout(location = 0) out vec4 next_state;

#define rest_depth water.fluid.x
#define gravity water.fluid.y
#define speed_limit water.fluid.z
#define elevation_limit water.fluid.w

// Radial derivative of a Gaussian packet with zero integrated displacement.
float ring(vec2 p, float radius, float width)
{
    float r = length(p);
    float t = (r - radius) / width;
    return (2.0 * r * t - 2.0 * width) / radius * exp(-t * t);
}

vec4 cell(ivec2 pixel, int size)
{
    ivec2 inside = clamp(pixel, ivec2(0), ivec2(size - 1));
    vec4 q = texelFetch(previous_state, inside, 0);
    // Reflect normal momentum at a wall. Tangential flow slips along it.
    if (inside.x != pixel.x) q.g = -q.g;
    if (inside.y != pixel.y) q.b = -q.b;
    return q;
}

// The two cells sharing a face always evaluate its flux in the same direction.
vec4 flux(vec4 a, vec4 b, vec2 normal, float capacity)
{
    vec2 depth = rest_depth + vec2(a.r, b.r);
    vec2 discharge = vec2(dot(a.gb, normal), dot(b.gb, normal));
    vec2 velocity = discharge / depth;
    vec2 signal = abs(velocity) + sqrt(gravity * depth);
    float speed = max(signal.x, signal.y);
    float mass = 0.5 * (discharge.x + discharge.y - speed * (b.r - a.r));
    vec2 momentum = 0.5 * (velocity.x * a.gb + velocity.y * b.gb
                         + 0.5 * gravity * dot(depth, depth) * normal - speed * (b.gb - a.gb));

    // Budget a quarter of each cell's available water and headroom per face.
    // Bounding a shared transfer preserves volume even during violent impacts.
    float forward = min(elevation_limit + a.r, elevation_limit - b.r);
    float reverse = min(elevation_limit + b.r, elevation_limit - a.r);
    mass = clamp(mass, -capacity * reverse, capacity * forward);
    float foam = mass * (mass >= 0.0 ? a.a / depth.x : b.a / depth.y);
    return vec4(mass, momentum, foam);
}

// Smooth pressure impulse concentrated near the ellipsoid's waterline.
vec3 contact(vec2 p, float y, vec3 radii)
{
    vec2 q = p / radii.xz;
    float height = y / radii.y;
    float offset = dot(q, q) - max(0.46, 1.0 - height * height);
    float load = exp(-3.4 * offset * offset) * smoothstep(0.0, 0.54, 1.05 - abs(height));
    return vec3(q * load, load * load);
}

void main()
{
    int size = int(water.sim.w);
    float inverse_dx = 0.5 * water.sim.w;
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec2 p = gl_FragCoord.xy / inverse_dx - 1.0;
    if (water.sim.z > 0.5)
    {
#if KP_WAVE_TANK
        float eta = .046 * sin(4.71239*p.x) * cos(3.14159*p.y)
                  + .017 * cos(9.42478*p.x) * sin(7.85398*p.y);
        next_state = vec4(eta, 0.0, 0.0, 0.0);
#else
        float eta = 0.105 * ring(p * vec2(0.86, 1.10), 0.395, 0.073)
                  + 0.048 * ring(p + vec2(0.17, -0.12), 0.57, 0.067)
                  + 0.034 * ring(p - vec2(0.05, 0.0), 0.75, 0.048);
        vec2 radial = p / max(length(p), 1e-6);
        next_state = vec4(eta, radial * (0.42 * eta), 0.62 * smoothstep(0.032, 0.09, eta));
#endif
        return;
    }

    if (water.sim.y == 0.0)
    {
        next_state = texelFetch(previous_state, pixel, 0);
        return;
    }

    // Unsplit two-dimensional Rusanov update, CFL <= 0.98 across both axes.
    float fastest = speed_limit + sqrt(gravity * (rest_depth + elevation_limit));
    float dt = clamp(water.sim.y, 0.0, 0.49 / (fastest * inverse_dx));
    float ratio = dt * inverse_dx;
    float capacity = 0.25 / max(ratio, 1e-6);
    const ivec2 dx = ivec2(1, 0), dz = ivec2(0, 1);
    vec4 q = cell(pixel, size);
    vec4 net = flux(q, cell(pixel + dx, size), vec2(dx), capacity)
             - flux(cell(pixel - dx, size), q, vec2(dx), capacity)
             + flux(q, cell(pixel + dz, size), vec2(dz), capacity)
             - flux(cell(pixel - dz, size), q, vec2(dz), capacity);
    float eta = q.r - ratio * net.r;

    vec2 momentum = q.gb - ratio * net.gb;
#if KP_WAVE_TANK
    // Two wavemakers apply horizontal momentum near adjacent walls.
    float phase = water.sim.x * 1.04719755;
    vec2 edge = (p + vec2(.84,.86)) * vec2(13.,17.);
    momentum += dt * exp(-edge*edge) *
        vec2(.26*sin(3.*phase+2.8*p.y)+.11*sin(8.*phase-6.*p.y),
             .17*cos(4.*phase-4.*p.x)+.07*sin(11.*phase+9.*p.x));
    float entrainment = 0.0, jet = 0.0;
#else
    vec3 body = water.motion.xyz;
    vec3 head = body + vec3(-0.32, 0.21, 0.12);
    vec3 impulse = contact(p - body.xz, body.y, vec3(0.43, 0.27, 0.29))
                 + 0.68 * contact(p - head.xz, head.y, vec3(0.19));
    // The outflow spreads beyond the contact patch on entry. A narrow jet
    // raises a crest at its leading edge without injecting water into the tank.
    vec2 radial = (p - body.xz) / vec2(0.54, 0.39);
    float angle = atan(radial.y, radial.x);
    float rim = length(radial) - 1.0 + 0.043 * sin(7.0 * angle) + 0.027 * cos(11.0 * angle);
    float jet = exp(-74.0 * rim * rim) * smoothstep(0.0, 1.7, -water.motion.w)
              * smoothstep(0.0, 0.22, 0.32 - abs(body.y));
    float pressure = 0.014 + clamp(-1.08 * water.motion.w, -1.65, 1.65);
    momentum += dt * (rest_depth + q.r) * pressure * impulse.xy;
    momentum += dt * 3.4 * radial * jet;
    float entrainment = smoothstep(0.15, 2.0, abs(water.motion.w)) * impulse.z;
#endif
    momentum *= min(exp(-0.31 * dt), speed_limit * (rest_depth + eta) / max(length(momentum), 1e-6));

    float compression = -net.r * inverse_dx;
    float breaking = smoothstep(0.17, 0.64, compression) * smoothstep(0.012, 0.085, eta);
    float foam = (q.a - ratio * net.a) * exp(-1.8 * dt) + dt * (3.6 * breaking + 2.5 * entrainment + 2.0 * jet);
    next_state = vec4(eta, momentum, clamp(foam, 0.0, 1.0));
}
