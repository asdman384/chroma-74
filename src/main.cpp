#include <SPI.h>
#include <WiFi.h>
#include "time.h"
#include <Arduino.h>
#include <ArduinoJSON.h> // https://arduinojson.org/v7/how-to/use-arduinojson-with-httpclient/
#include <GxEPD2_3C.h>
#include <config.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include "ui.h"

static const uint8_t EPD_BUSY = D6; // to EPD BUSY
static const uint8_t EPD_RST = D5;  // to EPD RST
static const uint8_t EPD_DC = D4;   // to EPD DC
static const uint8_t EPD_CS = D3;   // to EPD CS
static const uint8_t EPD_SCK = D2;  // to EPD CLK
static const uint8_t EPD_MOSI = D1; // to EPD DIN (SDI)
// static const uint8_t EPD_MISO = D10; // not used

// The full 3-color OTP waveform of this panel takes approximately 40 s.
// The last part of the waveform makes the black areas gray.
// The firmware does not use red. Thus it removes the drive voltages at 20 s:
// the busy wait stops at the timeout ("Busy Timeout!" in the log is correct),
// then begin_sleep() sends power off (0x02) while the refresh is not complete.
// The controller continues the waveform to the end (BUSY LOW for approximately
// 20 s more), but without drive voltages. Result: sharp black text.
// Do not increase this value.
// The original firmware had the same behavior with the library default (20 s).
static const uint32_t EPD_REFRESH_STOP_US = 20000000UL;

class EPD_750c_Z08 : public GxEPD2_750c_Z08
{
public:
  EPD_750c_Z08(int16_t cs, int16_t dc, int16_t rst, int16_t busy)
      : GxEPD2_750c_Z08(cs, dc, rst, busy)
  {
    _busy_timeout = EPD_REFRESH_STOP_US;
  }
};

// Deep sleep time. begin_sleep() uses it.
static uint64_t deepSleepSeconds = TIME_TO_SLEEP;

// Put the MCU in light sleep while the display is busy.
// The busy wait takes approximately 20 s. During this time the MCU does no work.
// Light sleep uses approximately 0.2 mA. The busy loop uses approximately 20 mA.
// BUSY is LOW while the display is busy. A HIGH level wakes the MCU.
// The timer wakes the MCU if BUSY does not change. Then the library examines its timeout.
// Note: USB serial output can stop during light sleep.
static const uint64_t EPD_LIGHT_SLEEP_MAX_US = 2000000ULL;

void epd_busy_light_sleep(const void *)
{
  if (digitalRead(EPD_BUSY) == HIGH)
    return;
  Serial.flush();
  gpio_wakeup_enable((gpio_num_t)EPD_BUSY, GPIO_INTR_HIGH_LEVEL);
  esp_sleep_enable_gpio_wakeup();
  esp_sleep_enable_timer_wakeup(EPD_LIGHT_SLEEP_MAX_US);
  esp_light_sleep_start();
  gpio_wakeup_disable((gpio_num_t)EPD_BUSY);
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
}

GxEPD2_3C<EPD_750c_Z08, EPD_750c_Z08::HEIGHT> display(EPD_750c_Z08(EPD_CS, EPD_DC, EPD_RST, EPD_BUSY));

class ErrorHandler
{
public:
  static void handleHttpError(JsonDocument &doc, int responseCode, const char *service)
  {
    doc["error"] = String(service) + " HTTP Error code: " + String(responseCode);
  }

  static void handleJsonError(JsonDocument &doc, DeserializationError error, const char *service)
  {
    doc["error"] = String("Deserialize ") + service + " failed: " + error.f_str();
  }
};

// ################ VARIABLES ###########################################
int wifi_signal;
RTC_DATA_ATTR int bootCount = 0;
// Last access point. The fast connect uses it to skip the channel scan.
RTC_DATA_ATTR bool wifiApValid = false;
RTC_DATA_ATTR int32_t wifiApChannel = 0;
RTC_DATA_ATTR uint8_t wifiApBssid[6];
// #######################################################################
void init_display();
float get_battery_voltage();
void print_wakeup_reason();
tm *parse_iso_datetime(const char *iso_string);
void begin_sleep();
bool fetch_data(JsonDocument &doc, const char *service, const char *url, const char *payload,
                JsonDocument *filter = nullptr, int maxRetries = 3);
uint8_t start_wifi();
void stop_wifi()
{
  WiFi.disconnect();
  WiFi.mode(WIFI_OFF);
}

// Copy a JSON string into a fixed buffer. A missing value gives "".
static void copy_str(char *dst, size_t size, JsonVariantConst v)
{
  snprintf(dst, size, "%s", v.is<const char *>() ? v.as<const char *>() : "");
}

static void to_upper(char *s)
{
  for (; *s; ++s)
    *s = toupper((unsigned char)*s);
}

// Pollutant level from its concentration: 0 = Good, 1 = Fair, 2 = Moderate, 3 = Poor, 4 = Very Poor.
// The limits are in the units that the Air Quality API gives (ug/m3 for PM, ppb for gases).
static int8_t pollutant_level(const char *code, float value)
{
  struct Limits
  {
    const char *code;
    float l[4];
  };
  static const Limits table[] = {
      {"so2", {20, 80, 250, 350}},
      {"no2", {40, 70, 150, 200}},
      {"pm10", {20, 50, 100, 200}},
      {"pm25", {10, 25, 50, 75}},
      {"o3", {60, 100, 140, 180}},
      {"co", {4400, 9400, 12400, 15400}},
  };
  for (const Limits &t : table)
  {
    if (strcmp(code, t.code) != 0)
      continue;
    int8_t level = 0;
    while (level < 4 && value >= t.l[level])
      ++level;
    return level;
  }
  return -1;
}

static const char *short_units(const char *units)
{
  if (strcmp(units, "MICROGRAMS_PER_CUBIC_METER") == 0)
    return "ug/m3";
  if (strcmp(units, "PARTS_PER_BILLION") == 0)
    return "ppb";
  if (strcmp(units, "PARTS_PER_MILLION") == 0)
    return "ppm";
  if (strcmp(units, "MILLIGRAMS_PER_CUBIC_METER") == 0)
    return "mg/m3";
  return units;
}

// The hourly forecast URL comes from WEATHER_URL: the same key, location and units.
static String forecast_url()
{
  String url(WEATHER_URL);
  url.replace("currentConditions:lookup", "forecast/hours:lookup");
  url += "&hours=" + String(UI_MAX_HOURS) + "&pageSize=" + String(UI_MAX_HOURS);
  return url;
}

static void fill_weather(UiData &d, JsonDocument &w)
{
  copy_str(d.condition, sizeof(d.condition), w["weatherCondition"]["type"]);
  copy_str(d.description, sizeof(d.description), w["weatherCondition"]["description"]["text"]);
  d.isDaytime = w["isDaytime"] | true;
  d.temp = w["temperature"]["degrees"] | 0.0f;
  d.feels = w["feelsLikeTemperature"]["degrees"] | d.temp;
  d.dewPoint = w["dewPoint"]["degrees"] | 0.0f;

  JsonVariantConst h = w["currentConditionsHistory"];
  d.hasHistory = !h.isNull();
  d.tMax = h["maxTemperature"]["degrees"] | d.temp;
  d.tMin = h["minTemperature"]["degrees"] | d.temp;
  d.tChange = h["temperatureChange"]["degrees"] | 0.0f;
  d.qpf24h = h["qpf"]["quantity"] | 0.0f;

  d.humidity = w["relativeHumidity"] | 0;
  d.cloudCover = w["cloudCover"] | 0;
  d.pop = w["precipitation"]["probability"]["percent"] | 0;
  d.popSnow = strcmp(w["precipitation"]["probability"]["type"] | "", "SNOW") == 0;
  d.thunderProb = w["thunderstormProbability"] | 0;
  d.uv = w["uvIndex"] | 0;
  d.windKmh = w["wind"]["speed"]["value"] | 0.0f;
  d.gustKmh = w["wind"]["gust"]["value"] | d.windKmh;
  d.windDir = w["wind"]["direction"]["degrees"] | 0;
  d.pressure = w["airPressure"]["meanSeaLevelMillibars"] | 0.0f;
  d.visibilityKm = w["visibility"]["distance"] | 0.0f;
}

static void fill_forecast(UiData &d, JsonDocument &f)
{
  d.hourCount = 0;
  for (JsonVariantConst h : f["forecastHours"].as<JsonArrayConst>())
  {
    if (d.hourCount >= UI_MAX_HOURS)
      break;
    UiHour &u = d.hours[d.hourCount++];
    u.hour = h["displayDateTime"]["hours"] | 0;
    u.temp = h["temperature"]["degrees"] | 0.0f;
    u.pop = h["precipitation"]["probability"]["percent"] | 0;
    u.day = h["isDaytime"] | true;
  }
}

static void fill_aqi(UiData &d, JsonDocument &a)
{
  JsonVariantConst index = a["indexes"][0];
  d.aqi = index["aqi"] | 0;
  copy_str(d.aqiCategory, sizeof(d.aqiCategory), index["category"]);
  char *suffix = strstr(d.aqiCategory, " air quality");
  if (suffix)
    *suffix = 0;
  to_upper(d.aqiCategory);
  const char *dominant = index["dominantPollutant"] | "";

  // Show the pollutants in a fixed order. The API order can change.
  static const char *const order[] = {"pm25", "pm10", "no2", "o3", "so2", "co"};
  d.pollutantCount = 0;
  snprintf(d.dominant, sizeof(d.dominant), "%s", dominant);
  for (const char *code : order)
  {
    for (JsonVariantConst p : a["pollutants"].as<JsonArrayConst>())
    {
      if (strcmp(p["code"] | "", code) != 0)
        continue;
      UiPollutant &u = d.pollutants[d.pollutantCount++];
      copy_str(u.name, sizeof(u.name), p["displayName"]);
      float value = p["concentration"]["value"] | 0.0f;
      u.value = (int)lroundf(value);
      snprintf(u.units, sizeof(u.units), "%s", short_units(p["concentration"]["units"] | ""));
      u.level = pollutant_level(code, value);
      if (strcmp(code, dominant) == 0)
        snprintf(d.dominant, sizeof(d.dominant), "%s", u.name);
      break;
    }
  }
}

void configure_wakeup_timer(struct tm *local_time)
{
  // begin_sleep() sets the timer. The light sleep during the refresh uses its own timer.
  deepSleepSeconds = TIME_TO_SLEEP;

  if (local_time->tm_hour >= 0 && local_time->tm_hour < 4)
  {
    deepSleepSeconds = 28800; // Sleep for 8 hours
  }

  Serial.println("Setup ESP32 to sleep for every " + String(TIME_TO_SLEEP) + " Seconds");
}

void sync_clock_for_tls()
{
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  const time_t minimumValidTime = 1704067200;
  time_t now = time(nullptr);

  for (int attempt = 0; now < minimumValidTime && attempt < 40; ++attempt)
  {
    delay(250);
    now = time(nullptr);
  }

  if (now >= minimumValidTime)
    Serial.println("System time synchronized for TLS");
  else
    Serial.println("NTP time sync failed; TLS certificate validation may fail");
}

void setup()
{
  pinMode(A0, INPUT); // ADC
  Serial.begin(115200);
  delay(1000); // Take some time to open up the Serial Monitor
  Serial.println("Boot number: " + String(++bootCount));
  print_wakeup_reason();

  // The default deep sleep time is TIME_TO_SLEEP (see deepSleepSeconds).
  // The failure paths also use it. configure_wakeup_timer() can change it.

  init_display();
  Serial.println("init_display");

  if (start_wifi() != WL_CONNECTED)
  {
    stop_wifi();
    Serial.println("Failed to connect to WiFi.");
    ui_draw_offline(display, get_battery_voltage(), bootCount);
    display.display(true);
    return begin_sleep();
  }

  JsonDocument aqi_doc;      // https://developers.google.com/maps/documentation/air-quality/current-conditions
  JsonDocument weather_doc;  // https://developers.google.com/maps/documentation/weather/current-conditions
  JsonDocument forecast_doc; // https://developers.google.com/maps/documentation/weather/hourly-forecast
  sync_clock_for_tls();
  if (!(fetch_data(aqi_doc, "AQI", AQI_URL, AQI_REQUEST) && fetch_data(weather_doc, "Weather", WEATHER_URL, nullptr)))
  {
    stop_wifi();
    String error = String(aqi_doc["error"] | "") + "\n" + String(weather_doc["error"] | "");
    Serial.println(error);
    ui_draw_error(display, error.c_str(), get_battery_voltage(), bootCount);
    display.display(true);
    return begin_sleep();
  }

  // Hourly forecast. Keep only the fields that the chart uses: the full response is approximately 30 KB.
  // A failure is not fatal. Then the chart shows "FORECAST N/A". Use fewer attempts to save power.
  JsonDocument forecast_filter;
  JsonObject fh = forecast_filter["forecastHours"].add<JsonObject>();
  fh["displayDateTime"]["hours"] = true;
  fh["isDaytime"] = true;
  fh["temperature"]["degrees"] = true;
  fh["precipitation"]["probability"]["percent"] = true;
  bool forecastOk = fetch_data(forecast_doc, "Forecast", forecast_url().c_str(), nullptr, &forecast_filter, 2);

  Serial.println("start render");
  stop_wifi();

  static UiData ui; // static: the struct is approximately 600 bytes
  memset(&ui, 0, sizeof(ui));

  struct tm local_time = {};
  struct tm *parsed = parse_iso_datetime(weather_doc["currentTime"] | "");
  if (parsed)
    local_time = *parsed;
  configure_wakeup_timer(&local_time);

  strftime(ui.date, sizeof(ui.date), "%a %d %b", &local_time);
  to_upper(ui.date);
  strftime(ui.time, sizeof(ui.time), "%H:%M", &local_time);
  time_t next = mktime(&local_time) + (time_t)deepSleepSeconds;
  strftime(ui.nextUpdate, sizeof(ui.nextUpdate), "%H:%M", localtime(&next));
  Serial.printf("Local time: %s %s\n", ui.date, ui.time);

  ui.batteryV = get_battery_voltage();
  ui.rssi = wifi_signal;
  ui.bootCount = bootCount;
  fill_weather(ui, weather_doc);
  fill_aqi(ui, aqi_doc);
  if (forecastOk)
    fill_forecast(ui, forecast_doc);

  ui_draw_dashboard(display, ui);
  display.display(true);
  begin_sleep();
}

void loop()
{
}

// Send a request and parse the JSON response into doc. payload != nullptr: POST, else GET.
// filter: optional ArduinoJson filter. It decreases the memory for large responses.
bool fetch_data(JsonDocument &doc, const char *service, const char *url, const char *payload,
                JsonDocument *filter, int maxRetries)
{
  WiFiClientSecure secureClient;
  secureClient.setCACert(GOOGLE_ROOT_CA);

  HTTPClient http;
  http.useHTTP10(true);
  const char *method = payload ? "POST" : "GET";

  // The host is the part of the URL between "://" and the next "/".
  String host(url);
  int hostStart = host.indexOf("://");
  hostStart = hostStart < 0 ? 0 : hostStart + 3;
  int hostEnd = host.indexOf('/', hostStart);
  host = host.substring(hostStart, hostEnd < 0 ? host.length() : hostEnd);
  IPAddress resolvedIp;
  if (WiFi.hostByName(host.c_str(), resolvedIp) == 1)
    Serial.printf("[%s] DNS %s -> %s\n", service, host.c_str(), resolvedIp.toString().c_str());
  else
    Serial.printf("[%s] DNS lookup failed for %s\n", service, host.c_str());

  Serial.printf("[%s] Starting %s request\n", service, method);
  bool beginOk = http.begin(secureClient, url);
  Serial.printf("[%s] HTTP client begin: %s\n", service, beginOk ? "ok" : "failed");
  for (int i = 0; i < maxRetries; i++)
  {
    Serial.printf("[%s] Attempt %d/%d\n", service, i + 1, maxRetries);
    int responseCode = payload ? http.POST(payload) : http.GET();
    if (responseCode < 0)
    {
      Serial.printf("[%s] Request failed: %d (%s)\n", service, responseCode, http.errorToString(responseCode).c_str());
      char tlsError[128];
      int tlsErrorCode = secureClient.lastError(tlsError, sizeof(tlsError));
      Serial.printf("[%s] TLS/socket detail: %d (%s)\n", service, tlsErrorCode, tlsError);
    }
    else
    {
      Serial.printf("[%s] HTTP response: %d\n", service, responseCode);
    }

    if (responseCode == 200)
    {
      DeserializationError error = filter
                                       ? deserializeJson(doc, http.getStream(), DeserializationOption::Filter(*filter))
                                       : deserializeJson(doc, http.getStream());
      if (!error)
      {
        Serial.printf("[%s] JSON parsed successfully\n", service);
        http.end();
        return true;
      }
      Serial.printf("[%s] JSON parsing failed: ", service);
      Serial.println(error.f_str());
      ErrorHandler::handleJsonError(doc, error, service);
    }
    else
    {
      if (responseCode > 0)
      {
        Serial.printf("[%s] API error response: %s\n", service, http.getString().c_str());
      }
      ErrorHandler::handleHttpError(doc, responseCode, service);
    }
    if (i + 1 < maxRetries)
      delay(1000);
  }

  http.end();
  Serial.printf("[%s] Request failed after %d attempts\n", service, maxRetries);
  return false;
}

void begin_sleep()
{
  Serial.println("begin_sleep");
  display.powerOff();
  stop_wifi();

  esp_sleep_enable_timer_wakeup(deepSleepSeconds * uS_TO_S_FACTOR);
  Serial.println("Entering deep sleep...");
  esp_deep_sleep_start();
}

// Wait for the WiFi connection. Return the last status.
// stopIfNoSsid: stop when the access point is not found (fast connect only).
static uint8_t wait_for_wifi(unsigned long timeoutMs, bool stopIfNoSsid)
{
  unsigned long start = millis();
  uint8_t connectionStatus = WiFi.status();
  while (millis() - start < timeoutMs)
  {
    connectionStatus = WiFi.status();
    if (connectionStatus == WL_CONNECTED || connectionStatus == WL_CONNECT_FAILED ||
        (stopIfNoSsid && connectionStatus == WL_NO_SSID_AVAIL))
      break;
    delay(20);
  }
  return connectionStatus;
}

uint8_t start_wifi()
{
  Serial.print("\r\nConnecting to: ");
  Serial.println(String(WIFI_SSID_1));
  unsigned long start = millis();
  WiFi.persistent(false); // Do not write the credentials to flash on each boot
  WiFi.mode(WIFI_STA);    // switch off AP
#if defined(WIFI_STATIC_IP) && defined(WIFI_GATEWAY) && defined(WIFI_SUBNET) && defined(WIFI_DNS)
  // Static IP: no DHCP exchange
  if (!WiFi.config(IPAddress(WIFI_STATIC_IP), IPAddress(WIFI_GATEWAY), IPAddress(WIFI_SUBNET), IPAddress(WIFI_DNS)))
    Serial.println("Static IP configuration failed, use DHCP");
#endif

  uint8_t connectionStatus = WL_DISCONNECTED;
  if (wifiApValid)
  {
    // Fast connect: use the saved channel and BSSID. No channel scan.
    Serial.printf("Fast connect: channel %d\n", (int)wifiApChannel);
    WiFi.begin(WIFI_SSID_1, WIFI_PASSWORD_1, wifiApChannel, wifiApBssid, true);
    connectionStatus = wait_for_wifi(5000, true);
    if (connectionStatus != WL_CONNECTED)
    {
      // The access point or its channel changed. Clear the saved data and do a full scan.
      Serial.println("Fast connect failed, do a full scan");
      wifiApValid = false;
      WiFi.disconnect();
    }
  }
  if (connectionStatus != WL_CONNECTED)
  {
    WiFi.begin(WIFI_SSID_1, WIFI_PASSWORD_1);
    connectionStatus = wait_for_wifi(15000, false);
  }

  if (connectionStatus == WL_CONNECTED)
  {
    // Save the access point for the next wakeup
    wifiApChannel = WiFi.channel();
    memcpy(wifiApBssid, WiFi.BSSID(), sizeof(wifiApBssid));
    wifiApValid = true;
    wifi_signal = WiFi.RSSI(); // Get Wifi Signal strength now, because the WiFi will be turned off to save power!
    Serial.printf("WiFi connected in %lu ms at: %s\n", millis() - start, WiFi.localIP().toString().c_str());
    Serial.println("Gateway: " + WiFi.gatewayIP().toString());
    Serial.println("DNS server: " + WiFi.dnsIP().toString());
  }
  else
    Serial.println("WiFi connection *** FAILED ***");
  return connectionStatus;
}

void init_display()
{
  // Explicitly map SPI pins for Seeed XIAO ESP32C3 (or your chosen wiring)
  // If you wire SCK/MOSI to different pins, adjust EPD_SCK/EPD_MOSI above.
  SPI.end();
  SPI.begin(EPD_SCK, /*MISO=*/-1, EPD_MOSI, /*SS=*/EPD_CS);

  // Some big tri-color panels need a moment after power-on
  delay(100);

  display.init(115200);
  display.epd2.setBusyCallback(epd_busy_light_sleep);
  display.fillScreen(GxEPD_WHITE);
  display.setFullWindow();
  display.setRotation(3);
}

float get_battery_voltage()
{
  uint32_t sumMv = 0;
  const int samples = 16;
  for (int i = 0; i < samples; ++i)
  {
    sumMv += analogReadMilliVolts(A0); // ADC in mV
    delay(2);
  }
  float voltage = (2.0f * sumMv) / samples / 1000.0f; // account for 1/2 divider, convert mV->V
  Serial.println("Battery Voltage: " + String(voltage, 3) + " V");
  return voltage;
}

// Print the wakeup reason for ESP32
void print_wakeup_reason()
{
  esp_sleep_wakeup_cause_t wakeup_reason = esp_sleep_get_wakeup_cause();

  switch (wakeup_reason)
  {
  case ESP_SLEEP_WAKEUP_EXT0:
    Serial.println("Wakeup caused by external signal using RTC_IO");
    break;
  case ESP_SLEEP_WAKEUP_EXT1:
    Serial.println("Wakeup caused by external signal using RTC_CNTL");
    break;
  case ESP_SLEEP_WAKEUP_TIMER:
    Serial.println("Wakeup caused by timer");
    break;
  case ESP_SLEEP_WAKEUP_TOUCHPAD:
    Serial.println("Wakeup caused by touchpad");
    break;
  case ESP_SLEEP_WAKEUP_ULP:
    Serial.println("Wakeup caused by ULP program");
    break;
  default:
    Serial.printf("Wakeup was not caused by deep sleep: %d\n", wakeup_reason);
    break;
  }
}

// Helper function to parse ISO datetime string
tm *parse_iso_datetime(const char *iso_string)
{
  struct tm tm = {0};
  char *ret;

  // Parse ISO format: "2024-04-11T15:30:00Z"
  ret = strptime(iso_string, "%Y-%m-%dT%H:%M:%S", &tm);

  if (ret == NULL)
  {
    Serial.println("Failed to parse datetime");
    return NULL;
  }

  // Convert to time_t (UTC) and adjust for local timezone (UTC+1)
  time_t time = mktime(&tm) + (1 * 3600);
  return localtime(&time);
}
