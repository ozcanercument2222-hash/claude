import Foundation
import NaturalLanguage

enum LanguageDetection {
    private static let turkishLocale = Locale(identifier: "tr_TR")

    /// The language of everything on the screen together: the best guess for short labels.
    static func dominant(of texts: [String]) -> NLLanguage? {
        let recognizer = NLLanguageRecognizer()
        recognizer.processString(texts.joined(separator: "\n"))
        return recognizer.dominantLanguage
    }

    /// The language of one piece of text. Short text is often ambiguous ("Menu", "Start"): unless
    /// its own guess is clear (a script only one language uses, for example), it takes the
    /// screen's language.
    static func language(of text: String, screen: NLLanguage?) -> NLLanguage? {
        let recognizer = NLLanguageRecognizer()
        recognizer.processString(text)
        let hypotheses = recognizer.languageHypotheses(withMaximum: 3)
        guard let best = hypotheses.max(by: { $0.value < $1.value }) else { return screen }
        if best.value >= 0.85 { return best.key }
        let letters = text.unicodeScalars.filter { CharacterSet.letters.contains($0) }.count
        if letters < 16, let screen { return screen }
        return best.value >= 0.5 ? best.key : (screen ?? best.key)
    }

    /// The language's name in Turkish ("İngilizce").
    static func name(_ language: NLLanguage) -> String {
        name(identifier: language.rawValue)
    }

    static func name(_ language: Locale.Language) -> String {
        name(identifier: language.minimalIdentifier)
    }

    private static func name(identifier: String) -> String {
        guard let name = turkishLocale.localizedString(forIdentifier: identifier), let first = name.first else { return identifier }
        return String(first).uppercased(with: turkishLocale) + name.dropFirst()
    }
}
