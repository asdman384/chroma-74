#pragma once
// Screen layout for the 480x800 portrait e-paper display.
// The functions use only Adafruit_GFX. Thus a host program can render
// the same layout to an image (see tools/preview).
#include <Adafruit_GFX.h>
#include <stdint.h>

static const int UI_MAX_HOURS = 24;
static const int UI_MAX_POLLUTANTS = 6;

struct UiHour
{
  int8_t hour;  // local hour 0-23
  float temp;   // degrees C
  uint8_t pop;  // precipitation probability, percent
  bool day;     // daylight hour
};

struct UiPollutant
{
  char name[8];  // "PM2.5"
  char units[8]; // "ug/m3"
  int value;
  int8_t level; // 0 = Good ... 4 = Very Poor, -1 = unknown
};

struct UiData
{
  // Status
  char date[16];      // "SAT 05 DEC"
  char time[6];       // "22:21"
  char nextUpdate[6]; // "22:31"
  float batteryV;
  int rssi;
  int bootCount;

  // Current conditions
  char condition[32];   // API type, e.g. "LIGHT_SNOW"
  char description[40]; // API text, e.g. "Light snow"
  bool isDaytime;
  float temp;
  float feels;
  float dewPoint;
  bool hasHistory; // tMax, tMin, tChange, qpf24h are valid
  float tMax;
  float tMin;
  float tChange;
  float qpf24h; // mm
  int humidity;
  int cloudCover;
  int pop;
  bool popSnow;
  int thunderProb;
  int uv;
  float windKmh;
  float gustKmh;
  int windDir; // degrees, direction the wind comes from
  float pressure; // hPa
  float visibilityKm;

  // Hourly forecast
  UiHour hours[UI_MAX_HOURS];
  int hourCount; // 0 = forecast not available

  // Air quality (Universal AQI: 100 = excellent, 0 = poor)
  int aqi;
  char aqiCategory[24]; // "MODERATE"
  char dominant[8];     // "PM2.5"
  UiPollutant pollutants[UI_MAX_POLLUTANTS];
  int pollutantCount;
};

void ui_draw_dashboard(Adafruit_GFX &g, const UiData &d);
void ui_draw_offline(Adafruit_GFX &g, float batteryV, int bootCount);
void ui_draw_error(Adafruit_GFX &g, const char *text, float batteryV, int bootCount);
