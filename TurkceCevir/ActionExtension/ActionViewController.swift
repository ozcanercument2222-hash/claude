import SwiftUI
import UIKit
import UniformTypeIdentifiers

/// "Türkçeye Çevir" in the share sheet: a picture is read and redrawn in Turkish, a text is
/// translated.
@objc(ActionViewController)
final class ActionViewController: UIViewController {
    private let model = ActionModel()

    override func viewDidLoad() {
        super.viewDidLoad()
        let root = ActionRootView(model: model) { [weak self] in
            self?.extensionContext?.completeRequest(returningItems: nil, completionHandler: nil)
        }
        .modifier(TranslationHost(coordinator: model.coordinator))
        let host = UIHostingController(rootView: root)
        addChild(host)
        host.view.frame = view.bounds
        host.view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        view.addSubview(host.view)
        host.didMove(toParent: self)
        model.load(from: extensionContext)
    }
}

@MainActor
final class ActionModel: ObservableObject {
    let coordinator = TranslationCoordinator()
    @Published var screen: ScreenJob?
    @Published var text: TextJob?
    @Published var problem: String?

    func load(from context: NSExtensionContext?) {
        let items = (context?.inputItems as? [NSExtensionItem]) ?? []
        let providers = items.flatMap { $0.attachments ?? [] }
        if let provider = providers.first(where: { $0.hasItemConformingToTypeIdentifier(UTType.image.identifier) }) {
            provider.loadDataRepresentation(forTypeIdentifier: UTType.image.identifier) { data, _ in
                Task { @MainActor in
                    if let data, let image = UIImage(data: data) {
                        self.startScreen(image)
                    } else {
                        self.problem = "Görüntü açılamadı."
                    }
                }
            }
            return
        }
        if let provider = providers.first(where: { $0.hasItemConformingToTypeIdentifier(UTType.plainText.identifier) }) {
            provider.loadItem(forTypeIdentifier: UTType.plainText.identifier, options: nil) { item, _ in
                var string: String?
                if let value = item as? String {
                    string = value
                } else if let data = item as? Data {
                    string = String(data: data, encoding: .utf8)
                } else if let url = item as? URL {
                    string = try? String(contentsOf: url, encoding: .utf8)
                }
                Task { @MainActor in
                    if let string, !string.isEmpty {
                        self.startText(string)
                    } else {
                        self.problem = "Yazı alınamadı."
                    }
                }
            }
            return
        }
        if let text = items.compactMap({ $0.attributedContentText?.string }).first(where: { !$0.isEmpty }) {
            startText(text)
            return
        }
        problem = "Çevrilecek bir yazı ya da görüntü bulunamadı."
    }

    private func startScreen(_ image: UIImage) {
        let job = ScreenJob(image: image)
        screen = job
        let translator = coordinator
        Task { await job.run(with: translator) }
    }

    private func startText(_ string: String) {
        let job = TextJob(input: string)
        text = job
        let translator = coordinator
        Task { await job.run(with: translator) }
    }
}

struct ActionRootView: View {
    @ObservedObject var model: ActionModel
    let close: () -> Void

    var body: some View {
        NavigationStack {
            Group {
                if let screen = model.screen {
                    ScreenResultView(job: screen)
                } else if let text = model.text {
                    ScrollView {
                        VStack(alignment: .leading, spacing: 14) {
                            Text(text.input)
                                .font(.footnote)
                                .foregroundStyle(.secondary)
                                .lineLimit(8)
                            TextResultCard(job: text)
                        }
                        .padding(20)
                    }
                } else if let problem = model.problem {
                    Text(problem)
                        .foregroundStyle(.secondary)
                        .padding()
                } else {
                    ProgressView()
                }
            }
            .navigationTitle("Türkçeye Çevir")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    Button("Bitti", action: close)
                }
            }
        }
    }
}
