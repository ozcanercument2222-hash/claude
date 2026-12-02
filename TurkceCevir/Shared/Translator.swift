import Foundation
import SwiftUI
import Translation

struct TranslationItem: Equatable {
    let id: String
    let text: String
}

enum TranslatorAvailability {
    case ready, needsDownload, unsupported
}

struct TranslatorError: LocalizedError {
    let message: String
    var errorDescription: String? { message }
}

/// Something that turns texts in one language into Turkish.
@MainActor
protocol TextTranslating: AnyObject {
    func availability(of source: Locale.Language) async -> TranslatorAvailability
    func translate(_ items: [TranslationItem], from source: Locale.Language) async throws -> [String: String]
}

/// Apple's on-device translation (iOS 18): free, offline, the text never leaves the phone.
/// A TranslationSession is only handed out by SwiftUI's .translationTask, so requests queue here
/// and run one language pair at a time inside the task that TranslationHost attaches to a view
/// that is always on screen.
@MainActor
final class TranslationCoordinator: ObservableObject, TextTranslating {
    static let target = Locale.Language(identifier: "tr")

    @Published var configuration: TranslationSession.Configuration?

    private final class Job {
        let source: Locale.Language
        let items: [TranslationItem]
        var continuation: CheckedContinuation<[String: String], Error>?

        init(source: Locale.Language, items: [TranslationItem], continuation: CheckedContinuation<[String: String], Error>) {
            self.source = source
            self.items = items
            self.continuation = continuation
        }

        func finish(_ result: Result<[String: String], Error>) {
            guard let continuation else { return }
            self.continuation = nil
            continuation.resume(with: result)
        }
    }

    private var queue: [Job] = []
    private var current: Job?

    func availability(of source: Locale.Language) async -> TranslatorAvailability {
        switch await LanguageAvailability().status(from: source, to: Self.target) {
        case .installed: return .ready
        case .supported: return .needsDownload
        case .unsupported: return .unsupported
        @unknown default: return .unsupported
        }
    }

    func translate(_ items: [TranslationItem], from source: Locale.Language) async throws -> [String: String] {
        guard !items.isEmpty else { return [:] }
        return try await withCheckedThrowingContinuation { continuation in
            let job = Job(source: source, items: items, continuation: continuation)
            queue.append(job)
            startNext()
            // a request the system never runs (the task did not start, a download sheet left open)
            Task { @MainActor [weak self] in
                try? await Task.sleep(nanoseconds: 180_000_000_000)
                guard let self, job.continuation != nil else { return }
                job.finish(.failure(TranslatorError(message: "Çeviri zaman aşımına uğradı.")))
                self.queue.removeAll { $0 === job }
                if self.current === job {
                    self.current = nil
                    self.startNext()
                }
            }
        }
    }

    private func startNext() {
        guard current == nil, !queue.isEmpty else { return }
        let job = queue.removeFirst()
        current = job
        let next = TranslationSession.Configuration(source: job.source, target: Self.target)
        if configuration?.source == next.source, configuration?.target == next.target {
            configuration?.invalidate()                     // the same pair again: run the task again
        } else {
            configuration = next
        }
    }

    /// Called by TranslationHost's .translationTask with the session for `configuration`.
    func run(_ session: TranslationSession) async {
        guard let job = current else { return }
        do {
            let requests = job.items.map { TranslationSession.Request(sourceText: $0.text, clientIdentifier: $0.id) }
            let responses = try await session.translations(from: requests)
            var out: [String: String] = [:]
            for response in responses {
                if let id = response.clientIdentifier {
                    out[id] = response.targetText
                }
            }
            job.finish(.success(out))
        } catch {
            job.finish(.failure(error))
        }
        if current === job {
            current = nil
            startNext()
        }
    }
}

/// Puts the coordinator's translation task on a view that stays on screen (the app's root view,
/// the share sheet's root view).
struct TranslationHost: ViewModifier {
    @ObservedObject var coordinator: TranslationCoordinator

    func body(content: Content) -> some View {
        content.translationTask(coordinator.configuration) { [coordinator] session in
            await coordinator.run(session)
        }
    }
}
