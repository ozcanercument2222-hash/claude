import PhotosUI
import SwiftUI
import UIKit

struct ScreenTab: View {
    @EnvironmentObject private var model: AppModel
    @State private var pickedItem: PhotosPickerItem?

    var body: some View {
        NavigationStack {
            Group {
                if let job = model.job {
                    ScreenResultView(job: job)
                } else {
                    emptyState
                }
            }
            .navigationTitle("Ekran")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                if model.job != nil {
                    ToolbarItem(placement: .topBarLeading) {
                        Button("Kapat") { model.job = nil }
                    }
                    ToolbarItem(placement: .topBarTrailing) {
                        PhotosPicker(selection: $pickedItem, matching: .images) {
                            Image(systemName: "photo.badge.plus")
                        }
                        .accessibilityLabel("Başka görüntü seç")
                    }
                }
            }
            .onChange(of: pickedItem) { _, item in
                guard let item else { return }
                Task {
                    if let data = try? await item.loadTransferable(type: Data.self), let image = UIImage(data: data) {
                        model.start(image)
                    }
                    pickedItem = nil
                }
            }
        }
    }

    private var emptyState: some View {
        ScrollView {
            VStack(spacing: 20) {
                Image(systemName: "text.viewfinder")
                    .font(.system(size: 56, weight: .light))
                    .foregroundStyle(.tint)
                    .padding(.top, 32)
                Text("Ekrandaki yazıları Türkçeye çevirir")
                    .font(.title3.weight(.semibold))
                    .multilineTextAlignment(.center)
                Text("Hangi dilde olduğunu kendisi anlar. Çeviri telefonun içinde yapılır: internet gerekmez, yazılar telefondan çıkmaz.")
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
                    .multilineTextAlignment(.center)
                PhotosPicker(selection: $pickedItem, matching: .images) {
                    Label("Ekran görüntüsü seç", systemImage: "photo.on.rectangle")
                        .frame(maxWidth: .infinity)
                }
                .buttonStyle(.borderedProminent)
                .controlSize(.large)
                Button {
                    if let image = UIPasteboard.general.image { model.start(image) }
                } label: {
                    Label("Panodaki görüntüyü çevir", systemImage: "doc.on.clipboard")
                        .frame(maxWidth: .infinity)
                }
                .buttonStyle(.bordered)
                .controlSize(.large)
                tipCard
            }
            .padding(24)
        }
    }

    private var tipCard: some View {
        VStack(alignment: .leading, spacing: 8) {
            Label("Her uygulamada tek hareketle", systemImage: "hand.tap")
                .font(.headline)
            Text("Telefonun arkasına iki kez dokununca o anki ekran Türkçesiyle açılsın: Kurulum sekmesindeki adımları bir kez yap.")
                .font(.subheadline)
                .foregroundStyle(.secondary)
            Button("Kurulumu göster") { model.tab = .setup }
                .font(.subheadline.weight(.semibold))
        }
        .padding(16)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(Color(uiColor: .secondarySystemBackground), in: RoundedRectangle(cornerRadius: 14))
    }
}
