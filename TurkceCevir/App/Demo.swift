import SwiftUI
import UIKit

/// Demo mode (launch argument -demo), for the automated screenshots: a made-up app screen in
/// English, German and Russian is rendered, read back by the real OCR, grouped and redrawn by the
/// real code; only the translation comes from a fixed table, because the simulator cannot
/// download Apple's translation models.
enum DemoMode {
    static var isOn: Bool {
        ProcessInfo.processInfo.arguments.contains("-demo")
    }

    static let sampleText = "Hello, how are you today? I hope everything is going well."

    @MainActor
    static func screenshot() -> UIImage {
        let renderer = ImageRenderer(content: DemoScreen().frame(width: 393, height: 852))
        renderer.scale = 3
        return renderer.uiImage ?? UIImage()
    }
}

/// Demo mode walks through the screens for the automated screenshots. For each one it writes the
/// screen's name to Documents/demo-state.txt; the build machine takes the simulator's screenshot
/// and creates Documents/demo-next.txt to move on (no UI-test framework involved: that one could
/// not read the screen on the build machine's slow simulator). "done" marks the end.
@MainActor
enum DemoDirector {
    static func run(_ model: AppModel) async {
        guard let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask).first else { return }
        let state = documents.appendingPathComponent("demo-state.txt")
        let next = documents.appendingPathComponent("demo-next.txt")
        try? FileManager.default.removeItem(at: next)
        while !(model.job?.phase.finished ?? false) || !model.textJob.phase.finished {
            try? await Task.sleep(nanoseconds: 300_000_000)
        }
        let steps: [(name: String, apply: () -> Void)] = [
            ("01_ekran_turkce", { model.tab = .screen; model.job?.showOriginal = false }),
            ("02_ekran_orijinal", { model.job?.showOriginal = true }),
            ("03_metinler", { model.job?.showOriginal = false; model.job?.showTexts = true }),
            ("04_metin", { model.job?.showTexts = false; model.tab = .text }),
            ("05_kurulum", { model.tab = .setup })
        ]
        for step in steps {
            step.apply()
            try? await Task.sleep(nanoseconds: 3_000_000_000)          // animations, the language list
            try? step.name.write(to: state, atomically: true, encoding: .utf8)
            for _ in 0..<480 {                                        // up to 2 minutes for the screenshot
                if FileManager.default.fileExists(atPath: next.path) {
                    try? FileManager.default.removeItem(at: next)
                    break
                }
                try? await Task.sleep(nanoseconds: 250_000_000)
            }
        }
        try? "done".write(to: state, atomically: true, encoding: .utf8)
    }
}

@MainActor
final class DemoTranslator: TextTranslating {
    private let table: [String: String] = [
        "settings": "Ayarlar",
        "notifications": "Bildirimler",
        "sounds": "Sesler",
        "badges": "Rozetler",
        "show previews": "Önizlemeleri Göster",
        "allow notifications to stay up to date with messages from your friends and family":
            "Arkadaşlarından ve ailenden gelen mesajlardan haberdar olmak için bildirimlere izin ver.",
        "hey are we still meeting tomorrow at the coffee shop near the station":
            "Selam! Yarın istasyonun yanındaki kafede buluşmamız hâlâ geçerli mi?",
        "willkommen zurück deine bestellung ist unterwegs": "Tekrar hoş geldin! Siparişin yolda.",
        "доставка ожидается завтра до обеда": "Teslimat yarın öğlene kadar bekleniyor.",
        "turn on": "Aç",
        "privacy policy terms of service": "Gizlilik Politikası · Hizmet Koşulları",
        "hello how are you today i hope everything is going well": "Merhaba, bugün nasılsın? Umarım her şey yolundadır."
    ]

    func availability(of source: Locale.Language) async -> TranslatorAvailability {
        .ready
    }

    func translate(_ items: [TranslationItem], from source: Locale.Language) async throws -> [String: String] {
        try? await Task.sleep(nanoseconds: 300_000_000)
        var out: [String: String] = [:]
        for item in items {
            out[item.id] = table[Self.key(item.text)] ?? "[TR] " + item.text
        }
        return out
    }

    static func key(_ text: String) -> String {
        let kept = text.lowercased().unicodeScalars.map { scalar -> Character in
            CharacterSet.letters.contains(scalar) || CharacterSet.decimalDigits.contains(scalar) ? Character(scalar) : " "
        }
        return String(kept).split(separator: " ").joined(separator: " ")
    }
}

private struct DemoScreen: View {
    private let blue = Color(red: 0.0, green: 0.48, blue: 1.0)
    private let grey = Color(white: 0.45)

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            Text("9:41")
                .font(.system(size: 17, weight: .semibold))
                .padding(.horizontal, 32)
                .padding(.top, 18)
                .padding(.bottom, 24)
            Text("Settings")
                .font(.system(size: 34, weight: .bold))
                .padding(.horizontal, 20)
            Text("Notifications")
                .font(.system(size: 13))
                .textCase(.uppercase)
                .foregroundStyle(grey)
                .padding(.horizontal, 36)
                .padding(.top, 26)
                .padding(.bottom, 8)
            VStack(spacing: 0) {
                row("Sounds", on: true)
                Rectangle().fill(Color(white: 0.88)).frame(height: 1).padding(.leading, 16)
                row("Badges", on: false)
                Rectangle().fill(Color(white: 0.88)).frame(height: 1).padding(.leading, 16)
                row("Show Previews", on: true)
            }
            .background(Color.white, in: RoundedRectangle(cornerRadius: 10))
            .padding(.horizontal, 20)
            Text("Allow notifications to stay up to date with messages from your friends and family.")
                .font(.system(size: 13))
                .foregroundStyle(grey)
                .padding(.horizontal, 36)
                .padding(.top, 8)
            Text("Hey! Are we still meeting tomorrow at the coffee shop near the station?")
                .font(.system(size: 17))
                .foregroundStyle(.white)
                .padding(.horizontal, 14)
                .padding(.vertical, 10)
                .background(blue, in: RoundedRectangle(cornerRadius: 18))
                .frame(maxWidth: 300, alignment: .trailing)
                .frame(maxWidth: .infinity, alignment: .trailing)
                .padding(.horizontal, 20)
                .padding(.top, 34)
            Text("Willkommen zurück! Deine Bestellung ist unterwegs.")
                .font(.system(size: 17))
                .foregroundStyle(.black)
                .padding(.horizontal, 14)
                .padding(.vertical, 10)
                .background(Color(white: 0.9), in: RoundedRectangle(cornerRadius: 18))
                .frame(maxWidth: 300, alignment: .leading)
                .padding(.horizontal, 20)
                .padding(.top, 14)
            Text("Доставка ожидается завтра до обеда.")
                .font(.system(size: 17))
                .foregroundStyle(.black)
                .padding(.horizontal, 14)
                .padding(.vertical, 10)
                .background(Color(white: 0.9), in: RoundedRectangle(cornerRadius: 18))
                .frame(maxWidth: 300, alignment: .leading)
                .padding(.horizontal, 20)
                .padding(.top, 10)
            Spacer(minLength: 20)
            Text("Turn On")
                .font(.system(size: 17, weight: .semibold))
                .foregroundStyle(.white)
                .frame(maxWidth: .infinity)
                .padding(.vertical, 14)
                .background(blue, in: RoundedRectangle(cornerRadius: 12))
                .padding(.horizontal, 20)
            Text("Privacy Policy · Terms of Service")
                .font(.system(size: 13))
                .foregroundStyle(grey)
                .frame(maxWidth: .infinity)
                .padding(.top, 14)
                .padding(.bottom, 40)
        }
        .foregroundStyle(.black)
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        .background(Color(red: 0.95, green: 0.95, blue: 0.97))
        .environment(\.colorScheme, .light)
    }

    private func row(_ title: String, on: Bool) -> some View {
        HStack {
            Text(title)
                .font(.system(size: 17))
            Spacer()
            Capsule()
                .fill(on ? Color.green : Color(white: 0.85))
                .frame(width: 51, height: 31)
                .overlay(alignment: on ? .trailing : .leading) {
                    Circle().fill(Color.white).padding(2)
                }
        }
        .padding(.horizontal, 16)
        .padding(.vertical, 11)
    }
}
