#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec2 inUv;
layout(location = 1) flat in uint inIndex;
layout(location = 2) flat in vec3 inLight;
layout(location = 3) flat in uvec2 inBodies;
layout(set = 1, binding = 0) uniform sampler2D depthTex;
float linearDepth(float d) { return scene.params.y * scene.params.z / (scene.params.z - d * (scene.params.z - scene.params.y)); }
layout(location = 0) out vec4 outColor;

float box(vec2 p, vec2 b) { vec2 d = abs(p) - b; return length(max(d, 0)) + min(max(d.x, d.y), 0); }
float ngon(vec2 p, float n, float r) {
    float a = atan(p.x, p.y), s = 6.2831853 / n;
    return cos(floor(0.5 + a / s) * s - a) * length(p) - r;
}
float segment(vec2 p, vec2 a, vec2 b, float w) {
    vec2 pa = p - a, ba = b - a;
    return length(pa - ba * clamp(dot(pa, ba) / dot(ba, ba), 0, 1)) - w;
}
// One recognisable silhouette per element (same order as the Element enum). Negative = inside.
float shapeDistance(uint shape, vec2 p) {
    switch (shape) {
    case 0: { // Water: drop
        vec2 q = p - vec2(0, -0.25);
        float r = q.y > 0 ? mix(0.55, 0.02, clamp(q.y / 1.1, 0, 1)) : 0.55;
        return q.y > 0 ? abs(q.x) - r * sqrt(max(0, 1 - q.y * q.y * 0.4)) * step(q.y, 1.1) : length(q) - 0.55; }
    case 1: return min(box(p, vec2(0.22, 0.75)), box(p, vec2(0.75, 0.22)));           // Life: plus
    case 2: return abs(ngon(p, 6, 0.65)) - 0.16;                                      // Shield: hexagon ring
    case 3: { // Cold: snowflake
        float d = 1; for (int i = 0; i < 3; ++i) { float a = i * 1.0472; vec2 v = vec2(cos(a), sin(a)) * 0.8; d = min(d, segment(p, -v, v, 0.1)); }
        return d; }
    case 4: return min(segment(p, vec2(0.25, 0.85), vec2(-0.25, 0.05), 0.13), min(segment(p, vec2(-0.25, 0.05), vec2(0.25, -0.05), 0.13), segment(p, vec2(0.25, -0.05), vec2(-0.25, -0.85), 0.13))); // Lightning: zigzag
    case 5: { vec2 q = abs(p); return pow(q.x, 0.55) + pow(q.y, 0.55) - 0.92; }       // Arcane: four-pointed star
    case 6: return ngon(p, 5, 0.6);                                                   // Earth: chunky pentagon
    case 7: { // Fire: flame
        vec2 q = p - vec2(0.12 * sin(p.y * 4), -0.3);
        return q.y > 0 ? abs(q.x) - 0.5 * (1 - q.y / 1.15) : length(q) - 0.5; }
    case 8: return abs(length(p) - 0.55) - 0.2;                                       // Steam: puff ring
    case 9: { vec2 q = abs(p); return q.x * 1.6 + q.y * 0.75 - 0.6; }                 // Ice: splinter
    default: return length(p) - 0.8;
    }
}
void main() {
    Particle p = particles[inIndex];
    float a, core = 0;
    if (p.shape == 100) { // soft glow
        a = pow(max(0, 1 - length(inUv)), 2);
    } else if (p.shape == 101) { // cloud: chunky puffs that break up as they fade
        float r = length(inUv);
        vec2 q = inUv * 1.7 + p.seed * 31.7;
        float body = 1 - r + (noise2(q) - 0.5) * 0.75 + (noise2(q * 2.3 + 9) - 0.5) * 0.35;
        a = smoothstep(p.erode, p.erode + 0.22, body) * smoothstep(1.0, 0.8, r);
        core = smoothstep(p.erode + 0.1, p.erode + 0.6, body + inUv.y * 0.25) - 0.4; // lighter on top
    } else if (p.shape == 102) { // spark: a thin bright streak
        a = pow(max(0, 1 - abs(inUv.x)), 2) * smoothstep(1.0, 0.2, abs(inUv.y));
        core = a * 3;
    } else if (p.shape == 103) { // flash: a short star burst
        float r = length(inUv), g = atan(inUv.y, inUv.x);
        float spikes = pow(abs(cos(g * 2.5 + p.seed * 6)), 6) * 0.6 + pow(abs(cos(g * 3.5 + p.seed * 17)), 10) * 0.4;
        a = pow(max(0, 1 - r / (0.35 + 0.65 * spikes)), 1.4);
        core = 1 - r;
    } else if (p.shape == 105) { // a torn off rune: strokes on a 3 x 3 grid in a thin frame
        vec2 k = (inUv * 0.5 + 0.5) * 3, e = floor(k), o = fract(k) - 0.5;
        float h = hash12(e + floor(p.seed * 60) * 7.0);
        a = h < 0.40 ? step(abs(o.x), 0.15) : h < 0.75 ? step(abs(o.y), 0.15) : 0.0;
        a = max(a, step(0.88, max(abs(inUv.x), abs(inUv.y))) * step(0.5, h));
        core = a;
    } else if (p.shape == 104) { // mist: no edge anywhere
        float r = length(inUv);
        a = smoothstep(1.0, 0.0, r) * (0.35 + 0.65 * noise2(inUv * 1.6 + p.seed * 31.7));
    } else {
        float d = shapeDistance(p.shape, inUv * 1.05), w = fwidth(d) + 0.02;
        a = smoothstep(w, -w, d);
        core = smoothstep(0.0, -0.35, d);
    }
    if (p.soft > 0) a *= clamp((linearDepth(texture(depthTex, gl_FragCoord.xy * scene.viewport.zw).r) - linearDepth(gl_FragCoord.z)) / p.soft + 0.15, 0, 1);
    if (inBodies.x < 16) a *= overBody(scene.bodies[inBodies.x], gl_FragCoord.xy);
    if (inBodies.y < 16) a *= overBody(scene.bodies[inBodies.y], gl_FragCoord.xy);
    if (a <= 0.003) discard;
    vec3 c = p.color.rgb * (1 + core * 0.3) * inLight;
    a *= p.color.a;
    outColor = vec4(c * a, a * (1 - p.additive));
}
