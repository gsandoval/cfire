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
    private var engine: AVAudioEngine?
    private var sourceNode: AVAudioSourceNode?
    private var pullFn: CfireAudioPullFn?
    private var sampleRate: Double = 48000.0
    private var observersInstalled = false
    private var isInterrupted = false

    func start(sampleRate sr: Int32, pullFn fn: CfireAudioPullFn?) -> Int32 {
        lock.lock()
        defer { lock.unlock() }

        self.pullFn = fn
        self.sampleRate = Double(max(8000, min(96000, Int(sr))))
        installObserversIfNeededLocked()

        if configureSessionAndStartLocked() {
            return 1
        }
        return 0
    }

    func ensureRunning() {
        lock.lock()
        defer { lock.unlock() }

        guard pullFn != nil else { return }
        if isInterrupted { return }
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
                if self.pullFn != nil {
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
            if !self.isInterrupted, self.pullFn != nil, let eng = self.engine, !eng.isRunning {
                _ = self.configureSessionAndStartLocked()
            }
            self.lock.unlock()
        }

        nc.addObserver(
            forName: UIApplication.didBecomeActiveNotification,
            object: nil,
            queue: nil
        ) { [weak self] _ in
            guard let self else { return }
            self.lock.lock()
            self.isInterrupted = false
            if self.pullFn != nil {
                _ = self.configureSessionAndStartLocked()
            }
            self.lock.unlock()
        }
    }

    private func configureSessionAndStartLocked() -> Bool {
        let session = AVAudioSession.sharedInstance()
        do {
            try session.setCategory(.playback, mode: .default, options: [.mixWithOthers])
            try session.setActive(true)
        } catch {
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
#endif
