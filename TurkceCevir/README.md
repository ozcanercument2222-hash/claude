# Türkçe Çevir (iPhone)

Ekrandaki yazıları, hangi dilde olursa olsun, Türkçeye çevirip **yazıların yerinde** gösterir
(Google Lens gibi). Dil kendiliğinden anlaşılır. Çeviriyi Apple'ın telefon içi motoru yapar:
ücretsizdir, internet istemez, yazılar telefondan çıkmaz. iOS 18 veya üstü gerekir.

## Neden "tek hareketle" ve neden ekran görüntüsü?

Apple, bir uygulamanın başka uygulamaların ekranını kendiliğinden okumasına ya da üstüne yazmasına
izin vermez (Android'de bu mümkündür, iPhone'da değil). En yakın çözüm: **telefonun arkasına iki
kez dokunmak**. Bir kestirme o anki ekranın görüntüsünü alır, uygulama yazıları okur, Türkçeye
çevirir ve ekranı Türkçe hâliyle gösterir. Hangi uygulamada olursan ol çalışır.

## Kullanım yolları

1. **Arkaya iki kez dokun** (kurulum aşağıda): o anki ekran Türkçesiyle açılır.
2. **Paylaş menüsü**: bir uygulamada yazıyı seç ya da ekran görüntüsünün küçük resmine dokun →
   Paylaş → **Türkçeye Çevir**.
3. **Uygulamanın içinde**: *Ekran* sekmesinden bir ekran görüntüsü seç; *Metin* sekmesine yazı
   yapıştır.

Sonuç ekranında: *Türkçe / Orijinal* arasında geçiş, iki parmakla ya da çift dokunarak yakınlaştırma,
*Metinler* (bütün çeviriler liste hâlinde, kopyalanabilir), *Paylaş* (çevrilmiş görüntü).

## Kurulum (bir kez)

### 1. Uygulamayı telefona yükle

`TurkceCevir.ipa` imzasızdır; kendi Apple kimliğinle imzalanarak yüklenir. Windows'ta en kolayı
**Sideloadly**:

1. Bilgisayara Sideloadly'yi kur (Apple'ın iTunes ve iCloud'unun Microsoft Store dışı sürümleri de gerekir).
2. iPhone'u kabloyla bağla, Sideloadly'de `TurkceCevir.ipa`yı seç, Apple kimliğini yaz, *Start*.
3. iPhone'da: Ayarlar › Gizlilik ve Güvenlik › **Geliştirici Modu**'nu aç (telefon yeniden başlar).
4. Ayarlar › Genel › **VPN ve Aygıt Yönetimi** › kendi Apple kimliğine güven.

Ücretsiz Apple kimliğiyle imzalanan uygulamalar 7 gün çalışır; sonra Sideloadly ile yeniden yüklenir
(Sideloadly bunu kendiliğinden yenileyebilir). Ücretli geliştirici hesabıyla 1 yıl çalışır.

### 2. Kestirmeyi hazırla

1. **Kestirmeler** uygulaması › sağ üstte **+**.
2. **Ekran Görüntüsü Al** eylemini ekle.
3. Altına **Ekranı Türkçeye Çevir** eylemini ekle (Türkçe Çevir uygulamasının eylemi); Görüntü:
   *Ekran Görüntüsü*.
4. Kestirmenin adı: **Ekranı Çevir**.

### 3. Arkaya dokunmaya bağla

Ayarlar › Erişilebilirlik › Dokunma › **Arkaya Dokunma** › *Çift Dokunma* › **Ekranı Çevir**.
Eylem Düğmesi olan iPhone'larda istersen: Ayarlar › Eylem Düğmesi › Kestirme › **Ekranı Çevir**.

### 4. Dil paketleri

Bir dilin çeviri paketi ilk kullanımda indirilir (bir kez, Wi-Fi önerilir). Uygulamanın *Kurulum*
sekmesinde hangi dillerin hazır olduğu görünür ve önceden indirilebilir.

## Sınırlar

- Çevrilebilen diller, Apple'ın telefon içi çevirisinin desteklediği dillerdir (İngilizce, Almanca,
  Fransızca, İspanyolca, İtalyanca, Portekizce, Rusça, Ukraynaca, Arapça, Çince, Japonca, Korece,
  Hintçe, Endonezce, Lehçe, Felemenkçe, Tayca, Vietnamca ...; tam liste *Kurulum* sekmesinde).
  Listede olmayan bir dil görünürse uygulama bunu söyler.
- Yazı okuma (OCR) Apple'ın Vision çerçevesiyle yapılır: çok küçük, el yazısı ya da süslü yazılar
  okunamayabilir.
- Çeviri yazının yerine çizilir; Türkçesi uzunsa yazı biraz küçültülür ya da alana sığmazsa aşağı
  taşar.
- Canlı (sürekli) çeviri yoktur: her çeviri senin bir hareketinle (arkaya dokunma, paylaş) başlar.

## Geliştirme

SwiftUI, iOS 18. Proje XcodeGen ile tanımlıdır (`project.yml`): `xcodegen generate`.

- `Shared/`: okuma (`OCR.swift`, Vision), satırları bloklara toplama (`TextBlocks.swift`), dil
  tanıma (`Language.swift`, NaturalLanguage), çeviri sırası (`Translator.swift`, Translation),
  işler (`Jobs.swift`), Türkçeyi görüntünün üstüne çizme (`Overlay.swift`), sonuç ekranları.
- `App/`: uygulama (sekmeler), Kestirmeler eylemi (`Intents.swift`), demo modu (`-demo`).
- `ActionExtension/`: paylaş menüsündeki **Türkçeye Çevir**.
- `Tests/`: birim testleri (gruplama, dil, OCR, renkler, sığdırma, çizim).
- Demo modu (`-demo`): uydurma bir İngilizce / Almanca / Rusça ekranı gerçek OCR ile okur, gruplar
  ve Türkçesini çizer; ekranları sırayla açar, derleme makinesi simülatörün ekran görüntülerini
  alır. Simülatöre çeviri modelleri inemediği için yalnızca çeviri sabit bir tablodan gelir.

Derleme `.github/workflows/turkce-cevir.yml` ile GitHub'daki macOS makinesinde yapılır.
