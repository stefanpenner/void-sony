import SwiftUI

enum VoidColors {
    static let bg       = Color(red: 5/255,   green: 6/255,   blue: 9/255)
    static let surface  = Color(red: 14/255,  green: 17/255,  blue: 24/255)
    static let raised   = Color(red: 22/255,  green: 27/255,  blue: 38/255)
    static let hairline = Color(red: 36/255,  green: 43/255,  blue: 61/255)
    static let hairlineHi = Color(red: 58/255, green: 69/255, blue: 96/255)
    static let ink      = Color(red: 243/255, green: 245/255, blue: 249/255)
    static let inkDim   = Color(red: 139/255, green: 149/255, blue: 170/255)
    static let inkMuted = Color(red: 88/255,  green: 98/255,  blue: 118/255)
    static let blue     = Color(red: 102/255, green: 170/255, blue: 255/255)
    static let sage     = Color(red: 110/255, green: 207/255, blue: 176/255)
    static let amber    = Color(red: 240/255, green: 208/255, blue: 112/255)
    static let crimson  = Color(red: 238/255, green: 68/255,  blue: 68/255)
}

struct SonyBodySpec: Identifiable, Hashable {
    let id: Int
    let name: String
    let code: String
    let fw: String
    let verified: Bool
}

enum VoidCatalog {
    static let bodies: [SonyBodySpec] = [
        SonyBodySpec(id: 0, name: "α1 II",    code: "ILCE-1M2",  fw: "4.00", verified: true),
        SonyBodySpec(id: 1, name: "α1",       code: "ILCE-1",    fw: "4.00", verified: false),
        SonyBodySpec(id: 2, name: "α7R V",    code: "ILCE-7RM5", fw: "4.00", verified: false),
        SonyBodySpec(id: 3, name: "α9 III",   code: "ILCE-9M3",  fw: "4.00", verified: false),
        SonyBodySpec(id: 4, name: "α7C II",   code: "ILCE-7CM2", fw: "2.01", verified: false),
        SonyBodySpec(id: 5, name: "α7CR",     code: "ILCE-7CR",  fw: "2.01", verified: false),
        SonyBodySpec(id: 6, name: "α6700",    code: "ILCE-6700", fw: "2.00", verified: false),
        SonyBodySpec(id: 7, name: "FX2",      code: "ILME-FX2",  fw: "1.01", verified: false),
        SonyBodySpec(id: 8, name: "ZV-E10 II",code: "ZV-E10M2",  fw: "1.02", verified: false),
    ]

    static let layouts: [String] = [
        "Standard",
        "Right-Thumb",
        "Direct Rings",
        "Cinema Home",
    ]

    static let themes: [String] = [
        "Blue Void",
        "Orange Void",
        "Void",
        "Paper",
        "Studio",
        "Signal",
        "Void Paper",
        "Lumen",
        "Darkroom",
        "Carbon",
    ]
}

/// Sharp architectural keycap button matching VoidSony desktop/camera aesthetic.
struct VoidKey: View {
    let title: String
    var subtitle: String? = nil
    var accent: Color = VoidColors.hairline
    var fill: Color = VoidColors.raised
    var textColor: Color = VoidColors.ink
    var active: Bool = false
    var height: CGFloat = 38
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            VStack(spacing: 1) {
                Text(title)
                    .font(.system(size: 11, weight: .semibold, design: .monospaced))
                    .foregroundColor(active ? VoidColors.bg : textColor)
                    .lineLimit(1)
                    .minimumScaleFactor(0.75)
                if let subtitle {
                    Text(subtitle)
                        .font(.system(size: 8.5, weight: .medium, design: .monospaced))
                        .foregroundColor(active ? VoidColors.bg.opacity(0.8) : VoidColors.inkDim)
                        .lineLimit(1)
                }
            }
            .frame(maxWidth: .infinity)
            .frame(height: height)
            .background(active ? accent : fill)
            .overlay(
                Rectangle()
                    .stroke(active ? accent : accent, lineWidth: 1)
            )
        }
        .buttonStyle(VoidPressStyle())
    }
}

struct VoidPressStyle: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .opacity(configuration.isPressed ? 0.68 : 1.0)
            .scaleEffect(configuration.isPressed ? 0.985 : 1.0)
            .animation(.easeOut(duration: 0.08), value: configuration.isPressed)
    }
}
