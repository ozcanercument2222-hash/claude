import SwiftUI
import UIKit

@main
struct TurkceCevirApp: App {
    @StateObject private var model = AppModel.shared

    var body: some Scene {
        WindowGroup {
            RootView()
                .environmentObject(model)
                .modifier(TranslationHost(coordinator: model.coordinator))
        }
    }
}

enum AppTab: Hashable {
    case screen, text, setup
}

@MainActor
final class AppModel: ObservableObject {
    static let shared = AppModel()

    let coordinator = TranslationCoordinator()
    let demo = DemoMode.isOn
    @Published var job: ScreenJob?
    @Published var tab: AppTab = .screen
    let textJob = TextJob()
    private lazy var demoTranslator = DemoTranslator()

    var translator: TextTranslating {
        if demo { return demoTranslator }
        return coordinator
    }

    /// A new picture to translate (picked, pasted, or handed over by the Shortcuts action).
    func start(_ image: UIImage) {
        let job = ScreenJob(image: image)
        self.job = job
        tab = .screen
        let translator = self.translator
        Task {
            await job.run(with: translator)
        }
    }

    func receive(imageData: Data) {
        guard let image = UIImage(data: imageData) else { return }
        start(image)
    }
}

struct RootView: View {
    @EnvironmentObject private var model: AppModel

    var body: some View {
        TabView(selection: $model.tab) {
            ScreenTab()
                .tabItem { Label("Ekran", systemImage: "text.viewfinder") }
                .tag(AppTab.screen)
            TextTab()
                .tabItem { Label("Metin", systemImage: "character.bubble") }
                .tag(AppTab.text)
            SetupTab()
                .tabItem { Label("Kurulum", systemImage: "gearshape") }
                .tag(AppTab.setup)
        }
        .task {
            guard model.demo else { return }
            if model.job == nil {
                model.start(DemoMode.screenshot())
            }
            if model.textJob.input.isEmpty {
                model.textJob.input = DemoMode.sampleText
                await model.textJob.run(with: model.translator)
            }
            await DemoDirector.run(model)
        }
    }
}
