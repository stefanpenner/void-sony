import CoreGraphics
import Foundation
import SwiftUI
import UIKit

struct VoidSnapshot {
    var lanActive: Bool = false
    var lanConnected: Bool = false
    var menuOpen: Bool = false
    var recording: Bool = false
    var playback: Bool = false
    var ael: Bool = false
    var themeIdx: Int = 0
    var layoutIdx: Int = 0
    var batteryPct: Int = 84
    var shots: UInt32 = 0
    var focusPos: UInt32 = 32768
    var rttMs: Int = -1
    var pendingCount: UInt32 = 0
    var ackSeq: UInt32 = 0
    var model: String = "Sony α1 II"
    var fw: String = "4.00"
    var mode: String = "M"
    var shutter: String = "1/1000"
    var aperture: String = "f/1.4"
    var iso: String = "800"
    var ev: String = "+0.0 EV"
    var wb: String = "5600K"
    var af: String = "AF-C"
    var statusLine: String = "Local C99 Camera Simulator Ready"
}

struct CameraMediaFile: Identifiable, Decodable, Hashable {
    var id: String { name }
    let name: String
    let size: UInt64
}

@MainActor
final class VoidSonyEngine: ObservableObject {
    @Published var lcdImage: CGImage?
    @Published var snap: VoidSnapshot = VoidSnapshot()
    @Published var selectedBodyIdx: Int = 0
    @Published var lastLanURL: String
    @Published var connectError: String?
    @Published var isConnecting: Bool = false
    @Published var mediaFiles: [CameraMediaFile] = []
    @Published var isLoadingMedia: Bool = false

    private static let rgbaByteCount = Int(VS_EMU_WIDTH) * Int(VS_EMU_HEIGHT) * 4
    private var rgbaBuf = [UInt8](repeating: 0, count: Int(VS_EMU_WIDTH) * Int(VS_EMU_HEIGHT) * 4)
    private let colorSpace = CGColorSpaceCreateDeviceRGB()
    private var timer: Timer?
    private let lightHaptic = UIImpactFeedbackGenerator(style: .light)
    private let medHaptic = UIImpactFeedbackGenerator(style: .medium)
    private let heavyHaptic = UIImpactFeedbackGenerator(style: .heavy)
    private var lastAckSeq: UInt32 = 0

    private static let lastUrlKey = "voidsony.last_lan_url"

    init() {
        self.lastLanURL = UserDefaults.standard.string(forKey: Self.lastUrlKey)
            ?? "http://127.0.0.1:4242/#t="
        vs_init()
        lightHaptic.prepare()
        medHaptic.prepare()
        heavyHaptic.prepare()
        renderFrame()
        startLoop()

        // Allow automated/simulator testing via VOIDSONY_LINK_URL env var
        if let envURL = ProcessInfo.processInfo.environment["VOIDSONY_LINK_URL"], !envURL.isEmpty {
            self.lastLanURL = envURL
            connectLAN(url: envURL)
        }
    }

    deinit {
        timer?.invalidate()
        vs_lan_disconnect()
    }

    private func startLoop() {
        timer?.invalidate()
        timer = Timer.scheduledTimer(withTimeInterval: 1.0 / 60.0, repeats: true) { [weak self] _ in
            Task { @MainActor [weak self] in
                self?.renderFrame()
            }
        }
        if let timer {
            RunLoop.main.add(timer, forMode: .common)
        }
    }

    func renderFrame() {
        let updated = rgbaBuf.withUnsafeMutableBytes { ptr -> Bool in
            guard let base = ptr.baseAddress?.assumingMemoryBound(to: UInt8.self) else { return false }
            return vs_tick_and_copy_rgba(base, Self.rgbaByteCount)
        }
        if updated || lcdImage == nil {
            let data = Data(rgbaBuf)
            if let provider = CGDataProvider(data: data as CFData) {
                let bitmapInfo = CGBitmapInfo(rawValue: CGImageAlphaInfo.premultipliedLast.rawValue)
                lcdImage = CGImage(
                    width: Int(VS_EMU_WIDTH),
                    height: Int(VS_EMU_HEIGHT),
                    bitsPerComponent: 8,
                    bitsPerPixel: 32,
                    bytesPerRow: Int(VS_EMU_WIDTH) * 4,
                    space: colorSpace,
                    bitmapInfo: bitmapInfo,
                    provider: provider,
                    decode: nil,
                    shouldInterpolate: false,
                    intent: .defaultIntent
                )
            }
        }
        refreshSnapshot()
    }

    func refreshSnapshot() {
        var c = vs_snapshot_t()
        vs_get_snapshot(&c)
        snap = VoidSnapshot(
            lanActive: c.lan_active,
            lanConnected: c.lan_connected,
            menuOpen: c.menu_open,
            recording: c.recording,
            playback: c.playback,
            ael: c.ael,
            themeIdx: Int(c.theme_idx),
            layoutIdx: Int(c.layout_idx),
            batteryPct: Int(c.battery_pct),
            shots: c.shots,
            focusPos: c.focus_pos,
            rttMs: Int(c.rtt_ms),
            pendingCount: c.pending_count,
            ackSeq: c.ack_seq,
            model: cStringFromTuple(c.model),
            fw: cStringFromTuple(c.fw),
            mode: cStringFromTuple(c.mode),
            shutter: cStringFromTuple(c.shutter),
            aperture: cStringFromTuple(c.aperture),
            iso: cStringFromTuple(c.iso),
            ev: cStringFromTuple(c.ev),
            wb: cStringFromTuple(c.wb),
            af: cStringFromTuple(c.af),
            statusLine: cStringFromTuple(c.status_line)
        )
        if snap.ackSeq != lastAckSeq {
            lastAckSeq = snap.ackSeq
            if snap.lanActive {
                lightHaptic.impactOccurred(intensity: 0.45)
            }
        }
    }

    // MARK: - LAN Connection

    func connectLAN(url: String) {
        let trimmed = url.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else {
            connectError = "Enter a VoidSony Link URL (e.g. http://192.168.1.42:4242/#t=...)"
            return
        }
        isConnecting = true
        connectError = nil
        lastLanURL = trimmed
        UserDefaults.standard.set(trimmed, forKey: Self.lastUrlKey)

        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            var errBuf = [CChar](repeating: 0, count: 256)
            let ok = trimmed.withCString { cstr in
                vs_lan_connect(cstr, &errBuf, errBuf.count)
            }
            let errMsg = String(cString: errBuf)
            DispatchQueue.main.async {
                guard let self else { return }
                self.isConnecting = false
                if ok {
                    self.connectError = nil
                    self.medHaptic.impactOccurred()
                    self.renderFrame()
                } else {
                    self.connectError = errMsg.isEmpty ? "Connection failed" : errMsg
                }
            }
        }
    }

    func disconnectLAN() {
        vs_lan_disconnect()
        lightHaptic.impactOccurred()
        renderFrame()
    }

    // MARK: - Camera Controls

    func sendEvent(_ evt: Int32) {
        lightHaptic.impactOccurred()
        vs_send_event(evt)
        renderFrame()
    }

    func touch(phase: Int32, x: Int32, y: Int32) {
        if phase == 0 { lightHaptic.impactOccurred(intensity: 0.55) }
        vs_touch(phase, x, y)
        if phase != 1 { renderFrame() }
    }

    func stepSetting(_ settingId: Int32, delta: Int32) {
        lightHaptic.impactOccurred(intensity: 0.7)
        vs_step_setting(settingId, delta)
        renderFrame()
    }

    func setTheme(_ idx: Int) {
        lightHaptic.impactOccurred()
        vs_set_theme(Int32(idx))
        renderFrame()
    }

    func setLayout(_ idx: Int) {
        lightHaptic.impactOccurred()
        vs_set_layout(Int32(idx))
        renderFrame()
    }

    func shutterHalf() {
        medHaptic.impactOccurred(intensity: 0.6)
        vs_shutter_half()
        renderFrame()
    }

    func shutterFull() {
        heavyHaptic.impactOccurred()
        vs_shutter_full()
        renderFrame()
    }

    func recToggle() {
        medHaptic.impactOccurred()
        vs_rec_toggle()
        renderFrame()
    }

    func afOn() {
        medHaptic.impactOccurred(intensity: 0.65)
        vs_af_on()
        renderFrame()
    }

    func aelToggle() {
        lightHaptic.impactOccurred()
        vs_ael_toggle()
        renderFrame()
    }

    func playbackToggle() {
        lightHaptic.impactOccurred()
        vs_playback_toggle()
        renderFrame()
    }

    func cButton(_ n: Int32) {
        lightHaptic.impactOccurred()
        vs_c_btn(n)
        renderFrame()
    }

    func setFocusAbs(_ pos: Int32) {
        vs_focus_abs(pos)
    }

    func focusPull(_ action: Int32) {
        medHaptic.impactOccurred()
        vs_focus_pull(action)
        renderFrame()
    }

    func resetSim() {
        medHaptic.impactOccurred()
        vs_reset()
        renderFrame()
    }

    // MARK: - Media Pull (O_RDONLY /api/media)

    func refreshMedia() {
        guard snap.lanActive else {
            mediaFiles = []
            return
        }
        isLoadingMedia = true
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            let ptr = vs_lan_list_media_json()
            var decoded: [CameraMediaFile] = []
            if let ptr {
                let jsonStr = String(cString: ptr)
                vs_free_str(ptr)
                if let data = jsonStr.data(using: .utf8) {
                    decoded = (try? JSONDecoder().decode([CameraMediaFile].self, from: data)) ?? []
                }
            }
            DispatchQueue.main.async {
                self?.mediaFiles = decoded
                self?.isLoadingMedia = false
            }
        }
    }

    func downloadMedia(name: String, completion: @escaping (Data?) -> Void) {
        DispatchQueue.global(qos: .userInitiated).async {
            var len: Int = 0
            let ptr = name.withCString { cstr in
                vs_lan_download_media(cstr, &len)
            }
            var data: Data? = nil
            if let ptr, len > 0 {
                data = Data(bytes: ptr, count: len)
                vs_free_bytes(ptr, len)
            }
            DispatchQueue.main.async {
                completion(data)
            }
        }
    }
}

private func cStringFromTuple<T>(_ tuple: T) -> String {
    withUnsafePointer(to: tuple) { ptr in
        ptr.withMemoryRebound(to: CChar.self, capacity: MemoryLayout<T>.size) { cstr in
            String(cString: cstr)
        }
    }
}
