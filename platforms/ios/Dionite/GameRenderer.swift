// ============================================================================
// Dionite — Metal snapshot renderer.
//
// Draws the per-frame `DIInstance` list produced by the C++ runtime. Seven
// primitive meshes live in static vertex buffers; the frame buffer of instances
// is bucketed by (pass, mesh, art texture) so each combination becomes a single
// instanced draw call. Painted art (assets/art) is loaded once as MTLTextures:
// ground/wall textures are sampled with mirrored world-space UVs, and the
// upright DI_MESH_SPRITE quads sample the hero / enemy / boss / prop sprites.
//
// SceneUniforms must match `struct Scene` in Shaders.metal (176 bytes).
// ============================================================================
import Metal
import MetalKit
import simd

// MARK: - Scene uniforms

struct SceneUniforms {
    var viewProj = matrix_identity_float4x4
    var eye: SIMD4<Float> = .zero       // xyz = camera position, w = time
    var sun: SIMD4<Float> = .zero       // xyz = direction to sun, w = intensity
    var sunColor: SIMD4<Float> = .zero  // rgb = sun colour, w = ambient
    var fog: SIMD4<Float> = .zero       // rgb = fog colour, w = density
    var post: SIMD4<Float> = .zero      // x = exposure, y = shake, z/w = player X/Z
    var camRight: SIMD4<Float> = .zero
    var camUp: SIMD4<Float> = .zero
}

// MARK: - Procedural primitive meshes

private typealias MeshData = (vertices: [Float], indices: [UInt16])

enum MeshFactory {
    static let vertexStride = 8 // pos3 + normal3 + uv2

    private static func lathe(
        _ profile: [(radius: Float, y: Float, nRadius: Float, nY: Float)],
        segments: Int
    ) -> MeshData {
        var vertices: [Float] = []
        var indices: [UInt16] = []
        let rings = profile.count
        guard rings >= 2, segments >= 3 else { return (vertices, indices) }

        for (ring, point) in profile.enumerated() {
            let v = Float(ring) / Float(rings - 1)
            for segment in 0...segments {
                let t = Float(segment) / Float(segments)
                let theta = t * 2.0 * Float.pi
                let cosine = cos(theta)
                let sine = sin(theta)
                var nx = point.nRadius * cosine
                var ny = point.nY
                var nz = point.nRadius * sine
                let length = (nx * nx + ny * ny + nz * nz).squareRoot()
                if length > 1e-5 { nx /= length; ny /= length; nz /= length }
                vertices += [point.radius * cosine, point.y, point.radius * sine,
                             nx, ny, nz, t, v]
            }
        }

        let stride = segments + 1
        for ring in 0..<(rings - 1) {
            for segment in 0..<segments {
                let a = UInt16(ring * stride + segment)
                let b = UInt16(ring * stride + segment + 1)
                let c = UInt16((ring + 1) * stride + segment)
                let d = UInt16((ring + 1) * stride + segment + 1)
                indices += [a, c, d, a, d, b]
            }
        }
        return (vertices, indices)
    }

    private static func disc(centerY: Float, radius: Float, normalY: Float,
                             segments: Int) -> MeshData {
        var vertices: [Float] = [0, centerY, 0, 0, normalY, 0, 0.5, 0.5]
        var indices: [UInt16] = []
        for segment in 0...segments {
            let theta = Float(segment) / Float(segments) * 2.0 * Float.pi
            let cosine = cos(theta)
            let sine = sin(theta)
            vertices += [radius * cosine, centerY, radius * sine,
                         0, normalY, 0, 0.5 + 0.5 * cosine, 0.5 + 0.5 * sine]
        }
        for segment in 0..<segments {
            let first = UInt16(segment + 1)
            let second = UInt16(segment + 2)
            indices += normalY >= 0 ? [0, second, first] : [0, first, second]
        }
        return (vertices, indices)
    }

    private static func merge(_ parts: [MeshData]) -> MeshData {
        var vertices: [Float] = []
        var indices: [UInt16] = []
        for part in parts {
            let base = UInt16(vertices.count / vertexStride)
            vertices += part.vertices
            indices += part.indices.map { $0 + base }
        }
        return (vertices, indices)
    }

    fileprivate static func quad() -> MeshData {
        let vertices: [Float] = [
            -0.5, 0, -0.5, 0, 1, 0, 0, 0,
             0.5, 0, -0.5, 0, 1, 0, 1, 0,
             0.5, 0, 0.5, 0, 1, 0, 1, 1,
            -0.5, 0, 0.5, 0, 1, 0, 0, 1
        ]
        let indices: [UInt16] = [0, 1, 2, 0, 2, 3]
        return (vertices, indices)
    }

    fileprivate static func box() -> MeshData {
        var vertices: [Float] = []
        var indices: [UInt16] = []
        // (four corners counter-clockwise, normal)
        let faces: [(corners: [SIMD3<Float>], normal: SIMD3<Float>)] = [
            ([SIMD3(-0.5, 1, -0.5), SIMD3(0.5, 1, -0.5),
              SIMD3(0.5, 1, 0.5), SIMD3(-0.5, 1, 0.5)], SIMD3(0, 1, 0)),
            ([SIMD3(-0.5, 0, 0.5), SIMD3(0.5, 0, 0.5),
              SIMD3(0.5, 0, -0.5), SIMD3(-0.5, 0, -0.5)], SIMD3(0, -1, 0)),
            ([SIMD3(-0.5, 0, 0.5), SIMD3(0.5, 0, 0.5),
              SIMD3(0.5, 1, 0.5), SIMD3(-0.5, 1, 0.5)], SIMD3(0, 0, 1)),
            ([SIMD3(0.5, 0, -0.5), SIMD3(-0.5, 0, -0.5),
              SIMD3(-0.5, 1, -0.5), SIMD3(0.5, 1, -0.5)], SIMD3(0, 0, -1)),
            ([SIMD3(0.5, 0, 0.5), SIMD3(0.5, 0, -0.5),
              SIMD3(0.5, 1, -0.5), SIMD3(0.5, 1, 0.5)], SIMD3(1, 0, 0)),
            ([SIMD3(-0.5, 0, -0.5), SIMD3(-0.5, 0, 0.5),
              SIMD3(-0.5, 1, 0.5), SIMD3(-0.5, 1, -0.5)], SIMD3(-1, 0, 0))
        ]
        let uvs: [SIMD2<Float>] = [SIMD2(0, 0), SIMD2(1, 0), SIMD2(1, 1), SIMD2(0, 1)]
        for face in faces {
            let base = UInt16(vertices.count / vertexStride)
            for (corner, uv) in zip(face.corners, uvs) {
                vertices += [corner.x, corner.y, corner.z,
                             face.normal.x, face.normal.y, face.normal.z, uv.x, uv.y]
            }
            indices += [base, base + 1, base + 2, base, base + 2, base + 3]
        }
        return (vertices, indices)
    }

    fileprivate static func sphere() -> MeshData {
        let radius: Float = 0.5
        let rings = 12
        let segments = 16
        var profile: [(radius: Float, y: Float, nRadius: Float, nY: Float)] = []
        for ring in 0...rings {
            let phi = Float(ring) / Float(rings) * Float.pi
            profile.append((sin(phi) * radius, cos(phi) * radius, sin(phi), cos(phi)))
        }
        return lathe(profile, segments: segments)
    }

    fileprivate static func capsule() -> MeshData {
        let radius: Float = 0.35
        let caps = 5
        let segments = 16
        var profile: [(radius: Float, y: Float, nRadius: Float, nY: Float)] = []
        for index in 0...caps {
            let angle = (.pi / 2) * (1 - Float(index) / Float(caps))
            profile.append((radius * cos(angle), (1 - radius) + radius * sin(angle),
                            cos(angle), sin(angle)))
        }
        profile.append((radius, radius, 1, 0))
        for index in 1...caps {
            let angle = -(Float.pi / 2) * (Float(index) / Float(caps))
            profile.append((radius * cos(angle), radius + radius * sin(angle),
                            cos(angle), sin(angle)))
        }
        return lathe(profile, segments: segments)
    }

    fileprivate static func cone() -> MeshData {
        let length: Float = (1.0 + 0.25).squareRoot()
        let nRadius = 1.0 / length
        let nY = 0.5 / length
        let side: MeshData = lathe([(0.5, 0, nRadius, nY), (0, 1, nRadius, nY)], segments: 16)
        let base = disc(centerY: 0, radius: 0.5, normalY: -1, segments: 16)
        return merge([side, base])
    }

    fileprivate static func cylinder() -> MeshData {
        let side: MeshData = lathe([(0.5, 0, 1, 0), (0.5, 1, 1, 0)], segments: 16)
        let top = disc(centerY: 1, radius: 0.5, normalY: 1, segments: 16)
        let bottom = disc(centerY: 0, radius: 0.5, normalY: -1, segments: 16)
        return merge([side, top, bottom])
    }

    /// Upright painted sprite: x in [-0.5, 0.5], y in [0, 1], facing the camera.
    /// UVs put the top of the image at local y = 1 (texture v = 0).
    fileprivate static func sprite() -> MeshData {
        let vertices: [Float] = [
            -0.5, 0, 0, 0, 0, 1, 0, 1,
             0.5, 0, 0, 0, 0, 1, 1, 1,
             0.5, 1, 0, 0, 0, 1, 1, 0,
            -0.5, 1, 0, 0, 0, 1, 0, 0
        ]
        let indices: [UInt16] = [0, 1, 2, 0, 2, 3]
        return (vertices, indices)
    }
}

// MARK: - Renderer

final class GameRenderer {
    static let meshCount = 7
    static let maxInstances = 24_000

    /// Art-atlas order; texture indices in DIInstance.pad0 match this table
    /// (see src/Game/GameRuntime.cpp; 0..4 ground, 5 wall, 6..17 heroes,
    /// 18..21 enemies, 22..26 bosses, 27..40 props).
    static let textureNames = [
        "ground_verdant.jpg", "ground_ashen.jpg", "ground_crypt.jpg",
        "ground_frozen.jpg", "ground_sky.jpg", "wall_stone.jpg",
        "hero_crusader.png", "hero_necromancer.png", "hero_sorcerer.png",
        "hero_ranger.png", "hero_monk.png", "hero_barbarian.png",
        "hero_artificer.png", "hero_warden.png", "hero_corsair.png",
        "hero_voidwalker.png", "hero_echo_knight.png", "hero_alchemist.png",
        "enemy_grunt.png", "enemy_brute.png", "enemy_archer.png",
        "enemy_stalker.png", "boss_verdant.png", "boss_ashen.png",
        "boss_drowned.png", "boss_frozen.png", "boss_sky.png",
        "prop_pine.png", "prop_boulder.png", "prop_crystal.png",
        "prop_glowcap.png", "prop_pillar.png", "prop_obelisk.png",
        "prop_chest.png", "prop_brazier.png", "prop_crate.png",
        "prop_ruin_wall.png", "prop_portal_arch.png", "prop_shrine.png",
        "prop_banner.png", "prop_gold_coin.png"
    ]
    static let textureSlotCount = textureNames.count

    private struct Mesh {
        let vertexBuffer: MTLBuffer
        let indexBuffer: MTLBuffer
        let indexCount: Int
    }

    private let meshes: [Mesh]
    private let pipelines: [MTLRenderPipelineState]
    private let depthWriteState: MTLDepthStencilState
    private let depthReadState: MTLDepthStencilState
    private let instanceBuffers: [MTLBuffer]
    private let textures: [MTLTexture?]
    private let whiteTexture: MTLTexture
    private let artSampler: MTLSamplerState
    private var bufferCursor = 0

    init?(device: MTLDevice, pixelFormat: MTLPixelFormat, depthFormat: MTLPixelFormat) {
        guard let library = device.makeDefaultLibrary(),
              let vertexFunction = library.makeFunction(name: "vertex_instanced"),
              let fragmentFunction = library.makeFunction(name: "fragment_instanced") else {
            return nil
        }

        let descriptor = MTLVertexDescriptor()
        descriptor.attributes[0].format = .float3
        descriptor.attributes[0].offset = 0
        descriptor.attributes[0].bufferIndex = 0
        descriptor.attributes[1].format = .float3
        descriptor.attributes[1].offset = 12
        descriptor.attributes[1].bufferIndex = 0
        descriptor.attributes[2].format = .float2
        descriptor.attributes[2].offset = 24
        descriptor.attributes[2].bufferIndex = 0
        descriptor.layouts[0].stride = MeshFactory.vertexStride * 4
        descriptor.layouts[0].stepFunction = .perVertex

        let pipelineDescriptor = MTLRenderPipelineDescriptor()
        pipelineDescriptor.vertexFunction = vertexFunction
        pipelineDescriptor.fragmentFunction = fragmentFunction
        pipelineDescriptor.vertexDescriptor = descriptor
        pipelineDescriptor.colorAttachments[0].pixelFormat = pixelFormat
        pipelineDescriptor.depthAttachmentPixelFormat = depthFormat

        var built: [MTLRenderPipelineState] = []
        let blendModes: [(src: MTLBlendFactor, dst: MTLBlendFactor, write: Bool)] = [
            (.sourceAlpha, .oneMinusSourceAlpha, true),   // opaque
            (.sourceAlpha, .oneMinusSourceAlpha, false),  // translucent
            (.sourceAlpha, .one, false)                   // additive
        ]
        for mode in blendModes {
            guard let attachment = pipelineDescriptor.colorAttachments[0] else { return nil }
            attachment.isBlendingEnabled = true
            attachment.sourceRGBBlendFactor = mode.src
            attachment.destinationRGBBlendFactor = mode.dst
            attachment.sourceAlphaBlendFactor = mode.src
            attachment.destinationAlphaBlendFactor = mode.dst
            do {
                built.append(try device.makeRenderPipelineState(descriptor: pipelineDescriptor))
            } catch {
                return nil
            }
        }
        pipelines = built

        let depthDescriptor = MTLDepthStencilDescriptor()
        depthDescriptor.depthCompareFunction = .lessEqual
        depthDescriptor.isDepthWriteEnabled = true
        guard let writeState = device.makeDepthStencilState(descriptor: depthDescriptor) else {
            return nil
        }
        depthDescriptor.isDepthWriteEnabled = false
        guard let readState = device.makeDepthStencilState(descriptor: depthDescriptor) else {
            return nil
        }
        depthWriteState = writeState
        depthReadState = readState

        let factories: [() -> MeshData] = [
            MeshFactory.quad, MeshFactory.box, MeshFactory.capsule,
            MeshFactory.sphere, MeshFactory.cone, MeshFactory.cylinder,
            MeshFactory.sprite
        ]
        var builtMeshes: [Mesh] = []
        for factory in factories {
            let data = factory()
            guard let vertexBuffer = device.makeBuffer(
                    bytes: data.vertices,
                    length: data.vertices.count * 4,
                    options: .storageModeShared),
                  let indexBuffer = device.makeBuffer(
                    bytes: data.indices,
                    length: data.indices.count * 2,
                    options: .storageModeShared) else {
                return nil
            }
            builtMeshes.append(Mesh(vertexBuffer: vertexBuffer,
                                    indexBuffer: indexBuffer,
                                    indexCount: data.indices.count))
        }
        meshes = builtMeshes

        // Load the individually painted art assets bundled under assets/art.
        let artRoot = Bundle.main.resourceURL?.appendingPathComponent("assets/art")
        let textureLoader = MTKTextureLoader(device: device)
        let textureOptions: [MTKTextureLoader.Option: Any] = [
            .SRGB: false,
            .generateMipmaps: true
        ]
        var loadedTextures: [MTLTexture?] = []
        loadedTextures.reserveCapacity(GameRenderer.textureNames.count)
        for name in GameRenderer.textureNames {
            guard let url = artRoot?.appendingPathComponent(name),
                  let texture = try? textureLoader.newTexture(URL: url, options: textureOptions) else {
                loadedTextures.append(nil)
                continue
            }
            loadedTextures.append(texture)
        }
        textures = loadedTextures

        // 1x1 opaque white fallback bound for untextured draws.
        let whiteDescriptor = MTLTextureDescriptor.texture2DDescriptor(
            pixelFormat: .rgba8Unorm, width: 1, height: 1, mipmapped: false)
        whiteDescriptor.usage = .shaderRead
        guard let white = device.makeTexture(descriptor: whiteDescriptor) else { return nil }
        var whitePixel: [UInt8] = [255, 255, 255, 255]
        white.replace(region: MTLRegionMake2D(0, 0, 1, 1), mipmapLevel: 0,
                      withBytes: &whitePixel, bytesPerRow: 4)
        whiteTexture = white

        let samplerDescriptor = MTLSamplerDescriptor()
        samplerDescriptor.minFilter = .linear
        samplerDescriptor.magFilter = .linear
        samplerDescriptor.mipFilter = .linear
        samplerDescriptor.sAddressMode = .repeat
        samplerDescriptor.tAddressMode = .repeat
        samplerDescriptor.maxAnisotropy = 4
        guard let sampler = device.makeSamplerState(descriptor: samplerDescriptor) else {
            return nil
        }
        artSampler = sampler

        // Room for per-(pass, mesh, texture) aligned buckets.
        let bucketCount = 3 * GameRenderer.meshCount * GameRenderer.textureSlotCount
        let capacity = GameRenderer.maxInstances * MemoryLayout<DIInstance>.stride
                     + bucketCount * 256 + 4_096
        var buffers: [MTLBuffer] = []
        for _ in 0..<3 {
            guard let buffer = device.makeBuffer(length: capacity,
                                                 options: .storageModeShared) else {
                return nil
            }
            buffers.append(buffer)
        }
        instanceBuffers = buffers
    }

    private static func bucketKey(mesh: Int, texture: Int) -> Int {
        let slot = min(max(texture, 0), textureSlotCount - 1)
        return mesh * textureSlotCount + slot
    }

    /// Buckets the instance list by pass, mesh and art texture, then issues the
    /// instanced draws with the matching texture bound.
    func encode(_ encoder: MTLRenderCommandEncoder,
                scene: inout SceneUniforms,
                instances: UnsafePointer<DIInstance>?,
                opaque: Int32, translucent: Int32, additive: Int32) {
        let total = Int(opaque + translucent + additive)
        guard total > 0, let instances = instances, total <= GameRenderer.maxInstances else {
            return
        }

        let ranges: [(start: Int, end: Int)] = [
            (0, Int(opaque)),
            (Int(opaque), Int(opaque + translucent)),
            (Int(opaque + translucent), total)
        ]

        let keyCount = GameRenderer.meshCount * GameRenderer.textureSlotCount
        var counts = [[Int]](repeating: [Int](repeating: 0, count: keyCount), count: 3)
        for pass in 0..<3 {
            for index in ranges[pass].start..<ranges[pass].end {
                let mesh = Int(instances[index].mesh)
                guard mesh >= 0, mesh < GameRenderer.meshCount else { continue }
                let key = GameRenderer.bucketKey(mesh: mesh, texture: Int(instances[index].pad0))
                counts[pass][key] += 1
            }
        }

        // Region byte offsets, aligned so each draw starts on a clean boundary.
        var offsets = [[Int]](repeating: [Int](repeating: 0, count: keyCount), count: 3)
        var cursor = 0
        let alignment = 256
        for pass in 0..<3 {
            for key in 0..<keyCount {
                let aligned = (cursor + alignment - 1) & ~(alignment - 1)
                offsets[pass][key] = aligned
                cursor = aligned + counts[pass][key] * MemoryLayout<DIInstance>.stride
            }
        }
        guard cursor <= instanceBuffers[0].length else { return }

        let buffer = instanceBuffers[bufferCursor]
        bufferCursor = (bufferCursor + 1) % instanceBuffers.count
        let destination = buffer.contents().assumingMemoryBound(to: DIInstance.self)

        var writeCursor = offsets
        for pass in 0..<3 {
            for index in ranges[pass].start..<ranges[pass].end {
                let mesh = Int(instances[index].mesh)
                guard mesh >= 0, mesh < GameRenderer.meshCount else { continue }
                let key = GameRenderer.bucketKey(mesh: mesh, texture: Int(instances[index].pad0))
                destination[writeCursor[pass][key] / MemoryLayout<DIInstance>.stride] =
                    instances[index]
                writeCursor[pass][key] += MemoryLayout<DIInstance>.stride
            }
        }

        withUnsafeBytes(of: scene) { raw in
            if let base = raw.baseAddress {
                encoder.setVertexBytes(base, length: raw.count, index: 2)
                encoder.setFragmentBytes(base, length: raw.count, index: 2)
            }
        }
        encoder.setFragmentSamplerState(artSampler, index: 0)

        for pass in 0..<3 {
            encoder.setDepthStencilState(pass == 0 ? depthWriteState : depthReadState)
            encoder.setRenderPipelineState(pipelines[pass])
            encoder.setCullMode(.none)
            for key in 0..<keyCount {
                let count = counts[pass][key]
                if count == 0 { continue }
                let mesh = key / GameRenderer.textureSlotCount
                let texture = key % GameRenderer.textureSlotCount
                let target = meshes[mesh]
                encoder.setVertexBuffer(target.vertexBuffer, offset: 0, index: 0)
                encoder.setVertexBuffer(buffer, offset: offsets[pass][key], index: 1)
                if let art = textures[texture] {
                    encoder.setFragmentTexture(art, index: 0)
                } else {
                    encoder.setFragmentTexture(whiteTexture, index: 0)
                }
                encoder.drawIndexedPrimitives(type: .triangle,
                                              indexCount: target.indexCount,
                                              indexType: .uint16,
                                              indexBuffer: target.indexBuffer,
                                              indexBufferOffset: 0,
                                              instanceCount: count)
            }
        }
    }
}
