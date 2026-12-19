# NanoVNA-H4 DipStick-TR (`DT-2.1-TR PRO`)

[![Sürüm](https://img.shields.io/badge/S%C3%BCr%C3%BCm-DT--2.1--TR%20PRO-00c8ff?style=for-the-badge)](https://github.com/karacalibt/NanoVNA-DipStick/releases/latest)
[![Donanım](https://img.shields.io/badge/Donan%C4%B1m-NanoVNA--H4%20(STM32F303)-1f6feb?style=for-the-badge)](#donanım-ve-uyumluluk)
[![Dil](https://img.shields.io/badge/Aray%C3%BCz-Tam%20T%C3%BCrk%C3%A7e%20(Atkinson)-2ea043?style=for-the-badge)](#türkçe-arayüz-ve-5-temiz-tema)
[![AI Köprüsü](https://img.shields.io/badge/AI%20Asistan-ESP32--C3%20%2B%20Web%20OTA-f59e0b?style=for-the-badge)](#kasa-içi-esp32-c3-yapay-zekâ-köprüsü)
[![Lisans](https://img.shields.io/badge/Lisans-GPL--3.0-6e7681?style=for-the-badge)](LICENSE)

**NanoVNA-H4** (4" ekranlı, `STM32F303` tabanlı) Vektör Ağ Analizörünü **tam Türkçe**, **Yatay (`480×320`) & Dikey (`320×480`)** arayüzlü, gelişmiş RF ölçüm araçlarına, **kasa içi ESP32-C3 Yapay Zekâ (AI) asistanına** ve **Windows PC Canlı Kontrol & HD Vektör Stüdyosuna** sahip modern bir saha ölçüm cihazına dönüştüren açık kaynaklı yazılım sürümüdür.

> Bu proje, [HamRadioDude/NanoVNA-DipStick](https://github.com/HamRadioDude/NanoVNA-DipStick) (`DT-1.17-test3`), [DiSlord/NanoVNA-D](https://github.com/DiSlord/NanoVNA-D) ve [ttrftech/NanoVNA](https://github.com/ttrftech/NanoVNA) (edy555) açık kaynaklı projeleri temel alınarak geliştirilmiş Türkçe PRO çatalıdır (fork).

---

## İçindekiler

- [Öne Çıkan Yenilikler](#öne-çıkan-yenilikler)
- [Ekran Görüntüleri](#ekran-görüntüleri)
- [Türkçe Arayüz ve 5 Temiz Tema](#türkçe-arayüz-ve-5-temiz-tema)
- [RF Ölçüm ve Analiz Araçları](#rf-ölçüm-ve-analiz-araçları)
- [Kasa İçi ESP32-C3 Yapay Zekâ Köprüsü](#kasa-içi-esp32-c3-yapay-zekâ-köprüsü)
- [Windows PC Canlı Kontrol ve AI Stüdyo](#windows-pc-canlı-kontrol-ve-ai-stüdyo)
- [Donanım ve Uyumluluk](#donanım-ve-uyumluluk)
- [Kurulum (DFU Yedekleme ve Yükleme)](#kurulum-dfu-yedekleme-ve-yükleme)
- [Kaynaktan Derleme ve Simülatör](#kaynaktan-derleme-ve-simülatör)
- [Güvenlik Uyarıları](#güvenlik-uyarıları)
- [Sürüm Geçmişi ve Lisans](#sürüm-geçmişi-ve-lisans)

---

## Öne Çıkan Yenilikler

| Alan | Özellikler |
|---|---|
| **Tam Türkçe Arayüz** | Özel derlenmiş **Atkinson Hyperlegible** yazı tipleriyle gerçek Türkçe karakter desteği (`Ç Ğ İ Ö Ş Ü ç ğ ı ö ş ü`), Türkçe yardım sayfaları ve uluslararası RF terimlerinin (`SWR`, `Smith`, `R + jX`, `S21`, `TDR`, `L-Ağı`, `ESR`, `Q`, `SRF`, `CW`, `dBm`, `S-metre`) korunması. |
| **4 Yönlü Ekran (Yatay + Dikey)** | `MENÜ → AYARLAR → Ekran` altından tek dokunuşla **Dikey (`320×480`)**, **Dikey Ters**, **Yatay (`480×320`)** ve **Yatay Ters** geçişi. Yatay modda 2 sütunlu menüler ve bölünmüş geniş canlı grafikler. |
| **5 RF Cihaz Teması** | `SİBER` (varsayılan), `GÜNDÜZ` (güneş ışığı uyumlu), `KEHRİBAR` (spektrum analizör stili), `KOBALT` (stüdyo) ve `RENK DOSTU` (renk körlüğü dostu) — Ayarlar menüsünde canlı 4-renkli önizleme kutucuklarıyla. |
| **Gelişmiş RF Araçları (`DT-2.0 PRO`)** | **S21 Filtre / Balun**, **TDR Kablo Arıza Mesafesi**, canlı bağlantı şemalı **L-Ağı Empedans Eşleştirme (`LP/HP`)**, **LC Bobin / Kondansatör & Kuvars Kristal (`Fs/Fp/Q/ESR`)**, **Serbest Frekans Tarama** ve **HOLD (Ekran Dondurma)**. |
| **EasySA Esinli Yeni Araçlar (`DT-2.1 PRO`)** | **Filtre Testi Pro** (otomatik filtre sınıflandırma, Insertion Loss, `-3 dB` / `-40 dB` genişlik, Shape Factor), **RF Sinyal Üreteci (CW)** (`PORT 1`, `50 kHz – 900+ MHz`, güvenli `KAPALI` başlangıç), **Deneysel `PORT 2` Bant Tarayıcı & Sinyal Kontrol** (`~dBm`, S-metre, `MAX HOLD`, 4 tepe + servis etiketi). |
| **Kasa İçi ESP32-C3 AI Asistan** | `P3` dahili UART üzerinden **RF-Sessiz** mimari (ölçüm sırasında Wi-Fi tamamen kapalı). Tek dokunuşlu `[AI]` düğmesi, dahili Türkçe Web paneli (`192.168.4.1`), **Gemini / OpenAI / Groq / OpenRouter / Ollama / Webhook** desteği, LittleFS ölçüm geçmişi ve **kasa açmadan kablosuz Web OTA güncelleme**. |
| **Windows PC Kontrol & HD Vektör Stüdyo** | USB üzerinden canlı ekran yansıtma, fare ile kontrol, HiDPI + Keskin (Sharp-Bilinear) büyütme, tam ekran (`F11`), **Full-HD/4K Canlı Vektör Grafikleri (`SWR + RL + Smith + Crosshair`)**, `.s1p`/`.csv`/HTML-PDF raporlama ve PC üzerinden doğrudan AI yorumu. |
| **Fabrika Kalibrasyon Koruması** | `144,040 B / 145,408 B` Flash bütçesi (`0x08023800` altı) sayesinde cihazın orijinal fabrika kalibrasyonu (`slot 0`) silinmeden kurulur; sabit RAM `32,496 / 32,768 B` ile tüm H4 revizyonlarında güvenlidir. |

---

## Ekran Görüntüleri

### Yatay (`480×320`) PRO Görünümü
![Yatay 480x320 PRO Görünümü](docs/images/dt21_landscape_showcase.png)

### `DT-2.1 PRO` — EasySA Esinli Yeni RF Araçları
![DT-2.1 PRO Filtre Testi Pro, CW Üreteç ve PORT 2 RX Araçları](docs/images/dt21_easysa_tools.png)

### `DT-2.0 PRO` — Gelişmiş RF Analiz Araçları
![DT-2.0 PRO TDR, L-Ağı Eşleştirme, LC/Kristal ve Gelişmiş Menü](docs/images/dt21_rf_tools.png)

### Dikey (`320×480`) Temel Saha Ekranları
![Dikey Temel Saha Ekranları](docs/images/dt21_core_portrait.png)

---

## Türkçe Arayüz ve 5 Temiz Tema

Flash alanını verimli tutmak ve saha okunabilirliğini en üst düzeye çıkarmak için yalnızca yüksek kontrastlı **5 seçkin RF tema paleti** tutulmuştur (`MENÜ → AYARLAR → Tema`):

![5 RF Cihaz Teması Karşılaştırması](docs/images/dt21_themes_5.png)

1. **`SİBER`** *(Varsayılan)* — Derin gece mavisi zemin + camgöbeği (`#00E0FF`) vurgular, düşük göz yorgunluğu.
2. **`GÜNDÜZ`** — Beyaz zemin + yüksek kontrastlı koyu lacivert çizgiler, doğrudan güneş ışığı altında net okuma.
3. **`KEHRİBAR`** — Klasik RF spektrum analizörü esintili sıcak kehribar/altın palet.
4. **`KOBALT`** — Stüdyo mavisi zemin + yumuşak vurgu renkleri.
5. **`RENK DOSTU`** — Mavi/turuncu kontrastlı, renk körlüğü dostu palet.

---

## RF Ölçüm ve Analiz Araçları

### Ana Menü Araçları
- **Anten Kontrol:** Seçili amatör/ISM/PMR/LoRa bandında hedefte `SWR`, Return Loss (`RL dB`), en iyi `SWR` (dip frekansı), karmaşık empedans (`R + jX Ω`), `2:1 SWR` bant genişliği, bant kenarları, **anten kısalt / uzat (%)** tavsiyesi, 5 kademeli puanlama ve tek dokunuşlu `[AI]` düğmesi.
- **Çoklu Bant Tara:** Seçili gruptaki (HF, VHF/UHF, ISM/LoRa vb.) tüm bantları kendi kalibrasyon slotlarıyla sırayla tarar.
- **Canlı Ölçüm (`Tune`):** Tek bir frekansta canlı `SWR`, `R + jX`, tekerlek adımı ve bugüne kadar görülen en iyi `SWR` takibi.
- **SWR Grafiği:** Tam ekran canlı `SWR` eğrisi, işaretçi kaydırma ve kayıtlı eğri kıyaslaması.
- **Kablo Kontrol:** Koaksiyel kablo uzunluğu (`m` / `ft`), uzak uç durumu (`AÇIK` / `KISA` / `YÜK`), 28 MHz / 146 MHz / çoklu bant kayıp tablosu ve hazır/özel VF seçimi (`RG-58`, `RG-8X`, `RG-213`, `LMR-240`, `LMR-400`, `RG-174`, `RG-316`, `RG-6`, `RG-59`).
- **Kayıtlı Sonuçlar:** Son 10 anten taramasını saklar ve canlı ölçümün altına referans eğrisi olarak bindirerek kıyaslar.
- **Rehberli Kalibrasyon:** Ekranda doğru portu gösteren ok ile adım adım `OPEN → SHORT → LOAD` kalibrasyonu; yanlış parça algılama koruması ve fabrika kalibrasyon slotunu koruyan akıllı slot yönetimi.

### Gelişmiş Menü (`MENÜ → GELİŞMİŞ`)
1. **Smith Grafiği:** Gerçek zamanlı Smith Diyagramı, `SWR 2:1` çemberi, işaretçi `Z = R ± jX Ω` ve `RL dB`.
2. **R + jX Grafiği:** Frekansa bağlı direnç (`R`) ve reaktans (`X`) eğrileri.
3. **Filtre Testi Pro (`S21 P1 → P2`):** `THRU (0 dB)` referans alma, otomatik filtre tipi tanıma (`BANT GEÇİREN`, `ALÇAK GEÇİREN`, `YÜKSEK GEÇİREN`, `ÇENTİK FİLTRE`), gölgeli `-3 dB` geçiş bandı, **Insertion Loss (`Kayıp dB`)**, `-3 dB` alt/üst köşeler, `-40 dB` (veya `-20 dB`) durdurma bandı ve **Shape Factor (`Şek.F`)**.
4. **TDR Kablo Arıza:** Ters FFT darbe yanıtı ile kablo üzerindeki kırık, kısa devre veya su almış ek noktasının metre cinsinden mesafesi ve yansıma yüzdesi.
5. **L-Ağı Eşleştirme (`nH / pF`):** Hedef frekanstaki karmaşık empedansı `50 Ω` (veya `75 Ω`) sisteme eşlemek için `Alçak Geçiren (LP)` ve `Yüksek Geçiren (HP)` L-ağı bileşen değerleri, `Q` faktörü ve **canlı bağlantı şeması**.
6. **LC / Kristal Ölçer:** Bobin (`nH / uH`), kondansatör (`pF / nF`), `ESR`, `Q` faktörü, öz rezonans (`SRF`) ve kuvars kristal seri/paralel rezonans (`Fs`, `Fp`, `Q`, `ESR`) ölçümü.
7. **Serbest Tarama:** Tuş takımı veya hazır aralıklarla (`FM`, `Hava`, `PMR`, `1–500 MHz`) herhangi bir frekans aralığında SWR, S21, TDR veya LC ölçümü.
8. **RF Sinyal Üreteci (`CW PORT 1`):** `Si5351 / MS5351` üzerinden `50 kHz – 900+ MHz` gerçek CW kare dalga çıkışı. **Güvenlik gereği her açılışta `KAPALI` başlar.** 4 çıkış sürücü kademesi (`2 / 4 / 6 / 8 mA` ≈ `-12 / -6 / -3 / 0 dBm`) ve 5 frekans adımı (`1 kHz – 10 MHz`). Ekrandan çıkınca normal VNA taraması otomatik geri yüklenir.
9. **Bant Tarayıcı P2 *(Deneysel)*:** Gerçek **RX-only** donanım modu (`PORT 1` TX kapatılır). `PORT 2` üzerinden ham I/Q genliğini okuyarak `~dBm` spektrum çizer. 9 hazır bant (`2m`, `PMR 446`, `ISM 433`, `70cm`, `LoRa 868`, `FM Radyo`, `Hava`, `CB 27`, `Serbest`), **`MAX HOLD`**, en güçlü **4 tepeye** `1..4` etiketleri + olası Türkçe servis adı ve tek dokunuşla **`İNCELE`** geçişi.
10. **Sinyal Kontrol P2 *(Deneysel)*:** Hedef frekans çevresinde dar spektrum taraması, yaklaşık `~dBm` tepe seviyesi, **S-metre (`S1..S9+xx`)**, frekans sapması (`Hz/kHz`), `HOLD` ve **`[AI]`** ile doğrudan Türkçe yapay zekâ yorumu.
11. **Koaks Testi (`Z0, VF`):** Bilinmeyen kabloların karakteristik empedansını (`Z0`) ve hız faktörünü (`VF`) açık/kısa uç ölçümüyle hesaplar.

---

## Kasa İçi ESP32-C3 Yapay Zekâ Köprüsü

Kaynak kod: [`esp32-c3-ai/NanoVNA_AI_C3/`](esp32-c3-ai/NanoVNA_AI_C3/) · Hazır OTA paketi: [Releases](https://github.com/karacalibt/NanoVNA-DipStick/releases/latest)

### RF-Sessiz Mimari
NanoVNA ölçüm yaparken Wi-Fi modülü **tamamen kapalı** tutulur, böylece RF ölçümlerine gürültü sızmaz. Wi-Fi yalnızca siz cihazda **`[AI]` / `ANALİZ`** veya **`WI-FI`** tuşuna bastığınızda açılır ve işlem bitince otomatik kapanır.

### Donanım Bağlantısı (NanoVNA-H4 `P3` Header ↔ ESP32-C3 Mini)

| NanoVNA-H4 `P3` Pini | ESP32-C3 Mini (`ESP32-C3FH4`) | Açıklama |
|---|---|---|
| `5V` *(en üst pin, P2 tarafı)* | `5V` *(3V3 değil!)* | Anahtarlı 5V güç beslemesi *(P3 `VDD` 3.3V hattını Wi-Fi için kullanmayın)* |
| `UART_TX` *(alttan 3. pin, PA9)* | `GPIO20` (`RX`) | Çapraz UART bağlantısı (`TX → RX`, `115200 baud`) |
| `UART_RX` *(alttan 2. pin, PA10)* | `GPIO21` (`TX`) | Çapraz UART bağlantısı (`RX ← TX`, `115200 baud`) |
| `GND` *(en alt pin, USB-C tarafı)* | `GND` | Ortak şase |

### Desteklenen AI Sağlayıcıları ve Web Paneli (`http://192.168.4.1`)
- **Bulut & Yerel AI:** Google Gemini API (`gemini-2.5-flash`, `3.8` / `4` serisi ve canlı model listesi çekme), OpenAI, Groq, OpenRouter, yerel **Ollama** ve **n8n / Özel Webhook** (ham JSON veri gönderimi).
- **Tam Ölçüm Desteği:** Anten (`A:`), Canlı Ölçüm (`T:`), Kablo (`C:`), S21 Filtre (`S:`), TDR (`D:`), L-Ağı (`M:`), LC/Kristal (`L:`) ve Deneysel PORT 2 RX (`R:`).
- **Ölçüm Geçmişi:** Son 15 analiz ESP32-C3 dahili `LittleFS` belleğinde saklanır ve Web panelinden incelenebilir.
- **Kablosuz Web OTA Güncelleme:** İlk programlamadan sonra kasayı açmaya gerek yoktur! Cihazdan `AI ASİSTAN → WI-FI` açıp tarayıcıda `http://192.168.4.1` → **OTA Güncelleme** bölümünden yeni `.bin` dosyasını kablosuz yükleyebilirsiniz (kayıtlı Wi-Fi ve API ayarları NVS'de korunur).

---

## Windows PC Canlı Kontrol ve AI Stüdyo

Kaynak kod: [`tools/pc/nanovna_pc.py`](tools/pc/nanovna_pc.py) · Hazır `.exe`: [Releases](https://github.com/karacalibt/NanoVNA-DipStick/releases/latest)

- **Canlı Ekran Yansıtma & Fare Kontrolü:** NanoVNA-H4 USB ile PC'ye bağlıyken cihaz ekranını canlı yansıtır; tıklama ve sürükleme hareketlerini doğrudan cihaza gönderir.
- **HiDPI & Keskin Büyütme:** Windows Per-Monitor HiDPI desteği, `Oto / 1x / 1.5x / 2x / 2.5x / 3x` zoom, `✦ Keskin` (Sharp-Bilinear) ölçekleyici, sürüklenebilir bölünmüş pencere ve `⛶ Büyük Ekran (F11)`.
- **`📈 HD Vektör` Modu:** Cihazdan ham S11 verisi çekerek Full-HD / 4K netliğinde canlı **SWR + Return Loss + Smith Chart** çizer, senkronize fare imleci (crosshair) ile her noktada frekans/empedans okur.
- **Dışa Aktarma & Kıyaslama:** `.png` ekran görüntüsü, `.s1p` Touchstone, `.csv`, iki `.s1p` dosyasını üst üste kıyaslama ve tek tıkla yazdırılabilir **HTML / PDF Ölçüm Raporu**.
- **Doğrudan PC AI Asistanı:** ESP32-C3 takılı olmasa bile PC üzerinden ham S11 verisi + canlı ekran görüntüsünü Gemini / OpenAI / Groq / Ollama / Webhook ile Türkçe yorumlatır.

---

## Donanım ve Uyumluluk

| Hedef | Durum | Bellek / Notlar |
|---|---|---|
| **NanoVNA-H4** (`STM32F303CCT6`, Rev 4.2 / 4.3, `Si5351` & `MS5351`) | ✅ Gerçek cihazda test edildi | Flash: **`144,040 / 145,408 B`** (`1,368 B` boş) · Sabit RAM: **`32,496 / 32,768 B`** (`272 B` boş) |
| **Fabrika Kalibrasyon Koruması (`0x08023800+`)** | ✅ Korunuyor | `NO_SD=1` derlemesi ile fabrika kalibrasyon slot 0 korunur |
| **NanoVNA-H (2.8")** | ⚠️ Uyumsuz | Bu `.bin` **yalnızca 4" NanoVNA-H4** içindir; 2.8" H için yüklemeyin |

---

## Kurulum (DFU Yedekleme ve Yükleme)

> **Öneri:** [Releases](https://github.com/karacalibt/NanoVNA-DipStick/releases/latest) sayfasından hazır **`DipStick-H4-DT-2.1-TR-Windows.zip`** paketini indirebilirsiniz (içinde `dfu-util.exe`, `install.bat`, `restore.bat`, `NanoVNA-H4_DipStick-DT-2.1-TR.bin`, `NanoVNA_AI_C3_v2.1_OTA.bin` ve `NanoVNA-H4-PC-Studyo.exe` bulunur).

### 1. NanoVNA-H4'ü DFU Moduna Alma
- **Mevcut yazılımdan:** `CONFIG → DFU → RESET AND ENTER DFU` (DipStick yüklüyse `MENÜ → AYARLAR → Yazılım (DFU)` tuşuna iki kez basın).
- **Donanımsal (ekran karanlıksa):** Cihaz kapalıyken **tekerlek (jog) düğmesine basılı tutarak** güç anahtarını açın (ekran siyah kalır, PC'de `STM32 Bootloader` görünür).

### 2. Fabrika Yedeği Alma ve Yükleme (`dfu-util`)
```powershell
# 1) Mevcut yazılım + fabrika kalibrasyonu yedeği (256 KB)
dfu-util -d 0483:df11 -a 0 -s 0x08000000:262144 -U h4-fabrika-yedek.bin

# 2) DT-2.1-TR PRO yükleme (fabrika kalibrasyon alanına dokunmaz)
dfu-util -d 0483:df11 -a 0 -s 0x08000000:leave -D NanoVNA-H4_DipStick-DT-2.1-TR.bin
```

Orijinal yazılıma dönmek isterseniz aynı yedeği geri yazabilirsiniz:
```powershell
dfu-util -d 0483:df11 -a 0 -s 0x08000000:leave -D h4-fabrika-yedek.bin
```

### 3. ESP32-C3 İlk Programlama (Arduino CLI / Arduino IDE)
- **Kart:** `ESP32C3 Dev Module`
- **USB CDC On Boot:** `Enabled` · **Flash Mode:** `DIO` · **Flash Size:** `4MB`
- **Partition Scheme:** `Minimal SPIFFS (1.9MB APP with OTA / 190KB SPIFFS)` *(Web OTA için şarttır)*
- **Kütüphane:** `ArduinoJson` (v7.x)

```powershell
arduino-cli compile --fqbn "esp32:esp32:esp32c3:CDCOnBoot=cdc,FlashMode=dio,FlashSize=4M,PartitionScheme=min_spiffs" esp32-c3-ai/NanoVNA_AI_C3
```

---

## Kaynaktan Derleme ve Simülatör

### NanoVNA-H4 Firmware (`arm-none-eabi-gcc`)
```bash
make TARGET=F303 NO_SD=1 VERSION=DT-2.1-TR -j4
python3 tools/check_argf.py
```

### PC Simülatörü ve Otomatik Test Süiti (Türkçe Glif Denetimli)
```bash
gcc -O2 -DDT_SIM_CHECK_GLYPHS -I. -Ivna_modules \
    tools/sim/dt_sim.c vna_modules/dt_gfx.c vna_modules/dt_screens.c vna_modules/dt_fonts.c \
    -lm -o tools/sim/dt_sim
mkdir -p out
./tools/sim/dt_sim -s
```
> 23 test grubunun tamamı (`ALL PASSED: 0 failure(s)`), Türkçe glif bütünlüğü ve ekran taşma kontrolüyle doğrulanır.

### PC Kontrol & AI Stüdyo Çalıştırma
```bash
pip install pyserial pillow matplotlib
python tools/pc/nanovna_pc.py
```

---

## Güvenlik Uyarıları

> **⚠️ PORT 2 Giriş Sınırı — MAX 0 dBm (1 mW):**
> `Bant Tarayıcı P2` ve `Sinyal Kontrol P2` modlarında `PORT 2`'ye yalnızca küçük bir pasif alıcı anteni veya harici zayıflatıcı bağlayın. **Bir el telsizini veya vericiyi kesinlikle doğrudan `PORT 2`'ye bağlamayın!** NanoVNA-H4 girişinde koruyucu zayıflatıcı yoktur; yüksek RF gücü `SA612` mikserine kalıcı zarar verir. Verici sinyali izlemek için harici `40–60 dB` zayıflatıcı gereklidir.
>
> **ℹ️ Deneysel Alıcı Notu:** `PORT 2` tarayıcı modu ön-seçicisiz doğrudan dönüşüm mimarisiyle çalıştığından görüntü frekansları ve tek harmonik ürünleri görülebilir; seviye göstergesi (`~dBm` / S-metre) yaklaşıktır.
>
> **ℹ️ Sorumluluk Reddi:** Bu açık kaynaklı yazılım "olduğu gibi" (AS-IS) ve hiçbir garanti olmaksızın sunulur; cihaza yükleme ve RF bağlantıları kullanıcının kendi sorumluluğundadır.

---

## Sürüm Geçmişi ve Lisans

Tüm sürümlerin ayrıntılı değişiklik listesi için [**CHANGELOG-TR.md**](CHANGELOG-TR.md) dosyasına bakabilirsiniz.

- **Lisans:** [GNU General Public License v3.0 (GPL-3.0)](LICENSE)
- **Temel Projeler ve Teşekkürler:**
  - [HamRadioDude/NanoVNA-DipStick](https://github.com/HamRadioDude/NanoVNA-DipStick) — DipStick kullanıcı arayüzü ve ölçüm mimarisi
  - [DiSlord/NanoVNA-D](https://github.com/DiSlord/NanoVNA-D) — STM32F303 DSP ve donanım sürücüleri
  - [ttrftech/NanoVNA](https://github.com/ttrftech/NanoVNA) (edy555) — Orijinal NanoVNA projesi
  - [AlpineRadioWaves/EasySA](https://github.com/AlpineRadioWaves/EasySA) — `DT-2.1 PRO` Filtre Testi, CW Üreteç ve Bant Tarayıcı ekranlarına ilham kaynağı
  - [Atkinson Hyperlegible](https://brailleinstitute.org/freefont) — Yüksek okunabilirlikli yazı tipi
