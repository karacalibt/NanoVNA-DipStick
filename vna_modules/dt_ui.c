/*
 * Dude Tested full-screen interface (portrait, ports on top).
 *
 * Included at the end of ui.c so it can use the button and touch helpers.
 * Screens are drawn by dt_screens.c from a dt_model_t that this file fills
 * from the live firmware state. On the H4 this is the whole interface: the
 * NanoVNA-D Classic screens are not built (see dt_plot.c).
 *
 * GPL v3 or later, same as NanoVNA-D.
 */
#ifdef __DT_UI__
#include "dt_screens.h"

void lcd_set_rotation(uint8_t r);
void lcd_set_flip(bool flip);
extern bool dt_need_s21;
extern bool dt_rx_only_mode;
#define DT_ROT_PORTRAIT      3     // MADCTL MX: ports on top (H4 turned a quarter turn clockwise)
#define DT_ROT_PORTRAIT_ALT  1     // the other portrait orientation, selectable in Settings
#define DT_ROT_LANDSCAPE     0     // classic H4 landscape: ports on left (480 x 320)
#define DT_ROT_LANDSCAPE_ALT 2     // flipped H4 landscape: ports on right (480 x 320)

// Settings kept in the config's spare bytes, so the config layout does not change
#define DT_CFG_THEME     config._reserved[0]
#define DT_CFG_FLAGS     config._reserved[1]
#define DT_CFG_BAND      config._reserved[2]   // bits 0-4: last band used + 1 (0 = none). Bits 5-6: custom VF. Bit 7: ITU
#define DT_FLAG_ROT_ALT  0x01
#define DT_FLAG_JOG_REV  0x02
#define DT_FLAG_ITU0     0x04      // ITU region bit 0 (was Classic Mode; ignored legacy bit reused)
#define DT_FLAG_IMPORTED 0x08      // stock-layout calibrations already looked for
#define DT_FLAG_METRES   0x20      // Cable Check in metres (default feet)
#define DT_FLAG_VF_CUSTOM 0x40     // Cable Check uses a typed velocity factor, not a coax in the list
#define DT_FLAG_VF_B4    0x80      // custom VF hundredths, bit 4
// Custom velocity factor is 0.00-0.99 (two digits). The config has no spare byte, so the
// hundredths are split across bits that the other settings do not use:
//   bits 0-3  theme high nibble (that nibble is the coax index when custom is off)
//   bit 4     DT_FLAG_VF_B4
//   bit 5     DT_CFG_BAND bit 0x20
//   bit 6     DT_CFG_BAND bit 0x40
// ITU region: FLAGS bit 0x04 + BAND bit 0x80, see dt_itu_load()
#define DT_BAND_MASK     0x1F
#define DT_BAND_VF_MASK  0x60
#define DT_BAND_ITU1     0x80
#define DT_BAND_NUM      (DT_CFG_BAND & DT_BAND_MASK)
#define DT_SET_BAND(n)   (DT_CFG_BAND = (uint8_t)((DT_CFG_BAND & ~DT_BAND_MASK) | ((n) & DT_BAND_MASK)))
#define DT_FLAG_CLASSIC  DT_FLAG_ITU0   // old name kept for the sim's legacy-flag test
// Theme byte: bits 0..2 theme (0..4), bit 3 landscape flag, high nibble Cable Check coax type
#define DT_THEME_LANDSCAPE 0x08
#define DT_THEME_IDX     ((DT_CFG_THEME & 0x07) % DT_THEME_COUNT)
#define DT_IS_LAND       ((DT_CFG_THEME & DT_THEME_LANDSCAPE) != 0)
#define DT_COAX_IDX      ((DT_CFG_THEME >> 4) % DT_COAX_COUNT)

enum { V_MENU, V_CHECK, V_MULTI, V_GROUPS, V_BANDS, V_CAL_SETUP, V_CAL_STEP, V_CAL_DONE, V_SETTINGS, V_ABOUT, V_SAVED, V_TUNE, V_KEYPAD, V_CHART, V_CABLE, V_HELP, V_CABLE_TBL, V_COAXT, V_ADV, V_AI, V_LMATCH, V_LC, V_SPAN, V_GEN, V_RX_SCAN, V_RX_SIG };

// Main menu entries
// Cable Check coax types: velocity factor (typical; foam and solid versions differ)
static const struct { const char *name; float vf; } dt_coax[] = {
  {"RG-58", 0.66f}, {"RG-8X", 0.78f}, {"RG-213", 0.66f}, {"LMR-240", 0.84f},
  {"LMR-400", 0.85f}, {"RG-174", 0.66f}, {"RG-316", 0.69f}, {"RG-6", 0.85f}, {"RG-59", 0.66f},
};
#define DT_COAX_COUNT ((int)(sizeof dt_coax / sizeof dt_coax[0]))
#define DT_VF_MIN 30                 // custom velocity factor: 0.30 or more (real coax is about 0.60-0.95)
static int dt_vf_on(void) { return (DT_CFG_FLAGS & DT_FLAG_VF_CUSTOM) != 0; }
static int dt_vf_hh(void) {          // 0-99, only meaningful while dt_vf_on()
  int v = (DT_CFG_THEME >> 4) & 0x0F;
  if (DT_CFG_FLAGS & DT_FLAG_VF_B4) v |= 0x10;
  if (DT_CFG_BAND & 0x20) v |= 0x20;
  if (DT_CFG_BAND & 0x40) v |= 0x40;
  return v > 99 ? 99 : v;
}
static char *dt_cat(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }

// Cable Check loss table: one frequency per band
static const struct { const char *name; freq_t f; } dt_loss_tbl[] = {
  {"160m", 1850000}, {"80m", 3650000}, {"40m", 7150000}, {"20m", 14175000}, {"15m", 21225000},
  {"10m", 28500000}, {"6m", 50300000}, {"2m", 146000000}, {"1.25m", 223500000}, {"70cm", 440000000},
  {"LoRa 868", 868000000}, {"LoRa 915", 915000000},
};
#define DT_LOSS_TBL ((int)(sizeof dt_loss_tbl / sizeof dt_loss_tbl[0]))
#define DT_C_MPS      299792458.0f

// The main menu holds what a first-time user needs. Charts and tests that go deeper sit one
// level down, under Advanced, so new ones never crowd the first screen.
#ifndef DT_V2
enum { M_CHECK, M_MULTI, M_TUNE, M_SWR, M_CABLE, M_SAVED, M_CAL, M_ADV, M_AI, M_SETTINGS, M_COUNT };
#else
enum { M_CHECK, M_MULTI, M_TUNE, M_SWR, M_CABLE, M_SAVED, M_CAL, M_ADV, M_SETTINGS, M_COUNT };
#endif
enum { A_SMITH, A_RX, A_S21, A_TDR, A_LMATCH, A_LC, A_SPAN, A_GEN, A_RXSCAN, A_RXSIG, A_COAXT, A_COUNT };
#define DT_VERSION "DT-2.1"       // shown on the About screen (H4 and V2 builds)
#define DT_FV2_VERSION "V0.17"    // the NanoVNA-F V2 port's own version (the same number is in NANOVNA_F_V2/Makefile)
#if defined(DT_FV2)
#ifdef DT_FV3                     // NanoVNA-F V3: its own version number (the same number is in NANOVNA_F_V2/Makefile)
#undef DT_FV2_VERSION
#define DT_FV2_VERSION "V0.2"
#define DT_FV2_NAME "NanoVNA-F V3 port "
#elif defined(DT_F1)              // original NanoVNA-F: its own version number (the same number is in NANOVNA_F/Makefile)
#undef DT_FV2_VERSION
#define DT_FV2_VERSION "V0.1"
#define DT_FV2_NAME "NanoVNA-F port "
#elif defined(DT_FV2_REVC)
#define DT_FV2_NAME "NanoVNA-F V2 Rev.C "
#else
#define DT_FV2_NAME "NanoVNA-F V2 port "
#endif
// About line with the screen ID added, filled in by the port at start-up (dt_fv2_set_lcd). The ID
// is what tells the F V2's different LCD panels apart, so it is the first thing to ask for in a report.
static char dt_fv2_about[56];
// callsign.txt from the update drive, for the main menu: read once at start-up (NANOVNA_F_V2/callsign.c).
// Longer files are ignored, as the stock firmware does.
#define DT_OWNER_MAX 50
static char dt_owner[DT_OWNER_MAX + 1];   // "" = none
static void dt_fv2_set_lcd(const uint8_t id[3]) {
  static const char base[] = DT_FV2_VERSION " \x80 LCD ", hex[] = "0123456789ABCDEF";
  char *q = dt_fv2_about;
  for (const char *b = DT_FV2_NAME; *b;) *q++ = *b++;
  for (const char *b = base; *b;) *q++ = *b++;
  for (int k = 0; k < 3; k++) { *q++ = hex[id[k] >> 4]; *q++ = hex[id[k] & 15]; }
  *q = 0;
}
#endif
// Settings entries
#if defined(DT_FV2)
// NanoVNA-F V2: no SD card, no H4 generator chip, firmware goes in through its own
// U-disk bootloader, and the screen has one way up. Entries past S_COUNT are never
// listed (their code stays as is); they reuse S_COUNT's number on, so every index
// stays inside M.items[].
enum { S_THEME, S_JOG, S_TOUCH, S_REF, S_ITU, S_ABOUT, S_COUNT, S_BRIGHT = S_COUNT, S_SCREEN, S_GEN, S_BACKUP, S_RESTORE, S_DFU };
#elif defined(DT_V2)
// V2_2: no dimmable backlight, no SD card, no H4 generator chip: those entries
// sit past S_COUNT, so they are never listed (their code stays as is). They
// start at S_COUNT's own number so the last one stays inside M.items[].
enum { S_THEME, S_SCREEN, S_JOG, S_TOUCH, S_REF, S_ITU, S_DFU, S_ABOUT, S_COUNT, S_BRIGHT = S_COUNT, S_GEN, S_BACKUP, S_RESTORE };
#elif defined(DT_NO_SD)
enum { S_THEME, S_BRIGHT, S_SCREEN, S_JOG, S_TOUCH, S_REF, S_ITU, S_GEN, S_DFU, S_ABOUT, S_COUNT, S_BACKUP = S_COUNT, S_RESTORE };
#else
enum { S_THEME, S_BRIGHT, S_SCREEN, S_JOG, S_TOUCH, S_REF, S_ITU, S_GEN, S_BACKUP, S_RESTORE, S_DFU, S_ABOUT, S_COUNT };
#endif

// ITU region code: FLAGS 0x04 = bit 0, BAND 0x80 = bit 1.
//   0 = Region 2 (virgin), 1 = Region 2 (0x04 alone is the old Classic Mode flag,
//   so units upgraded from DT-0.4/0.5 stay on Region 2), 2 = Region 1, 3 = Region 3
static int dt_itu_load(void) {
  int c = ((DT_CFG_FLAGS & DT_FLAG_ITU0) ? 1 : 0) | ((DT_CFG_BAND & DT_BAND_ITU1) ? 2 : 0);
  return c == 2 ? DT_ITU_R1 : c == 3 ? DT_ITU_R3 : DT_ITU_R2;
}
static void dt_itu_store(int r) {
  DT_CFG_FLAGS &= (uint8_t)~DT_FLAG_ITU0;
  DT_CFG_BAND &= (uint8_t)~DT_BAND_ITU1;
  if (r == DT_ITU_R1) DT_CFG_BAND |= DT_BAND_ITU1;
  else if (r == DT_ITU_R3) { DT_CFG_BAND |= DT_BAND_ITU1; DT_CFG_FLAGS |= DT_FLAG_ITU0; }
}

typedef struct { const char *name, *span; freq_t lo, hi; uint8_t slot; } dt_calrange_t;
static const dt_calrange_t dt_cal_ranges[] = {
  {"HF TÜMÜ",   "1.5\x83" "31 MHz",    1500000,   31000000, 0},
  {"VHF/UHF",   "45\x83" "475 MHz",   45000000,  475000000, 1},
  {"LoRa/33cm", "800\x83" "1000 MHz", 800000000, 1000000000, 2},
#ifdef DT_V2
#ifdef DT_F1
  {"1-1.3 GHz", "1\x83" "1.3 GHz",     1000000000U, 1300000000U, 3},   // original NanoVNA-F: 23cm and ADS-B 1090
#else
  {"1-3 GHz",   "1\x83" "3 GHz",       1000000000U, 3000000000U, 3},   // 23cm, ADS-B, 2.4 GHz
#endif
};
#define DT_CAL_PRESETS 4
#define DT_CAL_BAND_SLOT (SAVEAREA_MAX - 1)   // "This band only" (5 slots on the SAA-2N)
#else
};
#define DT_CAL_PRESETS 3
#endif

static const struct { const char *name, *span; uint8_t first, count; } dt_groups[] = {
  {"HF",            "160m\x83" "10m",   DT_BAND_HF_FIRST,   DT_BAND_VU_FIRST - DT_BAND_HF_FIRST},
  {"VHF / UHF",     "6m\x83" "23cm",    DT_BAND_VU_FIRST,   DT_BAND_LORA_FIRST - DT_BAND_VU_FIRST},
  {"LoRa / ISM",    "433 \x80 868 \x80 915", DT_BAND_LORA_FIRST, DT_BAND_SVC_FIRST - DT_BAND_LORA_FIRST},
  {"Diğer bantlar", "Air \x80 Deniz \x80 GMRS \x80 CB", DT_BAND_SVC_FIRST, DT_BAND_COUNT - DT_BAND_SVC_FIRST},
};
#define DT_GROUPS 4

#define DT_MULTI_MAX 10
static struct {
  bool active, dirty, have;
  uint8_t view, sel, group;
  uint8_t cal_range;               // 0..2 presets, 3 = this band only
  uint8_t cal_step, cal_done, cal_warn, cal_busy, cal_save_bad;
  dt_result_t res;
  // multi-band scan
  uint8_t multi_group, multi_busy, multi_n;
  uint8_t multi_state[DT_MULTI_MAX];   // 0 not scanned, 1 measured, 2 no calibration, 3 scanning
  float   multi_swr[DT_MULTI_MAX];
  freq_t  multi_f[DT_MULTI_MAX];
  // saved results
  uint16_t cmp_seq;                    // saved result drawn in Antenna Check, 0 = none
  uint8_t del_armed;                   // DELETE pressed once, press again to delete
  uint8_t sd_armed;                    // Restore pressed once, press again to restore
  const char *sd_msg;                  // result of the last SD backup / restore
  uint8_t band_save;                   // band changed with the arrows, not saved yet
  uint8_t chart, mk, mk_set;           // chart type, marker sample, marker placed by the user
  uint8_t chart_adv;                   // the chart was opened from Advanced: back returns there, not to the main menu
  uint8_t help_from, help_sel;         // the screen a help page was opened from
  uint8_t dfu_armed;
  uint8_t about_taps;                  // taps on the About screen (easter egg at 5)                   // Settings > Firmware update pressed once
  // cable check
  uint8_t cab_busy, cab_nocal, cab_pick, cab_pick_sel;   // cab_pick: coax selector box is up
  // coax test: step 0 length, 1 open, 2 short, 3 results
  uint8_t cx_step, cx_lstep, cx_err, cx_busy;
  int16_t cx_len10;                    // real length in tenths of a foot or metre, 0 = not given
  float cx_z0;
  dt_cable_t cx;
  uint8_t vf_edit, vf_n, vf_d0, vf_d1, vf_key, vf_err;  // custom velocity factor: 0.XX
  dt_cable_t cab;
  float cab_loss_hf, cab_loss_vhf, cab_loss_band;
  float cab_tbl[DT_LOSS_TBL];          // loss per dt_loss_tbl entry, < 0 = not measured
  int8_t cab_band;                     // band whose loss is in cab_loss_band, -1 none
  systime_t band_time;                 // when it changed
  // tune mode
  freq_t tune_f;
  uint8_t tune_step, tune_have;
  int8_t tune_cal;                     // calibration slot covering tune_f, -1 none
  float tune_swr, tune_r, tune_x, tune_best;
  // frequency keypad (Tune Mode, Antenna Check TARGET, Custom Span start/stop)
  char kp[DT_KP_LEN + 1];
  uint8_t kp_target;                   // 0=tune, 1=target, 2=cust_f0, 3=cust_f1
  const char *kp_err;
  // DT-2.0/2.1 PRO tools: S21 thru, L-Match, LC/Crystal, Custom Span, HOLD, CW Gen, PORT 2 RX
  freq_t cust_f0, cust_f1;
  uint8_t lmatch_hp, lc_xtal, lc_range, s21_ref_ok, hold_on;
  freq_t gen_f, rx_sig_f;
  uint8_t gen_on, gen_pwr, gen_step, rx_band, rx_span, rx_maxhold, rx_hold_valid;
#ifndef DT_V2
  // AI assistant (internal USART1 / ESP32-C3)
  uint8_t ai_state;                    // 0 idle, 1 busy, 2 ready, 3 error, 4 ap_mode
  uint8_t ai_page;                     // current page (0-based)
  uint8_t ai_pages;                    // total pages
  uint8_t ai_uart_on;                  // SD1 initialized once
  uint8_t ai_src_view;                 // view that launched AI (for targeted payload + return)
#endif
} U;

#define DT_S21_REF_N 51
static int16_t dt_s21_thru[DT_S21_REF_N];   // S21 0 dB thru reference (dB * 10)
static int8_t  dt_rx_hold[DT_S21_REF_N];    // PORT 2 RX max-hold envelope (dBm)

static const freq_t dt_tune_steps[] = {100, 1000, 10000, 100000, 1000000};
#define DT_TUNE_STEPS (int)(sizeof dt_tune_steps / sizeof dt_tune_steps[0])

static dt_model_t M;
static char dt_cal_name[24];
static char dt_multi_txt[DT_MULTI_MAX][20];
#ifndef DT_V2
#define DT_AI_BUF_SIZE 1200
static char dt_ai_buf[DT_AI_BUF_SIZE];
#endif

bool dt_ui_active(void) { return U.active; }

//------------------------------------------------------------------------------
// Helpers
//------------------------------------------------------------------------------
static int8_t dt_battery_pct(void) {
  int v = adc_vbat_read();
  if (v <= 0) return -1;
  int p = (v - 3200) * 100 / (4100 - 3200);
  return p < 0 ? 0 : p > 100 ? 100 : p;
}

static bool dt_cal_ok(void) { return (cal_status & CALSTAT_APPLY) != 0; }
// For the status bar: 1 calibrated, 2 a built-in starter (approximate), 0 none
static int dt_cal_state(void) { return !dt_cal_ok() ? 0 : current_props._reserved == DT_CAL_STARTER ? 2 : 1; }
// The same for a saved slot (-1: none)
static int dt_slot_state(int slot) {
  const properties_t *p = slot >= 0 ? get_properties(slot) : NULL;
  return !p || !(p->_cal_status & CALSTAT_APPLY) ? 0 : p->_reserved == DT_CAL_STARTER ? 2 : 1;
}
// Any calibration made on this unit (not a built-in starter)?
static bool dt_own_cal(void) {
  for (int id = 0; id < SAVEAREA_MAX; id++) {
    const properties_t *p = get_properties(id);
    if (p && (p->_cal_status & CALSTAT_APPLY) && p->_reserved != DT_CAL_STARTER) return true;
  }
  return false;
}

// Name for a saved slot: preset name if it is one of ours, else "SLOT n"
static const char *dt_slot_name(int slot) {
  static char buf[16];
  if (slot < 0) return NULL;
  { const properties_t *p = get_properties(slot);
    if (p && p->_reserved == DT_CAL_STARTER) return "TEMEL"; }
  for (int i = 0; i < DT_CAL_PRESETS; i++)
    if (dt_cal_ranges[i].slot == slot) {
      const properties_t *p = get_properties(slot);
      if (p && p->_cal_frequency0 == dt_cal_ranges[i].lo && p->_cal_frequency1 == dt_cal_ranges[i].hi)
        return dt_cal_ranges[i].name;
    }
  const properties_t *p = get_properties(slot);
  if (p && p->_reserved == DT_CAL_IMPORTED) return "AKTARILAN";
  if (p && p->_reserved == DT_CAL_FROM_SD) return "SD KART";
  memcpy(buf, "SLOT ", 5);
  dt_fmt_uint(buf + 5, slot);
  return buf;
}

static void dt_view_range(int b, freq_t *lo, freq_t *hi) {
  freq_t m = (dt_band_hi(b) - dt_band_lo(b)) / 2;
  *lo = dt_band_lo(b) - m;
  *hi = dt_band_hi(b) + m;
}

static void dt_tune_leave(void);
static void dt_gen_leave(void);
static void dt_rx_hw_set(bool on);
static int dt_sd_restore(uint8_t mark);
static float dt_cx_len_m(void);
static bool dt_cx_vf_ok(void);
static void dt_set_hold(bool on) {
  U.hold_on = on ? 1 : 0;
#ifdef NANOVNA_F303
  if (on) sweep_mode &= ~SWEEP_ENABLE;
  else    sweep_mode |= SWEEP_ENABLE;
#endif
  U.dirty = true;
}
static void dt_go(uint8_t view, uint8_t sel) {
  if (view != U.view) DT_LOG("view %d -> %d", U.view, view);
  if (U.view == V_TUNE && view != V_TUNE && view != V_KEYPAD && view != V_HELP && view != V_AI) dt_tune_leave();
  if (U.view == V_GEN && view != V_GEN && view != V_KEYPAD && view != V_HELP) dt_gen_leave();
  if (U.hold_on && view != U.view && view != V_HELP && view != V_AI) dt_set_hold(false);
  if (view != V_HELP && view != V_AI) {
    bool need_s21 = (view == V_CHART && U.chart == DT_CHART_S21);
    if (need_s21 != dt_need_s21) {
      dt_need_s21 = need_s21;
      if (need_s21) U.have = false;
    }
    bool need_rx = (view == V_RX_SCAN || view == V_RX_SIG);
    if (need_rx != dt_rx_only_mode) {
      dt_rx_hw_set(need_rx);
      U.have = false;
    }
  }
  U.cab_pick = 0;
  U.vf_edit = 0;
  U.about_taps = 0;
  U.view = view;
  U.sel = sel;
  U.dirty = true;
}

static void dt_save_config(void) { config_save(); }

static void dt_set_keys(const char *a, const char *b, const char *c, const char *d) {
  M.keys[0] = a; M.keys[1] = b; M.keys[2] = c; M.keys[3] = d; M.keys[4] = NULL;
}

static void dt_apply_rotation(void) {
  bool alt = (DT_CFG_FLAGS & DT_FLAG_ROT_ALT) != 0;
#ifndef DT_V2
  if (DT_IS_LAND) {
    dt_gfx_set_size(480, 320);
    lcd_set_rotation(alt ? DT_ROT_LANDSCAPE_ALT : DT_ROT_LANDSCAPE);
    return;
  }
#endif
  dt_gfx_set_size(320, 480);
  lcd_set_rotation(alt ? DT_ROT_PORTRAIT_ALT : DT_ROT_PORTRAIT);
}

static void dt_restore_landscape(void) {
#ifdef __FLIP_DISPLAY__
  lcd_set_flip(VNA_MODE(VNA_MODE_FLIP_DISPLAY));
#else
  lcd_set_rotation(0);
#endif
}

// ui.c turns the screen with these around the stock screens laid out for
// landscape (touch calibration, touch test, firmware update), so the USB
// commands get the same result as the Settings row. Not for the classic screens.
void dt_ui_landscape(bool on) {
  if (!U.active) return;
  if (on) { dt_restore_landscape(); return; }
  dt_apply_rotation();
  U.dirty = true;
}
// The message box is drawn over the portrait screen: redraw it afterwards
void dt_ui_redraw(void) { U.dirty = true; }

//------------------------------------------------------------------------------
// Saved results: up to DT_SAVED_MAX records in one flash page, oldest first.
// Read straight from flash (no RAM copy); every change rewrites the page,
// built in spi_buffer, which is free outside of drawing.
//------------------------------------------------------------------------------
#define DT_SAVED_MAX   10
static union {
  char cab[DT_LOSS_TBL][32];
  char sav[DT_SAVED_MAX][20];
  struct { char lbl[4][18], val[4][28]; } rx;
} dt_row_buf;
#define DT_SAVED_MAGIC 0xD75Au
typedef struct {
  uint16_t magic, seq;
  uint8_t band, curve_n;
  uint16_t swr100;
  freq_t f_dip, f0, f1;
  uint16_t curve[DT_CURVE_MAX];         // SWR x100, 65535 = off scale
  uint16_t check;
  uint16_t pad;
} dt_saved_t;

#ifndef DT_SAVED_AREA                   // the PC simulator brings its own
#define DT_SAVED_AREA     ((const dt_saved_t *)DT_RESULTS_ADDR)
#define DT_SAVED_WRITE(buf) flash_program_half_word_buffer((uint16_t *)DT_RESULTS_ADDR, (uint16_t *)(buf), DT_RESULTS_SIZE)
#endif

_Static_assert(DT_SAVED_MAX * sizeof(dt_saved_t) <= DT_RESULTS_SIZE, "saved results must fit one page");
_Static_assert(DT_RESULTS_SIZE <= sizeof spi_buffer, "spi_buffer holds the page image");

static uint16_t dt_saved_sum(const dt_saved_t *r) {
  const uint16_t *w = (const uint16_t *)r;
  uint16_t sum = 0x5AD7;
  for (unsigned i = 0; i < offsetof(dt_saved_t, check) / 2; i++) sum = (uint16_t)(sum * 31 + w[i]);
  return sum;
}

static bool dt_saved_ok(const dt_saved_t *r) {
  return r->magic == DT_SAVED_MAGIC && r->check == dt_saved_sum(r) && r->band < DT_BAND_COUNT &&
         r->curve_n <= DT_CURVE_MAX;
}

// Records are kept packed from the start of the page
static int dt_saved_count(void) {
  int n = 0;
  while (n < DT_SAVED_MAX && dt_saved_ok(&DT_SAVED_AREA[n])) n++;
  return n;
}

static const dt_saved_t *dt_saved_find(uint16_t seq) {
  int n = dt_saved_count();
  for (int i = 0; i < n; i++) if (DT_SAVED_AREA[i].seq == seq) return &DT_SAVED_AREA[i];
  return NULL;
}

// Build the page image in spi_buffer from the old records except `skip`
// (-1 none). Returns the number copied; the next record slot is free.
static int dt_saved_image(int skip) {
  dt_saved_t *img = (dt_saved_t *)spi_buffer;
  memset(img, 0xFF, DT_RESULTS_SIZE);
  int n = dt_saved_count(), k = 0;
  for (int i = 0; i < n; i++) if (i != skip) img[k++] = DT_SAVED_AREA[i];
  return k;
}

static void dt_saved_delete(int i) {
  dt_saved_image(i);
  DT_SAVED_WRITE(spi_buffer);
}

// Save the current Antenna Check result; returns its list position or -1
static int dt_saved_add(void) {
  if (!U.have || !(U.res.flags & DTM_VALID) || (U.res.flags & DTM_OPEN) || dt_band < 0) return -1;
  int n = dt_saved_count();
  uint16_t seq = 0;
  for (int i = 0; i < n; i++) if (DT_SAVED_AREA[i].seq > seq) seq = DT_SAVED_AREA[i].seq;
  int k = dt_saved_image(n >= DT_SAVED_MAX ? 0 : -1);   // full: the oldest goes
  dt_saved_t *r = (dt_saved_t *)spi_buffer + k;          // built in place, no RAM copy
  memset(r, 0, sizeof *r);
  r->magic = DT_SAVED_MAGIC; r->seq = (uint16_t)(seq + 1) ? (uint16_t)(seq + 1) : 1;   // 0 means none
  r->band = dt_band; r->f_dip = U.res.f_dip; r->f0 = frequency0; r->f1 = frequency1;
  r->swr100 = U.res.swr < 600.0f ? (uint16_t)(U.res.swr * 100.0f + 0.5f) : 65535;
  int pts = sweep_points < DT_CURVE_MAX ? sweep_points : DT_CURVE_MAX;
  for (int i = 0; i < pts; i++) {
    float v = dt_swr_point(i * (sweep_points - 1) / (pts - 1));
    r->curve[i] = v < 600.0f ? (uint16_t)(v * 100.0f + 0.5f) : 65535;
  }
  r->curve_n = pts;
  r->check = dt_saved_sum(r);
  DT_SAVED_WRITE(spi_buffer);
  return k;
}

// "1.20 · 14.050" for a record (MHz, like the multi-band scan)
static void dt_saved_text(char *t, const dt_saved_t *r) {
  if (r->swr100 >= 999) { strcpy(t, "YÜKSEK"); return; }
  char *p = dt_fmt_fixed(t, r->swr100 / 100.0f, 2);
  *p++ = ' '; *p++ = '\x80'; *p++ = ' ';
  dt_fmt_fixed(p, r->f_dip / 1e6f, r->f_dip >= 100000000 ? 2 : 3);
}

//------------------------------------------------------------------------------
// Model building
//------------------------------------------------------------------------------
static const char *const dt_menu_notes[] = {
  "Seçili bantta hedefteki SWR, en iyi SWR, 2:1 genişliği ve anten kısalt/uzat ipucu.",
  "Gruptaki her bandı sırayla tarar ve en iyi SWR'ı gösterir. Çok bantlı antenler için.",
  "Tek frekansta canlı ölçüm: SWR, empedans ve seri L/C. Tuner veya anten ayarı için.",
  "Bant boyunca işaretçili SWR grafiği. Tekerlek işaretçiyi kaydırır, dokunarak atlayın.",
  "Koaks uzunluğu, kaybı ve açık/kısa uç tespiti. Uzak ucu boş (açık) bırakın.",
  "Anten Kontrol'de kaydettiğiniz sonuçlar. Canlı taramanın altına koyup kıyaslayın.",
  "PORT 1 üzerinde adım adım OPEN, SHORT ve LOAD kalibrasyonu.",
  "Smith, R+jX, S21 Filtre, TDR Kablo, L-Ağı, LC/Kristal, Serbest Tarama, Koaks.",
#ifndef DT_V2
  "Ölçümleri ESP32-C3 üzerinden yapay zekaya gönderip ekranda Türkçe yorumlar.",
#endif
#ifdef DT_NO_SD
  "Tema, parlaklık, yatay/dikey ekran, tekerlek yönü ve dokunmatik kalibrasyon.",
#else
  "Tema, parlaklık, ekran ve tekerlek yönü, dokunmatik kalibrasyon ve SD yedek.",
#endif
};
_Static_assert(sizeof dt_menu_notes / sizeof dt_menu_notes[0] == M_COUNT, "one note per main menu entry");
static const char *const dt_adv_notes[] = {
  "2:1 çemberi ve işaretçi ile Smith grafiği üzerinde empedans görünümü.",
  "Bant boyunca direnç (R) ve reaktans (X) grafiği, işaretçili.",
  "PORT 1 -> PORT 2 Filtre Testi: -3dB / -40dB genişlik, Şekil Faktörü ve Kayıp.",
  "Gerçek zamanlı TDR kablo arıza/kopuk mesafe grafiği (AÇIK / KISA tespitli).",
  "Hedef frekans için otomatik L-Ağı empedans eşleştirme (nH/pF + devre şeması).",
  "PORT 1 üzerinde bobin (L), kondansatör (C), ESR, Q, SRF ve kristal (Fs/Fp).",
  "50 kHz - 900 MHz arası özel başlangıç-bitiş frekans tarayıcı.",
  "PORT 1 üzerinde 50 kHz - 900 MHz arası gerçek CW RF sinyal üreteci (2-8 mA).",
  "Deneysel: PORT 1 kapalıyken PORT 2'den banttaki en güçlü 4 sinyali tarar.",
  "Deneysel: PORT 2'den tek frekans etrafında sinyal seviyesi (~dBm / S-metre).",
  "Açık ve kısa uç ölçümleriyle kablo empedansı (Z0), uzunluk girilirse VF.",
};
_Static_assert(sizeof dt_adv_notes / sizeof dt_adv_notes[0] == A_COUNT, "one note per Advanced entry");

// Help pages: '#' starts a heading line, '\n' a new paragraph
static const char *dt_help_text(uint8_t view) {
  switch (view) {
  case V_ADV:      return "#GELİŞMİŞ RF ARAÇLARI\nFiltre Testi Pro, CW Sinyal Üreteci, Deneysel PORT 2 Sinyal/Bant Tarayıcı, TDR, L-Ağı, LC/Kristal ve Koaks Testi.";
  case V_GEN:      return "#RF SİNYAL ÜRETECİ (CW)\nPORT 1'den 50 kHz - 900 MHz arası kare dalga CW test sinyali üretir. Başlangıçta KAPALI açılır.\nGÜÇ (2/4/6/8 mA), ADIM ve FREK tuşlarını kullanın.";
  case V_RX_SCAN:  return "#BANT TARAYICI (DENEYSEL)\nPORT 1 kapatılır, PORT 2 alıcı olarak kullanılır. En güçlü 4 sinyali ve bilinen servisleri gösterir.\n#UYARI\nPORT 2 girişi en fazla 0 dBm! Vericiyi doğrudan bağlamayın; imaj/harmonik hayaletleri görülebilir.";
  case V_RX_SIG:   return "#SİNYAL KONTROL (DENEYSEL)\nPORT 2 girişindeki seçili frekans etrafında yaklaşık dBm, S-metre ve frekans sapması gösterir.\nTekerlek frekansı kaydırır, ARALIK genişliği değiştirir. MAX 0 dBm uyarısına dikkat edin.";
  case V_LMATCH:   return "#L-AĞI EŞLEŞTİRME\nHedef frekanstaki R + jX empedansını 50/75 " OHM " sisteme eşleştiren seri/paralel L-C değerleri ve devre şeması.\nLP/HP ile topoloji değiştirin, tekerlekle frekansı kaydırın.";
  case V_LC:       return "#LC / KRİSTAL ÖLÇER\nBileşeni PORT 1'e bağlayın. LC modunda L (nH/uH) veya C (pF/nF), ESR, Q ve SRF; KRİSTAL modunda Fs, Fp, ESR ve Q ölçülür.\nARALIK tuşu tarama bandını değiştirir.";
  case V_SPAN:     return "#SERBEST TARAMA\n50 kHz - 900 MHz arası başlangıç-bitiş girin veya hazır aralık seçip SWR, S21, TDR ya da LC taraması başlatın.";
  case V_MENU:     return "#GEZİNME\nTekerlekle gezin, basarak açın, geri için basılı tutun. Satırlara, alt tuşlara ve ? yardım başlığına dokunabilirsiniz.\n"
                          "#İLK KULLANIM\nKutudaki OPEN, SHORT ve LOAD ile her aralığı bir kez kalibre edin. Öncesinde TEMEL kalibrasyon yaklaşık sonuç verir.";
  case V_CHECK:    return "#ANTEN KONTROL\nBüyük sayı HEDEF frekanstaki SWR'dır. EN İYİ SWR taramadaki çukurdur.\n"
                          "#HEDEF VE MOD\nMOD (CW/SSB/FM) ITU bölgenize göre HEDEF seçer. Tekerlekle HEDEF kaydırın veya dokunup yazın.\n"
                          "#AYAR\nKISALT: anten uzun. UZAT: anten kısa. Oklar bant atlar, KAYDET kıyas için saklar.";
  case V_MULTI:    return "#ÇOKLU BANT TARAMA\nSeçili gruptaki her bandı sırayla tarayıp en iyi SWR ve frekansını gösterir. GRUP tuşu bant grubunu değiştirir.";
  case V_COAXT:    return "#KOAKS TESTİ\nUzak uç açık ve kısa devreyken Z0 = karekök(Z açık x Z kısa) ölçer. Gerçek uzunluk girilirse VF de hesaplanır.";
  case V_TUNE:     return "#CANLI ÖLÇÜM\nTek frekansta canlı SWR, R+jX, RL ve seri L/C. FREK'e dokunup yazın, tekerlekle ADIM kaydırın. Beyaz çizgi en iyi SWR'dır.";
  case V_CABLE:    return "#KABLO KONTROL\nKoaksı PORT 1'e takıp uzak ucu açık bırakın. KOAKS seçin veya ÖZEL VF girip ÖLÇ'e basın. KISA UÇ arıza mesafesini gösterir.";
  case V_CHART:    return "#GRAFİKLER\nSWR, Smith, R+jX, S21 (P1->P2) ve TDR kablo arıza grafikleri. Tekerlek/dokunma işaretçiyi kaydırır; GRAFİK sonraki grafiğe geçer.";
  case V_SAVED:    return "#KAYITLI SONUÇLAR\nAnten Kontrol'de kaydedilen son 10 ölçüm. Birini seçip canlı eğrinin altına yerleştirerek kıyaslayın.";
#ifndef DT_V2
  case V_AI:       return "#AI ASİSTAN\nÖlçümleri dahili P3 UART ile ESP32-C3'e gönderir; Wi-Fi yalnızca sorguda açılır. WI-FI tuşu 192.168.4.1 panelini açar.";
#endif
  case V_SETTINGS: return "#AYARLAR\n75 " OHM " TV koaksı içindir (kalibrasyonu 50 " OHM " LOAD ile yapın). Türkiye için ITU Bölge 1 seçin. Ekran ayarı Dikey/Yatay çevirir.";
  }
  return NULL;
}

//------------------------------------------------------------------------------
// DT-2.0 PRO RF helpers: S21, TDR, L-Match, LC/Crystal, Custom Span
//------------------------------------------------------------------------------
static float dt_s21_raw_db(int k) {
  float re = measured[1][k][0], im = measured[1][k][1];
  float p2 = re * re + im * im;
  return p2 > 1e-10f ? vna_log10f_x_10(p2) : -100.0f;
}

static void dt_s21_capture_thru(void) {
  if (!U.have || sweep_points < 2) return;
  for (int i = 0; i < DT_S21_REF_N; i++) {
    int k = i * (sweep_points - 1) / (DT_S21_REF_N - 1);
    float db = dt_s21_raw_db(k);
    if (db < -99.0f) db = -99.0f;
    if (db > 20.0f)  db = 20.0f;
    dt_s21_thru[i] = (int16_t)(db * 10.0f + (db >= 0.0f ? 0.5f : -0.5f));
  }
  U.s21_ref_ok = 1;
  U.dirty = true;
}

static float dt_s21_point_db(int i, int k) {
  float db = dt_s21_raw_db(k);
  if (U.s21_ref_ok) {
    int ri = i >> 1;
    if (ri >= DT_S21_REF_N - 1) ri = DT_S21_REF_N - 1;
    float ref = ((i & 1) && ri + 1 < DT_S21_REF_N)
              ? 0.05f * (float)(dt_s21_thru[ri] + dt_s21_thru[ri + 1])
              : 0.1f * (float)dt_s21_thru[ri];
    db -= ref;
  }
  if (db < -90.0f) db = -90.0f;
  if (db > 20.0f)  db = 20.0f;
  return db;
}

static void dt_calc_tdr(float *out_dmax, int *out_pk) {
  const int ntdr = 64;
  int ns = sweep_points;
  float vf = dt_vf_on() ? dt_vf_hh() / 100.0f : dt_coax[DT_COAX_IDX].vf;
  float f0 = (float)frequency0, f1 = (float)frequency1;
  *out_dmax = 10.0f; *out_pk = 0;
  if (ns < 4 || f1 <= f0) return;
  float df = (f1 - f0) / (float)(ns - 1);
  float d_max = 0.5f * DT_C_MPS * vf / (2.0f * df);
  *out_dmax = d_max;
  float hw_dsi, hw_dcr;
  vna_sincosf(1.0f / (float)(ns - 1), &hw_dsi, &hw_dcr);
  int pk = 2;
  float pk_val = -1.0f;
  for (int m = 0; m < ntdr; m++) {
    float dist = (float)m * d_max / (float)(ntdr - 1);
    float tau = 2.0f * dist / (DT_C_MPS * vf);
    float a0 = f0 * tau; a0 -= (float)(int32_t)a0; if (a0 < 0.0f) a0 += 1.0f;
    float da = df * tau; da -= (float)(int32_t)da; if (da < 0.0f) da += 1.0f;
    float si, cr, dsi, dcr;
    vna_sincosf(a0, &si, &cr);
    vna_sincosf(da, &dsi, &dcr);
    float wc = 1.0f, ws = 0.0f;
    float sr = 0.0f, sii = 0.0f, wsum = 0.0f;
    for (int k = 0; k < ns; k++) {
      float w = 0.5f * (1.0f - wc);
      float g0 = measured[0][k][0], g1 = measured[0][k][1];
      sr  += w * (g0 * cr - g1 * si);
      sii += w * (g0 * si + g1 * cr);
      wsum += w;
      float ncr = cr * dcr - si * dsi;
      si = cr * dsi + si * dcr; cr = ncr;
      float nwc = wc * hw_dcr - ws * hw_dsi;
      ws = wc * hw_dsi + ws * hw_dcr; wc = nwc;
    }
    if (wsum > 0.0f) { sr /= wsum; sii /= wsum; }
    float mag = vna_sqrtf(sr * sr + sii * sii);
    if (mag > 1.0f) mag = 1.0f;
    M.ca[m] = mag;
    M.cb[m] = sr;
    if (m >= 2 && mag > pk_val) { pk_val = mag; pk = m; }
  }
  *out_pk = pk;
}

static int dt_calc_lmatch(freq_t f, float r, float x, float swr_v, float z0, bool hp, float *out_s, float *out_p, float *out_q) {
  *out_s = 0.0f; *out_p = 0.0f; *out_q = 0.0f;
  if (f < 1000 || r < 0.2f || swr_v <= 1.15f) return 0;
  float w = 6.2831853f * (float)f;
  if (r < z0) {
    float q = vna_sqrtf(z0 / r - 1.0f);
    float xs = hp ? (-q * r - x) : (q * r - x);
    if ((!hp && xs > 0.05f) || (hp && xs < -0.05f)) {
      *out_q = q;
      if (!hp) { *out_s = xs / w * 1e9f;           *out_p = q / (w * z0) * 1e12f; }
      else     { *out_s = 1e12f / (w * (-xs));     *out_p = z0 / (w * q) * 1e9f; }
      return 2;                                    // source-side shunt
    }
  }
  float r2x2 = r * r + x * x;
  float rp = r2x2 / r;
  if (rp <= z0 * 1.001f) return 0;
  float q = vna_sqrtf(rp / z0 - 1.0f);
  *out_q = q;
  if (!hp) {
    float bp = q / rp + x / r2x2;
    if (bp < 1e-12f) bp = q / rp;
    *out_s = (q * z0) / w * 1e9f;
    *out_p = bp / w * 1e12f;
  } else {
    float bp = -q / rp + x / r2x2;
    if (bp > -1e-12f) bp = -q / rp;
    *out_s = 1e12f / (w * q * z0);
    *out_p = 1e9f / (w * (-bp));
  }
  return 1;                                        // load-side (ANT) shunt
}

static void dt_calc_lc_model(void) {
  M.flags = 0; M.curve_n = 0;
  if (!U.have || sweep_points < 4) return;
  int ns = sweep_points;
  int best_k = ns / 2, k_min = 0, k_max = 0;
  float best_score = 1e9f, z_min = 1e9f, z_max = 0.0f, min_mag = 1e9f;
  freq_t srf = 0;
  float prev_x = 0.0f;
  for (int k = 0; k < ns; k++) {
    float gr, gi, r, x;
    dt_point(k, &gr, &gi, &r, &x);
    float dg2 = (1.0f - gr) * (1.0f - gr) + gi * gi;
    if (dg2 < min_mag) min_mag = dg2;
    float z = vna_sqrtf(r * r + x * x);
    if (z < z_min) { z_min = z; k_min = k; }
    if (z > z_max) { z_max = z; k_max = k; }
    float ax = x < 0.0f ? -x : x;
    if (ax > 2.0f && ax < 1500.0f) {
      float sc = ax > 50.0f ? (ax / 50.0f) : (50.0f / ax);
      if (sc < best_score) { best_score = sc; best_k = k; }
    }
    if (k > 0 && !srf && ((prev_x < 0.0f && x >= 0.0f) || (prev_x > 0.0f && x <= 0.0f))) {
      float t = (prev_x - x) != 0.0f ? prev_x / (prev_x - x) : 0.5f;
      if (t < 0.0f) t = 0.0f;
      if (t > 1.0f) t = 1.0f;
      freq_t fa = getFrequency(k - 1), fb = getFrequency(k);
      srf = fa + (freq_t)((float)(fb - fa) * t);
    }
    prev_x = x;
  }
  // Open SMA port check: |Z| stays very high (>2200 ohm) across entire sweep
  if (z_min > 2200.0f) { M.flags = DTM_VALID | DTM_OPEN; return; }
  M.flags = DTM_VALID;
  if (U.lc_xtal) {
    // Prefer Fp above Fs (physical parallel resonance of a quartz crystal)
    float zp = 0.0f;
    int kp = k_max;
    for (int k = k_min + 1; k < ns; k++) {
      float gr, gi, r, x;
      dt_point(k, &gr, &gi, &r, &x);
      float z = vna_sqrtf(r * r + x * x);
      if (z > zp) { zp = z; kp = k; }
    }
    if (zp > z_min * 1.2f) { z_max = zp; k_max = kp; }
    freq_t fs = getFrequency(k_min), fp = getFrequency(k_max);
    M.f_dip = fs; M.bw = fp; M.t_swr = z_min; M.t_r = z_max;
    float df = fp > fs ? (float)(fp - fs) : (float)(frequency1 - frequency0) / 10.0f;
    float q = df > 1.0f ? (float)fs / (2.0f * df) : 0.0f;
    if (q > 99999.0f) q = 99999.0f;
    M.swr = q;
  } else {
    float gr, gi, r, x;
    dt_point(best_k, &gr, &gi, &r, &x);
    freq_t ft = getFrequency(best_k);
    float w = 6.2831853f * (float)ft;
    M.tune_f = ft; M.r = r; M.x = x; M.f_dip = srf;
    M.swr = r > 0.05f ? (x < 0.0f ? -x : x) / r : 999.0f;
    if (M.swr > 999.0f) M.swr = 999.0f;
    if (x >= 0.0f) M.t_x = x / w * 1e9f;                       // +nH
    else           M.t_x = -1e12f / (w * (-x > 0.05f ? -x : 0.05f)); // -pF
  }
  int cn = ns < DT_CURVE_MAX ? ns : DT_CURVE_MAX;
  for (int i = 0; i < cn; i++) {
    int k = i * (ns - 1) / (cn - 1);
    float gr, gi, r, x;
    dt_point(k, &gr, &gi, &r, &x);
    if (U.lc_xtal) {
      float z = vna_sqrtf(r * r + x * x);
      M.curve[i] = vna_log10f_x_10(z * z + 1.0f);
    } else {
      if (x > 500.0f) x = 500.0f;
      if (x < -500.0f) x = -500.0f;
      M.curve[i] = x;
    }
  }
  M.curve_n = (uint8_t)cn;
}

static void dt_apply_span_raw(freq_t f0, freq_t f1) {
  if (f0 < 50000) f0 = 50000;
  if (f1 > FREQUENCY_MAX) f1 = FREQUENCY_MAX;
  if (f1 <= f0 + 1000) f1 = f0 + 1000000;
  int sl = dt_cal_slot_for(f0, f1);
  if (sl < 0) sl = dt_any_cal_slot();
  if (sl >= 0) load_properties(sl);
  dt_band = -1;
  set_sweep_points(SWEEP_POINTS_MAX);
  set_sweep_frequency(ST_START, f0);
  set_sweep_frequency(ST_STOP, f1);
  dt_target_freq = f0 / 2 + f1 / 2;
  U.have = false;
  U.s21_ref_ok = 0;
}

static void dt_lc_apply_range(uint8_t idx) {
  static const struct { freq_t f0, f1; } rng[3] = {
    {1000000, 30000000}, {30000000, 300000000}, {50000, 5000000}
  };
  U.lc_range = idx % 3;
  dt_apply_span_raw(rng[U.lc_range].f0, rng[U.lc_range].f1);
}

//------------------------------------------------------------------------------
// DT-2.1 PRO: CW Signal Generator (PORT 1) & Experimental PORT 2 RX Scanner
//------------------------------------------------------------------------------
static const freq_t dt_gen_steps[] = { 1000, 10000, 100000, 1000000, 10000000 };
#define DT_GEN_STEPS ((int)(sizeof dt_gen_steps / sizeof dt_gen_steps[0]))

static const struct { const char *name; freq_t f0, f1; } dt_rx_bands[] = {
  {"2m",       144000000, 146000000},
  {"PMR 446",  446000000, 446200000},
  {"ISM 433",  433050000, 434800000},
  {"70cm",     430000000, 440000000},
  {"LoRa 868", 863000000, 870000000},
  {"FM Radyo",  87500000, 108000000},
  {"Hava",     118000000, 137000000},
  {"CB 27",     26965000,  27405000},
  {"Serbest",          0,         0},
};
#define DT_RX_BANDS ((int)(sizeof dt_rx_bands / sizeof dt_rx_bands[0]))

static const freq_t dt_rx_spans[] = { 200000, 1000000, 2000000, 5000000, 10000000 };
#define DT_RX_SPANS ((int)(sizeof dt_rx_spans / sizeof dt_rx_spans[0]))

static void dt_gen_apply(void) {
  if (U.gen_f < 50000) U.gen_f = 145500000;
  if (U.gen_f > FREQUENCY_MAX) U.gen_f = FREQUENCY_MAX;
#ifdef NANOVNA_F303
  sweep_mode &= ~SWEEP_ENABLE;
  if (U.gen_on) {
    si5351_set_frequency(U.gen_f, (uint8_t)(U.gen_pwr & 3));
    si5351_set_output_mask(SI5351_CLK1_EN | SI5351_CLK2_EN);
  } else {
    si5351_set_output_mask(SI5351_CLK2_EN);
  }
#endif
  U.dirty = true;
}

static void dt_gen_leave(void) {
  U.gen_on = 0;
#ifdef NANOVNA_F303
  si5351_set_output_mask(SI5351_CLK0_EN | SI5351_CLK1_EN | SI5351_CLK2_EN);
  si5351_set_power(current_props._power);
  sweep_mode |= SWEEP_ENABLE;
#endif
}

static void dt_rx_hw_set(bool on) {
  dt_rx_only_mode = on;
  U.rx_hold_valid = 0;
#ifdef NANOVNA_F303
  if (on) {
    si5351_set_output_mask(SI5351_CLK0_EN | SI5351_CLK2_EN);   // Mute PORT 1 TX, keep LO + Codec
  } else {
    si5351_set_output_mask(SI5351_CLK0_EN | SI5351_CLK1_EN | SI5351_CLK2_EN);
  }
#endif
}

static void dt_rx_apply_band(uint8_t b) {
  U.rx_band = b % DT_RX_BANDS;
  U.rx_hold_valid = 0;
  freq_t f0 = dt_rx_bands[U.rx_band].f0, f1 = dt_rx_bands[U.rx_band].f1;
  if (f1 <= f0) {
    f0 = U.cust_f0 ? U.cust_f0 : 88000000;
    f1 = U.cust_f1 > f0 ? U.cust_f1 : 108000000;
  }
  dt_apply_span_raw(f0, f1);
}

static void dt_rx_apply_sig(void) {
  if (U.rx_sig_f < 100000) U.rx_sig_f = 433920000;
  if (U.rx_sig_f > FREQUENCY_MAX) U.rx_sig_f = FREQUENCY_MAX;
  freq_t sp = dt_rx_spans[U.rx_span % DT_RX_SPANS];
  freq_t f0 = U.rx_sig_f > sp / 2 + 50000 ? U.rx_sig_f - sp / 2 : 50000;
  freq_t f1 = f0 + sp;
  if (f1 > FREQUENCY_MAX) { f1 = FREQUENCY_MAX; f0 = f1 > sp + 50000 ? f1 - sp : 50000; }
  U.rx_hold_valid = 0;
  dt_apply_span_raw(f0, f1);
}

static float dt_rx_point_dbm(int k) {
  float re = measured[1][k][0], im = measured[1][k][1];
  float p2 = re * re + im * im;
#ifdef NANOVNA_F303
  float bw_div = (float)(config._bandwidth + 1);
  p2 /= (bw_div * bw_div);
#endif
  float db = p2 > 1e-12f ? (vna_log10f_x_10(p2) - 42.0f) : -118.0f;
  if (db < -118.0f) db = -118.0f;
  if (db > 5.0f)    db = 5.0f;
  return db;
}

static const char *dt_rx_service(freq_t f) {
  if (f >= 145480000 && f <= 145520000) return "FM Çağrı";
  if (f >= 144780000 && f <= 144820000) return "APRS";
  if (f >= 144280000 && f <= 144320000) return "SSB Çağrı";
  if (f >= 144000000 && f <= 146000000) return "2m Amatör";
  if (f >= 446000000 && f <= 446200000) return "PMR446";
  if (f >= 433050000 && f <= 434800000) return "ISM 433";
  if (f >= 430000000 && f <= 440000000) return "70cm";
  if (f >= 863000000 && f <= 870000000) return "LoRa 868";
  if (f >= 87500000  && f <= 108000000) return "FM Radyo";
  if (f >= 118000000 && f <= 137000000) return "Hava";
  if (f >= 26960000  && f <= 27410000)  return "CB 27";
  return "RF Sinyal";
}

static uint8_t dt_rx_stars(float dbm) {
  return dbm > -35.0f ? 5 : dbm > -50.0f ? 4 : dbm > -68.0f ? 3 : dbm > -82.0f ? 2 : dbm > -92.0f ? 1 : 0;
}

static void dt_rx_update_hold(void) {
  if (!U.have || sweep_points < 2) return;
  for (int i = 0; i < DT_S21_REF_N; i++) {
    int k = i * (sweep_points - 1) / (DT_S21_REF_N - 1);
    float d = dt_rx_point_dbm(k);
    int v = (int)(d + (d >= 0 ? 0.5f : -0.5f));
    if (v < -120) v = -120;
    if (v > 10)   v = 10;
    if (!U.rx_hold_valid || v > dt_rx_hold[i]) dt_rx_hold[i] = (int8_t)v;
  }
  U.rx_hold_valid = 1;
}

static void dt_build_model(void) {
  memset(&M, 0, sizeof M);
  M.theme = DT_THEME_IDX;
  M.battery = dt_battery_pct();
  M.cal = -1;
  M.sel = U.sel;
  M.hold = U.hold_on;
  M.z75 = (DT_CFG_FLAGS & DT_FLAG_Z75) != 0;
  M.help = dt_help_text(U.view) != NULL;
  switch (U.view) {
  case V_HELP:
    M.screen = DT_SCR_HELP; M.title = "YARDIM";
    M.note = dt_help_text(U.help_from);
    M.help = 0;
    dt_set_keys("GERİ", NULL, NULL, NULL);
    break;
  case V_MENU: {
    static const char *const labels[M_COUNT] = {"Anten Kontrol", "Çoklu Bant Tara", "Canlı Ölçüm", "SWR Grafiği", "Kablo Kontrol",
                                                "Kayıtlı Sonuçlar", "Kalibrasyon", "Gelişmiş",
#ifndef DT_V2
                                                "AI Asistan",
#endif
                                                "Ayarlar"};
    bool any_cal = dt_own_cal();                   // starters alone still say START HERE
    M.screen = DT_SCR_MENU; M.title = "ANA MENÜ"; M.numbered = 1;
    M.cal = dt_cal_state();
    for (int i = 0; i < M_COUNT; i++) M.items[i].label = labels[i];
    M.items[M_CHECK].value = dt_band >= 0 ? dt_bands[dt_band].name : NULL;
    M.items[M_MULTI].value = dt_groups[U.multi_group].name;
    M.items[M_TUNE].value = "tek frekans";
    M.items[M_CABLE].value = dt_vf_on() ? "Özel" : dt_coax[DT_COAX_IDX].name;
    { static char cnt[16]; int n = dt_saved_count();
      if (n) { char *p = dt_fmt_uint(cnt, n); strcpy(p, " kayıt"); M.items[M_SAVED].value = cnt; }
      else M.items[M_SAVED].value = "yok"; }
    M.items[M_SWR].value = dt_band >= 0 ? dt_bands[dt_band].name : NULL;
    M.items[M_ADV].value = "S21, TDR, LC";
#ifndef DT_V2
    M.items[M_AI].value = U.ai_state == 4 ? "WI-FI AP" : U.ai_state == 2 ? "hazır" : "ESP32-C3";
    M.items[M_AI].value_good = (U.ai_state == 2 || U.ai_state == 4);
#endif
    M.items[M_CAL].value = !any_cal ? "BAŞLA" : dt_cal_state() == 1 ? "OK" : "GEREKLİ";
    M.items[M_CAL].value_good = any_cal && dt_cal_state() == 1;
    M.items[M_CAL].value_warn = !M.items[M_CAL].value_good;
    M.n_items = M_COUNT;
#ifdef DT_FV2
    if (dt_owner[0]) M.owner = dt_owner;
#endif
    M.note = !any_cal ? (dt_any_cal_slot() >= 0
                          ? "Dahili temel kalibrasyonlarla hemen kaba ölçüm yapabilirsiniz. Gerçek doğruluk için kitinizle kalibre edin (~1 dk)."
                          : "Henüz kalibrasyon yok. Kalibrasyon ile başlayın: yaklaşık 1 dakika sürer ve tek sefer yapılır.")
                      : dt_menu_notes[U.sel < M_COUNT ? U.sel : 0];
    dt_set_keys("GERİ", "YUKARI", "AŞAĞI", "AÇ");
    break;
  }
  case V_ADV: {
    static const char *const labels[A_COUNT] = {
      "Smith Grafiği", "R + jX Grafiği", "Filtre Testi Pro", "TDR Kablo Arıza",
      "L-Ağı Eşleştirme", "LC / Kristal Ölçer", "Serbest Tarama",
      "RF Sinyal Üreteci", "Bant Tarayıcı P2", "Sinyal Kontrol P2", "Koaks Testi"
    };
    M.screen = DT_SCR_MENU; M.title = "GELİŞMİŞ"; M.numbered = 1;
    M.cal = dt_cal_state();
    for (int i = 0; i < A_COUNT; i++) M.items[i].label = labels[i];
    M.items[A_SMITH].value = M.items[A_RX].value = dt_band >= 0 ? dt_bands[dt_band].name : "serbest";
    M.items[A_S21].value = "S21 P1->P2";
    M.items[A_TDR].value = "mesafe";
    M.items[A_LMATCH].value = "nH / pF";
    M.items[A_LC].value = "L/C/Fs";
    M.items[A_SPAN].value = "özel";
    M.items[A_GEN].value = "CW PORT 1";
    M.items[A_RXSCAN].value = "deneysel";
    M.items[A_RXSIG].value = "deneysel";
    M.items[A_COAXT].value = "Z0, VF";
    M.n_items = A_COUNT;
    M.note = dt_adv_notes[U.sel < A_COUNT ? U.sel : 0];
    dt_set_keys("MENÜ", "YUKARI", "AŞAĞI", "AÇ");
    break;
  }
  case V_CHECK: {
    M.screen = DT_SCR_CHECK; M.title = "ANTEN KONTROL";
    M.band = dt_band >= 0 ? dt_bands[dt_band].name : NULL;
    M.cal = dt_cal_state();
    M.uncal = !dt_cal_ok();
#ifndef DT_V2
    M.ai_btn = 1;
#endif
    const dt_saved_t *ref = U.cmp_seq ? dt_saved_find(U.cmp_seq) : NULL;
    if (!ref || ref->band != dt_band) { ref = NULL; U.cmp_seq = 0; }
    dt_set_keys("MENÜ", DT_KEY_DOWN, ref ? "KAPAT" : "BANT", DT_KEY_UP);
    M.keys[4] = M.uncal ? "KAL" : "KAYDET";
    if (ref) {
      static char title[24], lbl[32];          // "KIYAS #65535"
      strcpy(title, "KIYAS #"); dt_fmt_uint(title + 7, ref->seq);
      M.title = title;
      strcpy(lbl, "eski "); dt_saved_text(lbl + 5, ref);
      M.ref_curve = ref->curve; M.ref_n = ref->curve_n; M.ref_f0 = ref->f0; M.ref_f1 = ref->f1; M.ref_label = lbl;
    }
    M.f0 = frequency0; M.f1 = frequency1;
    M.target = dt_target_freq ? dt_target_freq : get_sweep_frequency(ST_CENTER);
    M.mode = dt_band >= 0 ? dt_mode_name(dt_mode) : NULL;
    if (dt_band >= 0) { M.band_lo = dt_band_lo(dt_band); M.band_hi = dt_band_hi(dt_band); }
    if (U.have) {
      M.flags = U.res.flags; M.swr = U.res.swr; M.r = U.res.r; M.x = U.res.x;
      M.f_dip = U.res.f_dip; M.bw = U.res.bw_hi - U.res.bw_lo;
      dt_at_freq(M.target, &M.t_swr, &M.t_r, &M.t_x);
      // Stars rate the SWR at the target: that's where you'll operate
      if ((U.res.flags & DTM_VALID) && !(U.res.flags & DTM_OPEN) && !M.uncal && M.cal != 2) M.stars = dt_stars(M.t_swr);   // no stars for rough readings (none or a starter)
      if (M.band_hi > M.band_lo) { M.swr_edge_lo = dt_swr_at_freq(M.band_lo); M.swr_edge_hi = dt_swr_at_freq(M.band_hi); }
      int n = sweep_points < DT_CURVE_MAX ? sweep_points : DT_CURVE_MAX;
      for (int i = 0; i < n; i++) M.curve[i] = dt_swr_point(i * (sweep_points - 1) / (n - 1));
      M.curve_n = n;
    }
    break;
  }
  case V_MULTI: {
    int first = dt_groups[U.multi_group].first;
    M.screen = DT_SCR_LIST; M.title = "ÇOKLU BANT";
    for (int i = 0; i < U.multi_n; i++) {
      M.items[i].label = dt_bands[first + i].name;
      char *t = dt_multi_txt[i];
      switch (U.multi_state[i]) {
        case 1: {
          if (!(U.multi_swr[i] < 5.0f)) {                  // no usable dip in this band
            M.items[i].value = "YÜKSEK"; M.items[i].value_warn = 1;
            break;
          }
          char *p = dt_fmt_fixed(t, U.multi_swr[i], 2);
          *p++ = ' '; *p++ = '\x80'; *p++ = ' ';
          dt_fmt_fixed(p, U.multi_f[i] / 1e6f, U.multi_f[i] >= 100000000 ? 2 : 3);
          M.items[i].value = t;
          M.items[i].value_good = U.multi_swr[i] <= 1.5f;
          M.items[i].value_warn = U.multi_swr[i] > 2.0f;
          M.items[i].stars = dt_stars(U.multi_swr[i]);
          break;
        }
        case 2: M.items[i].value = "KAL YOK"; M.items[i].value_warn = 1; break;
        case 3: M.items[i].value = "taranıyor..."; break;
        default: M.items[i].value = "-"; break;
      }
    }
    M.n_items = U.multi_n;
    M.note = U.multi_busy ? "Bantlar sırayla taranıyor..." :
             "En iyi SWR ve MHz frekansı. Ayarlamak için bir bant seçin. GRUP: HF, VHF/UHF, LoRa veya diğerleri.";
    dt_set_keys("MENÜ", "GRUP", "TARA", "AÇ");
    break;
  }
  case V_GROUPS:
    M.screen = DT_SCR_LIST; M.title = "BANTLAR";
    for (int i = 0; i < DT_GROUPS; i++) { M.items[i].label = dt_groups[i].name; M.items[i].value = dt_groups[i].span; }
    M.n_items = DT_GROUPS;
    M.note = "Önce grup, sonra bant seçin. Kalibrasyonu olmayan bantlar doğrudan kalibrasyona geçer.";
    dt_set_keys(dt_band >= 0 ? "GERİ" : "MENÜ", "YUKARI", "AŞAĞI", "SEÇ");
    break;
  case V_BANDS: {
    M.screen = DT_SCR_LIST; M.title = dt_groups[U.group].name;
    int first = dt_groups[U.group].first, n = dt_groups[U.group].count;
    for (int i = 0; i < n && i < DT_LIST_MAX; i++) {
      int slot = dt_band_cal_slot(first + i);
      M.items[i].label = dt_bands[first + i].name;
      M.items[i].value = slot >= 0 ? dt_slot_name(slot) : "KAL YOK";
      M.items[i].value_warn = slot < 0;
    }
    M.n_items = n;
    dt_set_keys("GERİ", "YUKARI", "AŞAĞI", "SEÇ");
    break;
  }
  case V_CAL_SETUP:
    M.screen = DT_SCR_LIST; M.title = "KALİBRASYON"; M.cal = dt_cal_state();
    for (int i = 0; i < DT_CAL_PRESETS; i++) M.items[i].value = dt_cal_ranges[i].span;
    M.items[0].label = "HF tüm bantlar"; M.items[1].label = "VHF / UHF"; M.items[2].label = "LoRa / 33cm";
#ifdef DT_V2
#ifdef DT_F1
    M.items[3].label = "1 - 1.3 GHz";
#else
    M.items[3].label = "1 - 3 GHz";
#endif
#endif
    M.n_items = DT_CAL_PRESETS;
    if (dt_band >= 0) { M.items[DT_CAL_PRESETS].label = "Yalnızca bu bant"; M.items[DT_CAL_PRESETS].value = dt_bands[dt_band].name; M.n_items = DT_CAL_PRESETS + 1; }
    M.note = "Kitteki OPEN, SHORT ve LOAD parçaları gerekir. Yaklaşık 1 dakika sürer; ardından bu aralıktaki tüm bantlar hazır olur.";
    dt_set_keys("MENÜ", "YUKARI", "AŞAĞI", "BAŞLAT");
    break;
  case V_CAL_STEP:
    M.screen = DT_SCR_CAL_STEP; M.cal_name = dt_cal_name;
    M.cal_step = U.cal_step; M.cal_done_mask = U.cal_done; M.cal_warn = U.cal_warn; M.cal_busy = U.cal_busy;
    M.key_wide_last = 1;
    if (U.cal_busy)      dt_set_keys("GERİ", "ÖLÇÜLÜYOR", NULL, NULL);
    else if (U.cal_warn == 5) dt_set_keys("GERİ", "OPEN TEKRAR", NULL, NULL);
    else if (U.cal_warn == 4) dt_set_keys("GERİ", "YOKSAY", "OPEN TEKRAR", NULL);
    else if (U.cal_warn) dt_set_keys("GERİ", "YOKSAY", "TEKRAR ÖLÇ", NULL);
    else                 dt_set_keys("GERİ", "ÖLÇ", NULL, NULL);
    break;
  case V_CAL_DONE: {
    M.screen = DT_SCR_CAL_DONE; M.title = "KALİBRASYON"; M.cal = 1; M.cal_save_bad = U.cal_save_bad;
    M.cal_name = dt_cal_name; M.cal_lo = cal_frequency0; M.cal_hi = cal_frequency1; M.cal_points = cal_sweep_points;
    int first = -1, last = -1;
    for (int b = 0; b < DT_BAND_COUNT && M.cal_band_n < 12; b++)
      if (dt_band_lo(b) >= cal_frequency0 && dt_band_hi(b) <= cal_frequency1) {
        M.cal_band_list[M.cal_band_n++] = dt_bands[b].name;
        if (first < 0) first = b;
        last = b;
      }
    static char span[24];
    if (first >= 0) {
      char *p = span;
      for (const char *s = dt_bands[first].name; *s; ) *p++ = *s++;
      if (last != first) { *p++ = ' '; *p++ = '\x83'; *p++ = ' '; for (const char *s = dt_bands[last].name; *s; ) *p++ = *s++; }
      *p = 0;
      M.cal_bands = span;
    } else M.cal_bands = "-";
    M.key_wide_last = 1;
    dt_set_keys("MENÜ", "TEKRAR", "ANTEN KONTROL", NULL);
    break;
  }
  case V_SETTINGS: {
    static char bright[8];
    char *p = dt_fmt_uint(bright, config._brightness); p[0] = '%'; p[1] = 0;
    M.screen = DT_SCR_LIST; M.title = "AYARLAR";
    M.items[S_THEME].label = "Tema";               M.items[S_THEME].value = dt_themes[M.theme].name;
    M.items[S_THEME].theme_swatch = 1;
    M.items[S_BRIGHT].label = "Parlaklık";         M.items[S_BRIGHT].value = bright;
#ifdef DT_V2
    // The SAA-2N's panel sits the other way round from the H4's: its upright
    // view is the alternative rotation, which the V2 host sets as its default
    M.items[S_SCREEN].label = "Ekran";             M.items[S_SCREEN].value = (DT_CFG_FLAGS & DT_FLAG_ROT_ALT) ? "Normal" : "Ters";
#else
    { static const char *const rot_names[4] = {"Portlar üstte", "Dikey Ters", "Yatay", "Yatay Ters"};
      int rm = (DT_IS_LAND ? 2 : 0) | ((DT_CFG_FLAGS & DT_FLAG_ROT_ALT) ? 1 : 0);
      M.items[S_SCREEN].label = "Ekran";           M.items[S_SCREEN].value = rot_names[rm]; }
#endif
    M.items[S_JOG].label = "Tekerlek yönü";        M.items[S_JOG].value = (DT_CFG_FLAGS & DT_FLAG_JOG_REV) ? "Ters" : "Normal";
#ifdef DT_FV2
    M.items[S_TOUCH].label = "Dokunmatik kal.";    M.items[S_TOUCH].value = "3 artı";
#else
    M.items[S_TOUCH].label = "Dokunmatik kal.";    M.items[S_TOUCH].value = "yatay ekran";
#endif
#if !defined(DT_V2) && !defined(DT_NO_SD)
    M.items[S_BACKUP].label = "SD'ye yedekle";     M.items[S_BACKUP].value = U.sel == S_BACKUP && U.sd_msg ? U.sd_msg : "kalibrasyon";
    M.items[S_RESTORE].label = "SD'den yükle";     M.items[S_RESTORE].value = U.sd_armed ? "tekrar bas" :
                                                     U.sel == S_RESTORE && U.sd_msg ? U.sd_msg : "slotları yazar";
    M.items[S_RESTORE].value_warn = U.sd_armed;
#endif
    M.items[S_REF].label = "Referans";             M.items[S_REF].value = (DT_CFG_FLAGS & DT_FLAG_Z75) ? "75 " OHM : "50 " OHM;
    M.items[S_ITU].label = "ITU bölgesi";          M.items[S_ITU].value = dt_itu_name(dt_itu);
    { static const char *const gen[3] = {"Si5351", "MS5351", "SWC5351"};
      M.items[S_GEN].label = "Üreteç çipi";        M.items[S_GEN].value = gen[config._band_mode < 3 ? config._band_mode : 0]; }
    M.items[S_DFU].label = "Yazılım güncelle";     M.items[S_DFU].value = U.dfu_armed ? "tekrar bas" : "DFU modu";
    M.items[S_DFU].value_warn = U.dfu_armed;
    M.items[S_ABOUT].label = "Hakkında";
    M.n_items = S_COUNT;
    M.note =
#if !defined(DT_V2) && !defined(DT_NO_SD)
             U.sel == S_BACKUP || U.sel == S_RESTORE
           ? "Kalibrasyonlar karttaki DIPSTICK klasörüne kaydedilir. SD'den yükle hepsini geri getirir."
           :
#endif
             U.sel == S_GEN ? "H4 osilatör çipiyle eşleşmelidir (yeni cihazların çoğu MS5351). Yanlış = 300 MHz üstü hatalı."
           : U.sel == S_DFU ? "İki kez basın: ekran kararır, USB'den yeni yazılıma hazır olur. İptal için kapatıp açın."
           : U.sel == S_REF ? "TV koaksı ve 75 " OHM " antenler için 75 " OHM ". Kalibrasyonu yine normal 50 " OHM " LOAD ile yapın."
           : U.sel == S_ITU ? "IARU Bölge 1 Avrupa/Türkiye, 2 Amerika, 3 Asya-Pasifik. MOD hedefleri ve bant kenarlarını ayarlar."
           : U.sel == S_TOUCH ? "Parmak ucu yerine kalem veya tırnak ucu kullanın, aksi halde dokunuşlar biraz kayabilir."
#if defined(DT_FV2)
           : "DEĞİŞTİR ile ayarları değiştirin. Tekerlek yönü sol ve sağ tuşları ters çevirir.";
#elif defined(DT_V2)
           : "DEĞİŞTİR ile ayarları değiştirin. Görüntü baş aşağı ise Ekran ayarını çevirin.";
#else
           : "DEĞİŞTİR ile ayarları değiştirin. Ekran ayarı Dikey / Yatay modlar arasında geçiş yapar.";
#endif
    dt_set_keys("MENÜ", "YUKARI", "AŞAĞI", "DEĞİŞTİR");
    break;
  }
  case V_ABOUT:
    M.screen = DT_SCR_ABOUT; M.title = "HAKKINDA";
    M.stamp = U.about_taps >= 5;                     // easter egg: tap the About screen 5 times
#if defined(DT_FV2)
    M.version = dt_fv2_about[0] ? dt_fv2_about : DT_VERSION " \x80 " DT_FV2_NAME DT_FV2_VERSION;
#elif defined(DT_V2)
    M.version = DT_VERSION " \x80 V2_2 / SAA-2N port";
#else
    M.version = DT_VERSION "-TR \x80 NanoVNA-D 1.2.52";
#endif
    dt_set_keys("GERİ", NULL, NULL, NULL);
    break;
  case V_TUNE:
    M.screen = DT_SCR_TUNE; M.title = "CANLI ÖLÇÜM";
    M.cal = dt_slot_state(U.tune_cal);             // STARTER when the slot in use is one
    M.uncal = U.tune_cal < 0;
#ifndef DT_V2
    M.ai_btn = 1;
#endif
    for (int b = 0; b < DT_BAND_COUNT; b++)
      if (U.tune_f >= dt_band_lo(b) && U.tune_f <= dt_band_hi(b)) { M.band = dt_bands[b].name; break; }
    M.tune_f = U.tune_f; M.tune_step = dt_tune_steps[U.tune_step];
    if (U.tune_have) {
      M.flags = DTM_VALID | (U.tune_swr > 50.0f || U.tune_swr != U.tune_swr ? DTM_OPEN : 0);
      M.swr = U.tune_swr; M.r = U.tune_r; M.x = U.tune_x;
      M.tune_best = U.tune_best;
      if (!(M.flags & DTM_OPEN) && !M.uncal && M.cal != 2) M.stars = dt_stars(U.tune_swr);
    }
    dt_set_keys("MENÜ", "ADIM", "\x81", "+");
    M.keys[4] = "FREK";
    break;
  case V_CHART: {
    static const char *const titles[DT_CHART_COUNT] = {
      "SWR GRAFİĞİ", "SMITH GRAFİĞİ", "R + jX GRAFİĞİ", "S21 FİLTRE / BALUN", "TDR KABLO ARIZA"
    };
    M.screen = DT_SCR_CHART; M.title = titles[U.chart < DT_CHART_COUNT ? U.chart : 0];
    M.chart = U.chart;
    M.band = dt_band >= 0 ? dt_bands[dt_band].name : NULL;
    M.cal = dt_cal_state();
    M.f0 = frequency0; M.f1 = frequency1;
#ifndef DT_V2
    M.ai_btn = 1;
#endif
    if (dt_band >= 0) { M.band_lo = dt_band_lo(dt_band); M.band_hi = dt_band_hi(dt_band); }
    if (U.have && sweep_points >= 2) {
      if (U.chart == DT_CHART_S21) {
        int n = DT_CHART_MAX, peak = 0, dip_i = 0;
        float max_db = -120.0f, min_db = 120.0f;
        for (int i = 0; i < n; i++) {
          int k = i * (sweep_points - 1) / (n - 1);
          float db = dt_s21_point_db(i, k);
          M.ca[i] = db; M.cb[i] = 0;
          if (db > max_db) { max_db = db; peak = i; }
          if (db < min_db) { min_db = db; dip_i = i; }
        }
        M.chart_n = n;
        if (!U.mk_set) U.mk = peak;
        if (U.mk >= n) U.mk = n - 1;
        M.mk = U.mk;
        int mk_k = U.mk * (sweep_points - 1) / (n - 1);
        M.swr = M.ca[U.mk];
        M.r = max_db; M.t_swr = min_db;
        M.x = vna_atan2f(measured[1][mk_k][1], measured[1][mk_k][0]) * 57.29578f;
        M.mk_f = getFrequency(mk_k);
        M.cal_warn = U.s21_ref_ok;
        // Filter Test Pro: classify filter type + -3dB edges + -40/-20dB stopband & Shape Factor
        int lo = peak, hi = peak;
        while (lo > 0 && M.ca[lo - 1] >= max_db - 3.0f) lo--;
        while (hi < n - 1 && M.ca[hi + 1] >= max_db - 3.0f) hi++;
        uint8_t ftype = 0;
        bool left_down  = (M.ca[0] < max_db - 6.0f);
        bool right_down = (M.ca[n - 1] < max_db - 6.0f);
        if (left_down && right_down && (max_db - min_db) > 6.0f) ftype = 1;       // Band-pass
        else if (!left_down && right_down)                       ftype = 2;       // Low-pass
        else if (left_down && !right_down)                       ftype = 3;       // High-pass
        else if (dip_i > 2 && dip_i < n - 3 && (max_db - min_db) > 10.0f) ftype = 4; // Notch
        if (hi > lo && (lo > 0 || hi < n - 1)) {
          freq_t flo = getFrequency(lo * (sweep_points - 1) / (n - 1));
          freq_t fhi = getFrequency(hi * (sweep_points - 1) / (n - 1));
          M.band_lo = flo; M.band_hi = fhi;
          M.bw = fhi > flo ? fhi - flo : 0;
          // Stopband width at -40 dB (fallback -20 dB if dynamic range < 40 dB)
          float drop = (max_db - min_db >= 40.0f) ? 40.0f : 20.0f;
          if (drop >= 40.0f) ftype |= 0x10;
          int slo = peak, shi = peak;
          while (slo > 0 && M.ca[slo - 1] >= max_db - drop) slo--;
          while (shi < n - 1 && M.ca[shi + 1] >= max_db - drop) shi++;
          if (shi > slo && (slo > 0 || shi < n - 1)) {
            freq_t sflo = getFrequency(slo * (sweep_points - 1) / (n - 1));
            freq_t sfhi = getFrequency(shi * (sweep_points - 1) / (n - 1));
            M.target = sfhi > sflo ? sfhi - sflo : 0;
            if (M.bw > 0 && M.target > 0) M.t_r = (float)M.target / (float)M.bw;
          }
        }
        M.flags = ftype;
      } else if (U.chart == DT_CHART_TDR) {
        float d_max = 10.0f; int pk = 0;
        dt_calc_tdr(&d_max, &pk);
        M.chart_n = 64;
        M.cab_len = d_max;
        M.cab_vf = dt_vf_on() ? dt_vf_hh() / 100.0f : dt_coax[DT_COAX_IDX].vf;
        M.cab_feet = !(DT_CFG_FLAGS & DT_FLAG_METRES);
        if (!U.mk_set) U.mk = (uint8_t)pk;
        if (U.mk >= 64) U.mk = 63;
        M.mk = U.mk;
        M.swr = (float)M.mk * d_max / 63.0f;
        M.r = M.ca[M.mk];
        M.x = M.cb[M.mk];
        M.t_swr = (float)pk * d_max / 63.0f;
      } else {
        int n = DT_CHART_MAX, best = 0;
        float bs = INFINITY;
        for (int i = 0; i < n; i++) {
          int k = i * (sweep_points - 1) / (n - 1);
          float gr, gi, r, x;
          dt_point(k, &gr, &gi, &r, &x);
          float s = dt_swr_point(k);
          if (s < bs) { bs = s; best = i; }
          if (U.chart == DT_CHART_SWR)        { M.ca[i] = s; M.cb[i] = 0; }
          else if (U.chart == DT_CHART_SMITH) { M.ca[i] = gr; M.cb[i] = gi; }
          else                                { M.ca[i] = r; M.cb[i] = x; }
        }
        M.chart_n = n;
        if (!U.mk_set) U.mk = best;
        if (U.mk >= n) U.mk = n - 1;
        M.mk = U.mk;
        int k = U.mk * (sweep_points - 1) / (n - 1);
        float gr, gi;
        dt_point(k, &gr, &gi, &M.r, &M.x);
        M.swr = dt_swr_point(k);
        M.mk_f = getFrequency(k);
      }
    }
    if (U.chart == DT_CHART_S21) {
      M.note = U.s21_ref_ok ? "PORT 1 -> DUT -> PORT 2. Tekerlek: işaretçi."
                            : "Önce P1-P2 kablosuyla THRU tuşuna basın.";
      dt_set_keys(U.chart_adv ? "GERİ" : "MENÜ", "THRU", U.hold_on ? "DEVAM" : "HOLD", "GRAFİK");
    } else if (U.chart == DT_CHART_TDR) {
      M.note = "PORT 1'e kabloyu takın. Tekerlek/dokun: mesafe.";
      dt_set_keys(U.chart_adv ? "GERİ" : "MENÜ", M.cab_feet ? "M" : "FT", U.hold_on ? "DEVAM" : "HOLD", "GRAFİK");
    } else {
      M.note = !M.cal ? "KAL YOK: ölçümler yaklaşık" : "Tekerlek işaretçiyi kaydırır. Bas: sonraki grafik";
      dt_set_keys(U.chart_adv ? "GERİ" : "MENÜ", DT_KEY_DOWN, DT_KEY_UP, "GRAFİK");
    }
    break;
  }
  case V_LMATCH: {
    M.screen = DT_SCR_LMATCH; M.title = "L-AĞI EŞLEŞTİRME";
    M.band = dt_band >= 0 ? dt_bands[dt_band].name : NULL;
    M.cal = dt_cal_state();
#ifndef DT_V2
    M.ai_btn = 1;
#endif
    M.target = dt_target_freq ? dt_target_freq : get_sweep_frequency(ST_CENTER);
    M.cal_step = U.lmatch_hp ? 1 : 0;
    if (U.have) {
      dt_at_freq(M.target, &M.t_swr, &M.t_r, &M.t_x);
      M.cal_done_mask = (uint8_t)dt_calc_lmatch(M.target, M.t_r, M.t_x, M.t_swr, dt_port_z(), U.lmatch_hp != 0, &M.r, &M.x, &M.swr);
    }
    dt_set_keys("GERİ", "LP / HP", U.hold_on ? "DEVAM" : "HOLD", "AI");
    break;
  }
  case V_LC: {
    M.screen = DT_SCR_LC; M.title = U.lc_xtal ? "KRİSTAL ÖLÇER" : "LC ÖLÇER";
    M.cal = dt_cal_state();
    M.f0 = frequency0; M.f1 = frequency1;
    M.cal_step = U.lc_xtal ? 1 : 0;
#ifndef DT_V2
    M.ai_btn = 1;
#endif
    dt_calc_lc_model();
    dt_set_keys("GERİ", U.lc_xtal ? "LC MODU" : "KRİSTAL", "ARALIK", U.hold_on ? "DEVAM" : "HOLD");
    break;
  }
  case V_SPAN: {
    static char sf0[18], sf1[18];
    if (!U.cust_f0 || U.cust_f1 <= U.cust_f0) { U.cust_f0 = 88000000; U.cust_f1 = 108000000; }
    dt_fmt_freq(sf0, U.cust_f0);
    dt_fmt_freq(sf1, U.cust_f1);
    M.screen = DT_SCR_LIST; M.title = "SERBEST TARAMA"; M.cal = dt_cal_state();
    M.items[0].label = "Başlangıç";    M.items[0].value = sf0; M.items[0].value_good = 1;
    M.items[1].label = "Bitiş";        M.items[1].value = sf1; M.items[1].value_good = 1;
    M.items[2].label = "FM Radyo";     M.items[2].value = "88 - 108 MHz";
    M.items[3].label = "Hava Bandı";   M.items[3].value = "118 - 137 MHz";
    M.items[4].label = "PMR 446";      M.items[4].value = "446 - 447 MHz";
    M.items[5].label = "Geniş Tarama"; M.items[5].value = "1 - 500 MHz";
    M.items[6].label = "SWR Grafiği";  M.items[6].value = "TARA";
    M.items[7].label = "S21 Filtre";   M.items[7].value = "TARA";
    M.items[8].label = "TDR Kablo";    M.items[8].value = "TARA";
    M.items[9].label = "LC / Kristal"; M.items[9].value = "TARA";
    M.n_items = 10;
    M.note = "Başlangıç/Bitiş girin veya hazır aralık seçip alttan ölçümü başlatın.";
    dt_set_keys("GERİ", "YUKARI", "AŞAĞI", "SEÇ");
    break;
  }
  case V_CABLE: {
    // The list previews length from the highlighted cable. Otherwise a saved
    // custom velocity factor wins over the named coax.
    int ci = U.cab_pick ? U.cab_pick_sel : DT_COAX_IDX;
    if (ci < 0 || ci >= DT_COAX_COUNT) ci = 0;
    float vf = dt_coax[ci].vf;
    const char *cname = dt_coax[ci].name;
    if (!U.cab_pick && !U.vf_edit && dt_vf_on()) { vf = dt_vf_hh() / 100.0f; cname = "Özel"; }
    M.screen = DT_SCR_CABLE; M.title = U.vf_edit ? "ÖZEL VF" : "KABLO KONTROL";
#ifndef DT_V2
    if (!U.vf_edit && !U.cab_pick) M.ai_btn = 1;
#endif
    { int cs = dt_cal_slot_for(3000000, 28000000);   // the HF calibration Cable Check measures with
      M.cal = dt_slot_state(cs >= 0 ? cs : dt_any_cal_slot()); }
    M.cab_busy = U.cab_busy; M.cab_nocal = U.cab_nocal;
    M.cab_flags = U.cab.flags;
    M.cab_len = DT_C_MPS * vf * U.cab.delay / 2;
    M.cab_vf = vf; M.cab_coax = cname;
    M.cab_feet = !(DT_CFG_FLAGS & DT_FLAG_METRES);
    M.cab_loss_hf = U.cab_loss_hf; M.cab_loss_vhf = U.cab_loss_vhf;
    if (U.cab_band >= 0 && U.cab_loss_band >= 0) {
      M.cab_band = dt_bands[U.cab_band].name; M.cab_loss_band = U.cab_loss_band;
      M.cab_band_hf = dt_band_hi(U.cab_band) < 45000000;
    }
    M.coax_open = U.cab_pick && !U.vf_edit;
    M.coax_n = DT_COAX_COUNT < DT_COAX_LIST_MAX ? DT_COAX_COUNT : DT_COAX_LIST_MAX;
    M.coax_sel = ci;
    for (int i = 0; i < M.coax_n; i++) { M.coax_name[i] = dt_coax[i].name; M.coax_vf[i] = dt_coax[i].vf; }
    M.vf_edit = U.vf_edit; M.vf_n = U.vf_n; M.vf_d0 = U.vf_d0; M.vf_d1 = U.vf_d1;
    M.vf_key = U.vf_key; M.vf_err = U.vf_err;
    if (U.vf_edit)       dt_set_keys("İPTAL", "TAMAM", NULL, NULL);
    else if (U.cab_pick) dt_set_keys("İPTAL", "ÖZEL", "SEÇ", NULL);
    else                 dt_set_keys("MENÜ", "KOAKS", M.cab_feet ? "M" : "FT", "TABLO");
    if (!U.cab_pick && !U.vf_edit) M.keys[4] = "ÖLÇ";
    M.key_wide_last = 1;
    break;
  }
  case V_COAXT: {
    static char len[12], stepv[12];
    bool feet = !(DT_CFG_FLAGS & DT_FLAG_METRES);
    M.screen = DT_SCR_COAXT; M.title = "KOAKS TESTİ";
    M.cx_step = U.cx_step; M.cx_busy = U.cx_busy;
    M.cx_unit = feet ? "ft" : "m";
    if (U.cx_len10) { dt_fmt_fixed(len, U.cx_len10 / 10.0f, 1); M.cx_len = len; }
    { static const char *const st[3] = {"0.1", "1", "10"}; char *p = dt_cat(stepv, st[U.cx_lstep % 3]); p = dt_cat(p, " "); dt_cat(p, M.cx_unit); M.cx_stepv = stepv; }
    static const char *const msgs[] = {NULL,
      "Ölçüm yok: önce HF tüm bantlar kalibrasyonu yapın (kısa kablolar için VHF/UHF).",
      "Sinyalin çoğu uzak uçta emiliyor: anteni veya yükü çıkarın.",
      "Bu tarama için çok uzun.",
      "Uzak uç kısa devre okunmadı. Kısa devreyi kontrol edip tekrar ÖLÇ'e basın.",
      "Uzak uç kısa devre okundu. Açık bırakın (açıksa kabloda arıza var) ve tekrar ÖLÇ'e basın."};
    M.cx_msg = U.cx_err < 6 ? msgs[U.cx_err] : NULL;
    M.cx_z0 = U.cx_z0; M.cx_delay = U.cx.delay / 2;
    float lm = dt_cx_len_m();
    M.cx_vf = lm > 0 && U.cx.delay > 0 ? 2.0f * lm / (DT_C_MPS * U.cx.delay) : 0;
    if (U.cx_step == 0)      { dt_set_keys("GERİ", "ADIM", "\x81", "+"); M.keys[4] = "İLERİ"; }
    else if (U.cx_step < 3)  { dt_set_keys("GERİ", "ÖLÇ", NULL, NULL); M.key_wide_last = 1; }
    else if (dt_cx_vf_ok())  dt_set_keys("GERİ", feet ? "M" : "FT", "TEKRAR", "VF KULLAN");
    else                     dt_set_keys("GERİ", feet ? "M" : "FT", "TEKRAR", NULL);
    break;
  }
  case V_CABLE_TBL: {
    float vf_now = dt_vf_on() ? dt_vf_hh() / 100.0f : dt_coax[DT_COAX_IDX].vf;
    float len = DT_C_MPS * vf_now * U.cab.delay / 2;
    bool feet = !(DT_CFG_FLAGS & DT_FLAG_METRES);
    bool ok = (U.cab.flags & DT_CABLE_VALID) && !(U.cab.flags & DT_CABLE_LOADED) && !(U.cab.flags & DT_CABLE_ALIAS) && len > 0.5f;
    M.screen = DT_SCR_LIST; M.title = "KABLO KAYBI";
    for (int i = 0; i < DT_LOSS_TBL; i++) {
      M.items[i].label = dt_loss_tbl[i].name;
      if (U.cab_tbl[i] < 0 || !U.cab.flags || (U.cab.flags & DT_CABLE_LOADED)) { M.items[i].value = "-"; continue; }
      char *p = dt_fmt_fixed(dt_row_buf.cab[i], U.cab_tbl[i], 2); p = dt_cat(p, " dB");
      if (ok) {                                    // per 100 ft / 100 m, from the measured length
        float per = U.cab_tbl[i] * 100.0f / (feet ? len * 3.28084f : len);
        p = dt_cat(p, "  " MDOT "  "); p = dt_fmt_fixed(p, per, per < 10 ? 2 : 1); dt_cat(p, feet ? "/100ft" : "/100m");
      }
      M.items[i].value = dt_row_buf.cab[i];
      M.items[i].value_warn = U.cab_tbl[i] > 3.0f;   // half the power gone
    }
    M.n_items = DT_LOSS_TBL;
    M.sel = 0xFF;                                  // nothing to select
    dt_set_keys("GERİ", NULL, NULL, NULL);
    break;
  }
  case V_GEN: {
    M.screen = DT_SCR_GEN; M.title = "SİNYAL ÜRETECİ (CW)";
    M.band = U.gen_on ? "AKTİF" : "KAPALI";
    M.tune_f = U.gen_f ? U.gen_f : 145500000;
    M.tune_step = dt_gen_steps[U.gen_step % DT_GEN_STEPS];
    M.flags = (uint8_t)((U.gen_on ? 1 : 0) | ((U.gen_pwr & 3) << 1));
    dt_set_keys("GERİ", "ADIM", "GÜÇ", "FREK");
    M.keys[4] = U.gen_on ? "KAPAT" : "AÇ";
    break;
  }
  case V_RX_SCAN: {
    M.screen = DT_SCR_RX_SCAN; M.title = "BANT TARAYICI (P2)";
    M.band = dt_rx_bands[U.rx_band % DT_RX_BANDS].name;
    M.hold = U.rx_maxhold;
    M.f0 = frequency0; M.f1 = frequency1;
    if (U.have && sweep_points >= 2) {
      int n = DT_S21_REF_N;
      for (int i = 0; i < n; i++) {
        int k = i * (sweep_points - 1) / (n - 1);
        float db = (U.rx_maxhold && U.rx_hold_valid) ? (float)dt_rx_hold[i] : dt_rx_point_dbm(k);
        M.ca[i] = db; M.cb[i] = -1.0f;
      }
      M.chart_n = n;
      // Pick top 4 well-separated signal peaks (min separation 4 bins)
      int p_idx[4]; float p_db[4]; int np = 0;
      for (int p = 0; p < 4; p++) {
        int bi = -1; float bv = -115.0f;
        for (int i = 0; i < n; i++) {
          bool near = false;
          for (int j = 0; j < np; j++) {
            int d = i - p_idx[j]; if (d < 0) d = -d;
            if (d < 4) { near = true; break; }
          }
          if (!near && M.ca[i] > bv) { bv = M.ca[i]; bi = i; }
        }
        if (bi < 0) break;
        p_idx[np] = bi; p_db[np] = bv; np++;
      }
      if (U.sel >= np && np > 0) U.sel = 0;
      M.sel = U.sel;
      for (int p = 0; p < np; p++) {
        M.cb[p] = (float)p_idx[p];
        int k = p_idx[p] * (sweep_points - 1) / (n - 1);
        freq_t pf = getFrequency(k);
        char *lp = dt_fmt_fixed(dt_row_buf.rx.lbl[p], pf / 1e6f, pf < 100000000U ? 3 : 2);
        dt_cat(lp, " MHz");
        char *vp = dt_fmt_fixed(dt_row_buf.rx.val[p], p_db[p], 1);
        vp = dt_cat(vp, " dBm  "); dt_cat(vp, dt_rx_service(pf));
        M.items[p].label = dt_row_buf.rx.lbl[p];
        M.items[p].value = dt_row_buf.rx.val[p];
        M.items[p].stars = dt_rx_stars(p_db[p]);
        M.items[p].value_warn = p_db[p] > -10.0f;
      }
      M.n_items = (uint8_t)np;
    }
    dt_set_keys("GERİ", DT_KEY_DOWN, "BANT", DT_KEY_UP);
    M.keys[4] = "İNCELE";
    break;
  }
  case V_RX_SIG: {
    M.screen = DT_SCR_RX_SIG; M.title = "SİNYAL KONTROL (P2)";
    M.band = U.hold_on ? "HOLD" : "PORT 2";
    M.f0 = frequency0; M.f1 = frequency1;
    M.target = U.rx_sig_f ? U.rx_sig_f : get_sweep_frequency(ST_CENTER);
#ifndef DT_V2
    M.ai_btn = 1;
#endif
    if (U.have && sweep_points >= 2) {
      int n = DT_S21_REF_N, best = 0;
      float bv = -120.0f;
      for (int i = 0; i < n; i++) {
        int k = i * (sweep_points - 1) / (n - 1);
        float db = dt_rx_point_dbm(k);
        M.ca[i] = db;
        if (db > bv) { bv = db; best = i; }
      }
      M.chart_n = n;
      M.mk = (uint8_t)best;
      M.swr = bv;
      M.stars = dt_rx_stars(bv);
      M.mk_f = getFrequency(best * (sweep_points - 1) / (n - 1));
    }
    dt_set_keys("GERİ", "FREK", "ARALIK", U.hold_on ? "DEVAM" : "HOLD");
    M.keys[4] = "BANT";
    break;
  }
  case V_KEYPAD:
    M.screen = DT_SCR_KEYPAD;
    M.title = U.kp_target == 1 ? "HEDEF GİR" : U.kp_target == 2 ? "BAŞLANGIÇ" : U.kp_target == 3 ? "BİTİŞ GİR"
            : U.kp_target == 4 ? "ÜRETEÇ FREK." : U.kp_target == 5 ? "SİNYAL FREK." : "FREKANS GİR";
    M.kp_text = U.kp;
    M.kp_err = U.kp_err;
    if (U.kp_target == 1) dt_set_keys("GERİ", "SIFIRLA", "kHz", "MHz");
    else                  dt_set_keys("GERİ", "kHz", "MHz", NULL);
    break;
  case V_SAVED: {
    int n = dt_saved_count();
    M.screen = DT_SCR_LIST; M.title = "KAYITLI SONUÇLAR";
    for (int i = 0; i < n; i++) {
      const dt_saved_t *r = &DT_SAVED_AREA[i];
      char *p = dt_row_buf.sav[i]; *p++ = '#'; p = dt_fmt_uint(p, r->seq); *p++ = ' '; *p++ = ' ';
      strcpy(p, dt_bands[r->band].name);
      M.items[i].label = dt_row_buf.sav[i];
      dt_saved_text(dt_multi_txt[i], r);
      M.items[i].value = dt_multi_txt[i];
      M.items[i].stars = dt_stars(r->swr100 / 100.0f);
      M.items[i].value_good = r->swr100 <= 150;
      M.items[i].value_warn = r->swr100 > 200;
    }
    M.n_items = n;
    M.note = n ? "KIYASLA, kayıtlı eğriyi aynı bandın canlı taraması altına yerleştirir. Son 10 kayıt saklanır."
               : "Henüz kayıt yok. Anten Kontrol'de KAYDET'e basarak sonraki kıyaslamalar için saklayın.";
    M.key_wide_last = 1;
    if (n) dt_set_keys("MENÜ", U.del_armed ? "ONAYLA" : "SİL", "KIYASLA", NULL);
    else   dt_set_keys("MENÜ", NULL, NULL, NULL);
    break;
  }
#ifndef DT_V2
  case V_AI: {
    static char ai_title[18];
    const char *src = dt_ai_buf[0] ? dt_ai_buf :
      "#AI ASİSTAN\nÖlçümü yorumlatmak için ANALİZ'e basın.\n"
      "#WI-FI PANEL\nWi-Fi ve API ayarları (Gemini, OpenAI, Groq, Ollama, Webhook) için WI-FI'ye basın.\n"
      "#RF SESSİZ\nWi-Fi normalde kapalı kalır.";
    int pages = 1;
    const char *page_ptr = dt_text_page(src, U.ai_page, &pages);
    U.ai_pages = (uint8_t)pages;
    if (U.ai_page >= U.ai_pages) {
      U.ai_page = U.ai_pages - 1;
      page_ptr = dt_text_page(src, U.ai_page, &pages);
    }
    if (pages > 1) {
      char *p = dt_cat(ai_title, "AI ASİSTAN ");
      p = dt_fmt_uint(p, U.ai_page + 1);
      *p++ = '/';
      dt_fmt_uint(p, pages);
      M.title = ai_title;
    } else {
      M.title = "AI ASİSTAN";
    }
    M.screen = DT_SCR_HELP;
    M.band = dt_band >= 0 ? dt_bands[dt_band].name : NULL;
    M.note = page_ptr;
    if (U.ai_state == 1) {
      dt_set_keys("İPTAL", NULL, NULL, NULL);
    } else if (U.ai_state == 4) {
      dt_set_keys("MENÜ", "AP KAPAT", "ANALİZ", NULL);
      M.key_wide_last = 1;
    } else if (pages > 1) {
      dt_set_keys("MENÜ", "WI-FI", DT_KEY_UP, DT_KEY_DOWN);
      M.keys[4] = "ANALİZ";
    } else {
      dt_set_keys("MENÜ", "WI-FI", "ANALİZ", NULL);
      M.key_wide_last = 1;
    }
    break;
  }
#endif
  }
}

//------------------------------------------------------------------------------
// Drawing
//------------------------------------------------------------------------------
#ifdef DT_DEBUG
static uint16_t dt_dbg_renders, dt_dbg_flushes, dt_dbg_sweeps, dt_dbg_trace = 3;   // step-log the first 3 renders
#define DT_STEP(...) do { if (dt_dbg_trace) DT_LOG(__VA_ARGS__); } while (0)
#else
#define DT_STEP(...) do {} while (0)
#endif

static void dt_flush(int y, int h, const uint16_t *buf) {
  (void)buf;                       // buf is spi_buffer, which lcd_bulk sends
#ifdef DT_DEBUG
  if (dt_dbg_trace && y == 0) DT_LOG(" flush y0 h%d", h);
  dt_dbg_flushes++;
#endif
  lcd_bulk(0, y, DT_DW, h);   // real pixels (the same as DT_W on the H4)
}

static void dt_render(void) {
  // DipStick's own drawing memory. (It used to borrow the classic plot's
  // trace_index, but that shrinks with the point count: about 4 KB at 201.)
  // 8020 bytes on the H4; a 64-bit host (the simulator) has bigger primitives
  // (pointers), so it gets the same room for points and text
#ifndef DT_V2
  static uint32_t dt_gfx_mem[(7200 + (sizeof(void *) - 4) * 2 * 150) / 4];
#else
  static uint32_t dt_gfx_mem[(8020 + (sizeof(void *) - 4) * 2 * 150) / 4];
#endif
  DT_STEP("render v%d", U.view);
  dt_gfx_set_memory(dt_gfx_mem, sizeof dt_gfx_mem);
  dt_build_model();
  DT_STEP(" model ok scr%d stars%d", M.screen, M.stars);
  dt_screen_build(&M);
  DT_STEP(" built %d prims ovf%d", dt_gfx_prim_count(), dt_gfx_overflow());
  dt_gfx_render(0, DT_H, spi_buffer, SPI_BUFFER_SIZE, dt_flush);
  DT_STEP(" rendered");
#ifdef DT_DEBUG
  dt_dbg_renders++;
  if (dt_dbg_trace) dt_dbg_trace--;
#endif
  U.dirty = false;
}

bool dt_ui_draw(uint16_t redraw) {
#ifdef DT_DEBUG
  { static systime_t last; systime_t now = chVTGetSystemTimeX();
    if (redraw & REDRAW_PLOT) dt_dbg_sweeps++;
    if (now - last > MS2ST(30000)) { last = now;
      DT_LOG("alive act%d v%d sweeps%u renders%u flushes%u", U.active, U.view, dt_dbg_sweeps, dt_dbg_renders, dt_dbg_flushes); } }
#endif
  if (!U.active) return false;
  if (U.hold_on && (U.view == V_CHECK || U.view == V_TUNE || U.view == V_CHART || U.view == V_LMATCH || U.view == V_LC || U.view == V_RX_SIG)) {
    if (U.dirty) dt_render();
    return true;
  }
  if ((redraw & REDRAW_PLOT) && !dt_sweep_fresh) {
    // What is swept changed (update_frequencies() asks for REDRAW_PLOT too) and no sweep of
    // it has completed: measured[] still holds the old one, so show nothing until it has
    U.have = false; U.tune_have = 0;
    U.dirty = true;
  } else if (redraw & REDRAW_PLOT) {     // a sweep of what is on screen finished
    dt_sweep_fresh = false;
    if (!dt_rx_only_mode) dt_analyze(&U.res);
    U.have = true;
    if (U.view == V_RX_SCAN && U.rx_maxhold) dt_rx_update_hold();
    if (U.view == V_CHECK || U.view == V_CHART || U.view == V_LMATCH || U.view == V_LC || U.view == V_RX_SCAN || U.view == V_RX_SIG) U.dirty = true;
    // Save the band picked with the arrows once it has stayed for 5 s, so
    // stepping through several bands is one flash write, not one per press
    if (U.band_save && dt_band >= 0 && chVTGetSystemTimeX() - U.band_time >= MS2ST(5000)) {
      U.band_save = 0;
      if (DT_BAND_NUM != dt_band + 1) { DT_SET_BAND(dt_band + 1); dt_save_config(); }
    }
    if (U.view == V_TUNE) {
      dt_tune_read(&U.tune_swr, &U.tune_r, &U.tune_x);
      if (U.tune_swr < 50.0f && (!U.tune_best || U.tune_swr < U.tune_best)) U.tune_best = U.tune_swr;
      U.tune_have = 1;
      U.dirty = true;
    }
  }
  if (U.dirty) dt_render();
  return true;
}

//------------------------------------------------------------------------------
// Enter / leave
//------------------------------------------------------------------------------
//------------------------------------------------------------------------------
// Built-in starter calibrations: a range with no calibration at all gets one in
// its preset slot (only if that slot is free). Calibrating the range replaces it.
//------------------------------------------------------------------------------
#if !defined(DT_V2) && !defined(DT_NO_SD)
#include "dt_starter.c"

static void dt_install_starters(void) {
  bool any = false;
  for (int k = 0; k < DT_STARTER_COUNT; k++) {
    const dt_starter_t *s = &dt_starters[k];
    const properties_t *p = get_properties(s->slot);
    // A starter from DT-1.02 or earlier had OPEN and SHORT swapped: replace it
    bool stale = p && p->_reserved == DT_CAL_STARTER && p->_cal_data[CAL_SHORT][0][0] != s->e[2][0][0];
    if (!stale && (dt_cal_slot_for(s->f0, s->f1) >= 0 || p != NULL)) continue;
    cal_frequency0 = s->f0;
    cal_frequency1 = s->f1;
    cal_sweep_points = DT_STARTER_POINTS;
    cal_status = CALSTAT_ED | CALSTAT_ES | CALSTAT_ER | CALSTAT_APPLY;
    for (int i = 0; i < DT_STARTER_POINTS; i++) {
      for (int t = 0; t < 3; t++) { cal_data[t][i][0] = s->e[t][i][0]; cal_data[t][i][1] = s->e[t][i][1]; }
      cal_data[CAL_THRU][i][0] = 1; cal_data[CAL_THRU][i][1] = 0;     // ET
      cal_data[CAL_ISOLN][i][0] = 0; cal_data[CAL_ISOLN][i][1] = 0;   // EX
    }
    current_props._reserved = DT_CAL_STARTER;
    caldata_save(s->slot);
    DT_LOG("starter cal -> slot %d", s->slot);
    any = true;
  }
  if (any) { int sl = dt_any_cal_slot(); if (sl >= 0) load_properties(sl); }
}
#endif // !DT_V2

void dt_ui_enter(void) {
  U.active = true;
  dt_apply_rotation();
  dt_go(V_MENU, dt_own_cal() ? M_CHECK : M_CAL);   // first run: point at Calibrate
}

void dt_ui_start(void) {
  DT_LOG("dt start flags %x band %d", DT_CFG_FLAGS, DT_CFG_BAND);
  dt_itu_apply(dt_itu_load());                     // band edges + MODE table for the saved region
  // Once: bring over calibrations from the stock layout (factory or DipStick 0.6)
  if (!(DT_CFG_FLAGS & DT_FLAG_IMPORTED)) {
    DT_CFG_FLAGS |= DT_FLAG_IMPORTED;              // marked first: never retried, even if it fails
    dt_save_config();
    dt_import_old_cal();
  }
  // Nothing calibrated at all: starter calibrations from the card, if there are any
  if (dt_any_cal_slot() < 0) { int n = dt_sd_restore(DT_CAL_FROM_SD); DT_LOG("sd starter %d", n); (void)n; }
#if !defined(DT_V2) && !defined(DT_NO_SD)
  // Ranges still with nothing: the built-in starter calibrations
  dt_install_starters();
#endif
  dt_ui_enter();
  // Power up on the last band used, if its calibration is still there
  int b = (int)DT_BAND_NUM - 1;
  if (b >= 0 && b < DT_BAND_COUNT && dt_band_cal_slot(b) >= 0) {
    dt_select_band(b);
    dt_go(V_CHECK, 0);
  }
}

//------------------------------------------------------------------------------
// Calibration wizard
//------------------------------------------------------------------------------
static const uint8_t dt_cal_type[3] = {CAL_OPEN, CAL_SHORT, CAL_LOAD};

static void dt_cal_begin(uint8_t range) {
  freq_t lo, hi;
  U.cal_range = range;
  if (range < DT_CAL_PRESETS) {
    lo = dt_cal_ranges[range].lo; hi = dt_cal_ranges[range].hi;
    strcpy(dt_cal_name, dt_cal_ranges[range].name);
  } else {
    dt_view_range(dt_band, &lo, &hi);
    strcpy(dt_cal_name, dt_bands[dt_band].name);
  }
  set_sweep_points(SWEEP_POINTS_MAX);
  set_sweep_frequency(ST_START, lo);
  set_sweep_frequency(ST_STOP, hi);
  cal_status = 0;
  U.cal_step = U.cal_done = U.cal_warn = U.cal_busy = 0;
  dt_go(V_CAL_STEP, 0);
}


// What the part just measured on PORT 1 looks like, 0 if it looks right;
// 4 = the SHORT step shows the earlier OPEN was really a LOAD.
// Open and short read 180 degrees apart at every frequency (internal wiring
// shifts both equally), and a load reads far smaller than either.
// How strong the raw signal reads differs from unit to unit and falls off above
// 300 MHz (the generator runs on harmonics), so an OPEN on one unit can read as
// small as a LOAD does on another. With nothing to compare against yet, the
// OPEN step is never judged alone: the SHORT step compares the two (issue #45).
// Did the right part go on? Judged from the raw readings, by shape and not by size, so it holds on
// every band and on units with a weak signal (issue #45 showed that size alone does not):
//  - a real OPEN and SHORT are close to equal and opposite, so |o + s| is small next to |o - s|
//    (0.05 to 0.2 measured on an H4 from 1.5 MHz to 1 GHz; 0.8 or more with a LOAD in either place);
//  - a real LOAD sits well away from both (0.4 to 0.5 of the distance between them, measured).
// The OPEN step cannot be judged alone; a wrong part there shows up at the SHORT step.
// Between a clear pair (0.4 or less) and a clear wrong part (over 0.9) the SHORT step says nothing:
// a weak 2.8" H near 1 GHz read a correct pair as high as 0.58 (issue #72, measured on Lite, same
// rule), while another unit reads a LOAD at the OPEN step as low as 0.59. The LOAD step settles it:
// a LOAD that reads the same as the OPEN step did means one of the two was the wrong part.
static uint8_t dt_cal_check(uint8_t step) {
  int n = sweep_points, votes_load = 0, votes_open = 0, votes_short = 0, votes_open_load = 0, judged = 0, es_bad = 0;
  if (step == 0) return 0;
  for (int i = 0; i < n; i++) {
    const float *o = cal_data[CAL_OPEN][i], *s = cal_data[CAL_SHORT][i], *l = cal_data[CAL_LOAD][i];
    judged++;
    if (step == 1) {
      float sum2 = (o[0] + s[0]) * (o[0] + s[0]) + (o[1] + s[1]) * (o[1] + s[1]);
      float dif2 = (o[0] - s[0]) * (o[0] - s[0]) + (o[1] - s[1]) * (o[1] - s[1]);
      if (sum2 <= 0.81f * dif2) continue;                              // |o + s| <= 0.9 |o - s|: not clearly wrong
      float mo2 = o[0] * o[0] + o[1] * o[1], ms2 = s[0] * s[0] + s[1] * s[1];
      if (s[0] * o[0] + s[1] * o[1] > 0 && mo2 < 4 * ms2 && ms2 < 4 * mo2) votes_open++;   // the same part twice
      else if (ms2 < mo2) votes_load++;                                // this step read far smaller: a load
      else votes_open_load++;                                          // the OPEN step read far smaller
    } else {
      float span2 = (o[0] - s[0]) * (o[0] - s[0]) + (o[1] - s[1]) * (o[1] - s[1]);
      float dopen = (l[0] - o[0]) * (l[0] - o[0]) + (l[1] - o[1]) * (l[1] - o[1]);
      float dshort = (l[0] - s[0]) * (l[0] - s[0]) + (l[1] - s[1]) * (l[1] - s[1]);
      if (dopen < dshort) {                                            // within a quarter of the way: that part again
        if (dopen < 0.0625f * span2) {
          float sum2 = (o[0] + s[0]) * (o[0] + s[0]) + (o[1] + s[1]) * (o[1] + s[1]);
          if (sum2 <= 0.16f * span2) votes_open++;                     // OPEN and SHORT were a clear pair: this is the OPEN again
          else votes_open_load++;                                      // not clear which of the two was wrong
        }
      }
      else if (dshort < 0.0625f * span2) votes_short++;
      // Source match ES = (o' + s') / (o' - s'), with the LOAD taken off both. Any real bridge
      // keeps |ES| well under 1 (0.14 to 0.16 on an H4, at most 0.14 on the weak H of #72); the
      // same part at the OPEN and SHORT steps makes o' - s' about zero and |ES| huge, and the
      // calibration computed from it would read every load as SWR 1.00.
      float op0 = o[0] - l[0], op1 = o[1] - l[1], sp0 = s[0] - l[0], sp1 = s[1] - l[1];
      if ((op0 + sp0) * (op0 + sp0) + (op1 + sp1) * (op1 + sp1) >
          (op0 - sp0) * (op0 - sp0) + (op1 - sp1) * (op1 - sp1)) es_bad++;
    }
  }
  int half = judged / 2;
  if (!judged) return 0;
  if (step == 2 && votes_open + votes_open_load > half) return votes_open_load > votes_open ? 4 : 1;
  if (votes_open_load > half) return 4;
  if (votes_load > half) return 3;
  if (votes_open > half) return 1;
  if (votes_short > half) return 2;
  if (step == 2 && es_bad > half) return 5;          // OPEN and SHORT read alike: no IGNORE for this one
  return 0;
}

#ifndef DT_V2
// Where "This band only" saves; the preset ranges keep slots 0 to DT_CAL_PRESETS - 1. It used to
// be DT_CAL_PRESETS + (band & 3), so 40m, 2m, 23cm and Airband shared one slot, and the first
// band calibration usually replaced the stock calibration the import had just put there.
// Then one brought in was replaced only as a last resort, but a stock unit with four or more
// calibrations has every band slot imported, so each band calibration replaced the one before.
// Now: the same range calibrated again goes back into its own slot; otherwise a free slot, then
// a starter, then one brought in (imported or from the card), the narrowest first, then a band
// calibration made here, the old fixed slot first. The widest one brought in, on any slot (the
// factory calibration, as a rule), is never replaced: the import runs once, so it would not come
// back, while a band calibration takes a minute to make again. It holds at most one of the band
// slots, so one made here is always left when nothing else is.
_Static_assert(SAVEAREA_MAX - DT_CAL_PRESETS >= 2, "a band slot besides the kept one");
static bool dt_cal_brought(const properties_t *p) { return p->_reserved == DT_CAL_IMPORTED || p->_reserved == DT_CAL_FROM_SD; }
static int dt_band_only_slot(void) {
  int keep = -1, free_id = -1, starter = -1, brought = -1, own = -1;
  freq_t wide = 0, span = 0;
  for (int id = 0; id < SAVEAREA_MAX; id++) {
    const properties_t *p = get_properties(id);
    if (p && (p->_cal_status & CALSTAT_APPLY) && dt_cal_brought(p) && p->_cal_frequency1 - p->_cal_frequency0 > wide) {
      keep = id; wide = p->_cal_frequency1 - p->_cal_frequency0; }
  }
  for (int id = DT_CAL_PRESETS; id < SAVEAREA_MAX; id++) {
    const properties_t *p = get_properties(id);
    if (!p || !(p->_cal_status & CALSTAT_APPLY)) { if (free_id < 0) free_id = id; continue; }
    if (p->_cal_frequency0 == cal_frequency0 && p->_cal_frequency1 == cal_frequency1) return id;
    freq_t w = p->_cal_frequency1 - p->_cal_frequency0;
    if (p->_reserved == DT_CAL_STARTER) { if (starter < 0) starter = id; }
    else if (dt_cal_brought(p)) { if (id != keep && (brought < 0 || w < span)) { brought = id; span = w; } }
    else if (own < 0 || id == DT_CAL_PRESETS + (dt_band & 3)) own = id;
  }
  return free_id >= 0 ? free_id : starter >= 0 ? starter : brought >= 0 ? brought : own;
}
#endif

static void dt_cal_advance(void) {
  U.cal_warn = 0;
  U.cal_done |= 1 << U.cal_step;
  if (U.cal_step < 2) { U.cal_step++; U.dirty = true; return; }
  // All three done: compute and save
  cal_done();
  dt_cal_repair();                           // spikes where the generator changes mode
#ifdef DT_V2
  int slot = U.cal_range < DT_CAL_PRESETS ? dt_cal_ranges[U.cal_range].slot : DT_CAL_BAND_SLOT;
#else
  int slot = U.cal_range < DT_CAL_PRESETS ? dt_cal_ranges[U.cal_range].slot : dt_band_only_slot();
#endif
  current_props._reserved = 0;               // a new calibration is never "imported"
  U.cal_save_bad = caldata_save(slot) != 0 || !caldata_verify(slot);
  if (U.cal_save_bad) DT_LOG("cal save %d did not verify", slot);
  dt_go(V_CAL_DONE, 0);
}

// The SHORT step showed the OPEN was really a LOAD: back to step 1
static void dt_cal_redo_open(void) {
  U.cal_step = 0; U.cal_done = 0; U.cal_warn = 0;
  U.dirty = true;
}

static void dt_cal_measure(void) {
  U.cal_busy = 1; U.cal_warn = 0;
  dt_render();                                     // show "measuring" first
  last_button = 0;
  cal_collect(dt_cal_type[U.cal_step]);
  U.cal_busy = 0;
  U.cal_warn = dt_cal_check(U.cal_step);
  if (!U.cal_warn) dt_cal_advance();
  U.dirty = true;
}

//------------------------------------------------------------------------------
// Multi-band scan: each band of the group, with its own saved calibration
//------------------------------------------------------------------------------
static void dt_multi_reset(void) {
  int n = dt_groups[U.multi_group].count;
  U.multi_n = n > DT_MULTI_MAX ? DT_MULTI_MAX : n;
  for (int i = 0; i < U.multi_n; i++) U.multi_state[i] = 0;
}

//------------------------------------------------------------------------------
// Cable Check: sweep with the HF calibration (long cables, loss at 28 MHz), with
// the VHF/UHF one for short cables (finer) and loss at 146 MHz, and with the
// LoRa one, when there is one, for loss at 868 and 915 MHz
//------------------------------------------------------------------------------
// Loss at every table band, and the band in use, that this sweep covers
static void dt_cable_losses(void) {
  for (int i = 0; i < DT_LOSS_TBL; i++)
    if (dt_loss_tbl[i].f >= frequency0 && dt_loss_tbl[i].f <= frequency1) U.cab_tbl[i] = dt_cable_loss_at(dt_loss_tbl[i].f);
  if (dt_band >= 0) {
    freq_t f = dt_band_center(dt_band);
    if (f >= frequency0 && f <= frequency1) { U.cab_loss_band = dt_cable_loss_at(f); U.cab_band = dt_band; }
  }
}

static void dt_cable_measure(void) {
  int sa = dt_cal_slot_for(3000000, 28000000), sb = dt_cal_slot_for(50000000, 200000000);
  int sc = dt_cal_slot_for(860000000, 930000000);
  if (sc == sa || sc == sb) sc = -1;              // already swept
  U.cab.flags = 0; U.cab_loss_hf = U.cab_loss_vhf = U.cab_loss_band = -1; U.cab_band = -1;
  for (int i = 0; i < DT_LOSS_TBL; i++) U.cab_tbl[i] = -1;
  U.cab_nocal = sa < 0 && sb < 0 && sc < 0;
  if (U.cab_nocal) { U.dirty = true; return; }
  U.cab_busy = 1;
  dt_render();
  dt_cable_t a = {0}, b = {0}, c = {0};
  if (sa >= 0) {
    load_properties(sa);
    dt_sweep_now(cal_frequency0, cal_frequency1, SWEEP_POINTS_MAX);
    dt_cable_analyze(&a, 3600000, 28000000);
    if (!(a.flags & DT_CABLE_LOADED)) { U.cab_loss_hf = a.loss_hi; dt_cable_losses(); }
  }
  float len_a = DT_C_MPS * 0.66f * a.delay / 2;
  if (sb >= 0) {
    load_properties(sb);
    dt_sweep_now(cal_frequency0, cal_frequency1, SWEEP_POINTS_MAX);
    dt_cable_analyze(&b, 50000000, 146000000);
    if (!(b.flags & DT_CABLE_LOADED)) { U.cab_loss_vhf = b.loss_hi; dt_cable_losses(); }
  }
  if (sc >= 0) {                                  // LoRa: loss only (too fine to follow long cables)
    load_properties(sc);
    dt_sweep_now(cal_frequency0, cal_frequency1, SWEEP_POINTS_MAX);
    dt_cable_analyze(&c, 868000000, 915000000);
    if (!(c.flags & DT_CABLE_LOADED)) dt_cable_losses();
  }
  // Short cables: the VHF sweep turns the phase further, so it is finer.
  // Long ones: only the HF sweep can follow the phase without skipping turns.
  bool a_ok = (a.flags & DT_CABLE_VALID) && !(a.flags & DT_CABLE_ALIAS);
  bool b_ok = (b.flags & DT_CABLE_VALID) && !(b.flags & DT_CABLE_ALIAS);
  U.cab = b_ok && (!a_ok || len_a < 15.0f) ? b : a_ok ? a : (a.flags ? a : b.flags ? b : c);
  U.cab_busy = 0;
  last_button = 0;
  if (dt_band >= 0) dt_select_band(dt_band);
  else { int sl = dt_any_cal_slot(); if (sl >= 0) load_properties(sl); }
  U.dirty = true;
  DT_LOG("cable flags %x delay %d ps", U.cab.flags, (int)(U.cab.delay * 1e12f));
}

static void dt_vf_clear(void) {
  DT_CFG_FLAGS &= (uint8_t)~(DT_FLAG_VF_CUSTOM | DT_FLAG_VF_B4);
  DT_CFG_BAND &= (uint8_t)~DT_BAND_VF_MASK;
}

static void dt_vf_save(int hh) {
  if (hh < 0) hh = 0;
  if (hh > 99) hh = 99;
  DT_CFG_THEME = (uint8_t)((DT_CFG_THEME & 0x0F) | ((hh & 0x0F) << 4));
  if (hh & 0x10) DT_CFG_FLAGS |= DT_FLAG_VF_B4; else DT_CFG_FLAGS &= (uint8_t)~DT_FLAG_VF_B4;
  DT_CFG_FLAGS |= DT_FLAG_VF_CUSTOM;
  uint8_t band = (uint8_t)(DT_CFG_BAND & (uint8_t)~DT_BAND_VF_MASK);
  if (hh & 0x20) band |= 0x20;
  if (hh & 0x40) band |= 0x40;
  DT_CFG_BAND = band;
  dt_save_config();
}

static void dt_coax_set(int c) {
  if (c < 0 || c >= DT_COAX_COUNT) return;
  if (!dt_vf_on() && c == DT_COAX_IDX) return;
  dt_vf_clear();
  DT_CFG_THEME = (uint8_t)((DT_CFG_THEME & 0x0F) | (c << 4));
  dt_save_config();
}

static void dt_coax_open(void) {
  if (U.cab_busy) return;
  U.cab_pick = 1;
  U.vf_edit = 0;
  U.cab_pick_sel = dt_vf_on() ? 0 : DT_COAX_IDX;   // the saved nibble is not a cable while custom is on
  U.dirty = true;
}

static void dt_coax_close(void) {
  U.cab_pick = 0;
  U.dirty = true;
}

static void dt_coax_choose(int c) {
  U.cab_pick = 0;
  U.vf_edit = 0;
  dt_coax_set(c);
  U.dirty = true;
}

// Custom velocity factor: the box shows a fixed "0." and two blank digits.
static void dt_vf_open(void) {
  U.vf_edit = 1;
  U.vf_n = 0;
  U.vf_d0 = 0;
  U.vf_d1 = 0;
  U.vf_key = 0;
  U.vf_err = 0;
  U.dirty = true;
}

static void dt_vf_digit(int d) {
  U.vf_err = 0;
  if (U.vf_n >= 2) return;                 // both digits are in: backspace first
  if (U.vf_n == 0) U.vf_d0 = (uint8_t)d;
  else U.vf_d1 = (uint8_t)d;
  U.vf_n++;
  U.dirty = true;
}

static void dt_vf_bs(void) {
  U.vf_err = 0;
  if (U.vf_n > 0) U.vf_n--;
  U.dirty = true;
}

static void dt_vf_commit(void) {
  if (U.vf_n == 0) {                       // nothing typed: keep the cable already chosen
    U.vf_edit = 0;
    U.cab_pick = 0;
    U.vf_err = 0;
    U.dirty = true;
    return;
  }
  if (U.vf_n < 2) { U.vf_err = 1; U.dirty = true; return; }
  if (U.vf_d0 * 10 + U.vf_d1 < DT_VF_MIN) { U.vf_err = 2; U.dirty = true; return; }   // no real coax is that slow
  dt_vf_save(U.vf_d0 * 10 + U.vf_d1);
  U.vf_edit = 0;
  U.cab_pick = 0;
  U.vf_err = 0;
  U.dirty = true;
}

// Keypad order: 1 2 3 / 4 5 6 / 7 8 9 / backspace 0 OK
static void dt_vf_fire(int key) {
  static const int8_t act[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, -1, 0, -2};
  if (key < 0 || key > 11) return;
  U.vf_key = (uint8_t)key;
  int v = act[key];
  if (v >= 0) dt_vf_digit(v);
  else if (v == -1) dt_vf_bs();
  else dt_vf_commit();
}

static void dt_vf_nudge(int dir) {
  int hh = dt_vf_hh() + (dir > 0 ? 1 : -1);
  if (hh < DT_VF_MIN || hh > 99 || hh == dt_vf_hh()) { U.dirty = true; return; }
  dt_vf_save(hh);
  U.dirty = true;
}

static void dt_multi_scan(void) {
  int first = dt_groups[U.multi_group].first;
  int loaded = -1;
  dt_multi_reset();
  U.multi_busy = 1;
  for (int i = 0; i < U.multi_n; i++) {
    int b = first + i, slot = dt_band_cal_slot(b);
    if (slot < 0) { U.multi_state[i] = 2; continue; }
    U.multi_state[i] = 3;
    dt_render();
    if (slot != loaded) { load_properties(slot); loaded = slot; }
    dt_sweep_now(dt_band_lo(b), dt_band_hi(b), 51);
    int imin = 0;
    float smin = INFINITY;
    for (int k = 0; k < sweep_points; k++) {
      float s = dt_swr_point(k);
      if (s < smin) { smin = s; imin = k; }
    }
    U.multi_swr[i] = smin;
    U.multi_f[i] = getFrequency(imin);
    U.multi_state[i] = 1;
  }
  U.multi_busy = 0;
  last_button = 0;
  // Back to the band in use, if any, so Antenna Check carries on where it was
  if (dt_band >= 0) dt_select_band(dt_band);
  U.dirty = true;
}

//------------------------------------------------------------------------------
// Actions
//------------------------------------------------------------------------------
static int dt_list_len(void) {
  switch (U.view) {
    case V_MENU:      return M_COUNT;
    case V_ADV:       return A_COUNT;
    case V_MULTI:     return U.multi_n;
    case V_GROUPS:    return DT_GROUPS;
    case V_BANDS:     return dt_groups[U.group].count;
    case V_CAL_SETUP: return dt_band >= 0 ? DT_CAL_PRESETS + 1 : DT_CAL_PRESETS;
    case V_SETTINGS:  return S_COUNT;
    case V_SAVED:     return dt_saved_count();
    case V_SPAN:      return 10;
  }
  return 0;
}

//------------------------------------------------------------------------------
// Coax Test (measurement shared with DipStick Lite, in dt_analyzer.c)
//------------------------------------------------------------------------------
#define DT_CX_NOCAL   1
#define DT_CX_LOADED  2
#define DT_CX_LONG    3
#define DT_CX_NOSHORT 4
#define DT_CX_SHORTED 5
static const int16_t dt_cx_steps[3] = {1, 10, 100};   // 0.1, 1, 10 ft or m

static float dt_cx_len_m(void) {
  float v = U.cx_len10 / 10.0f;
  return (DT_CFG_FLAGS & DT_FLAG_METRES) ? v : v / 3.28084f;
}
static void dt_cx_restore(void) {
  U.cx_busy = 0;
  last_button = 0;
  if (dt_band >= 0) dt_select_band(dt_band);
  else { int sl = dt_any_cal_slot(); if (sl >= 0) load_properties(sl); }
  U.dirty = true;
}
static void dt_cx_open(void) {
  U.cx_busy = 1; U.cx_err = 0;
  dt_render();
  if (dt_coaxtest_open(&U.cx) < 0 || !(U.cx.flags & DT_CABLE_VALID)) U.cx_err = DT_CX_NOCAL;
  else if (U.cx.flags & DT_CABLE_LOADED) U.cx_err = DT_CX_LOADED;
  else if (U.cx.flags & DT_CABLE_ALIAS) U.cx_err = DT_CX_LONG;
  else if (U.cx.flags & DT_CABLE_SHORT) U.cx_err = DT_CX_SHORTED;
  else U.cx_step = 2;
  dt_cx_restore();
}
static void dt_cx_short(void) {
  U.cx_busy = 1; U.cx_err = 0;
  dt_render();
  dt_cable_t c;
  float z = dt_coaxtest_z0(&c);
  if (z < 0) U.cx_err = DT_CX_NOSHORT;
  else { U.cx_z0 = z; U.cx_step = 3; }
  dt_cx_restore();
}
// A measured VF that Cable Check can keep (0.30 to 0.99)
static bool dt_cx_vf_ok(void) {
  float lm = dt_cx_len_m();
  if (lm <= 0 || U.cx.delay <= 0 || U.cx_step != 3) return false;
  int hh = (int)(200.0f * lm / (DT_C_MPS * U.cx.delay) + 0.5f);
  return hh >= DT_VF_MIN && hh <= 99;
}
static void dt_cx_use_vf(void) {
  float lm = dt_cx_len_m();
  if (lm <= 0 || U.cx.delay <= 0) return;
  int hh = (int)(200.0f * lm / (DT_C_MPS * U.cx.delay) + 0.5f);
  if (hh < DT_VF_MIN || hh > 99) return;
  dt_vf_save(hh);
  dt_go(V_CABLE, 0);
}

static void dt_open_check(void);
static void dt_back(void) {
  switch (U.view) {
    // Through dt_open_check(): Calibrate (or a band sent there for want of one) leaves another
    // range swept, and Antenna Check must not show it under this band's name
    case V_MENU:      if (dt_band >= 0) dt_open_check(); break;
    case V_CHECK:     dt_go(V_MENU, M_CHECK); break;
    case V_MULTI:     dt_go(V_MENU, M_MULTI); break;
    case V_GROUPS:    dt_go(dt_band >= 0 ? V_CHECK : V_MENU, 0); break;
    case V_BANDS:     dt_go(V_GROUPS, U.group); break;
    case V_CAL_SETUP: dt_go(V_MENU, M_CAL); break;
    // An abandoned calibration: dt_cal_begin() cleared the one in use, so load the saved one
    // again (as Lite does). Without this the menu said NEEDED and readings were uncalibrated
    // until a band was opened, though the saved calibration was untouched.
    case V_CAL_STEP:
      if (dt_band >= 0) dt_select_band(dt_band);
      else { int sl = dt_any_cal_slot(); if (sl >= 0) load_properties(sl); }
      dt_go(V_CAL_SETUP, U.cal_range); break;
    case V_CAL_DONE:  dt_go(V_MENU, M_CHECK); break;
    case V_SETTINGS:  dt_go(V_MENU, M_SETTINGS); break;
    case V_ABOUT:     dt_go(V_SETTINGS, S_ABOUT); break;
    case V_SAVED:     dt_go(V_MENU, M_SAVED); break;
    case V_TUNE:      dt_go(V_MENU, M_TUNE); break;
    case V_KEYPAD:    dt_go(U.kp_target == 4 ? V_GEN : U.kp_target == 5 ? V_RX_SIG : U.kp_target >= 2 ? V_SPAN : U.kp_target == 1 ? V_CHECK : V_TUNE,
                            (U.kp_target == 2 || U.kp_target == 3) ? U.kp_target - 2 : 0); break;
    case V_CHART:                                  // back to the menu it was opened from
      if (U.chart_adv) {
        uint8_t s = U.chart == DT_CHART_RX ? A_RX : U.chart == DT_CHART_S21 ? A_S21 : U.chart == DT_CHART_TDR ? A_TDR : A_SMITH;
        dt_go(V_ADV, s);
      } else dt_go(V_MENU, M_SWR);
      break;
    case V_LMATCH:    dt_go(V_ADV, A_LMATCH); break;
    case V_LC:        dt_go(V_ADV, A_LC); break;
    case V_SPAN:      dt_go(V_ADV, A_SPAN); break;
    case V_GEN:       dt_go(V_ADV, A_GEN); break;
    case V_RX_SCAN:   dt_go(V_ADV, A_RXSCAN); break;
    case V_RX_SIG:    dt_go(V_ADV, A_RXSIG); break;
    case V_ADV:       dt_go(V_MENU, M_ADV); break;
    case V_CABLE:
      if (U.vf_edit) { U.vf_edit = 0; U.vf_err = 0; U.dirty = true; break; }
      if (U.cab_pick) { dt_coax_close(); break; }
      dt_go(V_MENU, M_CABLE); break;
    case V_CABLE_TBL: dt_go(V_CABLE, 0); break;
    case V_HELP:      dt_go(U.help_from, U.help_sel); break;
    case V_COAXT:
      if (U.cx_step == 1 || U.cx_step == 2) { U.cx_step--; U.cx_err = 0; U.dirty = true; break; }
      dt_go(V_ADV, A_COAXT); break;
#ifndef DT_V2
    case V_AI:
      if (U.ai_src_view && U.ai_src_view != V_MENU && U.ai_src_view != V_AI) {
        uint8_t ret = U.ai_src_view; U.ai_src_view = 0;
        dt_go(ret, 0);
      } else dt_go(V_MENU, M_AI);
      break;
#endif
  }
}

// SWR, Smith, R/X, S21 or TDR chart (uses current span/band, or picks a wide cal span for TDR)
static void dt_chart_open(int chart) {
  U.chart = (uint8_t)chart; U.mk_set = 0;
  if (chart == DT_CHART_TDR) {
    if (frequency1 <= frequency0 || (frequency1 - frequency0) < 50000000U) {
      int sl = dt_cal_slot_for(50000000, 400000000);
      if (sl < 0) sl = dt_cal_slot_for(3000000, 28000000);
      if (sl < 0) sl = dt_any_cal_slot();
      if (sl >= 0) {
        load_properties(sl);
        dt_band = -1;
        set_sweep_points(SWEEP_POINTS_MAX);
        set_sweep_frequency(ST_START, cal_frequency0);
        set_sweep_frequency(ST_STOP, cal_frequency1);
      }
    }
    U.have = false;
    dt_go(V_CHART, 0);
    return;
  }
  if (dt_band >= 0) dt_select_band(dt_band);
  else if (frequency1 <= frequency0) { dt_go(V_GROUPS, 0); return; }
  U.have = false;
  dt_go(V_CHART, 0);
}

static void dt_open_check(void) {
  if (dt_band >= 0) dt_select_band(dt_band);       // reloads the best calibration for the band
  else dt_enter();
  dt_go(V_CHECK, 0);
}

static void dt_open_band(int b) {
  U.cmp_seq = 0;
  if (dt_band_cal_slot(b) < 0) {                   // no calibration covers it: calibrate first
    dt_band = b;
    int sel = 3;
    for (int i = 0; i < DT_CAL_PRESETS; i++)
      if (dt_band_lo(b) >= dt_cal_ranges[i].lo && dt_band_hi(b) <= dt_cal_ranges[i].hi) { sel = i; break; }
    dt_go(V_CAL_SETUP, sel);
  } else {
    dt_select_band(b);
    dt_go(V_CHECK, 0);
  }
  if (DT_BAND_NUM != b + 1) { DT_SET_BAND(b + 1); dt_save_config(); }   // power up on this band next time
}

// BAND up / down on Antenna Check: the next band above or below this one, by
// frequency. A band with no calibration still opens, showing NO CAL and a CAL key. The amateur bands (HF and VHF/UHF) are one chain, so 10m
// steps up to 6m; LoRa and the other services each step among themselves.
static int dt_band_step_target(int dir) {
  if (dt_band < 0) return -1;
  int first, end;
  if (dt_band < DT_BAND_LORA_FIRST)     { first = DT_BAND_HF_FIRST;   end = DT_BAND_LORA_FIRST; }
  else if (dt_band < DT_BAND_SVC_FIRST) { first = DT_BAND_LORA_FIRST; end = DT_BAND_SVC_FIRST; }
  else                                  { first = DT_BAND_SVC_FIRST;  end = DT_BAND_COUNT; }
  freq_t cur = dt_band_lo(dt_band);
  int best = -1;
  for (int b = first; b < end; b++) {
    freq_t f = dt_band_lo(b);
    if (dir > 0 ? f <= cur : f >= cur) continue;
    if (best >= 0 && (dir > 0 ? f >= dt_band_lo(best) : f <= dt_band_lo(best))) continue;
    best = b;
  }
  return best;
}

static void dt_band_step(int dir) {
  int b = dt_band_step_target(dir);
  if (b < 0) return;                               // already at the end
  U.cmp_seq = 0;
  U.have = false;                                  // old band's sweep is not this band's
  dt_select_band(b);
  U.band_save = 1;                                 // remembered for power-up once it has settled
  U.band_time = chVTGetSystemTimeX();
  U.dirty = true;
}

// Antenna Check on a saved result's band, with the saved curve under the live one
static void dt_saved_compare(int i) {
  if (i >= dt_saved_count()) return;
  const dt_saved_t *r = &DT_SAVED_AREA[i];
  dt_open_band(r->band);
  if (U.view == V_CHECK) U.cmp_seq = r->seq;      // not when the band still needs calibrating
}

//------------------------------------------------------------------------------
// SD card: every calibration slot as DIPSTICK/SLOTn.CAL (the same format as the
// NanoVNA-D's SAVE CAL, so stock firmware can load them too). The card's file
// buffers live in spi_buffer, so nothing is drawn while a file is open.
//------------------------------------------------------------------------------
#ifdef __USE_SD_CARD__
static void dt_sd_name(char *n, int id) { strcpy(n, "DIPSTICK/SLOT0.CAL"); n[13] = '0' + id; }

// Returns the number of slots written, or -1 with no card
static int dt_sd_backup(void) {
  char name[20];
  if (f_mount(fs_volume, "", 1) != FR_OK) return -1;
  f_mkdir("DIPSTICK");                             // fine if it is already there
  int n = 0;
  for (int id = 0; id < SAVEAREA_MAX; id++) {
    const properties_t *p = get_properties(id);
    dt_sd_name(name, id);
    if (!p) { f_unlink(name); continue; }          // empty slot: no stale file
    UINT w = 0;
    if (f_open(fs_file, name, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) continue;
    f_write(fs_file, p, sizeof(properties_t), &w);
    if (f_close(fs_file) == FR_OK && w == sizeof(properties_t)) n++;
  }
  DT_LOG("sd backup %d", n);
  return n;
}

// Each valid DIPSTICK/SLOTn.CAL goes back into slot n; mark != 0 labels them.
// Returns the number restored, or -1 with no card
static int dt_sd_restore(uint8_t mark) {
  char name[20];
  if (f_mount(fs_volume, "", 1) != FR_OK) return -1;
  int n = 0;
  for (int id = 0; id < SAVEAREA_MAX; id++) {
    UINT r = 0;
    dt_sd_name(name, id);
    if (f_open(fs_file, name, FA_READ) != FR_OK) continue;
    bool ok = f_size(fs_file) == sizeof(properties_t) &&
              f_read(fs_file, &current_props, sizeof(properties_t), &r) == FR_OK && r == sizeof(properties_t);
    f_close(fs_file);
    ok = ok && current_props.magic == PROPERTIES_MAGIC &&
         dt_old_checksum((const uint32_t *)&current_props, sizeof(properties_t) - 4) == current_props.checksum &&
         (current_props._cal_status & CALSTAT_APPLY) && current_props._cal_sweep_points >= 2 &&
         current_props._cal_sweep_points <= SWEEP_POINTS_MAX;
    DT_LOG("sd restore %d: %s", id, ok ? "ok" : "skip");
    if (!ok) continue;
    if (mark) current_props._reserved = mark;
    caldata_save(id);
    n++;
  }
  // Back to a calibration that matches what is on screen
  if (dt_band >= 0) dt_select_band(dt_band);
  else { int sl = dt_any_cal_slot(); if (sl >= 0) load_properties(sl); }
  return n;
}
#else
#ifndef DT_NO_SD
static int dt_sd_backup(void) { return -1; }
#endif
static int dt_sd_restore(uint8_t mark) { (void)mark; return -1; }
#endif

#if !defined(DT_V2) && !defined(DT_NO_SD)
static void dt_sd_result(int n, const char *what) {
  static char msg[24];
  if (n < 0) { U.sd_msg = "kart yok"; return; }
  char *p = dt_fmt_uint(msg, n); strcpy(p, what);
  U.sd_msg = msg;
}
#endif

//------------------------------------------------------------------------------
// Tune mode
//------------------------------------------------------------------------------
static void dt_tune_apply(void) {
  U.tune_cal = dt_tune_set(U.tune_f);
  U.tune_have = 0; U.tune_best = 0;               // a new frequency starts a new best
  U.dirty = true;
}

static void dt_tune_open(void) {
  freq_t f = 14200000;
  if (dt_band >= 0) {
    f = dt_target_freq ? dt_target_freq : dt_band_center(dt_band);
    if (U.have && (U.res.flags & DTM_VALID) && !(U.res.flags & DTM_OPEN) &&
        U.res.f_dip >= frequency0 && U.res.f_dip <= frequency1) f = U.res.f_dip;   // start at the dip
  }
  U.tune_step = f >= 100000000 ? 3 : 2;            // 100 kHz on VHF and up, else 10 kHz
  freq_t st = dt_tune_steps[U.tune_step];
  U.tune_f = (f + st / 2) / st * st;
  dt_enter();
  dt_tune_reset();
  dt_tune_apply();
  dt_go(V_TUNE, 0);
}

static void dt_tune_move(int dir) {
  freq_t st = dt_tune_steps[U.tune_step], f = U.tune_f;
  if (dir > 0 && f + st <= FREQUENCY_MAX) f += st;
  if (dir < 0 && f >= FREQUENCY_MIN + st) f -= st;
  if (f != U.tune_f) { U.tune_f = f; dt_tune_apply(); }
}

// Back to a full sweep: the band in use, or the first calibration
static void dt_tune_leave(void) {
  set_sweep_points(SWEEP_POINTS_MAX);
  if (dt_band >= 0) dt_select_band(dt_band);
  else { int s = dt_any_cal_slot(); if (s >= 0) load_properties(s); }
}

// Frequency keypad: digits and one decimal point, then kHz or MHz
static void dt_kp_open(void) {
  U.kp[0] = 0; U.kp_err = NULL; U.kp_target = 0;
  dt_go(V_KEYPAD, 0);
}
// The same keypad from Antenna Check: the typed frequency becomes the TARGET (issue #68)
static void dt_kp_open_target(void) {
  U.kp[0] = 0; U.kp_err = NULL; U.kp_target = 1;
  dt_go(V_KEYPAD, 0);
}
static void dt_kp_open_span(uint8_t tgt) {
  U.kp[0] = 0; U.kp_err = NULL; U.kp_target = tgt;
  dt_go(V_KEYPAD, 0);
}

static void dt_kp_press(char c) {
  int n = strlen(U.kp);
  U.kp_err = NULL;
  if (c == '<') { if (n) U.kp[n - 1] = 0; }
  else if (c == '.' ? !strchr(U.kp, '.') && n < DT_KP_LEN : n < DT_KP_LEN) { U.kp[n] = c; U.kp[n + 1] = 0; }
  U.dirty = true;
}

// Typed text times unit (1000 or 1000000) in Hz, 0 if empty or too big
static freq_t dt_kp_value(uint32_t unit) {
  uint64_t whole = 0, frac = 0, div = 1;
  bool point = false, digits = false;
  for (const char *s = U.kp; *s; s++) {
    if (*s == '.') { point = true; continue; }
    digits = true;
    if (!point) whole = whole * 10 + (*s - '0');
    else if (div < 1000000) { frac = frac * 10 + (*s - '0'); div *= 10; }
    if (whole > 100000000ULL) return 0;
  }
  if (!digits) return 0;
  uint64_t hz = whole * unit + frac * unit / div;
  return hz > 0xFFFFFFFFULL ? 0 : (freq_t)hz;
}

static void dt_kp_enter(uint32_t unit) {
  freq_t f = dt_kp_value(unit);
  if (U.kp_target == 1) {                          // Antenna Check's TARGET: anywhere in the sweep on screen
    if (!U.kp[0]) { dt_go(V_CHECK, 0); return; }   // nothing typed: back unchanged
    if (f < frequency0 || f > frequency1) { U.kp_err = "Bu bandın tarama aralığı dışında"; U.dirty = true; return; }
    dt_target_freq = f;
    dt_go(V_CHECK, 0);
    return;
  }
  if (U.kp_target == 2 || U.kp_target == 3) {      // Custom Span start / stop
    if (!U.kp[0]) { dt_go(V_SPAN, U.kp_target - 2); return; }
    if (f < 50000 || f > FREQUENCY_MAX) {
      U.kp_err = f && f < 50000 ? "En az 50 kHz olmalı" : "H4 için çok yüksek";
      U.dirty = true;
      return;
    }
    if (U.kp_target == 2) {
      U.cust_f0 = f;
      if (U.cust_f1 <= U.cust_f0) U.cust_f1 = U.cust_f0 + 10000000U <= FREQUENCY_MAX ? U.cust_f0 + 10000000U : FREQUENCY_MAX;
    } else {
      if (f <= U.cust_f0) { U.kp_err = "Bitiş başlangıçtan büyük olmalı"; U.dirty = true; return; }
      U.cust_f1 = f;
    }
    dt_go(V_SPAN, U.kp_target - 2);
    return;
  }
  if (U.kp_target == 4 || U.kp_target == 5) {      // CW Generator or RX Signal Check frequency
    uint8_t ret = U.kp_target == 4 ? V_GEN : V_RX_SIG;
    if (!U.kp[0]) { dt_go(ret, 0); return; }
    if (f < 50000 || f > FREQUENCY_MAX) {
      U.kp_err = f && f < 50000 ? "En az 50 kHz olmalı" : "H4 için çok yüksek";
      U.dirty = true;
      return;
    }
    if (U.kp_target == 4) { U.gen_f = f; dt_go(V_GEN, 0); dt_gen_apply(); }
    else                  { U.rx_sig_f = f; dt_go(V_RX_SIG, 0); dt_rx_apply_sig(); }
    return;
  }
  if (!U.kp[0]) { dt_go(V_TUNE, 0); return; }      // nothing typed: back unchanged
  if (f < DT_KP_MIN || f > FREQUENCY_MAX) {
#ifdef DT_V2
    U.kp_err = f && f < DT_KP_MIN ? "Çok düşük: en az 10 kHz olmalı" : "Bu cihaz için çok yüksek";
#else
    U.kp_err = f && f < DT_KP_MIN ? "Çok düşük: en az 10 kHz olmalı" : "H4 için çok yüksek";
#endif
    U.dirty = true;
    return;
  }
  U.tune_f = f;
  while (U.tune_step > 0 && dt_tune_steps[U.tune_step] > f / 10) U.tune_step--;   // a step that fits
  dt_go(V_TUNE, 0);
  dt_tune_apply();
}

// Wait until nothing touches the screen
static void dt_touch_wait_up(void) {
  while (touch_check() != EVT_TOUCH_NONE) chThdSleepMilliseconds(10);
}
// After a tap has been handled. A console command waiting for this thread ends the wait: with a
// touch sent over USB, the `release` that lifts it may be queued behind that command (issue #93).
// Nothing acts on a touch that is still down, only on a new press, so leaving early is safe.
// For the same reason the wait gives up after 2 seconds: a panel that reads pressed for good
// (stuck, or squeezed by its case) no longer freezes the screen, and the jog keeps working
// (suggested by Specter242, pull request #37).
#define DT_TOUCH_WAIT_TICKS 200   // x 10 ms
static void dt_touch_wait_up_or_cmd(void) {
  for (int t = 0; t < DT_TOUCH_WAIT_TICKS && touch_check() != EVT_TOUCH_NONE && !dt_console_waiting(); t++)
    chThdSleepMilliseconds(10);
}

static void dt_touch_calibrate(void) {
  // Started by a tap, the finger is still on the row: let it lift first, or the
  // routine takes that same tap as its first point and shows only the second
  // (issue #19)
  dt_touch_wait_up();
  ui_touch_cal_exec();    // turns the screen to landscape and back (ui.c)
}

#ifndef DT_V2
//------------------------------------------------------------------------------
// AI Assistant over internal USART1 (SD1, PA9/PA10, 115200 8N1) to ESP32-C3
//------------------------------------------------------------------------------
static void dt_ai_append(int *pos, const char *s) {
  int rem = DT_AI_BUF_SIZE - 1 - *pos;
  if (rem <= 0 || !s) return;
  int len = (int)strlen(s);
  if (len > rem) {
    len = rem;
    while (len > 0 && ((uint8_t)s[len] & 0xC0) == 0x80) len--;
  }
  if (len > 0) {
    memcpy(dt_ai_buf + *pos, s, (size_t)len);
    *pos += len;
  }
  dt_ai_buf[*pos] = 0;
}

static void dt_ai_set(const char *s) {
  int pos = 0;
  dt_ai_buf[0] = 0;
  dt_ai_append(&pos, s);
}

#if defined(NANOVNA_F303)
static void dt_ai_uart_init(void) {
  if (U.ai_uart_on) return;
  static const SerialConfig cfg = { 115200, 0, USART_CR2_STOP1_BITS, 0 };
  sdStart(&SD1, &cfg);
  U.ai_uart_on = 1;
}

static void dt_ai_uart_flush(void) {
  uint8_t b[32];
  while (sdReadTimeout(&SD1, b, sizeof b, TIME_IMMEDIATE) > 0) {}
}

static void dt_ai_uart_write(const char *s, int len) {
  if (len > 0) sdWriteTimeout(&SD1, (const uint8_t *)s, (size_t)len, MS2ST(500));
}

static int dt_ai_uart_readline(char *buf, int max, int timeout_ms, bool allow_cancel) {
  int n = 0, elapsed = 0;
  while (elapsed < timeout_ms) {
    uint8_t c;
    if (sdReadTimeout(&SD1, &c, 1, MS2ST(50)) == 1) {
      if (c == '\r') continue;
      if (c == '\n') { buf[n] = 0; return n; }
      if (n < max - 1) buf[n++] = (char)c;
    } else {
      elapsed += 50;
      if (allow_cancel && elapsed >= 350 && (get_buttons() || touch_check() != EVT_TOUCH_NONE)) {
        buf[0] = 0;
        return -2;
      }
    }
  }
  buf[n] = 0;
  return n > 0 ? n : -1;
}
#else
static char dt_ai_sim_tx[512];
static int  dt_ai_sim_tx_len;
static void dt_ai_uart_init(void) { U.ai_uart_on = 1; }
static void dt_ai_uart_flush(void) { dt_ai_sim_tx_len = 0; }
static void dt_ai_uart_write(const char *s, int len) {
  for (int i = 0; i < len; i++) {
    if (s[i] == '\n') {
      dt_ai_sim_tx[dt_ai_sim_tx_len] = 0;
      sim_ai_cmd(dt_ai_sim_tx);
      dt_ai_sim_tx_len = 0;
    } else if (dt_ai_sim_tx_len < (int)sizeof dt_ai_sim_tx - 1) {
      dt_ai_sim_tx[dt_ai_sim_tx_len++] = s[i];
    }
  }
}
static int dt_ai_uart_readline(char *buf, int max, int timeout_ms, bool allow_cancel) {
  (void)allow_cancel;
  return sim_ai_readline(buf, max, timeout_ms);
}
#endif

static void __attribute__((noinline)) dt_ai_tx(const char *s) { dt_ai_uart_write(s, (int)strlen(s)); }
static void __attribute__((noinline)) dt_ai_tx_u(uint32_t v, char sep) {
  char b[16];
  char *p = dt_fmt_uint(b, v);
  if (sep) { *p++ = sep; *p = 0; }
  dt_ai_tx(b);
}
static void __attribute__((noinline)) dt_ai_tx_f(float v, char sep) {
  char b[18], *p;
  if (!(v > -9999.0f && v < 9999.0f)) p = dt_cat(b, "999");
  else p = dt_fmt_fixed(b, v, 2);
  if (sep) { *p++ = sep; *p = 0; }
  dt_ai_tx(b);
}

static void __attribute__((noinline)) dt_ai_tx_ua(const uint32_t *a, int n, char end) {
  for (int i = 0; i < n; i++) dt_ai_tx_u(a[i], i < n - 1 ? ',' : end);
}
static void __attribute__((noinline)) dt_ai_tx_fa(const float *a, int n, char end) {
  for (int i = 0; i < n; i++) dt_ai_tx_f(a[i], i < n - 1 ? ',' : end);
}

static void dt_ai_show_busy(const char *msg) {
  int pos = 0;
  dt_ai_buf[0] = 0;
  dt_ai_append(&pos, "#AI ASİSTAN\n");
  dt_ai_append(&pos, msg);
  dt_ai_append(&pos, "\n\nİptal: ekrana dokunun.");
  U.ai_state = 1;
  U.ai_page = 0;
  dt_render();
}

static void dt_ai_recv(int first_timeout_ms) {
  char line[256];
  int tmo = first_timeout_ms;
  bool got_stat = false;
  for (;;) {
    int n = dt_ai_uart_readline(line, sizeof line, tmo, true);
    if (n == -2) {
      dt_ai_set("#İPTAL\nİşlem iptal edildi.");
      U.ai_state = 3; U.ai_page = 0; U.dirty = true;
      return;
    }
    if (n < 0) {
      dt_ai_set(got_stat
        ? "#ZAMAN AŞIMI\nAI yanıtı gelmedi. WI-FI panelinden ağı ve API anahtarını kontrol edin."
        : "#ESP32-C3 YOK\nP3 UART (TX->GPIO20, RX->GPIO21, GND) ve ESP32 beslemesini kontrol edin.");
      U.ai_state = 3; U.ai_page = 0; U.dirty = true;
      return;
    }
    if (line[0] != '@') continue;
    if (strncmp(line, "@STAT ", 6) == 0) {
      got_stat = true;
      tmo = 48000;
      dt_ai_show_busy(line + 6);
      continue;
    }
    if (strncmp(line, "@ERR ", 5) == 0) {
      int pos = 0;
      dt_ai_buf[0] = 0;
      dt_ai_append(&pos, "#HATA\n");
      dt_ai_append(&pos, line + 5);
      dt_ai_append(&pos, "\n\nAyarlar için WI-FI tuşuna basın.");
      U.ai_state = 3; U.ai_page = 0; U.dirty = true;
      return;
    }
    if (strcmp(line, "@BYE") == 0) {
      dt_ai_set("#WI-FI KAPALI\nRF sessiz mod aktif. Ölçüm yapıp ANALİZ'e basabilirsiniz.");
      U.ai_state = 0; U.ai_page = 0; U.dirty = true;
      return;
    }
    bool is_ok = strcmp(line, "@OK") == 0;
    bool is_ap = strcmp(line, "@AP") == 0;
    if (is_ok || is_ap) {
      int pos = 0, para_len = 0;
      bool prev_head = false;
      dt_ai_buf[0] = 0;
      for (;;) {
        int ln = dt_ai_uart_readline(line, sizeof line, 4000, false);
        if (ln < 0 || strcmp(line, "@END") == 0) break;
        bool cur_head = (line[0] == '#');
        bool cur_bullet = (line[0] == '-');
        char prev_end = pos > 0 ? dt_ai_buf[pos - 1] : 0;
        bool join = is_ok && pos > 0 && !prev_head && !cur_head && !cur_bullet &&
                    prev_end != '.' && prev_end != '!' && prev_end != '?' && prev_end != ':' &&
                    (para_len + ln + 1 < 310);
        if (pos > 0) dt_ai_append(&pos, join ? " " : "\n");
        para_len = join ? (para_len + ln + 1) : ln;
        dt_ai_append(&pos, line);
        prev_head = cur_head;
      }
      if (!dt_ai_buf[0]) dt_ai_set("#AI ASİSTAN\nBoş yanıt.");
      U.ai_state = is_ap ? 4 : 2;
      U.ai_page = 0; U.dirty = true;
      return;
    }
  }
}

static void dt_ai_cmd(const char *busy, const char *cmd, int tmo) {
  dt_touch_wait_up_or_cmd();
  dt_ai_uart_init();
  dt_ai_uart_flush();
  dt_ai_show_busy(busy);
  if (cmd) dt_ai_tx(cmd);
  if (tmo > 0) { dt_ai_recv(tmo); last_button = 0; }
}

static void dt_ai_analyze(void) {
  if (!U.have && !U.tune_have && !U.cab.flags) {
    dt_ai_set("#ÖLÇÜM YOK\nÖnce Anten Kontrol, Canlı Ölçüm, S21/TDR/LC veya Kablo Kontrol'de ölçüm yapın.");
    U.ai_state = 3; U.ai_page = 0; U.dirty = true;
    return;
  }
  uint8_t srcv = U.ai_src_view;
  bool is_rx = (srcv == V_RX_SIG || srcv == V_RX_SCAN);
  const char *mode_tag = (is_rx && U.have) ? "rx "
                       : (srcv == V_CHART && U.chart == DT_CHART_S21 && U.have) ? "s21 "
                       : (srcv == V_CHART && U.chart == DT_CHART_TDR && U.have) ? "tdr "
                       : (srcv == V_LMATCH && U.have) ? "lmatch "
                       : (srcv == V_LC && U.have) ? "lc "
                       : U.have ? "ant " : U.tune_have ? "tune " : "cab ";
  dt_ai_cmd("ESP32-C3'e gönderiliyor...", "@AI ", 0);
  dt_ai_tx(mode_tag);
  dt_ai_tx(dt_itu == DT_ITU_R1 ? "R1 " : dt_itu == DT_ITU_R3 ? "R3 " : "R2 ");
  dt_ai_tx((DT_CFG_FLAGS & DT_FLAG_Z75) ? "75 " : "50 ");
  { int cs = dt_cal_state();
    dt_ai_tx(cs == 1 ? "OK" : cs == 2 ? "TEMEL" : "YOK"); }

  if (U.have && is_rx && sweep_points >= 2) {
    int pk = 0; float bv = -120.0f;
    for (int k = 0; k < sweep_points; k++) {
      float db = dt_rx_point_dbm(k);
      if (db > bv) { bv = db; pk = k; }
    }
    freq_t pf = getFrequency(pk);
    uint32_t ru[4] = { frequency0 / 1000, frequency1 / 1000,
                       (U.rx_sig_f ? U.rx_sig_f : get_sweep_frequency(ST_CENTER)) / 1000, pf / 1000 };
    float rf[1] = { bv };
    dt_ai_tx(" R:"); dt_ai_tx(dt_rx_service(pf)); dt_ai_tx(";");
    dt_ai_tx_ua(ru, 4, ';'); dt_ai_tx_fa(rf, 1, 0);
  } else if (U.have) {
    freq_t blo = dt_band >= 0 ? dt_band_lo(dt_band) : 0;
    freq_t bhi = dt_band >= 0 ? dt_band_hi(dt_band) : 0;
    freq_t ft = dt_target_freq ? dt_target_freq : get_sweep_frequency(ST_CENTER);
    float tswr, tr, tx;
    dt_at_freq(ft, &tswr, &tr, &tx);
    uint32_t uv[8] = {
      blo / 1000, bhi / 1000, frequency0 / 1000, frequency1 / 1000,
      ft / 1000, U.res.f_dip / 1000,
      (U.res.flags & DTM_BW_VALID) ? (U.res.bw_hi - U.res.bw_lo) / 1000 : 0,
      U.res.flags
    };
    float fv[8] = {
      tswr, tr, tx, U.res.swr, U.res.r, U.res.x,
      dt_band >= 0 ? dt_swr_at_freq(blo) : 0.0f,
      dt_band >= 0 ? dt_swr_at_freq(bhi) : 0.0f
    };
    dt_ai_tx(" A:");
    dt_ai_tx(dt_band >= 0 ? dt_bands[dt_band].name : "Serbest"); dt_ai_tx(";");
    dt_ai_tx(dt_band >= 0 ? dt_mode_name(dt_mode) : "-");        dt_ai_tx(";");
    dt_ai_tx_ua(uv, 8, ';');
    dt_ai_tx_fa(fv, 8, ';');
    if (sweep_points >= 2) {
      for (int i = 0; i < 25; i++) {
        float s = dt_swr_point(i * (sweep_points - 1) / 24);
        uint32_t v = (s > 0.0f && s < 99.9f) ? (uint32_t)(s * 100.0f + 0.5f) : 9999;
        dt_ai_tx_u(v, i < 24 ? ',' : 0);
      }
    }
    if (srcv == V_CHART && U.chart == DT_CHART_S21 && sweep_points >= 2) {
      float mx = -120.0f, mn = 120.0f; int pk = 0;
      float s21v[17];
      for (int i = 0; i < 17; i++) {
        int ci = i * (DT_CHART_MAX - 1) / 16;
        int k  = i * (sweep_points - 1) / 16;
        s21v[i] = dt_s21_point_db(ci, k);
        if (s21v[i] > mx) { mx = s21v[i]; pk = i; }
        if (s21v[i] < mn) mn = s21v[i];
      }
      int mk_ci = U.mk < DT_CHART_MAX ? U.mk : 0;
      int mk_k = mk_ci * (sweep_points - 1) / (DT_CHART_MAX - 1);
      int lo = pk, hi = pk;
      while (lo > 0 && s21v[lo - 1] >= mx - 3.0f) lo--;
      while (hi < 16 && s21v[hi + 1] >= mx - 3.0f) hi++;
      freq_t bw = (hi > lo) ? (getFrequency(hi * (sweep_points - 1) / 16) - getFrequency(lo * (sweep_points - 1) / 16)) : 0;
      uint32_t su[5] = { frequency0 / 1000, frequency1 / 1000, getFrequency(mk_k) / 1000, bw / 1000, U.s21_ref_ok };
      float sf[3] = { dt_s21_point_db(mk_ci, mk_k), mx, mn };
      dt_ai_tx(" S:"); dt_ai_tx_ua(su, 5, ';'); dt_ai_tx_fa(sf, 3, ';'); dt_ai_tx_fa(s21v, 17, 0);
    } else if (srcv == V_CHART && U.chart == DT_CHART_TDR && sweep_points >= 4) {
      float d_max = 10.0f; int pk = 0;
      dt_calc_tdr(&d_max, &pk);
      float vf = dt_vf_on() ? dt_vf_hh() / 100.0f : dt_coax[DT_COAX_IDX].vf;
      float df[4] = { vf, d_max, (float)pk * d_max / 63.0f, M.ca[pk] * 100.0f };
      dt_ai_tx(" D:"); dt_ai_tx(M.ca[pk] < 0.15f ? "MATCH;" : M.cb[pk] >= 0.0f ? "OPEN;" : "SHORT;");
      dt_ai_tx_fa(df, 4, 0);
    } else if (srcv == V_LMATCH) {
      float sv, pv, qv;
      int topo = dt_calc_lmatch(ft, tr, tx, tswr, dt_port_z(), U.lmatch_hp != 0, &sv, &pv, &qv);
      uint32_t mu[2] = { ft / 1000, (uint32_t)topo };
      float mf[5] = { tr, tx, sv, pv, qv };
      dt_ai_tx(" M:"); dt_ai_tx(U.lmatch_hp ? "HP;" : "LP;"); dt_ai_tx_ua(mu, 2, ';'); dt_ai_tx_fa(mf, 5, 0);
    } else if (srcv == V_LC) {
      dt_calc_lc_model();
      dt_ai_tx(" L:"); dt_ai_tx(U.lc_xtal ? "XTAL;" : (M.t_x >= 0.0f ? "IND;" : "CAP;"));
      if (U.lc_xtal) {
        uint32_t lu[2] = { M.f_dip / 1000, M.bw / 1000 };
        float lf[3] = { M.t_swr, M.t_r, M.swr };
        dt_ai_tx_ua(lu, 2, ';'); dt_ai_tx_fa(lf, 3, 0);
      } else {
        uint32_t lu[2] = { M.tune_f / 1000, M.f_dip / 1000 };
        float lf[4] = { M.t_x >= 0.0f ? M.t_x : -M.t_x, M.r, M.x, M.swr };
        dt_ai_tx_ua(lu, 2, ';'); dt_ai_tx_fa(lf, 4, 0);
      }
    }
  } else if (U.tune_have) {
    float fv[4] = { U.tune_swr, U.tune_r, U.tune_x, U.tune_best };
    dt_ai_tx(" T:"); dt_ai_tx_u(U.tune_f / 1000, ';'); dt_ai_tx_fa(fv, 4, 0);
  }
  if (U.cab.flags) {
    float vf = dt_vf_on() ? dt_vf_hh() / 100.0f : dt_coax[DT_COAX_IDX].vf;
    float fv[4] = { vf, DT_C_MPS * vf * U.cab.delay / 2.0f, U.cab_loss_hf, U.cab_loss_vhf };
    dt_ai_tx(" C:");
    dt_ai_tx(dt_vf_on() ? "Ozel" : dt_coax[DT_COAX_IDX].name); dt_ai_tx(";");
    dt_ai_tx((U.cab.flags & DT_CABLE_LOADED) ? "LOAD;" : (U.cab.flags & DT_CABLE_SHORT) ? "SHORT;" : "OPEN;");
    dt_ai_tx_fa(fv, 4, 0);
  }
  dt_ai_tx("\n");
  dt_ai_recv(2000);
  last_button = 0;
}

static void dt_ai_wifi_on(void)  { dt_ai_cmd("Wi-Fi panel açılıyor...", "@WIFI\n", 5000); }
static void dt_ai_wifi_off(void) { dt_ai_cmd("Wi-Fi kapatılıyor...", "@OFF\n", 2000); }
#endif // !DT_V2

static void dt_select(void) {
  switch (U.view) {
  case V_HELP: dt_back(); break;
  case V_CABLE_TBL: dt_back(); break;
  case V_MENU:
    switch (U.sel) {
      case M_CHECK:    if (dt_band >= 0) dt_open_check(); else dt_go(V_GROUPS, 0); break;
      case M_MULTI:    dt_multi_reset(); dt_go(V_MULTI, 0); dt_multi_scan(); break;
      case M_TUNE:     dt_tune_open(); break;
      case M_CABLE:    dt_go(V_CABLE, 0); break;
      case M_SAVED:    U.del_armed = 0; { int n = dt_saved_count(); dt_go(V_SAVED, n ? n - 1 : 0); } break;
      case M_CAL:      dt_go(V_CAL_SETUP, 0); break;
      case M_SETTINGS: dt_go(V_SETTINGS, 0); break;
      case M_SWR:      U.chart_adv = 0; dt_chart_open(DT_CHART_SWR); break;
      case M_ADV:      dt_go(V_ADV, 0); break;
#ifndef DT_V2
      case M_AI:       U.ai_src_view = V_MENU; dt_go(V_AI, 0); break;
#endif
    }
    break;
  case V_ADV:
    switch (U.sel) {
      case A_SMITH:  U.chart_adv = 1; dt_chart_open(DT_CHART_SMITH); break;
      case A_RX:     U.chart_adv = 1; dt_chart_open(DT_CHART_RX); break;
      case A_S21:    U.chart_adv = 1; dt_chart_open(DT_CHART_S21); break;
      case A_TDR:    U.chart_adv = 1; dt_chart_open(DT_CHART_TDR); break;
      case A_LMATCH:
        if (dt_band >= 0) dt_select_band(dt_band);
        else if (frequency1 <= frequency0) { dt_go(V_GROUPS, 0); break; }
        dt_go(V_LMATCH, 0);
        break;
      case A_LC:
        if (dt_band >= 0 || frequency1 <= frequency0) dt_lc_apply_range(0);
        dt_go(V_LC, 0);
        break;
      case A_SPAN:
        if (!U.cust_f0 || U.cust_f1 <= U.cust_f0) { U.cust_f0 = 88000000; U.cust_f1 = 108000000; }
        dt_go(V_SPAN, 0);
        break;
      case A_GEN:
        if (!U.gen_f) U.gen_f = 145500000;
        if (!U.gen_step) U.gen_step = 2;   // 100 kHz default
        U.gen_on = 0;                      // ALWAYS start safely OFF
        dt_go(V_GEN, 0);
        dt_gen_apply();
        break;
      case A_RXSCAN:
        dt_go(V_RX_SCAN, 0);
        dt_rx_apply_band(U.rx_band);
        break;
      case A_RXSIG:
        if (!U.rx_sig_f) U.rx_sig_f = 433920000;
        dt_go(V_RX_SIG, 0);
        dt_rx_apply_sig();
        break;
      case A_COAXT:  U.cx_step = 0; U.cx_err = 0; if (!U.cx_lstep) U.cx_lstep = 1; dt_go(V_COAXT, 0); break;
    }
    break;
  case V_GEN:
    U.gen_on ^= 1;
    dt_gen_apply();
    break;
  case V_RX_SCAN:
    if (U.have && sweep_points >= 2) {
      dt_build_model();
      if (U.sel < M.n_items) {
        int idx = (int)M.cb[U.sel];
        if (idx >= 0 && idx < DT_S21_REF_N)
          U.rx_sig_f = getFrequency(idx * (sweep_points - 1) / (DT_S21_REF_N - 1));
      }
    }
    dt_go(V_RX_SIG, 0);
    dt_rx_apply_sig();
    break;
  case V_RX_SIG:
    U.rx_span = (uint8_t)((U.rx_span + 1) % DT_RX_SPANS);
    dt_rx_apply_sig();
    break;
  case V_SPAN:
    switch (U.sel) {
      case 0: dt_kp_open_span(2); break;
      case 1: dt_kp_open_span(3); break;
      case 2: U.cust_f0 = 88000000;  U.cust_f1 = 108000000; U.dirty = true; break;
      case 3: U.cust_f0 = 118000000; U.cust_f1 = 137000000; U.dirty = true; break;
      case 4: U.cust_f0 = 446000000; U.cust_f1 = 447000000; U.dirty = true; break;
      case 5: U.cust_f0 = 1000000;   U.cust_f1 = 500000000; U.dirty = true; break;
      case 6: dt_apply_span_raw(U.cust_f0, U.cust_f1); U.chart_adv = 1; U.chart = DT_CHART_SWR; U.mk_set = 0; dt_go(V_CHART, 0); break;
      case 7: dt_apply_span_raw(U.cust_f0, U.cust_f1); U.chart_adv = 1; U.chart = DT_CHART_S21; U.mk_set = 0; dt_go(V_CHART, 0); break;
      case 8: dt_apply_span_raw(U.cust_f0, U.cust_f1); U.chart_adv = 1; U.chart = DT_CHART_TDR; U.mk_set = 0; dt_go(V_CHART, 0); break;
      case 9: dt_apply_span_raw(U.cust_f0, U.cust_f1); dt_go(V_LC, 0); break;
    }
    break;
  case V_MULTI:
    if (U.sel < U.multi_n) dt_open_band(dt_groups[U.multi_group].first + U.sel);
    break;
  case V_GROUPS: {
    U.group = U.sel;
    int sel = 0;
    if (dt_band >= dt_groups[U.group].first && dt_band < dt_groups[U.group].first + dt_groups[U.group].count)
      sel = dt_band - dt_groups[U.group].first;
    dt_go(V_BANDS, sel);
    break;
  }
  case V_BANDS:     dt_open_band(dt_groups[U.group].first + U.sel); break;
  case V_CAL_SETUP: dt_cal_begin(U.sel); break;
  case V_CAL_STEP:  if (!U.cal_busy) dt_cal_measure(); break;
  case V_CAL_DONE:  dt_open_check(); break;
  case V_SETTINGS:
    switch (U.sel) {
      case S_THEME:  DT_CFG_THEME = (uint8_t)((DT_CFG_THEME & 0xF8) | ((DT_THEME_IDX + 1) % DT_THEME_COUNT)); break;
      case S_BRIGHT: config._brightness = config._brightness >= 100 ? 25 : config._brightness + 25 - config._brightness % 25;
#ifdef __LCD_BRIGHTNESS__
                     lcd_setBrightness(config._brightness);
#endif
                     break;
#ifndef DT_V2
      case S_SCREEN: {
        int rm = (DT_IS_LAND ? 2 : 0) | ((DT_CFG_FLAGS & DT_FLAG_ROT_ALT) ? 1 : 0);
        rm = (rm + 1) & 3;
        if (rm & 2) DT_CFG_THEME |= DT_THEME_LANDSCAPE; else DT_CFG_THEME &= (uint8_t)~DT_THEME_LANDSCAPE;
        if (rm & 1) DT_CFG_FLAGS |= DT_FLAG_ROT_ALT;    else DT_CFG_FLAGS &= (uint8_t)~DT_FLAG_ROT_ALT;
        dt_apply_rotation();
        break;
      }
#else
      case S_SCREEN: DT_CFG_FLAGS ^= DT_FLAG_ROT_ALT; dt_apply_rotation(); break;
#endif
      case S_JOG:    DT_CFG_FLAGS ^= DT_FLAG_JOG_REV; break;
      case S_TOUCH:  dt_touch_calibrate(); break;
      case S_REF:    DT_CFG_FLAGS ^= DT_FLAG_Z75; break;
      case S_ITU: {
        int r = dt_itu >= DT_ITU_R3 ? DT_ITU_R1 : dt_itu + 1;
        dt_itu_store(r);
        dt_itu_apply(r);
        if (dt_band >= 0) dt_select_band(dt_band);   // refresh sweep to the region's band edges
        break;
      }
      case S_GEN:    if (++config._band_mode >= 3) config._band_mode = 0;
                     si5351_set_band_mode(config._band_mode); break;
      case S_DFU:
        if (!U.dfu_armed) { U.dfu_armed = 1; U.dirty = true; return; }   // first press asks
#ifdef __DFU_SOFTWARE_MODE__
        ui_enter_dfu();
#endif
        return;
#if !defined(DT_V2) && !defined(DT_NO_SD)
      case S_BACKUP:  U.sd_armed = 0; dt_sd_result(dt_sd_backup(), " yedek"); U.dirty = true; return;
      case S_RESTORE:
        if (!U.sd_armed) { U.sd_armed = 1; U.sd_msg = NULL; U.dirty = true; return; }   // first press asks
        U.sd_armed = 0; dt_sd_result(dt_sd_restore(0), " yüklendi"); U.dirty = true; return;
#endif
      case S_ABOUT:  dt_go(V_ABOUT, 0); return;
    }
    dt_save_config();
    U.dirty = true;
    break;
  case V_ABOUT: dt_back(); break;
  case V_SAVED: dt_saved_compare(U.sel); break;
  case V_TUNE:  U.tune_step = (U.tune_step + 1) % DT_TUNE_STEPS; U.dirty = true; break;   // jog push: next step
  case V_CHART: {
    U.chart = (U.chart + 1) % DT_CHART_COUNT;
    U.mk_set = 0;
    bool ns = (U.chart == DT_CHART_S21);
    if (ns != dt_need_s21) { dt_need_s21 = ns; if (ns) U.have = false; }
    U.dirty = true;
    break;
  }
  case V_LMATCH: U.lmatch_hp ^= 1; U.dirty = true; break;
  case V_LC:     U.lc_xtal ^= 1; U.dirty = true; break;
  case V_CABLE:
    if (U.vf_edit) dt_vf_fire(U.vf_key);
    else if (U.cab_pick) dt_coax_choose(U.cab_pick_sel);
    else dt_cable_measure();
    break;
  case V_KEYPAD: dt_kp_enter(1000000); break;      // jog push: MHz
  case V_COAXT:                                    // jog push: the main key
    if (U.cx_busy) break;
    if (U.cx_step == 0) { U.cx_step = 1; U.dirty = true; }
    else if (U.cx_step == 1) dt_cx_open();
    else if (U.cx_step == 2) dt_cx_short();
    else dt_back();
    break;
#ifndef DT_V2
  case V_AI:
    if (U.ai_state != 1) dt_ai_analyze();
    break;
#endif
  }
}

static void dt_move(int dir) {
  if (U.view == V_TUNE) { dt_tune_move(dir); return; }
#ifndef DT_V2
  if (U.view == V_AI) {
    if (U.ai_pages > 1) {
      int p = (int)U.ai_page + (dir > 0 ? 1 : -1);
      if (p >= 0 && p < U.ai_pages) { U.ai_page = (uint8_t)p; U.dirty = true; }
    }
    return;
  }
#endif
  if (U.view == V_COAXT) {                         // jog sets the real length
    if (U.cx_step != 0) return;
    int v = U.cx_len10 + (dir > 0 ? 1 : -1) * dt_cx_steps[U.cx_lstep % 3];
    if (v < 0) v = 0;
    if (v > 9999) v = 9999;
    U.cx_len10 = (int16_t)v; U.dirty = true;
    return;
  }
  if (U.view == V_CABLE && U.vf_edit) {            // jog walks the keypad; push activates the key
    U.vf_key = (uint8_t)((U.vf_key + 12 + (dir > 0 ? 1 : -1)) % 12);
    U.dirty = true;
    return;
  }
  if (U.view == V_CABLE && U.cab_pick) {           // jog moves the highlight; SELECT saves it
    U.cab_pick_sel = (U.cab_pick_sel + DT_COAX_COUNT + (dir > 0 ? 1 : -1)) % DT_COAX_COUNT;
    U.dirty = true;
    return;
  }
  if (U.view == V_CABLE && dt_vf_on()) { dt_vf_nudge(dir); return; }   // don't wipe a typed VF by stepping cables
  if (U.view == V_CABLE) {                         // list closed: jog still steps the coax type
    int c = (DT_COAX_IDX + (dir > 0 ? 1 : DT_COAX_COUNT - 1)) % DT_COAX_COUNT;
    dt_coax_set(c);
    U.dirty = true;
    return;
  }
  if (U.view == V_GEN) {
    freq_t st = dt_gen_steps[U.gen_step % DT_GEN_STEPS];
    if (dir > 0 && U.gen_f + st <= FREQUENCY_MAX) U.gen_f += st;
    if (dir < 0 && U.gen_f >= 50000 + st)         U.gen_f -= st;
    dt_gen_apply();
    return;
  }
  if (U.view == V_RX_SCAN) {
    U.sel = (uint8_t)((U.sel + 4 + (dir > 0 ? 1 : -1)) % 4);
    U.dirty = true;
    return;
  }
  if (U.view == V_RX_SIG) {
    freq_t st = dt_rx_spans[U.rx_span % DT_RX_SPANS] / 10;
    if (st < 10000) st = 10000;
    if (dir > 0 && U.rx_sig_f + st <= FREQUENCY_MAX) U.rx_sig_f += st;
    if (dir < 0 && U.rx_sig_f >= 100000 + st)        U.rx_sig_f -= st;
    dt_rx_apply_sig();
    return;
  }
  if (U.view == V_CHART) {                         // jog moves the marker
    int lim = U.chart == DT_CHART_TDR ? 64 : DT_CHART_MAX;
    int mk = U.mk + dir;
    if (mk >= 0 && mk < lim) U.mk = (uint8_t)mk;
    U.mk_set = 1; U.dirty = true;
    return;
  }
  if (U.view == V_CHECK || U.view == V_LMATCH) {   // jog nudges the target frequency
    freq_t span = dt_band >= 0 ? dt_band_hi(dt_band) - dt_band_lo(dt_band) : frequency1 - frequency0;
    freq_t step = span / 50 ? span / 50 : 1;
    freq_t t = dt_target_freq ? dt_target_freq : get_sweep_frequency(ST_CENTER);
    if (dir > 0 && t + step <= frequency1) t += step;
    if (dir < 0 && t >= frequency0 + step) t -= step;
    dt_target_freq = t;
    U.dirty = true;
    return;
  }
  int n = dt_list_len();
  if (!n) return;
  U.del_armed = 0; U.sd_armed = 0; U.sd_msg = NULL; U.dfu_armed = 0;
  U.sel = (U.sel + n + (dir > 0 ? 1 : -1)) % n;
  U.dirty = true;
}

// Soft key k pressed on the current view
static void dt_key(int k) {
  switch (U.view) {
  case V_CHECK:                                    // MENU, down, BAND or CLEAR, up, SAVE or CAL
    if (k == 0) dt_go(V_MENU, M_CHECK);
    if (k == 1) dt_band_step(-1);
    if (k == 2) {
      if (U.cmp_seq) { U.cmp_seq = 0; U.dirty = true; }   // CLEAR the saved curve
      else dt_go(V_GROUPS, 0);
    }
    if (k == 3) dt_band_step(1);
    if (k == 4) {
      if (!dt_cal_ok()) {                           // CAL: calibrate this band's range
        int sel = dt_band >= 0 ? 3 : 0;
        for (int i = 0; dt_band >= 0 && i < DT_CAL_PRESETS; i++)
          if (dt_band_lo(dt_band) >= dt_cal_ranges[i].lo && dt_band_hi(dt_band) <= dt_cal_ranges[i].hi) { sel = i; break; }
        dt_go(V_CAL_SETUP, sel);
      } else {                                      // SAVE, then show it in the list
        int i = dt_saved_add();
        if (i >= 0) { U.del_armed = 0; dt_go(V_SAVED, i); }
      }
    }
    break;
  case V_MULTI:
    if (U.multi_busy) break;
    if (k == 0) dt_back();
    if (k == 1) { U.multi_group = (U.multi_group + 1) % DT_GROUPS; dt_multi_reset(); U.sel = 0; U.dirty = true; dt_multi_scan(); }
    if (k == 2) dt_multi_scan();
    if (k == 3) dt_select();
    break;
  case V_CAL_STEP:
    if (U.cal_busy) break;
    if (k == 0) dt_back();
    else if (U.cal_warn == 5) dt_cal_redo_open();
    else if (U.cal_warn && k == 1) dt_cal_advance();
    else if (U.cal_warn == 4) dt_cal_redo_open();
    else dt_cal_measure();
    break;
  case V_CAL_DONE:
    if (k == 0) dt_go(V_MENU, M_CHECK);
    if (k == 1) dt_cal_begin(U.cal_range);
    if (k == 2) dt_open_check();
    break;
  case V_ABOUT:
    dt_back();
    break;
  case V_SAVED:
    if (!dt_saved_count() || k == 0) { dt_back(); break; }
    if (k == 1) {
      if (!U.del_armed) U.del_armed = 1;            // first press asks, second deletes
      else {
        U.del_armed = 0;
        dt_saved_delete(U.sel);
        int n = dt_saved_count();
        if (U.sel >= n) U.sel = n ? n - 1 : 0;
      }
      U.dirty = true;
    }
    if (k == 2) dt_saved_compare(U.sel);
    break;
  case V_TUNE:
    if (k == 0) dt_go(V_MENU, M_TUNE);
    if (k == 1) { U.tune_step = (U.tune_step + 1) % DT_TUNE_STEPS; U.dirty = true; }
    if (k == 2) dt_tune_move(-1);
    if (k == 3) dt_tune_move(1);
    if (k == 4) dt_kp_open();
    break;
  case V_CHART:
    if (k == 0) dt_back();
    else if (U.chart == DT_CHART_S21) {
      if (k == 1) dt_s21_capture_thru();
      if (k == 2) dt_set_hold(!U.hold_on);
      if (k == 3) dt_select();
    } else if (U.chart == DT_CHART_TDR) {
      if (k == 1) { DT_CFG_FLAGS ^= DT_FLAG_METRES; dt_save_config(); U.dirty = true; }
      if (k == 2) dt_set_hold(!U.hold_on);
      if (k == 3) dt_select();
    } else {
      if (k == 1) { dt_band_step(-1); U.mk_set = 0; }
      if (k == 2) { dt_band_step(1); U.mk_set = 0; }
      if (k == 3) dt_select();
    }
    break;
  case V_LMATCH:
    if (k == 0) dt_back();
    if (k == 1) { U.lmatch_hp ^= 1; U.dirty = true; }
    if (k == 2) dt_set_hold(!U.hold_on);
#ifndef DT_V2
    if (k == 3) { U.ai_src_view = V_LMATCH; dt_go(V_AI, 0); dt_ai_analyze(); }
#endif
    break;
  case V_LC:
    if (k == 0) dt_back();
    if (k == 1) { U.lc_xtal ^= 1; U.dirty = true; }
    if (k == 2) dt_lc_apply_range((uint8_t)(U.lc_range + 1));
    if (k == 3) dt_set_hold(!U.hold_on);
    break;
  case V_GEN:
    if (k == 0) dt_back();
    if (k == 1) { U.gen_step = (uint8_t)((U.gen_step + 1) % DT_GEN_STEPS); U.dirty = true; }
    if (k == 2) { U.gen_pwr = (uint8_t)((U.gen_pwr + 1) & 3); dt_gen_apply(); }
    if (k == 3) dt_kp_open_span(4);
    if (k == 4) { U.gen_on ^= 1; dt_gen_apply(); }
    break;
  case V_RX_SCAN:
    if (k == 0) dt_back();
    if (k == 1) dt_move(-1);
    if (k == 2) dt_rx_apply_band((uint8_t)(U.rx_band + 1));
    if (k == 3) dt_move(1);
    if (k == 4) dt_select();
    break;
  case V_RX_SIG:
    if (k == 0) dt_back();
    if (k == 1) dt_kp_open_span(5);
    if (k == 2) { U.rx_span = (uint8_t)((U.rx_span + 1) % DT_RX_SPANS); dt_rx_apply_sig(); }
    if (k == 3) dt_set_hold(!U.hold_on);
    if (k == 4) { dt_go(V_RX_SCAN, 0); dt_rx_apply_band(U.rx_band); }
    break;
  case V_CABLE:
    if (U.cab_busy) break;
    if (U.vf_edit) {
      if (k == 0) { U.vf_edit = 0; U.vf_err = 0; U.dirty = true; }
      if (k == 1) dt_vf_commit();
      break;
    }
    if (U.cab_pick) {
      if (k == 0) dt_coax_close();
      if (k == 1) dt_vf_open();
      if (k == 2) dt_coax_choose(U.cab_pick_sel);
      break;
    }
    if (k == 0) dt_go(V_MENU, M_CABLE);
    if (k == 1) dt_coax_open();
    if (k == 2) { DT_CFG_FLAGS ^= DT_FLAG_METRES; dt_save_config(); U.dirty = true; }
    if (k == 3) dt_go(V_CABLE_TBL, 0);
    if (k == 4) dt_cable_measure();
    break;
  case V_CABLE_TBL:
    if (k == 0) dt_back();
    break;
  case V_KEYPAD:
    if (k == 0) dt_back();
    else if (U.kp_target == 1) {                   // BACK, RESET, kHz, MHz
      if (k == 1) { dt_mode_apply(); dt_go(V_CHECK, 0); }
      if (k == 2) dt_kp_enter(1000);
      if (k == 3) dt_kp_enter(1000000);
    } else {                                       // BACK, kHz, MHz
      if (k == 1) dt_kp_enter(1000);
      if (k == 2) dt_kp_enter(1000000);
    }
    break;
  case V_HELP:
    if (k == 0) dt_back();
    break;
#ifndef DT_V2
  case V_AI:
    if (U.ai_state == 1) break;
    if (k == 0) { dt_back(); break; }
    if (U.ai_state == 4) {
      if (k == 1) dt_ai_wifi_off();
      if (k == 2) dt_ai_analyze();
    } else if (U.ai_pages > 1) {
      if (k == 1) dt_ai_wifi_on();
      if (k == 2 && U.ai_page > 0) { U.ai_page--; U.dirty = true; }
      if (k == 3 && U.ai_page + 1 < U.ai_pages) { U.ai_page++; U.dirty = true; }
      if (k == 4) dt_ai_analyze();
    } else {
      if (k == 1) dt_ai_wifi_on();
      if (k == 2) dt_ai_analyze();
    }
    break;
#endif
  case V_COAXT:
    if (U.cx_busy) break;
    if (U.cx_step == 0) {                          // BACK, STEP, -, +, NEXT
      if (k == 0) dt_back();
      if (k == 1) { U.cx_lstep = (U.cx_lstep + 1) % 3; U.dirty = true; }
      if (k == 2) dt_move(-1);
      if (k == 3) dt_move(1);
      if (k == 4) dt_select();
    } else if (U.cx_step < 3) {
      if (k == 0) dt_back();
      if (k == 1) dt_select();
    } else {
      bool use = dt_cx_vf_ok();                    // BACK, M or FT, AGAIN, USE VF
      if (k == 0) dt_go(V_ADV, A_COAXT);
      if (k == 2) { U.cx_step = 0; U.dirty = true; }
      if (k == 1) {                                // units: keep the length the same
        float lm = dt_cx_len_m();
        DT_CFG_FLAGS ^= DT_FLAG_METRES; dt_save_config();
        float v = (DT_CFG_FLAGS & DT_FLAG_METRES) ? lm : lm * 3.28084f;
        U.cx_len10 = (int16_t)(v * 10.0f + 0.5f);
        U.dirty = true;
      }
      if (k == 3 && use) dt_cx_use_vf();
    }
    break;
  default:                                         // lists: BACK or MENU, UP, DOWN, SELECT
    if (k == 0) dt_back();
    if (k == 1) dt_move(-1);
    if (k == 2) dt_move(1);
    if (k == 3) dt_select();
    break;
  }
}

//------------------------------------------------------------------------------
// Input
//------------------------------------------------------------------------------
// Landscape touch coordinates (from the touch calibration) to active screen coordinates
static void dt_touch_to_screen(int lx, int ly, int *x, int *y) {
#ifndef DT_V2
  if (DT_IS_LAND) {
    if (DT_CFG_FLAGS & DT_FLAG_ROT_ALT) { *x = LCD_WIDTH - 1 - lx; *y = LCD_HEIGHT - 1 - ly; }
    else                                { *x = lx;                 *y = ly; }
    return;
  }
#endif
  if (DT_CFG_FLAGS & DT_FLAG_ROT_ALT) { *x = ly; *y = LCD_WIDTH - 1 - lx; }
  else                                { *x = LCD_HEIGHT - 1 - ly; *y = lx; }
}

static void dt_help_open(void) {
  if (!dt_help_text(U.view)) return;
  U.help_from = U.view; U.help_sel = U.sel;
  dt_go(V_HELP, 0);
}

static void dt_touch(int lx, int ly) {
  int x, y;
  dt_touch_to_screen(lx, ly, &x, &y);
  if (y < DT_STATUS_H) {
    if (x < DT_W / 2) { dt_help_open(); return; }
    if (U.view == V_RX_SCAN) { U.rx_maxhold ^= 1; U.rx_hold_valid = 0; U.dirty = true; return; }
    if (U.view == V_CHECK || U.view == V_TUNE || U.view == V_CHART || U.view == V_LMATCH || U.view == V_LC || U.view == V_RX_SIG)
      dt_set_hold(!U.hold_on);
    return;
  }
  if (y >= DT_KEYS_Y) {
    dt_build_model();                              // key layout for this view
    int k = dt_key_at(&M, x);
    if (k >= 0) dt_key(k);
    return;
  }
  int row_h = U.view == V_MENU || U.view == V_ADV ? DT_MENU_ROW_H : DT_LIST_ROW_H;
  if (dt_list_len() && y >= DT_STATUS_H) {
    dt_build_model();
    int i = dt_list_hit(&M, row_h, x, y);
    if (i >= 0 && i < dt_list_len()) { U.sel = (uint8_t)i; dt_select(); }
    return;
  }
  if (U.view == V_ABOUT) {                       // easter egg: 5 taps on the screen
    if (U.about_taps < 5 && ++U.about_taps == 5) U.dirty = true;
    return;
  }
  if (U.view == V_CHECK) {
    int h = dt_check_hit(x, y);
#ifndef DT_V2
    if (h == 5) { U.ai_src_view = V_CHECK; dt_go(V_AI, 0); dt_ai_analyze(); return; }
#endif
    if (h == 1) { dt_go(V_MENU, M_CHECK); return; }
    if (h == 4) { U.chart_adv = 0; dt_chart_open(DT_CHART_SWR); return; }
    if (h == 2) { dt_kp_open_target(); return; }
    if (h == 3) { dt_mode_cycle(1); U.dirty = true; return; }
    return;
  }
  if (U.view == V_TUNE) {
    int h = dt_tune_hit(x, y);
#ifndef DT_V2
    if (h == 5) { U.ai_src_view = V_TUNE; dt_go(V_AI, 0); dt_ai_analyze(); return; }
#endif
    if (h == 1) { dt_go(V_MENU, M_TUNE); return; }
    if (h == 2) { dt_kp_open(); return; }
    return;
  }
  if (U.view == V_CABLE && !U.cab_busy) {
    if (U.vf_edit) {
      int vk = dt_vf_key_at(x, y);
      if (vk >= 0) dt_vf_fire(vk);
      return;
    }
    if (U.cab_pick) {
      dt_build_model();
      int hit = dt_coax_hit(&M, x, y);
      if (hit >= 0) dt_coax_choose(hit);
      else if (hit < -1) dt_coax_close();
      return;
    }
    int h = dt_cable_hit(x, y);
#ifndef DT_V2
    if (h == 5) { U.ai_src_view = V_CABLE; dt_go(V_AI, 0); dt_ai_analyze(); return; }
#endif
    if (h == 2) { dt_coax_open(); return; }
    return;
  }
#ifndef DT_V2
  if ((U.view == V_CHART || U.view == V_LMATCH || U.view == V_LC) && dt_ai_pill_hit(x, y)) {
    U.ai_src_view = U.view;
    dt_go(V_AI, 0);
    dt_ai_analyze();
    return;
  }
#endif
  if (U.view == V_GEN) {
    int h = dt_gen_hit(x, y);
    if (h == 1) dt_kp_open_span(4);
    else if (h == 2) { U.gen_on ^= 1; dt_gen_apply(); }
    return;
  }
  if (U.view == V_RX_SCAN || U.view == V_RX_SIG) {
    dt_build_model();
    int h = dt_rx_hit(&M, x, y);
#ifndef DT_V2
    if (U.view == V_RX_SIG && h == 5) { U.ai_src_view = V_RX_SIG; dt_go(V_AI, 0); dt_ai_analyze(); return; }
#endif
    if (U.view == V_RX_SIG && h == 1) { dt_kp_open_span(5); return; }
    if (U.view == V_RX_SCAN && h >= 0 && h < M.n_items) {
      if (U.sel == (uint8_t)h) dt_select();
      else { U.sel = (uint8_t)h; U.dirty = true; }
    }
    return;
  }
  if (U.view == V_KEYPAD) { char c = dt_kp_key_at(x, y); if (c) dt_kp_press(c); }
  if (U.view == V_CHART) {                         // tap the chart: marker there
    dt_build_model();
    int i = dt_chart_hit(&M, x, y);
    if (i >= 0) { U.mk = (uint8_t)i; U.mk_set = 1; U.dirty = true; }
  }
}

// Jog held up or down: keep moving until it is let go. Starts after 0.4 s,
// then about 8 steps a second, speeding up the longer it is held. The screen
// updates every step; sweeps wait until the jog is released.
#define DT_HOLD_DELAY   MS2ST(400)
static void dt_jog_hold(int d) {
  if (U.view == V_CABLE && !U.cab_pick) return;    // each saved coax or custom VF step: no repeat. The list and keypad may scroll.
  systime_t t0 = chVTGetSystemTimeX(), last = t0;
  int n = 0;
  if (U.dirty) dt_render();
  while (get_buttons() & (BUTTON_UP | BUTTON_DOWN)) {
    chThdSleepMilliseconds(10);
    systime_t now = chVTGetSystemTimeX();
    if (now - t0 < DT_HOLD_DELAY) continue;
    if (now - last < (n < 8 ? MS2ST(120) : MS2ST(60))) continue;
    last = now;
    int steps = n < 24 ? 1 : n < 48 ? 3 : 8;      // faster after 2 s, faster still after 4 s
    for (int i = 0; i < steps; i++) dt_move(d);
    n++;
    if (U.dirty) dt_render();
  }
  last_button = get_buttons();                     // the release is not a new press
  last_button_down_ticks = chVTGetSystemTimeX();
}

static void dt_ui_input(void) {
  if (operation_requested & OP_LEVER) {
    uint16_t status = btn_check();
    if (status & EVT_BUTTON_SINGLE_CLICK) {
      if (btn_wait_release() == EVT_BUTTON_DOWN_LONG) dt_back();
      else if (U.view == V_CHECK) { dt_mode_cycle(1); U.dirty = true; }   // jog push: next MODE (hold or MENU: back)
      else if (U.view == V_CAL_STEP && (U.cal_warn == 4 || U.cal_warn == 5)) dt_cal_redo_open();
      else if (U.view == V_CAL_STEP && U.cal_warn) dt_cal_measure();
      else dt_select();
    }
    // The jog's UP/DOWN are for the landscape screen. Turned on its side with the
    // ports on top, rolling the wheel up sends DOWN, so swap them; the flipped
    // screen turns the H4 over and swaps them back. Settings > Jog reverses both.
    int d = (status & EVT_UP) ? 1 : (status & EVT_DOWN) ? -1 : 0;
#ifndef DT_V2
    if (DT_IS_LAND) d = -d;
#endif
    if (DT_CFG_FLAGS & DT_FLAG_ROT_ALT) d = -d;
    if (DT_CFG_FLAGS & DT_FLAG_JOG_REV) d = -d;
    if (d) { dt_move(d); dt_jog_hold(d); }
  }
  if (operation_requested & OP_TOUCH) {
    int status = touch_check();
    if (status == EVT_TOUCH_PRESSED) {
      int lx, ly;
      touch_position(&lx, &ly);
      dt_touch(lx, ly);
      dt_touch_wait_up_or_cmd();   // (not "until RELEASED": a routine run by the tap may have seen the release already)
    }
  }
  if (U.dirty && U.active) dt_render();
}
#endif // __DT_UI__
