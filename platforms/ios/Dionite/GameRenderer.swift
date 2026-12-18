// ============================================================================
// Dionite — Metal snapshot renderer.
//
// Draws the per-frame `DIInstance` list produced by the C++ runtime. Six
// primitive 3D meshes (quad, box, capsule, sphere, cone, cylinder) live in
// static vertex buffers; generated model parts (mesh ids >= DI_MODEL_MESH_BASE
// = 64) are pulled lazily from the C++ model library through the C ABI
// (dionite_model_part_count / _part_info / _part_mesh) and cached in GPU
// buffers. The frame buffer of instances is bucketed by (pass, mesh, surface
// texture) so each combination becomes a single instanced draw call. Mesh ids
// 6..63 are reserved and skipped, so the retired sprite mesh id is never drawn.
// Surface art (assets/art) is loaded once as MTLTextures: ground and wall
// textures are sampled with mirrored world-space UVs. There is no
// sprite/billboard path.
//
// SceneUniforms must match `struct Scene` in Shaders.metal (208 bytes).
// ============================================================================
import Metal
import MetalKit
import simd

// MARK: - Scene uniforms

struct SceneUniforms {
    var viewProj = matrix_identity_float4x4
    var invViewProj = matrix_identity_float4x4
    var eye: SIMD4<Float> = .zero       // xyz = camera position, w = time
    var sun: SIMD4<Float> = .zero       // xyz = direction to sun, w = intensity
    var sunColor: SIMD4<Float> = .zero  // rgb = sun colour, w = ambient
    var fog: SIMD4<Float> = .zero       // rgb = fog colour, w = density
    var post: SIMD4<Float> = .zero      // x = exposure, y = shake, z/w = player X/Z
}

// MARK: - Procedural primitive meshes

private typealias MeshData = (vertices: [Float], indices: [UInt16])

enum MeshFactory {
    /// pos3 + normal3 + uv2 + colour4 + emissive + material (56 bytes, matches DIModelVertex)
    static let vertexStride = 14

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
                             nx, ny, nz, t, v, 1, 1, 1, 1, 0, 0]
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
        var vertices: [Float] = [0, centerY, 0, 0, normalY, 0, 0.5, 0.5, 1, 1, 1, 1, 0, 0]
        var indices: [UInt16] = []
        for segment in 0...segments {
            let theta = Float(segment) / Float(segments) * 2.0 * Float.pi
            let cosine = cos(theta)
            let sine = sin(theta)
            vertices += [radius * cosine, centerY, radius * sine,
                         0, normalY, 0, 0.5 + 0.5 * cosine, 0.5 + 0.5 * sine,
                         1, 1, 1, 1, 0, 0]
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
            -0.5, 0, -0.5, 0, 1, 0, 0, 0, 1, 1, 1, 1, 0, 0,
             0.5, 0, -0.5, 0, 1, 0, 1, 0, 1, 1, 1, 1, 0, 0,
             0.5, 0, 0.5, 0, 1, 0, 1, 1, 1, 1, 1, 1, 0, 0,
            -0.5, 0, 0.5, 0, 1, 0, 0, 1, 1, 1, 1, 1, 0, 0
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
                             face.normal.x, face.normal.y, face.normal.z, uv.x, uv.y,
                             1, 1, 1, 1, 0, 0]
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
}

// MARK: - Renderer

final class GameRenderer {
    /// The six 3D mesh primitives: quad, box, capsule, sphere, cone, cylinder.
    /// Mesh id 6 (the retired sprite id) and ids 7..63 are reserved and skipped.
    /// Model part meshes start at meshBase (DI_MODEL_MESH_BASE in Snapshot.h).
    static let meshCount = 6
    static let meshBase = 64
    static let maxInstances = 24_000

    /// Surface-atlas order; texture indices in DIInstance.pad0 match this table
    /// (see src/Game/GameRuntime.cpp; 0..4 ground, 5 wall). Each slot binds the
    /// photo-scan diffuse at texture 0 and its tangent-space normal map
    /// (`<name>_nor.jpg`) at texture 1. All other visible objects are 3D meshes
    /// and need no texture.
    static let textureNames = [
        "ground_verdant.jpg", "ground_ashen.jpg", "ground_crypt.jpg",
        "ground_frozen.jpg", "ground_sky.jpg", "wall_stone.jpg"
    ]
    static let normalNames = [
        "ground_verdant_nor.jpg", "ground_ashen_nor.jpg", "ground_crypt_nor.jpg",
        "ground_frozen_nor.jpg", "ground_sky_nor.jpg", "wall_stone_nor.jpg"
    ]
    static let textureSlotCount = textureNames.count

    /// Per-vertex material id 1..11 -> albedo + normal photo textures, bound
    /// as fragment textures 2..12 (albedo) and 13..23 (normal). Index i is
    /// material id i + 1: stone, plaster, wood, roof, metal, fabric, leather,
    /// bark, leaves, rock, dirt. Must match materialNames order in GameRuntime.
    static let materialTextureNames = [
        "wall_stone.jpg", "mat_plaster_diff.jpg", "mat_wood_diff.jpg",
        "mat_roof_diff.jpg", "mat_metal_diff.jpg", "mat_fabric_diff.jpg",
        "mat_leather_diff.jpg", "mat_bark_diff.jpg", "mat_leaves_diff.jpg",
        "mat_rock_diff.jpg", "mat_dirt_diff.jpg"
    ]
    static let materialNormalNames = [
        "wall_stone_nor.jpg", "mat_plaster_nor.jpg", "mat_wood_nor.jpg",
        "mat_roof_nor.jpg", "mat_metal_nor.jpg", "mat_fabric_nor.jpg",
        "mat_leather_nor.jpg", "mat_bark_nor.jpg", "mat_leaves_nor.jpg",
        "mat_rock_nor.jpg", "mat_dirt_nor.jpg"
    ]

    private struct Mesh {
        let vertexBuffer: MTLBuffer
        let indexBuffer: MTLBuffer
        let indexCount: Int
    }

    private let device: MTLDevice
    private var primitiveMeshes: [Mesh] = []
    private let pipelines: [MTLRenderPipelineState]
    private let skyPipeline: MTLRenderPipelineState
    private let depthWriteState: MTLDepthStencilState
    private let depthReadState: MTLDepthStencilState
    private let skyDepthState: MTLDepthStencilState
    private var instanceBuffers: [MTLBuffer] = []
    private let textures: [MTLTexture?]
    private let normalTextures: [MTLTexture?]
    private let materialTextures: [MTLTexture?]
    private let materialNormals: [MTLTexture?]
    private let whiteTexture: MTLTexture
    private let artSampler: MTLSamplerState
    private var bufferCursor = 0
    // Generated model part meshes, pulled from the C++ model library lazily.
    private var modelPartCount = 0
    private var modelMeshes: [Int: Mesh] = [:]

    init?(device: MTLDevice, pixelFormat: MTLPixelFormat, depthFormat: MTLPixelFormat) {
        guard let library = device.makeDefaultLibrary(),
              let vertexFunction = library.makeFunction(name: "vertex_instanced"),
              let fragmentFunction = library.makeFunction(name: "fragment_instanced"),
              let skyVertex = library.makeFunction(name: "vertex_sky"),
              let skyFragment = library.makeFunction(name: "fragment_sky") else {
            return nil
        }

        self.device = device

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
        descriptor.attributes[3].format = .float4
        descriptor.attributes[3].offset = 32
        descriptor.attributes[3].bufferIndex = 0
        descriptor.attributes[4].format = .float
        descriptor.attributes[4].offset = 48
        descriptor.attributes[4].bufferIndex = 0
        descriptor.attributes[5].format = .float
        descriptor.attributes[5].offset = 52
        descriptor.attributes[5].bufferIndex = 0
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

        // Sky pipeline: full-screen triangle, no depth write, tested as always
        // so it fills the background before the instanced geometry.
        let skyDescriptor = MTLRenderPipelineDescriptor()
        skyDescriptor.vertexFunction = skyVertex
        skyDescriptor.fragmentFunction = skyFragment
        skyDescriptor.colorAttachments[0].pixelFormat = pixelFormat
        skyDescriptor.depthAttachmentPixelFormat = depthFormat
        guard let builtSky = try? device.makeRenderPipelineState(descriptor: skyDescriptor) else {
            return nil
        }
        skyPipeline = builtSky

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

        depthDescriptor.depthCompareFunction = .always
        depthDescriptor.isDepthWriteEnabled = false
        guard let skyState = device.makeDepthStencilState(descriptor: depthDescriptor) else {
            return nil
        }
        skyDepthState = skyState

        let factories: [() -> MeshData] = [
            MeshFactory.quad, MeshFactory.box, MeshFactory.capsule,
            MeshFactory.sphere, MeshFactory.cone, MeshFactory.cylinder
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
        primitiveMeshes = builtMeshes

        // Load the individually painted art assets bundled under assets/art.
        let artRoot = Bundle.main.resourceURL?.appendingPathComponent("assets/art")
        let textureLoader = MTKTextureLoader(device: device)
        let textureOptions: [MTKTextureLoader.Option: Any] = [
            .SRGB: false,
            .generateMipmaps: true
        ]
        func loadArt(_ names: [String]) -> [MTLTexture?] {
            var loaded: [MTLTexture?] = []
            loaded.reserveCapacity(names.count)
            for name in names {
                guard let url = artRoot?.appendingPathComponent(name),
                      let texture = try? textureLoader.newTexture(URL: url, options: textureOptions) else {
                    loaded.append(nil)
                    continue
                }
                loaded.append(texture)
            }
            return loaded
        }
        textures = loadArt(GameRenderer.textureNames)
        normalTextures = loadArt(GameRenderer.normalNames)
        materialTextures = loadArt(GameRenderer.materialTextureNames)
        materialNormals = loadArt(GameRenderer.materialNormalNames)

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
        samplerDescriptor.maxAnisotropy = 8
        guard let sampler = device.makeSamplerState(descriptor: samplerDescriptor) else {
            return nil
        }
        artSampler = sampler

        // Initial room for per-(pass, mesh, texture) aligned buckets; the
        // buffers grow on demand when model part meshes are added.
        guard ensureInstanceBuffers(required: GameRenderer.maxInstances * MemoryLayout<DIInstance>.stride
                                    + 3 * GameRenderer.meshBase * GameRenderer.textureSlotCount * 256
                                    + 65_536) else { return nil }
    }

    private static func bucketKey(mesh: Int, texture: Int) -> Int {
        let slot = min(max(texture, 0), textureSlotCount - 1)
        return mesh * textureSlotCount + slot
    }

    private func ensureInstanceBuffers(required: Int) -> Bool {
        if let first = instanceBuffers.first, first.length >= required { return true }
        let length = required + 65_536
        var rebuilt: [MTLBuffer] = []
        for _ in 0..<3 {
            guard let buffer = device.makeBuffer(length: length,
                                                 options: .storageModeShared) else {
                return false
            }
            rebuilt.append(buffer)
        }
        instanceBuffers = rebuilt
        bufferCursor = 0
        return true
    }

    /// Refreshes the model part table when the runtime boots a new library.
    private func syncModelMeshes() {
        let partCount = max(0, Int(dionite_model_part_count()))
        if partCount != modelPartCount {
            modelPartCount = partCount
            modelMeshes.removeAll(keepingCapacity: true)
        }
    }

    /// Returns the GPU mesh for a DIInstance mesh id: primitives 0..5 come from
    /// the static table; model part meshes (>= 64) are pulled through the C ABI
    /// on first use and cached.
    private func mesh(forMeshId meshId: Int) -> Mesh? {
        if meshId < 0 { return nil }
        if meshId < GameRenderer.meshCount {
            return meshId < primitiveMeshes.count ? primitiveMeshes[meshId] : nil
        }
        guard meshId >= GameRenderer.meshBase,
              meshId < GameRenderer.meshBase + modelPartCount else { return nil }
        if let cached = modelMeshes[meshId] { return cached }
        guard let built = loadModelMesh(meshId) else { return nil }
        modelMeshes[meshId] = built
        return built
    }

    private func loadModelMesh(_ meshId: Int) -> Mesh? {
        var info = DIModelPartInfo()
        guard dionite_model_part_info(Int32(meshId), &info) == 1 else { return nil }
        let vertexCount = Int(info.vertexCount)
        let indexCount = Int(info.indexCount)
        guard vertexCount > 0, indexCount > 0, vertexCount <= 65_536 else { return nil }
        var vertices = [DIModelVertex](repeating: DIModelVertex(), count: vertexCount)
        var indices = [UInt32](repeating: 0, count: indexCount)
        let status = vertices.withUnsafeMutableBufferPointer { vp in
            indices.withUnsafeMutableBufferPointer { ip in
                dionite_model_part_mesh(Int32(meshId), vp.baseAddress, Int32(vertexCount),
                                        ip.baseAddress, Int32(indexCount))
            }
        }
        guard status == 1 else { return nil }
        var floats: [Float] = []
        floats.reserveCapacity(vertexCount * MeshFactory.vertexStride)
        for v in vertices {
            floats.append(v.px); floats.append(v.py); floats.append(v.pz)
            floats.append(v.nx); floats.append(v.ny); floats.append(v.nz)
            floats.append(v.u); floats.append(v.v)
            floats.append(v.r); floats.append(v.g); floats.append(v.b); floats.append(v.a)
            floats.append(v.emissive)
            floats.append(v.material)
        }
        var shorts: [UInt16] = []
        shorts.reserveCapacity(indexCount)
        for i in indices { shorts.append(UInt16(truncatingIfNeeded: i)) }
        guard let vertexBuffer = device.makeBuffer(bytes: floats,
                                                   length: floats.count * 4,
                                                   options: .storageModeShared),
              let indexBuffer = device.makeBuffer(bytes: shorts,
                                                  length: shorts.count * 2,
                                                  options: .storageModeShared) else {
            return nil
        }
        return Mesh(vertexBuffer: vertexBuffer, indexBuffer: indexBuffer,
                    indexCount: indexCount)
    }

    /// Buckets the instance list by pass, mesh and surface texture, then issues
    /// the instanced draws with the matching texture bound. Primitives 0..5 and
    /// model part meshes >= 64 can be drawn; reserved ids 6..63 are skipped.
    func encode(_ encoder: MTLRenderCommandEncoder,
                scene: inout SceneUniforms,
                instances: UnsafePointer<DIInstance>?,
                opaque: Int32, translucent: Int32, additive: Int32) {
        let total = Int(opaque + translucent + additive)
        guard total > 0, let instances = instances, total <= GameRenderer.maxInstances else {
            return
        }

        // Sky background first: full-screen triangle with no depth write.
        withUnsafeBytes(of: scene) { raw in
            if let base = raw.baseAddress {
                encoder.setVertexBytes(base, length: raw.count, index: 2)
                encoder.setFragmentBytes(base, length: raw.count, index: 2)
            }
        }
        encoder.setDepthStencilState(skyDepthState)
        encoder.setRenderPipelineState(skyPipeline)
        encoder.setCullMode(.none)
        encoder.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)

        syncModelMeshes()
        let slots = GameRenderer.meshBase + modelPartCount
        let ranges: [(start: Int, end: Int)] = [
            (0, Int(opaque)),
            (Int(opaque), Int(opaque + translucent)),
            (Int(opaque + translucent), total)
        ]

        let keyCount = slots * GameRenderer.textureSlotCount
        var counts = [[Int]](repeating: [Int](repeating: 0, count: keyCount), count: 3)
        for pass in 0..<3 {
            for index in ranges[pass].start..<ranges[pass].end {
                let meshId = Int(instances[index].mesh)
                guard mesh(forMeshId: meshId) != nil else { continue }
                let key = GameRenderer.bucketKey(mesh: meshId, texture: Int(instances[index].pad0))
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
        guard ensureInstanceBuffers(required: cursor) else { return }

        let buffer = instanceBuffers[bufferCursor]
        bufferCursor = (bufferCursor + 1) % instanceBuffers.count
        let destination = buffer.contents().assumingMemoryBound(to: DIInstance.self)

        var writeCursor = offsets
        for pass in 0..<3 {
            for index in ranges[pass].start..<ranges[pass].end {
                let meshId = Int(instances[index].mesh)
                guard mesh(forMeshId: meshId) != nil else { continue }
                let key = GameRenderer.bucketKey(mesh: meshId, texture: Int(instances[index].pad0))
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
        let matAlbedo: [MTLTexture] = materialTextures.map { $0 ?? whiteTexture }
        let matNormal: [MTLTexture] = materialNormals.map { $0 ?? whiteTexture }
        encoder.setFragmentTextures(matAlbedo, range: NSRange(location: 2, length: matAlbedo.count))
        encoder.setFragmentTextures(matNormal, range: NSRange(location: 13, length: matNormal.count))

        for pass in 0..<3 {
            encoder.setDepthStencilState(pass == 0 ? depthWriteState : depthReadState)
            encoder.setRenderPipelineState(pipelines[pass])
            encoder.setCullMode(.none)
            for key in 0..<keyCount {
                let count = counts[pass][key]
                if count == 0 { continue }
                let meshId = key / GameRenderer.textureSlotCount
                let texture = key % GameRenderer.textureSlotCount
                guard let target = mesh(forMeshId: meshId) else { continue }
                encoder.setVertexBuffer(target.vertexBuffer, offset: 0, index: 0)
                encoder.setVertexBuffer(buffer, offset: offsets[pass][key], index: 1)
                if let art = textures[texture] {
                    encoder.setFragmentTexture(art, index: 0)
                } else {
                    encoder.setFragmentTexture(whiteTexture, index: 0)
                }
                if let normal = normalTextures[texture] {
                    encoder.setFragmentTexture(normal, index: 1)
                } else {
                    encoder.setFragmentTexture(whiteTexture, index: 1)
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
