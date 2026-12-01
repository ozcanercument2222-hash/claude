# VSTM Tune 1.8.0 (aday, 29.11.2026): LIVE düşük gecikme denemesi

**Durum:**

- Commit edilmedi.
- Dinleme yapılmadı, gerçek DAW'da denenmedi.
- LIVE şimdilik **yalnız motorda ve test aracında**. Eklentide seçilebilir değil, eklentinin davranışı 1.7.0 ile aynı.

**İstek (USER-REPORTED):** REALTIME gecikmesini 1 ms ve altına indirmek.

**Kanıt etiketleri:** MEASURED = çalıştırılan ölçüm ya da test; INSPECTED = kaynak kod incelemesi.

**Ölçümler:** 145 yeniden sentezlenmiş gerçek kayıttan alt kümeler (her 3. / 4. dosya), 44,1 kHz. Betikler ve sonuçlar `artifacts/audio-runs/2026-11-29_live/`.

## 1. Neden PSOLA ile olmuyor (INSPECTED)

REALTIME ve HQ sesi PSOLA ile kaydırıyor: her grain iki periyot uzunluğunda ve ortasından bir periyot sonrasına kadar girdiyi görmesi gerekiyor. Bu yüzden gecikme en az yaklaşık iki periyot oluyor (200 Hz'de ~10 ms). 1.7'de ölçülen sınır da buydu: 10 ms'de çıkışın sesli kalan payı %98'den %95'e düştü.

Piyasadaki "sıfır gecikmeli" ürünler başka bir yol kullanıyor: girdiyi farklı hızda okuyan bir gecikme hattı ve periyoda denk atlamalar (Eventide harmonizer'ları, Auto-Tune'un düşük gecikmeli modları). Waves Tune Real-Time host'a 0 ms bildiriyor; bir incelemede gerçek gecikmesi notanın perdesine göre 0–4 ms ölçülmüş.

## 2. LIVE nasıl çalışıyor (`TuneEngine`, `setLiveMode`)

- **Okuma:** çıkış, girdiyi `r = çıkış perdesi / giriş perdesi` hızıyla okur. İleriden hiçbir örnek okunmaz.
- **Perde:** en yeni karar kaydı (düzeltilmiş nota) ile okuma ucundaki taze perde kullanılır.
  - Taze perde, en yeni iki ses işaretinin aralığından (yaklaşık bir periyot eski) alınıyor; işaretler her örnekte güncelleniyor.
  - Son iki periyodun eğiminden 0,75 periyot ileri kestiriliyor.
  - Okuma hızı 0,2 ms ile yumuşatılıyor.
- **Atlama:** gecikme bildirilen gecikmeye inince bir periyot geri, bir periyottan fazla büyüyünce bir periyot ileri atlanır.
  - Atlama noktası dalganın en iyi tekrar ettiği yerdir (önceki periyotlarla normalize korelasyon).
  - İki okuma ucu arasında yükseltilmiş kosinüsle çapraz geçiş yapılır (periyodun yarısı, 16 örnek – 4 ms).
- **Sessiz harfler:** kaydırılmaz, gecikme en aza geri döner.
- **Analiz:** REALTIME ile aynı (dedektör, düzeltici, oktav kontrolleri).

## 3. Denenen ayarlar (MEASURED, Tenor, 37 kayıt, sert düzeltme)

| Deneme | Notadan medyan sapma | 30 ct'den fazla sapan | Karar |
|---|---|---|---|
| İlk sürüm (2 ms yumuşatma, işaretler analiz adımında) | 5,6 ct | %8,0 | |
| Yerel perde 4 periyot ortalaması | 10,1 ct | %13,8 | reddedildi: tahmin geride kalıyor |
| İşaretler her örnekte | 4,2 ct | %7,2 | kabul |
| Yumuşatma 0,5 / 0,1 ms | 2,6 / 2,2 ct | %5,8 / %5,6 | 0,2 ms kabul |
| Öngörü 0,5 / 1 periyot | 1,2 / 1,4 ct | %5,1 / %5,0 | 0,75 kabul |
| Nota geçişinde doğal geçirme (0,35 / 0,5 st) | 1,3 ct | %8,4 / %6,6 | reddedildi: geçiş hızlanmadı (29,7 → 29,5 ms) |

## 4. Sonuç: LIVE ↔ REALTIME (MEASURED)

| | REALTIME (1.7) | LIVE |
|---|---|---|
| Host'a bildirilen gecikme | 13 / 15 / 17 ms | **1 ms** (0,5 ms de çalışıyor) |
| Gerçek ortalama gecikme: Soprano·Alto / Tenor / Bas | 13 / 15 / 17 ms | **2,8 / 4,2 / 4,7 ms** |
| Gerçek en büyük gecikme (dosyaların medyanı / en kötü): Soprano·Alto | 13 ms | 5,6 / 7,6 ms |
| Tenor | 15 ms | 9,9 / 14,5 ms |
| Bas | 17 ms | 10,5 / 19,4 ms |
| Nota geçişi: şarkıcıdan çıkışa gerçek süre, medyan (Soprano·Alto / Tenor / Bas) | 31 / 36 / 38 ms | **27 / 30 / 30 ms** |
| Sert düzeltme: notadan medyan sapma (Soprano·Alto / Tenor / Bas) | 0,2 / 0,6 / 0,9 ct | 0,8 / 1,2 / 1,4 ct |
| Sert düzeltme: 30 ct'den fazla sapan kareler (Tenor) | %4,5 | %5,0 |
| +4 st kaydırma: büyük hata (Tenor) | %6,0 | %5,3 |
| Atlama pürüzü: yüksek frekans patlaması / s | 0,003 | 0,003 |
| CPU (179 s kayıt, tek çekirdek) | %1,9 | %2,3 |

**Okuma notları:**

- Gerçek gecikme 1 ms ile 1 ms + bir periyot arasında oynar. Bu yöntemin doğası: atlamalar tam bir periyot olmak zorunda.
- Nota geçişindeki ~30 ms'yi düzelticinin kendi karar mantığı belirliyor (REALTIME'da da gecikme hariç ~21 ms). LIVE bunu kısaltmıyor ama gecikmeyi aradan çıkarıyor.
- +4 st kaydırmada temiz karelerin p95 sapması LIVE'da 14–16 ct, REALTIME'da 7–14 ct. Farkın bir kısmı ölçümden: oynayan gecikme yüzünden çıkış ile giriş vibratoda tam hizalanmıyor.

## 5. Bilinen sınırlar

- **Formant kayması:** formantlar perdeyle birlikte kayar (yeniden örnekleme). Küçük düzeltmede (±1 st, ~%6) zor duyulur, büyük transpozede "sincap" sesi olur. Transpoz için formant koruma seçeneği bölüm 8'de (varsayılan kapalı). Formantı tek başına kaydırma LIVE'da yok.
- **Seviye eşleme:** transpoze ve formant için seviye eşleme LIVE'da kapalı.
- **Arayüz:** eklentide LIVE seçimi yok (parametre, arayüz, testler, pluginval henüz yapılmadı).

## 6. Testler (MEASURED, Linux)

| Test | Sonuç |
|---|---|
| LIVE kapalı: çıkış 1.7.0 ile aynı mı | 20 / 20 render bit bit aynı (REALTIME ve HQ) |
| EngineTest (1.8.0 derlemesi) | Tümü geçti (102 kontrol) |
| PluginTest (1.8.0 derlemesi) | Tümü geçti (106 kontrol) |
| pluginval 1.0.4, seviye 10 (VST3, Linux) | SUCCESS |
| Kör dinleme paketi (REALTIME ↔ LIVE, 8 paket) | Hazır, dinlenmedi |

## 7. Geliştirme turu 2: kararlı gecikme, düşük CPU, sent hatası artmadan

**İstek (USER-REPORTED):** kötü senaryoda bile gecikme kararlı kalsın, CPU düşük olsun ve artmasın, sent hatası yükselmesin, ses kalitesinden ödün verilmesin.

**Ölçüm araçları (yeni):**

- WavProbe artık yalnız `process()` süresini (dosya okuma ve yazma hariç, % gerçek zaman) ve LIVE'ın gerçek gecikme dağılımını (p50 / p95 / p99 / en büyük, 0,25 ms dilimler) yazıyor.
- `stab_eval.py`: gerçek kayıtlar (üç aralık) + 77 sentetik zor durum (gürültü, nefes, vocal fry, creak, hızlı vibrato, kayıt geçişleri, kaymalar), sert ve doğal ayar.

**Değişiklikler** (her biri tek tek ölçüldü; LIVE kapalıyken REALTIME ve HQ 1.7.0 ile bit bit aynı kaldı, 20 render):

| Adım | Ne | Sonuç (MEASURED) |
|---|---|---|
| C1 | Hedef okuma hızı ve yumuşatma katsayısı yalnız yeni karar ya da yeni işaret gelince hesaplanıyor (her örnekte `pow` / `exp` / `log2` yok) | Çıkış bit bit aynı, yük −%7 |
| C2 | LIVE'da işaretleri yeniden hizalamamak | **Reddedildi:** yük −%15, ama sert düzeltme 1,2 → 1,4 ct |
| C2b | Yeniden hizalama yalnız sondaki geçici işaretlere bakıyor (her örnekte 64 işaret taranmıyor) | Kalite aynı, yük −%11 |
| C3 | Yeniden hizalama geçici konumun çevresinde, 1/4 yarıçapla | Ortalama sapma aynı (3,295 / 3,285 ct), p90 ve 30 ct üstü daha iyi, yük −%4 |
| S1 / S1b | Atlama periyodu işaret aralığından (dedektörle %15 içinde uyuşuyorsa), dar arama | Gecikme bandı 1,18 → 1,08 periyot; sent kuyruğunda küçük artış |
| V1 | Arama ±%10 (±%8 yerine) | Kuyruk artışının yarısı geri geldi; bant 1,10 periyot |
| S3 | 15 ms'den uzun periyotlar (≈67 Hz altı: vocal fry, en pes bas) kaydırılmıyor, atlama yok | En kötü gecikme Bas 19,4 → 15,0 ms, sentetik 22,0 → 17,5 ms |
| C4 | İşaret hizalaması örnekleme hızıyla orantılı seyrek (96 kHz'de her 2., 192 kHz'de her 4. örnek) | 44,1 / 48 kHz bit bit aynı; 96 / 192 kHz doğruluk aynı, yük REALTIME −%5 / −%15, LIVE −%18 / −%15 |

**Tur sonucu (turun başına göre):**

| | Başlangıç | Sonuç |
|---|---|---|
| Tenor gecikme p50 / p95 / p99 | 4,0 / 7,5 / 8,5 ms | 3,75 / 7,25 / 8,25 ms |
| Soprano·Alto p95 / p99 | 4,75 / 5,5 ms | 4,75 / 5,25 ms |
| Bas en kötü | 19,4 ms | 15,0 ms |
| Sentetik zor durumlar en kötü / doğal ayar p95 | 22,0 / 8,5 ms | 17,5 / 6,25 ms |
| Yük: LIVE / REALTIME (Tenor, 44,1 kHz) | %2,25 / %1,90 | %1,61 / %1,71 |
| Yük 48 / 96 / 192 kHz: LIVE (REALTIME) | %1,74 / %2,91 / %7,49 (%1,92 / %3,32 / %8,02) | %1,74 / %2,97 / %6,23 (REALTIME %3,29 / %7,38 ile) |
| Sert düzeltme (73 kayıt): ortalama ≤30 ct / p90 / 30 ct üstü | 3,285 ct / 16,9 ct / %4,59 | 3,305 ct / 16,8 ct / %4,55 |
| Atlama pürüzü | 0,002 / s | 0,002 / s |

**Ses rengi (kuru sese göre zarf farkı, 36 kayıt):**

| Ayar | REALTIME | LIVE |
|---|---|---|
| Varsayılan (doğal düzeltme) | 1,34 dB | 1,43 dB |
| Sert düzeltme | 1,67 dB | 1,96 dB |
| +3 st transpoze | 1,59 dB | **9,17 dB** (formant kayıyor) |

Perde düzeltmesinde LIVE'ın ses rengi REALTIME'a yakın. Transpozede formant koruması gerekiyor: sıradaki iş.

## 8. Geliştirme turu 3: LIVE transpozda formant koruma (seçenek, varsayılan KAPALI)

**Yöntem** (`setLiveFormantPreserve`, `liveResidual`, `liveLpcAnalyse`, `lpcCoefFor`; gecikme eklemez):

1. Giriş, kendi zarfıyla düzleştirilir (LPC "artık" sinyali). Zarf 32. dereceden, son 25 ms'den (Hann) ve 1 kHz ön vurguyla bulunur; ~23 ms'de bir yenilenir.
2. Okuma uçları sesi değil, bu artık sinyali kaydırır.
3. Çalınan içeriğin zarfı geri uygulanır. Kaydırma yokken iki filtre tam ters olduğu için çıktı girişin aynısıdır.
4. Zarf katsayıları yansıma katsayısı alanında 16 örnekte bir kayarak geçer (kararlı). Ses değişmiyorsa ~65 ms'lik yumuşatma uygulanır; Itakura oranı > 6 dB ise (ses değişmiş) yeni zarf hemen alınır.
5. Seviye kilidi (20 ms): kısa süreli güç, aynı içeriğin düz okumasına eşitlenir.
6. 6 kHz Linkwitz-Riley geçişi: altı formant korumalı, üstü düz okumadan gelir.
7. Yukarı transpozda (> ~+4 st) artık sinyalin üst bandı 8. dereceden alçak geçirenle kesilir (örtüşme).

**Açılma kuralı:** yalnız istenen formant (FORMANT düğmesi; "formant transpozu izlesin" açıksa transpoz kadar) "yerinde"ye "perdeyle kaymış"tan daha yakınsa açılır. Açılış ve kapanışta 10 ms geçişler var. Transpoz 0'a dönünce çıktı yeniden bit bit düz okumadır (test edildi).

**Neden bu ayarlar (MEASURED, her biri tek tek denendi):**

| Denenen | Sonuç |
|---|---|
| Ön vurgu yok / 200 Hz / 1 kHz | Zarf farkı 5,91 / 5,48 / 5,42 dB (+3 st) |
| Derece 16 / 24 / 32 | 6,40 / 5,48 / 4,78 dB |
| Zarf her ~6 ms'de bir anlık değişirse | Harmonikler arası gürültü +4,3 dB. Zarf dondurulunca 0 (sebep zarfın değişimi) |
| Katsayı kaydırma (ara değerleme) | +4,3 → +2,6 dB |
| ~65 ms yumuşatma | Gürültü ≈ 0, ama ses değişimlerinde tiz patlaması (0,13 / s) |
| + değişime duyarlı yumuşatma + 6 kHz geçiş | Patlama 0,006 / s (düz LIVE 0,004–0,005) |
| Seviye kilidi | > 3 dB seviye düşen çerçeve %11,3 → %0,5–1,4 (REALTIME %1,2) |
| Ara değerleme hatası, örtüşme | +3 st'te etkisi yok. +12 st'te harmonikler arası gürültü +21 dB → alçak geçirenle −3 dB |
| Başka bant genişliği, F0'a göre pencere / bant, sentezde ayrı zarf, kayan sentez konumu | Kötüleştirdi, alınmadı |

**Sonuç: düz LIVE ↔ formant korumalı LIVE ↔ REALTIME (MEASURED, 36–73 kayıt, Linux, 44,1 kHz):**

| | Düz LIVE | Formant korumalı LIVE | REALTIME |
|---|---|---|---|
| Zarf farkı +3 st | 9,17 dB | 6,75 dB | 1,59 dB |
| Zarf farkı −12 / −5 / +7 / +12 st | 14,1 / 12,8 / 13,2 / 14,4 dB | 7,7 / 6,7 / 6,6 / 6,4 dB (önceki ayar, 6 kHz geçişsiz) | 3,2 / 2,0 / 1,8 / 2,1 dB |
| Spektral merkez oranı +3 st | 1,182 | 1,035 | 0,983 |
| Harmonikler arası gürültü, kuruya göre (+4 st) | +1,1 dB | +2,9 dB | – |
| Tiz patlaması (+4 st) | 0,004 / s | 0,006 / s | – |
| Kaydırılmış çıkışın ölçülen perdesi (+4 st): temiz p95 / > 50 ct | 15,9 ct / %5,3 | **18,3 ct / %6,2** | – |
| Yük (+4 st, 44,1 kHz) | %1,65 | **%2,74** | %1,88 |
| Transpoz yok | – | Çıkış ve yük değişmiyor (bit bit, 324 render) | – |

**Okuma notları:**

- Perdeyi yine aynı okuma uçları belirliyor: sentetik ünlüde perde farkı 0,02 ct.
- Gerçek kayıtlarda ölçülen perde hassasiyetinin düşmesi, çıktının daha az periyodik olmasından geliyor (harmonikler arası gürültü). Bu duyulursa "pürüz" olarak duyulur.
- Formant korumalı LIVE, düz LIVE'a göre formant kaymasını yarıya yakın azaltıyor; REALTIME'ın seviyesine ulaşmıyor.
- Bedeli:
  - CPU %66 artıyor (REALTIME'ın üstüne çıkıyor).
  - Kaydırılmış çıkışın ölçülen perde hassasiyeti düşüyor.
  - Gürültü biraz artıyor.
- "CPU artmasın, sent hatası yükselmesin" şartlarını karşılamadığı için **varsayılan KAPALI**. Karar kör dinlemeye bırakıldı.

**Testler:**

- EngineTest tümü geçti. Yeni üç kontrol:
  - Formant açık ama transpoz yokken çıktı bit bit aynı.
  - +4 st'te spektral merkez 26 ct kayıyor (düz okumada 400 ct); seviye ±0,0 dB; perde 0,02 ct.
  - Transpoz 0'a dönünce çıktı bit bit düz okuma.
- Kapalıyken (varsayılan) LIVE / REALTIME / HQ çıktısı önceki derlemeyle bit bit aynı (324 render).
- Kör dinleme paketi (düz ↔ formant korumalı, +4 / −5 st, 8 paket) hazır, dinlenmedi.

## 9. Sonraki adım (onay bekliyor)

Dinleme iyi çıkarsa LIVE eklentiye ayrı mod olarak bağlanacak:

- Yeni, sonradan eklenen bir parametre (eski oturum ve presetler bozulmaz).
- Arayüzde seçim; mod geçişinde gecikme kayması (REALTIME ↔ HQ gibi).
- Motor ve plugin testleri, pluginval, CPU; Windows derlemesi.
