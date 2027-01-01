#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec2 inUv;    // depends on the pattern
layout(location = 1) in vec4 inColor;
layout(location = 2) flat in int inPatternAndFlag; // + 64: lies on the ground, so it ends where the ground ends
layout(location = 3) in vec2 inGround;
layout(location = 0) out vec4 outColor;

float hexGrid(vec2 p) {
    vec2 s = vec2(1, 1.7320508);
    vec2 a = mod(p, s) - s * 0.5, b = mod(p - s * 0.5, s) - s * 0.5;
    vec2 g = abs(dot(a, a) < dot(b, b) ? a : b);
    return 0.5 - max(dot(g, normalize(s)), g.x);
}
layout(set = 1, binding = 0) uniform sampler2D depthTex;
#define noise noise2
float linearDepth(float d) { return scene.params.y * scene.params.z / (scene.params.z - d * (scene.params.z - scene.params.y)); }
// Straight-edged random walk: jagged like a crack in stone
float jag(float x, float seed) {
    float i = floor(x);
    return mix(hash12(vec2(i, seed)), hash12(vec2(i + 1, seed)), x - i) - 0.5;
}
// Round heads of clouds: 1 in the middle of one, 0 between them
float puffs(vec2 p) {
    vec2 i = floor(p), f = p - i;
    float m = 1;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            vec2 c = vec2(x, y);
            m = min(m, length(c + vec2(hash12(i + c), hash12(i + c + 17.3)) * 0.7 + 0.15 - f));
        }
    return 1 - m;
}
float stroke(float d, float w) { float f = fwidth(d) + 0.002; return smoothstep(w + f, max(w - f, 0), abs(d)); }
float fillIn(float d) { float f = fwidth(d) + 0.002; return smoothstep(f, -f, d); } // negative = inside
// The sign of an element on the ground, uv -1..1. Each has an outline of its own, so that none needs its colour to be told apart.
// Same order as the Element enum. The rim at 0.95 is where the spell ends. x: lines, y: surface
vec2 sigil(int e, vec2 p, float t) {
    float r = length(p), g = atan(p.y, p.x), rim = stroke(r - 0.95, 0.012), in_ = fillIn(r - 0.95), l = 0, s = 0;
    switch (e) {
    case 0: { // Water: waves run outwards
        float w = fract((r + 0.018 * sin(g * 7 + t * 1.6)) * 3.6 - t * 0.55), f = fwidth(r) * 3.6;
        l = smoothstep(0.62 - f, 0.70, w) * smoothstep(0.96 + f, 0.90, w) * smoothstep(0.10, 0.35, r);
        s = 0.55 + 0.3 * w;
        break; }
    case 1: { // Life: a flower of six petals
        float q = abs(cos(g * 3)), petal = r - 0.86 * pow(q, 0.55);
        l = max(stroke(petal, 0.016), stroke(r - 0.20, 0.016)) + 0.6 * stroke(sin(g * 3) * r, 0.008) * step(0.24, r) * step(r, 0.70);
        s = fillIn(petal);
        break; }
    case 2: { // Shield: honeycomb in a hexagon
        float x = 6.2831853 / 6, h = cos(floor(0.5 + g / x) * x - g) * r;
        l = max(stroke(h - 0.80, 0.022), smoothstep(0.06, 0.03, hexGrid(p * 3.1)) * step(h, 0.80));
        s = step(h, 0.80) * 0.7;
        break; }
    case 3: { // Cold: one large snowflake
        float x = 6.2831853 / 6, b = g - floor(0.5 + g / x) * x;
        vec2 q = vec2(cos(b), abs(sin(b))) * r;
        l = stroke(q.y, 0.022) * step(q.x, 0.88);
        for (int k = 0; k < 3; ++k) {
            float from = 0.30 + 0.20 * float(k), len = 0.24 - 0.05 * float(k);
            vec2 d = q - vec2(from, 0), along = vec2(0.5, 0.866);
            l = max(l, stroke(length(d - along * clamp(dot(d, along), 0, len)), 0.018));
        }
        s = 0.5;
        break; }
    case 4: { // Lightning: jagged rays that jump
        float n = 9, turn = floor(t * 7), zig = (abs(fract(r * 3.2 + hash12(vec2(turn, 2))) * 2 - 1) - 0.5) * 0.30;
        float c = g / 6.2831853 * n + zig + hash12(vec2(turn, 5)), across = (abs(fract(c) - 0.5)) / n * 6.2831853 * r;
        l = smoothstep(0.030 + fwidth(r), 0.012, across) * step(0.16, r) * step(r, 0.95);
        s = 0.25;
        break; }
    case 5: { // Arcane: two triangles in a band of signs
        float h = 1;
        for (int k = 0; k < 2; ++k) {
            float x = 6.2831853 / 3, b = g + float(k) * x * 0.5 + t * 0.10;
            h = min(h, abs(cos(floor(0.5 + b / x) * x - b) * r - 0.34));
        }
        l = max(stroke(h, 0.013) * step(r, 0.70), stroke(r - 0.71, 0.010));
        vec2 cell = vec2(fract(g / 6.2831853 * 18), (r - 0.83) / 0.085), id = vec2(floor(g / 6.2831853 * 18), 3);
        if (abs(cell.y) < 1) {
            vec2 k = vec2(cell.x * 1.5 - 0.25, cell.y * 0.5 + 0.5) * 3, c = floor(k), o = fract(k) - 0.5;
            float q = hash12(c + id * 13.0);
            if (k.x > 0 && k.x < 3) l += q < 0.36 ? step(abs(o.x), 0.17) : q < 0.7 ? step(abs(o.y), 0.17) : 0.0;
        }
        s = 0.45;
        break; }
    case 6: { // Earth: a ring of broken slabs
        float n = 11, c = g / 6.2831853 * n, id = floor(c), h = hash12(vec2(id, 4)), x = (abs(fract(c) - 0.5) - 0.43) * r * 0.57, in0 = 0.56 + 0.10 * h;
        float slab = max(x, max(in0 - r, r - 0.86 - 0.06 * hash12(vec2(id, 9))));
        l = stroke(slab, 0.014);
        s = fillIn(slab);
        rim *= 0.5;
        break; }
    case 7: { // Fire: tongues that lick outwards
        float n = 13, c = g / 6.2831853 * n + 0.10 * sin(t * 5 + r * 9), id = mod(floor(c), n), q = 1 - abs(fract(c) * 2 - 1);
        float tongue = r - (0.52 + (0.26 + 0.14 * hash12(vec2(id, 1)) + 0.05 * sin(t * 7 + id * 2.1)) * pow(q, 1.3));
        l = max(stroke(tongue, 0.016), stroke(r - 0.40, 0.012));
        s = fillIn(tongue) * (0.55 + 0.45 * smoothstep(0.1, 0.6, r));
        break; }
    case 8: { // Steam: the round edge of a cloud, without a hard line
        float c = g + t * 0.12, edge = 0.80 + 0.13 * abs(sin(c * 4.5)), in2 = 0.50 + 0.10 * abs(sin(c * 3 + 1.0));
        l = 0.9 * smoothstep(0.10, 0.0, abs(r - edge)) + 0.6 * smoothstep(0.09, 0.0, abs(r - in2));
        s = smoothstep(edge, edge - 0.3, r);
        rim *= 0.55;
        break; }
    case 9: { // Ice: a star of sharp splinters
        float n = 12, c = g / 6.2831853 * n, id = mod(floor(c), 2.0), q = 1 - abs(fract(c) * 2 - 1);
        float star = r - mix(0.30, id > 0.5 ? 0.66 : 0.93, q);
        l = max(stroke(star, 0.016), stroke((fract(c) - 0.5) / n * 6.2831853 * r, 0.007) * step(star, 0.0));
        s = fillIn(star) * (fract(c) < 0.5 ? 1.0 : 0.55); // facets
        break; }
    case 10: { // Swap: two arrows that chase each other
        float h = mod(g, 3.1415927), d = abs(r - 0.60);
        float body = max(d - 0.085, max(0.35 - h, h - 2.15) * r), head = max(d - 0.24 * (2.85 - h) / 0.70, max(2.15 - h, h - 2.85) * r);
        l = max(fillIn(min(body, head)), stroke(r - 0.24, 0.02));
        s = 0.35;
        break; }
    case 11: { // Teleport: a whirl into the middle
        float c = fract(g / 6.2831853 * 4 + pow(r, 0.6) * 2.4 + t * 0.9), w = mix(0.10, 0.40, r);
        l = smoothstep(w, w - 0.08, abs(c - 0.5) * 1.2) * smoothstep(0.03, 0.12, r);
        s = 0.5 * (1 - r);
        break; }
    }
    return vec2(max(l, rim), s) * in_;
}
void main() {
    float t = scene.params.x, a = 1, glow = 1;
    bool soft = false;
    int inPattern = inPatternAndFlag & 63;
    vec3 c = inColor.rgb;
    switch (inPattern) {
    case 0: { // beam: v from -1 to 1 across, u along
        float d = abs(inUv.y);
        float pulse = 0.8 + 0.2 * sin(inUv.x * 5 - t * 30);
        a = pow(max(0, 1 - d), 1.5) * pulse;
        c = mix(c, vec3(1), smoothstep(0.22, 0.0, d) * 0.65);
        glow = 0.3;
        break; }
    case 1: { // lightning
        float d = abs(inUv.y);
        a = pow(max(0, 1 - d), 2);
        c = mix(c, vec3(1), smoothstep(0.3, 0.1, d) * 0.85);
        glow = 0.4;
        break; }
    case 2: { // energy shield
        float h = smoothstep(0.10, 0.02, hexGrid(inUv * 2.2));
        float edge = smoothstep(0.75, 1.0, fract(inUv.y * 0.35 - t * 0.6));
        a = 0.22 + 0.6 * h + 0.25 * edge;
        glow = 0.6;
        break; }
    case 3: { // ground ring: v from 0 (inside) to 1 (outside)
        a = smoothstep(0.0, 0.25, inUv.y) * smoothstep(1.0, 0.75, inUv.y);
        glow = 0.6;
        break; }
    case 4: glow = 0; break; // plain
    case 24: { // steam jet: u = 2 * seed + 0..1 along. Heads of cloud that grow on their way
        float seed = floor(inUv.x * 0.5), l = inUv.x - 2 * seed, w = abs(inUv.y);
        float b = puffs(vec2(l * mix(5.0, 2.6, l) - t * 2.4, inUv.y * mix(1.2, 2.0, l) + seed * 3.7));
        float body = b + 0.42 - w * w * 0.55 - 0.25 * l;
        a = smoothstep(0.38, 0.48, body) * smoothstep(0.0, 0.08, l) * smoothstep(1.02, 0.80, l + (1 - b) * 0.25) * smoothstep(1.0, 0.8, w) * 0.80;
        c *= mix(0.50, 0.90, smoothstep(0.46, 0.52, b)) * mix(1.0, 1.30, smoothstep(0.70, 0.76, b)); // three flat tones
        glow = 0.03;
        soft = true;
        break; }
    case 25: { // curtain of water. u along in metres, v = height 0..1, for 25 to 29
        float fall = noise(vec2(inUv.x * 5.0, inUv.y * 1.6 + t * 4.2)) * 0.6 + noise(vec2(inUv.x * 11.0, inUv.y * 2.6 + t * 6.5)) * 0.4;
        float top = 0.90 + 0.07 * sin(inUv.x * 5 + t * 2.3) + 0.03 * sin(inUv.x * 11 - t * 3.1), crest = smoothstep(top - 0.10, top - 0.03, inUv.y);
        float thread = smoothstep(0.60, 0.66, fall), foam = smoothstep(0.24, 0.05, inUv.y + (fall - 0.5) * 0.25);
        a = smoothstep(top, top - 0.02, inUv.y) * (0.52 + 0.30 * thread + 0.4 * max(crest, foam));
        c = mix(inColor.rgb, inColor.rgb * 1.6 + vec3(0.10, 0.34, 0.60), thread) + vec3(0.45, 0.75, 1.0) * max(crest, foam * 0.8);
        glow = 0.12;
        break; }
    case 26: { // squall of snow: the wind blows along it
        float bend = sin(inUv.x * 1.6 - t * 3.0) * 0.10, streak = noise(vec2(inUv.x * 1.1 - t * 5.0, (inUv.y + bend) * 11.0)), veil = noise(vec2(inUv.x * 2.2 - t * 2.4, inUv.y * 3.0));
        float fade = smoothstep(1.0, 0.55, inUv.y + (veil - 0.5) * 0.5);
        a = fade * (0.16 + 0.22 * veil + 0.62 * smoothstep(0.60, 0.74, streak));
        c *= 0.7 + 0.7 * smoothstep(0.60, 0.74, streak);
        glow = 0.20;
        break; }
    case 27: { // charged air, the arcs are drawn on top
        float line = abs(noise(vec2(inUv.x * 2.1, inUv.y * 2.4 - floor(t * 12) * 3.1)) - 0.5);
        a = (0.10 + 0.55 * smoothstep(0.045, 0.0, line)) * smoothstep(1.0, 0.7, inUv.y);
        glow = 0.75;
        break; }
    case 28: { // wall of steam: heads that rise and get larger
        float b = puffs(vec2(inUv.x * 1.35, inUv.y * 2.4 - t * 0.85)), top = smoothstep(1.02, 0.72, inUv.y + (1 - b) * 0.32);
        a = smoothstep(0.24, 0.36, b + 0.16) * top * 0.86;
        c *= mix(0.45, 0.85, smoothstep(0.42, 0.50, b + inUv.y * 0.12)) * mix(1.0, 1.35, smoothstep(0.70, 0.76, b));
        glow = 0.02;
        break; }
    case 29: { // wall of flames: tongues of different height
        float n = noise(vec2(inUv.x * 2.7, inUv.y * 2.2 - t * 3.0)) * 0.62 + noise(vec2(inUv.x * 6.0, inUv.y * 4.0 - t * 5.5)) * 0.38;
        float heat = 1.18 - inUv.y * 1.05 + (n - 0.5) * (0.55 + 1.3 * inUv.y);
        float outer = smoothstep(0.34, 0.39, heat), mid = smoothstep(0.55, 0.60, heat), inner = smoothstep(0.86, 0.92, heat);
        c = mix(mix(vec3(0.85, 0.08, 0.012), vec3(2.1, 0.48, 0.04), mid), vec3(3.4, 1.8, 0.42), inner);
        a = outer * mix(0.72, 0.94, mid);
        glow = 0.18;
        break; }
    case 32: case 33: case 34: case 35: case 36: case 37: case 38: case 39: case 40: case 41: case 42: case 43: { // the sign of an element. rgb = its colour
        vec2 s = sigil(inPattern - 32, inUv, t);
        a = max(s.x, s.y * 0.26);
        c *= mix(0.55, 1.25, s.x);
        glow = inPattern == 38 || inPattern == 40 ? 0.2 : 0.5; // stone and steam do not shine
        break; }
    case 30: { // ring of an enemy: eight teeth. u = angle, v = 0 inside to 1 outside
        float x = abs(fract(inUv.x / 6.2831853 * 8 - t * 0.06) * 2 - 1), f = fwidth(inUv.y) + 0.01;
        float edge = 0.30 + 0.70 * max(0.0, 1 - x * 2.6);
        a = smoothstep(edge + f, edge - f, inUv.y);
        glow = 0.25;
        break; }
    case 5: { // storm wall: rising noise
        float n = noise(vec2(inUv.x * 2.5, inUv.y * 2.5 - t * 3)) * 0.65 + noise(vec2(inUv.x * 6, inUv.y * 6 - t * 5)) * 0.35;
        a = smoothstep(0.25 + inUv.y * 0.22, 0.65 + inUv.y * 0.2, n) * 0.95;
        glow = 0.3;
        break; }
    case 6: { // filled disc: v = 0 centre, 1 rim
        a = 0.35 + 0.65 * smoothstep(0.7, 0.98, inUv.y);
        glow = 0.3;
        break; }
    case 7: { // flame sheet: u = 2 * seed + 0..1 along, v = -1..1 across. rgb scales the colours
        float seed = floor(inUv.x * 0.5), l = inUv.x - 2 * seed, w = abs(inUv.y);
        vec2 q = vec2(l * 3.2 - t * 5.5, inUv.y * 2.1 + seed * 7.3);
        float n = noise(q) * 0.6 + noise(q * vec2(2.1, 2.6) - vec2(t * 4, 0)) * 0.4;
        float heat = 1.25 - l * 0.85 - w * w * (0.75 + 0.4 * l) + (n - 0.5) * (0.5 + 1.5 * l); // tongues get longer further out
        heat *= smoothstep(0.0, 0.06, l) * smoothstep(1.02, 0.86, l + (n - 0.5) * 0.25) * smoothstep(1.0, 0.75, w);
        // Flat bands instead of a gradient: reads as cartoon fire
        float outer = smoothstep(0.30, 0.36, heat), mid = smoothstep(0.52, 0.58, heat), inner = smoothstep(0.80, 0.86, heat);
        c = mix(mix(vec3(0.95, 0.10, 0.015), vec3(2.3, 0.55, 0.05), mid), vec3(4.2, 2.3, 0.6), inner) * inColor.rgb;
        a = outer * mix(0.72, 0.95, mid);
        glow = 0.22;
        soft = true;
        break; }
    case 8: { // scorch mark: uv -1..1. r = heat, g = seed
        float r = length(inUv), n = noise(inUv * 3.5 + inColor.g * 40) * 0.6 + noise(inUv * 9 + inColor.g * 90) * 0.4;
        float streak = noise(vec2(atan(inUv.y, inUv.x) * 5 + 20, r * 1.5 + inColor.g * 31)); // rays of soot
        a = smoothstep(0.95, 0.10, r + (streak - 0.5) * 0.45 + (n - 0.5) * 0.45) * 0.50; // thin at the edge: burnt ground, no hole
        float ember = smoothstep(0.10, 0.0, abs(n - 0.5)) * smoothstep(0.85, 0.2, r);
        c = vec3(0.030, 0.021, 0.018) + vec3(2.2, 0.42, 0.04) * ember * inColor.r * (0.7 + 0.3 * sin(t * 6 + n * 30));
        glow = 0;
        a *= smoothstep(1.0, 0.8, length(inUv)); // round, whatever the noise does
        break; }
    case 9: { // cracked ground: uv -1..1. r = glow, g = seed, b = how far the cracks have grown
        float r = length(inUv), g = atan(inUv.y, inUv.x) / 6.2831853 + 0.5, seed = floor(inColor.g * 97);
        float spokes = 7 + mod(seed, 3), line = 1;
        for (int k = 0; k < 2; ++k) { // main cracks, then finer ones between them further out
            float m = spokes * float(k + 1), x = g * m + jag(r * 7, seed + float(k) * 5) * 0.42 * float(k + 1) * min(1.0, r * 3);
            float id = mod(floor(x), m), reach = 0.55 + 0.45 * hash12(vec2(id, seed + 3)) - 0.12 * float(k);
            float across = abs(fract(x) - 0.5) / m * 6.2831853 * r; // distance to the crack
            float width = 0.030 * (1 - r / reach) * (k == 0 ? 1.0 : 0.6);
            if (r < reach * inColor.b && r > 0.32 * float(k)) line = min(line, across - width);
        }
        float centre = r - 0.07 * (1 + jag(g * 9, seed) * 0.8);
        line = min(line, centre);
        float w = fwidth(r) + 0.004, crack = smoothstep(w, 0.0, line) * smoothstep(1.0, 0.7, r), hot = smoothstep(0.0, -0.012, line) * smoothstep(0.75, 0.15, r);
        a = max(crack * 0.92, 0.45 * smoothstep(0.8, 0.1, r));
        c = mix(vec3(0.03, 0.022, 0.018), vec3(0.008), crack) + vec3(3.0, 0.8, 0.10) * hot * inColor.r * inColor.r;
        glow = 0;
        break; }
    case 12: a = 1; glow = 0.12; break; // faceted flame, water, leaf
    case 13: { // wet ground: uv -1..1. g = seed
        vec2 p = inUv * max(inColor.r, 0.5); // metres
        float r = length(inUv), n = noise(p * 2.6 + inColor.g * 40), rip = noise(p * 4.5 + vec2(t * 0.5, -t * 0.35) + inColor.g * 9), big = max(1.0, inColor.r);
        float limit = 1 - 0.22 / big, e = r + (n - 0.5) * 0.9 / big, w = fwidth(e) + 0.01;
        a = smoothstep(limit + w, limit - w, e) * smoothstep(1.0, 0.97, r);
        float shine = smoothstep(0.66, 0.70, rip), rim = smoothstep(limit - 0.16 / big, limit - 0.02 / big, e); // broad highlights and a rounded edge
        c = vec3(0.010, 0.040, 0.120) + vec3(0.10, 0.22, 0.42) * shine + vec3(0.10, 0.24, 0.48) * rim;
        shine *= 1 / big;
        a *= mix(0.62, 0.45, clamp(big * 0.3 - 0.3, 0, 1)) + 0.25 * max(shine, rim);
        glow = 0.15;
        break; }
    case 14: { // water sheet: like the flame sheet, but smooth, with foam at the front
        float seed = floor(inUv.x * 0.5), l = inUv.x - 2 * seed, w = abs(inUv.y);
        float n = noise(vec2(l * 4 - t * 6.5, inUv.y * 2.6 + seed * 5.1)) * 0.65 + noise(vec2(l * 9 - t * 11, inUv.y * 6 + seed)) * 0.35;
        float body = 1.15 - l * 0.55 - w * w * 0.8 + (n - 0.5) * (0.5 + 0.9 * l);
        body *= smoothstep(0.0, 0.05, l) * smoothstep(1.02, 0.9, l + (n - 0.5) * 0.2) * smoothstep(1.0, 0.8, w);
        float in0 = smoothstep(0.30, 0.35, body), crest = smoothstep(0.56, 0.60, n + l * 0.06) * smoothstep(0.72, 0.66, n + l * 0.06), foam = smoothstep(0.80, 0.85, n + l * 0.26), deep = smoothstep(0.62, 0.70, body);
        c = mix(mix(vec3(0.05, 0.32, 1.10), vec3(0.015, 0.13, 0.75), deep), vec3(0.16, 0.62, 1.55), crest); // smooth bands of blue, white only where it breaks
        c = mix(c, vec3(0.85, 1.35, 1.9), foam) * inColor.rgb;
        a = in0 * mix(0.84, 0.95, max(foam, crest));
        glow = 0.15;
        soft = true;
        break; }
    case 15: { // frost: uv -1..1. g = seed, b = growth
        float r = length(inUv), seed = floor(inColor.g * 97);
        float big = max(1.0, inColor.r); // size in metres: the grain keeps its scale, a large patch just gets more of it
        vec2 p = inUv * max(inColor.r, 0.5);
        vec2 way = inUv / max(r, 1e-3) * big; // walks around the rim without a seam
        float feather = abs(noise(way * 2.3 + seed) * 2 - 1) * 0.6 + abs(noise(way * 6.1 + seed * 3) * 2 - 1) * 0.4, fine = noise(p * 13 + seed), broad = noise(p * 1.7 + seed);
        float rim = 0.55 / big, edge = inColor.b * (1 - rim + rim * 1.3 * feather + (fine - 0.5) * 0.4 * rim);
        float fern = pow(max(0, 1 - abs(noise(p * 3.1 + seed + noise(p * 6.0) * 0.6) * 2 - 1)), 7); // ice flowers
        float outer = smoothstep(edge - rim * 1.5, edge, r);
        a = smoothstep(edge, edge - 0.10 / big, r) * (0.20 + 0.18 * broad + 0.30 * fern + 0.40 * outer * (0.5 + 0.5 * feather) + 0.22 * step(0.74, fine)) * mix(1.0, 0.68, clamp(big * 0.3 - 0.3, 0, 1));
        c = mix(vec3(0.16, 0.36, 0.52), vec3(0.58, 0.84, 1.0), clamp(fern * 0.7 + outer * feather * 0.7 + 0.3 * step(0.74, fine), 0, 1));
        glow = 0;
        break; }
    case 16: case 23: { // arcane beam: v -1..1 across, u in metres. 23: its end, frays the more the lower alpha is
        float d = abs(inUv.y + (noise(vec2(inUv.x * 1.7 - t * 9, 3)) - 0.5) * 0.35);
        float strands = noise(vec2(inUv.x * 2.2 - t * 14, inUv.y * 3)) * 0.6 + noise(vec2(inUv.x * 5 - t * 21, inUv.y * 7)) * 0.4;
        float core = smoothstep(0.16, 0.05, d), mid = smoothstep(0.62, 0.30, d + (strands - 0.5) * 0.7);
        a = max(core, max(mid * 0.85, pow(max(0, 1 - abs(inUv.y)), 2.5) * 0.35));
        c = mix(mix(inColor.rgb * 0.55, inColor.rgb * 1.5, mid), vec3(2.6, 1.5, 2.2), core);
        glow = mix(0.6, 0.25, mid);
        if (inPattern == 23) a *= smoothstep(0.0, 0.30, inColor.a * 1.8 - strands * (1 - inColor.a) * 0.7);
        break; }
    case 17: { // shield of golden panels: uv in metres. rg = where it was struck, b = seconds since, a = strength
        vec2 p = inUv * 1.55, s = vec2(1, 1.7320508), k1 = floor(p / s) * s + s * 0.5, k2 = floor((p - s * 0.5) / s) * s + s;
        vec2 cell = dot(p - k1, p - k1) < dot(p - k2, p - k2) ? k1 : k2, q = abs(p - cell);
        float rim = 0.5 - max(dot(q, normalize(s)), q.x), id = hash12(cell + 3.1);
        float lines = smoothstep(0.055, 0.02, rim), bevel = smoothstep(0.16, 0.05, rim);
        float shimmer = pow(0.5 + 0.5 * sin(t * 1.6 + id * 6.28 + cell.y * 0.9), 6);
        float d = distance(cell / 1.55, inColor.rg), wave = inColor.b < 0.9 ? smoothstep(0.55, 0.0, abs(d - inColor.b * 7)) * (1 - inColor.b / 0.9) : 0;
        a = 0.12 + 0.62 * lines + 0.10 * bevel + 0.20 * shimmer + 0.8 * wave;
        c = vec3(1.35, 0.82, 0.16) * (0.75 + 0.6 * lines + 0.5 * shimmer) + vec3(2.6, 1.9, 0.8) * wave;
        glow = 0.45;
        break; }
    case 18: { // cold breath: soft streaks. u = 2 * seed + 0..1 along
        float seed = floor(inUv.x * 0.5), l = inUv.x - 2 * seed, w = abs(inUv.y);
        float bend = sin(l * 7 - t * 5 + seed * 2.0) * 0.16 * l; // thin lines of wind, hardly any cloud: the snow in it has to be seen
        float n = noise(vec2(l * 1.6 - t * 4.2, (inUv.y + bend) * 7.5 + seed * 4.3)), haze = noise(vec2(l * 3 - t * 2.6, inUv.y * 2 + seed));
        float wind = smoothstep(0.58, 0.72, n);
        a = (0.13 + 0.16 * haze + 0.62 * wind) * smoothstep(0.0, 0.1, l) * smoothstep(1.0, 0.6, l + (n - 0.5) * 0.3) * smoothstep(1.0, 0.6, w);
        c *= 0.75 + 0.75 * wind;
        glow = 0.25;
        soft = true;
        break; }
    case 20: { // water shield: u = angle, v = height in metres. Waves run around it
        float g = inUv.x * 3.0, wave = sin(g + t * 2.6) * 0.09 + sin(g * 2.0 - t * 1.7) * 0.05; // whole numbers of waves: no seam
        float band = fract((inUv.y + wave) * 1.9 - t * 0.35), crest = smoothstep(0.80, 0.90, band) * smoothstep(1.0, 0.95, band);
        a = 0.34 + 0.16 * band + 0.6 * crest;
        c = mix(inColor.rgb, vec3(0.65, 1.25, 1.9), crest);
        glow = 0.30;
        break; }
    case 21: { // frost shell: u = angle, v = height in metres. Ice flowers that thin out towards the top
        vec2 p = vec2(cos(inUv.x), sin(inUv.x)) * 1.6 + vec2(0, inUv.y * 1.9);
        float fern = pow(max(0, 1 - abs(noise(p * 2.6 + noise(p * 5.5) * 0.7) * 2 - 1)), 4), fine = noise(p * 11);
        float top = 1.25 + 0.55 * noise(vec2(sin(inUv.x) * 4 + 7, cos(inUv.x) * 4 + 3));
        a = smoothstep(top, top - 0.5, inUv.y) * (0.26 + 0.62 * fern + 0.25 * step(0.72, fine));
        c = inColor.rgb * (0.55 + 0.75 * fern);
        glow = 0.05;
        break; }
    case 19: { // blast wave: v = 0 inside, 1 at the front. u = angle
        float n = noise(vec2(inUv.x * 5, inUv.y * 2 - t * 3)) * 0.6 + noise(vec2(inUv.x * 14, inUv.y * 4 - t * 5)) * 0.4;
        float front = smoothstep(0.80, 0.93, inUv.y) * smoothstep(1.0, 0.985, inUv.y);
        a = max(front, inUv.y * inUv.y * smoothstep(0.35, 0.7, n) * 0.30 * smoothstep(1.0, 0.97, inUv.y)); // what lies inside belongs to the sign of the element
        c = mix(c, c * 1.4 + 0.10, front);
        glow = 0.55;
        break; }
    case 11: a = pow(max(0, 1 - inUv.y), 2); glow = 0.7; break; // halo: v = 0 bright, 1 gone
    case 10: { // rune circle: uv -1..1
        float r = length(inUv), g = atan(inUv.y, inUv.x) / 6.2831853;
        float w = fwidth(r) + 0.003;
        a = smoothstep(w, 0.0, abs(r - 0.95) - 0.012) + 0.45 * smoothstep(w, 0.0, abs(r - 0.72) - 0.005);
        vec2 cell = vec2(fract(g * 18), (r - 0.835) / 0.09), id = vec2(floor(g * 18), 3);
        if (abs(cell.y) < 1) { // strokes on a 3 x 3 grid per sign
            vec2 k = vec2(cell.x * 1.5 - 0.25, cell.y * 0.5 + 0.5) * 3;
            vec2 e = floor(k), o = fract(k) - 0.5;
            float h = hash12(e + id * 13.0);
            if (k.x > 0 && k.x < 3) a += (h < 0.36 ? step(abs(o.x), 0.17) : h < 0.7 ? step(abs(o.y), 0.17) : 0.0);
        }
        a = min(a, 1) * (0.65 + 0.35 * sin(t * 0.8 + g * 12.566));
        glow = 0.8;
        break; }
    }
    a *= inColor.a;
    if ((inPatternAndFlag & 64) != 0) a *= smoothstep(0.498, 0.503, textureLod(textures[GROUND_TEXTURE], inGround / scene.ground.xy * 0.5 + 0.5, 0).a); // not over a hole
    if (soft || inPattern == 5 || (inPattern >= 25 && inPattern <= 29 && (inPatternAndFlag & 64) == 0))
        for (int k = 0; k < 16 && scene.bodies[k].z > 0; ++k) a *= overBody(scene.bodies[k], gl_FragCoord.xy);
    if (soft) a *= clamp((linearDepth(texture(depthTex, gl_FragCoord.xy * scene.viewport.zw).r) - linearDepth(gl_FragCoord.z)) / 0.5 + 0.2, 0, 1);
    outColor = vec4(c * a, a * (1 - glow));
}
