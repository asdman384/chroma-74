// Host preview: render the screen layout (src/ui.cpp) to PGM images.
// Build and run with tools/preview/preview.sh.
#include <stdio.h>
#include <string.h>
#include "Adafruit_GFX.h"
#include "ui.h"

static void save(GFXcanvas1 &c, const char *path)
{
  FILE *f = fopen(path, "wb");
  fprintf(f, "P5\n%d %d\n255\n", c.width(), c.height());
  for (int y = 0; y < c.height(); ++y)
    for (int x = 0; x < c.width(); ++x)
      fputc(c.getPixel(x, y) ? 255 : 0, f);
  fclose(f);
  printf("wrote %s\n", path);
}

static void pollutant(UiData &d, const char *name, int value, const char *units, int level)
{
  UiPollutant &p = d.pollutants[d.pollutantCount++];
  snprintf(p.name, sizeof(p.name), "%s", name);
  snprintf(p.units, sizeof(p.units), "%s", units);
  p.value = value;
  p.level = level;
}

static UiData winter()
{
  UiData d = {};
  strcpy(d.date, "SAT 05 DEC");
  strcpy(d.time, "22:21");
  strcpy(d.nextUpdate, "22:31");
  d.batteryV = 4.14f;
  d.rssi = -61;
  d.bootCount = 142;
  strcpy(d.condition, "LIGHT_SNOW");
  strcpy(d.description, "Light snow");
  d.isDaytime = false;
  d.temp = -0.4f;
  d.feels = -3.6f;
  d.dewPoint = -1.2f;
  d.hasHistory = true;
  d.tMax = 2.1f;
  d.tMin = -3.0f;
  d.tChange = -1.5f;
  d.qpf24h = 1.8f;
  d.humidity = 99;
  d.cloudCover = 99;
  d.pop = 20;
  d.popSnow = true;
  d.thunderProb = 0;
  d.uv = 0;
  d.windKmh = 5;
  d.gustKmh = 12;
  d.windDir = 45;
  d.pressure = 1012;
  d.visibilityKm = 8;
  const float t[24] = {-0.4f, -0.8f, -1.2f, -1.5f, -2.0f, -2.4f, -2.8f, -3.0f, -2.9f, -2.5f, -1.4f, -0.2f,
                       0.8f, 1.6f, 2.1f, 1.9f, 1.2f, 0.4f, -0.1f, -0.5f, -0.9f, -1.1f, -1.3f, -1.6f};
  const uint8_t pop[24] = {20, 25, 35, 45, 60, 70, 55, 40, 30, 20, 10, 5, 0, 0, 0, 5, 10, 15, 25, 30, 30, 20, 15, 10};
  d.hourCount = 24;
  for (int i = 0; i < 24; ++i)
  {
    d.hours[i].hour = (22 + i) % 24;
    d.hours[i].temp = t[i];
    d.hours[i].pop = pop[i];
    d.hours[i].day = d.hours[i].hour >= 8 && d.hours[i].hour < 16;
  }
  d.aqi = 50;
  strcpy(d.aqiCategory, "MODERATE");
  strcpy(d.dominant, "PM2.5");
  pollutant(d, "PM2.5", 34, "ug/m3", 2);
  pollutant(d, "PM10", 46, "ug/m3", 1);
  pollutant(d, "NO2", 28, "ppb", 0);
  pollutant(d, "O3", 0, "ppb", 0);
  pollutant(d, "SO2", 9, "ppb", 0);
  pollutant(d, "CO", 618, "ppb", 0);
  return d;
}

static UiData summer()
{
  UiData d = winter();
  strcpy(d.date, "WED 15 JUL");
  strcpy(d.time, "14:05");
  strcpy(d.nextUpdate, "14:15");
  d.batteryV = 3.62f;
  strcpy(d.condition, "SCATTERED_THUNDERSTORMS");
  strcpy(d.description, "Scattered thunderstorms with heavy rain");
  d.isDaytime = true;
  d.temp = 31.6f;
  d.feels = 34.2f;
  d.dewPoint = 18.4f;
  d.tMax = 33;
  d.tMin = 19;
  d.tChange = 4.2f;
  d.qpf24h = 12.5f;
  d.humidity = 48;
  d.cloudCover = 62;
  d.pop = 70;
  d.popSnow = false;
  d.thunderProb = 40;
  d.uv = 8;
  d.windKmh = 23;
  d.gustKmh = 41;
  d.windDir = 250;
  d.pressure = 1004;
  d.visibilityKm = 16;
  for (int i = 0; i < 24; ++i)
  {
    d.hours[i].hour = (14 + i) % 24;
    float ph = (i + 14 - 15) / 24.0f * 2 * 3.14159f;
    d.hours[i].temp = 26 + 7 * cosf(ph);
    d.hours[i].pop = (i > 1 && i < 6) ? 80 - i * 5 : (i > 20 ? 30 : 5);
    d.hours[i].day = d.hours[i].hour >= 5 && d.hours[i].hour < 21;
  }
  d.aqi = 81;
  strcpy(d.aqiCategory, "EXCELLENT");
  strcpy(d.dominant, "O3");
  d.pollutantCount = 0;
  pollutant(d, "PM2.5", 6, "ug/m3", 0);
  pollutant(d, "PM10", 12, "ug/m3", 0);
  pollutant(d, "NO2", 9, "ppb", 0);
  pollutant(d, "O3", 112, "ppb", 2);
  pollutant(d, "SO2", 2, "ppb", 0);
  pollutant(d, "CO", 1240, "ppb", 0);
  return d;
}

int main(int argc, char **argv)
{
  const char *dir = argc > 1 ? argv[1] : ".";
  char path[512];
  GFXcanvas1 c(480, 800);

  UiData w = winter();
  ui_draw_dashboard(c, w);
  snprintf(path, sizeof(path), "%s/winter.pgm", dir);
  save(c, path);

  UiData s = summer();
  ui_draw_dashboard(c, s);
  snprintf(path, sizeof(path), "%s/summer.pgm", dir);
  save(c, path);

  UiData nf = winter();
  nf.hourCount = 0;
  nf.hasHistory = false;
  ui_draw_dashboard(c, nf);
  snprintf(path, sizeof(path), "%s/no_forecast.pgm", dir);
  save(c, path);

  ui_draw_offline(c, 3.71f, 143);
  snprintf(path, sizeof(path), "%s/offline.pgm", dir);
  save(c, path);

  ui_draw_error(c, "AQI HTTP Error code: -1\nWeather HTTP Error code: 403", 3.95f, 144);
  snprintf(path, sizeof(path), "%s/error.pgm", dir);
  save(c, path);
  return 0;
}
