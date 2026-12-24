#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
// Ambient occlusion at half resolution: how much of the space above a point is filled by other things.
layout(set = 1, binding = 0) uniform sampler2D depthTex;
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;
vec3 worldAt(vec2 uv) {
    vec4 p = scene.invViewProj * vec4(uv * 2 - 1, texture(depthTex, uv).r, 1);
    return p.xyz / p.w;
}
void main() {
    if (texture(depthTex, inUv).r >= 1) { outColor = vec4(1); return; }
    vec3 p = worldAt(inUv);
    vec2 px = scene.viewport.zw * 2;
    // Take the flatter neighbour on each side, so that edges do not bend the normal
    vec3 r = worldAt(inUv + vec2(px.x, 0)) - p, l = p - worldAt(inUv - vec2(px.x, 0));
    vec3 d = worldAt(inUv + vec2(0, px.y)) - p, u = p - worldAt(inUv - vec2(0, px.y));
    vec3 n = normalize(cross(dot(d, d) < dot(u, u) ? d : u, dot(r, r) < dot(l, l) ? r : l));
    if (dot(n, scene.camPos.xyz - p) < 0) n = -n;
    const float radius = 1.1;
    float dist = distance(scene.camPos.xyz, p), scale = radius * 1.3 / dist;
    vec2 aspect = vec2(scene.viewport.y * scene.viewport.z, 1);
    ivec2 cell = ivec2(gl_FragCoord.xy) & 3;
    float turn = float((cell.x * 4 + cell.y * 7 + cell.x * cell.y * 3) & 15) / 16.0 * 6.2831853;
    float occ = 0;
    const int count = 10;
    for (int i = 0; i < count; ++i) {
        float a = turn + float(i) * 2.399963, k = sqrt((float(i) + 0.5) / float(count));
        vec3 q = worldAt(inUv + vec2(cos(a), sin(a)) * k * scale * aspect) - p;
        float len = length(q);
        occ += max(0, dot(n, q) / max(len, 1e-3) - 0.12) * smoothstep(radius * 1.6, radius * 0.4, len);
    }
    outColor = vec4(clamp(1 - occ / float(count) * 2.1, 0.0, 1.0));
}
