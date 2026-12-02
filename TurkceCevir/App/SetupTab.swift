import SwiftUI
import Translation
import UIKit

struct SetupTab: View {
    var body: some View {
        NavigationStack {
            List {
                Section {
                    StepRow(number: 1, text: "Kestirmeler uygulamasını aç, sağ üstteki + ile yeni bir kestirme oluştur.")
                    StepRow(number: 2, text: "“Ekran Görüntüsü Al” eylemini ekle.")
                    StepRow(number: 3, text: "Altına “Ekranı Türkçeye Çevir” eylemini ekle (Türkçe Çevir uygulamasının eylemi). Görüntü olarak “Ekran Görüntüsü” seçili olsun.")
                    StepRow(number: 4, text: "Kestirmenin adını “Ekranı Çevir” yap.")
                    Button {
                        open("shortcuts://")
                    } label: {
                        Label("Kestirmeler'i aç", systemImage: "square.2.layers.3d")
                    }
                } header: {
                    Text("1 · Kestirmeyi hazırla")
                } footer: {
                    Text("Bunu yalnızca bir kez yaparsın.")
                }

                Section {
                    StepRow(number: 1, text: "Ayarlar › Erişilebilirlik › Dokunma › Arkaya Dokunma.")
                    StepRow(number: 2, text: "“Çift Dokunma”yı seç, listeden “Ekranı Çevir” kestirmesini işaretle.")
                    StepRow(number: 3, text: "Eylem Düğmesi olan iPhone'larda istersen: Ayarlar › Eylem Düğmesi › Kestirme › “Ekranı Çevir”.")
                } header: {
                    Text("2 · Arkaya iki kez dokununca çalışsın")
                } footer: {
                    Text("Artık hangi uygulamadaysan telefonun arkasına iki kez dokun: ekran görüntüsü alınır, yazılar Türkçeye çevrilip yerlerinde gösterilir. Uygulamaya dönmek için sol üstteki adına dokun ya da alttan kaydır.")
                }

                Section {
                    StepRow(number: 1, text: "Bir uygulamada yazıyı seç ya da aldığın ekran görüntüsünün küçük resmine dokun.")
                    StepRow(number: 2, text: "Paylaş › “Türkçeye Çevir”.")
                } header: {
                    Text("Paylaş menüsünden")
                }

                LanguagePacksSection()

                Section {
                    Text("Apple, bir uygulamanın başka uygulamaların ekranını kendiliğinden okumasına ya da üstüne yazmasına izin vermez. Bu yüzden çeviri, senin bir hareketinle alınan ekran görüntüsü üzerinden yapılır.")
                    Text("Çeviriyi Apple'ın telefon içi motoru yapar: ücretsizdir, internet istemez, yazılar telefondan çıkmaz. Yukarıdaki listede olan diller çevrilebilir; olmayan bir dil görünürse uygulama bunu söyler.")
                } header: {
                    Text("Bilmen gerekenler")
                }
                .font(.footnote)
                .foregroundStyle(.secondary)
            }
            .navigationTitle("Kurulum")
        }
    }

    private func open(_ string: String) {
        if let url = URL(string: string) {
            UIApplication.shared.open(url)
        }
    }
}

private struct StepRow: View {
    let number: Int
    let text: String

    var body: some View {
        HStack(alignment: .firstTextBaseline, spacing: 12) {
            Text("\(number)")
                .font(.footnote.weight(.bold))
                .foregroundStyle(.white)
                .frame(width: 22, height: 22)
                .background(Circle().fill(Color.accentColor))
            Text(text)
                .font(.subheadline)
        }
        .padding(.vertical, 2)
    }
}

/// The languages Apple's on-device translation offers into Turkish, whether each one is on the
/// phone, and a download button for those that are not.
private struct LanguagePacksSection: View {
    struct Row: Identifiable {
        let id: String
        let language: Locale.Language
        let name: String
        let status: LanguageAvailability.Status
    }

    @State private var rows: [Row] = []
    @State private var loading = true
    @State private var download: TranslationSession.Configuration?

    var body: some View {
        Section {
            if loading {
                HStack(spacing: 10) {
                    ProgressView()
                    Text("Diller yükleniyor…").foregroundStyle(.secondary)
                }
            } else if rows.isEmpty {
                Text("Dil listesi alınamadı.").foregroundStyle(.secondary)
            } else {
                ForEach(rows) { row in
                    HStack {
                        Text(row.name)
                        Spacer()
                        statusView(row)
                    }
                }
            }
        } header: {
            Text("Dil paketleri (→ Türkçe)")
        } footer: {
            Text("Bir dilin paketi ilk çeviride indirilir; burada önceden indirebilirsin (Wi-Fi önerilir).")
        }
        .task { await load() }
        .translationTask(download) { session in
            try? await session.prepareTranslation()
            await load()
        }
    }

    @ViewBuilder private func statusView(_ row: Row) -> some View {
        switch row.status {
        case .installed:
            Label("Hazır", systemImage: "checkmark.circle.fill")
                .font(.footnote)
                .foregroundStyle(.green)
        case .supported:
            Button("İndir") {
                download = TranslationSession.Configuration(source: row.language, target: TranslationCoordinator.target)
            }
            .buttonStyle(.bordered)
            .font(.footnote)
        default:
            Text("Yok")
                .font(.footnote)
                .foregroundStyle(.secondary)
        }
    }

    @MainActor private func load() async {
        let availability = LanguageAvailability()
        let languages = await availability.supportedLanguages
        var seen = Set<String>()
        var result: [Row] = []
        for language in languages {
            let code = language.languageCode?.identifier ?? language.minimalIdentifier
            let key = code + "-" + (language.script?.identifier ?? "")
            if code == "tr" || seen.contains(key) { continue }
            seen.insert(key)
            let status = await availability.status(from: language, to: TranslationCoordinator.target)
            result.append(Row(id: key, language: language, name: LanguageDetection.name(language), status: status))
        }
        let turkish = Locale(identifier: "tr_TR")
        rows = result.sorted { $0.name.compare($1.name, locale: turkish) == .orderedAscending }
        loading = false
    }
}
