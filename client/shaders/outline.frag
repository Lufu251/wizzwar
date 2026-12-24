#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(set = 1, binding = 0) uniform sampler2D depthTex;
layout(set = 2, binding = 0) uniform sampler2D ao;
layout(push_constant) uniform Push { float aoStrength; } push;
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

float linearDepth(vec2 uv) {
    float d = texture(depthTex, uv).r, n = scene.params.y, f = scene.params.z;
    return n * f / (f - d * (f - n));
}
void main() {
    vec2 px = scene.viewport.zw * max(1.0, scene.viewport.y / 1080.0);
    float c = linearDepth(inUv);
    if (c > 90) { outColor = vec4(0); return; }
    float l = linearDepth(inUv - vec2(px.x, 0)), r = linearDepth(inUv + vec2(px.x, 0));
    float u = linearDepth(inUv - vec2(0, px.y)), d = linearDepth(inUv + vec2(0, px.y));
    // Second derivative of depth: zero on flat surfaces at any angle, large at silhouettes.
    float e = max(abs(l + r - 2 * c), abs(u + d - 2 * c));
    float a = smoothstep(0.12, 0.35, e) * scene.params.w;
    float shade = push.aoStrength > 0 ? (1 - texture(ao, inUv).r) * push.aoStrength : 0;
    outColor = vec4(vec3(0.008, 0.006, 0.02) * a, 1 - (1 - a) * (1 - shade));
}
