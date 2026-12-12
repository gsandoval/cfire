import Foundation
import AVFAudio

#if canImport(UIKit)
import UIKit
#endif

public typealias CfireAudioPullFn = @convention(c) (
    UnsafeMutablePointer<Float>?,
    UnsafeMutablePointer<Float>?,
    Int32
) -> Void

#if os(iOS)
private final class CfireIosAudioHost: @unchecked Sendable {
    static let shared = CfireIosAudioHost()

    private let lock = NSLock()
    private let controlQueue = DispatchQueue(label: "net.cfire.ios_audio.control", qos: .utility)
    private var engine: AVAudioEngine?
    private var sourceNode: AVAudioSourceNode?
    private var pullFn: CfireAudioPullFn?
    private var sampleRate: Double = 48000.0
    private var sessionMode: Int32 = 1 // 0=Ambient, 1=Playback, 2=Solo
    private var observersInstalled = false
    private var isInterrupted = false
    private var isBackgrounded = false
    private var isIdleSuspended = false

    func start(sampleRate sr: Int32, pullFn fn: CfireAudioPullFn?) -> Int32 {
        lock.lock()
        defer { lock.unlock() }

        self.pullFn = fn
        self.sampleRate = Double(max(8000, min(96000, Int(sr))))
        self.isIdleSuspended = false
        installObserversIfNeededLocked()

        if configureSessionAndStartLocked() {
            return 1
        }
        return 0
    }

    func setSessionMode(_ modeRaw: Int32) {
        lock.lock()
        defer { lock.unlock() }

        let clamped = max(Int32(0), min(Int32(2), modeRaw))
        sessionMode = clamped
        if pullFn != nil && !isBackgrounded {
            _ = applySessionCategoryLocked(active: true)
        }
    }

    func ensureRunning() {
        lock.lock()
        defer { lock.unlock() }

        guard pullFn != nil else { return }
        isIdleSuspended = false
        if isInterrupted || isBackgrounded { return }
        if let eng = engine, eng.isRunning { return }
        _ = configureSessionAndStartLocked()
    }

    func pauseForIdleAsync() {
        controlQueue.async { [weak self] in
            self?.pauseForIdle()
        }
    }

    func resumeFromIdleAsync() {
        controlQueue.async { [weak self] in
            self?.resumeFromIdle()
        }
    }

    private func pauseForIdle() {
        lock.lock()
        defer { lock.unlock() }

        guard pullFn != nil else { return }
        isIdleSuspended = true
        engine?.pause()
    }

    private func resumeFromIdle() {
        lock.lock()
        defer { lock.unlock() }

        guard pullFn != nil else { return }
        isIdleSuspended = false
        if isInterrupted || isBackgrounded { return }
        if let eng = engine, eng.isRunning { return }
        _ = configureSessionAndStartLocked()
    }

    func stop() {
        lock.lock()
        defer { lock.unlock() }

        if let eng = engine {
            eng.stop()
            if let src = sourceNode {
                eng.detach(src)
            }
        }
        sourceNode = nil
        engine = nil
        pullFn = nil
        isIdleSuspended = false
    }

    private func installObserversIfNeededLocked() {
        guard !observersInstalled else { return }
        observersInstalled = true
        let nc = NotificationCenter.default

        nc.addObserver(
            forName: AVAudioSession.interruptionNotification,
            object: AVAudioSession.sharedInstance(),
            queue: nil
        ) { [weak self] note in
            guard let self else { return }
            let rawType = (note.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt) ?? 0
            if rawType == AVAudioSession.InterruptionType.began.rawValue {
                self.lock.lock()
                self.isInterrupted = true
                self.lock.unlock()
            } else if rawType == AVAudioSession.InterruptionType.ended.rawValue {
                self.lock.lock()
                self.isInterrupted = false
                if self.pullFn != nil && !self.isBackgrounded && !self.isIdleSuspended {
                    _ = self.configureSessionAndStartLocked()
                }
                self.lock.unlock()
            }
        }

        nc.addObserver(
            forName: AVAudioSession.routeChangeNotification,
            object: AVAudioSession.sharedInstance(),
            queue: nil
        ) { [weak self] _ in
            guard let self else { return }
            self.lock.lock()
            if !self.isInterrupted && !self.isBackgrounded && !self.isIdleSuspended,
               self.pullFn != nil, let eng = self.engine, !eng.isRunning {
                _ = self.configureSessionAndStartLocked()
            }
            self.lock.unlock()
        }

        nc.addObserver(
            forName: UIApplication.didEnterBackgroundNotification,
            object: nil,
            queue: nil
        ) { [weak self] _ in
            guard let self else { return }
            self.lock.lock()
            self.isBackgrounded = true
            self.engine?.pause()
            try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
            self.lock.unlock()
        }

        nc.addObserver(
            forName: UIApplication.didBecomeActiveNotification,
            object: nil,
            queue: nil
        ) { [weak self] _ in
            guard let self else { return }
            self.lock.lock()
            self.isBackgrounded = false
            self.isInterrupted = false
            if self.pullFn != nil && !self.isIdleSuspended {
                _ = self.configureSessionAndStartLocked()
            }
            self.lock.unlock()
        }
    }

    private func applySessionCategoryLocked(active: Bool) -> Bool {
        let session = AVAudioSession.sharedInstance()
        do {
            switch sessionMode {
            case 0: // Ambient: mixes with other audio and respects silent switch
                try session.setCategory(.ambient, mode: .default, options: [.mixWithOthers])
            case 2: // Solo: silences other background audio and respects silent switch
                try session.setCategory(.soloAmbient, mode: .default, options: [])
            default: // Playback (default): plays audio with mixWithOthers
                try session.setCategory(.playback, mode: .default, options: [.mixWithOthers])
            }
            if active {
                try session.setActive(true)
            }
            return true
        } catch {
            return false
        }
    }

    private func configureSessionAndStartLocked() -> Bool {
        if !applySessionCategoryLocked(active: true) {
            return false
        }

        if let existing = engine {
            if !existing.isRunning {
                do {
                    try existing.start()
                } catch {
                    existing.stop()
                    engine = nil
                    sourceNode = nil
                }
            }
            if let existingAfter = engine, existingAfter.isRunning {
                return true
            }
        }

        guard let pull = self.pullFn else { return false }
        guard let fmt = AVAudioFormat(standardFormatWithSampleRate: sampleRate, channels: 2) else {
            return false
        }

        let eng = AVAudioEngine()
        let src = AVAudioSourceNode(format: fmt) { _, _, frameCount, audioBufferList -> OSStatus in
            let abl = UnsafeMutableAudioBufferListPointer(audioBufferList)
            let count = Int32(frameCount)
            if abl.count >= 2,
               let outL = abl[0].mData?.assumingMemoryBound(to: Float.self),
               let outR = abl[1].mData?.assumingMemoryBound(to: Float.self) {
                pull(outL, outR, count)
            } else if abl.count == 1,
                      let outL = abl[0].mData?.assumingMemoryBound(to: Float.self) {
                pull(outL, nil, count)
            }
            return noErr
        }

        eng.attach(src)
        eng.connect(src, to: eng.mainMixerNode, format: fmt)
        do {
            try eng.start()
            self.engine = eng
            self.sourceNode = src
            return true
        } catch {
            eng.stop()
            return false
        }
    }
}

@_cdecl("cfire_ios_audio_start")
public func cfire_ios_audio_start(_ sampleRate: Int32, _ pullFn: CfireAudioPullFn?) -> Int32 {
    return CfireIosAudioHost.shared.start(sampleRate: sampleRate, pullFn: pullFn)
}

@_cdecl("cfire_ios_audio_ensure_running")
public func cfire_ios_audio_ensure_running() {
    CfireIosAudioHost.shared.ensureRunning()
}

@_cdecl("cfire_ios_audio_stop")
public func cfire_ios_audio_stop() {
    CfireIosAudioHost.shared.stop()
}

@_cdecl("cfire_ios_audio_set_session_mode")
public func cfire_ios_audio_set_session_mode(_ mode: Int32) {
    CfireIosAudioHost.shared.setSessionMode(mode)
}

@_cdecl("cfire_ios_audio_pause")
public func cfire_ios_audio_pause() {
    CfireIosAudioHost.shared.pauseForIdleAsync()
}

@_cdecl("cfire_ios_audio_resume")
public func cfire_ios_audio_resume() {
    CfireIosAudioHost.shared.resumeFromIdleAsync()
}
#else
@_cdecl("cfire_ios_audio_start")
public func cfire_ios_audio_start(_ sampleRate: Int32, _ pullFn: CfireAudioPullFn?) -> Int32 {
    _ = sampleRate
    _ = pullFn
    return 0
}

@_cdecl("cfire_ios_audio_ensure_running")
public func cfire_ios_audio_ensure_running() {}

@_cdecl("cfire_ios_audio_stop")
public func cfire_ios_audio_stop() {}

@_cdecl("cfire_ios_audio_set_session_mode")
public func cfire_ios_audio_set_session_mode(_ mode: Int32) {
    _ = mode
}

@_cdecl("cfire_ios_audio_pause")
public func cfire_ios_audio_pause() {}

@_cdecl("cfire_ios_audio_resume")
public func cfire_ios_audio_resume() {}
#endif
