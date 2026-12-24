#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;
void main() {
    vec4 p = scene.invViewProj * vec4(inUv * 2 - 1, 1, 1);
    vec3 dir = normalize(p.xyz / p.w - scene.camPos.xyz);
    outColor = vec4(mix(scene.skyBottom.rgb, scene.skyTop.rgb, smoothstep(-0.1, 0.5, dir.y)), 1);
}
