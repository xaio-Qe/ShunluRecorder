import SwiftUI

@main
struct ShunluRecorderApp: App {
    @StateObject private var model = RecorderModel()

    var body: some Scene {
        Window("瞬录 Shunlu Recorder", id: "main") {
            ContentView()
                .environmentObject(model)
                .preferredColorScheme(.dark)
        }
        .windowResizability(.contentSize)
        .defaultPosition(.center)
        .commands {
            CommandGroup(replacing: .newItem) {}
        }
    }
}
