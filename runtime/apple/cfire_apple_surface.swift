import Foundation
import Metal
import MetalKit
import QuartzCore

public typealias CfireSurfFrameCb = @convention(c) (Float) -> Void
public typealias CfireSurfLifecycleCb = @convention(c) (Int32) -> Void
public typealias CfireSurfInputCb = @convention(c) (Int32, Float, Float, Float, Float, Int32, Int64) -> Void
public typealias CfireSurfMetricsCb = @convention(c) (Float, Float, Float, Float, Float, Float, Float, Int32, Int32) -> Void
public typealias CfireSurfGetFrameCb = @convention(c) (
    UnsafeMutablePointer<UnsafeRawPointer?>?,
    UnsafeMutablePointer<Int32>?,
    UnsafeMutablePointer<Float>?,
    UnsafeMutablePointer<Float>?,
    UnsafeMutablePointer<Float>?,
    UnsafeMutablePointer<Float>?,
    UnsafeMutablePointer<Float>?
) -> Void
public typealias CfireSurfSyncAtlasCb = @convention(c) (
    UnsafeMutablePointer<UnsafeRawPointer?>?,
    UnsafeMutablePointer<Int32>?,
    UnsafeMutablePointer<Int32>?,
    UnsafeMutablePointer<Int32>?,
    UnsafeMutablePointer<Int32>?,
    UnsafeMutablePointer<Int32>?,
    UnsafeMutablePointer<Int32>?,
    UnsafeMutablePointer<Int32>?
) -> Void
public typealias CfireSurfGetTexCb = @convention(c) (
    Int32,
    UnsafeMutablePointer<UnsafeRawPointer?>?,
    UnsafeMutablePointer<Int32>?,
    UnsafeMutablePointer<Int32>?
) -> Void

@_silgen_name("cfire_surface_metallib_ptr")
private func cfire_surface_metallib_ptr() -> UnsafeRawPointer
@_silgen_name("cfire_surface_metallib_len")
private func cfire_surface_metallib_len() -> UInt
@_silgen_name("cfire_surface_metallib_binary")
private func cfire_surface_metallib_binary() -> Int32

private struct CfireGpuCmd {
    var kind: UInt32 = 0
    var flags: UInt32 = 0
    var extra0: Float = 0
    var extra1: Float = 0
    var bounds: SIMD4<Float> = .zero
    var geom: SIMD4<Float> = .zero
    var clip: SIMD4<Float> = .zero
    var fill: SIMD4<Float> = .zero
    var border: SIMD4<Float> = .zero
}

private struct CfireFrameUniforms {
    var viewport_pt: SIMD2<Float> = .zero
    var dpi_scale: Float = 1.0
    var time_sec: Float = 0.0
}

private final class CfireSurfaceRuntime: @unchecked Sendable {
    static let shared = CfireSurfaceRuntime()

    let lock = NSLock()
    var onFrame: CfireSurfFrameCb?
    var onLifecycle: CfireSurfLifecycleCb?
    var onInput: CfireSurfInputCb?
    var onMetrics: CfireSurfMetricsCb?
    var onGetFrame: CfireSurfGetFrameCb?
    var onSyncAtlas: CfireSurfSyncAtlasCb?
    var onGetTex: CfireSurfGetTexCb?

    var appTitle: String = "cfire"
    var initW: Int = 430
    var initH: Int = 932
    var customCacheDir: String = ""

    var frameMode: Int32 = 0 // 0=Adaptive, 1=OnDemand, 2=Continuous
    var activeFramesLeft: Int32 = 6
    var ambientFps: Int32 = 0
    var needsRedrawFlag: Bool = true
    var lastFrameTicks: CFTimeInterval = 0
    var isBackgrounded: Bool = false

    var device: MTLDevice?
    var queue: MTLCommandQueue?
    var fastPSO: MTLRenderPipelineState?
    var richPSO: MTLRenderPipelineState?
    var atlasTex: MTLTexture?
    var fallbackTex: MTLTexture?
    var offscreenTex: MTLTexture?
    var offscreenW: Int = 0
    var offscreenH: Int = 0
    var textures: [Int32: MTLTexture] = [:]
    var customSources: [UInt32: String] = [:]
    var customPSOs: [UInt32: MTLRenderPipelineState] = [:]
    var customFailed: Set<UInt32> = []
    var lastCommandBuffer: MTLCommandBuffer?
    var cmdBufs: [MTLBuffer?] = [nil, nil, nil]
    var cmdCaps: [Int] = [0, 0, 0]
    var cmdSlot: Int = 0
    let frameSem = DispatchSemaphore(value: 3)

    weak var mtkView: MTKView?
#if os(macOS)
    var macAppDel: AnyObject?
    var macWinDel: AnyObject?
    var macStopping: Bool = false
#elseif os(iOS)
    weak var window: AnyObject?
#endif

    func pushInput(_ kind: Int32, _ x: Float, _ y: Float, _ dx: Float, _ dy: Float, _ keyCode: Int32) {
        let ts = Int64(CACurrentMediaTime() * 1_000_000.0)
        onInput?(kind, x, y, dx, dy, keyCode, ts)
        wake(mode: nil, activeFrames: 4, ambient: nil, forceRedraw: true)
    }

    func updateMetrics(w: Float, h: Float, scale: Float, top: Float, bottom: Float, left: Float, right: Float, dark: Bool) {
        let lowPower: Int32 = ProcessInfo.processInfo.isLowPowerModeEnabled ? 1 : 0
        onMetrics?(w, h, scale, top, bottom, left, right, dark ? 1 : 0, lowPower)
    }

    func effectiveCapFps() -> Int {
        var cap = 120
        if ProcessInfo.processInfo.isLowPowerModeEnabled {
            cap = min(cap, 60)
        }
        let thermal = ProcessInfo.processInfo.thermalState
        if thermal == .serious || thermal == .critical {
            cap = min(cap, 30)
        }
        return cap
    }

    func applyPacingOnMain(_ view: MTKView?) {
        guard let v = view ?? mtkView else { return }
        lock.lock()
        let bg = isBackgrounded
        let mode = frameMode
        let act = activeFramesLeft
        let amb = ambientFps
        let need = needsRedrawFlag
        lock.unlock()

        if bg {
            v.isPaused = true
            return
        }
        let cap = effectiveCapFps()
        if mode == 2 { // Continuous
            v.enableSetNeedsDisplay = false
            v.preferredFramesPerSecond = cap
            v.isPaused = false
        } else if mode == 1 { // OnDemand
            v.enableSetNeedsDisplay = true
            v.isPaused = true
            if need || act > 0 {
                #if os(iOS)
                v.setNeedsDisplay()
                #elseif os(macOS)
                v.needsDisplay = true
                #endif
            }
        } else { // Adaptive 0 / 30 / 120 Hz
            if act > 0 || need {
                v.enableSetNeedsDisplay = false
                v.preferredFramesPerSecond = cap
                v.isPaused = false
            } else if amb > 0 {
                v.enableSetNeedsDisplay = false
                v.preferredFramesPerSecond = max(1, min(Int(amb), cap))
                v.isPaused = false
            } else {
                v.isPaused = true
                v.enableSetNeedsDisplay = true
            }
        }
    }

    func wake(mode: Int32?, activeFrames: Int32?, ambient: Int32?, forceRedraw: Bool) {
        lock.lock()
        if let m = mode { frameMode = m }
        if let a = activeFrames { activeFramesLeft = max(activeFramesLeft, a) }
        if let amb = ambient { ambientFps = max(0, amb) }
        if forceRedraw { needsRedrawFlag = true }
        lock.unlock()

        if Thread.isMainThread {
            applyPacingOnMain(nil)
        } else {
            DispatchQueue.main.async { [weak self] in
                self?.applyPacingOnMain(nil)
            }
        }
    }

    private func make1x1Texture(dev: MTLDevice, pixelFormat: MTLPixelFormat, bytes: [UInt8]) -> MTLTexture? {
        let td = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: pixelFormat, width: 1, height: 1, mipmapped: false)
        td.usage = .shaderRead
        guard let tex = dev.makeTexture(descriptor: td) else { return nil }
        bytes.withUnsafeBytes { raw in
            if let base = raw.baseAddress {
                tex.replace(region: MTLRegionMake2D(0, 0, 1, 1), mipmapLevel: 0, withBytes: base, bytesPerRow: bytes.count)
            }
        }
        return tex
    }

    private func loadArchive(dev: MTLDevice, tag: String) -> MTLBinaryArchive? {
#if !targetEnvironment(simulator)
        if #available(iOS 14.0, macOS 11.0, *), !customCacheDir.isEmpty {
            let url = URL(fileURLWithPath: customCacheDir).appendingPathComponent("\(tag).metallibcache")
            try? FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
            let desc = MTLBinaryArchiveDescriptor()
            if FileManager.default.fileExists(atPath: url.path) {
                desc.url = url
            }
            return try? dev.makeBinaryArchive(descriptor: desc)
        }
#endif
        return nil
    }

    private func saveArchive(_ archive: MTLBinaryArchive?, tag: String) {
#if !targetEnvironment(simulator)
        if #available(iOS 14.0, macOS 11.0, *), let arch = archive, !customCacheDir.isEmpty {
            let url = URL(fileURLWithPath: customCacheDir).appendingPathComponent("\(tag).metallibcache")
            try? arch.serialize(to: url)
        }
#endif
    }

    private func makePSO(dev: MTLDevice, vs: MTLFunction, fs: MTLFunction, fmt: MTLPixelFormat, arch: MTLBinaryArchive?) -> MTLRenderPipelineState? {
        let rpd = MTLRenderPipelineDescriptor()
        rpd.vertexFunction = vs
        rpd.fragmentFunction = fs
        rpd.colorAttachments[0].pixelFormat = fmt
        rpd.colorAttachments[0].isBlendingEnabled = true
        rpd.colorAttachments[0].rgbBlendOperation = .add
        rpd.colorAttachments[0].alphaBlendOperation = .add
        rpd.colorAttachments[0].sourceRGBBlendFactor = .sourceAlpha
        rpd.colorAttachments[0].destinationRGBBlendFactor = .oneMinusSourceAlpha
        rpd.colorAttachments[0].sourceAlphaBlendFactor = .one
        rpd.colorAttachments[0].destinationAlphaBlendFactor = .oneMinusSourceAlpha
        if #available(iOS 14.0, macOS 11.0, *), let arch {
            rpd.binaryArchives = [arch]
            try? arch.addRenderPipelineFunctions(descriptor: rpd)
        }
        return try? dev.makeRenderPipelineState(descriptor: rpd)
    }

    func ensureMetal(dev: MTLDevice?, colorFmt: MTLPixelFormat = .bgra8Unorm) -> Bool {
        guard let dev = dev ?? self.device ?? MTLCreateSystemDefaultDevice() else { return false }
        if self.device != nil && self.fastPSO != nil && self.richPSO != nil {
            return true
        }
        self.device = dev
        self.queue = dev.makeCommandQueue()
        self.fallbackTex = make1x1Texture(dev: dev, pixelFormat: .rgba8Unorm, bytes: [0, 0, 0, 0])
        if self.atlasTex == nil {
            self.atlasTex = make1x1Texture(dev: dev, pixelFormat: .r8Unorm, bytes: [0])
        }

        let lib: MTLLibrary
        let rawPtr = cfire_surface_metallib_ptr()
        let rawLen = Int(cfire_surface_metallib_len())
        if cfire_surface_metallib_binary() != 0 {
            let data = Data(bytes: rawPtr, count: rawLen)
            guard let built = try? data.withUnsafeBytes({ (buf: UnsafeRawBufferPointer) -> MTLLibrary in
                let dd = DispatchData(bytes: buf)
                return try dev.makeLibrary(data: dd)
            }) else { return false }
            lib = built
        } else {
            let cstr = rawPtr.assumingMemoryBound(to: CChar.self)
            let src = String(cString: cstr)
            let opts = MTLCompileOptions()
            guard let built = try? dev.makeLibrary(source: src, options: opts) else { return false }
            lib = built
        }

        guard let vs = lib.makeFunction(name: "cfire_ui_vertex"),
              let fastFs = lib.makeFunction(name: "cfire_ui_fast_fragment"),
              let richFs = lib.makeFunction(name: "cfire_ui_rich_fragment") else {
            return false
        }

        let arch = loadArchive(dev: dev, tag: "core_ui")
        guard let fp = makePSO(dev: dev, vs: vs, fs: fastFs, fmt: colorFmt, arch: arch),
              let rp = makePSO(dev: dev, vs: vs, fs: richFs, fmt: colorFmt, arch: arch) else {
            return false
        }
        saveArchive(arch, tag: "core_ui")
        self.fastPSO = fp
        self.richPSO = rp
        return true
    }

    private func compileCustomPSO(id: UInt32, src: String, colorFmt: MTLPixelFormat) -> MTLRenderPipelineState? {
        if let existing = customPSOs[id] { return existing }
        if customFailed.contains(id) { return nil }
        guard let dev = device else { return nil }

        let wrapper = """
        #include <metal_stdlib>
        using namespace metal;
        struct CfireDrawCmd {
            uint kind; uint flags; float extra0; float extra1;
            float4 bounds; float4 geom; float4 clip; float4 fill; float4 border;
        };
        struct CfireFrameUniforms { float2 viewport_pt; float dpi_scale; float time_sec; };
        struct CfireVSOut {
            float4 position [[position]];
            float2 world_pt; float2 local_pt; float2 size_pt; float2 uv; uint cmd_idx [[flat]];
        };
        \(src)
        vertex CfireVSOut cfire_custom_vs(
            uint vid [[vertex_id]], uint iid [[instance_id]],
            const device CfireDrawCmd* cmds [[buffer(0)]],
            constant CfireFrameUniforms& u [[buffer(1)]]
        ) {
            const float2 quad[6] = {
                float2(0.0, 0.0), float2(1.0, 0.0), float2(0.0, 1.0),
                float2(1.0, 0.0), float2(1.0, 1.0), float2(0.0, 1.0)
            };
            float2 corner = quad[vid];
            CfireDrawCmd cmd = cmds[iid];
            float2 raw_pt = cmd.bounds.xy + corner * cmd.bounds.zw;
            float2 clipped_pt = clamp(raw_pt, cmd.clip.xy, cmd.clip.zw);
            float2 adj_corner = (clipped_pt - cmd.bounds.xy) / max(cmd.bounds.zw, float2(1e-5));
            float2 ndc = (clipped_pt / max(u.viewport_pt, float2(1.0))) * 2.0 - 1.0;
            ndc.y = -ndc.y;
            CfireVSOut out;
            out.position = float4(ndc, 0.0, 1.0);
            out.world_pt = clipped_pt;
            out.local_pt = adj_corner * cmd.bounds.zw;
            out.size_pt = max(cmd.bounds.zw, float2(1e-4));
            out.uv = adj_corner;
            out.cmd_idx = iid;
            return out;
        }
        fragment float4 cfire_custom_fs(
            CfireVSOut in [[stage_in]],
            const device CfireDrawCmd* cmds [[buffer(0)]],
            constant CfireFrameUniforms& u [[buffer(1)]]
        ) {
            CfireDrawCmd cmd = cmds[in.cmd_idx];
            float aa = 0.75 / max(u.dpi_scale, 1.0);
            float2 world_pt = in.position.xy / max(u.dpi_scale, 1.0);
            float2 local_pt = world_pt - cmd.bounds.xy;
            float4 p1 = float4(cmd.extra0, cmd.extra1, float((cmd.flags >> 16u) & 0xFFFFu), float(cmd.flags & 0xFFFFu));
            return cfire_custom_effect(local_pt, in.size_pt, cmd.fill, cmd.border, cmd.geom, p1, u.time_sec, aa);
        }
        """

        guard let lib = try? dev.makeLibrary(source: wrapper, options: MTLCompileOptions()),
              let vs = lib.makeFunction(name: "cfire_custom_vs"),
              let fs = lib.makeFunction(name: "cfire_custom_fs") else {
            customFailed.insert(id)
            return nil
        }
        let arch = loadArchive(dev: dev, tag: "custom_\(id)")
        guard let pso = makePSO(dev: dev, vs: vs, fs: fs, fmt: colorFmt, arch: arch) else {
            customFailed.insert(id)
            return nil
        }
        saveArchive(arch, tag: "custom_\(id)")
        customPSOs[id] = pso
        return pso
    }

    func syncAtlas() {
        guard let dev = device else { return }
        var ptr: UnsafeRawPointer? = nil
        var sz: Int32 = 0
        var dirty: Int32 = 0
        var reallocFlag: Int32 = 0
        var x0: Int32 = 0, y0: Int32 = 0, x1: Int32 = 0, y1: Int32 = 0
        onSyncAtlas?(&ptr, &sz, &dirty, &reallocFlag, &x0, &y0, &x1, &y1)
        guard let base = ptr, sz > 0 else { return }

        let needNew = (atlasTex == nil) || (atlasTex!.width != Int(sz)) || (reallocFlag != 0)
        if needNew {
            let td = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .r8Unorm, width: Int(sz), height: Int(sz), mipmapped: false)
            td.usage = .shaderRead
            if let tex = dev.makeTexture(descriptor: td) {
                tex.replace(region: MTLRegionMake2D(0, 0, Int(sz), Int(sz)), mipmapLevel: 0, withBytes: base, bytesPerRow: Int(sz))
                atlasTex = tex
            }
        } else if dirty != 0, let tex = atlasTex {
            let cx0 = max(0, min(Int(x0), Int(sz) - 1))
            let cy0 = max(0, min(Int(y0), Int(sz) - 1))
            let cw = max(1, min(Int(x1) - cx0, Int(sz) - cx0))
            let ch = max(1, min(Int(y1) - cy0, Int(sz) - cy0))
            let offsetPtr = base.advanced(by: cy0 * Int(sz) + cx0)
            tex.replace(region: MTLRegionMake2D(cx0, cy0, cw, ch), mipmapLevel: 0, withBytes: offsetPtr, bytesPerRow: Int(sz))
        }
    }

    func ensureTexture(slot: Int32) -> MTLTexture? {
        if let cached = textures[slot] { return cached }
        guard let dev = device else { return fallbackTex }
        var ptr: UnsafeRawPointer? = nil
        var w: Int32 = 0
        var h: Int32 = 0
        onGetTex?(slot, &ptr, &w, &h)
        guard let base = ptr, w > 0, h > 0 else { return fallbackTex }
        let td = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba8Unorm, width: Int(w), height: Int(h), mipmapped: false)
        td.usage = .shaderRead
        guard let tex = dev.makeTexture(descriptor: td) else { return fallbackTex }
        tex.replace(region: MTLRegionMake2D(0, 0, Int(w), Int(h)), mipmapLevel: 0, withBytes: base, bytesPerRow: Int(w) * 4)
        textures[slot] = tex
        return tex
    }

    func encodeDrawCalls(
        enc: MTLRenderCommandEncoder,
        cmdsPtr: UnsafeRawPointer,
        count: Int,
        uni: inout CfireFrameUniforms,
        colorFmt: MTLPixelFormat
    ) {
        guard count > 0, let dev = device, let fastPSO, let richPSO else { return }
        let stride = MemoryLayout<CfireGpuCmd>.stride
        let needBytes = count * stride
        let slot = cmdSlot
        cmdSlot = (cmdSlot + 1) % 3
        if cmdBufs[slot] == nil || cmdCaps[slot] < needBytes {
            let allocBytes = max(needBytes, 4096)
            cmdBufs[slot] = dev.makeBuffer(length: allocBytes, options: .storageModeShared)
            cmdCaps[slot] = allocBytes
        }
        guard let gpuBuf = cmdBufs[slot] else { return }
        memcpy(gpuBuf.contents(), cmdsPtr, needBytes)

        enc.setVertexBuffer(gpuBuf, offset: 0, index: 0)
        enc.setVertexBytes(&uni, length: MemoryLayout<CfireFrameUniforms>.stride, index: 1)
        enc.setFragmentBuffer(gpuBuf, offset: 0, index: 0)
        enc.setFragmentBytes(&uni, length: MemoryLayout<CfireFrameUniforms>.stride, index: 1)
        enc.setFragmentTexture(atlasTex ?? fallbackTex, index: 0)
        enc.setFragmentTexture(fallbackTex, index: 1)

        let rawCmds = cmdsPtr.assumingMemoryBound(to: CfireGpuCmd.self)
        enum BatchKind: Equatable { case fast, rich, custom(UInt32) }
        func classify(_ c: CfireGpuCmd) -> BatchKind {
            switch c.kind {
            case 2, 5, 6: return .rich
            case 7: return .custom((c.flags >> 16) & 0xFFFF)
            default: return .fast
            }
        }

        var idx = 0
        var lastBoundTexSlot: Int32 = -1
        while idx < count {
            let kind = classify(rawCmds[idx])
            switch kind {
            case .fast:
                // Break fast batches on Texture slot transitions so texture(1) stays exact
                var end = idx + 1
                if rawCmds[idx].kind == 4 {
                    let tslot = Int32((rawCmds[idx].flags >> 16) & 0xFFFF)
                    if tslot != lastBoundTexSlot {
                        enc.setFragmentTexture(ensureTexture(slot: tslot), index: 1)
                        lastBoundTexSlot = tslot
                    }
                    while end < count && classify(rawCmds[end]) == .fast {
                        if rawCmds[end].kind == 4 && Int32((rawCmds[end].flags >> 16) & 0xFFFF) != tslot {
                            break
                        }
                        end += 1
                    }
                } else {
                    while end < count && classify(rawCmds[end]) == .fast && rawCmds[end].kind != 4 {
                        end += 1
                    }
                }
                let off = idx * stride
                enc.setRenderPipelineState(fastPSO)
                enc.setVertexBufferOffset(off, index: 0)
                enc.setFragmentBufferOffset(off, index: 0)
                enc.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 6, instanceCount: end - idx)
                idx = end

            case .rich:
                var end = idx + 1
                while end < count && classify(rawCmds[end]) == .rich {
                    end += 1
                }
                let off = idx * stride
                enc.setRenderPipelineState(richPSO)
                enc.setVertexBufferOffset(off, index: 0)
                enc.setFragmentBufferOffset(off, index: 0)
                enc.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 6, instanceCount: end - idx)
                idx = end

            case .custom(let effId):
                var pso: MTLRenderPipelineState? = customPSOs[effId]
                if pso == nil, let src = customSources[effId] {
                    pso = compileCustomPSO(id: effId, src: src, colorFmt: colorFmt)
                }
                let off = idx * stride
                if let pso {
                    enc.setRenderPipelineState(pso)
                } else {
                    enc.setRenderPipelineState(fastPSO) // safe solid fallback
                }
                enc.setVertexBufferOffset(off, index: 0)
                enc.setFragmentBufferOffset(off, index: 0)
                enc.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 6, instanceCount: 1)
                idx += 1
            }
        }
    }

    func renderLiveFrame(_ view: MTKView) {
        lock.lock()
        let bg = isBackgrounded
        lock.unlock()
        if bg { return }

        guard ensureMetal(dev: view.device, colorFmt: view.colorPixelFormat),
              let queue else { return }

        let now = CACurrentMediaTime()
        let dt: Float = (lastFrameTicks > 0) ? min(max(Float(now - lastFrameTicks), 1.0 / 240.0), 0.1) : (1.0 / 60.0)
        lastFrameTicks = now

        let sz = view.bounds.size
        #if os(iOS)
        let scale = Float(view.contentScaleFactor)
        let dark = (view.traitCollection.userInterfaceStyle == .dark)
        let sa = view.safeAreaInsets
        updateMetrics(w: Float(sz.width), h: Float(sz.height), scale: scale,
                      top: Float(sa.top), bottom: Float(sa.bottom), left: Float(sa.left), right: Float(sa.right), dark: dark)
        #elseif os(macOS)
        let scale = Float(view.window?.backingScaleFactor ?? 2.0)
        let dark = NSApp.effectiveAppearance.bestMatch(from: [.darkAqua, .aqua]) == .darkAqua
        updateMetrics(w: Float(sz.width), h: Float(sz.height), scale: scale,
                      top: 0, bottom: 0, left: 0, right: 0, dark: dark)
        #endif

        onFrame?(dt)

        var ptr: UnsafeRawPointer? = nil
        var count: Int32 = 0
        var cr: Float = 0, cg: Float = 0, cbCol: Float = 0, ca: Float = 1
        var timeSec: Float = 0
        onGetFrame?(&ptr, &count, &cr, &cg, &cbCol, &ca, &timeSec)

        _ = frameSem.wait(timeout: .distantFuture)
        guard let rpd = view.currentRenderPassDescriptor,
              let drawable = view.currentDrawable,
              let cb = queue.makeCommandBuffer() else {
            frameSem.signal()
            return
        }
        rpd.colorAttachments[0].clearColor = MTLClearColor(red: Double(cr), green: Double(cg), blue: Double(cbCol), alpha: Double(ca))
        rpd.colorAttachments[0].loadAction = .clear
        rpd.colorAttachments[0].storeAction = .store

        syncAtlas()

        var uni = CfireFrameUniforms(
            viewport_pt: SIMD2<Float>(Float(max(sz.width, 1.0)), Float(max(sz.height, 1.0))),
            dpi_scale: scale,
            time_sec: timeSec
        )
        if let enc = cb.makeRenderCommandEncoder(descriptor: rpd) {
            if let base = ptr, count > 0 {
                encodeDrawCalls(enc: enc, cmdsPtr: base, count: Int(count), uni: &uni, colorFmt: view.colorPixelFormat)
            }
            enc.endEncoding()
        }
        cb.addCompletedHandler { [weak self] _ in
            self?.frameSem.signal()
        }
        lastCommandBuffer = cb
        cb.present(drawable)
        cb.commit()

        lock.lock()
        if activeFramesLeft > 0 { activeFramesLeft -= 1 }
        needsRedrawFlag = false
        lock.unlock()
        applyPacingOnMain(view)
    }

    func renderOffscreen(widthPx: Int32, heightPx: Int32, scale: Float, outRgba: UnsafeMutablePointer<UInt8>) -> Int32 {
        return autoreleasepool {
            guard widthPx > 0, heightPx > 0, ensureMetal(dev: nil, colorFmt: .bgra8Unorm),
                  let dev = device, let queue else { return 0 }

            var ptr: UnsafeRawPointer? = nil
            var count: Int32 = 0
            var cr: Float = 0, cg: Float = 0, cbCol: Float = 0, ca: Float = 1
            var timeSec: Float = 0
            onGetFrame?(&ptr, &count, &cr, &cg, &cbCol, &ca, &timeSec)

            syncAtlas()

            let pw = Int(widthPx)
            let ph = Int(heightPx)
            if offscreenTex == nil || offscreenW != pw || offscreenH != ph {
                offscreenTex = nil
                offscreenW = 0
                offscreenH = 0
                let td = MTLTextureDescriptor.texture2DDescriptor(
                    pixelFormat: .bgra8Unorm, width: pw, height: ph, mipmapped: false
                )
                td.usage = [.renderTarget, .shaderRead]
                #if os(macOS)
                td.storageMode = dev.hasUnifiedMemory ? .shared : .managed
                #else
                td.storageMode = .shared
                #endif
                if let newTex = dev.makeTexture(descriptor: td) {
                    offscreenTex = newTex
                    offscreenW = pw
                    offscreenH = ph
                }
            }
            guard let tex = offscreenTex,
                  let cmdBuf = queue.makeCommandBuffer() else { return 0 }

            let rpd = MTLRenderPassDescriptor()
            rpd.colorAttachments[0].texture = tex
            rpd.colorAttachments[0].loadAction = .clear
            rpd.colorAttachments[0].storeAction = .store
            rpd.colorAttachments[0].clearColor = MTLClearColor(red: Double(cr), green: Double(cg), blue: Double(cbCol), alpha: Double(ca))

            let s = max(scale, 0.5)
            var uni = CfireFrameUniforms(
                viewport_pt: SIMD2<Float>(Float(widthPx) / s, Float(heightPx) / s),
                dpi_scale: s,
                time_sec: timeSec
            )
            if let enc = cmdBuf.makeRenderCommandEncoder(descriptor: rpd) {
                if let base = ptr, count > 0 {
                    encodeDrawCalls(enc: enc, cmdsPtr: base, count: Int(count), uni: &uni, colorFmt: .bgra8Unorm)
                }
                enc.endEncoding()
            }
            #if os(macOS)
            if !dev.hasUnifiedMemory, let blit = cmdBuf.makeBlitCommandEncoder() {
                blit.synchronize(resource: tex)
                blit.endEncoding()
            }
            #endif
            cmdBuf.commit()
            cmdBuf.waitUntilCompleted()

            let bpr = Int(widthPx) * 4
            tex.getBytes(outRgba, bytesPerRow: bpr, from: MTLRegionMake2D(0, 0, Int(widthPx), Int(heightPx)), mipmapLevel: 0)
            // Swizzle BGRA -> RGBA in place
            let pxCount = Int(widthPx) * Int(heightPx)
            for i in 0..<pxCount {
                let off = i * 4
                let b = outRgba[off + 0]
                let r = outRgba[off + 2]
                outRgba[off + 0] = r
                outRgba[off + 2] = b
            }
            return 1
        }
    }
}

#if os(iOS)
import UIKit

private final class CfireIosMTKView: MTKView, MTKViewDelegate {
    private var lastTouchPt = CGPoint.zero

    init(frame: CGRect, dev: MTLDevice) {
        super.init(frame: frame, device: dev)
        delegate = self
        colorPixelFormat = .bgra8Unorm
        framebufferOnly = true
        preferredFramesPerSecond = CfireSurfaceRuntime.shared.effectiveCapFps()
        isMultipleTouchEnabled = false
    }

    required init(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    func mtkView(_ view: MTKView, drawableSizeWillChange size: CGSize) {
        CfireSurfaceRuntime.shared.wake(mode: nil, activeFrames: 4, ambient: nil, forceRedraw: true)
    }

    func draw(in view: MTKView) {
        CfireSurfaceRuntime.shared.renderLiveFrame(view)
    }

    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
        guard let t = touches.first else { return }
        let p = t.location(in: self)
        lastTouchPt = p
        CfireSurfaceRuntime.shared.pushInput(1, Float(p.x), Float(p.y), 0, 0, 0)
    }

    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
        guard let t = touches.first else { return }
        let p = t.location(in: self)
        let dx = Float(p.x - lastTouchPt.x)
        let dy = Float(p.y - lastTouchPt.y)
        lastTouchPt = p
        CfireSurfaceRuntime.shared.pushInput(2, Float(p.x), Float(p.y), dx, dy, 0)
    }

    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
        guard let t = touches.first else { return }
        let p = t.location(in: self)
        CfireSurfaceRuntime.shared.pushInput(3, Float(p.x), Float(p.y), 0, 0, 0)
    }

    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
        guard let t = touches.first else { return }
        let p = t.location(in: self)
        CfireSurfaceRuntime.shared.pushInput(4, Float(p.x), Float(p.y), 0, 0, 0)
    }
}

private final class CfireIosViewController: UIViewController {
    override var prefersStatusBarHidden: Bool { false }
    override var preferredStatusBarStyle: UIStatusBarStyle { .lightContent }
}

@objc(CfireSurfaceSceneDelegate)
public final class CfireSurfaceSceneDelegate: UIResponder, UIWindowSceneDelegate {
    public var window: UIWindow?

    public func scene(
        _ scene: UIScene,
        willConnectTo session: UISceneSession,
        options connectionOptions: UIScene.ConnectionOptions
    ) {
        _ = session
        _ = connectionOptions
        guard let ws = scene as? UIWindowScene else { return }
        let win = UIWindow(windowScene: ws)
        let vc = CfireIosViewController()
        vc.view.backgroundColor = .black
        if let dev = MTLCreateSystemDefaultDevice() {
            let mtk = CfireIosMTKView(frame: vc.view.bounds, dev: dev)
            mtk.autoresizingMask = [.flexibleWidth, .flexibleHeight]
            _ = CfireSurfaceRuntime.shared.ensureMetal(dev: dev, colorFmt: mtk.colorPixelFormat)
            vc.view.addSubview(mtk)
            CfireSurfaceRuntime.shared.mtkView = mtk
        }
        win.rootViewController = vc
        win.makeKeyAndVisible()
        self.window = win
        CfireSurfaceRuntime.shared.window = win
        CfireSurfaceRuntime.shared.onLifecycle?(1)
    }

    public func sceneDidBecomeActive(_ scene: UIScene) {
        _ = scene
        let rt = CfireSurfaceRuntime.shared
        rt.lock.lock()
        rt.isBackgrounded = false
        rt.lock.unlock()
        rt.onLifecycle?(1)
        rt.wake(mode: nil, activeFrames: 4, ambient: nil, forceRedraw: true)
    }

    public func sceneDidEnterBackground(_ scene: UIScene) {
        _ = scene
        let rt = CfireSurfaceRuntime.shared
        rt.lock.lock()
        rt.isBackgrounded = true
        let lastCB = rt.lastCommandBuffer
        rt.lock.unlock()
        rt.mtkView?.isPaused = true
        lastCB?.waitUntilCompleted()
        rt.onLifecycle?(0)
    }
}

private final class CfireIosSurfaceAppDelegate: UIResponder, UIApplicationDelegate {
    func application(
        _ application: UIApplication,
        configurationForConnecting connectingSceneSession: UISceneSession,
        options: UIScene.ConnectionOptions
    ) -> UISceneConfiguration {
        _ = application
        _ = options
        let cfg = UISceneConfiguration(name: "Default Configuration", sessionRole: connectingSceneSession.role)
        cfg.delegateClass = CfireSurfaceSceneDelegate.self
        return cfg
    }
}

#elseif os(macOS)
import AppKit

private final class CfireMacMTKView: MTKView, MTKViewDelegate {
    private var lastPt = NSPoint.zero

    init(frame: NSRect, dev: MTLDevice) {
        super.init(frame: frame, device: dev)
        delegate = self
        colorPixelFormat = .bgra8Unorm
        framebufferOnly = true
        preferredFramesPerSecond = CfireSurfaceRuntime.shared.effectiveCapFps()
    }

    required init(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    override var acceptsFirstResponder: Bool { true }

    private func toTopLeft(_ ev: NSEvent) -> NSPoint {
        let p = convert(ev.locationInWindow, from: nil)
        return NSPoint(x: p.x, y: bounds.size.height - p.y)
    }

    func mtkView(_ view: MTKView, drawableSizeWillChange size: CGSize) {
        CfireSurfaceRuntime.shared.wake(mode: nil, activeFrames: 4, ambient: nil, forceRedraw: true)
    }

    func draw(in view: MTKView) {
        CfireSurfaceRuntime.shared.renderLiveFrame(view)
    }

    override func mouseDown(with event: NSEvent) {
        let p = toTopLeft(event)
        lastPt = p
        CfireSurfaceRuntime.shared.pushInput(1, Float(p.x), Float(p.y), 0, 0, 0)
    }

    override func mouseDragged(with event: NSEvent) {
        let p = toTopLeft(event)
        let dx = Float(p.x - lastPt.x)
        let dy = Float(p.y - lastPt.y)
        lastPt = p
        CfireSurfaceRuntime.shared.pushInput(2, Float(p.x), Float(p.y), dx, dy, 0)
    }

    override func mouseUp(with event: NSEvent) {
        let p = toTopLeft(event)
        CfireSurfaceRuntime.shared.pushInput(3, Float(p.x), Float(p.y), 0, 0, 0)
    }

    override func scrollWheel(with event: NSEvent) {
        let p = toTopLeft(event)
        CfireSurfaceRuntime.shared.pushInput(7, Float(p.x), Float(p.y),
                                             Float(event.scrollingDeltaX), Float(event.scrollingDeltaY), 0)
    }

    override func keyDown(with event: NSEvent) {
        let code = Int32(event.charactersIgnoringModifiers?.utf16.first ?? 0)
        CfireSurfaceRuntime.shared.pushInput(5, 0, 0, 0, 0, code)
    }

    override func keyUp(with event: NSEvent) {
        let code = Int32(event.charactersIgnoringModifiers?.utf16.first ?? 0)
        CfireSurfaceRuntime.shared.pushInput(6, 0, 0, 0, 0, code)
    }
}

private func stopMacLoop() {
    let rt = CfireSurfaceRuntime.shared
    if rt.macStopping { return }
    rt.macStopping = true
    rt.onLifecycle?(0)
    if let mtk = rt.mtkView {
        mtk.isPaused = true
        mtk.delegate = nil
    }
    NSApp.stop(nil)
    if let wakeup = NSEvent.otherEvent(
        with: .applicationDefined, location: .zero, modifierFlags: [], timestamp: 0,
        windowNumber: 0, context: nil, subtype: 0, data1: 0, data2: 0
    ) {
        NSApp.postEvent(wakeup, atStart: true)
    }
}

private final class CfireMacWinDelegate: NSObject, NSWindowDelegate {
    func windowWillClose(_ notification: Notification) { stopMacLoop() }
}

private final class CfireMacAppDelegate: NSObject, NSApplicationDelegate {
    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        stopMacLoop()
        return .terminateCancel
    }
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { false }
}
#endif

// C ABI Exports
@_cdecl("cfire_apple_surface_set_callbacks")
public func cfire_apple_surface_set_callbacks(
    _ onFrame: CfireSurfFrameCb?,
    _ onLifecycle: CfireSurfLifecycleCb?,
    _ onInput: CfireSurfInputCb?,
    _ onMetrics: CfireSurfMetricsCb?,
    _ onGetFrame: CfireSurfGetFrameCb?,
    _ onSyncAtlas: CfireSurfSyncAtlasCb?,
    _ onGetTex: CfireSurfGetTexCb?
) {
    let rt = CfireSurfaceRuntime.shared
    rt.onFrame = onFrame
    rt.onLifecycle = onLifecycle
    rt.onInput = onInput
    rt.onMetrics = onMetrics
    rt.onGetFrame = onGetFrame
    rt.onSyncAtlas = onSyncAtlas
    rt.onGetTex = onGetTex
}

@_cdecl("cfire_apple_surface_set_cache_dir")
public func cfire_apple_surface_set_cache_dir(_ dirPtr: UnsafePointer<CChar>?) {
    if let dirPtr {
        CfireSurfaceRuntime.shared.customCacheDir = String(cString: dirPtr)
    }
}

@_cdecl("cfire_apple_surface_is_supported")
public func cfire_apple_surface_is_supported() -> Int32 {
    return MTLCreateSystemDefaultDevice() != nil ? 1 : 0
}

@_cdecl("cfire_apple_surface_is_low_power_mode")
public func cfire_apple_surface_is_low_power_mode() -> Int32 {
    return ProcessInfo.processInfo.isLowPowerModeEnabled ? 1 : 0
}

@_cdecl("cfire_apple_surface_wake")
public func cfire_apple_surface_wake(_ mode: Int32, _ activeFrames: Int32, _ ambientFps: Int32, _ forceRedraw: Int32) {
    CfireSurfaceRuntime.shared.wake(mode: mode, activeFrames: activeFrames, ambient: ambientFps, forceRedraw: forceRedraw != 0)
}

@_cdecl("cfire_apple_surface_upload_texture")
public func cfire_apple_surface_upload_texture(_ slot: Int32, _ ptr: UnsafeRawPointer?, _ w: Int32, _ h: Int32) {
    let rt = CfireSurfaceRuntime.shared
    guard let dev = rt.device, let ptr, w > 0, h > 0 else { return }
    let td = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba8Unorm, width: Int(w), height: Int(h), mipmapped: false)
    td.usage = .shaderRead
    if let tex = dev.makeTexture(descriptor: td) {
        tex.replace(region: MTLRegionMake2D(0, 0, Int(w), Int(h)), mipmapLevel: 0, withBytes: ptr, bytesPerRow: Int(w) * 4)
        rt.textures[slot] = tex
    }
}

@_cdecl("cfire_apple_surface_free_texture")
public func cfire_apple_surface_free_texture(_ slot: Int32) {
    CfireSurfaceRuntime.shared.textures.removeValue(forKey: slot)
}

@_cdecl("cfire_apple_surface_register_custom_effect")
public func cfire_apple_surface_register_custom_effect(_ effId: UInt32, _ srcPtr: UnsafePointer<CChar>?) -> Int32 {
    guard let srcPtr else { return 0 }
    let src = String(cString: srcPtr)
    guard !src.isEmpty else { return 0 }
    let rt = CfireSurfaceRuntime.shared
    rt.customSources[effId] = src
    rt.customFailed.remove(effId)
    rt.customPSOs.removeValue(forKey: effId)
    return 1
}

@_cdecl("cfire_apple_surface_render_offscreen")
public func cfire_apple_surface_render_offscreen(_ wPx: Int32, _ hPx: Int32, _ scale: Float, _ outRgba: UnsafeMutablePointer<UInt8>?) -> Int32 {
    guard let outRgba else { return 0 }
    return CfireSurfaceRuntime.shared.renderOffscreen(widthPx: wPx, heightPx: hPx, scale: scale, outRgba: outRgba)
}

@_cdecl("cfire_apple_surface_run")
public func cfire_apple_surface_run(_ titlePtr: UnsafePointer<CChar>?, _ w: Int32, _ h: Int32) -> Int32 {
    let rt = CfireSurfaceRuntime.shared
    rt.appTitle = titlePtr.map { String(cString: $0) } ?? "cfire"
    rt.initW = w > 0 ? Int(w) : 430
    rt.initH = h > 0 ? Int(h) : 932
#if os(iOS)
    return UIApplicationMain(CommandLine.argc, CommandLine.unsafeArgv, nil, NSStringFromClass(CfireIosSurfaceAppDelegate.self))
#elseif os(macOS)
    return autoreleasepool {
        rt.macStopping = false
        let app = NSApplication.shared
        app.setActivationPolicy(.regular)
        let appDel = CfireMacAppDelegate()
        rt.macAppDel = appDel
        app.delegate = appDel

        let frame = NSRect(x: 0, y: 0, width: rt.initW, height: rt.initH)
        let style: NSWindow.StyleMask = [.titled, .closable, .miniaturizable, .resizable]
        let win = NSWindow(contentRect: frame, styleMask: style, backing: .buffered, defer: false)
        win.isReleasedWhenClosed = false
        win.title = rt.appTitle
        win.center()
        win.acceptsMouseMovedEvents = true
        let winDel = CfireMacWinDelegate()
        rt.macWinDel = winDel
        win.delegate = winDel

        guard let dev = MTLCreateSystemDefaultDevice() else {
            win.delegate = nil
            app.delegate = nil
            return 1
        }
        let mtk = CfireMacMTKView(frame: win.contentView?.bounds ?? frame, dev: dev)
        mtk.autoresizingMask = [.width, .height]
        guard rt.ensureMetal(dev: dev, colorFmt: mtk.colorPixelFormat) else {
            win.delegate = nil
            app.delegate = nil
            return 1
        }
        rt.mtkView = mtk
        win.contentView = mtk
        win.makeFirstResponder(mtk)
        win.makeKeyAndOrderFront(nil)
        app.activate(ignoringOtherApps: true)
        rt.onLifecycle?(1)
        app.run()
        rt.onLifecycle?(0)
        return 0
    }
#else
    return 1
#endif
}
