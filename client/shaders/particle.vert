#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) out vec2 outUv;
layout(location = 1) flat out uint outIndex;
layout(location = 2) flat out vec3 outLight;
layout(location = 3) flat out uvec2 outBodies; // the wizards behind it, at most two. 16 = none
void main() {
    uint i = gl_VertexIndex / 6;
    vec2 corners[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
    vec2 c = corners[gl_VertexIndex % 6];
    Particle p = particles[i];
    float s = sin(p.rotation), k = cos(p.rotation);
    vec2 o = c * vec2(1, p.stretch);
    o = vec2(o.x * k - o.y * s, o.x * s + o.y * k) * p.size;
    outUv = c;
    outIndex = i;
    outLight = vec3(1);
    if (p.lit > 0) {
        outLight = scene.ambient.rgb + scene.sunColor.rgb * 0.22;
        for (int k = 0; k < int(scene.grid.z); ++k) {
            float d = distance(lights[k].posRadius.xyz, p.pos);
            if (d < lights[k].posRadius.w) outLight += lights[k].color.rgb * falloff(d, lights[k].posRadius.w) * 0.8;
        }
    }
    if (p.shape == 101) outLight = mix(vec3(dot(outLight, vec3(0.3333))), outLight, 0.45); // steam stays grey next to an arcane beam
    float peak = max(outLight.r, max(outLight.g, outLight.b)); // right next to a light it would burn out
    if (p.lit > 0 && peak > 0.9) outLight *= (0.9 + 0.9 * (1 - exp(-(peak - 0.9) * 0.5))) / peak;
    gl_Position = scene.viewProj * vec4(p.pos + scene.camRight.xyz * o.x + scene.camUp.xyz * o.y, 1);
    outBodies = uvec2(16);
    if (p.shape == 100 || p.shape == 101 || p.shape == 103 || p.shape == 104) {
        vec4 mid = scene.viewProj * vec4(p.pos, 1), top = scene.viewProj * vec4(p.pos + scene.camUp.xyz * p.size * max(1.0, p.stretch), 1);
        vec2 at = (mid.xy / mid.w * 0.5 + 0.5) * scene.viewport.xy;
        float reach = distance(at, (top.xy / top.w * 0.5 + 0.5) * scene.viewport.xy);
        for (uint k = 0; k < 16 && scene.bodies[k].z > 0; ++k)
            if (distance(at, scene.bodies[k].xy) < reach + scene.bodies[k].w * 1.35) {
                if (outBodies.x == 16) outBodies.x = k;
                else { outBodies.y = k; break; }
            }
    }
}
