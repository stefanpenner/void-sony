import SwiftUI
import UIKit

struct PhotosSheet: View {
    @ObservedObject var engine: VoidSonyEngine
    @Environment(\.dismiss) private var dismiss
    @State private var previewImage: UIImage?
    @State private var previewName: String = ""
    @State private var statusBanner: String?

    var body: some View {
        NavigationStack {
            ZStack {
                VoidColors.bg.ignoresSafeArea()

                VStack(spacing: 10) {
                    if let banner = statusBanner {
                        Text(banner)
                            .font(.system(size: 11, design: .monospaced))
                            .foregroundColor(VoidColors.sage)
                            .padding(8)
                            .frame(maxWidth: .infinity, alignment: .leading)
                            .background(VoidColors.sage.opacity(0.12))
                            .overlay(Rectangle().stroke(VoidColors.sage, lineWidth: 1))
                            .padding(.horizontal, 12)
                    }

                    if !engine.snap.lanActive {
                        VStack(spacing: 8) {
                            Text("NOT CONNECTED TO CAMERA")
                                .font(.system(size: 12, weight: .bold, design: .monospaced))
                                .foregroundColor(VoidColors.ink)
                            Text("Connect via VoidSony Link (LAN) to browse and pull photos O_RDONLY straight from the camera card.")
                                .font(.system(size: 11.5))
                                .foregroundColor(VoidColors.inkDim)
                                .multilineTextAlignment(.center)
                        }
                        .padding(24)
                        Spacer()
                    } else if engine.isLoadingMedia {
                        Spacer()
                        ProgressView()
                            .tint(VoidColors.blue)
                        Text("READING /api/media (O_RDONLY)…")
                            .font(.system(size: 11, design: .monospaced))
                            .foregroundColor(VoidColors.inkDim)
                            .padding(.top, 8)
                        Spacer()
                    } else if engine.mediaFiles.isEmpty {
                        VStack(spacing: 10) {
                            Text("NO PHOTOS ON CARD YET")
                                .font(.system(size: 12, weight: .bold, design: .monospaced))
                                .foregroundColor(VoidColors.inkDim)
                            VoidKey(title: "TRIGGER SHUTTER + REFRESH", accent: VoidColors.blue, height: 42) {
                                engine.shutterFull()
                                DispatchQueue.main.asyncAfter(deadline: .now() + 0.35) {
                                    engine.refreshMedia()
                                }
                            }
                            .frame(maxWidth: 260)
                        }
                        .padding(24)
                        Spacer()
                    } else {
                        if let img = previewImage {
                            VStack(spacing: 6) {
                                Image(uiImage: img)
                                    .resizable()
                                    .aspectRatio(contentMode: .fit)
                                    .frame(maxHeight: 220)
                                    .overlay(Rectangle().stroke(VoidColors.hairlineHi, lineWidth: 1))
                                HStack(spacing: 8) {
                                    Text(previewName)
                                        .font(.system(size: 11, design: .monospaced))
                                        .foregroundColor(VoidColors.inkDim)
                                    Spacer()
                                    VoidKey(title: "SAVE TO PHOTOS", accent: VoidColors.sage, height: 32) {
                                        UIImageWriteToSavedPhotosAlbum(img, nil, nil, nil)
                                        statusBanner = "Saved \(previewName) to iPhone Photos"
                                    }
                                    .frame(width: 140)
                                }
                            }
                            .padding(.horizontal, 12)
                        }

                        ScrollView {
                            LazyVStack(spacing: 6) {
                                ForEach(engine.mediaFiles) { file in
                                    HStack {
                                        VStack(alignment: .leading, spacing: 2) {
                                            Text(file.name)
                                                .font(.system(size: 12, weight: .semibold, design: .monospaced))
                                                .foregroundColor(VoidColors.ink)
                                            Text("\(max(1, file.size / 1024)) KB · O_RDONLY")
                                                .font(.system(size: 10, design: .monospaced))
                                                .foregroundColor(VoidColors.inkDim)
                                        }
                                        Spacer()
                                        VoidKey(title: "PULL", accent: VoidColors.blue, height: 32) {
                                            statusBanner = "Downloading \(file.name)…"
                                            engine.downloadMedia(name: file.name) { data in
                                                if let data, let img = UIImage(data: data) {
                                                    previewImage = img
                                                    previewName = file.name
                                                    statusBanner = "Pulled \(file.name) (\(data.count / 1024) KB)"
                                                } else if let data {
                                                    statusBanner = "Pulled RAW \(file.name) (\(data.count / 1024) KB)"
                                                } else {
                                                    statusBanner = "Failed to download \(file.name)"
                                                }
                                            }
                                        }
                                        .frame(width: 72)
                                    }
                                    .padding(10)
                                    .background(VoidColors.surface)
                                    .overlay(Rectangle().stroke(VoidColors.hairline, lineWidth: 1))
                                }
                            }
                            .padding(.horizontal, 12)
                        }
                    }
                }
                .padding(.top, 10)
            }
            .navigationTitle("Camera Photos")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .topBarLeading) {
                    Button("Refresh") { engine.refreshMedia() }
                        .font(.system(size: 12, design: .monospaced))
                        .foregroundColor(VoidColors.inkDim)
                }
                ToolbarItem(placement: .topBarTrailing) {
                    Button("Done") { dismiss() }
                        .font(.system(size: 13, weight: .semibold, design: .monospaced))
                        .foregroundColor(VoidColors.blue)
                }
            }
        }
        .onAppear {
            engine.refreshMedia()
        }
    }
}
