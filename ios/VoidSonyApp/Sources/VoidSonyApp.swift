import SwiftUI

@main
struct VoidSonyApp: App {
    @StateObject private var engine = VoidSonyEngine()

    var body: some Scene {
        WindowGroup {
            ContentView(engine: engine)
        }
    }
}
