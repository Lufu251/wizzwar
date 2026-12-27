#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

void main() {
    vec4 p = scene.invViewProj * vec4(inUv * 2 - 1, 1, 1);
    vec3 dir = normalize(p.xyz / p.w - scene.camPos.xyz);
    vec3 col = mix(scene.skyBottom.rgb, scene.skyTop.rgb, smoothstep(-0.1, 0.5, dir.y));
    if (dir.y > 0.01) { // only the menu and free cameras ever see this
        vec3 moonDir = normalize(vec3(-scene.sunDir.x, max(-scene.sunDir.y * 0.42, 0.22), -scene.sunDir.z)); // lower than its light comes from, so that it is in the picture
        vec3 light = scene.sunColor.rgb / max(max(scene.sunColor.r, scene.sunColor.g), max(scene.sunColor.b, 0.001));
        float near_ = dot(dir, moonDir), dark = 1 - smoothstep(0.05, 0.25, dot(col, vec3(0.33)));
        // Clouds in bands, lit from behind near the moon
        vec2 q = dir.xz / (dir.y + 0.22) * 1.6 + vec2(scene.params.x * 0.012, 0);
        float c = noise2(q) * 0.55 + noise2(q * 2.1 + 7.0) * 0.30 + noise2(q * 4.3 + 3.0) * 0.15;
        c = smoothstep(0.48, 0.78, c) * smoothstep(0.01, 0.16, dir.y);
        // Stars
        vec2 s = vec2(atan(dir.z, dir.x) * 46.0, asin(dir.y) * 46.0), cell = floor(s);
        float r = hash12(cell);
        vec2 at = cell + 0.25 + 0.5 * vec2(hash12(cell + 3.1), hash12(cell + 8.7));
        float star = step(0.90, r) * smoothstep(0.05 + 0.07 * fract(r * 57.0), 0.0, length((s - at) * vec2(cos(asin(dir.y)), 1))) * (0.7 + 0.3 * sin(scene.params.x * (1 + 2 * fract(r * 91.0)) + r * 40.0));
        col += vec3(0.75, 0.85, 1.0) * star * dark * (1 - c) * smoothstep(0.02, 0.2, dir.y) * 0.9;
        float disc = smoothstep(0.99855, 0.99885, near_);
        col += light * (0.10 * pow(max(near_, 0.0), 12.0) + 0.28 * pow(max(near_, 0.0), 220.0)) * (1 - 0.4 * c);
        vec2 spot = (dir - moonDir).xy * 34.0;
        col = mix(col, light * (1.25 - 0.35 * smoothstep(0.45, 0.65, noise2(spot + 4.0))), disc * (1 - 0.75 * c));
        col = mix(col, scene.skyBottom.rgb * 1.25 + light * 0.10 * pow(max(near_, 0.0), 6.0), c * 0.65);
    }
    outColor = vec4(col, 1);
}
