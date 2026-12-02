import AppIntents
import Foundation
import UniformTypeIdentifiers

/// The Shortcuts action behind "tap the back of the phone twice": a shortcut takes a screenshot
/// ("Take Screenshot") and hands it to this action, which opens the app with the picture
/// translated.
struct TranslateScreenIntent: AppIntent {
    static let title: LocalizedStringResource = "Ekranı Türkçeye Çevir"
    static let description = IntentDescription("Bir ekran görüntüsündeki yazıları Türkçeye çevirir ve yazıların yerinde gösterir. Kestirmeler'de “Ekran Görüntüsü Al” eyleminin arkasına ekle.")
    static let openAppWhenRun = true

    @Parameter(title: "Görüntü", supportedContentTypes: [.image])
    var image: IntentFile?

    @MainActor
    func perform() async throws -> some IntentResult {
        if let image {
            AppModel.shared.receive(imageData: image.data)
        } else {
            AppModel.shared.tab = .screen
        }
        return .result()
    }
}

struct TurkceCevirShortcuts: AppShortcutsProvider {
    static var appShortcuts: [AppShortcut] {
        AppShortcut(
            intent: TranslateScreenIntent(),
            phrases: [
                "\(.applicationName) ile ekranı çevir",
                "\(.applicationName) ekranı Türkçeye çevir"
            ],
            shortTitle: "Ekranı Çevir",
            systemImageName: "text.viewfinder"
        )
    }
}
