#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec3 inWorld;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec3 inNormal;
layout(location = 3) flat in uint inInstance;
layout(location = 4) in vec3 inLocal;
layout(location = 0) out vec4 outColor;
// Each pipeline draws one kind of surface, so that the rest of this shader costs it nothing. See MeshKind in renderer.cpp
layout(constant_id = 0) const uint kPossible = ~0u; // flags that its instances can have
layout(constant_id = 1) const uint kAlways = 0;     // flags that all of them have
layout(constant_id = 2) const uint kFine = 1;       // GraphicsOptions::fine

float shadowAt(vec3 world, float ndl) {
    vec4 p = scene.lightViewProj * vec4(world, 1);
    vec2 uv = p.xy * 0.5 + 0.5;
    if (any(lessThan(uv, vec2(0))) || any(greaterThan(uv, vec2(1)))) return 1;
    float texel = 1.0 / float(textureSize(shadowMap, 0).x);
    float bias = 0.0008 + 0.0015 * (1 - ndl);
    float s = 0;
    if (kFine == 0) {
        for (int i = 0; i < 4; ++i) s += texture(shadowMap, vec3(uv + (vec2(i & 1, i >> 1) - 0.5) * texel, p.z - bias));
        return s / 4;
    }
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) s += texture(shadowMap, vec3(uv + vec2(x, y) * texel, p.z - bias));
    return s / 9;
}

// Shadow of a spell light. Its map holds the four horizontal directions; straight up and down is always lit.
float spellShadow(int slot, vec3 d, float radius) {
    float ax = abs(d.x), az = abs(d.z), m = max(ax, az);
    float steep = smoothstep(0.42, 0.68, abs(d.y) / max(length(d.xz), 1e-3)); // fades out in a circle, not in the square of the map
    if (steep >= 1 || m < 0.2) return 1;
    int face = ax >= az ? (d.x > 0 ? 0 : 1) : (d.z > 0 ? 2 : 3);
    float side = face == 0 ? d.z : face == 1 ? -d.z : face == 2 ? -d.x : d.x;
    vec2 uv = vec2(side, d.y) / m * 0.5 + 0.5;
    const float n = 0.2;
    float z = radius * (m - n) / ((radius - n) * m) - 0.0035;
    float texel = 1.0 / float(textureSize(spellShadows, 0).x), s = 0;
    vec2 base = (vec2(face, slot) + clamp(uv, 0.01, 0.99)) * 0.25;
    for (int i = 0; i < 4; ++i) s += texture(spellShadows, vec3(base + (vec2(i & 1, i >> 1) * 2 - 1) * texel * 0.9, z));
    return mix(s * 0.25, 1.0, steep);
}

void main() {
    Instance inst = instances[inInstance];
    const uint flags = (inst.misc.z & kPossible) | kAlways;
    float param = uintBitsToFloat(inst.misc.w);
    if ((flags & FLAG_PROP) != 0 && inWorld.y > 0.3) { // the foot of the wall stays, so that everyone sees where it stands
        for (int i = 0; i < int(scene.safeZone.y); ++i) {
            vec3 to = scene.peek[i].xyz - scene.camPos.xyz, d = inWorld - scene.camPos.xyz;
            float len = length(to), along = dot(d, to) / len;
            if (along > len - 0.5 || along <= 0) continue; // behind the wizard, or behind the camera
            float off = length(d - to / len * along) / (scene.peek[i].w * along / len);
            const float bayer[16] = float[](0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5);
            ivec2 p = ivec2(gl_FragCoord.xy) & 3;
            if (off < 0.78 + 0.28 * (bayer[p.y * 4 + p.x] + 0.5) / 16) discard;
        }
    }
    vec3 albedo;
    vec3 glow = inst.glow.rgb;
    // Flat shading: one normal per triangle, from the screen-space derivatives of the position.
    vec3 n = cross(dFdx(inWorld), dFdy(inWorld));
    n = dot(n, n) > 1e-20 ? normalize(n) : vec3(0, 1, 0); // tiny triangles have no measurable slope
    if (dot(n, scene.camPos.xyz - inWorld) < 0) n = -n;

    if ((flags & FLAG_ABYSS) != 0) {
        vec2 p = inWorld.xz;
        float t = scene.params.x;
        if (param < 0.5) { // nothing but slow mist
            float m = noise2(p * 0.16 + vec2(t * 0.09, t * 0.05)) * 0.65 + noise2(p * 0.45 - vec2(t * 0.12, t * 0.04)) * 0.35;
            outColor = vec4(inst.tint.rgb * (0.25 + 1.5 * smoothstep(0.35, 0.8, m)), 1);
            return;
        }
        // Lava: dark crusts drift on a glowing melt
        vec2 flow = p * 0.55 + vec2(t * 0.05, t * 0.08);
        flow += 0.6 * vec2(noise2(p * 0.7 + t * 0.10), noise2(p * 0.7 - t * 0.08 + 9.0));
        float a = abs(noise2(flow) - 0.5) + 0.45 * abs(noise2(flow * 2.7 + 3.0) - 0.5);
        float crust = smoothstep(0.10, 0.26, a), pulse = 0.85 + 0.15 * sin(t * 1.3 + noise2(p * 0.3) * 6.0);
        outColor = vec4(mix(vec3(1.7, 0.50, 0.05) * pulse, vec3(0.20, 0.020, 0.008), crust) * (0.8 + 0.4 * noise2(p * 0.2 - t * 0.05)), 1);
        return;
    }
    if ((flags & FLAG_GROUND) != 0) {
        vec4 paint = texture(textures[GROUND_TEXTURE], inWorld.xz / scene.ground.xy * 0.5 + 0.5);
        if (paint.a < 0.5) discard;
        albedo = paint.rgb * (0.93 + 0.14 * inUv.x);
        glow = vec3(0);
        if (scene.ground.z > 0) { // heat of the lava on its banks
            float d = (paint.a - 0.5) * 8;
            glow = vec3(1.5, 0.30, 0.03) * (0.10 * exp(-d * 1.5) + 0.35 * exp(-d * 9.0)) * (0.85 + 0.15 * sin(scene.params.x * 1.3 + inWorld.x * 0.4));
        }
    } else if ((flags & FLAG_PAINTED) != 0) {
        albedo = inNormal;
        glow = vec3(0);
        if ((flags & FLAG_FOLIAGE) != 0) n = normalize(vec3(n.x * 0.35, 1, n.z * 0.35));
    } else {
        albedo = texture(textures[nonuniformEXT(inst.misc.x)], inUv).rgb;
        if ((flags & FLAG_RECOLOR) != 0) {
            float hi = max(albedo.r, max(albedo.g, albedo.b)), lo = min(albedo.r, min(albedo.g, albedo.b));
            bool cloth = albedo.b > albedo.g * 1.15 && albedo.b > albedo.r * 0.35 && hi - lo > hi * 0.25; // purple and magenta cells
            if (cloth) albedo = inst.tint.rgb * clamp(0.35 + hi * 2.2, 0.0, 1.25);
        } else {
            albedo = mix(albedo, albedo * inst.tint.rgb, inst.tint.a);
        }
        if ((flags & FLAG_FROZEN) != 0) albedo = mix(vec3(0.45, 0.8, 1.0), albedo, 0.45);
    }
    if ((flags & FLAG_FROST) != 0) {
        float rime = smoothstep(0.15, 0.75, n.y * 0.7 + noise3(inLocal * 5.0) * 0.7);
        albedo = mix(albedo, vec3(0.55, 0.80, 0.95), rime * ((flags & FLAG_CHARACTER) != 0 ? 0.42 : 0.72)); // a wizard keeps the team colour
    }
    if ((flags & FLAG_WET) != 0) albedo *= 0.62;
    if ((flags & FLAG_DISSOLVE) != 0) {
        float d = noise3(inLocal * 7.0) * 0.75 + noise3(inLocal * 17.0) * 0.25 - param;
        if (d < 0) discard;
        glow = inst.glow.rgb * smoothstep(0.09, 0.0, d) * step(0.001, param);
    }
    if ((flags & FLAG_FISSURE) != 0) {
        float c = abs(noise3(inLocal * 3.1 + 4.0) - 0.5) + abs(noise3(inLocal * 6.7) - 0.5) * 0.35;
        glow += vec3(3.4, 1.05, 0.16) * smoothstep(0.085, 0.015, c) * param;
    }
    if ((flags & FLAG_UNLIT) != 0) {
        outColor = vec4(albedo + glow, 1);
        return;
    }
    vec3 toEye = scene.camPos.xyz - inWorld;
    float eyeDistance = length(toEye);
    vec3 v = toEye / eyeDistance;
    float ndl = max(dot(n, -scene.sunDir.xyz), 0);
    float shadow = ndl > 0 ? shadowAt(inWorld + n * 0.03, ndl) : 0;
    vec3 light = scene.ambient.rgb * (0.75 + 0.35 * n.y) + scene.sunColor.rgb * ndl * shadow * 0.45;
    bool character = (flags & FLAG_CHARACTER) != 0;
    if (character) light += scene.character.rgb;

    // Spell lights and torches near this part of the screen
    ivec2 tile = ivec2(gl_FragCoord.xy * scene.viewport.zw * scene.grid.xy);
    uvec2 mask = lightTiles[tile.y * int(scene.grid.x) + tile.x];
    vec3 scatter = vec3(0);
    for (int w = 0; w < 2; ++w) {
        uint bits = mask[w];
        while (bits != 0u) {
            int i = findLSB(bits);
            bits &= bits - 1u;
            Light l = lights[w * 32 + i];
            vec3 d = inWorld - l.posRadius.xyz;
            float dist = length(d), r = l.posRadius.w;
            if (dist < r) {
                float k = (dot(n, -d) / max(dist, 1e-3) + 0.25) / 1.25; // soft terminator, suits the chunky shapes
                if (k > 0) {
                    float f = falloff(dist, r) * k;
                    if (l.color.a >= 0) f *= spellShadow(int(l.color.a), d + n * 0.05, r);
                    light += l.color.rgb * f;
                }
            }
            // Mist lit by the light: brightest where the view ray passes closest to it
            float t = clamp(dot(l.posRadius.xyz - scene.camPos.xyz, -v), 0.0, eyeDistance);
            scatter += l.color.rgb * falloff(distance(scene.camPos.xyz - v * t, l.posRadius.xyz) * 1.15, r);
        }
    }
    vec3 color = albedo * light;
    if ((flags & FLAG_WATER) != 0) { // slow waves: bright lines where two noises meet, and glints of moon and spells
        float t = scene.params.x * 0.35;
        vec2 p = inWorld.xz;
        float a = noise2(p * 0.9 + vec2(t, t * 0.6)) + 0.5 * noise2(p * 2.3 - vec2(t * 1.3, t));
        float b = noise2(p * 1.1 + vec2(-t * 0.8, t) + 7.0) + 0.5 * noise2(p * 2.9 + vec2(t, -t * 1.2));
        float line = smoothstep(0.10, 0.0, abs(a - b));
        color = color * (0.75 + 0.35 * a) + (albedo * 1.6 + 0.03) * light * line * 0.8 + light * 0.05 * smoothstep(1.15, 1.35, a);
    }
    if ((flags & FLAG_WET) != 0) { // running highlights
        float run = noise3(vec3(inLocal.x * 7, inLocal.y * 2.5 + scene.params.x * 1.6, inLocal.z * 7));
        color += vec3(0.45, 0.70, 1.0) * (pow(max(dot(reflect(-v, n), -scene.sunDir.xyz), 0), 8) * 0.9 + smoothstep(0.62, 0.70, run) * 0.22) * (0.25 + light);
    }
    if (character) { // rim, so that wizards stand out from the floor
        float rim = pow(max(1 - max(dot(n, v), 0), 0), 2.5) * (0.6 + 0.4 * n.y);
        color += mix(vec3(0.75, 0.85, 1.0), inst.tint.rgb, 0.35) * rim * scene.character.w;
    }

    // Mist: thick near the ground, slowly drifting
    vec2 drift = vec2(scene.params.x * scene.fog2.z, scene.params.x * scene.fog2.z * 0.4);
    float cloud = noise2(inWorld.xz * scene.fog2.w + drift) * 0.65 + noise2(inWorld.xz * scene.fog2.w * 2.7 - drift * 1.6) * 0.35;
    float amount = scene.fog.a * exp(-max(inWorld.y, 0.0) * scene.fog2.x) * smoothstep(0.25, 0.8, cloud) / max(v.y, 0.3);
    amount = 1 - exp(-amount);
    if (character) amount *= 0.35;
    color = mix(color, scene.fog.rgb, amount) + scatter * scene.fog2.y * (0.35 + amount);

    float d = length(inWorld.xz);
    if (scene.safeZone.x > 0) { // outside of the shrinking circle
        float edge = length(inWorld.xz - scene.safeZone.zw) - scene.safeZone.x, outside = smoothstep(-0.05, 0.15, edge);
        float stripes = 0.5 + 0.5 * sin((inWorld.x + inWorld.z) * 1.6 + scene.params.x * 1.2);
        color = mix(color, color * vec3(0.62, 0.36, 0.72) + vec3(0.030, 0.002, 0.050) * (0.35 + smoothstep(0.35, 0.65, stripes)), outside);
        color += vec3(1.6, 0.3, 1.9) * smoothstep(0.35, 0.0, abs(edge)) * step(inWorld.y, 0.3);
    }
    // Fade the far scenery into the sky
    color = mix(color, scene.skyBottom.rgb, smoothstep(scene.camUp.w, scene.camUp.w + 65, eyeDistance));
    outColor = vec4(color + glow, 1);
}
