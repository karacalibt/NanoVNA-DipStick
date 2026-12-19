"""
NanoVNA-H4 DipStick-TR — PC Canlı Kontrol & AI Stüdyo

NanoVNA-H4'ü USB üzerinden (COM portu) bilgisayara bağlayarak:
  - Cihaz ekranını canlı 320x480 dikey (DipStick-TR) arayüz olarak gösterir
  - Fare tıklamalarını doğrudan gerçek NanoVNA dokunmatiğine (touch/release) iletir
  - Ekran görüntüsü (PNG) ve ham S11 tarama verisini (.s1p Touchstone / .csv) kaydeder
  - Canlı RF ölçümü + ekran görüntüsünü doğrudan PC'den Gemini 4 / 3.8, OpenAI,
    Groq, OpenRouter, Yerel Ollama veya Webhook ile Türkçe yorumlar.
"""

import base64
import html
import io
import json
import math
import os
import queue
import struct
import sys
import threading
import time
import urllib.error
import urllib.request
import webbrowser
import tkinter as tk
from tkinter import filedialog, messagebox, scrolledtext, ttk

import serial
import serial.tools.list_ports
from PIL import Image, ImageDraw, ImageFont, ImageTk

if getattr(sys, "frozen", False):
    HERE = os.path.dirname(os.path.abspath(sys.executable))
    RES_DIR = getattr(sys, "_MEIPASS", HERE)
else:
    HERE = os.path.dirname(os.path.abspath(__file__))
    RES_DIR = HERE
CFG_PATH = os.path.join(HERE, "nanovna_pc_config.json")

LCD_W = 480   # Landscape width returned by `capture`
LCD_H = 320   # Landscape height returned by `capture`
PORTRAIT_W = 320
PORTRAIT_H = 480

DEFAULT_PROMPT = (
    "Sen amatör telsiz ve RF anten mühendisliği uzmanısın. NanoVNA-H4'ten gelen canlı ölçüm "
    "verilerini ve (varsa) ekran görüntüsünü Türkçe olarak net, teknik ve pratik biçimde yorumla. "
    "SWR, Smith, R + jX, MHz, kHz, ohm, dB, VF gibi RF terimlerini koru. "
    "Yanıtını şu başlıklarla düzenle: #ÖZET, #EMPEDANS ANALİZİ, #AYAR ÖNERİLERİ."
)

DEFAULT_CFG = {
    "prov": "gemini",
    "model": "gemini-2.5-flash",
    "endpoint": "https://generativelanguage.googleapis.com/v1beta/models",
    "apikey": "",
    "send_image": True,
    "max_tok": 4096,
    "temp": 0.3,
    "prompt": DEFAULT_PROMPT,
    "zoom_mode": "Oto",   # "Oto", "1x", "1.5x", "2x", "2.5x", "3x"
    "sharp_scale": True,  # Sharp-Bilinear pixel-preserving upscale vs Lanczos
}

# Precomputed RGB565 (big-endian 2 bytes) -> 3-byte RGB lookup table for ultra-fast decoding
_RGB565_LUT = [
    bytes((
        ((v >> 11) & 31) * 255 // 31,
        ((v >> 5) & 63) * 255 // 63,
        (v & 31) * 255 // 31,
    ))
    for v in range(65536)
]


def decode_capture_rgb565(raw: bytes, alt_rot: bool = False, landscape: bool = False) -> Image.Image:
    """Decode 480x320 big-endian RGB565 capture buffer into upright Portrait or Landscape PIL Image."""
    lut = _RGB565_LUT
    # High byte first (ST7796S SPI readback order matches dt_gfx SWAP16)
    hi = raw[0::2]
    lo = raw[1::2]
    rgb = b"".join(lut[(h << 8) | l] for h, l in zip(hi, lo))
    im = Image.frombytes("RGB", (LCD_W, LCD_H), rgb)
    if landscape:
        return im.transpose(Image.Transpose.ROTATE_180) if alt_rot else im
    return im.transpose(Image.Transpose.ROTATE_90 if alt_rot else Image.Transpose.ROTATE_270)


def decode_strip_rgb565(raw: bytes, w: int, h: int) -> Image.Image:
    """Decode big-endian RGB565 strip (already upright portrait in DipStick refresh stream)."""
    lut = _RGB565_LUT
    hi = raw[0::2]
    lo = raw[1::2]
    rgb = b"".join(lut[(a << 8) | b] for a, b in zip(hi, lo))
    return Image.frombytes("RGB", (w, h), rgb)


def upscale_crisp(im: Image.Image, dw: int, dh: int, sharp: bool = True) -> Image.Image:
    """Pixel-preserving Sharp-Bilinear upscaler for crisp embedded LCD rendering at any zoom."""
    if dw == im.width and dh == im.height:
        return im
    if not sharp:
        return im.resize((dw, dh), Image.Resampling.LANCZOS)
    sc_x = dw / im.width
    sc_y = dh / im.height
    # Pure integer scale (1x, 2x, 3x, 4x): exact pixel-perfect NEAREST
    if abs(sc_x - round(sc_x)) < 0.02 and abs(sc_y - round(sc_y)) < 0.02 and sc_x >= 1.0:
        return im.resize((dw, dh), Image.Resampling.NEAREST)
    # Fractional upscale: integer NEAREST pre-scale + exact BOX area downscale (Sharp-Bilinear)
    # Preserves crisp 1px RF traces & bitmap font edges with uniform pixel widths and zero Lanczos ringing
    if sc_x > 1.0 or sc_y > 1.0:
        k = max(2, min(5, int(math.ceil(max(sc_x, sc_y)))))
        pre = im.resize((im.width * k, im.height * k), Image.Resampling.NEAREST)
        return pre.resize((dw, dh), Image.Resampling.BOX)
    return im.resize((dw, dh), Image.Resampling.LANCZOS)


class NanoVNASerial:
    """Thread-safe USB serial controller with real-time `refresh on` streaming and instant touch."""

    def __init__(self, on_frame=None, on_error=None):
        self.ser = None
        self.port = None
        self.lock = threading.Lock()
        self.on_frame = on_frame
        self.on_error = on_error
        self._stream_stop = threading.Event()
        self._stream_thread = None
        self._streaming = False
        self.is_landscape = False
        self.fb = Image.new("RGB", (PORTRAIT_W, PORTRAIT_H), (0, 0, 0))
        self._last_tap_t = 0.0

    @staticmethod
    def list_ports():
        out = []
        for p in serial.tools.list_ports.comports():
            hwid = (p.hwid or "").upper()
            is_vna = ("0483" in hwid and "5740" in hwid)
            label = f"{p.device} — {'★ NanoVNA-H4' if is_vna else (p.description or 'Seri Port')}"
            out.append((p.device, label, is_vna))
        out.sort(key=lambda x: (not x[2], x[0]))
        return out

    def connect(self, port: str):
        self.disconnect()
        with self.lock:
            self.ser = serial.Serial(port, 115200, timeout=0.05, write_timeout=1.5)
            self.ser.dtr = True
            self.ser.rts = True
            self.port = port
            time.sleep(0.12)
            self.ser.reset_input_buffer()
            self.ser.write(b"refresh off\r")
            self._read_until_prompt(timeout=0.8)

    def disconnect(self):
        self.stop_stream()
        with self.lock:
            self._close_nolock()

    def _close_nolock(self):
        if self.ser is not None:
            try:
                self.ser.write(b"refresh off\r")
                time.sleep(0.05)
                self.ser.close()
            except Exception:
                pass
        self.ser = None
        self.port = None

    @property
    def connected(self) -> bool:
        return self.ser is not None and self.ser.is_open

    def _read_until_prompt(self, timeout: float = 2.0) -> bytes:
        buf = bytearray()
        t0 = time.monotonic()
        while time.monotonic() - t0 < timeout:
            n = self.ser.in_waiting
            chunk = self.ser.read(n if n > 0 else 1)
            if chunk:
                buf.extend(chunk)
                if b"ch> " in buf:
                    break
        return bytes(buf)

    def start_stream(self):
        if not self.connected or self._streaming:
            return
        with self.lock:
            self.ser.reset_input_buffer()
            self.ser.write(b"refresh on\r")
            self.ser.flush()
        self._streaming = True
        self._stream_stop.clear()
        self._stream_thread = threading.Thread(target=self._stream_worker, daemon=True)
        self._stream_thread.start()

    def stop_stream(self):
        if not self._streaming:
            return
        self._stream_stop.set()
        if self._stream_thread is not None:
            self._stream_thread.join(timeout=1.0)
            self._stream_thread = None
        self._streaming = False
        with self.lock:
            if self.connected:
                try:
                    self.ser.write(b"refresh off\r")
                    self.ser.flush()
                    # Drain any in-flight bulk packets cleanly
                    t0 = time.monotonic()
                    while time.monotonic() - t0 < 0.35:
                        n = self.ser.in_waiting
                        if n:
                            self.ser.read(n)
                            t0 = time.monotonic()
                        else:
                            time.sleep(0.02)
                except Exception:
                    pass

    def _stream_worker(self):
        buf = bytearray()
        dirty = False
        last_push = 0.0
        while not self._stream_stop.is_set() and self.connected:
            try:
                n = self.ser.in_waiting
                chunk = self.ser.read(min(32768, n) if n > 0 else 1)
            except Exception as e:
                if self.on_error and not self._stream_stop.is_set():
                    self.on_error(str(e))
                break
            if chunk:
                buf.extend(chunk)
                while True:
                    ib = buf.find(b"bulk\r\n")
                    ifl = buf.find(b"fill\r\n")
                    if ib < 0 and ifl < 0:
                        if len(buf) > 32:
                            del buf[:-8]
                        break
                    is_bulk = (ib >= 0 and (ifl < 0 or ib < ifl))
                    idx = ib if is_bulk else ifl
                    if idx > 0:
                        del buf[:idx]
                    if len(buf) < 14:
                        break
                    x, y, w, h = struct.unpack_from("<hhhh", buf, 6)
                    if is_bulk:
                        if w <= 0 or h <= 0 or w > 480 or h > 480 or w * h > 65536:
                            del buf[:6]
                            continue
                        psz = w * h * 2
                        if len(buf) < 14 + psz:
                            break
                        if w == LCD_W and not self.is_landscape:
                            self.is_landscape = True
                            self.fb = Image.new("RGB", (LCD_W, LCD_H), (0, 0, 0))
                        elif w == PORTRAIT_W and self.is_landscape:
                            self.is_landscape = False
                            self.fb = Image.new("RGB", (PORTRAIT_W, PORTRAIT_H), (0, 0, 0))
                        fw, fh = self.fb.size
                        if 0 <= x and 0 <= y and x + w <= fw and y + h <= fh:
                            strip = decode_strip_rgb565(bytes(buf[14:14 + psz]), w, h)
                            self.fb.paste(strip, (x, y))
                            dirty = True
                            if y + h >= fh:
                                ms = int((time.monotonic() - self._last_tap_t) * 1000) if self._last_tap_t else 0
                                self._last_tap_t = 0.0
                                if self.on_frame:
                                    self.on_frame(self.fb.copy(), ms)
                                dirty = False
                                last_push = time.monotonic()
                        del buf[:14 + psz]
                    else:
                        if len(buf) < 16:
                            break
                        del buf[:16]
            now = time.monotonic()
            if dirty and (now - last_push) >= 0.06:
                if self.on_frame:
                    self.on_frame(self.fb.copy(), 0)
                dirty = False
                last_push = now

    def command(self, cmd: str, timeout: float = 2.5) -> str:
        was_streaming = self._streaming
        if was_streaming:
            self.stop_stream()
        try:
            with self.lock:
                if not self.connected:
                    raise RuntimeError("Cihaz bağlı değil.")
                self.ser.reset_input_buffer()
                self.ser.write((cmd + "\r").encode("ascii"))
                raw = self._read_until_prompt(timeout=timeout)
                txt = raw.decode("utf-8", errors="replace")
                lines = [ln.rstrip("\r") for ln in txt.split("\n")]
                if lines and lines[0].strip() == cmd.strip():
                    lines = lines[1:]
                if lines and "ch>" in lines[-1]:
                    lines[-1] = lines[-1].replace("ch> ", "").replace("ch>", "")
                    if not lines[-1].strip():
                        lines = lines[:-1]
                return "\n".join(lines).strip()
        finally:
            if was_streaming and self.connected:
                self.start_stream()

    def capture(self, alt_rot: bool = False, landscape: bool = None) -> Image.Image:
        if landscape is None:
            landscape = self.is_landscape
        was_streaming = self._streaming
        if was_streaming:
            self.stop_stream()
        try:
            with self.lock:
                if not self.connected:
                    raise RuntimeError("Cihaz bağlı değil.")
                self.ser.reset_input_buffer()
                self.ser.write(b"capture\r")
                t0 = time.monotonic()
                while time.monotonic() - t0 < 2.0:
                    b = self.ser.read(1)
                    if not b or b == b"\n":
                        break
                need = LCD_W * LCD_H * 2
                raw = bytearray()
                while len(raw) < need and time.monotonic() - t0 < 6.0:
                    n = self.ser.in_waiting
                    chunk = self.ser.read(min(16384, need - len(raw)) if n == 0 else min(n, need - len(raw)))
                    if not chunk:
                        continue
                    raw.extend(chunk)
                time.sleep(0.02)
                if self.ser.in_waiting:
                    self.ser.read(self.ser.in_waiting)
                if len(raw) != need:
                    raise RuntimeError(f"Ekran verisi eksik alındı ({len(raw)}/{need} bayt).")
                im = decode_capture_rgb565(bytes(raw), alt_rot=alt_rot, landscape=landscape)
                self.is_landscape = landscape
                self.fb = im.copy()
                return im
        finally:
            if was_streaming and self.connected:
                self.start_stream()

    def tap_screen_fast(self, px: int, py: int, alt_rot: bool = False, landscape: bool = None):
        """Send touch + release back-to-back in ONE burst (supports both Portrait & Landscape!)."""
        if landscape is None:
            landscape = self.is_landscape
        if landscape:
            px = max(0, min(LCD_W - 1, int(px)))
            py = max(0, min(LCD_H - 1, int(py)))
            lx, ly = (LCD_W - 1 - px, LCD_H - 1 - py) if alt_rot else (px, py)
        else:
            px = max(0, min(PORTRAIT_W - 1, int(px)))
            py = max(0, min(PORTRAIT_H - 1, int(py)))
            lx, ly = (LCD_W - 1 - py, px) if alt_rot else (py, LCD_H - 1 - px)
        if not self.connected:
            raise RuntimeError("Cihaz bağlı değil.")
        self._last_tap_t = time.monotonic()
        payload = f"touch {lx} {ly}\rrelease\r".encode("ascii")
        self.ser.write(payload)
        self.ser.flush()

    def fetch_sweep(self):
        """Read current frequencies (Hz) and S11 complex reflection coefficients (re, im)."""
        was_streaming = self._streaming
        if was_streaming:
            self.stop_stream()
        try:
            ftxt = self.command("frequencies", timeout=3.0)
            dtxt = self.command("data 0", timeout=3.0)
        finally:
            if was_streaming and self.connected:
                self.start_stream()
        freqs = [int(ln.strip()) for ln in ftxt.splitlines() if ln.strip().isdigit()]
        s11 = []
        for ln in dtxt.splitlines():
            parts = ln.strip().split()
            if len(parts) >= 2:
                try:
                    s11.append((float(parts[0]), float(parts[1])))
                except ValueError:
                    pass
        n = min(len(freqs), len(s11))
        return freqs[:n], s11[:n]


def analyze_s11(freqs, s11, z0: float = 50.0):
    """Compute human-readable RF summary + curve table from live NanoVNA S11 sweep."""
    if not freqs or not s11:
        return None
    rows = []
    best_idx = 0
    best_swr = 999.0
    for i, (f, (re, im)) in enumerate(zip(freqs, s11)):
        mag = math.hypot(re, im)
        swr = 99.9 if mag >= 0.99 else (1.0 + mag) / (1.0 - mag)
        rl_db = -20.0 * math.log10(max(mag, 1e-6))
        dr, di = 1.0 - re, -im
        denom = dr * dr + di * di
        if denom > 1e-9:
            r = z0 * (1.0 - re * re - im * im) / denom
            x = z0 * (2.0 * im) / denom
        else:
            r, x = 9999.0, 0.0
        rows.append((f, re, im, swr, r, x, rl_db))
        if swr < best_swr:
            best_swr = swr
            best_idx = i

    # 2:1 SWR bandwidth around best_idx
    bw_lo = bw_hi = None
    if best_swr <= 2.0:
        lo = best_idx
        while lo > 0 and rows[lo - 1][3] <= 2.0:
            lo -= 1
        hi = best_idx
        while hi + 1 < len(rows) and rows[hi + 1][3] <= 2.0:
            hi += 1
        bw_lo, bw_hi = rows[lo][0], rows[hi][0]

    b = rows[best_idx]
    mid = rows[len(rows) // 2]
    # Downsample to 25 curve points
    pts = []
    m = len(rows)
    for k in range(25):
        idx = int(k * (m - 1) / 24) if m > 1 else 0
        pts.append(round(rows[idx][3], 2))

    return {
        "points": m,
        "f0_mhz": freqs[0] / 1e6,
        "f1_mhz": freqs[-1] / 1e6,
        "best_f_mhz": b[0] / 1e6,
        "best_swr": b[3],
        "best_r": b[4],
        "best_x": b[5],
        "best_rl_db": b[6],
        "mid_f_mhz": mid[0] / 1e6,
        "mid_swr": mid[3],
        "mid_r": mid[4],
        "mid_x": mid[5],
        "bw_khz": (bw_hi - bw_lo) / 1e3 if bw_lo is not None else 0.0,
        "curve_swr": pts,
        "rows": rows,
    }


def http_json(url: str, method: str = "GET", body=None, headers=None, timeout: int = 35):
    hdrs = {"Accept": "application/json", "User-Agent": "NanoVNA-H4-PC-Studio/1.0"}
    if headers:
        hdrs.update(headers)
    data = None
    if body is not None:
        data = json.dumps(body, ensure_ascii=False).encode("utf-8")
        hdrs["Content-Type"] = "application/json; charset=utf-8"
    req = urllib.request.Request(url, data=data, headers=hdrs, method=method)
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            return resp.status, resp.read().decode("utf-8", errors="replace")
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode("utf-8", errors="replace")


def fetch_provider_models(cfg: dict):
    prov = cfg["prov"]
    key = (cfg.get("apikey") or "").strip()
    ep = (cfg.get("endpoint") or "").strip()
    if prov == "gemini":
        if not key:
            raise RuntimeError("Önce Gemini API anahtarını girin.")
        code, txt = http_json(
            "https://generativelanguage.googleapis.com/v1beta/models?pageSize=100",
            headers={"x-goog-api-key": key},
            timeout=15,
        )
        if code < 200 or code >= 300:
            raise RuntimeError(f"Gemini HTTP {code}: {txt[:160]}")
        data = json.loads(txt)
        out = []
        for m in data.get("models", []):
            if "generateContent" not in (m.get("supportedGenerationMethods") or []):
                continue
            name = (m.get("name") or "").removeprefix("models/")
            if name.startswith("gemini-") and not any(k in name for k in ("tts", "live", "embedding")):
                out.append(name)
        return out
    if prov == "ollama":
        base = ep.split("/api/")[0] if "/api/" in ep else (ep or "http://127.0.0.1:11434")
        code, txt = http_json(base.rstrip("/") + "/api/tags", timeout=10)
        if code < 200 or code >= 300:
            raise RuntimeError(f"Ollama HTTP {code}: {txt[:140]}")
        return [m["name"] for m in json.loads(txt).get("models", []) if m.get("name")]
    if prov == "openai":
        url = ep.replace("/chat/completions", "/models") if "/chat/completions" in ep else "https://api.openai.com/v1/models"
        hdrs = {"Authorization": f"Bearer {key}"} if key else {}
        code, txt = http_json(url, headers=hdrs, timeout=15)
        if code < 200 or code >= 300:
            raise RuntimeError(f"API HTTP {code}: {txt[:140]}")
        return [m["id"] for m in json.loads(txt).get("data", []) if m.get("id")][:60]
    raise RuntimeError("Webhook modunda model adı isteğe bağlı etikettir.")


def query_ai_pc(cfg: dict, summary: dict, screen_img: Image.Image = None) -> str:
    prov = cfg["prov"]
    model = (cfg.get("model") or "gemini-3.8-flash").strip()
    ep = (cfg.get("endpoint") or "").strip()
    key = (cfg.get("apikey") or "").strip()
    sys_prompt = (cfg.get("prompt") or DEFAULT_PROMPT).strip()
    max_tok = int(cfg.get("max_tok") or 4096)
    if prov == "gemini" and max_tok < 4096:
        max_tok = 4096
    temp = float(cfg.get("temp") if cfg.get("temp") is not None else 0.3)

    user_txt = (
        f"NanoVNA-H4 Canlı RF Ölçümü ({summary['points']} nokta):\n"
        f"- Tarama aralığı: {summary['f0_mhz']:.4f} – {summary['f1_mhz']:.4f} MHz\n"
        f"- En iyi SWR (rezonans/dip): {summary['best_swr']:.2f} @ {summary['best_f_mhz']:.4f} MHz "
        f"(R={summary['best_r']:.1f} ohm, X={summary['best_x']:+.1f} ohm, RL={summary['best_rl_db']:.1f} dB)\n"
        f"- Orta frekans ({summary['mid_f_mhz']:.4f} MHz): SWR={summary['mid_swr']:.2f}, "
        f"R={summary['mid_r']:.1f} ohm, X={summary['mid_x']:+.1f} ohm\n"
        f"- 2:1 SWR bant genişliği: {summary['bw_khz']:.1f} kHz\n"
        f"- Tarama boyunca 25 noktalı SWR eğrisi: {', '.join(f'{v:.2f}' for v in summary['curve_swr'])}\n"
        "Bu ölçüme göre anten/kablo durumunu, empedans uyumunu ve pratik ayar önerilerini açıkla."
    )

    img_b64 = None
    if cfg.get("send_image") and screen_img is not None:
        buf = io.BytesIO()
        screen_img.save(buf, format="PNG")
        img_b64 = base64.b64encode(buf.getvalue()).decode("ascii")

    if prov == "gemini":
        if not key:
            raise RuntimeError("Gemini API anahtarı boş.")
        base = ep or "https://generativelanguage.googleapis.com/v1beta/models"
        url = base if ":generateContent" in base else f"{base.rstrip('/')}/{model}:generateContent"
        parts = [{"text": user_txt}]
        if img_b64:
            parts.append({"inline_data": {"mime_type": "image/png", "data": img_b64}})
        payload = {
            "system_instruction": {"parts": [{"text": sys_prompt}]},
            "contents": [{"role": "user", "parts": parts}],
            "generationConfig": {"maxOutputTokens": max_tok, "temperature": temp},
        }
        code, txt = http_json(url, "POST", payload, headers={"x-goog-api-key": key}, timeout=45)
        if code < 200 or code >= 300:
            raise RuntimeError(f"Gemini HTTP {code}: {txt[:220]}")
        data = json.loads(txt)
        cands = data.get("candidates") or []
        parts_out = ((cands[0].get("content") or {}).get("parts") or []) if cands else []
        out = []
        for p in parts_out:
            if p.get("thought"):
                continue
            if "text" in p:
                out.append(p["text"])
        if not out:
            fr = cands[0].get("finishReason", "?") if cands else "NO_CANDIDATES"
            raise RuntimeError(f"Gemini boş yanıt döndürdü (finishReason={fr}). Daha hızlı bir model seçin veya token limitini artırın.")
        return "\n".join(out).strip()

    if prov == "openai":
        url = ep or "https://api.openai.com/v1/chat/completions"
        hdrs = {"Authorization": f"Bearer {key}"} if key else {}
        if img_b64:
            user_content = [
                {"type": "text", "text": user_txt},
                {"type": "image_url", "image_url": {"url": f"data:image/png;base64,{img_b64}"}},
            ]
        else:
            user_content = user_txt
        payload = {
            "model": model,
            "max_tokens": max_tok,
            "temperature": temp,
            "messages": [
                {"role": "system", "content": sys_prompt},
                {"role": "user", "content": user_content},
            ],
        }
        code, txt = http_json(url, "POST", payload, headers=hdrs, timeout=45)
        if code < 200 or code >= 300:
            raise RuntimeError(f"API HTTP {code}: {txt[:220]}")
        return json.loads(txt)["choices"][0]["message"]["content"].strip()

    if prov == "ollama":
        url = ep or "http://127.0.0.1:11434/api/chat"
        msg = {"role": "user", "content": user_txt}
        if img_b64:
            msg["images"] = [img_b64]
        payload = {
            "model": model,
            "stream": False,
            "options": {"num_predict": max_tok, "temperature": temp},
            "messages": [{"role": "system", "content": sys_prompt}, msg],
        }
        code, txt = http_json(url, "POST", payload, timeout=60)
        if code < 200 or code >= 300:
            raise RuntimeError(f"Ollama HTTP {code}: {txt[:200]}")
        d = json.loads(txt)
        return (d.get("message", {}).get("content") or d.get("response") or "").strip()

    # Webhook
    if not ep:
        raise RuntimeError("Webhook URL boş.")
    hdrs = {"Authorization": f"Bearer {key}"} if key else {}
    payload = {
        "device": "NanoVNA-H4-PC-Studio",
        "profile": model,
        "system_prompt": sys_prompt,
        "summary": user_txt,
        "measurement": {k: v for k, v in summary.items() if k != "rows"},
        "screenshot_png_b64": img_b64,
    }
    code, txt = http_json(ep, "POST", payload, headers=hdrs, timeout=45)
    if code < 200 or code >= 300:
        raise RuntimeError(f"Webhook HTTP {code}: {txt[:200]}")
    try:
        d = json.loads(txt)
        for k in ("reply", "text", "analysis", "output", "message"):
            if d.get(k):
                return str(d[k]).strip()
    except Exception:
        pass
    return txt.strip()


def load_s1p_file(path: str):
    """Parse Touchstone v1.1 .s1p file (HZ/KHZ/MHZ/GHZ, RI/MA/DB, R Z0) -> (freqs_hz, s11, z0)."""
    mult = 1.0
    fmt = "RI"
    z0 = 50.0
    freqs, s11 = [], []
    with open(path, encoding="utf-8", errors="replace") as f:
        for raw in f:
            line = raw.split("!", 1)[0].strip()
            if not line:
                continue
            if line.startswith("#"):
                toks = line[1:].upper().split()
                for i, t in enumerate(toks):
                    if t == "HZ": mult = 1.0
                    elif t == "KHZ": mult = 1e3
                    elif t == "MHZ": mult = 1e6
                    elif t == "GHZ": mult = 1e9
                    elif t in ("RI", "MA", "DB"): fmt = t
                    elif t == "R" and i + 1 < len(toks):
                        try: z0 = float(toks[i + 1])
                        except ValueError: pass
                continue
            parts = line.split()
            if len(parts) < 3:
                continue
            try:
                fq = int(round(float(parts[0]) * mult))
                v1, v2 = float(parts[1]), float(parts[2])
            except ValueError:
                continue
            if fmt == "RI":
                re, im = v1, v2
            elif fmt == "MA":
                rad = math.radians(v2)
                re, im = v1 * math.cos(rad), v1 * math.sin(rad)
            else:  # DB
                mag = 10.0 ** (v1 / 20.0)
                rad = math.radians(v2)
                re, im = mag * math.cos(rad), mag * math.sin(rad)
            freqs.append(fq)
            s11.append((re, im))
    return freqs, s11, z0


def _svg_line_chart(rows, val_fn, y_min, y_max, stroke, y_label, guide=None, title=""):
    W, H = 680, 210
    pl, pr, pt, pb = 48, 16, 24, 30
    pw, ph = W - pl - pr, H - pt - pb
    n = len(rows)
    if n < 2:
        return ""
    f0, f1 = rows[0][0] / 1e6, rows[-1][0] / 1e6
    def yof(v):
        v = max(y_min, min(y_max, v))
        return pt + ph - ((v - y_min) / (y_max - y_min)) * ph
    pts = " ".join(
        f"{pl + (i / (n - 1)) * pw:.1f},{yof(val_fn(r)):.1f}"
        for i, r in enumerate(rows)
    )
    guide_svg = ""
    if guide is not None and y_min <= guide <= y_max:
        gy = yof(guide)
        guide_svg = (
            f'<line x1="{pl}" y1="{gy:.1f}" x2="{W-pr}" y2="{gy:.1f}" '
            f'stroke="#16a34a" stroke-dasharray="5,4" stroke-width="1.3"/>'
            f'<text x="6" y="{gy+4:.1f}" fill="#16a34a" font-size="11" font-weight="700">{guide:g}</text>'
        )
    return (
        f'<svg viewBox="0 0 {W} {H}" class="chart">'
        f'<text x="{pl}" y="15" fill="#64748b" font-size="12" font-weight="700">{html.escape(title)}</text>'
        f'<rect x="{pl}" y="{pt}" width="{pw}" height="{ph}" fill="#0f172a08" stroke="#cbd5e1"/>'
        f'{guide_svg}'
        f'<polyline fill="none" stroke="{stroke}" stroke-width="2.4" points="{pts}"/>'
        f'<text x="6" y="{pt+8}" fill="#64748b" font-size="11">{y_max:g} {y_label}</text>'
        f'<text x="6" y="{pt+ph}" fill="#64748b" font-size="11">{y_min:g}</text>'
        f'<text x="{pl}" y="{H-8}" fill="#64748b" font-size="11">{f0:.3f} MHz</text>'
        f'<text x="{pl+pw/2:.1f}" y="{H-8}" text-anchor="middle" fill="#64748b" font-size="11">Frekans (MHz)</text>'
        f'<text x="{W-pr}" y="{H-8}" text-anchor="end" fill="#64748b" font-size="11">{f1:.3f} MHz</text>'
        f'</svg>'
    )


def generate_html_report(summary: dict, screen_img: Image.Image = None, ai_text: str = "", title: str = "NanoVNA-H4 RF Ölçüm Raporu") -> str:
    """Build self-contained publication-grade HTML/PDF RF antenna test report."""
    ts = time.strftime("%d.%m.%Y %H:%M:%S")
    img_html = ""
    if screen_img is not None:
        buf = io.BytesIO()
        screen_img.save(buf, format="PNG")
        b64 = base64.b64encode(buf.getvalue()).decode("ascii")
        img_html = f'<div class="shot"><img src="data:image/png;base64,{b64}" alt="NanoVNA-H4 Ekran"></div>'
    swr_svg = _svg_line_chart(summary["rows"], lambda r: r[3], 1.0, 4.0, "#0284c7", "", guide=2.0, title="SWR Eğrisi (1.0 – 4.0)")
    rl_svg = _svg_line_chart(summary["rows"], lambda r: r[6], 0.0, 40.0, "#d97706", "dB", guide=10.0, title="Geri Dönüş Kaybı — Return Loss (dB)")
    ai_blocks = []
    for ln in (ai_text or "Henüz AI analizi çalıştırılmadı.").splitlines():
        s = ln.strip()
        if not s:
            continue
        if s.startswith("#"):
            ai_blocks.append(f"<h4>{html.escape(s.lstrip('# '))}</h4>")
        else:
            ai_blocks.append(f"<p>{html.escape(s)}</p>")
    ai_html = "\n".join(ai_blocks)
    # Sample 11 evenly spaced points for quick impedance table
    rows = summary["rows"]
    step = max(1, (len(rows) - 1) // 10)
    tbl_rows = []
    for idx in range(0, len(rows), step):
        fq, re, im, swr, rv, xv, rl = rows[idx]
        tbl_rows.append(
            f"<tr><td>{fq/1e6:.4f}</td><td>{swr:.2f}</td><td>{rl:.1f} dB</td>"
            f"<td>{rv:.1f} {'+' if xv>=0 else '-'} j{abs(xv):.1f} Ω</td></tr>"
        )
    return f"""<!DOCTYPE html>
<html lang="tr"><head><meta charset="UTF-8"><title>{html.escape(title)}</title>
<style>
body{{font-family:Segoe UI,system-ui,sans-serif;background:#f8fafc;color:#0f172a;margin:0;padding:24px}}
.wrap{{max-width:960px;margin:0 auto;background:#fff;border:1px solid #e2e8f0;border-radius:12px;padding:26px;box-shadow:0 4px 20px #0f172a0d}}
.top{{display:flex;justify-content:space-between;align-items:center;border-bottom:3px solid #0284c7;padding-bottom:14px;margin-bottom:18px}}
.badge{{background:#ffd000;color:#000;font-weight:800;padding:4px 10px;border-radius:5px;margin-right:10px}}
h1{{margin:0;font-size:20px}} .meta{{font-size:12px;color:#64748b}}
.pbtn{{background:#0284c7;color:#fff;border:none;border-radius:6px;padding:9px 16px;font-weight:700;cursor:pointer}}
.kpis{{display:grid;grid-template-columns:repeat(auto-fit,minmax(140px,1fr));gap:10px;margin-bottom:18px}}
.kpi{{background:#f1f5f9;border-radius:8px;padding:10px 12px;border-left:4px solid #0284c7}}
.kpi .k{{font-size:11px;color:#64748b;text-transform:uppercase}} .kpi .v{{font-size:18px;font-weight:800;margin-top:3px}}
.kpi.good{{border-left-color:#16a34a}} .kpi.warn{{border-left-color:#ea580c}}
.flex{{display:flex;gap:18px;align-items:flex-start;flex-wrap:wrap;margin-bottom:16px}}
.charts{{flex:1;min-width:340px}} .shot img{{max-width:300px;border-radius:8px;border:2px solid #0f172a}}
svg.chart{{width:100%;height:auto;margin-bottom:12px;background:#fff;border-radius:8px}}
h2{{font-size:15px;color:#0284c7;border-bottom:1px solid #e2e8f0;padding-bottom:6px;margin:18px 0 10px}}
.ai{{background:#f8fafc;border:1px solid #e2e8f0;border-radius:8px;padding:14px;line-height:1.55}}
.ai h4{{margin:10px 0 4px;color:#0f172a}} .ai h4:first-child{{margin-top:0}} .ai p{{margin:0 0 8px}}
table{{width:100%;border-collapse:collapse;font-size:13px}} th,td{{border-bottom:1px solid #e2e8f0;padding:6px 8px;text-align:right}}
th:first-child,td:first-child{{text-align:left}} th{{background:#f1f5f9;color:#334155}}
@media print{{body{{background:#fff;padding:0}} .wrap{{border:none;box-shadow:none;padding:0}} .pbtn{{display:none}}}}
</style></head><body><div class="wrap">
<div class="top"><div><h1><span class="badge">DT-2.0 PRO</span>{html.escape(title)}</h1>
<div class="meta">Tarih: {ts} &middot; Tarama: {summary['f0_mhz']:.4f} – {summary['f1_mhz']:.4f} MHz ({summary['points']} nokta)</div></div>
<button class="pbtn" onclick="window.print()">🖨️ Yazdır / PDF Kaydet</button></div>
<div class="kpis">
  <div class="kpi {'good' if summary['best_swr']<=1.5 else 'warn' if summary['best_swr']>2 else ''}"><div class="k">En İyi SWR</div><div class="v">{summary['best_swr']:.2f}</div></div>
  <div class="kpi"><div class="k">Rezonans (Dip)</div><div class="v">{summary['best_f_mhz']:.4f} MHz</div></div>
  <div class="kpi"><div class="k">Empedans (Dip)</div><div class="v">{summary['best_r']:.1f} {'+' if summary['best_x']>=0 else '-'} j{abs(summary['best_x']):.1f} Ω</div></div>
  <div class="kpi"><div class="k">Geri Dönüş Kaybı</div><div class="v">{summary['best_rl_db']:.1f} dB</div></div>
  <div class="kpi"><div class="k">2:1 Genişlik</div><div class="v">{summary['bw_khz']:.1f} kHz</div></div>
</div>
<div class="flex"><div class="charts">{swr_svg}{rl_svg}</div>{img_html}</div>
<h2>Yapay Zeka RF Değerlendirmesi</h2><div class="ai">{ai_html}</div>
<h2>Örnekleme Empedans Tablosu</h2>
<table><thead><tr><th>Frekans (MHz)</th><th>SWR</th><th>Return Loss</th><th>Empedans (R + jX)</th></tr></thead>
<tbody>{''.join(tbl_rows)}</tbody></table>
</div></body></html>"""


class CompareS1PWindow:
    """Multi-.s1p + live sweep overlay comparison window (SWR & Return Loss)."""
    COLORS = ["#ffd000", "#00e0ff", "#2ee07f", "#ff7a45", "#c084fc", "#fb7185"]

    def __init__(self, parent, fetch_live_cb=None):
        self.win = tk.Toplevel(parent)
        self.win.title("Çoklu .s1p Kıyaslama & Overlay — NanoVNA-H4 PC Stüdyo")
        self.win.configure(bg="#15181e")
        self.fetch_live_cb = fetch_live_cb
        self.traces = []   # list of (name, summary_dict)
        self.mode_rl = False

        bar = tk.Frame(self.win, bg="#1e222b", padx=10, pady=8)
        bar.pack(fill="x")
        bs = dict(bg="#2d3340", fg="#e8ecf2", relief="flat", font=("Segoe UI", 9, "bold"), padx=10, pady=5, cursor="hand2")
        tk.Button(bar, text="+ .s1p Dosyası Ekle", command=self._add_files, bg="#ffd000", fg="#000",
                  relief="flat", font=("Segoe UI", 9, "bold"), padx=10, pady=5, cursor="hand2").pack(side="left", padx=(0, 6))
        tk.Button(bar, text="📡 Canlı Ölçümü Ekle", command=self._add_live, **bs).pack(side="left", padx=(0, 6))
        self.mode_btn = tk.Button(bar, text="Mod: SWR (1–5)", command=self._toggle_mode, **bs)
        self.mode_btn.pack(side="left", padx=(0, 6))
        tk.Button(bar, text="Temizle", command=self._clear, bg="#4a2024", fg="#ffd0d4",
                  relief="flat", font=("Segoe UI", 9, "bold"), padx=10, pady=5, cursor="hand2").pack(side="right")

        self.cv = tk.Canvas(self.win, width=820, height=340, bg="#0d1016", highlightthickness=1, highlightbackground="#2d3340")
        self.cv.pack(padx=12, pady=10)
        self.tbl = scrolledtext.ScrolledText(self.win, height=8, width=98, bg="#10131a", fg="#e8ecf2",
                                             relief="flat", font=("Consolas", 9), padx=8, pady=6)
        self.tbl.pack(fill="x", padx=12, pady=(0, 12))
        self._redraw()

    def add_trace(self, name: str, summary: dict):
        self.traces = [(n, s) for n, s in self.traces if n != name]
        self.traces.append((name, summary))
        self._redraw()

    def _add_live(self):
        if not self.fetch_live_cb:
            return
        try:
            summary = self.fetch_live_cb()
            if summary:
                self.add_trace("Canlı Ölçüm", summary)
        except Exception as e:
            messagebox.showerror("Canlı Tarama Hatası", str(e), parent=self.win)

    def _add_files(self):
        paths = filedialog.askopenfilenames(
            parent=self.win,
            title=".s1p Dosyalarını Seçin",
            filetypes=[("Touchstone S1P", "*.s1p"), ("Tüm Dosyalar", "*.*")],
        )
        for p in paths:
            try:
                freqs, s11, z0 = load_s1p_file(p)
                sm = analyze_s11(freqs, s11, z0=z0)
                if sm:
                    self.add_trace(os.path.basename(p), sm)
            except Exception as e:
                messagebox.showerror("Dosya Hatası", f"{os.path.basename(p)}:\n{e}", parent=self.win)

    def _toggle_mode(self):
        self.mode_rl = not self.mode_rl
        self.mode_btn.configure(text="Mod: Return Loss (dB)" if self.mode_rl else "Mod: SWR (1–5)")
        self._redraw()

    def _clear(self):
        self.traces.clear()
        self._redraw()

    def _redraw(self):
        cv = self.cv
        cv.delete("all")
        W, H = 820, 340
        pl, pr, pt, pb = 54, 20, 28, 36
        pw, ph = W - pl - pr, H - pt - pb
        cv.create_rectangle(pl, pt, pl + pw, pt + ph, outline="#3a4254")
        if not self.traces:
            cv.create_text(W // 2, H // 2, text="Kıyaslamak için '+ .s1p Dosyası Ekle' veya 'Canlı Ölçümü Ekle' tuşuna basın.",
                           fill="#949eae", font=("Segoe UI", 10))
            self.tbl.configure(state="normal")
            self.tbl.delete("1.0", "end")
            self.tbl.insert("end", "Henüz eğri eklenmedi.")
            self.tbl.configure(state="disabled")
            return
        f0 = min(s["f0_mhz"] for _, s in self.traces)
        f1 = max(s["f1_mhz"] for _, s in self.traces)
        if f1 <= f0:
            f1 = f0 + 1.0
        y_lo, y_hi = (0.0, 40.0) if self.mode_rl else (1.0, 5.0)
        def xof(fmhz): return pl + (fmhz - f0) / (f1 - f0) * pw
        def yof(v):
            v = max(y_lo, min(y_hi, v))
            return pt + ph - (v - y_lo) / (y_hi - y_lo) * ph
        # Grid + 2:1 / 10 dB line
        ticks = [0, 10, 20, 30, 40] if self.mode_rl else [1, 1.5, 2, 3, 4, 5]
        for tv in ticks:
            y = yof(tv)
            is_ref = (tv == 10 and self.mode_rl) or (tv == 2 and not self.mode_rl)
            cv.create_line(pl, y, pl + pw, y, fill="#2ee07f" if is_ref else "#222836", dash=(4, 3) if is_ref else ())
            cv.create_text(pl - 6, y, text=f"{tv:g}{' dB' if self.mode_rl else ''}", anchor="e",
                           fill="#2ee07f" if is_ref else "#949eae", font=("Segoe UI", 8))
        cv.create_text(pl, H - 14, text=f"{f0:.3f} MHz", anchor="w", fill="#949eae", font=("Segoe UI", 8))
        cv.create_text(pl + pw // 2, H - 14, text="Frekans (MHz)", fill="#949eae", font=("Segoe UI", 8))
        cv.create_text(pl + pw, H - 14, text=f"{f1:.3f} MHz", anchor="e", fill="#949eae", font=("Segoe UI", 8))

        lines = [f"{'Eğri Adı':<24} {'En İyi SWR':>10} {'Rezonans':>13} {'RL (dB)':>9} {'2:1 BW':>10} {'ΔSWR':>8} {'ΔDip':>11}"]
        lines.append("-" * 92)
        ref = self.traces[0][1]
        lx = pl + 6
        for idx, (name, sm) in enumerate(self.traces):
            col = self.COLORS[idx % len(self.COLORS)]
            coords = []
            for r in sm["rows"]:
                coords.extend([xof(r[0] / 1e6), yof(r[6] if self.mode_rl else r[3])])
            if len(coords) >= 4:
                cv.create_line(*coords, fill=col, width=2.2)
            cv.create_rectangle(lx, 8, lx + 12, 16, fill=col, outline="")
            cv.create_text(lx + 16, 12, text=name[:18], anchor="w", fill="#e8ecf2", font=("Segoe UI", 8, "bold"))
            lx += 135
            d_swr = sm["best_swr"] - ref["best_swr"]
            d_khz = (sm["best_f_mhz"] - ref["best_f_mhz"]) * 1000.0
            d_s_txt = "REF" if idx == 0 else f"{d_swr:+.2f}"
            d_f_txt = "REF" if idx == 0 else f"{d_khz:+.1f} kHz"
            lines.append(
                f"{name[:24]:<24} {sm['best_swr']:>10.2f} {sm['best_f_mhz']:>9.4f} MHz {sm['best_rl_db']:>8.1f} "
                f"{sm['bw_khz']:>7.1f}kHz {d_s_txt:>8} {d_f_txt:>11}"
            )
        self.tbl.configure(state="normal")
        self.tbl.delete("1.0", "end")
        self.tbl.insert("end", "\n".join(lines))
        self.tbl.configure(state="disabled")


class HDVectorPanel(tk.Frame):
    """Native Full-HD / 4K real-time vector RF analyzer canvas (SWR, Return Loss, Smith Chart)."""

    def __init__(self, master, on_request_sweep=None, on_live_toggle=None):
        super().__init__(master, bg="#0d1118")
        self.on_request_sweep = on_request_sweep
        self.on_live_toggle = on_live_toggle
        self.summary = None
        self.layout_mode = "swr_smith"   # "swr_smith", "swr_rl", "smith"
        self.live_enabled = True
        self.hover_idx = None
        self._swr_box = None   # (pl, pt, pw, ph, f0, f1)
        self._rl_box = None
        self._redraw_after = None

        bg = "#0d1118"
        card = "#161c26"
        fg = "#e8ecf2"
        muted = "#8b97ab"
        acc = "#ffd000"

        # Top control + KPI strip
        top = tk.Frame(self, bg=card, padx=10, pady=6)
        top.pack(fill="x", padx=2, pady=(0, 4))

        ctrl = tk.Frame(top, bg=card)
        ctrl.pack(fill="x", pady=(0, 5))

        self.layout_btns = {}
        for key, lbl in (
            ("swr_smith", "SWR + Smith"),
            ("swr_rl", "SWR + RL (dB)"),
            ("smith", "Tam Smith"),
        ):
            b = tk.Button(
                ctrl, text=lbl, command=lambda k=key: self.set_layout(k),
                bg="#00e0ff" if key == self.layout_mode else "#242c3b",
                fg="#000" if key == self.layout_mode else fg,
                activebackground="#00e0ff", activeforeground="#000",
                relief="flat", font=("Segoe UI", 8, "bold"), padx=8, pady=2, cursor="hand2"
            )
            b.pack(side="left", padx=(0, 4))
            self.layout_btns[key] = b

        self.live_btn = tk.Button(
            ctrl, text="⏸ Canlı: AÇIK", command=self._toggle_live,
            bg="#1d5b3a", fg="#eafff3", relief="flat", font=("Segoe UI", 8, "bold"),
            padx=8, pady=2, cursor="hand2"
        )
        self.live_btn.pack(side="right", padx=(4, 0))

        tk.Button(
            ctrl, text="↻ Şimdi Tara", command=self._trigger_sweep,
            bg=acc, fg="#000", relief="flat", font=("Segoe UI", 8, "bold"),
            padx=8, pady=2, cursor="hand2"
        ).pack(side="right")

        # KPI badges row
        kpi = tk.Frame(top, bg=card)
        kpi.pack(fill="x")
        self.kpi_swr = tk.Label(kpi, text="En İyi SWR: —", bg="#10151f", fg="#2ee07f",
                                font=("Segoe UI", 10, "bold"), padx=8, pady=3)
        self.kpi_swr.pack(side="left", padx=(0, 6))
        self.kpi_rl = tk.Label(kpi, text="RL: —", bg="#10151f", fg="#00e0ff",
                               font=("Segoe UI", 9, "bold"), padx=8, pady=3)
        self.kpi_rl.pack(side="left", padx=(0, 6))
        self.kpi_z = tk.Label(kpi, text="Z: —", bg="#10151f", fg="#ffd000",
                              font=("Segoe UI", 9, "bold"), padx=8, pady=3)
        self.kpi_z.pack(side="left", padx=(0, 6))
        self.kpi_bw = tk.Label(kpi, text="2:1 BW: —", bg="#10151f", fg=fg,
                               font=("Segoe UI", 9), padx=8, pady=3)
        self.kpi_bw.pack(side="left", padx=(0, 6))
        self.kpi_span = tk.Label(kpi, text="Aralık: —", bg=card, fg=muted, font=("Segoe UI", 8))
        self.kpi_span.pack(side="right")

        # Interactive vector canvas
        self.cv = tk.Canvas(self, bg=bg, highlightthickness=1, highlightbackground="#252e3f", cursor="crosshair")
        self.cv.pack(fill="both", expand=True, padx=2, pady=(0, 2))
        self.cv.bind("<Configure>", self._on_resize)
        self.cv.bind("<Motion>", self._on_mouse_move)
        self.cv.bind("<Leave>", self._on_mouse_leave)

        # Live hover marker readout bar
        self.cursor_lbl = tk.Label(
            self, text="İmleç: Grafik üzerine gelerek herhangi bir frekanstaki SWR, RL ve Z = R ± jX değerini canlı görün.",
            bg="#121722", fg="#9fb0c8", font=("Consolas", 9), anchor="w", padx=10, pady=4
        )
        self.cursor_lbl.pack(fill="x", padx=2, pady=(0, 2))

    def set_layout(self, mode: str):
        self.layout_mode = mode
        for k, btn in self.layout_btns.items():
            if k == mode:
                btn.configure(bg="#00e0ff", fg="#000")
            else:
                btn.configure(bg="#242c3b", fg="#e8ecf2")
        self.redraw()

    def _toggle_live(self):
        self.live_enabled = not self.live_enabled
        if self.live_enabled:
            self.live_btn.configure(text="⏸ Canlı: AÇIK", bg="#1d5b3a", fg="#eafff3")
        else:
            self.live_btn.configure(text="▶ Canlı: KAPALI", bg="#383f4f", fg="#d0d7e3")
        if self.on_live_toggle:
            self.on_live_toggle(self.live_enabled)

    def _trigger_sweep(self):
        if self.on_request_sweep:
            self.on_request_sweep()

    def set_summary(self, summary: dict):
        self.summary = summary
        if summary:
            swr = summary["best_swr"]
            col = "#2ee07f" if swr <= 1.5 else ("#ffd000" if swr <= 2.0 else "#ff6b6b")
            self.kpi_swr.configure(
                text=f"En İyi SWR: {swr:.2f} @ {summary['best_f_mhz']:.4f} MHz", fg=col
            )
            self.kpi_rl.configure(text=f"RL: {summary['best_rl_db']:.1f} dB")
            self.kpi_z.configure(text=f"Z: {summary['best_r']:.1f} {summary['best_x']:+.1f}j Ω")
            bw = summary["bw_khz"]
            bw_txt = f"{bw/1000:.2f} MHz" if bw >= 1000 else f"{bw:.0f} kHz"
            self.kpi_bw.configure(text=f"2:1 BW: {bw_txt}")
            self.kpi_span.configure(
                text=f"{summary['f0_mhz']:.3f} – {summary['f1_mhz']:.3f} MHz ({summary['points']} nokta)"
            )
        self.redraw()

    def _on_resize(self, _e=None):
        if self._redraw_after is not None:
            try:
                self.after_cancel(self._redraw_after)
            except Exception:
                pass
        self._redraw_after = self.after(30, self.redraw)

    def _on_mouse_move(self, event):
        if not self.summary or not self.summary.get("rows"):
            return
        rows = self.summary["rows"]
        box = None
        for b in (self._swr_box, self._rl_box):
            if b is None:
                continue
            pl, pt, pw, ph, f0, f1 = b
            if pl <= event.x <= pl + pw and pt <= event.y <= pt + ph:
                box = b
                break
        if box is None:
            if self.hover_idx is not None:
                self.hover_idx = None
                self.redraw()
            return
        pl, pt, pw, ph, f0, f1 = box
        frac = max(0.0, min(1.0, (event.x - pl) / max(1.0, pw)))
        target_mhz = f0 + frac * (f1 - f0)
        best_i = min(range(len(rows)), key=lambda i: abs(rows[i][0] / 1e6 - target_mhz))
        if best_i != self.hover_idx:
            self.hover_idx = best_i
            r = rows[best_i]
            z_mag = math.hypot(r[4], r[5])
            phase = math.degrees(math.atan2(r[2], r[1]))
            self.cursor_lbl.configure(
                text=(
                    f"İMLEÇ ▶  {r[0]/1e6:.4f} MHz   |   SWR: {r[3]:.2f}   |   RL: {r[6]:.1f} dB   |   "
                    f"Z = {r[4]:.1f} {r[5]:+.1f}j Ω  (|Z|={z_mag:.1f} Ω, Faz {phase:+.1f}°)"
                ),
                fg="#00e0ff"
            )
            self.redraw()

    def _on_mouse_leave(self, _e=None):
        if self.hover_idx is not None:
            self.hover_idx = None
            self.cursor_lbl.configure(
                text="İmleç: Grafik üzerine gelerek herhangi bir frekanstaki SWR, RL ve Z = R ± jX değerini canlı görün.",
                fg="#9fb0c8"
            )
            self.redraw()

    def _draw_freq_chart(self, x0, y0, w, h, rows, mode="swr", hover_idx=None):
        cv = self.cv
        pl, pr, pt, pb = x0 + 56, 20, y0 + 28, 34
        pw = max(60, w - 56 - pr)
        ph = max(60, h - 28 - pb)
        f0 = rows[0][0] / 1e6
        f1 = rows[-1][0] / 1e6
        if f1 <= f0:
            f1 = f0 + 0.001

        is_rl = (mode == "rl")
        y_lo, y_hi = (0.0, 40.0) if is_rl else (1.0, 5.0)
        if not is_rl:
            max_s = max(r[3] for r in rows)
            min_s = min(r[3] for r in rows)
            if min_s > 3.5:
                y_hi = min(10.0, max(6.0, math.ceil(max_s)))

        def xof(fmhz): return pl + (fmhz - f0) / (f1 - f0) * pw
        def yof(v):
            v = max(y_lo, min(y_hi, v))
            return pt + ph - (v - y_lo) / (y_hi - y_lo) * ph

        # Chart background & title
        cv.create_rectangle(pl, pt, pl + pw, pt + ph, fill="#090d14", outline="#2e394e", width=1)
        title = "GERİ DÖNÜŞ KAYBI — RETURN LOSS (dB)" if is_rl else "CANLI HD SWR EĞRİSİ (S11)"
        cv.create_text(pl + 4, y0 + 12, text=title, anchor="w",
                       fill="#ffd000" if is_rl else "#00e0ff", font=("Segoe UI", 9, "bold"))

        # Vertical frequency grid (5 divisions)
        for i in range(6):
            gx = pl + pw * i / 5.0
            if 0 < i < 5:
                cv.create_line(gx, pt, gx, pt + ph, fill="#1a2232", width=1)
            fm = f0 + (f1 - f0) * i / 5.0
            anc = "w" if i == 0 else ("e" if i == 5 else "center")
            cv.create_text(gx, pt + ph + 14, text=f"{fm:.3f}", anchor=anc,
                           fill="#8b97ab", font=("Segoe UI", 8))
        cv.create_text(pl + pw / 2, pt + ph + 26, text="Frekans (MHz)", fill="#64748b", font=("Segoe UI", 8))

        # Horizontal Y ticks
        if is_rl:
            ticks = [0, 10, 20, 30, 40]
        else:
            ticks = [1.0, 1.5, 2.0, 3.0, 4.0, 5.0] if y_hi <= 5.0 else [1.0, 2.0, 4.0, 6.0, y_hi]
        for tv in ticks:
            gy = yof(tv)
            is_ref = (tv == 10 and is_rl) or (tv == 2.0 and not is_rl)
            cv.create_line(pl, gy, pl + pw, gy,
                           fill="#2ee07f" if is_ref else "#1a2232",
                           dash=(5, 4) if is_ref else (), width=1.4 if is_ref else 1)
            lbl = f"{tv:g} dB" if is_rl else f"{tv:g}:1"
            cv.create_text(pl - 6, gy, text=lbl, anchor="e",
                           fill="#2ee07f" if is_ref else "#8b97ab", font=("Segoe UI", 8, "bold" if is_ref else "normal"))

        # Shaded usable passband (SWR <= 2.0)
        if not is_rl:
            y2 = yof(2.0)
            y1 = yof(1.0)
            in_band = False
            seg_x0 = None
            for i, r in enumerate(rows):
                rx = xof(r[0] / 1e6)
                if r[3] <= 2.0 and not in_band:
                    in_band = True
                    seg_x0 = rx
                elif (r[3] > 2.0 or i == len(rows) - 1) and in_band:
                    seg_x1 = rx
                    if seg_x1 > seg_x0 + 1:
                        cv.create_rectangle(seg_x0, y2, seg_x1, y1, fill="#0e261f", outline="")
                    in_band = False

        # Trace polyline
        pts = []
        for r in rows:
            pts.extend([xof(r[0] / 1e6), yof(r[6] if is_rl else r[3])])
        if len(pts) >= 4:
            cv.create_line(*pts, fill="#ffd000" if is_rl else "#00e0ff", width=2.4, smooth=False)

        # Best dip / peak marker
        best_r = max(rows, key=lambda r: r[6]) if is_rl else min(rows, key=lambda r: r[3])
        bx = xof(best_r[0] / 1e6)
        by = yof(best_r[6] if is_rl else best_r[3])
        cv.create_line(bx, pt, bx, pt + ph, fill="#2e4038", dash=(2, 3))
        cv.create_oval(bx - 5, by - 5, bx + 5, by + 5, fill="#ffd000", outline="#ffffff", width=1.5)
        tag = f"{best_r[6]:.1f} dB @ {best_r[0]/1e6:.3f} MHz" if is_rl else f"Dip {best_r[3]:.2f} @ {best_r[0]/1e6:.3f} MHz"
        tx = min(pl + pw - 8, max(pl + 8, bx))
        anc = "e" if bx > pl + pw * 0.72 else ("w" if bx < pl + pw * 0.28 else "center")
        ty = by - 14 if by > pt + 26 else by + 16
        cv.create_text(tx, ty, text=tag, anchor=anc, fill="#ffd000", font=("Segoe UI", 8, "bold"))

        # Interactive hover crosshair
        if hover_idx is not None and 0 <= hover_idx < len(rows):
            hr = rows[hover_idx]
            hx = xof(hr[0] / 1e6)
            hy = yof(hr[6] if is_rl else hr[3])
            cv.create_line(hx, pt, hx, pt + ph, fill="#ff55aa", width=1.2, dash=(3, 2))
            cv.create_line(pl, hy, pl + pw, hy, fill="#ff55aa", width=1.0, dash=(3, 2))
            cv.create_oval(hx - 5, hy - 5, hx + 5, hy + 5, fill="#ff55aa", outline="#ffffff", width=1.5)

        return (pl, pt, pw, ph, f0, f1)

    def _draw_smith_chart(self, x0, y0, w, h, rows, hover_idx=None):
        cv = self.cv
        cv.create_text(x0 + w / 2, y0 + 12, text="CANLI HD SMITH GRAFİĞİ (Z0 = 50 Ω)",
                       fill="#00e0ff", font=("Segoe UI", 9, "bold"))
        pad = 34
        rad = max(40.0, min((w - pad * 2) / 2.0, (h - pad * 2 - 14) / 2.0))
        cx = x0 + w / 2.0
        cy = y0 + 14 + (h - 14) / 2.0

        # Unit circle background
        cv.create_oval(cx - rad, cy - rad, cx + rad, cy + rad, fill="#090d14", outline="#3c4b66", width=1.8)

        # Constant resistance circles r = 0.2, 0.5, 1.0, 2.0, 5.0
        for r_norm in (0.2, 0.5, 1.0, 2.0, 5.0):
            uc = r_norm / (r_norm + 1.0)
            rr = 1.0 / (r_norm + 1.0)
            col = "#2f4b6e" if r_norm == 1.0 else "#1b2538"
            cv.create_oval(
                cx + (uc - rr) * rad, cy - rr * rad,
                cx + (uc + rr) * rad, cy + rr * rad,
                outline=col, width=1.2 if r_norm == 1.0 else 1.0
            )
            # Label along real axis
            lx = cx + ((r_norm - 1.0) / (r_norm + 1.0)) * rad
            cv.create_text(lx + 2, cy + 9, text=f"{int(round(r_norm * 50))}", fill="#546580",
                           font=("Segoe UI", 7), anchor="w")

        # Constant reactance arcs x = ±0.5, ±1.0, ±2.0 (clipped cleanly inside unit circle)
        r_samples = [0.0, 0.05, 0.1, 0.2, 0.35, 0.5, 0.75, 1.0, 1.4, 2.0, 3.0, 5.0, 10.0, 25.0, 100.0]
        for x_norm in (-2.0, -1.0, -0.5, 0.5, 1.0, 2.0):
            arc_pts = []
            for rv in r_samples:
                den = (rv + 1.0) ** 2 + x_norm ** 2
                u = (rv * rv + x_norm * x_norm - 1.0) / den
                v = (2.0 * x_norm) / den
                arc_pts.extend([cx + u * rad, cy - v * rad])
            arc_pts.extend([cx + rad, cy])
            cv.create_line(*arc_pts, fill="#1b2538", width=1.0)

        # Real axis
        cv.create_line(cx - rad, cy, cx + rad, cy, fill="#29364e", width=1.0)

        # SWR 2:1 and 1.5:1 reference circles
        r2 = rad / 3.0
        cv.create_oval(cx - r2, cy - r2, cx + r2, cy + r2, outline="#2ee07f", dash=(4, 3), width=1.2)
        cv.create_text(cx, cy - r2 - 7, text="2:1", fill="#2ee07f", font=("Segoe UI", 7, "bold"))

        # Center 50 ohm crosshair
        cv.create_line(cx - 7, cy, cx + 7, cy, fill="#2ee07f", width=1.6)
        cv.create_line(cx, cy - 7, cx, cy + 7, fill="#2ee07f", width=1.6)

        # Compass labels
        cv.create_text(cx - rad - 4, cy, text="SHORT", anchor="e", fill="#7e8da6", font=("Segoe UI", 7, "bold"))
        cv.create_text(cx + rad + 4, cy, text="OPEN", anchor="w", fill="#7e8da6", font=("Segoe UI", 7, "bold"))
        cv.create_text(cx, cy - rad - 9, text="+jX (Endüktif)", fill="#64748b", font=("Segoe UI", 7))
        cv.create_text(cx, cy + rad + 9, text="-jX (Kapasitif)", fill="#64748b", font=("Segoe UI", 7))

        # S11 trajectory
        pts = []
        for r in rows:
            re, im = r[1], r[2]
            mag = math.hypot(re, im)
            if mag > 1.0:
                re, im = re / mag, im / mag
            pts.extend([cx + re * rad, cy - im * rad])
        if len(pts) >= 4:
            cv.create_line(*pts, fill="#ffd000", width=2.4)
            # Start dot (green) and end dot (cyan)
            cv.create_oval(pts[0] - 4, pts[1] - 4, pts[0] + 4, pts[1] + 4, fill="#2ee07f", outline="#000")
            cv.create_oval(pts[-2] - 4, pts[-1] - 4, pts[-2] + 4, pts[-1] + 4, fill="#00e0ff", outline="#000")

        # Best SWR resonance dot
        best_r = min(rows, key=lambda r: r[3])
        bre, bim = best_r[1], best_r[2]
        bmag = math.hypot(bre, bim)
        if bmag > 1.0:
            bre, bim = bre / bmag, bim / bmag
        bx, by = cx + bre * rad, cy - bim * rad
        cv.create_oval(bx - 5, by - 5, bx + 5, by + 5, fill="#2ee07f", outline="#ffffff", width=1.5)

        # Synchronized hover marker dot
        if hover_idx is not None and 0 <= hover_idx < len(rows):
            hr = rows[hover_idx]
            hre, him = hr[1], hr[2]
            hmag = math.hypot(hre, him)
            if hmag > 1.0:
                hre, him = hre / hmag, him / hmag
            hx, hy = cx + hre * rad, cy - him * rad
            cv.create_oval(hx - 6, hy - 6, hx + 6, hy + 6, fill="#ff55aa", outline="#ffffff", width=2)

    def redraw(self):
        self._redraw_after = None
        cv = self.cv
        cv.delete("all")
        self._swr_box = None
        self._rl_box = None
        w = cv.winfo_width()
        h = cv.winfo_height()
        if w < 120 or h < 120:
            return
        if not self.summary or not self.summary.get("rows"):
            cv.create_text(
                w / 2, h / 2,
                text="HD Vektör Grafik Hazır\n\nNanoVNA-H4 bağlıyken '↻ Şimdi Tara' tuşuna basın veya canlı taramayı bekleyin.\n"
                     "Ham S11 verisi doğrudan çizildiği için 4K tam ekranda dahi sıfır pikselleşme olur.",
                fill="#8b97ab", font=("Segoe UI", 10), justify="center"
            )
            return
        rows = self.summary["rows"]
        if self.layout_mode == "smith":
            self._draw_smith_chart(8, 6, w - 16, h - 12, rows, self.hover_idx)
        elif self.layout_mode == "swr_rl":
            hh = (h - 14) // 2
            self._swr_box = self._draw_freq_chart(4, 4, w - 8, hh, rows, "swr", self.hover_idx)
            self._rl_box = self._draw_freq_chart(4, hh + 8, w - 8, h - hh - 12, rows, "rl", self.hover_idx)
        else:
            # Responsive SWR + Smith: side-by-side when wide, stacked when narrow
            if w >= h * 1.15:
                sw = int(w * 0.56)
                self._swr_box = self._draw_freq_chart(4, 6, sw - 6, h - 12, rows, "swr", self.hover_idx)
                self._draw_smith_chart(sw + 4, 6, w - sw - 10, h - 12, rows, self.hover_idx)
            else:
                hh = int(h * 0.48)
                self._swr_box = self._draw_freq_chart(4, 4, w - 8, hh, rows, "swr", self.hover_idx)
                self._draw_smith_chart(4, hh + 6, w - 8, h - hh - 10, rows, self.hover_idx)


class NanoVNAPCApp:
    def __init__(self, root: tk.Tk):
        self.root = root
        self.root.title("NanoVNA-H4 DipStick-TR — PC Canlı Kontrol & AI Stüdyo")
        self.root.configure(bg="#15181e")
        try:
            ico = os.path.join(RES_DIR, "nanovna_pc.ico")
            if not os.path.exists(ico):
                ico = os.path.join(HERE, "nanovna_pc.ico")
            if os.path.exists(ico):
                self.root.iconbitmap(ico)
        except Exception:
            pass

        self.ui_queue = queue.Queue()
        self.vna = NanoVNASerial(
            on_frame=lambda im, ms: self.ui_queue.put(("frame", (im, ms))),
            on_error=lambda err: self.ui_queue.put(("cap_err", err)),
        )
        self.cfg = self._load_cfg()
        self.scale = 1.6
        self.zoom_mode = self.cfg.get("zoom_mode", "Oto")
        self.sharp_scale = bool(self.cfg.get("sharp_scale", True))
        self.view_mode = "screen"   # "screen" (LCD mirror) or "hd" (native vector HD)
        self._hd_busy = False
        self._cur_scale = 1.6
        self._disp_w = int(PORTRAIT_W * 1.6)
        self._disp_h = int(PORTRAIT_H * 1.6)
        self._resize_after = None
        self.focus_mode = False
        self.rot_mode = 0   # 0=Dikey, 1=Dikey Ters, 2=Yatay, 3=Yatay Ters
        self.alt_rot = False
        self.landscape = False
        self.paused = False
        self.last_img = None
        self.last_summary = None
        self.last_ai_text = ""
        self.photo = None
        self.busy_capture = False
        self.manual_disconnect = False

        # Smart initial window geometry scaled to true physical DPI monitor size
        sw = self.root.winfo_screenwidth()
        sh = self.root.winfo_screenheight()
        init_w = min(1720, max(1080, int(sw * 0.88)))
        init_h = min(980, max(700, int(sh * 0.86)))
        x0 = max(20, (sw - init_w) // 2)
        y0 = max(20, (sh - init_h) // 2 - 20)
        self.root.geometry(f"{init_w}x{init_h}+{x0}+{y0}")
        self.root.minsize(960, 580)

        self._build_ui()
        self._render_placeholder("NanoVNA-H4 bekleniyor...\n\nCihazı USB ile bağlayın;\notomatik algılanıp bağlanacaktır.")
        self._refresh_ports(auto_connect=True)
        self.root.bind("<F11>", lambda e: self._toggle_focus_mode())
        self.root.after(40, self._drain_queue)
        self.root.after(2000, self._auto_detect_loop)
        self.root.after(1200, self._hd_poll_loop)
        self.root.protocol("WM_DELETE_WINDOW", self._on_close)

    def _load_cfg(self) -> dict:
        c = dict(DEFAULT_CFG)
        if os.path.exists(CFG_PATH):
            try:
                with open(CFG_PATH, encoding="utf-8") as f:
                    c.update(json.load(f))
            except Exception:
                pass
        return c

    def _save_cfg(self):
        try:
            with open(CFG_PATH, "w", encoding="utf-8") as f:
                json.dump(self.cfg, f, ensure_ascii=False, indent=2)
        except Exception as e:
            messagebox.showerror("Kayıt Hatası", str(e))

    def _build_ui(self):
        bg = "#15181e"
        card = "#1e222b"
        fg = "#e8ecf2"
        muted = "#949eae"
        acc = "#ffd000"

        main = tk.Frame(self.root, bg=bg, padx=10, pady=10)
        main.pack(fill="both", expand=True)

        # Resizable PanedWindow so user can drag NanoVNA screen as wide as desired
        self.paned = tk.PanedWindow(
            main, orient="horizontal", bg="#262c38", sashwidth=6,
            sashrelief="flat", bd=0, opaqueresize=True
        )
        self.paned.pack(fill="both", expand=True)

        # ---- Left Pane: Responsive Handheld NanoVNA-H4 Live Screen ----
        self.left_pane = tk.Frame(self.paned, bg=bg, padx=6, pady=2)
        self.left_pane.columnconfigure(0, weight=1)
        self.left_pane.rowconfigure(1, weight=1)

        # Compact mode + zoom + sharpness + focus toolbar right above the NanoVNA stage
        zbar = tk.Frame(self.left_pane, bg=bg)
        zbar.grid(row=0, column=0, sticky="ew", pady=(0, 4))

        self.mode_screen_btn = tk.Button(
            zbar, text="📺 Cihaz", command=lambda: self._set_view_mode("screen"),
            bg=acc, fg="#000", activebackground=acc, activeforeground="#000",
            relief="flat", font=("Segoe UI", 8, "bold"), padx=7, pady=2, cursor="hand2"
        )
        self.mode_screen_btn.pack(side="left", padx=(0, 3))

        self.mode_hd_btn = tk.Button(
            zbar, text="📈 HD Vektör", command=lambda: self._set_view_mode("hd"),
            bg="#262c38", fg="#00e0ff", activebackground="#00e0ff", activeforeground="#000",
            relief="flat", font=("Segoe UI", 8, "bold"), padx=7, pady=2, cursor="hand2"
        )
        self.mode_hd_btn.pack(side="left", padx=(0, 8))

        self.zoom_wrap = tk.Frame(zbar, bg=bg)
        self.zoom_wrap.pack(side="left")
        self.zoom_btns = {}
        for zm in ("Oto", "1x", "1.5x", "2x", "2.5x", "3x"):
            b = tk.Button(
                self.zoom_wrap, text=zm, command=lambda m=zm: self._set_zoom_mode(m),
                bg=acc if zm == self.zoom_mode else "#262c38",
                fg="#000" if zm == self.zoom_mode else fg,
                activebackground=acc, activeforeground="#000",
                relief="flat", font=("Segoe UI", 8, "bold"), padx=5, pady=2, cursor="hand2"
            )
            b.pack(side="left", padx=(0, 2))
            self.zoom_btns[zm] = b

        self.sharp_btn = tk.Button(
            self.zoom_wrap,
            text="✦ Keskin" if self.sharp_scale else "◌ Yumuşak",
            command=self._toggle_sharp_scale,
            bg="#1d5b3a" if self.sharp_scale else "#262c38",
            fg="#eafff3" if self.sharp_scale else muted,
            activebackground="#2ee07f", activeforeground="#000",
            relief="flat", font=("Segoe UI", 8, "bold"), padx=6, pady=2, cursor="hand2"
        )
        self.sharp_btn.pack(side="left", padx=(4, 0))

        self.focus_btn = tk.Button(
            zbar, text="⛶ Büyük Ekran", command=self._toggle_focus_mode,
            bg="#194a6a", fg="#e0f4ff", activebackground="#00e0ff", activeforeground="#000",
            relief="flat", font=("Segoe UI", 8, "bold"), padx=8, pady=2, cursor="hand2"
        )
        self.focus_btn.pack(side="right")

        # Centering stage that holds ports bar + bezel OR native HD Vector panel
        self.stage = tk.Frame(self.left_pane, bg=bg)
        self.stage.grid(row=1, column=0, sticky="nsew")
        self.stage.bind("<Configure>", self._on_stage_resize)

        self.screen_holder = tk.Frame(self.stage, bg=bg)
        self.screen_holder.place(relx=0.5, rely=0.5, anchor="center")

        self.ports_cv = tk.Canvas(self.screen_holder, width=420, height=34, bg=bg, highlightthickness=0)
        self.ports_cv.pack()
        self._draw_ports_bar(landscape=False)

        bezel = tk.Frame(self.screen_holder, bg="#0b0c10", bd=8, highlightbackground="#363c49", highlightthickness=2)
        bezel.pack()
        self.screen_lbl = tk.Label(bezel, bg="#000000", cursor="hand2", bd=0)
        self.screen_lbl.pack()
        self.screen_lbl.bind("<Button-1>", self._on_screen_click)

        # Native Full-HD / 4K Vector RF Analyzer Panel (hidden until user selects 'HD Vektör')
        self.hd_panel = HDVectorPanel(
            self.stage,
            on_request_sweep=self._trigger_hd_sweep,
            on_live_toggle=lambda en: en and self._trigger_hd_sweep(),
        )

        self.fps_lbl = tk.Label(self.left_pane, text="Bağlı değil · Ekrana tıklayarak gerçek cihazı kontrol edin",
                                bg=bg, fg=muted, font=("Segoe UI", 8))
        self.fps_lbl.grid(row=2, column=0, pady=(4, 0))

        # ---- Right Pane: Connection + Controls + Direct PC AI Studio ----
        self.right_pane = tk.Frame(self.paned, bg=bg, padx=10, pady=2)
        right = self.right_pane

        self.paned.add(self.left_pane, minsize=380, stretch="always")
        self.paned.add(self.right_pane, minsize=460, stretch="always")
        # Give the NanoVNA screen a generous ~58% default share of window width
        self.root.after(120, self._init_sash_position)

        # Header
        hdr = tk.Frame(right, bg=bg)
        hdr.pack(fill="x", pady=(0, 8))
        tk.Label(hdr, text="NanoVNA-H4 PC Kontrol & AI Stüdyo", bg=bg, fg=acc,
                 font=("Segoe UI", 13, "bold")).pack(side="left")
        self.vbat_lbl = tk.Label(hdr, text="Pil: —", bg="#222733", fg="#2ee07f",
                                 font=("Segoe UI", 9, "bold"), padx=8, pady=3)
        self.vbat_lbl.pack(side="right")

        # Connection card
        conn = tk.LabelFrame(right, text=" USB Bağlantısı ", bg=card, fg=fg,
                             font=("Segoe UI", 9, "bold"), padx=10, pady=8)
        conn.pack(fill="x", pady=(0, 8))

        r1 = tk.Frame(conn, bg=card)
        r1.pack(fill="x")
        self.port_var = tk.StringVar()
        self.port_map = {}
        self.port_combo = ttk.Combobox(r1, textvariable=self.port_var, state="readonly", width=30)
        self.port_combo.pack(side="left", fill="x", expand=True, padx=(0, 6))
        tk.Button(r1, text="↻", command=lambda: self._refresh_ports(False),
                  bg="#2d3340", fg=fg, relief="flat", padx=8, cursor="hand2").pack(side="left", padx=(0, 6))
        self.conn_btn = tk.Button(r1, text="Bağlan", command=self._toggle_connect,
                                  bg=acc, fg="#000", font=("Segoe UI", 9, "bold"),
                                  relief="flat", padx=12, cursor="hand2")
        self.conn_btn.pack(side="left")

        r2 = tk.Frame(conn, bg=card)
        r2.pack(fill="x", pady=(6, 0))
        self.live_var = tk.BooleanVar(value=True)
        tk.Checkbutton(r2, text="Anlık Akış (refresh on)", variable=self.live_var,
                       command=self._toggle_stream,
                       bg=card, fg=fg, selectcolor="#12141a", activebackground=card,
                       activeforeground=acc, font=("Segoe UI", 9)).pack(side="left", padx=(0, 10))
        tk.Button(r2, text="Tam Ekran Çek", command=self._trigger_capture,
                  bg="#2d3340", fg=fg, relief="flat", padx=8, font=("Segoe UI", 8, "bold"),
                  cursor="hand2").pack(side="left", padx=(0, 6))
        self.rot_btn = tk.Button(r2, text="Yön: Dikey", command=self._toggle_rot,
                                 bg="#2d3340", fg=fg, relief="flat", padx=8, font=("Segoe UI", 8),
                                 cursor="hand2")
        self.rot_btn.pack(side="left")

        # Quick Device Actions
        act = tk.LabelFrame(right, text=" Cihaz, Kıyaslama & Raporlama ", bg=card, fg=fg,
                            font=("Segoe UI", 9, "bold"), padx=10, pady=8)
        act.pack(fill="x", pady=(0, 8))
        ar = tk.Frame(act, bg=card)
        ar.pack(fill="x")
        bstyle = dict(bg="#2d3340", fg=fg, activebackground=acc, activeforeground="#000",
                      relief="flat", font=("Segoe UI", 8, "bold"), pady=5, padx=8, cursor="hand2")
        tk.Button(ar, text="📸 PNG", command=self._save_png, **bstyle).pack(side="left", fill="x", expand=True, padx=(0, 4))
        tk.Button(ar, text="💾 .s1p/.csv", command=self._export_s11, **bstyle).pack(side="left", fill="x", expand=True, padx=(0, 4))
        tk.Button(ar, text="📊 Kıyasla (.s1p)", command=self._open_compare, **bstyle).pack(side="left", fill="x", expand=True, padx=(0, 4))
        tk.Button(ar, text="📄 HTML/PDF Rapor", command=self._export_report, bg="#194a6a", fg="#e0f4ff",
                  activebackground="#00e0ff", activeforeground="#000",
                  relief="flat", font=("Segoe UI", 8, "bold"), pady=5, padx=8, cursor="hand2").pack(side="left", fill="x", expand=True, padx=(0, 4))
        self.pause_btn = tk.Button(ar, text="⏸ Duraklat", command=self._toggle_pause, **bstyle)
        self.pause_btn.pack(side="left", fill="x", expand=True, padx=(0, 4))
        tk.Button(ar, text="⚙ DFU", command=self._enter_dfu,
                  bg="#4a2024", fg="#ffd0d4", relief="flat", font=("Segoe UI", 8, "bold"),
                  pady=5, padx=8, cursor="hand2").pack(side="left")

        # Direct PC AI Studio Card
        ai = tk.LabelFrame(right, text=" 🤖 Doğrudan PC AI Asistan (Gemini 4 / 3.8 · OpenAI · Groq · Ollama · Webhook) ",
                           bg=card, fg=acc, font=("Segoe UI", 9, "bold"), padx=10, pady=8)
        ai.pack(fill="both", expand=True)

        # Provider presets
        pr = tk.Frame(ai, bg=card)
        pr.pack(fill="x", pady=(0, 6))
        for lbl, code in [
            ("Gemini 2.5 Flash", "g25"), ("Gemini 4 Carbon", "g4c"), ("Gemini 4 Neon", "g4n"), ("Gemini 3.8", "g38"),
            ("Groq", "groq"), ("OpenAI", "openai"), ("Ollama", "ollama"), ("Webhook", "webhook"),
        ]:
            tk.Button(pr, text=lbl, command=lambda c=code: self._apply_preset(c),
                      bg="#262c38", fg=fg, activebackground=acc, activeforeground="#000",
                      relief="flat", font=("Segoe UI", 8), padx=6, pady=3, cursor="hand2").pack(side="left", padx=(0, 4))

        grid = tk.Frame(ai, bg=card)
        grid.pack(fill="x")
        grid.columnconfigure(1, weight=1)

        tk.Label(grid, text="Sağlayıcı:", bg=card, fg=muted, font=("Segoe UI", 8)).grid(row=0, column=0, sticky="w", pady=2)
        self.prov_var = tk.StringVar(value=self.cfg["prov"])
        ttk.Combobox(grid, textvariable=self.prov_var, state="readonly",
                     values=["gemini", "openai", "ollama", "webhook"], width=14).grid(row=0, column=1, sticky="w", padx=(6, 0), pady=2)

        tk.Label(grid, text="Model:", bg=card, fg=muted, font=("Segoe UI", 8)).grid(row=1, column=0, sticky="w", pady=2)
        mf = tk.Frame(grid, bg=card)
        mf.grid(row=1, column=1, sticky="ew", padx=(6, 0), pady=2)
        self.model_var = tk.StringVar(value=self.cfg["model"])
        self.model_combo = ttk.Combobox(
            mf, textvariable=self.model_var,
            values=["gemini-4-carbon", "gemini-4-neon", "gemini-4-hydrogen", "gemini-3.8-flash",
                    "gemini-2.5-flash", "llama-3.3-70b-versatile", "gpt-4o-mini", "qwen2.5:7b"],
        )
        self.model_combo.pack(side="left", fill="x", expand=True, padx=(0, 4))
        self.fetch_mod_btn = tk.Button(mf, text="Modelleri Çek", command=self._fetch_models,
                                       bg="#2d3340", fg=fg, relief="flat", font=("Segoe UI", 8), padx=8, cursor="hand2")
        self.fetch_mod_btn.pack(side="left")

        tk.Label(grid, text="Endpoint:", bg=card, fg=muted, font=("Segoe UI", 8)).grid(row=2, column=0, sticky="w", pady=2)
        self.ep_var = tk.StringVar(value=self.cfg["endpoint"])
        tk.Entry(grid, textvariable=self.ep_var, bg="#11141b", fg=fg, insertbackground=fg,
                 relief="flat", font=("Segoe UI", 9)).grid(row=2, column=1, sticky="ew", padx=(6, 0), pady=2)

        tk.Label(grid, text="API Key:", bg=card, fg=muted, font=("Segoe UI", 8)).grid(row=3, column=0, sticky="w", pady=2)
        kf = tk.Frame(grid, bg=card)
        kf.grid(row=3, column=1, sticky="ew", padx=(6, 0), pady=2)
        self.key_var = tk.StringVar(value=self.cfg["apikey"])
        tk.Entry(kf, textvariable=self.key_var, show="•", bg="#11141b", fg=fg, insertbackground=fg,
                 relief="flat", font=("Segoe UI", 9)).pack(side="left", fill="x", expand=True, padx=(0, 6))
        self.img_var = tk.BooleanVar(value=bool(self.cfg.get("send_image", True)))
        tk.Checkbutton(kf, text="Ekran görselini de gönder", variable=self.img_var,
                       bg=card, fg=fg, selectcolor="#12141a", activebackground=card,
                       activeforeground=acc, font=("Segoe UI", 8)).pack(side="left")

        ai_btns = tk.Frame(ai, bg=card)
        ai_btns.pack(fill="x", pady=(8, 6))
        self.ai_btn = tk.Button(ai_btns, text="🤖 Canlı Ölçümü AI ile Yorumla", command=self._run_ai,
                                bg=acc, fg="#000", activebackground="#ffe04d",
                                relief="flat", font=("Segoe UI", 9, "bold"), pady=6, cursor="hand2")
        self.ai_btn.pack(side="left", fill="x", expand=True, padx=(0, 6))
        tk.Button(ai_btns, text="Ayarları Kaydet", command=self._save_ai_form,
                  bg="#1d5b3a", fg="#eafff3", relief="flat", font=("Segoe UI", 8, "bold"),
                  pady=6, padx=10, cursor="hand2").pack(side="left", padx=(0, 6))
        tk.Button(ai_btns, text="Kopyala", command=self._copy_ai,
                  bg="#2d3340", fg=fg, relief="flat", font=("Segoe UI", 8, "bold"),
                  pady=6, padx=10, cursor="hand2").pack(side="left")

        self.ai_out = scrolledtext.ScrolledText(
            ai, height=13, width=56, bg="#10131a", fg="#e2e7f0", insertbackground=fg,
            relief="flat", font=("Segoe UI", 9), wrap="word", padx=8, pady=6
        )
        self.ai_out.pack(fill="both", expand=True)
        self.ai_out.tag_config("head", foreground=acc, font=("Segoe UI", 9, "bold"))
        self.ai_out.tag_config("err", foreground="#ff6b6b", font=("Segoe UI", 9, "bold"))
        self._set_ai_text(
            "#HAZIR\nNanoVNA-H4 USB ile bağlıyken 'Canlı Ölçümü AI ile Yorumla' tuşuna basın. "
            "Hem ham S11 ölçüm verisi (SWR, R, X, 2:1 genişlik, 25 nokta eğri) hem de canlı ekran "
            "görüntüsü seçtiğiniz yapay zekaya gönderilip burada Türkçe yorumlanır."
        )

    def _render_placeholder(self, msg: str):
        im = Image.new("RGB", (PORTRAIT_W, PORTRAIT_H), (12, 14, 18))
        d = ImageDraw.Draw(im)
        d.rectangle([0, 0, PORTRAIT_W, 24], fill=(255, 208, 0))
        d.text((10, 5), "DT  NANOVNA-H4 PC KONTROL", fill=(0, 0, 0))
        d.multiline_text((24, 170), msg, fill=(210, 215, 225), spacing=8)
        self._show_image(im)

    def _init_sash_position(self):
        try:
            if not self.focus_mode:
                pw = self.paned.winfo_width()
                if pw > 700:
                    # Allocate ~58% width to NanoVNA live screen, ~42% to right studio panel
                    sash_x = max(460, min(pw - 470, int(pw * 0.58)))
                    self.paned.sash_place(0, sash_x, 0)
            if self.last_img is not None:
                self._show_image(self.last_img)
        except Exception:
            pass

    def _set_zoom_mode(self, mode: str):
        self.zoom_mode = mode
        self.cfg["zoom_mode"] = mode
        try:
            with open(CFG_PATH, "w", encoding="utf-8") as f:
                json.dump(self.cfg, f, ensure_ascii=False, indent=2)
        except Exception:
            pass
        for zm, btn in self.zoom_btns.items():
            if zm == mode:
                btn.configure(bg="#ffd000", fg="#000")
            else:
                btn.configure(bg="#262c38", fg="#e8ecf2")
        if self.last_img is not None:
            fixed = {"1x": 1.0, "1.5x": 1.5, "2x": 2.0, "2.5x": 2.5, "3x": 3.0}
            if mode in fixed and not self.focus_mode:
                try:
                    pw = self.paned.winfo_width()
                    need_w = int(self.last_img.width * fixed[mode]) + 44
                    if pw > 700 and self.stage.winfo_width() < need_w:
                        sash_x = min(pw - 460, max(460, need_w))
                        self.paned.sash_place(0, sash_x, 0)
                except Exception:
                    pass
            self._show_image(self.last_img)

    def _toggle_sharp_scale(self):
        self.sharp_scale = not self.sharp_scale
        self.cfg["sharp_scale"] = self.sharp_scale
        try:
            with open(CFG_PATH, "w", encoding="utf-8") as f:
                json.dump(self.cfg, f, ensure_ascii=False, indent=2)
        except Exception:
            pass
        if self.sharp_scale:
            self.sharp_btn.configure(text="✦ Keskin", bg="#1d5b3a", fg="#eafff3")
        else:
            self.sharp_btn.configure(text="◌ Yumuşak", bg="#262c38", fg="#949eae")
        if self.last_img is not None:
            self._show_image(self.last_img)

    def _set_view_mode(self, mode: str):
        if mode == self.view_mode:
            return
        self.view_mode = mode
        if mode == "hd":
            self.mode_screen_btn.configure(bg="#262c38", fg="#e8ecf2")
            self.mode_hd_btn.configure(bg="#00e0ff", fg="#000")
            self.zoom_wrap.pack_forget()
            self.screen_holder.place_forget()
            self.hd_panel.place(relx=0.0, rely=0.0, relwidth=1.0, relheight=1.0)
            if self.last_summary:
                self.hd_panel.set_summary(self.last_summary)
            if self.vna.connected:
                # Pause pixel stream while viewing HD vector sweeps for clean USB bandwidth
                threading.Thread(target=self.vna.stop_stream, daemon=True).start()
                self.root.after(120, self._trigger_hd_sweep)
            self.fps_lbl.configure(text="HD Vektör Modu · Sıfır pikselleşme · İmleç ile canlı frekans/SWR/empedans ölçümü")
        else:
            self.mode_hd_btn.configure(bg="#262c38", fg="#00e0ff")
            self.mode_screen_btn.configure(bg="#ffd000", fg="#000")
            self.zoom_wrap.pack(side="left")
            self.hd_panel.place_forget()
            self.screen_holder.place(relx=0.5, rely=0.5, anchor="center")
            if self.last_img is not None:
                self._show_image(self.last_img)
            if self.vna.connected:
                if self.live_var.get():
                    threading.Thread(target=self.vna.start_stream, daemon=True).start()
                self._trigger_capture()

    def _hd_poll_loop(self):
        if (
            self.view_mode == "hd"
            and self.hd_panel.live_enabled
            and self.vna.connected
            and not self.paused
            and not self._hd_busy
        ):
            self._trigger_hd_sweep()
        self.root.after(1400, self._hd_poll_loop)

    def _trigger_hd_sweep(self):
        if not self.vna.connected or self._hd_busy:
            return
        self._hd_busy = True
        def job():
            t0 = time.monotonic()
            try:
                freqs, s11 = self.vna.fetch_sweep()
                sm = analyze_s11(freqs, s11)
                ms = int((time.monotonic() - t0) * 1000)
                if sm:
                    self.ui_queue.put(("hd_sweep", (sm, ms)))
                else:
                    self.ui_queue.put(("hd_err", "Geçerli tarama verisi alınamadı."))
            except Exception as e:
                self.ui_queue.put(("hd_err", str(e)))
        threading.Thread(target=job, daemon=True).start()

    def _toggle_focus_mode(self):
        self.focus_mode = not self.focus_mode
        if self.focus_mode:
            try:
                self.paned.forget(self.right_pane)
            except Exception:
                pass
            self.focus_btn.configure(text="◀ Paneli Göster", bg="#ffd000", fg="#000")
        else:
            try:
                self.paned.add(self.right_pane, minsize=460, stretch="always")
            except Exception:
                pass
            self.focus_btn.configure(text="⛶ Büyük Ekran", bg="#194a6a", fg="#e0f4ff")
            self.root.after(60, self._init_sash_position)
        if self.view_mode == "hd":
            self.root.after(80, self.hd_panel.redraw)
        else:
            self.root.after(80, lambda: self.last_img is not None and self._show_image(self.last_img))

    def _on_stage_resize(self, _event=None):
        if self._resize_after is not None:
            try:
                self.root.after_cancel(self._resize_after)
            except Exception:
                pass
        self._resize_after = self.root.after(45, self._apply_resize)

    def _apply_resize(self):
        self._resize_after = None
        if self.view_mode == "hd":
            self.hd_panel.redraw()
        elif self.last_img is not None:
            self._show_image(self.last_img)

    def _draw_ports_bar(self, landscape: bool, scale: float = None):
        cv = self.ports_cv
        cv.delete("all")
        sc = scale if scale is not None else self._cur_scale
        if landscape:
            w = max(260, int(LCD_W * sc) + 16)
            cv.configure(width=w, height=22)
            cv.create_text(w // 2, 11, text=f"DT-2.0 PRO · YATAY 480×320 ({sc:.2f}x · PORT 1 / PORT 2)",
                           fill="#00e0ff", font=("Segoe UI", 8, "bold"))
        else:
            w = max(260, int(PORTRAIT_W * sc) + 16)
            cv.configure(width=w, height=32)
            p2x = 8 + int(61 * sc)
            cv.create_rectangle(p2x - 10, 6, p2x + 10, 32, fill="#c9a227", outline="#8c6d12", width=2)
            cv.create_rectangle(p2x - 13, 13, p2x + 13, 21, fill="#e0b93b", outline="#8c6d12")
            cv.create_text(p2x + 40, 17, text="PORT 2", fill="#7e8490", font=("Segoe UI", 8, "bold"))
            p1x = 8 + int(281 * sc)
            cv.create_rectangle(p1x - 10, 6, p1x + 10, 32, fill="#c9a227", outline="#8c6d12", width=2)
            cv.create_rectangle(p1x - 13, 13, p1x + 13, 21, fill="#e0b93b", outline="#8c6d12")
            cv.create_text(p1x - 52, 17, text="PORT 1 (S11)", fill="#ffd000", font=("Segoe UI", 8, "bold"))

    def _active_scale(self, im: Image.Image) -> float:
        fixed = {"1x": 1.0, "1.5x": 1.5, "2x": 2.0, "2.5x": 2.5, "3x": 3.0}
        if self.zoom_mode in fixed:
            return fixed[self.zoom_mode]
        # Auto-fit cleanly inside the left stage area
        sw = self.stage.winfo_width()
        sh = self.stage.winfo_height()
        if sw < 120 or sh < 120:
            return 1.6 if im.width > im.height else 1.4
        pad_w = 28
        pad_h = 56 if im.width > im.height else 64
        avail_w = max(240, sw - pad_w)
        avail_h = max(200, sh - pad_h)
        sc = min(avail_w / im.width, avail_h / im.height)
        return max(0.85, min(3.2, sc))

    def _show_image(self, im: Image.Image):
        is_land = im.width > im.height
        sc = self._active_scale(im)
        orient_changed = (is_land != self.landscape)
        scale_changed = abs(sc - self._cur_scale) > 0.02
        self._cur_scale = sc
        if orient_changed:
            self.landscape = is_land
            self.rot_mode = (2 if is_land else 0) | (1 if self.alt_rot else 0)
            self.rot_btn.configure(text="Yön: " + ("Dikey", "Dikey Ters", "Yatay", "Yatay Ters")[self.rot_mode])
        if orient_changed or scale_changed:
            self._draw_ports_bar(is_land, sc)
        self.last_img = im
        dw = max(1, int(round(im.width * sc)))
        dh = max(1, int(round(im.height * sc)))
        self._disp_w = dw
        self._disp_h = dh
        disp = upscale_crisp(im, dw, dh, sharp=self.sharp_scale)
        self.photo = ImageTk.PhotoImage(disp)
        self.screen_lbl.configure(image=self.photo)

    def _set_ai_text(self, txt: str, is_err: bool = False):
        self.ai_out.configure(state="normal")
        self.ai_out.delete("1.0", "end")
        if is_err:
            self.ai_out.insert("end", txt, "err")
        else:
            for ln in txt.splitlines():
                if ln.startswith("#"):
                    self.ai_out.insert("end", ln.lstrip("# ").upper() + "\n", "head")
                else:
                    self.ai_out.insert("end", ln + "\n")
        self.ai_out.configure(state="disabled")

    def _auto_detect_loop(self):
        if not self.vna.connected and not self.manual_disconnect:
            self._refresh_ports(auto_connect=True)
        self.root.after(2000, self._auto_detect_loop)

    def _refresh_ports(self, auto_connect: bool = False):
        items = NanoVNASerial.list_ports()
        self.port_map = {lbl: dev for dev, lbl, _ in items}
        labels = [lbl for _, lbl, _ in items]
        self.port_combo["values"] = labels
        vna_lbl = next((lbl for _, lbl, is_v in items if is_v), None)
        if vna_lbl:
            self.port_var.set(vna_lbl)
            if auto_connect and not self.vna.connected:
                self._toggle_connect(silent=True)
        elif labels:
            if self.port_var.get() not in self.port_map:
                self.port_var.set(labels[0])
        else:
            self.port_var.set("")

    def _toggle_connect(self, silent: bool = False):
        if self.vna.connected:
            self.manual_disconnect = True
            self.vna.disconnect()
            self.conn_btn.configure(text="Bağlan", bg="#ffd000", fg="#000")
            self.vbat_lbl.configure(text="Pil: —")
            self.fps_lbl.configure(text="Bağlantı kesildi.")
            self._render_placeholder("Bağlantı kesildi.\n\nTekrar bağlanmak için 'Bağlan'a basın.")
            return

        # Always refresh port list before connecting so newly plugged NanoVNA is immediately found
        items = NanoVNASerial.list_ports()
        self.port_map = {lbl: dev for dev, lbl, _ in items}
        self.port_combo["values"] = [lbl for _, lbl, _ in items]
        vna_lbl = next((lbl for _, lbl, is_v in items if is_v), None)
        cur = self.port_var.get()
        if cur not in self.port_map or (vna_lbl and "NanoVNA-H4" not in cur):
            if vna_lbl:
                self.port_var.set(vna_lbl)
                cur = vna_lbl
            elif items:
                self.port_var.set(items[0][1])
                cur = items[0][1]

        dev = self.port_map.get(cur)
        if not dev:
            if not silent:
                messagebox.showwarning("Port Yok", "NanoVNA-H4 COM portu bulunamadı. USB kablosunu ve güç anahtarını kontrol edin.")
            return
        try:
            self.vna.connect(dev)
            self.manual_disconnect = False
            self.conn_btn.configure(text="Bağlantıyı Kes", bg="#3e2024", fg="#ffd0d4")
            self.fps_lbl.configure(text=f"Bağlı: {dev} · İlk ekran alınıyor...")
            self._init_connected_async()
        except Exception as e:
            if not silent:
                messagebox.showerror("Bağlantı Hatası", f"{dev} açılamadı:\n{e}")

    def _init_connected_async(self):
        alt = self.alt_rot
        land = self.landscape
        want_stream = self.live_var.get() and (self.view_mode == "screen")
        want_hd = (self.view_mode == "hd")
        def job():
            try:
                vb = self.vna.command("vbat", timeout=1.5)
                mv = int("".join(ch for ch in vb if ch.isdigit()) or "0")
                if mv > 0:
                    pct = max(0, min(100, (mv - 3200) * 100 // 900))
                    self.ui_queue.put(("vbat", f"Pil: {mv/1000:.2f} V ({pct}%)"))
                if want_hd:
                    t0 = time.monotonic()
                    freqs, s11 = self.vna.fetch_sweep()
                    sm = analyze_s11(freqs, s11)
                    ms = int((time.monotonic() - t0) * 1000)
                    if sm:
                        self.ui_queue.put(("hd_sweep", (sm, ms)))
                else:
                    t0 = time.monotonic()
                    im = self.vna.capture(alt_rot=alt, landscape=land)
                    ms = int((time.monotonic() - t0) * 1000)
                    self.ui_queue.put(("frame", (im, ms)))
                    if want_stream:
                        self.vna.start_stream()
            except Exception as e:
                self.ui_queue.put(("cap_err", str(e)))
        threading.Thread(target=job, daemon=True).start()

    def _toggle_stream(self):
        if not self.vna.connected or self.view_mode != "screen":
            return
        if self.live_var.get():
            threading.Thread(target=self.vna.start_stream, daemon=True).start()
        else:
            threading.Thread(target=self.vna.stop_stream, daemon=True).start()

    def _trigger_capture(self):
        if not self.vna.connected or self.busy_capture:
            return
        self.busy_capture = True
        alt = self.alt_rot
        land = self.landscape
        def job():
            t0 = time.monotonic()
            try:
                im = self.vna.capture(alt_rot=alt, landscape=land)
                ms = int((time.monotonic() - t0) * 1000)
                self.ui_queue.put(("frame", (im, ms)))
            except Exception as e:
                self.ui_queue.put(("cap_err", str(e)))
        threading.Thread(target=job, daemon=True).start()

    def _drain_queue(self):
        latest_frame = None
        try:
            while True:
                kind, val = self.ui_queue.get_nowait()
                if kind == "frame":
                    latest_frame = val
                elif kind == "cap_err":
                    self.busy_capture = False
                    self.fps_lbl.configure(text=f"Ekran okuma hatası: {val}")
                elif kind == "hd_sweep":
                    self._hd_busy = False
                    sm, ms = val
                    self.last_summary = sm
                    self.hd_panel.set_summary(sm)
                    if self.view_mode == "hd":
                        self.fps_lbl.configure(
                            text=f"Bağlı: {self.vna.port} · HD Vektör tarama ({ms} ms) · {sm['points']} nokta"
                        )
                elif kind == "hd_err":
                    self._hd_busy = False
                    if self.view_mode == "hd":
                        self.fps_lbl.configure(text=f"HD tarama hatası: {val}")
                elif kind == "vbat":
                    self.vbat_lbl.configure(text=val)
                elif kind == "models_ok":
                    self.fetch_mod_btn.configure(state="normal", text="Modelleri Çek")
                    self.model_combo["values"] = val
                    if val:
                        self._set_ai_text(f"#MODELLER ÇEKİLDİ\n{len(val)} güncel model listede seçime hazır:\n" + ", ".join(val[:15]))
                elif kind == "models_err":
                    self.fetch_mod_btn.configure(state="normal", text="Modelleri Çek")
                    self._set_ai_text(f"Model listesi alınamadı:\n{val}", is_err=True)
                elif kind == "ai_ok":
                    self.ai_btn.configure(state="normal", text="🤖 Canlı Ölçümü AI ile Yorumla")
                    self._set_ai_text(val)
                elif kind == "ai_err":
                    self.ai_btn.configure(state="normal", text="🤖 Canlı Ölçümü AI ile Yorumla")
                    self._set_ai_text(f"AI Hatası:\n{val}", is_err=True)
        except queue.Empty:
            pass
        if latest_frame is not None:
            im, ms = latest_frame
            self.busy_capture = False
            self._show_image(im)
            info = f" · Yanıt: {ms} ms" if ms > 0 else " · Canlı akış"
            self.fps_lbl.configure(text=f"Bağlı: {self.vna.port}{info} · Ekrana tıklayarak kontrol edin")
        self.root.after(25, self._drain_queue)

    def _on_screen_click(self, event):
        if not self.vna.connected:
            return
        im = self.last_img
        if im is not None and self._disp_w > 0 and self._disp_h > 0:
            px = max(0, min(im.width - 1, int(round(event.x * im.width / self._disp_w))))
            py = max(0, min(im.height - 1, int(round(event.y * im.height / self._disp_h))))
        else:
            sc = max(0.5, self._cur_scale)
            px = int(event.x / sc)
            py = int(event.y / sc)
        alt = self.alt_rot
        land = self.landscape
        self.fps_lbl.configure(text=f"Dokunuldu: ({px}, {py})...")
        if self.vna._streaming:
            try:
                self.vna.tap_screen_fast(px, py, alt_rot=alt, landscape=land)
            except Exception as e:
                self.fps_lbl.configure(text=f"Tıklama hatası: {e}")
        else:
            def job():
                try:
                    self.vna.tap_screen_fast(px, py, alt_rot=alt, landscape=land)
                    time.sleep(0.08)
                    im = self.vna.capture(alt_rot=alt, landscape=land)
                    self.ui_queue.put(("frame", (im, 0)))
                except Exception as e:
                    self.ui_queue.put(("cap_err", str(e)))
            threading.Thread(target=job, daemon=True).start()

    def _toggle_rot(self):
        self.rot_mode = (self.rot_mode + 1) & 3
        self.landscape = bool(self.rot_mode & 2)
        self.alt_rot = bool(self.rot_mode & 1)
        self.vna.is_landscape = self.landscape
        self.rot_btn.configure(text="Yön: " + ("Dikey", "Dikey Ters", "Yatay", "Yatay Ters")[self.rot_mode])
        self._draw_ports_bar(self.landscape, self._cur_scale)
        self._trigger_capture()

    def _open_compare(self):
        def fetch_cb():
            if not self.vna.connected:
                raise RuntimeError("Canlı tarama için önce NanoVNA-H4'e bağlanın.")
            freqs, s11 = self.vna.fetch_sweep()
            sm = analyze_s11(freqs, s11)
            self.last_summary = sm
            return sm
        cw = CompareS1PWindow(self.root, fetch_live_cb=fetch_cb)
        if self.last_summary:
            cw.add_trace("Son Ölçüm", self.last_summary)
        elif self.vna.connected:
            try:
                cw._add_live()
            except Exception:
                pass

    def _export_report(self):
        summary = self.last_summary
        if summary is None:
            if not self.vna.connected:
                messagebox.showwarning("Veri Yok", "Rapor oluşturmak için NanoVNA-H4 bağlı olmalı veya önce bir ölçüm alınmalıdır.")
                return
            try:
                freqs, s11 = self.vna.fetch_sweep()
                summary = analyze_s11(freqs, s11)
                self.last_summary = summary
            except Exception as e:
                messagebox.showerror("Tarama Hatası", str(e))
                return
        if not summary:
            messagebox.showwarning("Veri Yok", "Geçerli S11 tarama verisi alınamadı.")
            return
        path = filedialog.asksaveasfilename(
            defaultextension=".html",
            filetypes=[("HTML / Yazdırılabilir PDF Rapor", "*.html")],
            initialfile=f"nanovna-rf-rapor-{time.strftime('%Y%m%d-%H%M%S')}.html",
        )
        if not path:
            return
        ai_txt = self.last_ai_text or self.ai_out.get("1.0", "end").strip()
        html_doc = generate_html_report(summary, self.last_img, ai_txt)
        with open(path, "w", encoding="utf-8") as f:
            f.write(html_doc)
        if messagebox.askyesno("Rapor Oluşturuldu", f"RF Test Raporu kaydedildi:\n{path}\n\nTarayıcıda açıp tek tıkla PDF kaydetmek ister misiniz?"):
            webbrowser.open("file:///" + os.path.abspath(path).replace("\\", "/"))

    def _toggle_pause(self):
        if not self.vna.connected:
            return
        self.paused = not self.paused
        cmd = "pause" if self.paused else "resume"
        self.pause_btn.configure(text="▶ Devam Et" if self.paused else "⏸ Duraklat")
        threading.Thread(target=lambda: self.vna.command(cmd), daemon=True).start()

    def _enter_dfu(self):
        if not self.vna.connected:
            return
        if not messagebox.askyesno("DFU Modu", "NanoVNA-H4 yazılım güncelleme (DFU) moduna alınsın mı?"):
            return
        try:
            self.vna.command("reset dfu", timeout=0.6)
        except Exception:
            pass
        self._toggle_connect()
        messagebox.showinfo("DFU Modu", "Cihaz DFU moduna geçti (ekran kararır).")

    def _save_png(self):
        if self.last_img is None:
            return
        path = filedialog.asksaveasfilename(
            defaultextension=".png",
            filetypes=[("PNG Resmi", "*.png")],
            initialfile=f"nanovna-h4-{time.strftime('%Y%m%d-%H%M%S')}.png",
        )
        if path:
            self.last_img.save(path)
            messagebox.showinfo("Kaydedildi", f"Ekran görüntüsü kaydedildi:\n{path}")

    def _export_s11(self):
        if not self.vna.connected:
            messagebox.showwarning("Bağlı Değil", "Önce NanoVNA-H4'e bağlanın.")
            return
        path = filedialog.asksaveasfilename(
            defaultextension=".s1p",
            filetypes=[("Touchstone S1P", "*.s1p"), ("CSV Tablo", "*.csv")],
            initialfile=f"nanovna-s11-{time.strftime('%Y%m%d-%H%M%S')}.s1p",
        )
        if not path:
            return
        try:
            freqs, s11 = self.vna.fetch_sweep()
            summary = analyze_s11(freqs, s11)
            if not summary:
                raise RuntimeError("Tarama verisi alınamadı.")
            if path.lower().endswith(".csv"):
                with open(path, "w", encoding="utf-8") as f:
                    f.write("Freq_Hz,Freq_MHz,S11_Re,S11_Im,SWR,R_Ohm,X_Ohm,ReturnLoss_dB\n")
                    for freq, re, im, swr, r, x, rl in summary["rows"]:
                        f.write(f"{freq},{freq/1e6:.6f},{re:.6f},{im:.6f},{swr:.3f},{r:.2f},{x:.2f},{rl:.2f}\n")
            else:
                with open(path, "w", encoding="utf-8") as f:
                    f.write("! NanoVNA-H4 DipStick-TR PC Studio\n# HZ S RI R 50\n")
                    for freq, re, im, *_ in summary["rows"]:
                        f.write(f"{freq} {re:.6f} {im:.6f}\n")
            messagebox.showinfo("Kaydedildi", f"{summary['points']} noktalı ölçüm kaydedildi:\n{path}")
        except Exception as e:
            messagebox.showerror("Dışa Aktarma Hatası", str(e))

    def _apply_preset(self, code: str):
        gem_ep = "https://generativelanguage.googleapis.com/v1beta/models"
        presets = {
            "g25": ("gemini", "gemini-2.5-flash", gem_ep),
            "g4c": ("gemini", "gemini-4-carbon", gem_ep),
            "g4n": ("gemini", "gemini-4-neon", gem_ep),
            "g38": ("gemini", "gemini-3.8-flash", gem_ep),
            "groq": ("openai", "llama-3.3-70b-versatile", "https://api.groq.com/openai/v1/chat/completions"),
            "openai": ("openai", "gpt-4o-mini", "https://api.openai.com/v1/chat/completions"),
            "ollama": ("ollama", "qwen2.5:7b", "http://127.0.0.1:11434/api/chat"),
            "webhook": ("webhook", "nanovna-hook", "https://your-n8n-host/webhook/nanovna-ai"),
        }
        p, m, e = presets[code]
        self.prov_var.set(p)
        self.model_var.set(m)
        self.ep_var.set(e)

    def _collect_ai_cfg(self) -> dict:
        self.cfg["prov"] = self.prov_var.get().strip()
        self.cfg["model"] = self.model_var.get().strip()
        self.cfg["endpoint"] = self.ep_var.get().strip()
        self.cfg["apikey"] = self.key_var.get().strip()
        self.cfg["send_image"] = bool(self.img_var.get())
        return dict(self.cfg)

    def _save_ai_form(self):
        self._collect_ai_cfg()
        self._save_cfg()
        self._set_ai_text("#AYARLAR KAYDEDİLDİ\nAI sağlayıcı ayarlarınız kalıcı olarak kaydedildi.")

    def _fetch_models(self):
        c = self._collect_ai_cfg()
        self.fetch_mod_btn.configure(state="disabled", text="Çekiliyor...")
        def job():
            try:
                mods = fetch_provider_models(c)
                self.ui_queue.put(("models_ok", mods))
            except Exception as e:
                self.ui_queue.put(("models_err", str(e)))
        threading.Thread(target=job, daemon=True).start()

    def _run_ai(self):
        if not self.vna.connected:
            messagebox.showwarning("Bağlı Değil", "Önce USB üzerinden NanoVNA-H4'e bağlanın.")
            return
        c = self._collect_ai_cfg()
        self._save_cfg()
        self.ai_btn.configure(state="disabled", text="⏳ Ölçüm okunuyor & AI yorumluyor...")
        self._set_ai_text("#ANALİZ BAŞLATILDI\nNanoVNA-H4'ten canlı S11 verisi ve ekran görüntüsü alınıyor...")
        alt = self.alt_rot

        def job():
            try:
                freqs, s11 = self.vna.fetch_sweep()
                summary = analyze_s11(freqs, s11)
                if not summary:
                    raise RuntimeError("Cihazdan geçerli S11 tarama verisi okunamadı.")
                self.last_summary = summary
                img = self.vna.capture(alt_rot=alt, landscape=self.landscape) if c.get("send_image") else None
                if img is not None:
                    self.ui_queue.put(("frame", (img, 0)))
                reply = query_ai_pc(c, summary, img)
                self.last_ai_text = reply
                hdr = (
                    f"#ÖLÇÜM ÖZETİ ({summary['f0_mhz']:.3f}–{summary['f1_mhz']:.3f} MHz)\n"
                    f"En iyi SWR: {summary['best_swr']:.2f} @ {summary['best_f_mhz']:.3f} MHz | "
                    f"Z = {summary['best_r']:.1f} {summary['best_x']:+.1f}j ohm | "
                    f"2:1 BW: {summary['bw_khz']:.0f} kHz\n\n"
                )
                self.ui_queue.put(("ai_ok", hdr + reply))
            except Exception as e:
                self.ui_queue.put(("ai_err", str(e)))
        threading.Thread(target=job, daemon=True).start()

    def _copy_ai(self):
        txt = self.ai_out.get("1.0", "end").strip()
        if txt:
            self.root.clipboard_clear()
            self.root.clipboard_append(txt)

    def _on_close(self):
        self.vna.disconnect()
        self.root.destroy()


if __name__ == "__main__":
    if sys.platform == "win32":
        try:
            import ctypes
            # Enable Per-Monitor DPI Awareness v2 so Windows never blur-stretches the app on 125%/150%/200% displays
            try:
                ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
            except Exception:
                ctypes.windll.shcore.SetProcessDpiAwareness(1)
            ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID("NanoVNA.DipStickTR.PCStudio.2.0")
        except Exception:
            pass
    if "--self-test" in sys.argv:
        root = tk.Tk()
        root.withdraw()
        NanoVNAPCApp._refresh_ports = lambda self, auto_connect=False: None
        app = NanoVNAPCApp(root)
        root.update_idletasks()
        assert app._disp_w > 0 and app._disp_h > 0
        # Verify Sharp-Bilinear & HD Vector panel redraw
        test_im = Image.new("RGB", (480, 320), (10, 20, 30))
        up = upscale_crisp(test_im, 1315, 877, sharp=True)
        assert up.size == (1315, 877)
        sm = analyze_s11([144e6, 145e6, 146e6], [(0.2, 0.1), (0.04, 0.0), (-0.1, -0.2)])
        app._set_view_mode("hd")
        app.hd_panel.set_summary(sm)
        app.hd_panel.set_layout("swr_rl")
        app.hd_panel.set_layout("smith")
        app.hd_panel.set_layout("swr_smith")
        app._set_view_mode("screen")
        root.destroy()
        sys.exit(0)
    root = tk.Tk()
    app = NanoVNAPCApp(root)
    root.lift()
    root.attributes("-topmost", True)
    root.after(400, lambda: root.attributes("-topmost", False))
    root.mainloop()
