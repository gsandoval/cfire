import Foundation

#if canImport(FoundationModels)
import FoundationModels
#endif

public typealias CfireAppleAiTokenFn = @convention(c) (
    UnsafePointer<CChar>?,
    UnsafeMutableRawPointer?
) -> Void

private func allocCStr(_ s: String) -> UnsafeMutablePointer<CChar>? {
    return s.withCString { strdup($0) }
}

private func writeOutErr(_ msg: String, _ outErr: UnsafeMutablePointer<UnsafeMutablePointer<CChar>?>?) {
    outErr?.pointee = allocCStr(msg)
}

#if canImport(FoundationModels)
@available(iOS 26.0, macOS 26.0, *)
private func jsonDouble(_ v: Any?) -> Double? {
    if let d = v as? Double { return d }
    if let n = v as? NSNumber { return n.doubleValue }
    return nil
}

@available(iOS 26.0, macOS 26.0, *)
private func jsonInt(_ v: Any?) -> Int? {
    if let i = v as? Int { return i }
    if let n = v as? NSNumber { return n.intValue }
    return nil
}

@available(iOS 26.0, macOS 26.0, *)
private final class AppleAiSessionCache: @unchecked Sendable {
    static let shared = AppleAiSessionCache()
    private let lock = NSLock()
    private var warmPrompt: String?
    private var warmSession: LanguageModelSession?
    private var prewarming: Bool = false

    func takeOrCreate(sysPrompt: String) -> LanguageModelSession {
        let cached: LanguageModelSession? = lock.withLock {
            let s = (warmPrompt == sysPrompt) ? warmSession : nil
            if s != nil { warmSession = nil }
            return s
        }

        // Replenish a fresh prewarmed session in the background for the next call
        schedulePrewarm(sysPrompt: sysPrompt)

        if let s = cached {
            return s
        }
        return sysPrompt.isEmpty
            ? LanguageModelSession(model: .default)
            : LanguageModelSession(model: .default, instructions: sysPrompt)
    }

    func schedulePrewarm(sysPrompt: String) {
        guard case .available = SystemLanguageModel.default.availability else { return }
        let generationKey: String? = lock.withLock {
            if warmPrompt == sysPrompt && (warmSession != nil || prewarming) {
                return nil
            }
            prewarming = true
            return sysPrompt
        }
        guard let generationKey else { return }

        Task.detached(priority: .utility) { [weak self] in
            guard let self else { return }
            let sess = sysPrompt.isEmpty
                ? LanguageModelSession(model: .default)
                : LanguageModelSession(model: .default, instructions: sysPrompt)
            sess.prewarm()
            self.lock.withLock {
                self.warmPrompt = generationKey
                self.warmSession = sess
                self.prewarming = false
            }
        }
    }
}

@available(iOS 26.0, macOS 26.0, *)
private func buildDynamicSchema(name: String, node: [String: Any]) -> DynamicGenerationSchema {
    let desc = node["description"] as? String

    if let enumVals = node["enum"] as? [String], !enumVals.isEmpty {
        return DynamicGenerationSchema(name: name, description: desc, anyOf: enumVals)
    }

    let rawType = (node["type"] as? String)?.lowercased() ?? ""
    if rawType == "object" || node["properties"] != nil {
        let propsDict = (node["properties"] as? [String: Any]) ?? [:]
        let reqList = (node["required"] as? [String]) ?? []
        let reqSet = Set(reqList)
        let sortedKeys = propsDict.keys.sorted()
        var props: [DynamicGenerationSchema.Property] = []
        props.reserveCapacity(sortedKeys.count)
        for key in sortedKeys {
            guard let childDict = propsDict[key] as? [String: Any] else { continue }
            let childDesc = childDict["description"] as? String
            let childSchema = buildDynamicSchema(name: "\(name)_\(key)", node: childDict)
            let isOpt = !reqSet.isEmpty ? !reqSet.contains(key) : false
            props.append(DynamicGenerationSchema.Property(
                name: key,
                description: childDesc,
                schema: childSchema,
                isOptional: isOpt
            ))
        }
        return DynamicGenerationSchema(name: name, description: desc, properties: props)
    }

    if rawType == "array" {
        let itemsDict = (node["items"] as? [String: Any]) ?? ["type": "string"]
        let itemSchema = buildDynamicSchema(name: "\(name)_item", node: itemsDict)
        let minEl = node["minItems"] as? Int
        let maxEl = node["maxItems"] as? Int
        return DynamicGenerationSchema(arrayOf: itemSchema, minimumElements: minEl, maximumElements: maxEl)
    }

    switch rawType {
    case "integer":
        var guides: [GenerationGuide<Int>] = []
        let minVal = jsonInt(node["minimum"])
        let maxVal = jsonInt(node["maximum"])
        if let lo = minVal, let hi = maxVal, lo <= hi {
            guides.append(GenerationGuide<Int>.range(lo...hi))
        } else {
            if let lo = minVal { guides.append(GenerationGuide<Int>.minimum(lo)) }
            if let hi = maxVal { guides.append(GenerationGuide<Int>.maximum(hi)) }
        }
        return DynamicGenerationSchema(type: Int.self, guides: guides)
    case "number":
        var guides: [GenerationGuide<Double>] = []
        let minVal = jsonDouble(node["minimum"])
        let maxVal = jsonDouble(node["maximum"])
        if let lo = minVal, let hi = maxVal, lo <= hi {
            guides.append(GenerationGuide<Double>.range(lo...hi))
        } else {
            if let lo = minVal { guides.append(GenerationGuide<Double>.minimum(lo)) }
            if let hi = maxVal { guides.append(GenerationGuide<Double>.maximum(hi)) }
        }
        return DynamicGenerationSchema(type: Double.self, guides: guides)
    case "boolean":
        return DynamicGenerationSchema(type: Bool.self)
    default:
        return DynamicGenerationSchema(type: String.self)
    }
}

@available(iOS 26.0, macOS 26.0, *)
private func parseGenerationSchema(jsonStr: String) throws -> GenerationSchema {
    guard let data = jsonStr.data(using: .utf8),
          let obj = try JSONSerialization.jsonObject(with: data) as? [String: Any] else {
        throw NSError(domain: "cfire.apple.ai", code: 1, userInfo: [
            NSLocalizedDescriptionKey: "Invalid JSON schema passed to Apple FoundationModels"
        ])
    }
    let root = buildDynamicSchema(name: "Response", node: obj)
    return try GenerationSchema(root: root, dependencies: [])
}
#endif

@_cdecl("cfire_apple_ai_available")
public func cfire_apple_ai_available() -> Int32 {
#if canImport(FoundationModels)
    if #available(iOS 26.0, macOS 26.0, *) {
        if case .available = SystemLanguageModel.default.availability {
            return 1
        }
    }
#endif
    return 0
}

@_cdecl("cfire_apple_ai_prewarm")
public func cfire_apple_ai_prewarm(_ sysPromptPtr: UnsafePointer<CChar>?) {
#if canImport(FoundationModels)
    if #available(iOS 26.0, macOS 26.0, *) {
        let sysPrompt = sysPromptPtr.map { String(cString: $0) } ?? ""
        AppleAiSessionCache.shared.schedulePrewarm(sysPrompt: sysPrompt)
    }
#else
    _ = sysPromptPtr
#endif
}

@_cdecl("cfire_apple_ai_free_str")
public func cfire_apple_ai_free_str(_ ptr: UnsafeMutablePointer<CChar>?) {
    if let ptr {
        free(ptr)
    }
}

@_cdecl("cfire_apple_ai_chat")
public func cfire_apple_ai_chat(
    _ sysPromptPtr: UnsafePointer<CChar>?,
    _ userPromptPtr: UnsafePointer<CChar>?,
    _ schemaJsonPtr: UnsafePointer<CChar>?,
    _ outText: UnsafeMutablePointer<UnsafeMutablePointer<CChar>?>?,
    _ outErr: UnsafeMutablePointer<UnsafeMutablePointer<CChar>?>?
) -> Int32 {
#if canImport(FoundationModels)
    if #available(iOS 26.0, macOS 26.0, *) {
        guard case .available = SystemLanguageModel.default.availability else {
            writeOutErr("Apple FoundationModels unavailable on this platform or device", outErr)
            return 0
        }
        let sysPrompt = sysPromptPtr.map { String(cString: $0) } ?? ""
        let userPrompt = userPromptPtr.map { String(cString: $0) } ?? ""
        let schemaJson = schemaJsonPtr.map { String(cString: $0) } ?? ""

        final class ResultBox: @unchecked Sendable {
            var text: String?
            var errMsg: String?
        }
        let box = ResultBox()
        let sem = DispatchSemaphore(value: 0)

        Task.detached(priority: .userInitiated) {
            do {
                let session = AppleAiSessionCache.shared.takeOrCreate(sysPrompt: sysPrompt)
                let opts = GenerationOptions(temperature: 0.35)
                if !schemaJson.isEmpty {
                    let genSchema = try parseGenerationSchema(jsonStr: schemaJson)
                    let resp = try await session.respond(to: userPrompt, schema: genSchema, options: opts)
                    box.text = resp.content.jsonString
                } else {
                    let resp = try await session.respond(to: userPrompt, options: opts)
                    box.text = resp.content
                }
            } catch {
                box.errMsg = error.localizedDescription
            }
            sem.signal()
        }

        if sem.wait(timeout: .now() + .seconds(6)) != .success {
            writeOutErr("Apple FoundationModels request timed out", outErr)
            return 0
        }
        if let txt = box.text {
            outText?.pointee = allocCStr(txt)
            return 1
        }
        writeOutErr(box.errMsg ?? "Apple FoundationModels failed", outErr)
        return 0
    }
#endif
    writeOutErr("Apple FoundationModels unavailable on this OS version", outErr)
    return 0
}

@_cdecl("cfire_apple_ai_stream")
public func cfire_apple_ai_stream(
    _ sysPromptPtr: UnsafePointer<CChar>?,
    _ userPromptPtr: UnsafePointer<CChar>?,
    _ onToken: CfireAppleAiTokenFn?,
    _ userData: UnsafeMutableRawPointer?,
    _ outFull: UnsafeMutablePointer<UnsafeMutablePointer<CChar>?>?,
    _ outErr: UnsafeMutablePointer<UnsafeMutablePointer<CChar>?>?
) -> Int32 {
#if canImport(FoundationModels)
    if #available(iOS 26.0, macOS 26.0, *) {
        guard case .available = SystemLanguageModel.default.availability else {
            writeOutErr("Apple FoundationModels unavailable on this platform or device", outErr)
            return 0
        }
        let sysPrompt = sysPromptPtr.map { String(cString: $0) } ?? ""
        let userPrompt = userPromptPtr.map { String(cString: $0) } ?? ""
        let cbPtrBits = unsafeBitCast(onToken, to: UInt.self)
        let udPtrBits = unsafeBitCast(userData, to: UInt.self)

        final class StreamBox: @unchecked Sendable {
            var full: String = ""
            var ok: Bool = false
            var errMsg: String?
        }
        let box = StreamBox()
        let sem = DispatchSemaphore(value: 0)

        Task.detached(priority: .userInitiated) {
            let cb = unsafeBitCast(cbPtrBits, to: CfireAppleAiTokenFn?.self)
            let ud = UnsafeMutableRawPointer(bitPattern: udPtrBits)
            do {
                let session: LanguageModelSession
                if sysPrompt.isEmpty {
                    session = LanguageModelSession(model: .default)
                } else {
                    session = LanguageModelSession(model: .default, instructions: sysPrompt)
                }
                let opts = GenerationOptions(temperature: 0.2)
                var prevCount = 0
                let stream = session.streamResponse(to: userPrompt, options: opts)
                for try await partial in stream {
                    let cur = partial.content
                    if cur.count > prevCount {
                        let idx = cur.index(cur.startIndex, offsetBy: prevCount)
                        let delta = String(cur[idx...])
                        prevCount = cur.count
                        if let cb {
                            delta.withCString { cptr in
                                cb(cptr, ud)
                            }
                        }
                    }
                    box.full = cur
                }
                box.ok = true
            } catch {
                box.errMsg = error.localizedDescription
            }
            sem.signal()
        }

        if sem.wait(timeout: .now() + .seconds(30)) != .success {
            writeOutErr("Apple FoundationModels stream timed out", outErr)
            return 0
        }
        if box.ok {
            outFull?.pointee = allocCStr(box.full)
            return 1
        }
        writeOutErr(box.errMsg ?? "Apple FoundationModels stream failed", outErr)
        return 0
    }
#endif
    writeOutErr("Apple FoundationModels unavailable on this OS version", outErr)
    return 0
}
