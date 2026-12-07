// Terminal / HUD style layout for the 480x800 portrait e-paper display.
// Only black and white are used. Dither patterns replace gray.
#include "ui.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>

#include "images.h"
#include "weather_icons.h" // 128x128, made by tools/icons/gen_icons.py
#include "fonts/UM_Temp.h"   // digits, '+', '-', '.' only
#include "fonts/UM_Feels.h"  // same glyphs, half size
#include "fonts/UM_Bold42.h" // 0x7F = degree sign
#include "fonts/UM_Bold26.h"
#include "fonts/UM_Reg21.h"
#include "fonts/UM_Reg16.h"

#define DEG "\x7F"

static const float UI_PI = 3.14159265f;
static const uint16_t INK = 0x0000;   // GxEPD_BLACK
static const uint16_t PAPER = 0xFFFF; // GxEPD_WHITE

static const GFXfont *const F_TEMP = &UM_Temp;
static const GFXfont *const F_FEELS = &UM_Feels;
static const GFXfont *const F_XL = &UM_Bold42;
static const GFXfont *const F_L = &UM_Bold26;
static const GFXfont *const F_M = &UM_Reg21;
static const GFXfont *const F_S = &UM_Reg16;

static const int W = 480;
static const int H = 800;

// Layout (y positions). The panels have a 2 px border.
static const int HEADER_H = 40;
static const int PX = 6, PW = W - 2 * PX; // panel x and width
static const int NOW_Y = 50, NOW_H = 266;
static const int MET_Y = 326, MET_H = 152;
static const int FC_Y = 488, FC_H = 172;
static const int AQ_Y = 670, AQ_H = 104;
static const int STATUS_Y = 780;

// ---------------------------------------------------------------- text

static int text_w(const GFXfont *f, const char *s)
{
  int w = 0;
  for (; *s; ++s)
  {
    uint8_t c = (uint8_t)*s;
    if (c < f->first || c > f->last)
      continue;
    w += f->glyph[c - f->first].xAdvance;
  }
  return w;
}

// Height of the digit '0' above the baseline.
static int cap_h(const GFXfont *f)
{
  return -f->glyph['0' - f->first].yOffset;
}

static int text(Adafruit_GFX &g, const GFXfont *f, int x, int y, const char *s, uint16_t c = INK)
{
  g.setFont(f);
  g.setTextColor(c);
  g.setCursor(x, y);
  g.print(s);
  return x + text_w(f, s);
}

static int text_r(Adafruit_GFX &g, const GFXfont *f, int xr, int y, const char *s, uint16_t c = INK)
{
  int x = xr - text_w(f, s);
  text(g, f, x, y, s, c);
  return x;
}

static void text_c(Adafruit_GFX &g, const GFXfont *f, int xc, int y, const char *s, uint16_t c = INK)
{
  text(g, f, xc - text_w(f, s) / 2, y, s, c);
}

static void upper(char *s)
{
  for (; *s; ++s)
    *s = toupper((unsigned char)*s);
}

// Cut the string so that it fits in maxW pixels. Add "~" when cut.
static void fit(const GFXfont *f, char *s, int maxW)
{
  if (text_w(f, s) <= maxW)
    return;
  size_t n = strlen(s);
  while (n > 1)
  {
    s[--n] = 0;
    s[n - 1] = '~';
    if (text_w(f, s) <= maxW)
      return;
  }
}

// "+5" / "-3" / "0". Optional degree sign.
static void fmt_int(char *buf, size_t sz, float v, bool deg)
{
  long r = lroundf(v);
  if (r == 0)
    snprintf(buf, sz, "0%s", deg ? DEG : "");
  else
    snprintf(buf, sz, "%+ld%s", r, deg ? DEG : "");
}

// "+5.3" / "-0.4" / "0.0". Optional degree sign.
static void fmt_1(char *buf, size_t sz, float v, bool deg)
{
  float r = roundf(v * 10.0f) / 10.0f;
  if (fabsf(r) < 0.05f)
    snprintf(buf, sz, "0.0%s", deg ? DEG : "");
  else
    snprintf(buf, sz, "%+.1f%s", r, deg ? DEG : "");
}

// ---------------------------------------------------------------- shapes

static bool dither_on(int x, int y, int pct)
{
  switch (pct)
  {
  case 12:
    return (x % 4 == 0) && (y % 2 == 0);
  case 25:
    return (x % 2 == 0) && (y % 2 == 0);
  case 50:
    return ((x + y) & 1) == 0;
  default:
    return !((x % 2 == 1) && (y % 2 == 1)); // 75
  }
}

static void fill_dither(Adafruit_GFX &g, int x, int y, int w, int h, int pct)
{
  for (int yy = y; yy < y + h; ++yy)
    for (int xx = x; xx < x + w; ++xx)
      if (dither_on(xx, yy, pct))
        g.drawPixel(xx, yy, INK);
}

static void hdots(Adafruit_GFX &g, int x0, int x1, int y, int step = 3)
{
  for (int x = x0; x <= x1; x += step)
    g.drawPixel(x, y, INK);
}

static void vdots(Adafruit_GFX &g, int x, int y0, int y1, int step = 3)
{
  for (int y = y0; y <= y1; y += step)
    g.drawPixel(x, y, INK);
}

static void hdash(Adafruit_GFX &g, int x0, int x1, int y)
{
  for (int x = x0; x <= x1; x += 7)
    g.drawFastHLine(x, y, x + 4 <= x1 ? 4 : x1 - x + 1, INK);
}

// Draw a 1-bit bitmap. A 0 bit is ink (same as GxEPD2 drawInvertedBitmap).
static void bitmap_inv(Adafruit_GFX &g, int x, int y, const uint8_t *bmp, int w, int h, int scale = 1)
{
  int bw = (w + 7) / 8;
  for (int j = 0; j < h; ++j)
    for (int i = 0; i < w; ++i)
    {
      uint8_t b = pgm_read_byte(&bmp[j * bw + i / 8]);
      if (!(b & (0x80 >> (i & 7))))
      {
        if (scale == 1)
          g.drawPixel(x + i, y + j, INK);
        else
          g.fillRect(x + i * scale, y + j * scale, scale, scale, INK);
      }
    }
}

// Panel with a 2 px border, small corner marks and an inverted title tag.
static void panel(Adafruit_GFX &g, int x, int y, int w, int h, const char *title, const char *tag = nullptr)
{
  g.drawRect(x, y, w, h, INK);
  g.drawRect(x + 1, y + 1, w - 2, h - 2, INK);
  // corner marks
  g.fillRect(x, y, 6, 6, INK);
  g.fillRect(x + w - 6, y, 6, 6, INK);
  g.fillRect(x, y + h - 6, 6, 6, INK);
  g.fillRect(x + w - 6, y + h - 6, 6, 6, INK);

  int tw = text_w(F_S, title) + 14;
  g.fillRect(x + 14, y - 6, tw, 16, INK);
  text(g, F_S, x + 21, y + 7, title, PAPER);

  if (tag)
  {
    int gw = text_w(F_S, tag) + 14;
    int gx = x + w - 14 - gw;
    g.fillRect(gx, y - 6, gw, 16, PAPER);
    g.drawRect(gx, y - 6, gw, 16, INK);
    text(g, F_S, gx + 7, y + 7, tag, INK);
  }
}

// Segmented gauge: filled segments are solid, empty segments are outlined.
static void gauge(Adafruit_GFX &g, int x, int y, int w, int h, float frac, int seg = 6, int gap = 2)
{
  if (frac < 0)
    frac = 0;
  if (frac > 1)
    frac = 1;
  int n = (w + gap) / (seg + gap);
  int on = (int)lroundf(frac * n);
  for (int i = 0; i < n; ++i)
  {
    int sx = x + i * (seg + gap);
    if (i < on)
      g.fillRect(sx, y, seg, h, INK);
    else
      g.drawFastHLine(sx, y + h - 1, seg, INK);
  }
}

static void thick_line(Adafruit_GFX &g, int x0, int y0, int x1, int y1)
{
  for (int d = -1; d <= 1; ++d)
  {
    g.drawLine(x0, y0 + d, x1, y1 + d, INK);
    g.drawLine(x0 + d, y0, x1 + d, y1, INK);
  }
}

// Ring for the large degree sign (the large font has no degree glyph).
static void ring(Adafruit_GFX &g, int cx, int cy, int r, int t)
{
  g.fillCircle(cx, cy, r, INK);
  g.fillCircle(cx, cy, r - t, PAPER);
}

static void battery_icon(Adafruit_GFX &g, int x, int y, float pct, uint16_t c)
{
  g.drawRect(x, y, 22, 11, c);
  g.fillRect(x + 22, y + 3, 2, 5, c);
  int fw = (int)lroundf(18 * pct / 100.0f);
  if (fw > 0)
    g.fillRect(x + 2, y + 2, fw, 7, c);
}

static float battery_pct(float v)
{
  float p = (v - 3.3f) / (4.2f - 3.3f) * 100.0f;
  return p < 0 ? 0 : (p > 100 ? 100 : p);
}

// ---------------------------------------------------------------- weather icon

static void draw_condition_icon(Adafruit_GFX &g, int x, int y, const char *c, bool day)
{
  auto is = [c](const char *s)
  { return strcmp(c, s) == 0; };
  auto has = [c](const char *s)
  { return strstr(c, s) != nullptr; };

  // Google Weather API condition types. The order is important: "THUNDER" before "RAIN",
  // "RAIN_AND_SNOW" before "SNOW" and "RAIN", "HEAVY" before the plain types.
  const uint8_t *icon = nullptr;
  if (is("CLEAR") || is("MOSTLY_CLEAR"))
    icon = day ? wx_clear : wx_clear_n;
  else if (is("PARTLY_CLOUDY"))
    icon = day ? wx_partly_cloudy : wx_partly_cloudy_n;
  else if (is("MOSTLY_CLOUDY"))
    icon = day ? wx_mostly_cloudy : wx_mostly_cloudy_n;
  else if (is("CLOUDY"))
    icon = wx_cloudy;
  else if (is("WINDY"))
    icon = wx_windy;
  else if (has("THUNDER"))
    icon = wx_thunder;
  else if (has("HAIL"))
    icon = wx_hail;
  else if (is("RAIN_AND_SNOW"))
    icon = wx_rain_snow;
  else if (has("SNOW"))
  {
    if (has("HEAVY") || has("STORM") || has("BLOWING"))
      icon = wx_heavy_snow;
    else if (has("LIGHT_SNOW") || has("CHANCE") || has("SCATTERED"))
      icon = wx_light_snow;
    else
      icon = wx_snow;
  }
  else if (is("LIGHT_RAIN_SHOWERS") || is("CHANCE_OF_SHOWERS") || is("SCATTERED_SHOWERS"))
    icon = day ? wx_showers : wx_showers_n;
  else if (is("LIGHT_RAIN") || is("LIGHT_TO_MODERATE_RAIN"))
    icon = wx_light_rain;
  else if (has("HEAVY") || is("WIND_AND_RAIN"))
    icon = wx_heavy_rain;
  else if (has("RAIN") || has("SHOWERS"))
    icon = wx_rain;

  if (icon)
    bitmap_inv(g, x, y, icon, 128, 128);
  else
  {
    // Unknown type: show a framed placeholder with the type name.
    g.drawRect(x + 4, y + 4, 120, 120, INK);
    fill_dither(g, x + 6, y + 6, 116, 116, 12);
    text_c(g, F_S, x + 64, y + 70, "?");
  }
}

// ---------------------------------------------------------------- sections

static void draw_header(Adafruit_GFX &g, const UiData &d)
{
  g.fillRect(0, 0, W, HEADER_H, INK);
  int x = text(g, F_L, 12, 28, d.date, PAPER);
  g.fillRect(x + 4, 12, 9, 17, PAPER); // terminal cursor
  text_r(g, F_XL, W - 10, 33, d.time, PAPER);
}

static void stat(Adafruit_GFX &g, int x, int w, int y, const char *label, const char *value)
{
  text(g, F_S, x, y, label);
  text_r(g, F_L, x + w, y, value);
}

// Split the text into a maximum of two lines that fit in maxW pixels.
// Cut the second line when necessary.
static void split2(const GFXfont *f, const char *s, int maxW, char *l1, char *l2, size_t sz)
{
  snprintf(l1, sz, "%s", s);
  l2[0] = 0;
  if (text_w(f, l1) <= maxW)
    return;
  // Find the last space where the first line fits.
  int cut = -1;
  for (int i = 0; l1[i]; ++i)
  {
    if (l1[i] != ' ')
      continue;
    l1[i] = 0;
    bool ok = text_w(f, l1) <= maxW;
    l1[i] = ' ';
    if (!ok)
      break;
    cut = i;
  }
  if (cut < 0)
  {
    fit(f, l1, maxW);
    return;
  }
  snprintf(l2, sz, "%s", l1 + cut + 1);
  l1[cut] = 0;
  fit(f, l2, maxW);
}

static void draw_now(Adafruit_GFX &g, const UiData &d)
{
  const int y0 = NOW_Y;
  panel(g, PX, y0, PW, NOW_H, "NOW", d.isDaytime ? "DAY" : "NIGHT");

  draw_condition_icon(g, 16, y0 + 18, d.condition, d.isDaytime);

  // Large temperature, right aligned, with a ring as degree sign.
  char buf[24];
  fmt_int(buf, sizeof(buf), d.temp, false);
  const int capTop = y0 + 30;    // top of the digits
  const int base = capTop + cap_h(F_TEMP);
  const int textRight = PX + PW - 44;
  text_r(g, F_TEMP, textRight, base, buf);
  ring(g, textRight + 22, capTop + 13, 13, 6);

  // "Feels like": half the size of the temperature, same right edge.
  const int fBase = y0 + 214;
  const int fTop = fBase - cap_h(F_FEELS);
  fmt_1(buf, sizeof(buf), d.feels, false);
  int fx = text_r(g, F_FEELS, textRight, fBase, buf);
  ring(g, textRight + 14, fTop + 7, 7, 3);
  text(g, F_S, fx + 4, fTop - 8, "FEELS LIKE");

  // Condition text: up to two lines, bottom line on the feels-like baseline.
  char desc[48], l1[48], l2[48];
  snprintf(desc, sizeof(desc), "%s", d.description[0] ? d.description : d.condition);
  upper(desc);
  for (char *p = desc; *p; ++p)
    if (*p == '_')
      *p = ' ';
  split2(F_L, desc, fx - 18 - 12, l1, l2, sizeof(l1));
  if (l2[0])
  {
    text(g, F_L, 18, fBase - 28, l1);
    text(g, F_L, 18, fBase, l2);
  }
  else
    text(g, F_L, 18, fBase, l1);

  hdots(g, PX + 10, PX + PW - 10, y0 + 228);

  // 24 h high/low and precipitation.
  const int cw = (PW - 24 - 24) / 2;
  const int cx[2] = {PX + 12, PX + 12 + cw + 24};
  const int r = y0 + 254;
  char v[24], a[12], b[12];
  if (d.hasHistory)
  {
    fmt_int(a, sizeof(a), d.tMax, true);
    fmt_int(b, sizeof(b), d.tMin, true);
    snprintf(v, sizeof(v), "%s/%s", a, b);
  }
  else
    snprintf(v, sizeof(v), "--");
  stat(g, cx[0], cw, r, "HI/LO 24H", v);

  if (d.hasHistory)
    snprintf(v, sizeof(v), "%.1f mm", d.qpf24h);
  else
    snprintf(v, sizeof(v), "--");
  stat(g, cx[1], cw, r, "PRECIP 24H", v);

  vdots(g, cx[1] - 12, r - 18, r + 4);
}

// One cell of the metrics grid: label, large value + unit, segmented gauge.
static void metric(Adafruit_GFX &g, int x, int y, int w, const char *label, const char *aux,
                   const char *value, const char *unit, float frac)
{
  text(g, F_S, x + 8, y + 16, label);
  if (aux)
    text_r(g, F_S, x + w - 8, y + 16, aux);
  int vx = text(g, F_XL, x + 8, y + 48, value);
  if (unit)
    text(g, F_S, vx + 3, y + 48, unit);
  gauge(g, x + 8, y + 56, w - 16, 7, frac);
}

static void compass(Adafruit_GFX &g, int cx, int cy, int r, int fromDeg)
{
  for (int a = 0; a < 360; a += 12)
  {
    float t = a * UI_PI / 180.0f;
    g.drawPixel(cx + (int)lroundf(r * sinf(t)), cy - (int)lroundf(r * cosf(t)), INK);
  }
  // The arrow points where the wind goes (from + 180).
  float t = (fromDeg + 180) * UI_PI / 180.0f;
  float sx = sinf(t), sy = -cosf(t);
  int tipX = cx + (int)lroundf((r - 2) * sx), tipY = cy + (int)lroundf((r - 2) * sy);
  int tailX = cx - (int)lroundf((r - 4) * sx), tailY = cy - (int)lroundf((r - 4) * sy);
  float px = -sy, py = sx; // perpendicular
  int bx = cx + (int)lroundf((r - 12) * sx), by = cy + (int)lroundf((r - 12) * sy);
  g.fillTriangle(tipX, tipY, bx + (int)lroundf(6 * px), by + (int)lroundf(6 * py),
                 bx - (int)lroundf(6 * px), by - (int)lroundf(6 * py), INK);
  thick_line(g, bx, by, tailX, tailY);
}

static const char *cardinal(int deg)
{
  static const char *const n[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  return n[((deg % 360) + 360 + 22) % 360 / 45];
}

static void draw_metrics(Adafruit_GFX &g, const UiData &d)
{
  const int y0 = MET_Y;
  panel(g, PX, y0, PW, MET_H, "SENSORS");

  // 2x2 grid.
  const int cw = 230;
  const int x[2] = {10, 10 + cw + 2};
  const int y[2] = {y0 + 10, y0 + 80};
  char v[16], aux[16];

  snprintf(v, sizeof(v), "%d", d.humidity);
  metric(g, x[0], y[0], cw, "HUMIDITY", nullptr, v, "%", d.humidity / 100.0f);

  snprintf(v, sizeof(v), "%d", d.cloudCover);
  metric(g, x[1], y[0], cw, "CLOUD COVER", nullptr, v, "%", d.cloudCover / 100.0f);

  snprintf(v, sizeof(v), "%d", d.pop);
  metric(g, x[0], y[1], cw, "PRECIPITATION", d.popSnow ? "SNOW" : "RAIN", v, "%", d.pop / 100.0f);

  // Wind: the compass is at the right side of the cell, the gust value is at its left.
  char label[16];
  snprintf(label, sizeof(label), "WIND FROM %s", cardinal(d.windDir));
  snprintf(v, sizeof(v), "%.0f", d.windKmh);
  metric(g, x[1], y[1], cw, label, nullptr, v, "km/h", d.windKmh / 50.0f);
  const int ccx = x[1] + cw - 30, ccy = y[1] + 34;
  compass(g, ccx, ccy, 17, d.windDir);
  snprintf(aux, sizeof(aux), "G%.0f", d.gustKmh);
  text_r(g, F_M, ccx - 24, y[1] + 48, aux);

  vdots(g, x[1] - 1, y0 + 12, y0 + MET_H - 12);
  hdots(g, PX + 10, PX + PW - 10, y0 + 76);
}

static void draw_forecast(Adafruit_GFX &g, const UiData &d)
{
  const int y0 = FC_Y;
  panel(g, PX, y0, PW, FC_H, "NEXT 24H", "TEMP / POP%");

  if (d.hourCount < 2)
  {
    text_c(g, F_M, W / 2, y0 + FC_H / 2 + 6, "FORECAST N/A");
    return;
  }

  const int n = d.hourCount;
  const int xl = 48, xr = PX + PW - 12;
  const float step = (float)(xr - xl) / n;
  const int tTop = y0 + 40, tBot = y0 + 90;   // temperature line range
  const int pTop = y0 + 106, pBot = y0 + 132; // precipitation bars
  const int hourBase = y0 + 150;

  float tmax = d.hours[0].temp, tmin = d.hours[0].temp;
  int imax = 0, imin = 0;
  for (int i = 1; i < n; ++i)
  {
    if (d.hours[i].temp > tmax)
      tmax = d.hours[i].temp, imax = i;
    if (d.hours[i].temp < tmin)
      tmin = d.hours[i].temp, imin = i;
  }
  float span = tmax - tmin;
  if (span < 2.0f)
  {
    float mid = (tmax + tmin) / 2;
    tmax = mid + 1, tmin = mid - 1, span = 2;
  }
  auto ty = [&](float t)
  { return tBot - (int)lroundf((t - tmin) / span * (tBot - tTop)); };
  auto cx = [&](int i)
  { return xl + (int)lroundf(step * i + step / 2); };

  // Night shading behind the chart.
  for (int i = 0; i < n; ++i)
  {
    if (!d.hours[i].day)
    {
      int x0 = xl + (int)lroundf(step * i), x1 = xl + (int)lroundf(step * (i + 1));
      fill_dither(g, x0, y0 + 20, x1 - x0, pBot - (y0 + 20), 12);
    }
  }

  // Grid and axis labels.
  char buf[16];
  hdots(g, xl, xr, ty(tmax));
  hdots(g, xl, xr, ty(tmin));
  fmt_int(buf, sizeof(buf), tmax, true);
  text_r(g, F_S, xl - 6, ty(tmax) + 5, buf);
  fmt_int(buf, sizeof(buf), tmin, true);
  text_r(g, F_S, xl - 6, ty(tmin) + 5, buf);
  if (tmin < 0 && tmax > 0)
  {
    int zy = ty(0);
    hdash(g, xl, xr, zy);
    if (abs(zy - ty(tmax)) > 14 && abs(zy - ty(tmin)) > 14)
      text_r(g, F_S, xl - 6, zy + 5, "0" DEG);
  }
  text_r(g, F_S, xl - 6, pBot - 6, "POP");

  // Precipitation probability bars (dithered, solid top edge).
  for (int i = 0; i < n; ++i)
  {
    int bh = (pBot - pTop) * d.hours[i].pop / 100;
    if (bh <= 0)
      continue;
    int bx = xl + (int)lroundf(step * i) + 2;
    int bw = (int)lroundf(step) - 4;
    g.fillRect(bx, pBot - bh, bw, bh, PAPER);
    fill_dither(g, bx, pBot - bh, bw, bh, 50);
    g.drawFastHLine(bx, pBot - bh, bw, INK);
    g.drawFastHLine(bx, pBot - bh + 1, bw, INK);
  }
  g.drawFastHLine(xl, pBot, xr - xl, INK);
  g.drawFastHLine(xl, pBot + 1, xr - xl, INK);

  // Temperature line.
  for (int i = 0; i + 1 < n; ++i)
    thick_line(g, cx(i), ty(d.hours[i].temp), cx(i + 1), ty(d.hours[i + 1].temp));
  for (int i = 0; i < n; ++i)
    g.fillCircle(cx(i), ty(d.hours[i].temp), 2, INK);

  // Hour ticks and labels.
  for (int i = 0; i < n; ++i)
  {
    g.drawFastVLine(cx(i), pBot + 2, 3, INK);
    if (d.hours[i].hour % 3 == 0)
    {
      snprintf(buf, sizeof(buf), "%02d", d.hours[i].hour);
      g.drawFastVLine(cx(i), pBot + 2, 6, INK);
      text_c(g, F_S, cx(i), hourBase, buf);
    }
  }

  // Min and max markers with value labels.
  auto marker = [&](int i, bool above)
  {
    int mx = cx(i), my = ty(d.hours[i].temp);
    g.fillCircle(mx, my, 5, INK);
    g.fillCircle(mx, my, 2, PAPER);
    char t[12];
    fmt_1(t, sizeof(t), d.hours[i].temp, true);
    int tw = text_w(F_M, t);
    int lx = mx - tw / 2;
    if (lx < xl)
      lx = xl;
    if (lx + tw > xr)
      lx = xr - tw;
    int ly = above ? my - 10 : my + 22;
    g.fillRect(lx - 2, ly - 14, tw + 4, 17, PAPER);
    text(g, F_M, lx, ly, t);
  };
  marker(imax, true);
  if (imin != imax)
    marker(imin, false);
}

static const char *const LEVEL_NAMES[] = {"GOOD", "FAIR", "MOD", "POOR", "V.POOR"};

static void draw_aqi(Adafruit_GFX &g, const UiData &d)
{
  const int y0 = AQ_Y;
  panel(g, PX, y0, PW, AQ_H, "AIR QUALITY", "UAQI 100=BEST");

  char buf[24];
  snprintf(buf, sizeof(buf), "%d", d.aqi);
  int x = text(g, F_XL, 18, y0 + 44, buf);
  text(g, F_S, x + 4, y0 + 44, "/100");
  text(g, F_M, 18, y0 + 66, d.aqiCategory);
  gauge(g, 18, y0 + 75, 140, 8, d.aqi / 100.0f, 5, 2);
  snprintf(buf, sizeof(buf), "DOM %s", d.dominant);
  text(g, F_S, 18, y0 + 97, buf);

  vdots(g, 170, y0 + 14, y0 + AQ_H - 10);

  const int colW = 97;
  for (int i = 0; i < d.pollutantCount && i < 6; ++i)
  {
    const UiPollutant &p = d.pollutants[i];
    int cx = 180 + (i % 3) * colW;
    int ry = y0 + 14 + (i / 3) * 44;
    text(g, F_S, cx, ry + 12, p.name);
    // Five pips: the number of filled pips shows the level.
    for (int k = 0; k < 5; ++k)
    {
      int px = cx + colW - 12 - (5 - k) * 8;
      if (k <= p.level)
        g.fillRect(px, ry + 3, 6, 9, INK);
      else
        g.drawFastHLine(px, ry + 11, 6, INK);
    }
    snprintf(buf, sizeof(buf), "%d", p.value);
    int vx = text(g, F_L, cx, ry + 35, buf);
    text(g, F_S, vx + 3, ry + 35, p.units);
  }
}

static void draw_status(Adafruit_GFX &g, float batteryV, int rssi, int bootCount, const char *next)
{
  g.fillRect(0, STATUS_Y, W, H - STATUS_Y, INK);
  const int base = STATUS_Y + 15;
  float pct = battery_pct(batteryV);
  battery_icon(g, 8, STATUS_Y + 5, pct, PAPER);
  char buf[32];
  snprintf(buf, sizeof(buf), "%.2fV %.0f%%", batteryV, pct);
  int x = text(g, F_S, 38, base, buf, PAPER);
  if (rssi != 0)
  {
    snprintf(buf, sizeof(buf), "RSSI %d", rssi);
    x = text(g, F_S, x + 16, base, buf, PAPER);
  }
  snprintf(buf, sizeof(buf), "BOOT #%d", bootCount);
  text(g, F_S, x + 16, base, buf, PAPER);
  if (next && next[0])
  {
    snprintf(buf, sizeof(buf), "NEXT %s", next);
    text_r(g, F_S, W - 8, base, buf, PAPER);
  }
}

// ---------------------------------------------------------------- public

void ui_draw_dashboard(Adafruit_GFX &g, const UiData &d)
{
  g.setTextWrap(false);
  g.fillScreen(PAPER);
  draw_header(g, d);
  draw_now(g, d);
  draw_metrics(g, d);
  draw_forecast(g, d);
  draw_aqi(g, d);
  draw_status(g, d.batteryV, d.rssi, d.bootCount, d.nextUpdate);
}

// Write text with word wrap inside a box. Return the y of the next line.
static int wrap_text(Adafruit_GFX &g, const GFXfont *f, int x, int y, int w, int lineH, const char *s)
{
  char line[64];
  size_t n = 0;
  const char *p = s;
  while (*p)
  {
    // Next word (with leading spaces).
    const char *e = p;
    while (*e == ' ')
      ++e;
    while (*e && *e != ' ' && *e != '\n')
      ++e;
    char cand[64];
    size_t wl = (size_t)(e - p);
    if (n + wl >= sizeof(line))
      wl = sizeof(line) - 1 - n;
    memcpy(cand, line, n);
    memcpy(cand + n, p, wl);
    cand[n + wl] = 0;
    if (n > 0 && text_w(f, cand) > w)
    {
      line[n] = 0;
      text(g, f, x, y, line);
      y += lineH;
      while (*p == ' ')
        ++p;
      n = 0;
      continue;
    }
    memcpy(line, cand, n + wl + 1);
    n += wl;
    p = e;
    if (*p == '\n')
    {
      line[n] = 0;
      text(g, f, x, y, line);
      y += lineH;
      n = 0;
      ++p;
    }
  }
  if (n > 0)
  {
    line[n] = 0;
    text(g, f, x, y, line);
    y += lineH;
  }
  return y;
}

static void message_screen(Adafruit_GFX &g, const char *title, const char *tag, const uint8_t *icon,
                           const char *body, float batteryV, int bootCount)
{
  g.setTextWrap(false);
  g.fillScreen(PAPER);
  g.fillRect(0, 0, W, HEADER_H, INK);
  int x = text(g, F_L, 12, 28, title, PAPER);
  g.fillRect(x + 4, 12, 9, 17, PAPER);

  panel(g, PX, NOW_Y, PW, STATUS_Y - 10 - NOW_Y, tag);
  int y = NOW_Y + 40;
  if (icon)
  {
    bitmap_inv(g, (W - 122) / 2, y, icon, 122, 122);
    y += 150;
  }
  text(g, F_S, 18, y, "$ tail -n 20 /var/log/wx");
  y += 28;
  wrap_text(g, F_M, 18, y, PW - 24, 24, body);
  draw_status(g, batteryV, 0, bootCount, nullptr);
}

void ui_draw_offline(Adafruit_GFX &g, float batteryV, int bootCount)
{
  message_screen(g, "NO SIGNAL", "WIFI", offline,
                 "WiFi connection failed.\nNext attempt in 10 min.", batteryV, bootCount);
}

void ui_draw_error(Adafruit_GFX &g, const char *text, float batteryV, int bootCount)
{
  message_screen(g, "ERROR", "FETCH", nullptr, text, batteryV, bootCount);
}
