#version 450

// Rain, its splashes and snow, placed entirely from the instance number and the
// clock. Nothing is simulated: a drop's position is where a drop with that
// number, falling at that speed, is now, wrapped to a box around the camera.
//
// The sizes and speeds are the 3.3.5a client's own.

layout(set = 0, binding = 0) uniform PerFrame {
    mat4 view;
    mat4 projection;
    mat4 lightSpaceMatrix;
    vec4 lightDir;
    vec4 lightColor;
    vec4 ambientColor;
    vec4 viewPos;
    vec4 fogColor;
    vec4 fogParams;
    vec4 shadowParams;
};

const int GRID = 64;
const float CELL = 1.5;
const float BOX = float(GRID) * CELL;
const float BOX_HEIGHT = 40.0;

// The highest surface under the sky in each cell around the camera, addressed
// by world cell modulo GRID. Very low where it is not known.
layout(std430, set = 1, binding = 0) readonly buffer Ground { float ground[GRID * GRID]; };

const int RAIN = 0;
const int SPLASH = 1;
const int SNOW = 2;

layout(push_constant) uniform Push {
    float time;
    float intensity;
    int kind;
} push;

layout(location = 0) out vec2 vUv;
layout(location = 1) out float vFade;

// Dave Hoskins' hash, on a value small enough to stay exact.
vec3 hash3(float p) {
    vec3 p3 = fract(vec3(p) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.xxy + p3.yzz) * p3.zyx);
}

float groundAt(ivec2 cell) {
    ivec2 c = cell & (GRID - 1);
    return ground[c.y * GRID + c.x];
}

// Between the four cells round the point on a slope, and the point's own cell
// where they are different surfaces - a wall top beside a street.
float groundUnder(vec2 at) {
    vec2 p = at / CELL - 0.5;
    ivec2 c = ivec2(floor(p));
    vec2 f = p - vec2(c);
    vec4 h = vec4(groundAt(c), groundAt(c + ivec2(1, 0)),
                  groundAt(c + ivec2(0, 1)), groundAt(c + ivec2(1, 1)));
    float lo = min(min(h.x, h.y), min(h.z, h.w));
    float hi = max(max(h.x, h.y), max(h.z, h.w));
    if (hi - lo > 1.8) return groundAt(ivec2(floor(at / CELL)));
    return mix(mix(h.x, h.y, f.x), mix(h.z, h.w, f.x), f.y);
}

vec3 wrapToCamera(vec3 p, vec3 box) {
    vec3 base = viewPos.xyz - box * 0.5;
    return base + mod(p - base, box);
}

const vec2 QUAD[6] = vec2[](vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(0, 0), vec2(1, 1), vec2(0, 1));

void discardVertex() {
    gl_Position = vec4(0.0, 0.0, 2.0, 1.0);
    vUv = vec2(0.0);
    vFade = 0.0;
}

void main() {
    const vec3 box = vec3(BOX, BOX, BOX_HEIGHT);
    const float id = float(gl_InstanceIndex);
    const vec3 seed = hash3(id + 1.0);
    const vec3 seed2 = hash3(id + 60001.0);
    const float i = push.intensity;

    if (push.kind == SPLASH) {
        const float LIFE = 0.25;
        float cycle = push.time / LIFE + seed2.x;
        float age = fract(cycle);
        vec3 where = hash3(mod(id * 7.0 + floor(cycle) * 131.0, 90001.0));
        vec2 at = wrapToCamera(vec3(where.xy * BOX, 0.0), box).xy;
        float z = groundUnder(at);
        vec3 toCam = viewPos.xyz - vec3(at, z);
        float dist = length(toCam);
        if (z < -5000.0 || dist > 45.0) { discardVertex(); return; }

        // Facing the screen: the rings are drawn already lying on the ground.
        const float SIZE = 0.36;
        vec2 q = QUAD[gl_VertexIndex];
        vec3 side = vec3(view[0][0], view[1][0], view[2][0]);
        vec3 up = vec3(view[0][1], view[1][1], view[2][1]);
        vec3 p = vec3(at, z + 0.03) + side * (q.x - 0.5) * SIZE + up * (q.y - 0.27) * SIZE;
        vUv = (vec2(floor(age * 4.0), floor(where.z * 3.99)) + vec2(q.x, 1.0 - q.y)) * 0.25;
        vFade = 1.0 - smoothstep(25.0, 45.0, dist);
        gl_Position = projection * view * vec4(p, 1.0);
        return;
    }

    vec3 velocity;
    if (push.kind == RAIN) {
        float heading = (seed2.x - 0.5) * (i * 0.20944 + 0.05236) - 1.5708;
        float speed = 0.01 + 9.49 * i + 2.0 * i * (seed2.y - 0.5);
        velocity = vec3(cos(heading) * speed, sin(heading) * speed, -28.0 - 4.0 * i - 2.0 * i * seed2.z);
    } else {
        float heading = 6.28319 - 5.93412 * i * (seed2.x - 0.5) - 1.5708;
        float speed = 0.015 + 5.985 * i + i * (seed2.y - 0.5);
        velocity = vec3(cos(heading) * speed, sin(heading) * speed, -2.0 - 3.5 * i - seed2.z);
    }

    vec3 p = wrapToCamera(seed * box + velocity * push.time, box);
    vec3 toCam = viewPos.xyz - p;
    float dist = length(toCam);
    // A roof keeps what is under it dry.
    if (p.z < groundAt(ivec2(floor(p.xy / CELL))) - 0.1) { discardVertex(); return; }

    // The box has edges, and nothing may be seen appearing at them.
    vFade = (1.0 - smoothstep(BOX * 0.36, BOX * 0.5, length(toCam.xy))) *
            (1.0 - smoothstep(BOX_HEIGHT * 0.38, BOX_HEIGHT * 0.5, abs(toCam.z)));

    if (push.kind == RAIN) {
        if (gl_VertexIndex > 2) { discardVertex(); return; }
        vec3 fall = normalize(velocity);
        vec3 side = cross(toCam, fall);
        float sideLen = length(side);
        if (sideLen < 1e-4) { discardVertex(); return; }
        side /= sideLen;
        // A sliver: a tenth of a yard across at the drop, two yards of tail.
        if (gl_VertexIndex == 0)      { p -= side * 0.05; vUv = vec2(0.0, 1.0); }
        else if (gl_VertexIndex == 1) { p += side * 0.05; vUv = vec2(1.0, 1.0); }
        else                          { p -= fall * 2.0;  vUv = vec2(0.5, 0.0); }
    } else {
        const float SIZE = 0.09;
        vec2 q = QUAD[gl_VertexIndex];
        vec3 side = vec3(view[0][0], view[1][0], view[2][0]);
        vec3 up = vec3(view[0][1], view[1][1], view[2][1]);
        p += side * (q.x - 0.5) * SIZE + up * (q.y - 0.5) * SIZE;
        vUv = q;
    }
    gl_Position = projection * view * vec4(p, 1.0);
}
