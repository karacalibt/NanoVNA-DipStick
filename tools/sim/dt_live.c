// Interactive live DLL wrapper for the NanoVNA-H4 DipStick Turkish firmware.
// Exports C functions so tools/sim/live_sim.py can display and drive the real
// firmware UI in real time on Windows.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>
#include <complex.h>
#include <stddef.h>

#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT
#endif

typedef uint32_t freq_t;
typedef uint32_t systime_t;
#define SWEEP_POINTS_MAX 201
#define SAVEAREA_MAX 7
#define TRACES_MAX 4
#define LCD_WIDTH 480
#define LCD_HEIGHT 320
#define SPI_BUFFER_SIZE 2048
#define INFINITY_F INFINITY
#define vna_isinff(x) isinf(x)
#define vna_sqrtf(x) sqrtf(x)
#define MS2ST(ms) ((systime_t)(ms))
#define __DT_ANALYZER__
#define __DT_UI__
#define __LCD_BRIGHTNESS__
enum { ST_START, ST_STOP, ST_CENTER, ST_SPAN, ST_CW };
#define SWEEP_POINTS_MIN 21
#define FREQUENCY_MIN 600
#define FREQUENCY_MAX 2700000000U
enum { TRC_LOGMAG = 0, TRC_SMITH = 3, TRC_SWR = 6, TRC_R = 9, TRC_X = 10 };
#define MEASURE_NONE 0
#define MEASURE_DT_ANALYZER 7
#define MEASURE_UPD_SWEEP 1
#define CALSTAT_APPLY 0x100
#define CAL_LOAD 0
#define CAL_OPEN 1
#define CAL_SHORT 2
#define CAL_THRU 3
#define CAL_ISOLN 4
#define CALSTAT_ED 0x01
#define CALSTAT_ES 0x20
#define CALSTAT_ER 0x40
#define REDRAW_PLOT 0x01
#define REDRAW_ALL  0x02
#define UI_NORMAL 0
#define OP_LEVER 1
#define OP_TOUCH 2
#define EVT_BUTTON_SINGLE_CLICK 0x01
#define EVT_BUTTON_DOWN_LONG    0x04
#define EVT_UP   0x10
#define EVT_DOWN 0x20
#define EVT_TOUCH_NONE     0
#define EVT_TOUCH_DOWN     1
#define EVT_TOUCH_PRESSED  2
#define EVT_TOUCH_RELEASED 3
#define BUTTON_UP   1
#define BUTTON_DOWN 2
#define BUTTON_PUSH 4
#define VNA_MODE(x) 0

typedef struct { freq_t lo, hi; const char *name; } dt_band_t;
#define DT_BAND_COUNT     24
#define DT_BAND_HF_FIRST    0
#define DT_BAND_VU_FIRST   10
#define DT_BAND_LORA_FIRST 16
#define DT_BAND_SVC_FIRST  19
enum { DT_MODE_BAND = 0, DT_MODE_CW, DT_MODE_DIGI, DT_MODE_SSB, DT_MODE_AM, DT_MODE_FM, DT_MODE_COUNT };
enum { DT_ITU_R1 = 1, DT_ITU_R2 = 2, DT_ITU_R3 = 3 };
typedef struct { uint8_t flags, stamp; float swr, r, x; freq_t f_dip, bw_lo, bw_hi; } dt_result_t;
extern const dt_band_t dt_bands[DT_BAND_COUNT];
extern int8_t dt_mode;
extern int8_t dt_itu;
freq_t dt_band_lo(int b);
freq_t dt_band_hi(int b);
freq_t dt_band_center(int b);

typedef struct {
  freq_t _cal_frequency0, _cal_frequency1, _frequency0, _frequency1;
  uint16_t _cal_status, _sweep_points, _cal_sweep_points;
  uint8_t _reserved;
  float _cal_data[5][SWEEP_POINTS_MAX][2];
} properties_t;
#define DT_CAL_IMPORTED 0xD1
#define DT_CAL_FROM_SD  0xD2
#define DT_CAL_STARTER  0xD3
#define DT_LOG(...) do {} while (0)
static struct { uint8_t _reserved; float _cal_data[5][SWEEP_POINTS_MAX][2]; } current_props;
static int dt_import_old_cal(void) { return 0; }

static struct { uint8_t _reserved[4]; uint8_t _brightness; uint8_t _band_mode; } config = {{0}, 80, 1};
static void si5351_set_band_mode(uint16_t t) { (void)t; }
static properties_t slots[SAVEAREA_MAX]; static bool slot_used[SAVEAREA_MAX];
static uint16_t cal_status; static freq_t cal_frequency0, cal_frequency1; static uint16_t cal_sweep_points;
static float cal_data[5][SWEEP_POINTS_MAX][2];
static freq_t frequency0 = 50000, frequency1 = 900000000; static int sweep_points = 101;
static float measured[2][SWEEP_POINTS_MAX][2];
static struct { bool enabled; int type; } trace[TRACES_MAX] = {{true, 0}, {true, 0}, {false, 0}, {false, 0}};
static int ui_mode = UI_NORMAL, measure_mode, rotation;
static uint16_t last_button, operation_requested;
static systime_t sim_now = 1000;
static uint16_t spi_buffer[SPI_BUFFER_SIZE];
bool dt_need_s21 = false;
bool dt_rx_only_mode = false;
static uint8_t fb[480 * 480 * 3];

static systime_t chVTGetSystemTimeX(void) { return sim_now; }
static void chThdSleepMilliseconds(int ms) { sim_now += ms; }
static freq_t getFrequency(int i) { return frequency0 + (uint64_t)(frequency1 - frequency0) * i / (sweep_points - 1); }
static freq_t getFrequencyStep(void) { return (frequency1 - frequency0) / (sweep_points - 1); }
static freq_t get_sweep_frequency(int t) { return t == ST_CENTER ? frequency0 / 2 + frequency1 / 2 : t == ST_START ? frequency0 : frequency1; }
static float linear(const float *v) { return sqrtf(v[0] * v[0] + v[1] * v[1]); }
#define VNA_PI 3.14159265358979323846f
#define vna_atan2f atan2f
static inline void vna_sincosf(float a, float *sn, float *cs) { a *= 2 * VNA_PI; *sn = sinf(a); *cs = cosf(a); }
#define vna_log10f_x_10(x) (10.0f * log10f(x))
typedef struct { uint8_t flags; float delay; float loss_lo, loss_hi; freq_t f_lo, f_hi; } dt_cable_t;
#define DT_CABLE_VALID   0x01
#define DT_CABLE_SHORT   0x02
#define DT_CABLE_LOADED  0x04
#define DT_CABLE_ALIAS   0x08
#define DT_CFG_FLAGS_RAW  config._reserved[1]
#define DT_FLAG_Z75       0x10
float dt_port_z(void);
static void dt_rereference(const float *v, float *o);
static float swr(int i, const float *v) { (void)i; float g[2]; dt_rereference(v, g); float x = linear(g); return x > 0.99f ? INFINITY : (1 + x) / (1 - x); }
static float resistance(int i, const float *v) { (void)i; float complex g = v[0] + I * v[1]; return crealf(50 * (1 + g) / (1 - g)); }
static float reactance(int i, const float *v) { (void)i; float complex g = v[0] + I * v[1]; return cimagf(50 * (1 + g) / (1 - g)); }
static void set_trace_type(int t, int ty, int ch) { (void)ch; trace[t].type = ty; }
static void set_trace_enable(int t, bool e) { trace[t].enabled = e; }
static void plot_set_measure_mode(int m) { measure_mode = m; }
static void request_to_redraw(int f) { (void)f; }
static const properties_t *get_properties(int id) { return slot_used[id] ? &slots[id] : NULL; }
static bool dt_sweep_fresh;
static void set_sweep_points(int n) { if (n != sweep_points) dt_sweep_fresh = false; sweep_points = n; }
static void set_sweep_frequency(int t, freq_t f) {
  dt_sweep_fresh = false;
  if (t == ST_CW) { frequency0 = frequency1 = f; return; }
  if (t == ST_START) { frequency0 = f; if (frequency1 < f) frequency1 = f; }
  else { frequency1 = f; if (frequency0 > f) frequency0 = f; }
}
static int load_properties(int id) {
  const properties_t *p = &slots[id];
  dt_sweep_fresh = false;
  cal_status = p->_cal_status; cal_frequency0 = p->_cal_frequency0; cal_frequency1 = p->_cal_frequency1;
  cal_sweep_points = p->_cal_sweep_points; frequency0 = p->_frequency0; frequency1 = p->_frequency1; sweep_points = p->_sweep_points;
  current_props._reserved = p->_reserved;
  return 0;
}
static bool caldata_verify(int id) { return slot_used[id]; }
static int caldata_save(int id) {
  slots[id] = (properties_t){cal_frequency0, cal_frequency1, frequency0, frequency1, cal_status, sweep_points, cal_sweep_points, current_props._reserved};
  memcpy(slots[id]._cal_data, cal_data, sizeof cal_data);
  slot_used[id] = true;
  return 0;
}
static int adc_vbat_read(void) { return 3980; }
static int config_save(void) { return 0; }
static void lcd_set_rotation(uint8_t r) { rotation = r; }
static void lcd_set_flip(bool f) { rotation = f ? 2 : 0; }
static void lcd_setBrightness(int b) { (void)b; }
static void ui_mode_normal(void) { ui_mode = UI_NORMAL; }
void dt_ui_landscape(bool on);
static void ui_touch_cal_exec(void) { dt_ui_landscape(true); dt_ui_landscape(false); }
extern int dt_gfx_w, dt_gfx_h;
static void lcd_bulk(int x, int y, int w, int h) {
  for (int r = 0; r < h; r++)
    for (int c = 0; c < w; c++) {
      uint16_t v = spi_buffer[r * w + c]; v = (uint16_t)((v >> 8) | (v << 8));
      int idx = ((y + r) * dt_gfx_w + (x + c)) * 3;
      fb[idx + 0] = ((v >> 11) & 31) * 255 / 31;
      fb[idx + 1] = ((v >> 5) & 63) * 255 / 63;
      fb[idx + 2] = (v & 31) * 255 / 31;
    }
}

enum { PART_ANTENNA, PART_OPEN, PART_SHORT, PART_LOAD, PART_NOTHING, PART_CABLE };
static double cab_len = 10, cab_vf = 0.78, cab_end = 1, cab_k = 0.05, cab_z0 = 50;
static int attached = PART_ANTENNA;
static struct { double fr, rr, q; } res[4] = {{14.05e6, 60, 12}};
static int n_res = 1;

static double complex antenna_gamma(double f) {
  double complex y = 0;
  for (int k = 0; k < n_res; k++)
    y += 1.0 / (res[k].rr + I * res[k].rr * res[k].q * (f / res[k].fr - res[k].fr / f));
  double complex z = 1.0 / y;
  return (z - 50) / (z + 50);
}
static double complex part_gamma(int part, double f) {
  switch (part) {
    case PART_OPEN: case PART_NOTHING: return 1;
    case PART_SHORT: return -1;
    case PART_LOAD: return 0;
    case PART_CABLE: {
      double loss_db = cab_k * sqrt(f / 1e6) * cab_len / 10;
      if (cab_z0 != 50 && (cab_end == 1 || cab_end == -1)) {
        double complex gl = loss_db / 8.686 + I * (2 * M_PI * f * cab_len / (cab_vf * 299792458.0));
        double complex t = ctanh(gl), zin = cab_end > 0 ? cab_z0 / t : cab_z0 * t;
        return (zin - 50) / (zin + 50);
      }
      return cab_end * pow(10, -2 * loss_db / 20) * cexp(-I * (4 * M_PI * f * cab_len / (cab_vf * 299792458.0)));
    }
  }
  return antenna_gamma(f);
}
static double complex raw_reading(int part, double f) {
  return 0.93 * part_gamma(part, f) * cexp(-I * 2 * M_PI * f * 1.2e-9) + 0.02;
}
static void sim_sweep(void) {
  double fc = 0.5 * ((double)frequency0 + (double)frequency1);
  double bw = 0.28 * ((double)frequency1 - (double)frequency0);
  if (bw < 1e4) bw = 1e4;
  for (int i = 0; i < sweep_points; i++) {
    double f = getFrequency(i);
    double complex g = (cal_status & CALSTAT_APPLY) ? part_gamma(attached, f) : raw_reading(attached, f);
    measured[0][i][0] = creal(g); measured[0][i][1] = cimag(g);
    double complex s21;
    if (dt_rx_only_mode) {
      static const double pf[] = { 145.50e6, 144.80e6, 145.60e6, 144.30e6, 433.9212e6, 446.05625e6, 868.30e6 };
      static const double pl[] = { -38.5, -54.0, -61.5, -74.0, -23.4, -44.0, -48.0 };
      double rbw = ((double)frequency1 - (double)frequency0) / 80.0;
      if (rbw < 4000.0) rbw = 4000.0;
      double pwr = pow(10.0, (-98.0 + ((i * 37 + 13) % 7 - 3) * 0.8) / 10.0);
      for (int c = 0; c < 7; c++) {
        double d = (f - pf[c]) / rbw;
        if (d > -6.0 && d < 6.0) pwr += pow(10.0, pl[c] / 10.0) * exp(-d * d * 2.5);
      }
      double dbm = 10.0 * log10(pwr);
      s21 = pow(10.0, (dbm + 42.0) / 20.0);
    } else {
      double u = 2.0 * (f - fc) / bw;
      s21 = (0.88 / sqrt(1.0 + pow(u, 6))) * cexp(I * (-atan(u * 2.0)));
    }
    measured[1][i][0] = creal(s21); measured[1][i][1] = cimag(s21);
  }
}
static void cal_collect(int type) {
  if (cal_frequency0 != frequency0 || cal_frequency1 != frequency1 || cal_sweep_points != sweep_points) {
    cal_status = 0; cal_frequency0 = frequency0; cal_frequency1 = frequency1; cal_sweep_points = sweep_points;
  }
  for (int i = 0; i < sweep_points; i++) {
    double complex g = raw_reading(attached, getFrequency(i));
    cal_data[type][i][0] = creal(g); cal_data[type][i][1] = cimag(g);
  }
  sim_now += 400;
}
static void cal_done(void) { cal_status |= CALSTAT_APPLY; }
static void dt_sweep_now(freq_t lo, freq_t hi, uint16_t points) {
  set_sweep_points(points); set_sweep_frequency(ST_START, lo); set_sweep_frequency(ST_STOP, hi); sim_sweep();
}

static uint16_t q_btn, q_release;
static int q_touch_x = -1, q_touch_y = -1, q_touch_phase;
static int get_buttons(void) { return 0; }
static systime_t last_button_down_ticks;
static uint16_t btn_check(void) { uint16_t v = q_btn; q_btn = 0; return v; }
static uint16_t btn_wait_release(void) { return q_release; }
static bool dt_console_waiting(void) { return false; }
static int touch_check(void) {
  if (q_touch_phase == 1) { q_touch_phase = 2; return EVT_TOUCH_PRESSED; }
  if (q_touch_phase == 2) { q_touch_phase = 0; return EVT_TOUCH_RELEASED; }
  return EVT_TOUCH_NONE;
}
static void touch_position(int *x, int *y) { *x = q_touch_x; *y = q_touch_y; }

// Simulated ESP32-C3 UART bridge for the interactive live simulator
static int live_ai_mode;           // 0 connected (mock AI), 1 disconnected
static char live_ai_lines[16][160];
static int live_ai_n, live_ai_i;

static void live_ai_push(const char *s) {
  if (live_ai_n < 16) {
    strncpy(live_ai_lines[live_ai_n], s, 159);
    live_ai_lines[live_ai_n][159] = 0;
    live_ai_n++;
  }
}

static void sim_ai_cmd(const char *cmd) {
  live_ai_n = live_ai_i = 0;
  if (live_ai_mode == 1) return;   // simulate disconnected ESP32-C3
  if (strncmp(cmd, "@WIFI", 5) == 0) {
    live_ai_push("@AP");
    live_ai_push("#WI-FI AYAR PANELİ AÇIK");
    live_ai_push("Ağ adı (SSID): NanoVNA-AI");
    live_ai_push("Panel adresi: http://192.168.4.1");
    live_ai_push("#KULLANIM");
    live_ai_push("Telefon veya PC ile ağa bağlanıp Wi-Fi, Gemini, OpenAI, Groq, Ollama veya Webhook ayarlarını yapın.");
    live_ai_push("#RF SESSİZ MOD");
    live_ai_push("Ayar bitince AP KAPAT tuşuna basın: Wi-Fi kapanır ve ölçümlerde parazit oluşmaz.");
    live_ai_push("@END");
    return;
  }
  if (strncmp(cmd, "@OFF", 4) == 0) {
    live_ai_push("@BYE");
    return;
  }
  if (strncmp(cmd, "@AI ", 4) == 0) {
    live_ai_push("@STAT Wi-Fi bağlanıyor...");
    live_ai_push("@STAT Gemini AI analiz ediyor...");
    live_ai_push("@OK");
    // Parse basic measurement info from payload so response reflects the live measurement
    const char *a = strstr(cmd, " A:");
    const char *c = strstr(cmd, " C:");
    char buf[160];
    if (a) {
      char band[24] = "?", mode[24] = "?";
      uint32_t blo=0, bhi=0, f0=0, f1=0, ft=0, fd=0, bw=0, fl=0;
      float tswr=0, tr=0, tx=0, bswr=0, dr=0, dx=0, elo=0, ehi=0;
      if (sscanf(a + 3, "%23[^;];%23[^;];%u,%u,%u,%u,%u,%u,%u,%u;%f,%f,%f,%f,%f,%f,%f,%f",
                 band, mode, &blo, &bhi, &f0, &f1, &ft, &fd, &bw, &fl,
                 &tswr, &tr, &tx, &bswr, &dr, &dx, &elo, &ehi) >= 16) {
        live_ai_push("#GENEL DEĞERLENDİRME");
        snprintf(buf, sizeof buf, "%s (%s) hedef %.3f MHz'de SWR %.2f, en iyi SWR %.2f (%.3f MHz). %s",
                 band, mode, ft / 1000.0, tswr, bswr, fd / 1000.0,
                 tswr <= 1.5f ? "Uyum çok iyi, güvenle çıkış yapılabilir." :
                 tswr <= 2.2f ? "Kabul edilebilir düzeyde; ince ayar iyileştirme sağlar." :
                                "SWR yüksek, gönderme öncesi anten veya tuner ayarı önerilir.");
        live_ai_push(buf);
        live_ai_push("#EMPEDANS ANALİZİ");
        snprintf(buf, sizeof buf, "Hedefte R = %.1f ohm, X = %+.1f ohm. %s",
                 tr, tx,
                 tx > 15.0f ? "Pozitif reaktans (endüktif): anten bu frekans için biraz uzun." :
                 tx < -15.0f ? "Negatif reaktans (kapasitif): anten bu frekans için biraz kısa." :
                               "Reaktans düşük; anten rezonansa oldukça yakın.");
        live_ai_push(buf);
        live_ai_push("#AYAR ÖNERİSİ");
        if (fd > 0 && ft > 0 && fd < ft - 30)
          live_ai_push("Rezonans hedefin altında. Anten kollarını her iki uçtan azar azar kısaltıp yeniden tarayın.");
        else if (fd > 0 && ft > 0 && fd > ft + 30)
          live_ai_push("Rezonans hedefin üzerinde. Anten boyunu hafifçe uzatarak veya indüktans ekleyerek çukuru aşağı çekin.");
        else
          live_ai_push("Rezonans noktası hedefe çok yakın. Ek kısaltma veya uzatma gerekmez.");
        live_ai_push("#BANT VE KONNEKTÖR");
        snprintf(buf, sizeof buf, "2:1 SWR genişliği %u kHz (kenarlar: %.2f / %.2f). 1:1 akım balunu ortak mod akımlarını azaltır.",
                 bw, elo, ehi);
        live_ai_push(buf);
      }
    } else {
      live_ai_push("#CANLI ÖLÇÜM YORUMU");
      live_ai_push("Tek frekans ölçümü alındı. En düşük SWR noktası için anten veya tuner ayarını küçük adımlarla değiştirin.");
    }
    if (c) {
      char coax[24] = "?", st[16] = "?";
      float vf=0, len=0, lhf=-1, lvhf=-1;
      if (sscanf(c + 3, "%23[^;];%15[^;];%f,%f,%f,%f", coax, st, &vf, &len, &lhf, &lvhf) >= 4) {
        live_ai_push("#KOAKS KABLO ANALİZİ");
        snprintf(buf, sizeof buf, "%s (VF %.2f): uzunluk %.1f m, uzak uç %s. %s",
                 coax, vf, len, st,
                 !strcmp(st, "SHORT") ? "Kısa devre uyarısı! Bu mesafede konnektör veya kablo ezilmesi olabilir." :
                                        "Hat sürekliliği normal görünüyor.");
        live_ai_push(buf);
      }
    }
    live_ai_push("@END");
  }
}

static int sim_ai_readline(char *buf, int max, int timeout_ms) {
  (void)timeout_ms;
  if (live_ai_i >= live_ai_n) return -1;
  strncpy(buf, live_ai_lines[live_ai_i++], (size_t)(max - 1));
  buf[max - 1] = 0;
  return (int)strlen(buf);
}

#define DT_RESULTS_SIZE 0x800
static uint16_t fake_flash[DT_RESULTS_SIZE / 2];
static void sim_flash_write(const void *buf) { memcpy(fake_flash, buf, DT_RESULTS_SIZE); }
#define DT_SAVED_AREA ((const dt_saved_t *)fake_flash)
#define DT_SAVED_WRITE(buf) sim_flash_write(buf)
#define main dt_unused_main
#include "../../vna_modules/dt_analyzer.c"
#include "../../vna_modules/dt_ui.c"
#undef main

static void loop_once(void) {
  sim_sweep();
  dt_sweep_fresh = true;
  dt_ui_draw(REDRAW_PLOT);
  sim_now += 200;
}

EXPORT void live_init(void) {
  memset(fake_flash, 0xFF, sizeof fake_flash);
  memset(slots, 0, sizeof slots);
  memset(slot_used, 0, sizeof slot_used);
  memset(&U, 0, sizeof U);
  config._reserved[0] = 0;
  config._reserved[1] = DT_FLAG_METRES;  // Start in metres for Turkish users in live preview
  config._reserved[2] = DT_BAND_ITU1;    // Start in ITU Region 1 (Turkey) in live preview
  config._brightness = 80;
  config._band_mode = 1;
  dt_band = -1;
  attached = PART_ANTENNA;
  n_res = 1; res[0].fr = 14.05e6; res[0].rr = 60; res[0].q = 12;
  dt_ui_start();
  loop_once();
}

EXPORT void live_quick_cal(void) {
  int saved_part = attached;
  uint8_t saved_view = U.view, saved_sel = U.sel;
  for (int r = 0; r < DT_CAL_PRESETS; r++) {
    dt_cal_begin(r);
    attached = PART_OPEN;  cal_collect(CAL_OPEN);
    attached = PART_SHORT; cal_collect(CAL_SHORT);
    attached = PART_LOAD;  cal_collect(CAL_LOAD);
    cal_done();
    current_props._reserved = 0;
    caldata_save(dt_cal_ranges[r].slot);
  }
  attached = saved_part;
  if (dt_band >= 0) dt_select_band(dt_band);
  else { int s = dt_any_cal_slot(); if (s >= 0) load_properties(s); }
  dt_go(saved_view == V_CAL_STEP || saved_view == V_CAL_DONE ? V_MENU : saved_view, saved_sel);
  loop_once();
}

EXPORT const uint8_t *live_fb(void) { return fb; }
EXPORT int live_w(void) { return dt_gfx_w; }
EXPORT int live_h(void) { return dt_gfx_h; }

EXPORT void live_tick(void) { loop_once(); }

EXPORT void live_tap(int x, int y) {
  if (x < 0 || x >= dt_gfx_w || y < 0 || y >= dt_gfx_h) return;
  if (DT_IS_LAND) {
    if (DT_CFG_FLAGS & DT_FLAG_ROT_ALT) { q_touch_x = LCD_WIDTH - 1 - x; q_touch_y = LCD_HEIGHT - 1 - y; }
    else                                { q_touch_x = x;                 q_touch_y = y; }
  } else if (DT_CFG_FLAGS & DT_FLAG_ROT_ALT) { q_touch_x = LCD_WIDTH - 1 - y; q_touch_y = x; }
  else                                       { q_touch_x = y; q_touch_y = LCD_HEIGHT - 1 - x; }
  q_touch_phase = 1;
  operation_requested |= OP_TOUCH;
  dt_ui_input();
  loop_once();
}

EXPORT void live_jog(int dir) {
  q_btn = dir > 0 ? EVT_UP : EVT_DOWN;
  operation_requested |= OP_LEVER;
  dt_ui_input();
  loop_once();
}

EXPORT void live_push(void) {
  q_btn = EVT_BUTTON_SINGLE_CLICK;
  q_release = EVT_BUTTON_SINGLE_CLICK;
  operation_requested |= OP_LEVER;
  dt_ui_input();
  loop_once();
}

EXPORT void live_long_push(void) {
  q_btn = EVT_BUTTON_SINGLE_CLICK;
  q_release = EVT_BUTTON_DOWN_LONG;
  operation_requested |= OP_LEVER;
  dt_ui_input();
  loop_once();
}

EXPORT void live_set_ai_mode(int mode) {
  live_ai_mode = mode ? 1 : 0;
}

EXPORT void live_set_load(int mode) {
  switch (mode) {
    case 0: // 20m dipol
      attached = PART_ANTENNA; n_res = 1;
      res[0].fr = 14.05e6; res[0].rr = 60; res[0].q = 12;
      break;
    case 1: // Cok bantli anten (40m, 20m, 15m, 2m)
      attached = PART_ANTENNA; n_res = 4;
      res[0].fr = 7.10e6;   res[0].rr = 55; res[0].q = 14;
      res[1].fr = 14.20e6;  res[1].rr = 65; res[1].q = 14;
      res[2].fr = 21.30e6;  res[2].rr = 70; res[2].q = 14;
      res[3].fr = 145.50e6; res[3].rr = 52; res[3].q = 16;
      break;
    case 2: attached = PART_OPEN; break;
    case 3: attached = PART_SHORT; break;
    case 4: attached = PART_LOAD; break;
    case 5: attached = PART_CABLE; cab_len = 10.0; cab_vf = 0.78; cab_end = 1; cab_k = 0.05; cab_z0 = 50; break;
    case 6: attached = PART_CABLE; cab_len = 10.0; cab_vf = 0.78; cab_end = -1; cab_k = 0.05; cab_z0 = 50; break;
    case 7: attached = PART_NOTHING; break;
  }
  loop_once();
}
