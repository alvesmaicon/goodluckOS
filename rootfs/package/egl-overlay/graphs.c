// FN + D-pad up's graphs (toggle-hud.sh sends signal 34), drawn as Mesa's Gallium HUD drew them: a pane per item of
// OVERLAY_GRAPHS ("fps", "cpu"), OVERLAY_GRAPHS_STYLE graph or text, OVERLAY_GRAPHS_POSITION top-left, top-right,
// bottom-left or bottom-right, OVERLAY_GRAPHS_VISIBLE=true to start shown. They measure only while shown.
#define _GNU_SOURCE
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "overlay.h"

#define SIGNAL 34
#define PERIOD_MS 500
#define PANE_W 251
#define PANE_H 100
#define POINTS ((PANE_W + 2) / 2)
#define MAX_PANES 2

static const float kBackground[] = {0, 0, 0, 0.66f};
static const float kWhite[] = {1, 1, 1, 1};
static const float kGreen[] = {0, 1, 0, 1};

static struct pane {
   bool cpu;
   int64_t last_ms;
   unsigned frames;
   unsigned long long busy, total;
   double value;
   unsigned long long max_value, initial_max;
   unsigned last_line;
   float points[POINTS];   // a ring, as the HUD's vertices: x is the slot
   unsigned index, count;
} panes[MAX_PANES];
static unsigned num_panes;
static int setup = -1;   // -1 not read yet, 0 no graphs, 1 graphs
static bool text_style, right, bottom, shown_at_start, was_visible;
static volatile sig_atomic_t flips;

static void flip(int sig)
{
   (void)sig;
   flips++;
}

// hud_pane_set_max_value: a round maximum, with the number of lines that keeps the labels round
static void set_max(struct pane *p, unsigned long long value)
{
   unsigned long long exp10 = 1;
   double leftmost;
   int i;

   for (i = 0; exp10 <= ULLONG_MAX / 11 && exp10 * 9 < value; i++)
      exp10 *= 10;
   leftmost = (value + exp10 - 1) / exp10;
   if (leftmost == 9) {
      leftmost = 1;
      exp10 *= 10;
   }
   switch ((unsigned)leftmost) {
   case 1: p->last_line = 5; break;
   case 2: p->last_line = 8; break;
   case 3: case 4: p->last_line = leftmost * 2; break;
   default: p->last_line = leftmost; break;
   }
   for (i = 3; i <= 4; i++) {
      if (leftmost == i && value <= (i - 0.5) * exp10) {
         leftmost = i - 0.5;
         p->last_line = leftmost * 2;
      }
   }
   if (leftmost == 2) {
      for (i = 1; i <= 3; i++) {
         if (value <= (1 + i * 0.2) * exp10) {
            leftmost = 1 + i * 0.2;
            p->last_line = 5 + i;
            break;
         }
      }
   }
   p->max_value = leftmost * exp10;
   if (!p->max_value)
      p->max_value = 1;
}

static void add_value(struct pane *p, double value)
{
   p->value = value;
   if (p->index == POINTS) {
      p->points[0] = p->points[p->index - 1];
      p->index = 1;
   }
   p->points[p->index++] = value;
   if (p->count < POINTS)
      p->count++;
   if (value > p->max_value)
      set_max(p, (unsigned long long)value);
}

static bool cpu_stats(unsigned long long *busy, unsigned long long *total)
{
   unsigned long long v[10] = {0};
   FILE *f = fopen("/proc/stat", "r");
   int n;

   if (!f)
      return false;
   n = fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu", &v[0], &v[1], &v[2], &v[3], &v[4],
              &v[5], &v[6], &v[7], &v[8], &v[9]);
   fclose(f);
   if (n < 4)
      return false;
   // user + nice + system, of everything
   *busy = v[0] + v[1] + v[2];
   *total = *busy;
   for (int i = 3; i < n; i++)
      *total += v[i];
   return true;
}

static void read_env(void)
{
   const char *items = getenv("OVERLAY_GRAPHS"), *style = getenv("OVERLAY_GRAPHS_STYLE");
   const char *position = getenv("OVERLAY_GRAPHS_POSITION"), *visible = getenv("OVERLAY_GRAPHS_VISIBLE");
   char list[64], *save, *name;
   struct sigaction sa;

   setup = 0;
   if (!items || !*items)
      return;
   snprintf(list, sizeof(list), "%s", items);
   for (name = strtok_r(list, ",", &save); name && num_panes < MAX_PANES; name = strtok_r(NULL, ",", &save)) {
      if (strcmp(name, "fps") && strcmp(name, "cpu"))
         continue;
      panes[num_panes].cpu = !strcmp(name, "cpu");
      panes[num_panes].initial_max = panes[num_panes].cpu ? 100 : 10;
      num_panes++;
   }
   if (!num_panes)
      return;
   text_style = style && !strcmp(style, "text");
   right = position && strstr(position, "right");
   bottom = position && strstr(position, "bottom") && !text_style;
   shown_at_start = visible && !strcmp(visible, "true");
   memset(&sa, 0, sizeof(sa));
   sa.sa_handler = flip;
   sa.sa_flags = SA_RESTART;
   sigaction(SIGNAL, &sa, NULL);
   setup = 1;
}

bool graphs_update(int64_t now)
{
   bool visible;

   if (setup < 0)
      read_env();
   if (!setup)
      return false;
   visible = shown_at_start != (flips & 1);
   if (visible && !was_visible) {
      // shown again: from an empty graph
      for (unsigned i = 0; i < num_panes; i++) {
         struct pane *p = &panes[i];
         memset(p->points, 0, sizeof(p->points));
         p->index = p->count = p->frames = 0;
         p->last_ms = now;
         p->value = 0;
         set_max(p, p->initial_max);
         if (p->cpu)
            cpu_stats(&p->busy, &p->total);
      }
   }
   was_visible = visible;
   if (!visible)
      return false;
   for (unsigned i = 0; i < num_panes; i++) {
      struct pane *p = &panes[i];
      unsigned long long busy, total;

      p->frames++;
      if (now < p->last_ms + PERIOD_MS)
         continue;
      if (!p->cpu) {
         add_value(p, p->frames * 1000.0 / (now - p->last_ms));
      } else if (cpu_stats(&busy, &total)) {
         if (total > p->total)
            add_value(p, (busy - p->busy) * 100.0 / (total - p->total));
         p->busy = busy;
         p->total = total;
      }
      p->frames = 0;
      p->last_ms = now;
   }
   return true;
}

// number_to_human_readable and get_float_modifier: at least 4 digits with at most 3 decimals, without trailing zeros,
// in thousands past 1000
static void number(char *out, size_t size, double d)
{
   static const char *units[] = {"", " k", " M", " G"};
   unsigned unit = 0;
   const char *format;
   int n;

   while (d > 1000 && unit < 3) {
      d /= 1000;
      unit++;
   }

   if (d * 1000 != (int)(d * 1000))
      d = round(d * 1000) / 1000;
   if (d >= 1000 || d == (int)d)
      format = "%.0f";
   else if (d >= 100 || d * 10 == (int)(d * 10))
      format = "%.1f";
   else if (d >= 10 || d * 100 == (int)(d * 100))
      format = "%.2f";
   else
      format = "%.3f";
   n = snprintf(out, size, format, d);
   if (n > 0 && (size_t)n < size)
      snprintf(out + n, size - n, "%s", units[unit]);
}

// the HUD's strings: 8x14 glyphs over a dark box
static void text(unsigned x, unsigned y, const char *s)
{
   ov_rect(x, y, x + strlen(s) * GLYPH_W, y + GLYPH_H, kBackground);
   for (; *s; s++, x += GLYPH_W)
      if (*s != ' ')
         ov_glyph(x, y, x + GLYPH_W, y + GLYPH_H, (unsigned char)*s, kWhite);
}

static void pane_layout(struct pane *p, unsigned x1, unsigned y1)
{
   unsigned x2 = x1 + PANE_W, y2 = y1 + PANE_H;
   unsigned inner_x1 = x1 + 1, inner_y1 = y1 + 1, inner_y2 = y2 - 1, inner_h = inner_y2 - inner_y1;
   float yscale = -(float)inner_h / (float)p->max_value;
   char s[48], v[32];

   ov_rect(x1, y1, x2, y2, kBackground);
   // the numbers on the right-hand side
   for (unsigned i = 0; i <= p->last_line; i++) {
      number(s, sizeof(s), (double)(p->max_value * i / p->last_line));
      text(x2 + 2, inner_y1 + inner_h * (p->last_line - i) / p->last_line - GLYPH_H / 2, s);
   }
   // the name and value below, after a square of the graph's colour
   number(v, sizeof(v), p->value);
   snprintf(s, sizeof(s), "  %s: %s", p->cpu ? "cpu" : "fps", v);
   text(x1 + 2, y2 + 2, s);
   ov_rect(x1 + 3, y2 + 3, x1 + 14, y2 + 15, kGreen);
   // the border and the lines across
   ov_line(x1, y1, x2, y1, kWhite);
   ov_line(x2, y1, x2, y2, kWhite);
   ov_line(x1, y2, x2, y2, kWhite);
   ov_line(x1, y1, x1, y2, kWhite);
   for (unsigned i = 0; i <= p->last_line; i++) {
      float y = round(p->max_value * i / (double)p->last_line * yscale + inner_y2);
      ov_line(x1, y, x2, y, kWhite);
   }
   // the newest point at the right edge: the ring's first part after its second
   float x0 = inner_x1 + (POINTS - p->index - 1) * 2.0f - 1;
   for (unsigned i = 1; i < p->index; i++)
      ov_line(x0 + (i - 1) * 2, inner_y2 + p->points[i - 1] * yscale, x0 + i * 2, inner_y2 + p->points[i] * yscale, kGreen);
   if (p->count > p->index) {
      x0 = inner_x1 - p->index * 2.0f - 1;
      for (unsigned i = p->index + 1; i < p->count; i++)
         ov_line(x0 + (i - 1) * 2, inner_y2 + p->points[i - 1] * yscale, x0 + i * 2,
                 inner_y2 + p->points[i] * yscale, kGreen);
   }
}

void graphs_layout(unsigned width, unsigned height)
{
   char s[48], v[32];
   // on the right, below the status bar
   unsigned top = right && hud_bar_bottom() ? hud_bar_bottom() + 4 : 10;

   if (setup <= 0 || !was_visible)
      return;
   if (text_style) {
      // gallium_hud.sh put them at x 10 or 544 on a 640 wide screen
      unsigned x = right && width > 96 ? width - 96 : 10;
      for (unsigned i = 0; i < num_panes; i++) {
         number(v, sizeof(v), panes[i].value);
         snprintf(s, sizeof(s), "%s: %s", panes[i].cpu ? "cpu" : "fps", v);
         text(x, top + i * GLYPH_H, s);
      }
      return;
   }
   // and the panes at x 10 or 350, y 10 or as low as they fit; each one 142 pixels below the last
   unsigned x = right && width > 290 ? width - 290 : 10;
   unsigned y = top, span = PANE_H + GLYPH_H * 3;
   if (bottom && height > 10 + span * num_panes)
      y = height - span * num_panes + 4;
   for (unsigned i = 0; i < num_panes; i++)
      pane_layout(&panes[i], x, y + i * span);
}
