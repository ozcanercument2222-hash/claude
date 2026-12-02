import SwiftUI
import UIKit

/// The translated picture (pinch or double-tap to zoom), the original, the texts and sharing.
struct ScreenResultView: View {
    @ObservedObject var job: ScreenJob
    @State private var showTexts = false

    var body: some View {
        VStack(spacing: 0) {
            ZoomableImage(image: shownImage)
                .background(Color(uiColor: .secondarySystemBackground))
                .overlay {
                    if job.phase.busy {
                        VStack(spacing: 12) {
                            ProgressView()
                            Text(job.phase == .reading ? "Yazılar okunuyor…" : "Türkçeye çevriliyor…")
                                .font(.subheadline.weight(.medium))
                        }
                        .padding(20)
                        .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 16))
                    }
                }
            VStack(spacing: 10) {
                Picker("Görünüm", selection: $job.showOriginal) {
                    Text("Türkçe").tag(false)
                    Text("Orijinal").tag(true)
                }
                .pickerStyle(.segmented)
                .disabled(job.rendered == nil)
                statusText
                HStack(spacing: 12) {
                    Button {
                        showTexts = true
                    } label: {
                        Label("Metinler", systemImage: "text.alignleft")
                    }
                    .buttonStyle(.bordered)
                    .disabled(job.translations.isEmpty)
                    .accessibilityIdentifier("result.texts")
                    if let rendered = job.rendered {
                        ShareLink(item: Image(uiImage: rendered),
                                  preview: SharePreview("Türkçe çeviri", image: Image(uiImage: rendered))) {
                            Label("Paylaş", systemImage: "square.and.arrow.up")
                        }
                        .buttonStyle(.bordered)
                    }
                }
            }
            .padding(.horizontal, 16)
            .padding(.vertical, 12)
            .background(.bar)
        }
        .sheet(isPresented: $showTexts) {
            TextsSheet(job: job)
        }
    }

    private var shownImage: UIImage {
        if job.showOriginal { return job.image }
        return job.rendered ?? job.image
    }

    @ViewBuilder private var statusText: some View {
        switch job.phase {
        case .done:
            Text(job.summary)
                .font(.footnote)
                .foregroundStyle(.secondary)
                .multilineTextAlignment(.center)
                .accessibilityIdentifier("result.note")
        case .failed(let message):
            Text(message)
                .font(.footnote)
                .foregroundStyle(.orange)
                .multilineTextAlignment(.center)
                .accessibilityIdentifier("result.error")
        default:
            Text(" ").font(.footnote)
        }
    }
}

/// Every translated block: the Turkish text over its original, selectable, all of it copyable.
struct TextsSheet: View {
    @ObservedObject var job: ScreenJob
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            List {
                ForEach(job.blocks) { block in
                    if let translation = job.translations[block.id] {
                        VStack(alignment: .leading, spacing: 6) {
                            Text(translation)
                                .font(.body)
                            Text(block.text)
                                .font(.footnote)
                                .foregroundStyle(.secondary)
                        }
                        .textSelection(.enabled)
                        .padding(.vertical, 2)
                    }
                }
            }
            .navigationTitle("Metinler")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .topBarLeading) {
                    Button {
                        UIPasteboard.general.string = allText
                    } label: {
                        Label("Tümünü kopyala", systemImage: "doc.on.doc")
                    }
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button("Bitti") { dismiss() }
                }
            }
        }
    }

    private var allText: String {
        job.blocks.compactMap { job.translations[$0.id] }.joined(separator: "\n\n")
    }
}

/// A translated text with what it was translated from, and a copy button.
struct TextResultCard: View {
    @ObservedObject var job: TextJob

    var body: some View {
        switch job.phase {
        case .idle:
            EmptyView()
        case .working:
            HStack(spacing: 10) {
                ProgressView()
                Text("Çevriliyor…")
            }
            .font(.subheadline)
        case .done, .failed:
            VStack(alignment: .leading, spacing: 10) {
                if !job.output.isEmpty {
                    Text(job.output)
                        .font(.body)
                        .textSelection(.enabled)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .accessibilityIdentifier("text.output")
                }
                Text(job.detail)
                    .font(.footnote)
                    .foregroundStyle(job.phase == .done ? Color.secondary : Color.orange)
                if !job.output.isEmpty {
                    Button {
                        UIPasteboard.general.string = job.output
                    } label: {
                        Label("Kopyala", systemImage: "doc.on.doc")
                    }
                    .buttonStyle(.bordered)
                }
            }
            .padding(16)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(Color(uiColor: .secondarySystemBackground), in: RoundedRectangle(cornerRadius: 12))
        }
    }
}

/// A picture in a scroll view that zooms (pinch, double-tap).
struct ZoomableImage: UIViewRepresentable {
    let image: UIImage

    func makeUIView(context: Context) -> ZoomScrollView {
        let view = ZoomScrollView(frame: .zero)
        view.imageView.image = image
        return view
    }

    func updateUIView(_ view: ZoomScrollView, context: Context) {
        if view.imageView.image !== image {
            view.imageView.image = image
        }
    }
}

final class ZoomScrollView: UIScrollView, UIScrollViewDelegate {
    let imageView = UIImageView()

    override init(frame: CGRect) {
        super.init(frame: frame)
        delegate = self
        minimumZoomScale = 1
        maximumZoomScale = 6
        showsHorizontalScrollIndicator = false
        showsVerticalScrollIndicator = false
        imageView.contentMode = .scaleAspectFit
        addSubview(imageView)
        let doubleTap = UITapGestureRecognizer(target: self, action: #selector(toggleZoom(_:)))
        doubleTap.numberOfTapsRequired = 2
        addGestureRecognizer(doubleTap)
    }

    required init?(coder: NSCoder) {
        fatalError("init(coder:) is not used")
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        if zoomScale <= minimumZoomScale {
            imageView.frame = bounds
            contentSize = bounds.size
        }
    }

    func viewForZooming(in scrollView: UIScrollView) -> UIView? {
        imageView
    }

    @objc private func toggleZoom(_ gesture: UITapGestureRecognizer) {
        if zoomScale > minimumZoomScale {
            setZoomScale(minimumZoomScale, animated: true)
        } else {
            let point = gesture.location(in: imageView)
            let scale: CGFloat = 2.5
            let size = CGSize(width: bounds.width / scale, height: bounds.height / scale)
            zoom(to: CGRect(x: point.x - size.width / 2, y: point.y - size.height / 2, width: size.width, height: size.height), animated: true)
        }
    }
}
