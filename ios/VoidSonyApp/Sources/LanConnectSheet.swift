import AVFoundation
import SwiftUI

struct LanConnectSheet: View {
    @ObservedObject var engine: VoidSonyEngine
    @Environment(\.dismiss) private var dismiss
    @State private var urlInput: String = ""
    @State private var showScanner: Bool = false

    var body: some View {
        NavigationStack {
            ZStack {
                VoidColors.bg.ignoresSafeArea()

                ScrollView {
                    VStack(alignment: .leading, spacing: 14) {
                        // Status Card
                        VStack(alignment: .leading, spacing: 6) {
                            HStack(spacing: 6) {
                                Circle()
                                    .fill(engine.snap.lanConnected ? VoidColors.sage : (engine.snap.lanActive ? VoidColors.amber : VoidColors.inkMuted))
                                    .frame(width: 7, height: 7)
                                Text(engine.snap.lanConnected ? "CONNECTED OVER WEBSOCKET" : (engine.snap.lanActive ? "RECONNECTING…" : "LOCAL SIMULATOR MODE"))
                                    .font(.system(size: 11, weight: .bold, design: .monospaced))
                                    .foregroundColor(VoidColors.ink)
                                Spacer()
                            }
                            Text(engine.snap.statusLine)
                                .font(.system(size: 11, design: .monospaced))
                                .foregroundColor(VoidColors.inkDim)
                        }
                        .padding(12)
                        .background(VoidColors.surface)
                        .overlay(Rectangle().stroke(VoidColors.hairline, lineWidth: 1))

                        // QR Scanner Toggle
                        if showScanner {
                            VStack(spacing: 8) {
                                QRScannerRepresentable { scanned in
                                    urlInput = scanned
                                    showScanner = false
                                    engine.connectLAN(url: scanned)
                                }
                                .frame(height: 240)
                                .overlay(Rectangle().stroke(VoidColors.blue, lineWidth: 1))

                                VoidKey(title: "CLOSE QR SCANNER", accent: VoidColors.hairlineHi) {
                                    showScanner = false
                                }
                            }
                        } else {
                            VoidKey(
                                title: "SCAN CAMERA LCD QR CODE",
                                subtitle: "Auto-pairs IP + per-session token",
                                accent: VoidColors.blue,
                                fill: Color(red: 18/255, green: 30/255, blue: 52/255),
                                height: 48
                            ) {
                                showScanner = true
                            }
                        }

                        // Manual URL Entry
                        VStack(alignment: .leading, spacing: 6) {
                            Text("VOIDSONY LINK URL")
                                .font(.system(size: 10, weight: .semibold, design: .monospaced))
                                .foregroundColor(VoidColors.inkDim)

                            TextField("http://192.168.1.42:4242/#t=<token>", text: $urlInput)
                                .font(.system(size: 13, design: .monospaced))
                                .foregroundColor(VoidColors.ink)
                                .autocorrectionDisabled()
                                .textInputAutocapitalization(.never)
                                .keyboardType(.URL)
                                .padding(10)
                                .background(VoidColors.surface)
                                .overlay(Rectangle().stroke(VoidColors.hairlineHi, lineWidth: 1))

                            Text("Works with a Sony camera on Wi-Fi / USB-C tether, or `make -C x2d_menu/platform/mac_sim link-sim` on your Mac.")
                                .font(.system(size: 10.5))
                                .foregroundColor(VoidColors.inkDim)
                        }

                        if let err = engine.connectError {
                            Text(err)
                                .font(.system(size: 11, design: .monospaced))
                                .foregroundColor(VoidColors.crimson)
                                .padding(10)
                                .frame(maxWidth: .infinity, alignment: .leading)
                                .background(VoidColors.crimson.opacity(0.12))
                                .overlay(Rectangle().stroke(VoidColors.crimson, lineWidth: 1))
                        }

                        HStack(spacing: 8) {
                            VoidKey(
                                title: engine.isConnecting ? "CONNECTING…" : "CONNECT WS",
                                accent: VoidColors.sage,
                                fill: Color(red: 14/255, green: 36/255, blue: 32/255),
                                height: 44
                            ) {
                                engine.connectLAN(url: urlInput)
                            }
                            .disabled(engine.isConnecting)

                            if engine.snap.lanActive {
                                VoidKey(
                                    title: "DISCONNECT",
                                    accent: VoidColors.crimson,
                                    textColor: VoidColors.crimson,
                                    height: 44
                                ) {
                                    engine.disconnectLAN()
                                }
                            }
                        }

                        // Architecture Note
                        VStack(alignment: .leading, spacing: 4) {
                            Text("PROTOCOL")
                                .font(.system(size: 10, weight: .semibold, design: .monospaced))
                                .foregroundColor(VoidColors.inkMuted)
                            Text("Single persistent RFC 6455 WebSocket (/api/ws) for 60 Hz dials, touch, follow-focus & backpressured 30 fps JPEG Live View + O_RDONLY /api/media photo pull.")
                                .font(.system(size: 10.5))
                                .foregroundColor(VoidColors.inkMuted)
                        }
                        .padding(.top, 6)
                    }
                    .padding(14)
                }
            }
            .navigationTitle("VoidSony Link")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) {
                    Button("Done") { dismiss() }
                        .font(.system(size: 13, weight: .semibold, design: .monospaced))
                        .foregroundColor(VoidColors.blue)
                }
            }
        }
        .onAppear {
            urlInput = engine.lastLanURL
        }
    }
}

struct QRScannerRepresentable: UIViewControllerRepresentable {
    let onCode: (String) -> Void

    func makeUIViewController(context: Context) -> QRScannerController {
        let vc = QRScannerController()
        vc.onCode = onCode
        return vc
    }

    func updateUIViewController(_ uiViewController: QRScannerController, context: Context) {}
}

final class QRScannerController: UIViewController, AVCaptureMetadataOutputObjectsDelegate {
    var onCode: ((String) -> Void)?
    private var session: AVCaptureSession?
    private var preview: AVCaptureVideoPreviewLayer?
    private var handled = false

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = .black

        guard let device = AVCaptureDevice.default(for: .video),
              let input = try? AVCaptureDeviceInput(device: device) else {
            let lbl = UILabel()
            lbl.text = "Camera unavailable in Simulator.\nPaste the VoidSony Link URL below."
            lbl.numberOfLines = 0
            lbl.textAlignment = .center
            lbl.textColor = UIColor(red: 139/255, green: 149/255, blue: 170/255, alpha: 1)
            lbl.font = .monospacedSystemFont(ofSize: 12, weight: .medium)
            lbl.translatesAutoresizingMaskIntoConstraints = false
            view.addSubview(lbl)
            NSLayoutConstraint.activate([
                lbl.centerXAnchor.constraint(equalTo: view.centerXAnchor),
                lbl.centerYAnchor.constraint(equalTo: view.centerYAnchor),
                lbl.leadingAnchor.constraint(equalTo: view.leadingAnchor, constant: 16),
                lbl.trailingAnchor.constraint(equalTo: view.trailingAnchor, constant: -16),
            ])
            return
        }

        let s = AVCaptureSession()
        if s.canAddInput(input) { s.addInput(input) }
        let out = AVCaptureMetadataOutput()
        if s.canAddOutput(out) {
            s.addOutput(out)
            out.setMetadataObjectsDelegate(self, queue: .main)
            out.metadataObjectTypes = [.qr]
        }
        let pl = AVCaptureVideoPreviewLayer(session: s)
        pl.videoGravity = .resizeAspectFill
        pl.frame = view.bounds
        view.layer.addSublayer(pl)
        self.preview = pl
        self.session = s

        DispatchQueue.global(qos: .userInitiated).async {
            s.startRunning()
        }
    }

    override func viewDidLayoutSubviews() {
        super.viewDidLayoutSubviews()
        preview?.frame = view.bounds
    }

    override func viewWillDisappear(_ animated: Bool) {
        super.viewWillDisappear(animated)
        session?.stopRunning()
    }

    func metadataOutput(
        _ output: AVCaptureMetadataOutput,
        didOutput metadataObjects: [AVMetadataObject],
        from connection: AVCaptureConnection
    ) {
        guard !handled,
              let obj = metadataObjects.first as? AVMetadataMachineReadableCodeObject,
              let str = obj.stringValue,
              str.contains("#t=") || str.contains("?t=") else { return }
        handled = true
        session?.stopRunning()
        onCode?(str)
    }
}
