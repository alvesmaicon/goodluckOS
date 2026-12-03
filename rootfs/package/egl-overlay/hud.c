// The overlay's content, in the launcher's colors and icons: the feedback panel osd-notify.sh writes to /dev/shm/hud-osd
// (label, value, bar percent or -1), shown 1.5 s, and the status bar OVERLAY_STATUS lists (gallium_hud.sh): cputemp,
// pmictemp, clock (in OVERLAY_STATUS_CLOCK's strftime format), battery and audio (hud-status.sh's /dev/shm/hud-status)
#define _GNU_SOURCE
#include <dirent.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "overlay.h"

#define OSD_FILE "/dev/shm/hud-osd"
#define STATUS_FILE "/dev/shm/hud-status"
#define OSD_MS 1500
#define OSD_W 300
#define OSD_PAD 14
#define FILES_MS 100     // how often the two files are looked at
#define SENSORS_MS 5000

#define MIN2(a, b) ((a) < (b) ? (a) : (b))
#define MAX2(a, b) ((a) > (b) ? (a) : (b))
#define CLAMP(v, lo, hi) ((v) < (lo) ? (lo) : (v) > (hi) ? (hi) : (v))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

static float text_scale = 1, base_text_scale = 1.5;
// icons are drawn at the launcher's size, then scaled by icon_scale about their corner
static float icon_scale = 1;
static unsigned icon_x, icon_y;
static unsigned fb_width;
static int64_t files_ms;

static struct {
   bool started, visible;
   struct timespec mtime;
   int64_t until_ms;
   char label[64], value[64];
   int percent;
} osd;

static struct {
   int enabled;
   bool show_clock, show_battery, show_audio, show_cpu_temp, show_pmic_temp;
   float opacity, scale;
   unsigned bottom;
   char clock_format[32];
   struct timespec mtime;
   int64_t next_ms;
   char battery_dir[300], pmic_dir[340];
   int battery, volume, cpu_temp, pmic_temp;
   bool charging, full, muted, headphones;
} status = { .enabled = -1, .battery = -1, .volume = -1, .cpu_temp = -1, .pmic_temp = -1 };

static const float kWhite[] = {1, 1, 1, 1};
static const float kGrey[] = {170 / 255.0, 170 / 255.0, 170 / 255.0, 1};
static const float kYellow[] = {1, 205 / 255.0, 60 / 255.0, 1};
static const float kRed[] = {230 / 255.0, 60 / 255.0, 50 / 255.0, 1};
static const float kGreen[] = {80 / 255.0, 200 / 255.0, 90 / 255.0, 1};
static const float kTile[] = {40 / 255.0, 40 / 255.0, 44 / 255.0, 1};
static const float kTranslucent[] = {12 / 255.0, 12 / 255.0, 14 / 255.0, 0.5};

// rounded up, which keeps the battery's level off its outline
static unsigned icon_coord(unsigned origin, unsigned v)
{
   return origin + (int)ceilf(((int)v - (int)origin) * icon_scale - 0.01f);
}

static void quad(unsigned x1, unsigned y1, unsigned w, unsigned h, const float *color)
{
   unsigned x2 = icon_coord(icon_x, x1 + w), y2 = icon_coord(icon_y, y1 + h);

   x1 = icon_coord(icon_x, x1);
   y1 = icon_coord(icon_y, y1);
   // a line thinner than a pixel keeps one
   ov_rect(x1, y1, MAX2(x2, x1 + 1), MAX2(y2, y1 + 1), color);
}

static unsigned pill_inset(float r, unsigned row)
{
   float dy = row + 0.5f - r;

   return r - sqrtf(r * r - dy * dy) + 0.5f;
}

// round ends, as runs of rows of the same width; a pixel is in when its centre is
static void pill(unsigned x, unsigned y, unsigned w, unsigned h, const float *color)
{
   float r = MIN2(w, h) / 2.0f;

   for (unsigned i = 0, n; i < h; i += n) {
      unsigned inset = pill_inset(r, i);

      for (n = 1; i + n < h && pill_inset(r, i + n) == inset; n++)
         ;
      quad(x + inset, y + i, w - 2 * inset, n, color);
   }
}

static unsigned glyph_w(void) { return GLYPH_W * text_scale; }
static unsigned glyph_h(void) { return GLYPH_H * text_scale; }

static unsigned text_width(const char *s)
{
   return strlen(s) * glyph_w();
}

static void text(unsigned x, unsigned y, const float *color, const char *s)
{
   unsigned gw = glyph_w(), gh = glyph_h();

   for (; *s; s++, x += gw)
      if (*s != ' ')
         ov_glyph(x, y, x + gw, y + gh, (unsigned char)*s, color);
}

static bool read_line(const char *path, char *buf, size_t size)
{
   FILE *f = fopen(path, "r");
   bool ok;

   if (!f)
      return false;
   ok = fgets(buf, size, f) != NULL;
   fclose(f);
   if (ok)
      buf[strcspn(buf, "\n")] = 0;
   return ok;
}

static bool file_changed(const char *path, struct timespec *mtime)
{
   struct stat st;

   if (stat(path, &st) != 0 ||
       (st.st_mtim.tv_sec == mtime->tv_sec && st.st_mtim.tv_nsec == mtime->tv_nsec))
      return false;
   *mtime = st.st_mtim;
   return true;
}

static void osd_read(int64_t now)
{
   if (file_changed(OSD_FILE, &osd.mtime)) {
      char lines[3][64] = {{0}};
      FILE *f = fopen(OSD_FILE, "r");

      if (f) {
         for (int i = 0; i < 3 && fgets(lines[i], sizeof(lines[i]), f); i++)
            lines[i][strcspn(lines[i], "\n")] = 0;
         fclose(f);
         snprintf(osd.label, sizeof(osd.label), "%s", lines[0]);
         snprintf(osd.value, sizeof(osd.value), "%s", lines[1]);
         osd.percent = lines[2][0] ? atoi(lines[2]) : -1;
         // a notification older than the app isn't shown
         if (osd.started)
            osd.until_ms = now + OSD_MS;
      }
   }
   osd.started = true;
}

// the SoC's sensor (thermal_zone0) and the AXP's, an IIO device with no name file, in degrees C
static void temps_read(void)
{
   static bool searched;
   char buf[64], path[400];

   if (status.show_cpu_temp)
      status.cpu_temp = read_line("/sys/class/thermal/thermal_zone0/temp", buf, sizeof(buf)) ? atoi(buf) / 1000 : -1;
   if (!status.show_pmic_temp)
      return;

   if (!searched) {
      DIR *dir = opendir("/sys/bus/iio/devices");
      struct dirent *e;

      searched = true;
      while (dir && (e = readdir(dir))) {
         char real[PATH_MAX];
         snprintf(status.pmic_dir, sizeof(status.pmic_dir), "/sys/bus/iio/devices/%s", e->d_name);
         if (e->d_name[0] != '.' && realpath(status.pmic_dir, real) && strstr(real, "axp"))
            break;
         status.pmic_dir[0] = 0;
      }
      if (dir)
         closedir(dir);
   }
   if (!status.pmic_dir[0])
      return;

   double v[3];
   const char *files[] = {"in_temp_raw", "in_temp_offset", "in_temp_scale"};
   for (int i = 0; i < 3; i++) {
      snprintf(path, sizeof(path), "%s/%s", status.pmic_dir, files[i]);
      if (!read_line(path, buf, sizeof(buf))) {
         status.pmic_temp = -1;
         return;
      }
      v[i] = atof(buf);
   }
   status.pmic_temp = (v[0] + v[1]) * v[2] / 1000;
}

static void status_setup(void)
{
   const char *env = getenv("OVERLAY_STATUS");
   const char *opacity = getenv("OVERLAY_STATUS_OPACITY");
   const char *scale = getenv("OVERLAY_STATUS_SCALE");
   const char *clock = getenv("OVERLAY_STATUS_CLOCK");
   const char *text = getenv("OVERLAY_TEXT_SCALE");

   snprintf(status.clock_format, sizeof(status.clock_format), "%s", clock ? clock : "");
   status.show_clock = env && strstr(env, "clock") && status.clock_format[0];
   status.show_battery = env && strstr(env, "battery");
   status.show_audio = env && strstr(env, "audio");
   status.show_cpu_temp = env && strstr(env, "cputemp");
   status.show_pmic_temp = env && strstr(env, "pmictemp");
   status.enabled = status.show_clock || status.show_battery || status.show_audio ||
                    status.show_cpu_temp || status.show_pmic_temp;
   status.opacity = opacity ? atoi(opacity) / 100.0 : 0.5;
   // a percentage of the launcher's size
   status.scale = scale && *scale ? CLAMP(atoi(scale), 50, 200) / 100.0f : 1;
   if (text)
      base_text_scale = atof(text);
}

static void status_read(void)
{
   char buf[64];

   if (file_changed(STATUS_FILE, &status.mtime) && read_line(STATUS_FILE, buf, sizeof(buf))) {
      int muted = 0, headphones = 0;
      if (sscanf(buf, "%d %d %d", &status.volume, &muted, &headphones) == 3) {
         status.muted = muted;
         status.headphones = headphones;
      }
   }
}

static void sensors_read(void)
{
   char buf[64];

   temps_read();
   if (!status.battery_dir[0]) {
      DIR *dir = opendir("/sys/class/power_supply");
      struct dirent *e;

      while (dir && (e = readdir(dir))) {
         char path[300];
         snprintf(path, sizeof(path), "/sys/class/power_supply/%s/type", e->d_name);
         if (read_line(path, buf, sizeof(buf)) && !strcmp(buf, "Battery")) {
            snprintf(status.battery_dir, sizeof(status.battery_dir), "/sys/class/power_supply/%s", e->d_name);
            break;
         }
      }
      if (dir)
         closedir(dir);
      if (!status.battery_dir[0])
         return;
   }

   char path[320];
   snprintf(path, sizeof(path), "%s/capacity", status.battery_dir);
   status.battery = read_line(path, buf, sizeof(buf)) ? atoi(buf) : -1;
   snprintf(path, sizeof(path), "%s/status", status.battery_dir);
   if (read_line(path, buf, sizeof(buf))) {
      status.charging = !strcmp(buf, "Charging");
      status.full = !strcmp(buf, "Full");
   }
}

bool hud_update(int64_t now)
{
   if (status.enabled < 0)
      status_setup();
   if (now >= files_ms) {
      files_ms = now + FILES_MS;
      osd_read(now);
      if (status.enabled)
         status_read();
   }
   if (status.enabled && now >= status.next_ms) {
      status.next_ms = now + SENSORS_MS;
      sensors_read();
   }
   osd.visible = now < osd.until_ms;
   return osd.visible || status.enabled;
}

// the launcher's icons: speaker and headphones 16x16, battery 24x12; chip and bolt 16x16
static void speaker_icon(unsigned x, unsigned y, const float *c, bool muted)
{
   icon_x = x;
   icon_y = y;
   quad(x, y + 5, 4, 6, c);
   for (unsigned i = 0; i < 6; i++)
      quad(x + 4 + i, y + 5 - i, 1, 6 + 2 * i, c);
   if (muted) {
      for (unsigned i = 0; i < 8; i++) {
         quad(x + 11 + i * 5 / 7, y + 4 + i, 2, 1, c);
         quad(x + 11 + i * 5 / 7, y + 11 - i, 2, 1, c);
      }
   } else {
      quad(x + 12, y + 5, 1, 6, c);
      quad(x + 14, y + 3, 1, 10, c);
   }
}

static void headphones_icon(unsigned x, unsigned y, const float *c)
{
   icon_x = x;
   icon_y = y;
   quad(x + 4, y, 8, 2, c);
   quad(x + 2, y + 1, 2, 2, c);
   quad(x + 12, y + 1, 2, 2, c);
   quad(x, y + 3, 2, 7, c);
   quad(x + 14, y + 3, 2, 7, c);
   quad(x, y + 9, 4, 7, c);
   quad(x + 12, y + 9, 4, 7, c);
}

static void battery_icon(unsigned x, unsigned y, int percent, bool charging, bool full)
{
   const float *c = full || (charging && percent >= 100) ? kGreen :
                    charging ? kYellow : percent <= 10 ? kRed : kGrey;

   icon_x = x;
   icon_y = y;
   quad(x, y, 22, 1, kGrey);
   quad(x, y + 11, 22, 1, kGrey);
   quad(x, y, 1, 12, kGrey);
   quad(x + 21, y, 1, 12, kGrey);
   quad(x + 22, y + 3, 2, 6, kGrey);
   if (percent > 0) {
      unsigned w = 18 * (percent > 100 ? 100 : percent) / 100;
      quad(x + 2, y + 2, w < 3 ? 3 : w, 8, c);
   }
}

static void chip_icon(unsigned x, unsigned y, const float *c)
{
   icon_x = x;
   icon_y = y;
   quad(x + 3, y + 3, 10, 1, c);
   quad(x + 3, y + 12, 10, 1, c);
   quad(x + 3, y + 3, 1, 10, c);
   quad(x + 12, y + 3, 1, 10, c);
   quad(x + 6, y + 6, 4, 4, c);
   for (unsigned i = 5; i <= 11; i += 3) {
      quad(x + i, y + 1, 1, 2, c);
      quad(x + i, y + 13, 1, 2, c);
      quad(x + 1, y + i, 2, 1, c);
      quad(x + 13, y + i, 2, 1, c);
   }
}

static void bolt_icon(unsigned x, unsigned y, const float *c)
{
   static const unsigned char rows[][3] = {
      {9, 1, 3}, {8, 2, 3}, {7, 3, 3}, {6, 4, 3}, {5, 5, 3}, {4, 6, 8}, {4, 7, 8},
      {8, 8, 3}, {7, 9, 3}, {6, 10, 3}, {5, 11, 3}, {4, 12, 2}, {4, 13, 1},
   };

   icon_x = x;
   icon_y = y;
   for (unsigned i = 0; i < ARRAY_SIZE(rows); i++)
      quad(x + rows[i][0], y + rows[i][1], rows[i][2], 1, c);
}

// the feedback's colour: the launcher's accent, as rrggbb in OVERLAY_ACCENT; yellow by default
static const float *accent_color(void)
{
   static float c[] = {1, 205 / 255.0, 60 / 255.0, 1};
   static bool read;
   const char *env;
   unsigned rgb;

   if (!read) {
      read = true;
      env = getenv("OVERLAY_ACCENT");
      if (env && strlen(env) == 6 && sscanf(env, "%6x", &rgb) == 1) {
         c[0] = (rgb >> 16 & 0xff) / 255.0;
         c[1] = (rgb >> 8 & 0xff) / 255.0;
         c[2] = (rgb & 0xff) / 255.0;
      }
   }
   return c;
}

static void osd_layout(void)
{
   const float *accent = accent_color();
   unsigned th = glyph_h();
   unsigned h = 10 + th + 31;
   unsigned x = (fb_width > OSD_W ? fb_width - OSD_W : 0) / 2;
   unsigned y = status.enabled ? status.bottom + 8 : 24;   // below the status bar
   unsigned w = text_width(osd.value);

   quad(x, y, OSD_W, 2, kTile);
   quad(x, y + h - 2, OSD_W, 2, kTile);
   quad(x, y + 2, 2, h - 4, kTile);
   quad(x + OSD_W - 2, y + 2, 2, h - 4, kTile);
   quad(x + 2, y + 2, OSD_W - 4, h - 4, kTranslucent);
   text(x + OSD_PAD, y + 10, kWhite, osd.label);
   if (osd.percent >= 0) {
      unsigned tw = OSD_W - 2 * OSD_PAD;
      unsigned pct = osd.percent > 100 ? 100 : osd.percent;

      text(x + OSD_W - OSD_PAD - w, y + 10, accent, osd.value);
      quad(x + OSD_PAD, y + h - 20, tw, 8, kTile);
      if (pct)
         quad(x + OSD_PAD, y + h - 20, tw * pct / 100, 8, accent);
   } else {
      text(x + (OSD_W - w) / 2, y + h - 10 - th, accent, osd.value);
   }
}

// the A33's trip points: it slows down from 75 C, 90 C is "hot"
static const float *temp_color(int temp)
{
   return temp >= 90 ? kRed : temp >= 75 ? kYellow : kGrey;
}

// a size in the status bar: the launcher's, times the bar's scale
static unsigned bar_size(unsigned v)
{
   return v * status.scale + 0.5f;
}

static void status_layout(void)
{
   char bat[16], vol[16], clock[32] = "", cpu[16], pmic[16];
   unsigned th = glyph_h(), icon = bar_size(16), gap = bar_size(14);
   unsigned bh = MAX2(th, icon) + bar_size(8);
   unsigned y = bar_size(6), x, items = 0;
   unsigned clock_w = 0, vol_w = 0, bat_w = 0, cpu_w = 0, pmic_w = 0, total = 2 * bar_size(12);
   bool audio = status.show_audio && status.volume >= 0;
   float bg[] = {12 / 255.0, 12 / 255.0, 14 / 255.0, status.opacity};

   status.bottom = y + bh;
   if (status.show_cpu_temp) {
      snprintf(cpu, sizeof(cpu), status.cpu_temp >= 0 ? "%d\xb0" : "??", status.cpu_temp);
      cpu_w = text_width(cpu);
      total += bar_size(20) + cpu_w;
      items++;
   }
   if (status.show_pmic_temp) {
      snprintf(pmic, sizeof(pmic), status.pmic_temp >= 0 ? "%d\xb0" : "??", status.pmic_temp);
      pmic_w = text_width(pmic);
      total += bar_size(20) + pmic_w;
      items++;
   }
   if (status.show_clock) {
      time_t now = time(NULL);
      struct tm tm;
      localtime_r(&now, &tm);
      if (strftime(clock, sizeof(clock), status.clock_format, &tm)) {
         clock_w = text_width(clock);
         total += clock_w;
         items++;
      }
   }
   if (audio) {
      snprintf(vol, sizeof(vol), status.muted ? "mute" : "%d%%", status.volume);
      vol_w = text_width(vol);
      total += bar_size(22) + vol_w;
      items++;
   }
   if (status.show_battery) {
      snprintf(bat, sizeof(bat), status.battery >= 0 ? "%d%%" : "??", status.battery);
      bat_w = text_width(bat);
      total += bar_size(28) + bat_w;
      items++;
   }
   if (!items)
      return;
   total += gap * (items - 1);
   // too wide for the screen (a big scale and a long date): from its left edge
   x = fb_width > total + bar_size(8) ? fb_width - bar_size(8) - total : 0;

   if (status.opacity > 0)
      pill(x, y, total, bh, bg);
   x += bar_size(12);
   icon_scale = status.scale;
   if (cpu_w) {
      chip_icon(x, y + (bh - icon) / 2, temp_color(status.cpu_temp));
      x += bar_size(20);
      text(x, y + (bh - th) / 2, temp_color(status.cpu_temp), cpu);
      x += cpu_w + gap;
   }
   if (pmic_w) {
      bolt_icon(x, y + (bh - icon) / 2, temp_color(status.pmic_temp));
      x += bar_size(20);
      text(x, y + (bh - th) / 2, temp_color(status.pmic_temp), pmic);
      x += pmic_w + gap;
   }
   if (clock_w) {
      text(x, y + (bh - th) / 2, kGrey, clock);
      x += clock_w + gap;
   }
   if (audio) {
      if (status.headphones)
         headphones_icon(x, y + (bh - icon) / 2, kGrey);
      else
         speaker_icon(x, y + (bh - icon) / 2, kGrey, status.muted);
      x += bar_size(22);
      text(x, y + (bh - th) / 2, kGrey, vol);
      x += vol_w + gap;
   }
   if (status.show_battery) {
      battery_icon(x, y + (bh - bar_size(12)) / 2, status.battery, status.charging, status.full);
      x += bar_size(28);
      text(x, y + (bh - th) / 2, kGrey, bat);
   }
   icon_scale = 1;
}

unsigned hud_bar_bottom(void)
{
   float saved = text_scale;
   unsigned bottom;

   if (status.enabled <= 0)
      return 0;
   text_scale = base_text_scale * status.scale;
   bottom = bar_size(6) + MAX2(glyph_h(), bar_size(16)) + bar_size(8);
   text_scale = saved;
   return bottom;
}

void hud_layout(unsigned width)
{
   fb_width = width;
   if (status.enabled) {
      text_scale = base_text_scale * status.scale;
      status_layout();
   }
   text_scale = base_text_scale;
   if (osd.visible)
      osd_layout();
   text_scale = 1;
}
