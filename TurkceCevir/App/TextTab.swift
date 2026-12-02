import SwiftUI
import UIKit

struct TextTab: View {
    @EnvironmentObject private var model: AppModel

    var body: some View {
        NavigationStack {
            TextTabContent(job: model.textJob, translator: model.translator)
                .navigationTitle("Metin")
                .navigationBarTitleDisplayMode(.inline)
        }
    }
}

private struct TextTabContent: View {
    @ObservedObject var job: TextJob
    let translator: TextTranslating
    @FocusState private var editing: Bool

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 16) {
                Text("Herhangi bir dildeki yazıyı yaz ya da yapıştır.")
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
                TextEditor(text: $job.input)
                    .focused($editing)
                    .frame(minHeight: 140)
                    .padding(8)
                    .scrollContentBackground(.hidden)
                    .background(Color(uiColor: .secondarySystemBackground), in: RoundedRectangle(cornerRadius: 12))
                    .accessibilityIdentifier("text.input")
                HStack {
                    Button {
                        if let string = UIPasteboard.general.string { job.input = string }
                    } label: {
                        Label("Yapıştır", systemImage: "doc.on.clipboard")
                    }
                    .buttonStyle(.bordered)
                    Spacer()
                    Button {
                        editing = false
                        Task { await job.run(with: translator) }
                    } label: {
                        Label("Türkçeye çevir", systemImage: "arrow.right.circle.fill")
                    }
                    .buttonStyle(.borderedProminent)
                    .disabled(job.input.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty || job.phase == .working)
                }
                TextResultCard(job: job)
            }
            .padding(20)
        }
        .scrollDismissesKeyboard(.interactively)
    }
}
