# Sürüm Geçmişi — NanoVNA-H4 DipStick-TR

Bu dosya, [HamRadioDude/NanoVNA-DipStick](https://github.com/HamRadioDude/NanoVNA-DipStick) (`DT-1.17-test3`) temel alınarak geliştirilen Türkçe PRO sürümlerinin değişikliklerini özetler.

---

## `DT-2.1-TR PRO` (Güncel Sürüm)

### NanoVNA-H4 Firmware (`144,040 / 145,408 B` Flash · `32,496 / 32,768 B` RAM)
- **Filtre Testi Pro (Geliştirilmiş `S21 Filtre / Balun`):**
  - Otomatik filtre türü sınıflandırma (`BANT GEÇİREN`, `ALÇAK GEÇİREN`, `YÜKSEK GEÇİREN`, `ÇENTİK FİLTRE`).
  - Grafikte gölgeli `-3 dB` geçiş bandı, Insertion Loss (`Kayıp dB`), `-3 dB` alt/üst köşeler, `-40 dB` (veya `-20 dB`) durdurma bandı ve **Shape Factor (`Şek.F`)**.
- **RF Sinyal Üreteci (CW — `PORT 1`):**
  - `Si5351 / MS5351` ile `50 kHz – 900+ MHz` gerçek donanım CW kare dalga çıkışı (`si5351_set_output_mask`).
  - Güvenlik gereği her açılışta **`KAPALI`** başlar; `AÇ / KAPAT` tuşu, 4 sürücü gücü (`2 / 4 / 6 / 8 mA`), 5 adım (`1 kHz – 10 MHz`) ve tuş takımı ile frekans girişi.
  - Ekrandan çıkıldığında normal VNA taraması ve saat çıkışları otomatik geri yüklenir.
- **Deneysel `PORT 2` Bant Tarayıcı & Sinyal Kontrol:**
  - Gerçek **RX-only** donanım modu (`PORT 1` TX susturulur, `CH1` ham I/Q genliği `fetch_amplitude()` ile S21 kalibrasyonsuz okunur).
  - 9 hazır bant (`2m`, `PMR 446`, `ISM 433`, `70cm`, `LoRa 868`, `FM Radyo`, `Hava`, `CB 27`, `Serbest`), `MAX HOLD`, en güçlü 4 tepe kutucuğu + olası Türkçe servis adı.
  - Tek dokunuşla **`İNCELE`** → `Sinyal Kontrol P2` (`~dBm`, S-metre `S1..S9+xx`, frekans sapması, `HOLD` ve `[AI]` analizi).
- **Tema Temizliği & Optimizasyon:**
  - `Fosfor`, `Gece` ve `DT` temaları kaldırılarak 5 yüksek kontrastlı tema bırakıldı: `SİBER` (varsayılan), `GÜNDÜZ`, `KEHRİBAR`, `KOBALT`, `RENK DOSTU`.
  - `NO_SD=1` altında LTO + `-flto-partition=one` ve gereksiz `libm.a` çağrılarının kaldırılmasıyla `1,368 B` boş Flash alanı sağlandı.

### ESP32-C3 AI Köprüsü (`v2.1` — Web OTA)
- `Sinyal Kontrol P2` ekranından gelen `R:` (`@AI rx ...`) veri paketi ayrıştırıcısı ve Türkçe RF spektrum yorumu eklendi.
- Webhook JSON çıktısına `rx_scan` nesnesi ve LittleFS geçmişine `RX P2` kaydı eklendi.

---

## `DT-2.0-TR PRO`

### NanoVNA-H4 Firmware
- **Tam 4 Yönlü Ekran Desteği:** Dikey (`320×480`), Dikey Ters, Yatay (`480×320`) ve Yatay Ters; yatay modda 2 sütunlu menüler ve bölünmüş geniş grafik ekranları.
- **Yeni Gelişmiş RF Araçları:**
  - `S21 Filtre / Balun` (`THRU 0 dB` referansı + `-3 dB` genişlik + `AI` desteği)
  - `TDR Kablo Arıza Mesafesi` (ters FFT + VF uyumlu metre/feet hesabı + açık/kısa yansıma yönü)
  - `L-Ağı Empedans Eşleştirme` (`LP / HP` topoloji, `nH / pF`, `Q` faktörü ve canlı şema çizimi)
  - `LC & Kuvars Kristal Ölçer` (Bobin `L`, Kondansatör `C`, `ESR`, `Q`, `SRF`, Kristal `Fs / Fp / Q`)
  - `Serbest Frekans Aralığı` ve durum çubuğundan tek dokunuşla `HOLD` (ekran dondurma)
- **Tek Dokunuşlu `[AI]` Kısayolu:** Tüm analiz ekranlarından doğrudan ESP32-C3 AI yorumuna geçiş.

### ESP32-C3 AI Köprüsü (`v2.0 Pro`)
- `min_spiffs` bölümleme düzeni ile **kasa açmadan kablosuz Web OTA güncelleme** eklendi.
- `LittleFS` üzerinde son 15 ölçüm geçmişi ve Web panelinde görüntüleme/temizleme.
- `S:` (S21), `D:` (TDR), `M:` (L-Ağı) ve `L:` (LC/Kristal) paketleri için özel Türkçe RF yapay zekâ şablonları.

### Windows PC Canlı Kontrol & AI Stüdyo (`tools/pc/nanovna_pc.py`)
- Windows Per-Monitor HiDPI v2, `Oto / 1x..3x` zoom, `✦ Keskin` (Sharp-Bilinear) ölçekleyici, sürüklenebilir bölünmüş panel ve `⛶ Büyük Ekran (F11)`.
- **`📈 HD Vektör` Modu:** Full-HD / 4K canlı SWR + Return Loss + Smith Chart + senkronize crosshair.
- `.s1p` dosya kıyaslama, HTML/PDF ölçüm raporu ve tek dosyalık taşınabilir Windows `.exe` (`NanoVNA-H4-PC-Studyo.exe`).

---

## `DT-1.18-TR` & `DT-1.17-TR`

- **Gerçek Türkçe Yerelleştirme:** Tüm menüler, ölçüm ekranları, hata mesajları ve yardım metinleri Türkçeye çevrildi; `tools/dtfont.py` ile Atkinson Hyperlegible yazı tiplerine tüm Türkçe glifler (`Ç Ğ İ Ö Ş Ü ç ğ ı ö ş ü`) eklendi.
- **Kasa İçi ESP32-C3 AI Köprüsü (`v1.0`):** `P3` UART üzerinden RF-sessiz mimari, `192.168.4.1` Türkçe Web ayar paneli, Google Gemini (`2.5 / 3.8 / 4` serisi), OpenAI, Groq, OpenRouter, Ollama ve Webhook desteği.
- **Windows PC Canlı Kontrol:** İlk USB seri canlı ekran yansıtma, dokunmatik kontrol ve PC üzerinden AI yorumu.
- **Fabrika Kalibrasyon Koruması:** `DT-1.17-test3` tabanıyla `0x08023800` fabrika kalibrasyon alanı korundu.
