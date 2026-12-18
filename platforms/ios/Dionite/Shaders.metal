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
// (quad / box / capsule / sphere / cone / cylinder) and the instance buffer
// supplies position, yaw, scale, colour, flags, phase and the surface-atlas
// texture index in pad0. The renderer has no sprite or billboard mesh and no
// camera-facing branch: every instance is placed and lit in world space.
// Painted surface art lives in assets/art: ground/wall textures are sampled
// with mirrored world-space UVs. The legacy flag bits 0x1 (billboard) and 0x20
// (sprite) are retired ABI ids; the host never sends them and this shader
// ignores them.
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

// Must match SceneUniforms in GameRenderer.swift — 144 bytes.
struct Scene {
    float4x4 viewProj;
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

// 52-byte vertex: pos3, normal3, uv2, rgba4, emissive (generated models carry
// baked colour + per-vertex emissive; primitives supply white + 0).
struct VertexIn {
    float3 position [[attribute(0)]];
    float3 normal   [[attribute(1)]];
    float2 uv       [[attribute(2)]];
    float4 colour   [[attribute(3)]];
    float  emissive [[attribute(4)]];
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
    float c = cos(inst.rotY);
    float s = sin(inst.rotY);
    float3 rotated = float3(local.x * c + local.z * s,
                            local.y,
                           -local.x * s + local.z * c);
    float3 world = float3(inst.x, inst.y, inst.z) + rotated;
    float3 normal = float3(in.normal.x * c + in.normal.z * s,
                           in.normal.y,
                          -in.normal.x * s + in.normal.z * c);

    out.position = scene.viewProj * float4(world, 1.0f);
    out.worldPos = world;
    out.normal = normal;
    out.uv = in.uv;
    out.colour = in.colour * float4(unpackRGB(inst.rgba), unpackAlpha(inst.rgba));
    out.emissive = in.emissive + inst.emissive;
    out.phase = inst.phase;
    out.flags = float(flags);
    out.texIndex = float(inst.pad0);
    return out;
}

// ---------------------------------------------------------------------------
// Fragment stage
// ---------------------------------------------------------------------------
static float2 mirroredUV(float2 p) {
    return abs(fract(p) * 2.0f - 1.0f);
}

fragment float4 fragment_instanced(VertexOut in [[stage_in]],
                                   constant Scene& scene [[buffer(2)]],
                                   texture2d<float> art [[texture(0)]],
                                   sampler artSampler [[sampler(0)]]) {
    const uint flags = uint(in.flags);
    const bool unlit    = (flags & FLAG_UNLIT) != 0u;
    const bool textured = (flags & FLAG_TEXTURED) != 0u;
    const bool groundUV = (flags & FLAG_GROUND_UV) != 0u;
    const bool softDisc = (flags & FLAG_SOFT_DISC) != 0u;

    float2 uv = in.uv;
    if (textured) {
        if (groundUV) {
            // Seamless mirrored tiling across tile / chunk boundaries.
            uv = mirroredUV(in.worldPos.xz * 0.16f);
        } else {
            // World-space wall mapping (box side/top faces project cleanly).
            const float3 an = abs(in.normal);
            float2 wuv;
            if (an.y > an.x && an.y > an.z) {
                wuv = in.worldPos.xz;
            } else if (an.x > an.z) {
                wuv = float2(in.worldPos.z, in.worldPos.y);
            } else {
                wuv = float2(in.worldPos.x, in.worldPos.y);
            }
            uv = mirroredUV(wuv * 0.22f);
        }
    }

    float4 texel = float4(1.0f);
    if (textured) {
        texel = art.sample(artSampler, uv);
    }

    const float3 base = texel.rgb * in.colour.rgb;
    float3 lit;
    if (unlit) {
        lit = base * (1.0f + in.emissive);
    } else {
        const float3 n = normalize(in.normal);
        const float ndl = max(dot(n, scene.sun.xyz), 0.0f);
        const float hemi = 0.55f + 0.45f * n.y;
        float3 ambient = base * scene.sunColor.w * hemi;
        float3 diffuse = base * scene.sunColor.rgb * scene.sun.w * ndl;

        // Warm point light that travels with the hero (scene.post.z/w = X/Z).
        const float3 lightPos = float3(scene.post.z, 1.35f, scene.post.w);
        float3 toLight = lightPos - in.worldPos;
        const float lightDist = length(toLight);
        const float atten = saturate(1.0f - lightDist / 8.0f);
        toLight = toLight / max(lightDist, 1e-4f);
        const float pointNdl = max(dot(n, toLight), 0.0f) * 0.65f + 0.35f;
        // Fade the point light out right at the hero so the hero's own mesh
        // does not blow out into a white blob.
        const float warmFade = smoothstep(0.35f, 1.6f, lightDist);
        const float3 warm = float3(1.0f, 0.70f, 0.40f)
                          * (warmFade * atten * atten * pointNdl * 0.50f);

        // Rim light so silhouettes read against a dark dungeon.
        const float3 viewDir = normalize(scene.eye.xyz - in.worldPos);
        const float rim = pow(1.0f - saturate(dot(viewDir, n)), 3.0f) * 0.22f;

        lit = ambient + diffuse + base * in.emissive
            + rim * scene.sunColor.rgb + base * warm;
    }

    // Exponential distance fog toward the biome's atmosphere colour. Unlit
    // markers and shadows keep their authored colour and fade through alpha.
    const float distanceToEye = distance(scene.eye.xyz, in.worldPos);
    const float fogAmount = 1.0f - exp(-scene.fog.w * distanceToEye);
    if (!unlit) {
        lit = mix(lit, scene.fog.rgb, saturate(fogAmount));
    }

    lit *= scene.post.x; // exposure (flashes when the player is hurt)

    float alpha = in.colour.a * (textured ? texel.a : 1.0f);
    if (softDisc) {
        const float r = length(in.uv - float2(0.5f)) * 2.0f;
        alpha *= smoothstep(1.0f, 0.12f, r);
    }
    if (unlit) {
        alpha *= exp(-scene.fog.w * distanceToEye * 0.5f);
    }
    return float4(lit, saturate(alpha));
}
