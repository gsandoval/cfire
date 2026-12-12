import Foundation

#if os(iOS)
import CoreHaptics
import UIKit

private final class CfireIosHaptics: @unchecked Sendable {
    static let shared = CfireIosHaptics()

    private let lock = NSLock()
    private var engine: CHHapticEngine?
    private var contPlayer: CHHapticAdvancedPatternPlayer?
    private var engineStarted = false
    private var contPlaying = false

    func isSupported() -> Bool {
        return true
    }

    func initEngine() {
        lock.lock()
        defer { lock.unlock() }
        ensureEngineLocked()
    }

    func onLifecycle(active: Bool) {
        lock.lock()
        defer { lock.unlock() }
        if !active {
            try? contPlayer?.stop(atTime: CHHapticTimeImmediate)
            contPlayer = nil
            contPlaying = false
            engine?.stop(completionHandler: nil)
            engineStarted = false
        } else {
            ensureEngineLocked()
        }
    }

    func impact(_ styleRaw: Int32) {
        let exec = {
            let style: UIImpactFeedbackGenerator.FeedbackStyle
            switch styleRaw {
            case 0: style = .light
            case 2: style = .heavy
            case 3: style = .rigid
            case 4: style = .soft
            default: style = .medium
            }
            let gen = UIImpactFeedbackGenerator(style: style)
            gen.prepare()
            gen.impactOccurred()
        }
        if Thread.isMainThread { exec() } else { DispatchQueue.main.async(execute: exec) }
    }

    func selection() {
        let exec = {
            let gen = UISelectionFeedbackGenerator()
            gen.prepare()
            gen.selectionChanged()
        }
        if Thread.isMainThread { exec() } else { DispatchQueue.main.async(execute: exec) }
    }

    func notify(_ kindRaw: Int32) {
        let exec = {
            let t: UINotificationFeedbackGenerator.FeedbackType
            switch kindRaw {
            case 1: t = .warning
            case 2: t = .error
            default: t = .success
            }
            let gen = UINotificationFeedbackGenerator()
            gen.prepare()
            gen.notificationOccurred(t)
        }
        if Thread.isMainThread { exec() } else { DispatchQueue.main.async(execute: exec) }
    }

    func transient(intensity rawI: Float, sharpness rawS: Float) {
        let intensity = min(max(rawI, 0.05), 1.0)
        let sharpness = min(max(rawS, 0.0), 1.0)

        lock.lock()
        let ok = ensureEngineLocked()
        let eng = engine
        lock.unlock()

        if ok, let eng {
            do {
                let pI = CHHapticEventParameter(parameterID: .hapticIntensity, value: intensity)
                let pS = CHHapticEventParameter(parameterID: .hapticSharpness, value: sharpness)
                let ev = CHHapticEvent(eventType: .hapticTransient, parameters: [pI, pS], relativeTime: 0)
                let pat = try CHHapticPattern(events: [ev], parameters: [])
                let player = try eng.makePlayer(with: pat)
                try player.start(atTime: CHHapticTimeImmediate)
                return
            } catch {}
        }
        impact(intensity > 0.7 ? 2 : (intensity < 0.35 ? 0 : 1))
    }

    func setContinuous(active: Bool, intensity rawI: Float, sharpness rawS: Float) {
        let intensity = min(max(rawI, 0.05), 1.0)
        let sharpness = min(max(rawS, 0.0), 1.0)

        lock.lock()
        defer { lock.unlock() }

        if !active {
            if contPlaying {
                try? contPlayer?.stop(atTime: CHHapticTimeImmediate)
                contPlaying = false
            }
            return
        }

        guard ensureEngineLocked(), let eng = engine else { return }
        if !contPlaying {
            do {
                let pI = CHHapticEventParameter(parameterID: .hapticIntensity, value: intensity)
                let pS = CHHapticEventParameter(parameterID: .hapticSharpness, value: sharpness)
                let ev = CHHapticEvent(eventType: .hapticContinuous, parameters: [pI, pS], relativeTime: 0, duration: 30.0)
                let pat = try CHHapticPattern(events: [ev], parameters: [])
                let player = try eng.makeAdvancedPlayer(with: pat)
                player.loopEnabled = true
                try player.start(atTime: CHHapticTimeImmediate)
                contPlayer = player
                contPlaying = true
            } catch {
                contPlaying = false
            }
        } else if let player = contPlayer {
            let dI = CHHapticDynamicParameter(parameterID: .hapticIntensityControl, value: intensity, relativeTime: 0)
            let dS = CHHapticDynamicParameter(parameterID: .hapticSharpnessControl, value: sharpness, relativeTime: 0)
            try? player.sendParameters([dI, dS], atTime: CHHapticTimeImmediate)
        }
    }

    @discardableResult
    private func ensureEngineLocked() -> Bool {
        guard CHHapticEngine.capabilitiesForHardware().supportsHaptics else {
            return false
        }
        if engine == nil {
            do {
                let eng = try CHHapticEngine()
                eng.isAutoShutdownEnabled = true
                eng.stoppedHandler = { [weak self] _ in
                    self?.lock.lock()
                    self?.engineStarted = false
                    self?.contPlaying = false
                    self?.lock.unlock()
                }
                eng.resetHandler = { [weak self] in
                    self?.lock.lock()
                    self?.engineStarted = false
                    self?.contPlaying = false
                    try? self?.engine?.start()
                    self?.engineStarted = true
                    self?.lock.unlock()
                }
                engine = eng
            } catch {
                return false
            }
        }
        if !engineStarted, let eng = engine {
            do {
                try eng.start()
                engineStarted = true
            } catch {
                return false
            }
        }
        return engineStarted
    }
}
#elseif os(macOS)
import AppKit

private final class CfireMacHaptics: @unchecked Sendable {
    static let shared = CfireMacHaptics()

    func isSupported() -> Bool { true }
    func initEngine() {}
    func onLifecycle(active: Bool) { _ = active }

    func impact(_ styleRaw: Int32) {
        let perf = NSHapticFeedbackManager.defaultPerformer
        let pat: NSHapticFeedbackManager.FeedbackPattern = (styleRaw == 2 || styleRaw == 3) ? .levelChange : .generic
        if Thread.isMainThread {
            perf.perform(pat, performanceTime: .now)
        } else {
            DispatchQueue.main.async { perf.perform(pat, performanceTime: .now) }
        }
    }

    func selection() {
        let perf = NSHapticFeedbackManager.defaultPerformer
        if Thread.isMainThread {
            perf.perform(.alignment, performanceTime: .now)
        } else {
            DispatchQueue.main.async { perf.perform(.alignment, performanceTime: .now) }
        }
    }

    func notify(_ kindRaw: Int32) {
        impact(kindRaw == 2 ? 2 : 1)
    }

    func transient(intensity rawI: Float, sharpness rawS: Float) {
        _ = rawS
        impact(rawI > 0.65 ? 2 : 1)
    }

    func setContinuous(active: Bool, intensity rawI: Float, sharpness rawS: Float) {
        _ = active; _ = rawI; _ = rawS
    }
}
#endif

@_cdecl("cfire_apple_haptics_supported")
public func cfire_apple_haptics_supported() -> Int32 {
#if os(iOS)
    return CfireIosHaptics.shared.isSupported() ? 1 : 0
#elseif os(macOS)
    return CfireMacHaptics.shared.isSupported() ? 1 : 0
#else
    return 0
#endif
}

@_cdecl("cfire_apple_haptics_init")
public func cfire_apple_haptics_init() {
#if os(iOS)
    CfireIosHaptics.shared.initEngine()
#elseif os(macOS)
    CfireMacHaptics.shared.initEngine()
#endif
}

@_cdecl("cfire_apple_haptics_lifecycle")
public func cfire_apple_haptics_lifecycle(_ active: Int32) {
#if os(iOS)
    CfireIosHaptics.shared.onLifecycle(active: active != 0)
#elseif os(macOS)
    CfireMacHaptics.shared.onLifecycle(active: active != 0)
#endif
}

@_cdecl("cfire_apple_haptics_impact")
public func cfire_apple_haptics_impact(_ style: Int32) {
#if os(iOS)
    CfireIosHaptics.shared.impact(style)
#elseif os(macOS)
    CfireMacHaptics.shared.impact(style)
#endif
}

@_cdecl("cfire_apple_haptics_selection")
public func cfire_apple_haptics_selection() {
#if os(iOS)
    CfireIosHaptics.shared.selection()
#elseif os(macOS)
    CfireMacHaptics.shared.selection()
#endif
}

@_cdecl("cfire_apple_haptics_notify")
public func cfire_apple_haptics_notify(_ kind: Int32) {
#if os(iOS)
    CfireIosHaptics.shared.notify(kind)
#elseif os(macOS)
    CfireMacHaptics.shared.notify(kind)
#endif
}

@_cdecl("cfire_apple_haptics_transient")
public func cfire_apple_haptics_transient(_ intensity: Float, _ sharpness: Float) {
#if os(iOS)
    CfireIosHaptics.shared.transient(intensity: intensity, sharpness: sharpness)
#elseif os(macOS)
    CfireMacHaptics.shared.transient(intensity: intensity, sharpness: sharpness)
#endif
}

@_cdecl("cfire_apple_haptics_set_continuous")
public func cfire_apple_haptics_set_continuous(_ active: Int32, _ intensity: Float, _ sharpness: Float) {
#if os(iOS)
    CfireIosHaptics.shared.setContinuous(active: active != 0, intensity: intensity, sharpness: sharpness)
#elseif os(macOS)
    CfireMacHaptics.shared.setContinuous(active: active != 0, intensity: intensity, sharpness: sharpness)
#endif
}
