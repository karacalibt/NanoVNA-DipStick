import ctypes
import os
import sys
import tkinter as tk
from PIL import Image, ImageTk

HERE = os.path.dirname(os.path.abspath(__file__))
DLL_PATH = os.path.join(HERE, "dt_live.dll")

# Add w64devkit bin directory for MinGW runtime DLLs if needed
TC_BIN = r"C:\Users\User\.gemini\antigravity\scratch\toolchain\w64devkit\bin"
if os.path.isdir(TC_BIN) and hasattr(os, "add_dll_directory"):
    os.add_dll_directory(TC_BIN)

lib = ctypes.CDLL(DLL_PATH)
lib.live_init.restype = None
lib.live_quick_cal.restype = None
lib.live_fb.restype = ctypes.POINTER(ctypes.c_uint8)
lib.live_w.restype = ctypes.c_int
lib.live_h.restype = ctypes.c_int
lib.live_tick.restype = None
lib.live_tap.argtypes = [ctypes.c_int, ctypes.c_int]
lib.live_jog.argtypes = [ctypes.c_int]
lib.live_push.restype = None
lib.live_long_push.restype = None
lib.live_set_load.argtypes = [ctypes.c_int]
lib.live_set_ai_mode.argtypes = [ctypes.c_int]

SCALE = 1.25  # 320x480 -> 400x600 display size (crisp and comfortable)


class NanoVNASimApp:
    def __init__(self, root: tk.Tk):
        self.root = root
        self.root.title("NanoVNA-H4 DipStick Türkçe Simülatör (DT-1.17-test3-TR)")
        self.root.configure(bg="#181a1f")
        self.root.resizable(False, False)

        lib.live_init()
        self.w = lib.live_w()
        self.h = lib.live_h()
        self.dw = int(self.w * SCALE)
        self.dh = int(self.h * SCALE)
        self.fb_ptr = lib.live_fb()
        self.photo = None

        main = tk.Frame(root, bg="#181a1f", padx=16, pady=14)
        main.pack()

        # Left: Handheld NanoVNA-H4 bezel + interactive touchscreen
        device_col = tk.Frame(main, bg="#181a1f")
        device_col.grid(row=0, column=0, sticky="n")

        # Top SMA connectors (PORT 2 left, PORT 1 S11 right - matches arrow!)
        ports = tk.Canvas(device_col, width=self.dw + 20, height=34, bg="#181a1f", highlightthickness=0)
        ports.pack()
        # PORT 2 (left)
        p2x = 10 + int(61 * SCALE)
        ports.create_rectangle(p2x - 10, 6, p2x + 10, 34, fill="#c9a227", outline="#8c6d12", width=2)
        ports.create_rectangle(p2x - 13, 14, p2x + 13, 22, fill="#e0b93b", outline="#8c6d12")
        ports.create_text(p2x + 42, 18, text="PORT 2", fill="#7e8490", font=("Segoe UI", 8, "bold"))
        # PORT 1 (right, S11)
        p1x = 10 + int(281 * SCALE)
        ports.create_rectangle(p1x - 10, 6, p1x + 10, 34, fill="#c9a227", outline="#8c6d12", width=2)
        ports.create_rectangle(p1x - 13, 14, p1x + 13, 22, fill="#e0b93b", outline="#8c6d12")
        ports.create_text(p1x - 54, 18, text="PORT 1 (S11)", fill="#ffd000", font=("Segoe UI", 8, "bold"))

        bezel = tk.Frame(device_col, bg="#0d0e11", bd=10, relief="flat", highlightbackground="#363a45", highlightthickness=2)
        bezel.pack()

        self.screen = tk.Label(bezel, bg="#000000", cursor="hand2", bd=0)
        self.screen.pack()
        self.screen.bind("<Button-1>", self.on_screen_click)

        # Right: Controls panel
        ctrl = tk.Frame(main, bg="#181a1f", padx=18)
        ctrl.grid(row=0, column=1, sticky="ns")

        tk.Label(ctrl, text="NanoVNA-H4 DipStick", bg="#181a1f", fg="#ffd000",
                 font=("Segoe UI", 13, "bold")).pack(anchor="w")
        tk.Label(ctrl, text="Canlı Türkçe Firmware Simülatörü", bg="#181a1f", fg="#9aa1ae",
                 font=("Segoe UI", 9)).pack(anchor="w", pady=(0, 12))

        # Jog controls
        jog_box = tk.LabelFrame(ctrl, text=" Tekerlek (Jog) Kontrolü ", bg="#20232a", fg="#d6dbe5",
                                font=("Segoe UI", 9, "bold"), padx=10, pady=8, bd=1, relief="groove")
        jog_box.pack(fill="x", pady=(0, 12))

        btn_cfg = dict(bg="#2d323d", fg="#f0f2f5", activebackground="#ffd000", activeforeground="#000000",
                       relief="flat", font=("Segoe UI", 9, "bold"), pady=6, cursor="hand2")
        tk.Button(jog_box, text="▲  Yukarı  (↑)", command=lambda: self.do_jog(-1), **btn_cfg).pack(fill="x", pady=2)
        tk.Button(jog_box, text="●  Bas / Seç  (Enter)", command=self.do_push,
                  bg="#ffd000", fg="#000000", activebackground="#ffdf4d", activeforeground="#000000",
                  relief="flat", font=("Segoe UI", 9, "bold"), pady=6, cursor="hand2").pack(fill="x", pady=2)
        tk.Button(jog_box, text="▼  Aşağı  (↓)", command=lambda: self.do_jog(1), **btn_cfg).pack(fill="x", pady=2)
        tk.Button(jog_box, text="↩  Uzun Bas / Geri  (Esc)", command=self.do_long_push, **btn_cfg).pack(fill="x", pady=(6, 2))

        # PORT 1 simulated load selector
        load_box = tk.LabelFrame(ctrl, text=" PORT 1'e Bağlı Parça ", bg="#20232a", fg="#d6dbe5",
                                 font=("Segoe UI", 9, "bold"), padx=10, pady=8, bd=1, relief="groove")
        load_box.pack(fill="x", pady=(0, 12))

        self.load_var = tk.IntVar(value=0)
        loads = [
            (0, "20m Dipol Anten (14.05 MHz)"),
            (1, "Çok Bantlı Anten (40/20/15/2m)"),
            (2, "Kalibrasyon: OPEN (Açık)"),
            (3, "Kalibrasyon: SHORT (Kısa)"),
            (4, "Kalibrasyon: LOAD (50 Ω)"),
            (5, "10m RG-8X Koaks (Açık Uç)"),
            (6, "10m RG-8X Koaks (Kısa Uç)"),
            (7, "Boş (Bağlı Değil)"),
        ]
        for val, text in loads:
            tk.Radiobutton(
                load_box, text=text, variable=self.load_var, value=val,
                command=self.on_load_change,
                bg="#20232a", fg="#e4e7ec", selectcolor="#121418",
                activebackground="#20232a", activeforeground="#ffd000",
                font=("Segoe UI", 9), anchor="w", cursor="hand2"
            ).pack(fill="x", pady=1)

        # ESP32-C3 simulated bridge toggle
        ai_box = tk.LabelFrame(ctrl, text=" ESP32-C3 UART Köprüsü ", bg="#20232a", fg="#d6dbe5",
                               font=("Segoe UI", 9, "bold"), padx=10, pady=6, bd=1, relief="groove")
        ai_box.pack(fill="x", pady=(0, 10))
        self.ai_var = tk.IntVar(value=0)
        for val, text in [(0, "ESP32-C3 Bağlı (Simüle AI)"), (1, "ESP32-C3 Bağlı Değil (Test)")]:
            tk.Radiobutton(
                ai_box, text=text, variable=self.ai_var, value=val,
                command=lambda: lib.live_set_ai_mode(self.ai_var.get()),
                bg="#20232a", fg="#e4e7ec", selectcolor="#121418",
                activebackground="#20232a", activeforeground="#ffd000",
                font=("Segoe UI", 9), anchor="w", cursor="hand2"
            ).pack(fill="x", pady=1)

        # Quick actions
        act_box = tk.LabelFrame(ctrl, text=" Hızlı İşlemler ", bg="#20232a", fg="#d6dbe5",
                                font=("Segoe UI", 9, "bold"), padx=10, pady=8, bd=1, relief="groove")
        act_box.pack(fill="x", pady=(0, 10))
        tk.Button(act_box, text="⚡ Hızlı Kalibre Et (HF+VHF+LoRa)", command=self.do_quick_cal,
                  bg="#1f6f43", fg="#ffffff", activebackground="#2ea05f", activeforeground="#ffffff",
                  relief="flat", font=("Segoe UI", 9, "bold"), pady=6, cursor="hand2").pack(fill="x", pady=2)
        tk.Button(act_box, text="↺ İlk Açılışa Sıfırla", command=self.do_reset, **btn_cfg).pack(fill="x", pady=2)

        tk.Label(ctrl,
                 text="İpucu: Ekrandaki satırlara, tuşlara,\nbaşlıktaki ? simgesine doğrudan tıklayın.\nFare tekerleği ve ok tuşları da çalışır.",
                 bg="#181a1f", fg="#8b92a0", font=("Segoe UI", 8), justify="left").pack(anchor="w", pady=(4, 0))

        # Keyboard & mouse wheel bindings
        root.bind("<Up>", lambda e: self.do_jog(-1))
        root.bind("<Down>", lambda e: self.do_jog(1))
        root.bind("<Return>", lambda e: self.do_push())
        root.bind("<space>", lambda e: self.do_push())
        root.bind("<Escape>", lambda e: self.do_long_push())
        root.bind("<BackSpace>", lambda e: self.do_long_push())
        root.bind("<MouseWheel>", lambda e: self.do_jog(-1 if e.delta > 0 else 1))

        self.refresh()
        self.root.after(250, self.periodic_tick)

    def refresh(self):
        buf = ctypes.string_at(self.fb_ptr, self.w * self.h * 3)
        img = Image.frombytes("RGB", (self.w, self.h), buf)
        if SCALE != 1.0:
            img = img.resize((self.dw, self.dh), Image.Resampling.BILINEAR)
        self.photo = ImageTk.PhotoImage(img)
        self.screen.configure(image=self.photo)

    def periodic_tick(self):
        lib.live_tick()
        self.refresh()
        self.root.after(300, self.periodic_tick)

    def on_screen_click(self, event):
        x = int(event.x / SCALE)
        y = int(event.y / SCALE)
        lib.live_tap(x, y)
        self.refresh()

    def do_jog(self, d):
        lib.live_jog(d)
        self.refresh()

    def do_push(self):
        lib.live_push()
        self.refresh()

    def do_long_push(self):
        lib.live_long_push()
        self.refresh()

    def on_load_change(self):
        lib.live_set_load(self.load_var.get())
        self.refresh()

    def do_quick_cal(self):
        lib.live_quick_cal()
        self.refresh()

    def do_reset(self):
        self.load_var.set(0)
        lib.live_init()
        self.refresh()


if __name__ == "__main__":
    root = tk.Tk()
    app = NanoVNASimApp(root)
    # Bring window to front on launch
    root.lift()
    root.attributes("-topmost", True)
    root.after(400, lambda: root.attributes("-topmost", False))
    root.mainloop()
