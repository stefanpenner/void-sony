import SwiftUI

struct CameraLCDView: View {
    @ObservedObject var engine: VoidSonyEngine
    @State private var isDragging = false

    var body: some View {
        Color.black
            .aspectRatio(4.0 / 3.0, contentMode: .fit)
            .overlay(
                GeometryReader { geo in
                    ZStack {
                        if let cg = engine.lcdImage {
                            Image(decorative: cg, scale: 1.0, orientation: .up)
                                .resizable()
                                .interpolation(.none)
                                .frame(width: geo.size.width, height: geo.size.height)
                        }
                    }
                    .contentShape(Rectangle())
                    .gesture(
                        DragGesture(minimumDistance: 0, coordinateSpace: .local)
                            .onChanged { value in
                                let pt = mapPoint(value.location, in: geo.size)
                                if !isDragging {
                                    isDragging = true
                                    engine.touch(phase: 0, x: pt.x, y: pt.y)
                                } else {
                                    engine.touch(phase: 1, x: pt.x, y: pt.y)
                                }
                            }
                            .onEnded { value in
                                let pt = mapPoint(value.location, in: geo.size)
                                isDragging = false
                                engine.touch(phase: 2, x: pt.x, y: pt.y)
                            }
                    )
                }
            )
            .overlay(
                Rectangle()
                    .stroke(engine.snap.recording ? VoidColors.crimson : VoidColors.hairlineHi, lineWidth: 1)
            )
    }

    private func mapPoint(_ loc: CGPoint, in size: CGSize) -> (x: Int32, y: Int32) {
        guard size.width > 1, size.height > 1 else { return (0, 0) }
        let nx = max(0.0, min(1.0, loc.x / size.width))
        let ny = max(0.0, min(1.0, loc.y / size.height))
        return (Int32(nx * 639.0), Int32(ny * 479.0))
    }
}
