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
    float bias = (kFine != 0 ? 0.0010 : 0.0008) + 0.0018 * (1 - ndl);
    float s = 0;
    if (kFine == 0) {
        for (int i = 0; i < 4; ++i) s += texture(shadowMap, vec3(uv + (vec2(i & 1, i >> 1) - 0.5) * texel, p.z - bias));
        return s / 4;
    }
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) s += texture(shadowMap, vec3(uv + vec2(x, y) * texel * 1.7, p.z - bias));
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

// Distance to the nearest crack between drifting plates, and a number for the plate
vec2 plates(vec2 p) {
    vec2 i = floor(p), f = p - i;
    float a = 9, b = 9, id = 0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            vec2 c = vec2(x, y);
            float h = hash12(i + c);
            vec2 d = c + 0.5 + 0.38 * vec2(sin(h * 40 + scene.params.x * 0.23), cos(h * 71 + scene.params.x * 0.19)) - f;
            float l = dot(d, d);
            if (l < a) b = a, a = l, id = h;
            else if (l < b) b = l;
        }
    return vec2(sqrt(b) - sqrt(a), id);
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
    float shine = 0, hard = 16; // highlights: how strong and how small
    vec3 shineTint = vec3(1);
    // Flat shading: one normal per triangle, from the screen-space derivatives of the position.
    vec3 n = cross(dFdx(inWorld), dFdy(inWorld));
    n = dot(n, n) > 1e-20 ? normalize(n) : vec3(0, 1, 0); // tiny triangles have no measurable slope
    if (dot(n, scene.camPos.xyz - inWorld) < 0) n = -n;

    if ((flags & FLAG_ABYSS) != 0) {
        vec2 p = inWorld.xz;
        float t = scene.params.x, haze = smoothstep(scene.camUp.w, scene.camUp.w + 65, length(scene.camPos.xyz - inWorld)); // like the scenery
        if (param < 0.5) { // nothing but slow mist
            float m = noise2(p * 0.16 + vec2(t * 0.09, t * 0.05)) * 0.65 + noise2(p * 0.45 - vec2(t * 0.12, t * 0.04)) * 0.35;
            outColor = vec4(mix(inst.tint.rgb * (0.25 + 1.5 * smoothstep(0.35, 0.8, m)), scene.skyBottom.rgb, haze), 1);
            return;
        }
        // Lava: plates of dark crust drift on a glowing melt. Close to the bank it is too hot for any crust
        float shore = (0.5 - texture(textures[GROUND_TEXTURE], p / scene.ground.xy * 0.5 + 0.5).a) * 8;
        float heat = noise2(p * 0.22 + vec2(t * 0.05, -t * 0.03)); // open places wander about
        vec2 plate = plates(p * 0.62 + vec2(t * 0.030, t * 0.045) + 0.35 * vec2(noise2(p * 1.3), noise2(p * 1.3 + 9.0)));
        float open_ = 0.06 + 0.14 * smoothstep(0.55, 0.85, heat) + 0.26 * exp(-max(shore - 0.1, 0.0) * 4.0);
        float crust = smoothstep(open_, open_ + 0.09, plate.x), pulse = 0.88 + 0.12 * sin(t * 1.3 + plate.y * 6.0);
        vec3 melt = mix(vec3(1.05, 0.14, 0.012), vec3(1.7, 0.50, 0.05), smoothstep(open_, 0.0, plate.x) * 0.55 + 0.45 * noise2(p * 0.9 - t * 0.12)) * pulse;
        vec3 skin = vec3(0.150, 0.028, 0.016) * (0.55 + 0.9 * plate.y) + vec3(0.55, 0.06, 0.005) * smoothstep(open_ + 0.30, open_ + 0.05, plate.x); // the edges of a plate still glow
        outColor = vec4(mix(mix(melt, skin, crust), scene.skyBottom.rgb, haze), 1);
        return;
    }
    if ((flags & FLAG_GROUND) != 0) {
        vec4 paint = texture(textures[GROUND_TEXTURE], inWorld.xz / scene.ground.xy * 0.5 + 0.5);
        if (paint.a < 0.5) discard;
        albedo = paint.rgb * (0.93 + 0.14 * inUv.x);
        float wide = noise2(inWorld.xz * 0.13 + 3.0) * 0.7 + noise2(inWorld.xz * 0.37) * 0.3; // large, soft patches, so that no area looks like one sheet of paper
        albedo *= mix(vec3(0.80, 0.85, 0.94), vec3(1.18, 1.13, 1.04), smoothstep(0.25, 0.75, wide));
        glow = vec3(0);
        if (kFine != 0) {
            shine = texture(textures[FIELD_TEXTURE], inWorld.xz / scene.ground.xy * 0.5 + 0.5).r;
            hard = mix(14.0, 70.0, shine);
            shine *= 0.8;
        }
        if (scene.ground.z > 0) { // heat of the lava on its banks
            float d = (paint.a - 0.5) * 8;
            glow = vec3(1.5, 0.30, 0.03) * (0.10 * exp(-d * 1.5) + 0.35 * exp(-d * 9.0)) * (0.85 + 0.15 * sin(scene.params.x * 1.3 + inWorld.x * 0.4)) * texture(textures[FIELD_TEXTURE], inWorld.xz / scene.ground.xy * 0.5 + 0.5).b;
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
            if (inst.tint.a > 1.5) cloth = hi - lo > hi * 0.4; // everything that has a colour
            if (cloth) albedo = inst.tint.rgb * clamp(0.35 + hi * 2.2, 0.0, 1.25);
        } else {
            albedo = mix(albedo, albedo * inst.tint.rgb, inst.tint.a);
        }
        if ((flags & FLAG_FROZEN) != 0) albedo = mix(vec3(0.45, 0.8, 1.0), albedo, 0.58);
    }
    float foam = 0; // white lines on water
    if ((flags & FLAG_WATER) != 0) {
        const vec2 p = inWorld.xz, uv = p / scene.ground.xy * 0.5 + 0.5;
        const float t = scene.params.x;
        const bool deep = (flags & FLAG_BELOW) != 0; // the bottom of a hole
        const float inside = deep ? (0.5 - texture(textures[GROUND_TEXTURE], uv).a) * 8 : (0.5 - texture(textures[FIELD_TEXTURE], uv).g) * 8; // from the shore
        // Slow waves, and rings around whoever wades and wherever something fell in
        const float e = 0.12;
        vec2 q = p * 0.9 + vec2(t * 0.22, t * 0.13), r = p * 2.1 - vec2(t * 0.30, -t * 0.21);
        float a = noise2(q), b = noise2(r);
        vec2 slope = vec2(noise2(q + vec2(e, 0)) - a, noise2(q + vec2(0, e)) - a) * 0.9 + vec2(noise2(r + vec2(e, 0)) - b, noise2(r + vec2(0, e)) - b) * 0.55;
        if (!deep)
            for (int i = 0; i < int(scene.ground.w); ++i) {
                vec2 d = p - scene.movers[i].xz;
                float l = length(d);
                if (l > 2.6) continue;
                float w = sin(l * 8.5 - t * 6.5), k = exp(-l * 1.3) * smoothstep(0.35, 0.7, l);
                slope += d / max(l, 0.05) * w * k * 0.30;
                foam += smoothstep(0.72, 1.0, w) * k * 1.1;
            }
        for (int i = 0; i < 6; ++i) {
            vec4 s = scene.ripples[i];
            if (s.w <= 0) break;
            vec2 d = p - s.xy;
            float l = length(d), front = s.z * 3.4, k = exp(-abs(l - front) * 2.6) * s.w * max(0.0, 1 - s.z / 1.5), w = sin((l - front) * 9.0);
            slope += d / max(l, 0.05) * w * k * 0.45;
            foam += smoothstep(0.55, 1.0, w) * k;
        }
        const float lap = inside + (noise2(p * 1.1 + t * 0.12) - 0.5) * 0.30 + 0.05 * sin(t * 1.1 + noise2(p * 0.6) * 9.0);
        if (!deep && lap < 0) discard;
        // Bright lines where waves meet, like light on the bottom of a pool
        const float line = smoothstep(0.085, 0.0, abs(a + 0.5 * b - noise2(p * 1.1 + vec2(-t * 0.28, t * 0.35) + 7.0) - 0.5 * noise2(p * 2.9 + vec2(t * 0.33, -t * 0.4))));
        const float depth = smoothstep(0.0, deep ? 1.2 : 2.0, inside);
        if (deep) albedo = mix(inst.tint.rgb * 1.8, inst.tint.rgb * 0.7, depth) * (0.8 + 0.4 * a) + inst.tint.rgb * line * 1.6;
        else {
            vec3 bed = texture(textures[GROUND_TEXTURE], uv + slope * 0.10 / scene.ground.xy).rgb;
            vec3 hue = inst.tint.rgb / max(max(inst.tint.r, max(inst.tint.g, inst.tint.b)), 1e-3);
            albedo = mix(bed * mix(vec3(1), hue, 0.35 + 0.5 * depth), inst.tint.rgb * (0.75 + 0.5 * a), 0.10 + 0.62 * depth);
            albedo += (hue * 0.10 + 0.02) * line * (0.35 + 0.65 * depth);
        }
        foam += smoothstep(0.075, 0.02, abs(lap - 0.05)) * 0.6 * (0.45 + 0.55 * smoothstep(0.3, 0.6, noise2(p * 1.9 + t * 0.1)));
        albedo = mix(albedo, vec3(0.62, 0.78, 0.84), clamp(foam, 0.0, 1.0) * (deep ? 0.35 : 0.6));
        n = normalize(vec3(-slope.x, 1, -slope.y));
        shine = 1.1, hard = 90;
    }
    if ((flags & FLAG_FROST) != 0) {
        float rime = smoothstep(0.15, 0.75, n.y * 0.7 + noise3(inLocal * 5.0) * 0.7);
        albedo = mix(albedo, vec3(0.55, 0.80, 0.95), rime * ((flags & FLAG_CHARACTER) != 0 ? 0.30 : 0.72)); // a wizard keeps the team colour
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
    // Materials: stone is dull and weathered, metal mirrors, ice glows from within, cloth catches the light at its edges
    const bool stone = (flags & FLAG_STONE) != 0, metal = (flags & FLAG_METAL) != 0, ice = (flags & FLAG_ICE) != 0, cloth_ = (flags & FLAG_CLOTH) != 0;
    if (stone && kFine != 0) {
        float grain = noise3(inWorld * vec3(1.3, 2.6, 1.3));
        albedo *= 0.88 + 0.16 * smoothstep(0.36, 0.42, grain) + 0.10 * smoothstep(0.62, 0.66, grain); // three tones with clear borders
        albedo *= mix(0.62, 1.0, smoothstep(-0.05, 0.75, inWorld.y + grain * 0.35)) * (0.94 + 0.14 * max(n.y, 0.0));   // damp at the foot, lighter on top
        shine = 0.16, hard = 10;
    } else if (metal) shine = 1.2, hard = 26, shineTint = albedo * 1.5 + 0.12;
    else if (ice) shine = 1.0, hard = 40;
    vec3 toEye = scene.camPos.xyz - inWorld;
    float eyeDistance = length(toEye);
    vec3 v = toEye / eyeDistance;
    float ndl = max(dot(n, -scene.sunDir.xyz), 0);
    float shadow = ndl > 0 ? shadowAt(inWorld + n * 0.03, ndl) : 0;
    // Sides that look away from the sky are clearly darker, and what lies in the shadow is cooler than what the light reaches
    float lit = ndl * shadow;
    vec3 light = scene.ambient.rgb * (0.66 + 0.44 * n.y) * mix(vec3(0.90, 0.97, 1.14), vec3(1.06, 1.01, 0.94), smoothstep(0.0, 0.7, lit)) + scene.sunColor.rgb * lit * 0.56;
    bool character = (flags & FLAG_CHARACTER) != 0;
    vec3 gleam = vec3(0); // light that is thrown back like by a mirror
    if (shine > 0) gleam = scene.sunColor.rgb * shadow * 0.30 * pow(max(dot(n, normalize(v - scene.sunDir.xyz)), 0), hard);
    if (character) light += scene.character.rgb;

    // Spell lights and torches near this part of the screen
    ivec2 tile = ivec2(gl_FragCoord.xy * scene.viewport.zw * scene.grid.xy);
    uvec2 mask = lightTiles[tile.y * int(scene.grid.x) + tile.x];
    vec3 scatter = vec3(0), own = light;
    light = vec3(0);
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
                    if (shine > 0 && kFine != 0) gleam += l.color.rgb * f * 0.55 * pow(max(dot(n, normalize(v - d / max(dist, 1e-3))), 0), hard);
                }
            }
            // Mist lit by the light: brightest where the view ray passes closest to it
            float t = clamp(dot(l.posRadius.xyz - scene.camPos.xyz, -v), 0.0, eyeDistance);
            scatter += l.color.rgb * falloff(distance(scene.camPos.xyz - v * t, l.posRadius.xyz) * 1.15, r);
        }
    }
    if (!character) { // many spells in one place: the ground keeps its drawing and its colour instead of turning white
        float peak = max(light.r, max(light.g, light.b));
        if (peak > 0.9) light *= (0.9 + 1.1 * (1 - exp(-(peak - 0.9) * 0.55))) / peak;
        float mist = max(scatter.r, max(scatter.g, scatter.b));
        if (mist > 1.5) scatter *= (1.5 + 1.5 * (1 - exp(-(mist - 1.5) * 0.4))) / mist;
    }
    light += own;
    if (character) { // in the middle of a fight the colour of the robe still has to be seen: no burning out, and coloured light only colours half
        float peak = max(light.r, max(light.g, light.b));
        light = mix(light, vec3(dot(light, vec3(0.33))), 0.45 * smoothstep(0.6, 2.0, peak));
        if (peak > 1.3) light *= (1.3 + 0.9 * (1 - exp(-(peak - 1.3) * 0.5))) / peak;
        scatter *= 0.45;
    }
    vec3 color = albedo * light + gleam * shineTint * shine;
    float facing = max(dot(n, v), 0);
    if ((flags & FLAG_WATER) != 0) color += (scene.skyBottom.rgb * 1.6 + scene.sunColor.rgb * 0.05) * pow(1 - facing, 3) * 0.9; // the sky in it
    if (metal) { // mirrors a dark ground and a pale sky
        vec3 m = reflect(-v, n);
        color += shineTint * (scene.ambient.rgb * 1.6 + scene.sunColor.rgb * 0.10) * smoothstep(0.10, 0.75, m.y);
    }
    if (ice) color += albedo * (light * 0.55 + scene.ambient.rgb) * (0.25 + 1.3 * pow(1 - facing, 2.0));
    if (cloth_) color += albedo * light * 0.65 * pow(1 - facing, 2.0);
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
    if (scene.skyTop.w > 0) { // a wave in the mist. What glows by itself still shows
        float far = length(inWorld.xz - vec2(scene.sunDir.w, scene.sunColor.w)) + (cloud - 0.5) * 3.0;
        float hide = smoothstep(scene.skyTop.w * 0.62, scene.skyTop.w * 1.05, far);
        color = mix(color, scene.fog.rgb * (0.35 + 1.15 * cloud) + vec3(0.004, 0.007, 0.010), hide * 0.97);
    }
    // Fade the far scenery into the sky
    color = mix(color, scene.skyBottom.rgb, smoothstep(scene.camUp.w, scene.camUp.w + 65, eyeDistance));
    outColor = vec4(color + glow, 1);
}
