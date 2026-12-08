# Arucad Connect (iOS)

Okul hesabınla (OIBS) giriş yaparsın; ardından ana panelden **Arugame**'e ve **Student Login**'e (öğrenci bilgi sistemi:
dersler, notlar, program, sosyal transkript...) geçersin.

- `Sources/ArucadApp.swift`: uygulamanın tamamı (SwiftUI + WKWebView; tasarım, oyunlar ve çizimler dosyanın içinde gömülü).
- `Resources/Assets.xcassets`: uygulama simgesi (ARUCAD amblemi).
- `Resources/room-*.jpg`: Arugame ana ekranının bölüm odaları (aşağıda "Bölüm odaları").
- `Resources/aru3d.js`: Arugame'in 3B modülü (three.js ve karakter modeli tek dosyada, yaklaşık 2,2 MB). Karakter ekranı
  ya da Arena'nın sınıfı ilk açıldığında yüklenir. `web3d/` içinden üretilir; elle düzenlenmez (aşağıda "3B modül").
- `tools/harfavi.py`: Harf Avı'nın hatalı yazım kutularını üretir (dosyanın başında nasıl çalıştırıldığı yazar).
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
- **Harf Avı (8.3):** Ortak bir İngilizce cümle (ör. *How old are you?*) kelime kelime kurulur. Her kelime için 12 kutu
  çıkar: biri doğru yazım, ötekiler harfleri karışmış yazımlar (*love* için *ovel*, *lvoe* gibi). Seviye yükseldikçe
  ayırt etmesi zor olanlar (yalnızca iki harfin yeri değişmiş) artar. Doğru kutu, ne kadar çabuk bulunduysa 100–500
  puan; yanlış kutu −50. Her kelimenin süresi vardır (15–60 sn); süre dolarsa kelime kendiliğinden yerine oturur,
  kırmızıyla işaretlenir ve −150 puan. Seviye başına 30 cümle. Tek başına ya da Arena'da sınıfça oynanır: sınıfta herkes
  aynı cümleyi çözer, öğretmen canlı sıralamayı görür, sonunda kürsü çıkar.
- **Karakter (8.3):** "Karakterini oluştur" ekranında 3B bir karakter yapılır: cinsiyet, ten rengi, saç modeli ve rengi,
  göz rengi, kıyafet. Önizleme parmakla çevrilir. Seçim telefonda saklanır; Arena'daki sınıfta bu karakterle oturursun.
- **Sınıf (8.3, Arena bekleme ekranı):** Oda açılınca üstü açık 3B bir sınıf kurulur. Öğretmen (odayı kuran) tahtanın
  yanında ayakta durur; katılan her öğrenci kendi karakteriyle bir sıraya oturur (karakter yapmamış olana adından
  türetilen bir karakter verilir). Tahtada sınıf kodu ve seçilen oyun yazar. Biri katılınca öğretmen el sallar, çıkanın
  sırası boşalır. En çok 16 sıra gösterilir; fazlası "+N öğrenci" diye yazar. Oyun başlayınca 3B sahne kapanır (pil ve
  ısınma için), bekleme ekranına dönülünce yeniden kurulur. iOS'ta "Hareketi Azalt" açıksa sahne kıpırdamaz.
- **Ana ekran (8.4):** Oyun tarzı ana ekran. Karakterin, okuduğun bölümün odasında ışıklı bir platformun üstünde durur
  (dokununca el sallar). Oda, OIBS'teki programından kendiliğinden seçilir: 16 lisans bölümünün her birinin odası var
  (Arkeoloji, Film Tasarımı ve Yönetimi, Fotoğraf, Plastik Sanatlar, Seramik, Tekstil ve Moda Tasarımı, Endüstriyel
  Tasarım, Mimarlık, İç Mimarlık ve Çevre Tasarımı, Kentsel Tasarım ve Peyzaj Mimarlığı, Yeni Medya ve İletişim, Dijital
  Oyun Tasarımı, Görsel İletişim Tasarımı, Modern Dans, Oyunculuk, Ses Sanatları Tasarımı). Program tanınmazsa fakülteye
  göre, o da olmazsa Arugame lobisi açılır. Düğmelerin rengi odayla değişir. Ayarlar'dan başka bir oda seçilebilir.
  - Sol üstteki kart oyun modunu seçer: Hayatta Kalma, Antrenman, Harf Avı, Replik · Diyalog, Replik · Hızlı sahneler.
    **Başla** seçili modu açar.
  - Sağ üstte ayarlar (oyuncu adı, seviye, oda), istatistikler ve **Sınıflar** (Arena: sınıf aç / katıl; bitirilen sınıf
    oyunlarının sayısı).
  - Altta **Başarımlar** (11 başarım; yeni açılan varsa kırmızı nokta) ve **Karakter Özelleştirme** (karakter yoksa
    kırmızı nokta). Mağaza yok.
  - Oda resmi yüklenemezse karakter çizilmiş bir platformun üstünde durur.
- **Hayatta Kalma (8.4):** 3 can. Her soruya 15 saniye; yanlış cevapta ya da süre dolunca bir can gider. A1'den başlar,
  her 5 doğruda bir seviye yükselir (B2'ye kadar). Canlar bitince oyun biter; rekor ve ulaşılan en yüksek seviye saklanır.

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

## 3B modül (karakter ve sınıf)

`web3d/` klasöründe:
- `blender/chibi.py`: karakter modelini Blender'ın Python modülüyle (bpy 5.3, arayüzsüz) baştan üretir: baş ve yüz,
  saç modelleri, kıyafetler, iskelet ve ağırlıklar. `out/chibi_raw.glb` yazar. Tasarım notları: `blender/BRIEF.md`.
- `src/aru3d.js`: three.js tarafı: karakter önizlemesi (`Stage`) ve sınıf sahnesi (`Classroom`).
- `build.mjs`: `npm ci` ardından `node build.mjs --release` → `Resources/aru3d.js` (model sıkıştırılıp içine gömülür).
  `node build.mjs` tarayıcıda denemek için `out/` altına yazar; `dev/*.html` sayfaları onu açar.

### Bölüm odaları (8.4)

`blender/rooms.py` ana ekranın 17 odasını (16 bölüm + lobi) Blender'ın Python modülüyle (bpy 5.3, arayüzsüz) Cycles'la
çizer. Odaların hepsi aynı kamerayla çekilir; ortadaki platform resmin içindedir ve canlı karakter (three.js) tam onun
üstüne oturur. Resim 1200×2000 dikeydir; telefonda yanlar, iPad'de üst ve alt kırpılır. PNG çıktı JPEG'e (kalite 84,
progressive) çevrilip `Resources/room-<oda>.jpg` olarak konur; uygulama yalnızca açılan odanın resmini yükler.

```
python3 rooms.py --room ses --out room-ses.png --w 1200 --h 2000 --samples 96   # 4 çekirdekte oda başına ~4-6 dk
python3 rooms.py --room ses --out room-ses.png --check                           # çizmeden platform denetimi
```

Platformun çevresi boş kalmalı: karakter resmin üstüne çizildiği için platforma basan, ona değen ya da ekranda karakterin
önüne düşen bir eşya yanlış görünür. Her oda kurulunca bu denetlenir (odada platformun merkezine uzaklık, telefon
ekranında platform elipsi ve karakterin kapladığı alan); sorunlu her nesne `CLEARANCE` satırıyla yazılır ve sonda
`CLEARANCE <oda> total 0` görülmelidir (8.4.1'de 17 odanın hepsi 0).

Odalardaki yazılar Inter yazı tipiyle (SIL Open Font License) çizilir; yazı tipi uygulamaya girmez, yalnızca resimlerin
içinde görünür.

three.js ve meshoptimizer MIT lisanslıdır; lisans metinleri `Resources/THIRD_PARTY_LICENSES.txt` içindedir (uygulamaya
da girer). Karakter modeli ve sınıf sahnesi bu proje için koddan üretildi.

## Görseller

Giriş, ana panel ve öğrenci panelindeki sanat eserleri The Arkın Rodin Collection'ın (ARUCAD) fotoğraflarıdır;
uygulamanın içine gömülüdür. Logo ve fotoğraflar ARUCAD'a aittir: uygulama herkese açık dağıtılacaksa (ör. App Store)
okulun izni gerekir. Arugame'deki kişiler ve sahneler uygulamanın kendi çizimleridir (SVG, kodla üretilir).

## Gizlilik

Kullanıcı adı yalnızca bu telefonun Keychain'inde durur. Şifre telefona yazılmaz; girişte doğrudan okulun sitesine
gönderilir. Arugame ilerlemen (XP, en iyi skorlar, başarımlar) ve karakterin yalnızca telefonda tutulur. Bölüm odası, girişte
okul sitesinden zaten gelen program adından telefonda seçilir; bunun için hiçbir yere bilgi gönderilmez. Arena'da odadakilere yalnızca
oyuncu adın, seviyen, karakterinin görünüşü (cinsiyet, ten, saç, göz rengi, kıyafet seçimi) ve cevapların gider; Online
Arena'da bunlar oda süresince Firebase'de durur.

İmzasız .ipa telefona Sideloadly / AltStore gibi kendi Apple kimliğinle imzalayan bir araçla ya da Apple geliştirici
sertifikanla yüklenir.

## GitHub'da .ipa derleme

`ArucadConnect/` klasöründe her değişiklik gönderildiğinde Actions sekmesinde "Arucad Connect .ipa" kendiliğinden çalışır
(elle: Run workflow). Bitince çalıştırmanın sayfasının altındaki Artifacts > "ArucadConnect-ipa" indirilir; içinde
`ArucadConnect.ipa` vardır.
