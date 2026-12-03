# Arucad Connect (iOS)

Okul hesabınla (OIBS) giriş yaparsın; ardından ana panelden **Arugame**'e ve **Student Login**'e (öğrenci bilgi sistemi:
dersler, notlar, program, sosyal transkript...) geçersin.

- `Sources/ArucadApp.swift`: uygulamanın tamamı (SwiftUI + WKWebView; tasarım, oyunlar ve çizimler dosyanın içinde gömülü).
- `Resources/Assets.xcassets`: uygulama simgesi (ARUCAD amblemi).
- `Supporting/Info.plist`: yerel ağ izni metni ve Bonjour servisi (Arena'nın sınıf içi modu için).
- `project.yml`: XcodeGen proje tanımı. Mac'te `brew install xcodegen && xcodegen generate` ile `Arucad.xcodeproj` oluşur.
- Deponun kökündeki `.github/workflows/arucad.yml`: GitHub Actions'ta macOS üzerinde imzasız `ArucadConnect.ipa` derler
  (en altta).

## Arugame (İngilizce hazırlık)

Tamamı uygulamanın içindedir, internetsiz çalışır (online Arena hariç). Seviyeler: A1, A2, B1, B2.

- **Replik (video gibi sahneler):** 16 mekânda (kafe, mağaza, otel, havalimanı, doktor, eczane, sokak...) animasyonlu
  sahneler. Kamera konuşana yakın plan geçer; konuşanın ağzı, başı ve kolu oynar, dinleyen başını sallar; arka plan
  bulanıktır (alan derinliği). Sesler telefonun İngilizce sesiyle okunur.
  - *Diyalog:* Her seviyede 16 diyalog (ör. A2 "Customer Dialogue": müşteri / satış görevlisi). Sen bazen müşteri,
    bazen görevli olursun; sıran gelince doğru cümleyi seçersin ve karakterin onu söyler. Karşı taraf konuşunca
    "... sana ne dedi?" diye sorulur.
  - *Hızlı sahneler:* Tek repliklik sahneler; "Ne dedi?" (iki Türkçe anlamdan doğrusu).
  - Toplam 64 diyalog, seviye başına yaklaşık 100 replik.
- **Antrenman:** Tek başına, süreli sorular. Türler: dilbilgisi, kelime, okuma, dinleme, resimli.
  Seviye başına 100 yazılı soru; dinleme soruları diyalog repliklerinden, resimli sorular kadrodan üretilir.
- **Resimli sorular:** Kişiyi gösterip doğru/yanlış cümle ("She's wearing a red dress..."), tarife uyan kişiyi seçme
  ("Who is wearing ...?"), sahne sorusu ("Where are they?" / "What are they probably doing?"). Zorluk seviyeye göre artar.
- **Kadro:** 100 farklı kişi. Her birinin üstü, altı, ayakkabısı, saçı (ya da başörtüsü) ve ten rengi başka herkesten
  farklıdır; kıyafet renkleri tenle ve birbirleriyle karışmayacak şekilde seçilir. Kadro sabit bir tohumdan üretildiği
  için her telefonda aynıdır (Arena'da herkes aynı kişiyi görür).
- **Arena (Kahoot tarzı):** Kurucu oda açar (oyuncu olarak katılır ya da yalnız yönetir); herkes kendi seviyesinde ya da
  karışık sorular; soru sayısı, süre ve türler ayarlanır. Bağlantı: *Sınıf içi* (aynı ortamdaki telefonlar, internetsiz,
  en çok 7 oyuncu + kurucu) ya da *Online* (Firebase, aşağıda).

## Online Arena için Firebase (isteğe bağlı)

1. https://console.firebase.google.com adresinde yeni proje aç.
2. Build > Realtime Database > Create database (bölge seç, "locked mode" ile başla).
3. Rules sekmesine şunu yapıştır ve Publish:
   ```json
   {"rules":{"arugame":{"rooms":{"$code":{".read":"auth != null",".write":"auth != null"}}}}}
   ```
4. Build > Authentication > Get started > Sign-in method > **Anonymous**'u etkinleştir.
5. Proje ayarları (dişli) > General > "Web API Key" değerini kopyala. Realtime Database sayfasındaki adresi kopyala
   (ör. `https://arugame-1234-default-rtdb.europe-west1.firebasedatabase.app`).
6. `Sources/ArucadApp.swift` içinde şu iki satırı doldur:
   ```swift
   static let firebaseAPIKey = "..."
   static let firebaseDatabaseURL = "https://..."
   ```
Boş bırakılırsa Arena yalnız sınıf içi çalışır; online seçeneği bunu söyler. Odalar, kurucu odadan çıkınca silinir.

## Öğrenci portalı (8.2)

Okul sitesinden sayfa okunurken yalnızca **tıklamadan sonra yeni gelen ve ekranda görünen** içerik alınır.
Gizli kalmış eski sayfalar ve her sayfada tekrar eden üst bilgi yeni sayfaya karışmaz. Sayfa henüz yüklenmediyse önceki
sayfanın verisi gösterilmez; uygulama bekler, sayfa 15 saniyede gelmezse "okunamadı" der.

8.2'de düzeltilenler (8.1'de Ders Programı gibi sayfalar tablo düzenini kaybedip düz yazıya dönebiliyordu):
- Sayfanın tablosu, tıklamadan önce ana sayfada görünen bir tablonun aynısı olsa da artık alınır. Yalnızca değişmeyen
  bir bölümde aynen duran tekrar (her sayfadaki üst bilgi gibi) ayıklanır; sayfada başka tablo yoksa ve o tablo sayfanın
  asıl içeriğiyse o da alınır.
- Sayfa önce başlığını, tablosunu biraz sonra (sitenin betiğiyle) getiriyorsa uygulama hemen düz yazıya dönmez; sayfa
  1,5 saniye değişmeden kalırsa yazıyı alır.
- Yenileme düğmesi başlıktan sayfanın altına taşındı ("Okul sitesinden yenile"): uzun başlıklar yine tek satıra sığar.
  Düğme o sayfayı okul sitesinden yeniden okur.

## 10 Kasım

10 Kasım saat 09.05'ten 11 Kasım 00.00'a kadar (telefonun saatiyle, her yıl):
- Uygulama siyah-beyaz anma temasına geçer; üst fotoğraflar Atatürk portresiyle yer değiştirir, logo anma logosuna döner,
  ana ekranlarda anma kartı çıkar.
- 09.05'te uygulama açıksa bir dakikalık **saygı duruşu** ekranı açılır (Kapat ile kapanır).
- Uygulama simgesi anma simgesine (`Resources/Assets.xcassets/AtaIcon.appiconset`) döner; 11 Kasım'da eski simgeye döner.
  iOS simgeyi yalnızca uygulama açıkken değiştirmeye izin verir: 09.05'te uygulama kapalıysa simge, uygulama ilk
  açıldığında değişir. Her değişimde iOS kısa bir bilgi kutusu gösterir.

Portre: Mustafa Kemal Atatürk, 1930'lar. Wikimedia Commons, dosya "Ataturk1930s.jpg", lisans: kamu malı (PD-Turkey).
Anma simgesi ve logosu kullanıcının verdiği çizimdir.

## Görseller

Giriş, ana panel ve öğrenci panelindeki sanat eserleri The Arkın Rodin Collection'ın (ARUCAD) fotoğraflarıdır;
uygulamanın içine gömülüdür. Logo ve fotoğraflar ARUCAD'a aittir: uygulama herkese açık dağıtılacaksa (ör. App Store)
okulun izni gerekir. Arugame'deki kişiler ve sahneler uygulamanın kendi çizimleridir (SVG, kodla üretilir).

## Gizlilik

Kullanıcı adı yalnızca bu telefonun Keychain'inde durur. Şifre telefona yazılmaz; girişte doğrudan okulun sitesine
gönderilir. Arugame ilerlemen (XP, en iyi skorlar) yalnızca telefonda tutulur. Online Arena'da yalnızca oyuncu adın, seviyen ve
cevapların oda süresince Firebase'e gider.

İmzasız .ipa telefona Sideloadly / AltStore gibi kendi Apple kimliğinle imzalayan bir araçla ya da Apple geliştirici
sertifikanla yüklenir.

## GitHub'da .ipa derleme

`ArucadConnect/` klasöründe her değişiklik gönderildiğinde Actions sekmesinde "Arucad Connect .ipa" kendiliğinden çalışır
(elle: Run workflow). Bitince çalıştırmanın sayfasının altındaki Artifacts > "ArucadConnect-ipa" indirilir; içinde
`ArucadConnect.ipa` vardır.
