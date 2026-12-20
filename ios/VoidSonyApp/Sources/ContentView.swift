import SwiftUI

struct ContentView: View {
    @ObservedObject var engine: VoidSonyEngine
    @State private var showLanSheet = false
    @State private var showPhotosSheet = false

    var body: some View {
        GeometryReader { geo in
            let isLandscape = geo.size.width > geo.size.height
            ZStack {
                VoidColors.bg.ignoresSafeArea()

                if isLandscape {
                    landscapeRemote
                } else {
                    portraitRemote
                }
            }
        }
        .preferredColorScheme(.dark)
        .sheet(isPresented: $showLanSheet) {
            LanConnectSheet(engine: engine)
        }
        .sheet(isPresented: $showPhotosSheet) {
            PhotosSheet(engine: engine)
        }
    }

    // MARK: - Live LAN Status Pill (shows RTT & in-flight sync state)

    private var lanPillColor: Color {
        if !engine.snap.lanActive { return VoidColors.blue }
        if !engine.snap.lanConnected { return VoidColors.crimson }
        if engine.snap.pendingCount > 0 { return VoidColors.amber }
        return VoidColors.sage
    }

    private var lanPillText: String {
        if !engine.snap.lanActive { return "LAN" }
        if !engine.snap.lanConnected { return "OFFLINE" }
        if engine.snap.pendingCount > 0 { return "SYNC…" }
        if engine.snap.rttMs >= 0 { return "WS \(engine.snap.rttMs)ms" }
        return "WS LIVE"
    }

    private var lanButton: some View {
        Button {
            showLanSheet = true
        } label: {
            HStack(spacing: 5) {
                Circle()
                    .fill(lanPillColor)
                    .frame(width: 6, height: 6)
                Text(lanPillText)
                    .font(.system(size: 10.5, weight: .bold, design: .monospaced))
                    .foregroundColor(engine.snap.lanConnected ? lanPillColor : VoidColors.ink)
            }
            .padding(.horizontal, 9)
            .frame(height: 30)
            .background(engine.snap.lanConnected ? lanPillColor.opacity(0.12) : VoidColors.surface)
            .overlay(Rectangle().stroke(engine.snap.lanConnected ? lanPillColor : VoidColors.hairlineHi, lineWidth: 1))
        }
        .buttonStyle(VoidPressStyle())
    }

    // MARK: - Compact Top Bar (No duplicate camera telemetry — VoidSony UI IS the telemetry!)

    private var topBar: some View {
        HStack(spacing: 6) {
            // Body selector
            Menu {
                ForEach(VoidCatalog.bodies) { b in
                    Button("\(b.name) · \(b.code) v\(b.fw)") {
                        engine.selectedBodyIdx = b.id
                    }
                }
            } label: {
                let b = VoidCatalog.bodies[min(engine.selectedBodyIdx, VoidCatalog.bodies.count - 1)]
                HStack(spacing: 5) {
                    Text("VOIDSONY")
                        .font(.system(size: 11, weight: .bold, design: .monospaced))
                        .foregroundColor(VoidColors.ink)
                    Text(b.name)
                        .font(.system(size: 11, weight: .semibold, design: .monospaced))
                        .foregroundColor(VoidColors.blue)
                }
                .padding(.horizontal, 8)
                .frame(height: 30)
                .background(VoidColors.surface)
                .overlay(Rectangle().stroke(VoidColors.hairline, lineWidth: 1))
            }

            // Layout selector (Standard / Right-Thumb / Direct Rings / Cinema Home)
            Menu {
                ForEach(0..<VoidCatalog.layouts.count, id: \.self) { idx in
                    Button(VoidCatalog.layouts[idx]) {
                        engine.setLayout(idx)
                    }
                }
            } label: {
                let lname = VoidCatalog.layouts[max(0, min(engine.snap.layoutIdx, VoidCatalog.layouts.count - 1))]
                HStack(spacing: 4) {
                    Text(lname)
                        .font(.system(size: 10.5, weight: .medium, design: .monospaced))
                        .foregroundColor(VoidColors.inkDim)
                        .lineLimit(1)
                    Image(systemName: "chevron.down")
                        .font(.system(size: 8, weight: .semibold))
                        .foregroundColor(VoidColors.inkMuted)
                }
                .padding(.horizontal, 7)
                .frame(height: 30)
                .background(VoidColors.surface)
                .overlay(Rectangle().stroke(VoidColors.hairline, lineWidth: 1))
            }

            Spacer(minLength: 2)

            Button {
                showPhotosSheet = true
            } label: {
                Image(systemName: "photo.stack")
                    .font(.system(size: 12, weight: .medium))
                    .foregroundColor(VoidColors.inkDim)
                    .frame(width: 30, height: 30)
                    .background(VoidColors.surface)
                    .overlay(Rectangle().stroke(VoidColors.hairline, lineWidth: 1))
            }
            .buttonStyle(VoidPressStyle())

            lanButton
        }
    }

    // MARK: - Portrait: Pure VoidSony C99 UI + Minimal Physical Body Hardware Strip

    private var portraitRemote: some View {
        VStack(spacing: 8) {
            topBar

            // The REAL VoidSony C99 UI running natively at 60 fps as the remote!
            CameraLCDView(engine: engine)

            // Quick Theme + Live View toggle hairline strip
            HStack(spacing: 6) {
                Menu {
                    ForEach(0..<VoidCatalog.themes.count, id: \.self) { idx in
                        Button(VoidCatalog.themes[idx]) {
                            engine.setTheme(idx)
                        }
                    }
                } label: {
                    let tname = VoidCatalog.themes[max(0, min(engine.snap.themeIdx, VoidCatalog.themes.count - 1))]
                    HStack(spacing: 5) {
                        Text("THEME")
                            .font(.system(size: 9, weight: .semibold, design: .monospaced))
                            .foregroundColor(VoidColors.inkMuted)
                        Text(tname)
                            .font(.system(size: 10.5, weight: .medium, design: .monospaced))
                            .foregroundColor(VoidColors.ink)
                        Spacer()
                        Image(systemName: "chevron.down")
                            .font(.system(size: 8, weight: .semibold))
                            .foregroundColor(VoidColors.inkMuted)
                    }
                    .padding(.horizontal, 8)
                    .frame(maxWidth: .infinity)
                    .frame(height: 32)
                    .background(VoidColors.surface)
                    .overlay(Rectangle().stroke(VoidColors.hairline, lineWidth: 1))
                }

                VoidKey(
                    title: engine.snap.menuOpen ? "LIVE VIEW" : "MENU",
                    accent: engine.snap.menuOpen ? VoidColors.blue : VoidColors.hairlineHi,
                    height: 32
                ) {
                    engine.sendEvent(9)
                }
                .frame(width: 108)
            }

            // Minimal physical camera body dials (Front & Rear hardware wheels)
            HStack(spacing: 6) {
                VoidKey(title: "DIAL −", height: 38) { engine.sendEvent(17) }
                VoidKey(title: "DIAL +", height: 38) { engine.sendEvent(16) }
                VoidKey(title: "Fn", height: 38) { engine.sendEvent(10) }
                VoidKey(title: "BACK", height: 38) { engine.sendEvent(11) }
            }

            Spacer(minLength: 0)

            // Physical camera shutter / AF / Record bar (hardware buttons not on LCD)
            HStack(spacing: 6) {
                VoidKey(title: "AF ½", subtitle: "FOCUS", accent: VoidColors.hairlineHi, height: 50) {
                    engine.shutterHalf()
                }
                VoidKey(
                    title: "SHUTTER",
                    subtitle: "SHOTS \(engine.snap.shots)",
                    accent: VoidColors.blue,
                    fill: Color(red: 20/255, green: 34/255, blue: 58/255),
                    height: 50
                ) {
                    engine.shutterFull()
                }
                VoidKey(
                    title: engine.snap.recording ? "■ STOP" : "● REC",
                    subtitle: engine.snap.recording ? "LIVE" : "MOVIE",
                    accent: VoidColors.crimson,
                    fill: engine.snap.recording ? VoidColors.crimson : VoidColors.raised,
                    textColor: engine.snap.recording ? VoidColors.ink : VoidColors.crimson,
                    height: 50
                ) {
                    engine.recToggle()
                }
            }

            // Single-line telemetry & latency footer
            HStack {
                Text(engine.snap.statusLine)
                    .font(.system(size: 9.5, design: .monospaced))
                    .foregroundColor(VoidColors.inkDim)
                    .lineLimit(1)
                Spacer()
                Text("BAT \(engine.snap.batteryPct)%")
                    .font(.system(size: 9.5, weight: .semibold, design: .monospaced))
                    .foregroundColor(VoidColors.inkMuted)
            }
            .padding(.top, 2)
        }
        .padding(.horizontal, 10)
        .padding(.vertical, 6)
    }

    // MARK: - Landscape: Full Cinema Monitor VoidSony C99 UI + Slim Right Grip

    private var landscapeRemote: some View {
        HStack(spacing: 10) {
            // Massive native 60 fps VoidSony C99 UI fills almost the whole iPhone!
            CameraLCDView(engine: engine)
                .frame(maxHeight: .infinity)

            // Slim right-hand physical camera grip
            VStack(spacing: 6) {
                HStack(spacing: 4) {
                    lanButton
                    Button {
                        showPhotosSheet = true
                    } label: {
                        Image(systemName: "photo.stack")
                            .font(.system(size: 12))
                            .foregroundColor(VoidColors.inkDim)
                            .frame(width: 30, height: 30)
                            .background(VoidColors.surface)
                            .overlay(Rectangle().stroke(VoidColors.hairline, lineWidth: 1))
                    }
                    .buttonStyle(VoidPressStyle())
                }

                Menu {
                    ForEach(0..<VoidCatalog.layouts.count, id: \.self) { idx in
                        Button(VoidCatalog.layouts[idx]) { engine.setLayout(idx) }
                    }
                } label: {
                    let lname = VoidCatalog.layouts[max(0, min(engine.snap.layoutIdx, VoidCatalog.layouts.count - 1))]
                    Text("LAY · \(lname)")
                        .font(.system(size: 10, weight: .semibold, design: .monospaced))
                        .foregroundColor(VoidColors.inkDim)
                        .lineLimit(1)
                        .frame(maxWidth: .infinity)
                        .frame(height: 28)
                        .background(VoidColors.surface)
                        .overlay(Rectangle().stroke(VoidColors.hairline, lineWidth: 1))
                }

                HStack(spacing: 4) {
                    VoidKey(title: "−", height: 34) { engine.sendEvent(17) }
                    VoidKey(title: "+", height: 34) { engine.sendEvent(16) }
                }

                HStack(spacing: 4) {
                    VoidKey(
                        title: engine.snap.menuOpen ? "L0" : "MENU",
                        accent: engine.snap.menuOpen ? VoidColors.blue : VoidColors.hairlineHi,
                        height: 34
                    ) { engine.sendEvent(9) }
                    VoidKey(title: "Fn", height: 34) { engine.sendEvent(10) }
                }

                Spacer(minLength: 0)

                VoidKey(title: "AF ½", height: 34) { engine.shutterHalf() }
                VoidKey(
                    title: "SHUTTER",
                    accent: VoidColors.blue,
                    fill: Color(red: 20/255, green: 34/255, blue: 58/255),
                    height: 44
                ) { engine.shutterFull() }
                VoidKey(
                    title: engine.snap.recording ? "■ STOP" : "● REC",
                    accent: VoidColors.crimson,
                    fill: engine.snap.recording ? VoidColors.crimson : VoidColors.raised,
                    textColor: engine.snap.recording ? VoidColors.ink : VoidColors.crimson,
                    height: 38
                ) { engine.recToggle() }
            }
            .frame(width: 144)
        }
        .padding(.horizontal, 10)
        .padding(.vertical, 6)
    }
}
