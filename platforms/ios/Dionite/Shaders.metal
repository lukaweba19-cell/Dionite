// ============================================================================
// Dionite — Metal shaders for the snapshot renderer.
//
// The C++ runtime hands us a flat list of DIInstance records (exactly 64 bytes,
// see src/Game/Snapshot.h) grouped into three passes:
//   [0 .. opaque)                   opaque geometry       — alpha blend, depth write
//   [opaque .. opaque+translucent)  translucent geometry  — alpha blend, depth read only
//   [.. end)                        additive geometry     — additive blend, depth read only
//
// Instances are drawn instanced-per-mesh: the vertex buffer holds one primitive
// or a generated model part and the instance buffer supplies position, yaw,
// scale, colour, flags, phase and the surface-atlas texture index in pad0.
//
// Surface art in assets/art is a set of seamless photo-scan PBR pairs (diffuse
// at texture slot N, normal map bound alongside as the second fragment
// texture). Ground is shaded with a dual-scale blend plus macro colour noise so
// tiling does not read as a repeating wallpaper; walls use planar world-space
// mapping. Untextured model geometry gets procedural grain, a wrap diffuse,
// sky/bounce hemisphere ambient, Blinn-Phong specular and a Fresnel sheen, then
// ACES filmic tonemap and gamma. A procedural sky (gradient, sun disc, cloud
// fbm) is drawn first as a full-screen triangle.
// ============================================================================
#include <metal_stdlib>
using namespace metal;

// ---------------------------------------------------------------------------
// Must match DIInstance in src/Game/Snapshot.h — 64 bytes, 4-byte alignment.
// ---------------------------------------------------------------------------
struct Instance {
    float x, y, z;
    float rotY;
    float sx, sy, sz;
    float emissive;
    uint  rgba;     // byte order R,G,B,A in memory
    uint  mesh;     // DIMesh
    uint  flags;    // DI_FLAG_*
    float phase;
    uint  pad0;     // surface-atlas texture index when FLAG_TEXTURED
    float pad1, pad2, pad3;
};

// Must match SceneUniforms in GameRenderer.swift — 208 bytes.
struct Scene {
    float4x4 viewProj;
    float4x4 invViewProj;
    float4   eye;       // xyz camera position, w time
    float4   sun;       // xyz direction toward the sun, w intensity
    float4   sunColor;  // rgb sun colour, w hemisphere ambient
    float4   fog;       // rgb fog colour, w fog density
    float4   post;      // x exposure, y shake, z/w player world X/Z (warm light)
};

#define FLAG_UNLIT     0x2u
#define FLAG_TEXTURED  0x4u
#define FLAG_GROUND_UV 0x8u
#define FLAG_SOFT_DISC 0x10u
#define FLAG_GROUND_SLOPE 0x40u

// 56-byte vertex: pos3, normal3, uv2, rgba4, emissive, material (generated
// models carry baked colour, per-vertex emissive and a material id 0..11;
// primitives supply white + 0 + material 0 for the procedural grain path).
#define MAT_COUNT 11

struct VertexIn {
    float3 position [[attribute(0)]];
    float3 normal   [[attribute(1)]];
    float2 uv       [[attribute(2)]];
    float4 colour   [[attribute(3)]];
    float  emissive [[attribute(4)]];
    float  material [[attribute(5)]];
};

struct VertexOut {
    float4 position [[position]];
    float3 worldPos;
    float3 normal;
    float2 uv;
    float4 colour;
    float  emissive;
    float  phase;
    float  flags;
    float  texIndex;
    float  material;
};

static float3 unpackRGB(uint rgba) {
    return float3(float(rgba & 0xffu),
                  float((rgba >> 8) & 0xffu),
                  float((rgba >> 16) & 0xffu)) * (1.0f / 255.0f);
}

static float unpackAlpha(uint rgba) {
    return float((rgba >> 24) & 0xffu) * (1.0f / 255.0f);
}

// ---------------------------------------------------------------------------
// Noise helpers (procedural variation and sky clouds)
// ---------------------------------------------------------------------------
static float hash21(float2 p) {
    p = fract(p * float2(123.34f, 345.45f));
    p += dot(p, p + 34.345f);
    return fract(p.x * p.y);
}

static float hash31(float3 p) {
    p = fract(p * 0.3183099f + 0.1f);
    p += dot(p, p.yzx + 19.19f);
    return fract((p.x + p.y) * p.z);
}

static float valueNoise2(float2 p) {
    const float2 i = floor(p);
    const float2 f = fract(p);
    const float2 u = f * f * (3.0f - 2.0f * f);
    const float a = hash21(i);
    const float b = hash21(i + float2(1.0f, 0.0f));
    const float c = hash21(i + float2(0.0f, 1.0f));
    const float d = hash21(i + float2(1.0f, 1.0f));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

static float valueNoise3(float3 p) {
    const float3 i = floor(p);
    const float3 f = fract(p);
    const float3 u = f * f * (3.0f - 2.0f * f);
    const float n000 = hash31(i);
    const float n100 = hash31(i + float3(1.0f, 0.0f, 0.0f));
    const float n010 = hash31(i + float3(0.0f, 1.0f, 0.0f));
    const float n110 = hash31(i + float3(1.0f, 1.0f, 0.0f));
    const float n001 = hash31(i + float3(0.0f, 0.0f, 1.0f));
    const float n101 = hash31(i + float3(1.0f, 0.0f, 1.0f));
    const float n011 = hash31(i + float3(0.0f, 1.0f, 1.0f));
    const float n111 = hash31(i + float3(1.0f, 1.0f, 1.0f));
    return mix(mix(mix(n000, n100, u.x), mix(n010, n110, u.x), u.y),
               mix(mix(n001, n101, u.x), mix(n011, n111, u.x), u.y), u.z);
}

static float fbm2(float2 p) {
    float sum = 0.0f;
    float amp = 0.5f;
    for (int i = 0; i < 5; ++i) {
        sum += amp * valueNoise2(p);
        p = p * 2.03f + float2(17.1f, 9.2f);
        amp *= 0.5f;
    }
    return sum;
}

// ---------------------------------------------------------------------------
// Sky palette — derived from the biome fog hue and sun tint so each region
// gets its own atmosphere while the horizon always matches the distance haze.
// ---------------------------------------------------------------------------
static float3 fogHue(constant Scene& scene) {
    const float3 f = max(scene.fog.rgb, float3(0.0f));
    const float m = max(max(f.r, f.g), max(f.b, 1e-3f));
    return mix(float3(1.0f), f / m, 0.30f);
}

static float3 skyHorizon(constant Scene& scene) {
    const float3 sunTint = mix(float3(1.0f), scene.sunColor.rgb, 0.30f);
    return sunTint * fogHue(scene) * float3(0.84f, 0.90f, 0.96f);
}

static float3 skyZenith(constant Scene& scene) {
    const float3 sunTint = mix(float3(1.0f), scene.sunColor.rgb, 0.12f);
    const float3 blue = float3(0.16f, 0.40f, 0.78f);
    return mix(blue, fogHue(scene) * float3(0.42f, 0.62f, 0.92f), 0.30f) * sunTint;
}

static float3 tonemapACES(float3 x) {
    x = max(x, float3(0.0f));
    const float a = 2.51f, b = 0.03f, c = 2.43f, d = 0.59f, e = 0.14f;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

// ---------------------------------------------------------------------------
// Vertex stage
// ---------------------------------------------------------------------------
vertex VertexOut vertex_instanced(VertexIn in [[stage_in]],
                                  const device Instance* instances [[buffer(1)]],
                                  constant Scene& scene [[buffer(2)]],
                                  uint iid [[instance_id]]) {
    const Instance inst = instances[iid];
    VertexOut out;
    const uint flags = inst.flags;

    // Scale in local space first, then yaw, then translate. Every mesh instance
    // is placed by its own 3D transform in world space.
    float3 local = float3(in.position.x * inst.sx,
                          in.position.y * inst.sy,
                          in.position.z * inst.sz);
    // Shaped terrain: ground quads carry bilinear slope terms in pad1..pad3,
    // displacing the corners in metres so tiles follow the height field.
    if ((flags & FLAG_GROUND_SLOPE) != 0u) {
        const float u = in.position.x * 2.0f;
        const float v = in.position.z * 2.0f;
        local.y += inst.pad1 * u + inst.pad2 * v + inst.pad3 * u * v;
    }
    float c = cos(inst.rotY);
    float s = sin(inst.rotY);
    float3 rotated = float3(local.x * c + local.z * s,
                            local.y,
                           -local.x * s + local.z * c);
    float3 world = float3(inst.x, inst.y, inst.z) + rotated;
    float3 normal = float3(in.normal.x * c + in.normal.z * s,
                           in.normal.y,
                          -in.normal.x * s + in.normal.z * c);

    // Wind sway for foliage (material id 9 = leaves): the canopy bends with a
    // two-frequency gust driven by scene time and the instance phase, scaling
    // with local height so trunks stay planted while crown geometry moves.
    if (in.material > 8.5f && in.material < 9.5f) {
        const float t = scene.eye.w;
        const float height = max(local.y, 0.0f);
        const float w1 = sin(t * 1.55f + inst.phase + inst.x * 0.31f + inst.z * 0.27f);
        const float w2 = sin(t * 2.85f + inst.phase * 1.7f + inst.x * 0.11f - inst.z * 0.19f);
        const float amp = height * 0.030f * (0.70f + 0.30f * w1);
        world.x += w2 * amp;
        world.z += w1 * amp * 0.65f;
        world.y -= abs(w2) * amp * 0.18f;
    }

    out.position = scene.viewProj * float4(world, 1.0f);
    out.worldPos = world;
    out.normal = normal;
    out.uv = in.uv;
    out.colour = in.colour * float4(unpackRGB(inst.rgba), unpackAlpha(inst.rgba));
    out.emissive = in.emissive + inst.emissive;
    out.phase = inst.phase;
    out.flags = float(flags);
    out.texIndex = float(inst.pad0);
    out.material = in.material;
    return out;
}

// ---------------------------------------------------------------------------
// Fragment stage
// ---------------------------------------------------------------------------
static float materialScale(uint mi) {
    // Texture repeats per metre for each material id 1..11.
    switch (mi) {
        case 0u: return 0.55f;  // stone
        case 1u: return 0.45f;  // plaster
        case 2u: return 0.65f;  // wood
        case 3u: return 0.55f;  // roof
        case 4u: return 0.85f;  // metal
        case 5u: return 1.20f;  // fabric
        case 6u: return 1.25f;  // leather
        case 7u: return 0.85f;  // bark
        case 8u: return 0.55f;  // leaves
        case 9u: return 0.40f;  // rock
        default: return 0.45f;  // dirt
    }
}

static float materialRoughness(uint mi) {
    switch (mi) {
        case 0u: return 0.80f;  // stone
        case 1u: return 0.86f;  // plaster
        case 2u: return 0.72f;  // wood
        case 3u: return 0.74f;  // roof
        case 4u: return 0.36f;  // metal
        case 5u: return 0.90f;  // fabric
        case 6u: return 0.62f;  // leather
        case 7u: return 0.80f;  // bark
        case 8u: return 0.78f;  // leaves
        case 9u: return 0.85f;  // rock
        default: return 0.92f;  // dirt
    }
}

static float materialSpec(uint mi) {
    switch (mi) {
        case 4u: return 0.95f;  // metal
        case 6u: return 0.42f;  // leather
        case 0u: case 3u: case 9u: return 0.24f;
        default: return 0.14f;
    }
}

fragment float4 fragment_instanced(VertexOut in [[stage_in]],
                                   constant Scene& scene [[buffer(2)]],
                                   texture2d<float> art [[texture(0)]],
                                   texture2d<float> artNormal [[texture(1)]],
                                   array<texture2d<float>, MAT_COUNT> matArt [[texture(2)]],
                                   array<texture2d<float>, MAT_COUNT> matNorm [[texture(13)]],
                                   sampler artSampler [[sampler(0)]]) {
    const uint flags = uint(in.flags);
    const bool unlit    = (flags & FLAG_UNLIT) != 0u;
    const bool textured = (flags & FLAG_TEXTURED) != 0u;
    const bool groundUV = (flags & FLAG_GROUND_UV) != 0u;
    const bool softDisc = (flags & FLAG_SOFT_DISC) != 0u;

    float3 base = in.colour.rgb;
    float3 N = normalize(in.normal);
    float roughness = 0.52f;
    float specStrength = 0.40f;
    const bool matSurf = !textured && in.material > 0.5f && in.material < 11.5f;
    const uint matId = matSurf ? uint(in.material + 0.5f) - 1u : 0u;

    if (matSurf) {
        // Model material path: per-vertex material id selects a photo albedo
        // and tangent-space normal map from the bound material arrays, using
        // the metre UVs authored by tools/model_kit.py. The vertex colour stays
        // the palette: it is multiplied by the texture's chroma and luminance
        // detail so each part keeps its identity while picking up surface
        // detail, normal relief and roughness in the same light as the ground.
        const float2 muv = in.uv * materialScale(matId);
        float3 samp = float3(0.5f);
        float3 nraw = float3(0.5f, 0.5f, 1.0f);
        if (matId == 0u) { samp = matArt[0].sample(artSampler, muv).rgb; nraw = matNorm[0].sample(artSampler, muv).rgb; }
        else if (matId == 1u) { samp = matArt[1].sample(artSampler, muv).rgb; nraw = matNorm[1].sample(artSampler, muv).rgb; }
        else if (matId == 2u) { samp = matArt[2].sample(artSampler, muv).rgb; nraw = matNorm[2].sample(artSampler, muv).rgb; }
        else if (matId == 3u) { samp = matArt[3].sample(artSampler, muv).rgb; nraw = matNorm[3].sample(artSampler, muv).rgb; }
        else if (matId == 4u) { samp = matArt[4].sample(artSampler, muv).rgb; nraw = matNorm[4].sample(artSampler, muv).rgb; }
        else if (matId == 5u) { samp = matArt[5].sample(artSampler, muv).rgb; nraw = matNorm[5].sample(artSampler, muv).rgb; }
        else if (matId == 6u) { samp = matArt[6].sample(artSampler, muv).rgb; nraw = matNorm[6].sample(artSampler, muv).rgb; }
        else if (matId == 7u) { samp = matArt[7].sample(artSampler, muv).rgb; nraw = matNorm[7].sample(artSampler, muv).rgb; }
        else if (matId == 8u) { samp = matArt[8].sample(artSampler, muv).rgb; nraw = matNorm[8].sample(artSampler, muv).rgb; }
        else if (matId == 9u) { samp = matArt[9].sample(artSampler, muv).rgb; nraw = matNorm[9].sample(artSampler, muv).rgb; }
        else { samp = matArt[10].sample(artSampler, muv).rgb; nraw = matNorm[10].sample(artSampler, muv).rgb; }

        const float3 tex = pow(max(samp, float3(0.0f)), float3(2.2f));
        const float lum = dot(tex, float3(0.299f, 0.587f, 0.114f));
        const float3 chroma = clamp(tex / max(lum, 0.04f), float3(0.35f), float3(2.2f));
        base = base * mix(float3(1.0f), chroma, 0.55f) * (0.35f + 1.3f * lum);
        // Fine procedural grain plus a subtle large-scale value drift break up
        // the tiling on big painted faces (plaster walls, roofs, hull plates).
        const float g1 = valueNoise3(in.worldPos * 9.0f);
        const float g2 = valueNoise3(in.worldPos * 3.1f + 4.0f);
        base *= 0.92f + 0.10f * g1 + 0.08f * g2;

        float3 nt = nraw * 2.0f - 1.0f;
        nt = float3(nt.x * 0.95f, nt.y * 0.95f, max(nt.z, 0.25f));
        const float3 upRef = abs(N.y) < 0.95f ? float3(0.0f, 1.0f, 0.0f)
                                              : float3(1.0f, 0.0f, 0.0f);
        const float3 T = normalize(cross(upRef, N));
        const float3 B = cross(N, T);
        N = normalize(T * nt.x + B * nt.y + N * nt.z);
        roughness = materialRoughness(matId);
        specStrength = materialSpec(matId);
    } else if (textured) {
        // Two world-space UV sets at different scales and rotations. Blending
        // them by a low-frequency mask breaks repeating tiles into natural
        // patches; macro colour noise adds large light/dark and warm/cool drift.
        float2 uvA;
        float2 uvB;
        float2 macroP;
        if (groundUV) {
            uvA = in.worldPos.xz * 0.21f;
            uvB = float2(in.worldPos.x * 0.8f + in.worldPos.z * 0.6f,
                        -in.worldPos.x * 0.6f + in.worldPos.z * 0.8f) * 0.071f
                  + float2(0.31f, 0.17f);
            macroP = in.worldPos.xz;
        } else {
            const float3 an = abs(N);
            float2 planar;
            if (an.y >= an.x && an.y >= an.z) planar = in.worldPos.xz;
            else if (an.x >= an.z) planar = float2(in.worldPos.z, -in.worldPos.y);
            else planar = float2(in.worldPos.x, -in.worldPos.y);
            uvA = planar * 0.34f;
            uvB = float2(planar.x * 0.8f + planar.y * 0.6f,
                        -planar.x * 0.6f + planar.y * 0.8f) * 0.121f
                  + float2(0.23f, 0.41f);
            macroP = in.worldPos.xz + in.worldPos.y * 1.7f;
        }

        const float blend = smoothstep(0.38f, 0.68f, fbm2(macroP * 0.045f + 2.7f));
        const float3 cA = art.sample(artSampler, uvA).rgb;
        const float3 cB = art.sample(artSampler, uvB).rgb;
        float3 surf = mix(cA, cB, 0.34f * blend);
        // Decode the photo-scan albedo from sRGB into linear light.
        surf = pow(max(surf, float3(0.0f)), float3(2.2f));
        if (groundUV) surf *= 1.35f;
        // Macro patches: value drift, subtle warm/cool drift and fine break-up.
        surf *= 0.80f + 0.40f * fbm2(macroP * 0.013f + 11.3f);
        surf *= mix(float3(0.93f, 0.98f, 1.07f), float3(1.06f, 1.00f, 0.90f),
                    smoothstep(0.35f, 0.65f, fbm2(macroP * 0.0085f + 5.0f)));
        surf *= 0.90f + 0.20f * valueNoise2(macroP * 0.55f);
        base *= surf;

        // Normal mapping: blend both scales and build a world-space tangent
        // frame from the interpolated normal (works for ground and box walls).
        const float3 nA = artNormal.sample(artSampler, uvA).rgb * 2.0f - 1.0f;
        const float3 nB = artNormal.sample(artSampler, uvB).rgb * 2.0f - 1.0f;
        float3 nt = mix(nA, nB, 0.34f * blend);
        nt = float3(nt.x * 1.15f, nt.y * 1.15f, max(nt.z, 0.2f));
        const float3 upRef = abs(N.y) < 0.95f ? float3(0.0f, 1.0f, 0.0f)
                                              : float3(1.0f, 0.0f, 0.0f);
        const float3 T = normalize(cross(upRef, N));
        const float3 B = cross(N, T);
        N = normalize(T * nt.x + B * nt.y + N * nt.z);
        roughness = groundUV ? 0.86f : 0.72f;
        specStrength = groundUV ? 0.16f : 0.30f;
    } else {
        // Procedural material grain for generated model geometry: two octaves
        // of 3D value noise break flat vertex colour into a textured surface.
        const float g1 = valueNoise3(in.worldPos * 6.0f);
        const float g2 = valueNoise3(in.worldPos * 23.0f + 7.0f);
        base *= 0.88f + 0.16f * g1 + 0.08f * g2;
        roughness = 0.46f + 0.22f * g1;
    }

    const float distanceToEye = distance(scene.eye.xyz, in.worldPos);
    const float3 horizon = skyHorizon(scene);
    const float3 fogCol = mix(scene.fog.rgb, horizon, 0.72f);
    const float fogAmount = saturate(1.0f - exp(-scene.fog.w * distanceToEye));

    float3 lit;
    float alpha = in.colour.a;
    if (unlit) {
        // Markers, shadows, rings and additive effects keep their authored
        // display colour.
        lit = in.colour.rgb * (1.0f + in.emissive) * scene.post.x;
        if (softDisc) {
            const float r = length(in.uv - float2(0.5f)) * 2.0f;
            alpha *= smoothstep(1.0f, 0.12f, r);
        }
        alpha *= exp(-scene.fog.w * distanceToEye * 0.5f);
        return float4(saturate(lit), saturate(alpha));
    }

    const float3 L = normalize(scene.sun.xyz);
    const float3 V = normalize(scene.eye.xyz - in.worldPos);
    const float ndl = saturate(dot(N, L));
    const float wrapped = saturate((dot(N, L) + 0.22f) / 1.22f);
    const float hemi = 0.5f + 0.5f * N.y;
    // Hemisphere ambient: cool sky from above, warm ground bounce from below.
    // A small floor keeps the world readable even when region data leaves the
    // ambient strength at zero.
    const float ambStrength = max(scene.sunColor.w, 0.34f);
    const float3 skyAmb = mix(float3(0.70f, 0.78f, 0.92f),
                              float3(1.02f, 1.06f, 1.10f), hemi);
    const float3 bounce = float3(0.62f, 0.52f, 0.40f) * (1.0f - hemi) * 0.55f;
    const float3 ambient = base * (skyAmb * 0.60f + bounce) * ambStrength;
    const float3 diffuse = base * scene.sunColor.rgb * scene.sun.w
                         * mix(wrapped, ndl, 0.55f);

    // Blinn-Phong specular with a roughness-driven lobe.
    const float3 H = normalize(L + V);
    const float shininess = mix(260.0f, 16.0f, roughness);
    const float spec = pow(saturate(dot(N, H)), shininess)
                     * specStrength * (0.35f + 0.65f * ndl);
    // Fresnel sheen at grazing angles so silhouettes read in 3D.
    const float fresnel = pow(1.0f - saturate(dot(N, V)), 4.0f);

    // Warm point light that travels with the hero (scene.post.z/w = X/Z).
    const float3 lightPos = float3(scene.post.z, 1.35f, scene.post.w);
    float3 toLight = lightPos - in.worldPos;
    const float lightDist = length(toLight);
    const float atten = saturate(1.0f - lightDist / 9.0f);
    const float warmFade = smoothstep(0.4f, 1.8f, lightDist);
    const float3 warm = float3(1.0f, 0.68f, 0.36f)
                      * (warmFade * atten * atten * 0.60f);

    lit = ambient + diffuse + base * in.emissive * 1.35f;
    // Foliage translucency: leaves scatter warm sunlight when backlit so the
    // canopy brightness follows the sun colour and time of day.
    if (matSurf && in.material > 8.5f && in.material < 9.5f) {
        const float back = saturate(-dot(N, L) * 0.6f + 0.40f);
        lit += base * scene.sunColor.rgb * scene.sun.w * back * 0.34f;
    }
    lit += base * warm;
    lit += scene.sunColor.rgb * scene.sun.w * spec;
    lit += (scene.sunColor.rgb * 0.45f + base * 0.65f) * fresnel * 0.20f;

    // Atmospheric aerial perspective toward the sky horizon colour.
    lit = mix(lit, fogCol, fogAmount);

    // Exposure, filmic tonemap and display gamma.
    lit *= scene.post.x;
    lit = tonemapACES(lit);
    lit = pow(max(lit, float3(0.0f)), float3(1.0f / 2.2f));
    return float4(saturate(lit), saturate(alpha));
}

// ---------------------------------------------------------------------------
// Sky — full-screen triangle drawn before geometry with no depth write.
// ---------------------------------------------------------------------------
struct SkyOut {
    float4 position [[position]];
    float2 uv;
};

vertex SkyOut vertex_sky(uint vid [[vertex_id]]) {
    SkyOut o;
    const float2 p = float2(float((vid << 1) & 2), float(vid & 2));
    o.uv = p;
    o.position = float4(p * 2.0f - 1.0f, 1.0f, 1.0f);
    return o;
}

fragment float4 fragment_sky(SkyOut in [[stage_in]],
                             constant Scene& scene [[buffer(2)]]) {
    const float2 ndc = in.uv * 2.0f - 1.0f;
    const float4 far = scene.invViewProj * float4(ndc, 1.0f, 1.0f);
    const float3 dir = normalize(far.xyz / max(far.w, 1e-5f) - scene.eye.xyz);

    const float up = saturate(dir.y);
    const float3 zen = skyZenith(scene);
    const float3 hor = skyHorizon(scene);
    float3 col = mix(hor, zen, pow(up, 0.55f));

    // Sun disc, halo and wide scatter.
    const float3 L = normalize(scene.sun.xyz);
    const float sd = saturate(dot(dir, L));
    const float3 sunCol = mix(float3(1.0f), scene.sunColor.rgb, 0.55f)
                        * float3(1.0f, 0.95f, 0.82f);
    col += sunCol * (pow(sd, 1400.0f) * 3.0f + pow(sd, 48.0f) * 0.34f
                     + pow(sd, 6.0f) * 0.10f);

    // Soft fbm cloud layer projected onto the upper sky.
    if (dir.y > 0.01f) {
        const float t = scene.eye.w;
        const float2 cp = dir.xz / (dir.y + 0.12f) * 0.55f
                        + float2(t * 0.008f, t * 0.004f);
        // Smooth analytic cloud bands: no hash lattice, so no blocky tiles.
        const float waveA = sin(cp.x * 1.55f + 0.35f * sin(cp.y * 1.9f + 1.3f));
        const float waveB = sin(cp.y * 2.35f - cp.x * 0.9f + 1.7f);
        const float detail = sin(cp.x * 3.7f + cp.y * 2.9f + 0.6f)
                           + 0.6f * sin(cp.y * 5.1f - cp.x * 3.3f + 2.2f);
        const float density = 0.52f + 0.30f * waveA + 0.24f * waveB + 0.07f * detail;
        const float cover = smoothstep(0.54f, 0.86f, density);
        const float shade2 = smoothstep(0.42f, 0.86f, density + 0.10f * waveA);
        const float fade = smoothstep(0.01f, 0.18f, dir.y);
        const float3 cloudLit = sunCol * 1.02f;
        const float3 cloudShadow = mix(zen, float3(0.55f, 0.62f, 0.75f), 0.5f);
        const float3 cloudCol = mix(cloudShadow, cloudLit, shade2);
        col = mix(col, cloudCol, cover * fade * 0.80f);
    }

    // Horizon haze band that ties the sky to the distance fog.
    const float haze = 1.0f - smoothstep(0.0f, 0.16f, up);
    col = mix(col, hor, haze * 0.55f);
    return float4(saturate(col), 1.0f);
}
