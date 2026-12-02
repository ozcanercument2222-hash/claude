import Foundation
import NaturalLanguage
import UIKit

/// A picture (usually a screenshot) being read, translated and redrawn in Turkish.
@MainActor
final class ScreenJob: ObservableObject, Identifiable {
    enum Phase: Equatable {
        case reading, translating, done, failed(String)

        var busy: Bool { self == .reading || self == .translating }
        var finished: Bool { !busy }
    }

    let id = UUID()
    let image: UIImage
    @Published private(set) var phase: Phase = .reading
    @Published private(set) var blocks: [TextBlock] = []
    @Published private(set) var translations: [Int: String] = [:]
    @Published private(set) var rendered: UIImage?
    @Published private(set) var summary = ""
    @Published var showOriginal = false
    @Published var showTexts = false

    init(image: UIImage) {
        self.image = image.preparedForReading()
    }

    func run(with translator: TextTranslating) async {
        guard let cgImage = image.cgImage else {
            phase = .failed("Görüntü açılamadı.")
            return
        }
        let lines: [TextLine]
        do {
            lines = try await OCR.lines(in: cgImage)
        } catch {
            phase = .failed("Yazılar okunamadı: \(error.localizedDescription)")
            return
        }
        let found = BlockBuilder.build(lines, imageWidth: CGFloat(cgImage.width))
        blocks = found
        guard !found.isEmpty else {
            phase = .failed("Bu görüntüde yazı bulunamadı.")
            return
        }
        phase = .translating

        let plan = TranslationPlan(blocks: found)
        var result: [Int: String] = [:]
        var problems: [String] = []
        for group in plan.groups {
            let source = Locale.Language(identifier: group.language.rawValue)
            let name = LanguageDetection.name(group.language)
            if await translator.availability(of: source) == .unsupported {
                problems.append("\(name), Apple'ın cihaz içi çevirisinde yok: \(group.blocks.count) yazı çevrilemedi.")
                continue
            }
            do {
                let items = group.blocks.map { TranslationItem(id: String($0.id), text: $0.text) }
                let out = try await translator.translate(items, from: source)
                for (key, value) in out {
                    if let index = Int(key) { result[index] = value }
                }
            } catch {
                problems.append("\(name): \(error.localizedDescription)")
            }
        }
        translations = result

        let base = image
        let finalBlocks = found
        let finalTranslations = result
        rendered = await Task.detached(priority: .userInitiated) {
            OverlayRenderer.render(base, blocks: finalBlocks, translations: finalTranslations)
        }.value
        summary = plan.summary(translated: result.count, problems: problems)
        phase = result.isEmpty && !problems.isEmpty ? .failed(problems.joined(separator: "\n")) : .done
    }
}

/// Which blocks to translate, grouped by language (one translation session per language).
struct TranslationPlan {
    struct Group {
        let language: NLLanguage
        var blocks: [TextBlock]
    }

    let groups: [Group]
    let alreadyTurkish: Int

    init(blocks: [TextBlock]) {
        let candidates = blocks.filter { BlockBuilder.isTranslatable($0.text) }
        let screen = LanguageDetection.dominant(of: candidates.map(\.text))
        var byLanguage: [NLLanguage: [TextBlock]] = [:]
        var turkish = 0
        for block in candidates {
            guard let language = LanguageDetection.language(of: block.text, screen: screen) else { continue }
            if language == .turkish {
                turkish += 1
                continue
            }
            byLanguage[language, default: []].append(block)
        }
        groups = byLanguage
            .map { Group(language: $0.key, blocks: $0.value) }
            .sorted { $0.blocks.count > $1.blocks.count }
        alreadyTurkish = turkish
    }

    func summary(translated: Int, problems: [String]) -> String {
        var parts: [String] = []
        if !groups.isEmpty {
            parts.append(groups.map { LanguageDetection.name($0.language) }.joined(separator: ", ") + " → Türkçe")
        }
        parts.append(translated == 0 && groups.isEmpty ? "Çevrilecek yabancı yazı yok" : "\(translated) yazı çevrildi")
        if alreadyTurkish > 0 { parts.append("\(alreadyTurkish) zaten Türkçe") }
        var text = parts.joined(separator: " · ")
        if !problems.isEmpty { text += "\n" + problems.joined(separator: "\n") }
        return text
    }
}

/// A text (typed, pasted or shared) translated paragraph by paragraph, each in its own language.
@MainActor
final class TextJob: ObservableObject {
    enum Phase: Equatable {
        case idle, working, done, failed(String)

        var finished: Bool {
            switch self {
            case .done, .failed: return true
            case .idle, .working: return false
            }
        }
    }

    @Published var input: String
    @Published private(set) var output = ""
    @Published private(set) var detail = ""
    @Published private(set) var phase: Phase = .idle

    init(input: String = "") {
        self.input = input
    }

    func run(with translator: TextTranslating) async {
        let text = input.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !text.isEmpty else { return }
        phase = .working
        output = ""
        let paragraphs = text.components(separatedBy: "\n").map { $0.trimmingCharacters(in: .whitespaces) }
        let whole = LanguageDetection.dominant(of: [text])
        var languages: [Int: NLLanguage] = [:]
        for (index, paragraph) in paragraphs.enumerated() where BlockBuilder.isTranslatable(paragraph) {
            if let language = LanguageDetection.language(of: paragraph, screen: whole) {
                languages[index] = language
            }
        }
        var translated: [Int: String] = [:]
        var problems: [String] = []
        let grouped = Dictionary(grouping: languages.keys.sorted(), by: { languages[$0] ?? .undetermined })
        for (language, indices) in grouped where language != .turkish && language != .undetermined {
            let source = Locale.Language(identifier: language.rawValue)
            let name = LanguageDetection.name(language)
            if await translator.availability(of: source) == .unsupported {
                problems.append("\(name), Apple'ın cihaz içi çevirisinde yok.")
                continue
            }
            do {
                let items = indices.map { TranslationItem(id: String($0), text: paragraphs[$0]) }
                let out = try await translator.translate(items, from: source)
                for (key, value) in out {
                    if let index = Int(key) { translated[index] = value }
                }
            } catch {
                problems.append("\(name): \(error.localizedDescription)")
            }
        }
        output = paragraphs.enumerated().map { translated[$0.offset] ?? $0.element }.joined(separator: "\n")
        let names = Set(languages.values.filter { $0 != .turkish }).map { LanguageDetection.name($0) }.sorted()
        detail = names.isEmpty ? "Yazı zaten Türkçe." : names.joined(separator: ", ") + " → Türkçe"
        if !problems.isEmpty { detail += "\n" + problems.joined(separator: "\n") }
        phase = translated.isEmpty && !problems.isEmpty ? .failed(problems.joined(separator: "\n")) : .done
    }
}

extension UIImage {
    /// Upright, one pixel per point, at most `maxSide` pixels on the long side (the share sheet
    /// has little memory).
    func preparedForReading(maxSide: CGFloat = 3200) -> UIImage {
        let pixelSize = CGSize(width: size.width * scale, height: size.height * scale)
        let longSide = max(pixelSize.width, pixelSize.height)
        let factor = longSide > maxSide ? maxSide / longSide : 1
        if imageOrientation == .up, factor == 1, let cg = cgImage {
            return UIImage(cgImage: cg, scale: 1, orientation: .up)
        }
        let target = CGSize(width: (pixelSize.width * factor).rounded(), height: (pixelSize.height * factor).rounded())
        let format = UIGraphicsImageRendererFormat()
        format.scale = 1
        format.opaque = true
        return UIGraphicsImageRenderer(size: target, format: format).image { _ in
            draw(in: CGRect(origin: .zero, size: target))
        }
    }
}
