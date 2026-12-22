#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <Wire.h>
#include <LittleFS.h>
#include <WiFiConnector.h>
#include <GyverDBFile.h>
#include <SettingsESP.h>
#include <MQTT.h>
#include "SparkFunCCS811.h"
#include <BH1750FVI.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h> 
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <NTPClient.h>
#include <WiFiUdp.h>

#define PIN_R1 D3
#define PIN_R2 D4
#define PIR_PIN D5
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define CCS811_ADDR 0x5A
#define SEALEVEL_DEFAULT_HPA 1003.43f
#define SCHED_SLOTS 3
#define DAILY_TIMES 3
#define SENSOR_PERIOD_MS 6000UL
#define DISPLAY_PERIOD_MS 1000UL
#define MQTT_RETRY_MS 5000UL
#define NTP_PERIOD_MS 60000UL
#define TIME_UNUSED 86400UL
#define TZ_OFFSET_SEC (3 * 3600)
#define WIFI_RETRY_MS (2UL * 60UL * 1000UL)

class SensorSettings : public SettingsESP {
 public:
  using SettingsESP::SettingsESP;
  IPAddress getIP() override {
    if (WiFi.status() == WL_CONNECTED) return WiFi.localIP();
    return WiFi.softAPIP();
  }
};

GyverDBFile db(&LittleFS, "/sensor.db");
SensorSettings sett("Датчик в гараже", &db);

// Runs when custom.js is parsed: logo only while the header title is "Датчик в гараже",
// browser tab icon is the same as on 192.168.1.67 (embedded, no LittleFS file needed).
static const char KUZIA_JS[] PROGMEM = R"JS(
class KuziaLogo extends WidgetBase{
static boot=(function(){
let l=document.querySelector('link[rel="icon"]');
if(!l){l=document.createElement("link");l.rel="icon";document.head.appendChild(l);}
l.type="image/x-icon";
l.href="data:image/x-icon;base64,AAABAAEAEBAAAAEAIABoBAAAFgAAACgAAAAQAAAAIAAAAAEAIAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAB7iY8EfYySEgAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAADtETgJhhZdKdaOyrn6VpkIAAAAAg6CvfIuuvPZwnrHWa5epglVyeQYAAAAAAAAAAAAAAAAAAAAAAAAAAHSCjgZplKqmfK3F/5Obqf+XlbPAISCFimdkrNRzbqj/aX6u/HSjuJBde4UIAAAAAAAAAAAAAAAAAAAAAAAAAABMV18Cc6GzVHKRqE4aF3v2ExKa/ykjpP8pIq3/SkG9/zs4h9xaU3QMAAAAAAAAAAIAAAAAAAAAAAAAAAAAAAAAd4KRci4xcb5KSJamLi+I7ignnf8kIZ7/LSmt/0A6tP8aGX7aODaSrh8chcxlb4mkAgEGAgAAAAAAAAAAAAAAAExSbxAdHG9mKSiU3kVEnf9GSKf/PD6h/zQxp/8zMar/MS6i/1xatepwa6+cS1ByPAAAAAAAAAAAAAAAAAAAAAAAAAAAidHWDGqyujRmeq7GiJi8/6G70f+myO3/hqTX/2Wgwv940NjKcM3PmH20tBwAAAAAAAAAAAAAAAAAAAAAksbKNlLN07JCzNv6nr3Y/7HL2P+1z93/k6GV/4S+y/8h0dv/HNLZ/zLO1/9txsuoeKWkCAAAAAAAAAAAa6utHFfO0+on09v/Gdbf/0ulov+r1+v/odz1/03P4P8S19//ENPb/xDS2v8Uztf/TMfO4Ie4uh4AAAAAAAAAAGK2tz4vzNXsDM3X/xLT3P8J1N3/EsfS/xDE0P8J097/Ddbg/w7S3f8N1t7/KdHa/2HBxph9n58EAAAAAAAAAABxwMAWMcbMvBDR3v8L1t3/DtHb/wzP2P8MydT/DNLd/AjU3v8L1t//INXf/0LL0rpiur4UAAAAAAAAAAAAAAAAj7i6DGDEyXw11d76C9Td/w7U3v8Q1d3/M9jf5lLW3U5O3OOYWt/ktmTb4XR9wMI2nbu+AgAAAAAAAAAAAAAAAAAAAAB9vsA2MMHKejfN1bg50NaeQcPKVHW5uy4AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAACZuLkGAAAAAJ2ysAQAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA//8AAP//AAD7jwAA4A8AAPgfAADgAwAA8AcAAPgHAADgAwAAwAMAAMADAADABwAA4J8AAPP/AAD//wAA//8AAA==";
const place=()=>{
if(document.getElementById("kuzia-logo"))return;
const title=document.querySelector(".header .nav span");
if(!title){setTimeout(place,50);return;}
const i=document.createElement("img");
i.id="kuzia-logo";
i.alt="";
const src=()=> (window.o&&o.makeUrl)?o.makeUrl("fetch",{path:"/kuzia.png"}):"/fetch?path=/kuzia.png";
i.src=src();
title.parentNode.insertBefore(i,title);
const sync=()=>{
if(!i.src||i.src.indexOf("kuzia")<0)i.src=src();
i.style.display=title.innerText==="Датчик в гараже"?"inline":"none";
};
sync();
new MutationObserver(sync).observe(title,{childList:true,characterData:true,subtree:true});
};
place();
})();
static css="#kuzia-logo{height:32px;width:auto;margin-right:8px;object-fit:contain;flex-shrink:0}";
}
)JS";
MQTTClient mqtt(128, 128);
WiFiClient mqttNet;
String mqttHost;
String ntpHost;
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
CCS811 ccs811(CCS811_ADDR);
BH1750FVI bh1750(BH1750_DEFAULT_I2CADDR, BH1750_CONTINUOUS_HIGH_RES_MODE,
                 BH1750_SENSITIVITY_DEFAULT, BH1750_ACCURACY_DEFAULT);
Adafruit_BME280 bme;
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", TZ_OFFSET_SEC, NTP_PERIOD_MS);

DB_KEYS(kk,
        ssid, pass, ip, route, mask, dns,
        mqtt_address, mqtt_port, mqtt_username, mqtt_password, sensor_name, ntp_address, mqtt_quiet_min,
        mqtt_d_t, mqtt_d_h, mqtt_d_l, mqtt_d_p, mqtt_d_co2, mqtt_d_tvoc, mqtt_d_alt,
        sealevel,
        termostat1, termostat2, termostat_min, termostat_max,
        light1, light2, light_on, light_time, light_on_motion,
        manual1, manual2, manval1, manval2,
        s0_en, s0_rel, s0_mode, s0_days, s0_dur, s0_t0, s0_t1, s0_t2,
        s1_en, s1_rel, s1_mode, s1_days, s1_dur, s1_t0, s1_t1, s1_t2,
        s2_en, s2_rel, s2_mode, s2_days, s2_dur, s2_t0, s2_t1, s2_t2);

static const size_t S_EN[] = {kk::s0_en, kk::s1_en, kk::s2_en};
static const size_t S_REL[] = {kk::s0_rel, kk::s1_rel, kk::s2_rel};
static const size_t S_MODE[] = {kk::s0_mode, kk::s1_mode, kk::s2_mode};
static const size_t S_DAYS[] = {kk::s0_days, kk::s1_days, kk::s2_days};
static const size_t S_DUR[] = {kk::s0_dur, kk::s1_dur, kk::s2_dur};
static const size_t S_T[SCHED_SLOTS][DAILY_TIMES] = {
    {kk::s0_t0, kk::s0_t1, kk::s0_t2},
    {kk::s1_t0, kk::s1_t1, kk::s1_t2},
    {kk::s2_t0, kk::s2_t1, kk::s2_t2}};
static const size_t DAY_HASH[SCHED_SLOTS][7] = {
    {"s0d0"_h, "s0d1"_h, "s0d2"_h, "s0d3"_h, "s0d4"_h, "s0d5"_h, "s0d6"_h},
    {"s1d0"_h, "s1d1"_h, "s1d2"_h, "s1d3"_h, "s1d4"_h, "s1d5"_h, "s1d6"_h},
    {"s2d0"_h, "s2d1"_h, "s2d2"_h, "s2d3"_h, "s2d4"_h, "s2d5"_h, "s2d6"_h}};

const uint8_t thermometerBitmap[] PROGMEM = {
    0b00000100, 0b0000, 0b00001110, 0b0000, 0b00001110, 0b0000, 0b00001110, 0b0000,
    0b00001110, 0b0000, 0b00001110, 0b0000, 0b00011111, 0b0000, 0b00011111, 0b0000,
    0b00001110, 0b0000, 0b00000100, 0b0000};
const uint8_t dropBitmap[] PROGMEM = {
    0b00000100, 0b0000, 0b00001110, 0b0000, 0b00011111, 0b0000, 0b00111111, 0b1000,
    0b01111111, 0b1100, 0b01111111, 0b1100, 0b01111111, 0b1100, 0b00111111, 0b1000,
    0b00011111, 0b0000, 0b00001110, 0b0000};

uint16_t CO2 = 0;
uint16_t tVOC = 0;
uint16_t lux = 0;
float temperature = 0;
float humidity = 0;
float pressure_pa = 0;
float pressure_hg = 0;
float altitude = 0;
volatile bool motionDetected = false;
char timeStrLastMotion[20] = "--";
bool r1 = false;
bool r2 = false;
bool displayOk = false;
bool bmeOk = false;
bool ccsOk = false;
bool lightOk = false;
bool heatOn = false;
bool coolOn = false;
uint32_t lightUntil = 0;
uint32_t timerSensor = 0;
uint32_t timerDisplay = 0;
uint32_t lastMqttAttempt = 0;
uint32_t lastNtp = 0;
char mqttClientId[24];
bool hwReady = false;
bool wifiStaOk = false;
uint32_t lastWifiRetry = 0;

struct MqttMetric {
  float lastVal = 0;
  uint32_t lastMs = 0;
  bool sent = false;
};

MqttMetric mqttT, mqttH, mqttL, mqttPpa, mqttPhg, mqttCo2, mqttTvoc, mqttAlt;

String value(size_t key) {
  return db[key].toString();
}

bool validIp(const String& text) {
  IPAddress ip;
  return ip.fromString(text);
}

int weekdayMon0(int tmWday) {
  return (tmWday == 0) ? 6 : (tmWday - 1);
}

bool coversWindow(uint8_t days, int wdayMon, int nowSec, uint32_t start, uint16_t durMin) {
  if (start >= TIME_UNUSED || durMin == 0) return false;
  uint32_t durSec = (uint32_t)durMin * 60UL;
  uint32_t end = start + durSec;
  if ((days & (1 << wdayMon)) && nowSec >= (int)start) {
    if (end <= TIME_UNUSED) return nowSec < (int)end;
    return true;
  }
  int yday = (wdayMon + 6) % 7;
  if ((days & (1 << yday)) && end > TIME_UNUSED && nowSec < (int)(end - TIME_UNUSED)) {
    return true;
  }
  return false;
}

bool slotWantsRelay(int slot, uint8_t relay, int wdayMon, int nowSec) {
  if (!(bool)db[S_EN[slot]]) return false;
  if ((uint8_t)db[S_REL[slot]] != relay) return false;
  uint8_t mode = (uint8_t)db[S_MODE[slot]];
  uint16_t dur = (uint16_t)db[S_DUR[slot]];
  uint8_t days = (mode == 0) ? (uint8_t)db[S_DAYS[slot]] : 0x7F;
  int n = (mode == 0) ? 1 : DAILY_TIMES;
  for (int i = 0; i < n; i++) {
    if (coversWindow(days, wdayMon, nowSec, (uint32_t)db[S_T[slot][i]], dur)) return true;
  }
  return false;
}

void applyStaticIp() {
  String ip = value(kk::ip);
  String gw = value(kk::route);
  String mask = value(kk::mask);
  String dns = value(kk::dns);
  if (ip.isEmpty()) return;
  if (!(validIp(ip) && validIp(gw) && validIp(mask) && validIp(dns))) {
    Serial.println("Static IP skipped: invalid address");
    return;
  }
  IPAddress myIp, myGw, myMask, myDns;
  myIp.fromString(ip);
  myGw.fromString(gw);
  myMask.fromString(mask);
  myDns.fromString(dns);
  WiFi.config(myIp, myGw, myMask, myDns);
}

bool mqttConnect() {
  if (WiFi.status() != WL_CONNECTED) return false;
  mqttHost = value(kk::mqtt_address);
  if (mqttHost.isEmpty()) return false;
  mqtt.begin(mqttHost.c_str(), value(kk::mqtt_port).toInt(), mqttNet);
  mqtt.setKeepAlive(30);
  if (!mqtt.connect(mqttClientId, value(kk::mqtt_username).c_str(),
                    value(kk::mqtt_password).c_str())) {
    Serial.println("MQTT connection failed");
    return false;
  }
  Serial.println("MQTT connected");
  return true;
}

void mqttPublish(const char* suffix, const char* payload) {
  if (!mqtt.connected() && !mqttConnect()) return;
  char topic[80];
  snprintf(topic, sizeof(topic), "%s%s", value(kk::sensor_name).c_str(), suffix);
  mqtt.publish(topic, payload);
}

uint32_t mqttQuietMs() {
  int mins = (int)db[kk::mqtt_quiet_min];
  if (mins < 1) mins = 1;
  return (uint32_t)mins * 60000UL;
}

bool mqttDue(MqttMetric& m, float now, float thresh, bool force) {
  if (force || !m.sent) return true;
  if (fabsf(now - m.lastVal) >= thresh) return true;
  return (int32_t)(millis() - m.lastMs) >= (int32_t)mqttQuietMs();
}

void mqttSendMetric(MqttMetric& m, const char* suffix, float now, float thresh, bool force, const char* fmt) {
  if (!mqttDue(m, now, thresh, force)) return;
  char msg[24];
  snprintf(msg, sizeof(msg), fmt, now);
  mqttPublish(suffix, msg);
  m.lastVal = now;
  m.lastMs = millis();
  m.sent = true;
}

float mqttThresh(size_t key, float fallback) {
  float v = (float)db[key];
  return (v > 0.0f) ? v : fallback;
}

void sendMQTT(bool force = false) {
  if (WiFi.status() != WL_CONNECTED) return;
  float dPmm = mqttThresh(kk::mqtt_d_p, 1.0f);
  mqttSendMetric(mqttT, "t", temperature, mqttThresh(kk::mqtt_d_t, 0.8f), force, "%.2f");
  mqttSendMetric(mqttH, "h", humidity, mqttThresh(kk::mqtt_d_h, 3.0f), force, "%.2f");
  mqttSendMetric(mqttL, "l", (float)lux, mqttThresh(kk::mqtt_d_l, 10.0f), force, "%.0f");
  mqttSendMetric(mqttPhg, "p_hg", pressure_hg, dPmm, force, "%.2f");
  mqttSendMetric(mqttPpa, "p_pa", pressure_pa, dPmm * 1.333f, force, "%.2f");
  mqttSendMetric(mqttCo2, "co2", (float)CO2, mqttThresh(kk::mqtt_d_co2, 10.0f), force, "%.0f");
  mqttSendMetric(mqttTvoc, "tvoc", (float)tVOC, mqttThresh(kk::mqtt_d_tvoc, 20.0f), force, "%.0f");
  mqttSendMetric(mqttAlt, "a", altitude, mqttThresh(kk::mqtt_d_alt, 2.0f), force, "%.2f");
}

void mqttTick() {
  if (WiFi.status() != WL_CONNECTED) return;
  if (!mqtt.connected() && millis() - lastMqttAttempt > MQTT_RETRY_MS) {
    lastMqttAttempt = millis();
    mqttConnect();
  }
  if (mqtt.connected()) mqtt.loop();
}

void ntpTick() {
  if (WiFi.status() != WL_CONNECTED) return;
  if (millis() - lastNtp < NTP_PERIOD_MS && lastNtp != 0) return;
  lastNtp = millis();
  timeClient.update();
}

bool clockReady() {
  return WiFi.status() == WL_CONNECTED && timeClient.getEpochTime() > 1600000000;
}

void IRAM_ATTR detectMotion() {
  motionDetected = true;
 }

void handleMotion() {
  if (!motionDetected) return;
  motionDetected = false;
  if ((bool)db[kk::light_on_motion] && lux < (uint16_t)db[kk::light_on]) {
    lightUntil = millis() + (uint32_t)db[kk::light_time] * 1000UL;
  }
  if (clockReady()) {
    time_t raw = timeClient.getEpochTime();
    struct tm* ti = localtime(&raw);
    strftime(timeStrLastMotion, sizeof(timeStrLastMotion), "%d.%m.%y %H-%M-%S", ti);
  }
  mqttPublish("motion", "1");
  Serial.print("motion ");
  Serial.println(timeStrLastMotion);
}

void runThermostat() {
  float tmin = (float)db[kk::termostat_min];
  float tmax = (float)db[kk::termostat_max];
  if ((bool)db[kk::termostat1]) {
    if (temperature < tmin) heatOn = true;
    else if (temperature >= tmin) heatOn = false;
  } else {
    heatOn = false;
  }
  if ((bool)db[kk::termostat2]) {
    if (temperature > tmax) coolOn = true;
    else if (temperature <= tmax) coolOn = false;
  } else {
    coolOn = false;
  }
}

void runLight() {
  if (!(bool)db[kk::light_on_motion]) {
    lightUntil = 0;
    return;
  }
  if (lightUntil != 0 && (int32_t)(millis() - lightUntil) >= 0) lightUntil = 0;
}

void runAutomation() {
  runThermostat();
  runLight();

  bool auto1 = heatOn;
  bool auto2 = coolOn;
  if (lightUntil != 0) {
    if ((bool)db[kk::light1]) auto1 = true;
    if ((bool)db[kk::light2]) auto2 = true;
  }

  if (clockReady()) {
    time_t raw = timeClient.getEpochTime();
    struct tm* ti = localtime(&raw);
    int wday = weekdayMon0(ti->tm_wday);
    int nowSec = ti->tm_hour * 3600 + ti->tm_min * 60 + ti->tm_sec;
    for (int i = 0; i < SCHED_SLOTS; i++) {
      if (slotWantsRelay(i, 1, wday, nowSec)) auto1 = true;
      if (slotWantsRelay(i, 2, wday, nowSec)) auto2 = true;
    }
  }

  r1 = (bool)db[kk::manual1] ? (bool)db[kk::manval1] : auto1;
  r2 = (bool)db[kk::manual2] ? (bool)db[kk::manval2] : auto2;
  digitalWrite(PIN_R1, r1 ? LOW : HIGH);
  digitalWrite(PIN_R2, r2 ? LOW : HIGH);
}

void readSensors() {
  if (lightOk) {
    float lightLevel = bh1750.readLightLevel();
    if (lightLevel != BH1750_ERROR) lux = (uint16_t)lightLevel;
  }
  if (bmeOk) {
    temperature = bme.readTemperature();
    humidity = bme.readHumidity();
    float pa = bme.readPressure();
    pressure_pa = pa / 100.0f;
    pressure_hg = pa * 0.00750063755419211f;
    float p0 = (float)db[kk::sealevel];
    if (p0 < 800.0f || p0 > 1100.0f) p0 = SEALEVEL_DEFAULT_HPA;
    altitude = bme.readAltitude(p0);
  }
  if (ccsOk) {
    ccs811.setEnvironmentalData(humidity, temperature);
    if (ccs811.dataAvailable()) {
      ccs811.readAlgorithmResults();
      CO2 = ccs811.getCO2();
      tVOC = ccs811.getTVOC();
    }
  }
  sendMQTT();
}

void drawWiFiSignal(int x, int y, int strength) {
  display.drawRect(x, y, 12, 8, SSD1306_WHITE);
  if (strength > -80) display.fillRect(x + 1, y + 6, 2, 2, SSD1306_WHITE);
  if (strength > -70) display.fillRect(x + 4, y + 4, 2, 4, SSD1306_WHITE);
  if (strength > -60) display.fillRect(x + 7, y + 2, 2, 6, SSD1306_WHITE);
  if (strength > -50) display.fillRect(x + 10, y, 2, 8, SSD1306_WHITE);
}

void updateDisplay() {
  if (!displayOk) return;
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  char timeStr[17] = "--.--.-- --:--";
  if (clockReady()) {
    time_t raw = timeClient.getEpochTime();
    struct tm* ti = localtime(&raw);
    strftime(timeStr, sizeof(timeStr), "%d.%m.%y %H-%M", ti);
  }
  display.setCursor(0, 0);
  display.print(timeStr);
  drawWiFiSignal(SCREEN_WIDTH - 16, 0, WiFi.RSSI());

  display.drawBitmap(0, 16, thermometerBitmap, 10, 10, SSD1306_WHITE);
  display.setCursor(18, 16);
  display.print(temperature);
  display.print(" C");
  display.drawBitmap(64, 16, dropBitmap, 10, 10, SSD1306_WHITE);
  display.setCursor(82, 16);
  display.print(humidity);
  display.print(" %");

  display.setCursor(0, 26);
  display.print("Lux: ");
  display.print(lux);
  display.print(" lx");

  display.setCursor(0, 36);
  display.print("Pressure: ");
  display.print(pressure_hg);
  display.print(" mmHg");

  display.setCursor(0, 46);
  display.print("CO2: ");
  display.print(CO2);
  display.setCursor(64, 46);
  display.print("tVOC: ");
  display.print(tVOC);

  display.setCursor(0, 56);
  display.print(r1 ? "R1*" : "R1 ");
  display.print(r2 ? " R2*" : " R2 ");
  display.print(" ");
  display.print(timeStrLastMotion);
  display.display();
}

void buildDays(sets::Builder& b, int slot) {
  uint8_t days = (uint8_t)db[S_DAYS[slot]];
  static const char* names[] = {"Пн", "Вт", "Ср", "Чт", "Пт", "Сб", "Вс"};
  if (b.beginRow()) {
    for (int i = 0; i < 7; i++) {
      bool v = days & (1 << i);
      if (b.Switch(DAY_HASH[slot][i], names[i], &v)) {
        if (v) days |= (1 << i);
        else days &= ~(uint8_t)(1 << i);
        db[S_DAYS[slot]] = days;
      }
    }
    b.endRow();
  }
}

void buildScheduleSlot(sets::Builder& b, int slot, const char* title) {
  if (!b.beginMenu(title)) return;
  b.Switch(S_EN[slot], "включено");
  b.Select(S_REL[slot], "реле", "нет;реле 1;реле 2");
  b.Select(S_MODE[slot], "режим", "дни недели;несколько раз в день");
  b.Slider(S_DUR[slot], "длительность", 1, 720, 1, "мин");
  uint8_t mode = (uint8_t)db[S_MODE[slot]];
  if (mode == 0) {
    buildDays(b, slot);
    b.Time(S_T[slot][0], "время включения");
  } else {
    b.Time(S_T[slot][0], "время 1");
    b.Time(S_T[slot][1], "время 2");
    b.Time(S_T[slot][2], "время 3");
  }
  b.endMenu();
}

void build_set(sets::Builder& b) {
  if (b.beginGroup()) {
    b.Label("lbl_t"_h, "температура");
    b.Label("lbl_h"_h, "влажность");
    b.Label("lbl_l"_h, "освещенность");
    b.Label("lbl_CO2"_h, "CO2");
    b.Label("lbl_tVOC"_h, "tVOC");
    b.Label("lbl_p_p"_h, "давление Па");
    b.Label("lbl_p_m"_h, "давление мм рт.ст.");
    b.Label("lbl_a"_h, "высота");
    b.Label("lbl_lm"_h, "п движ");
    bool sw1 = r1;
    bool sw2 = r2;
    bool man1 = (bool)db[kk::manual1];
    bool man2 = (bool)db[kk::manual2];
    if (b.beginRow()) {
      if (b.Switch("rel1"_h, man1 ? "реле 1 (ручной)" : "реле 1", &sw1,
                   man1 ? sets::Colors::Orange : sets::Colors::Green)) {
        db[kk::manual1] = true;
        db[kk::manval1] = sw1;
        b.reload();
      }
      if (b.Switch("rel2"_h, man2 ? "реле 2 (ручной)" : "реле 2", &sw2,
                   man2 ? sets::Colors::Orange : sets::Colors::Green)) {
        db[kk::manual2] = true;
        db[kk::manval2] = sw2;
        b.reload();
      }
      b.endRow();
    }
    if (b.beginButtons()) {
      if (b.Button("авто 1", man1 ? sets::Colors::Aqua : sets::Colors::Gray)) {
        db[kk::manual1] = false;
        b.reload();
      }
      if (b.Button("авто 2", man2 ? sets::Colors::Aqua : sets::Colors::Gray)) {
        db[kk::manual2] = false;
        b.reload();
      }
      b.endButtons();
    }
    b.endGroup();
  }

  if (b.beginRow()) {
    if (b.beginMenu("настройки")) {
      if (b.beginMenu("WiFi")) {
        b.Input(kk::ssid, "ssid");
        b.Pass(kk::pass, "pass");
        b.endMenu();
      }
      if (b.beginMenu("сетевые")) {
        b.Input(kk::ip, "ip (пусто = DHCP)");
        b.Input(kk::route, "route");
        b.Input(kk::mask, "mask");
        b.Input(kk::dns, "dns");
        b.Label("net_hint"_h, "после смены сети — restart");
        b.endMenu();
      }
      if (b.beginMenu("высота")) {
        b.Number(kk::sealevel, "давление на ур. моря, гПа", nullptr, 800, 1100);
        b.endMenu();
      }
      if (b.beginMenu("MQTT")) {
        b.Input(kk::mqtt_address, "mqtt_address");
        b.Input(kk::mqtt_port, "mqtt_port");
        b.Input(kk::mqtt_username, "mqtt_username");
        b.Pass(kk::mqtt_password, "mqtt_password");
        b.Input(kk::sensor_name, "sensor_name");
        b.Input(kk::ntp_address, "ntp_address");
        b.Slider(kk::mqtt_quiet_min, "период при малых изменениях", 1, 60, 1, "мин");
        if (b.beginMenu("пороги MQTT")) {
          b.Slider(kk::mqtt_d_t, "температура", 0.1, 5, 0.1, "C");
          b.Slider(kk::mqtt_d_h, "влажность", 0.5, 15, 0.5, "%");
          b.Slider(kk::mqtt_d_l, "освещенность", 1, 100, 1, "Lx");
          b.Slider(kk::mqtt_d_p, "давление", 0.2, 10, 0.1, "мм");
          b.Slider(kk::mqtt_d_co2, "CO2", 5, 200, 5, "ppm");
          b.Slider(kk::mqtt_d_tvoc, "tVOC", 5, 200, 5, "");
          b.Slider(kk::mqtt_d_alt, "высота", 0.5, 20, 0.5, "м");
          b.endMenu();
        }
        if (b.Button("послать текущую инф.=>", sets::Colors::Aqua)) {
          sendMQTT(true);
        }
        b.endMenu();
      }
      if (b.beginButtons()) {
        if (b.Button("clear & restart", sets::Colors::Red)) {
          db.clear();
          db.update();
          ESP.restart();
        }
        if (b.Button("restart", sets::Colors::Green)) {
          ESP.restart();
        }
        b.endButtons();
      }
      if (b.beginMenu("настройка автоматики")) {
        if (b.beginMenu("термостат")) {
          b.Label("lbl_l1"_h, "ниже минимума — нагрев реле1");
          b.Label("lbl_l2"_h, "выше максимума — охлаждение реле2");
          b.Slider2(kk::termostat_min, kk::termostat_max, "температура", 10, 35, 1, "C");
          if (b.beginRow()) {
            b.Switch(kk::termostat1, "нагрев");
            b.Switch(kk::termostat2, "охлаждение");
            b.endRow();
          }
          b.endMenu();
        }
        if (b.beginMenu("освещение по движению")) {
          b.Slider(kk::light_on, "порог освещенности", 0, 200, 1, "Lx");
          b.Slider(kk::light_time, "длительность", 5, 120, 1, "сек");
          b.Switch(kk::light_on_motion, "включить");
          if (b.beginRow()) {
            b.Switch(kk::light1, "реле1");
            b.Switch(kk::light2, "реле2");
            b.endRow();
          }
          b.endMenu();
        }
        if (b.beginMenu("расписание")) {
          b.Label("sch_help"_h, "вкл реле на период. дни недели или до 3 раз в сутки");
          buildScheduleSlot(b, 0, "правило 1");
          buildScheduleSlot(b, 1, "правило 2");
          buildScheduleSlot(b, 2, "правило 3");
          b.endMenu();
        }
        b.endMenu();
      }
      b.endMenu();
    }
    b.endRow();
  }
}

void update_set(sets::Updater& upd) {
  char buf[28];
  snprintf(buf, sizeof(buf), "%u Lx", lux);
  upd.update("lbl_l"_h, buf);
  snprintf(buf, sizeof(buf), "%.1f C", temperature);
  upd.update("lbl_t"_h, buf);
  snprintf(buf, sizeof(buf), "%.1f %%", humidity);
  upd.update("lbl_h"_h, buf);
  snprintf(buf, sizeof(buf), "%u", CO2);
  upd.update("lbl_CO2"_h, buf);
  snprintf(buf, sizeof(buf), "%u", tVOC);
  upd.update("lbl_tVOC"_h, buf);
  snprintf(buf, sizeof(buf), "%.1f мм", pressure_hg);
  upd.update("lbl_p_m"_h, buf);
  snprintf(buf, sizeof(buf), "%.1f hPa", pressure_pa);
  upd.update("lbl_p_p"_h, buf);
  snprintf(buf, sizeof(buf), "%.1f m", altitude);
  upd.update("lbl_a"_h, buf);
  upd.update("lbl_lm"_h, timeStrLastMotion);
  upd.update("rel1"_h, r1);
  upd.update("rel2"_h, r2);
}

void initDb() {
  db.init(kk::ssid, "");
  db.init(kk::pass, "");
  db.init(kk::ip, "");
  db.init(kk::route, "");
  db.init(kk::mask, "");
  db.init(kk::dns, "");
  db.init(kk::mqtt_address, "");
  db.init(kk::mqtt_port, "1883");
  db.init(kk::mqtt_username, "");
  db.init(kk::mqtt_password, "");
  db.init(kk::sensor_name, "/Sensor/main_garage/");
  db.init(kk::ntp_address, "pool.ntp.org");
  db.init(kk::mqtt_quiet_min, 5);
  db.init(kk::mqtt_d_t, 0.8f);
  db.init(kk::mqtt_d_h, 3.0f);
  db.init(kk::mqtt_d_l, 10);
  db.init(kk::mqtt_d_p, 1.0f);
  db.init(kk::mqtt_d_co2, 10);
  db.init(kk::mqtt_d_tvoc, 20);
  db.init(kk::mqtt_d_alt, 2.0f);
  db.init(kk::sealevel, SEALEVEL_DEFAULT_HPA);
  db.init(kk::termostat1, false);
  db.init(kk::termostat2, false);
  db.init(kk::termostat_min, 18);
  db.init(kk::termostat_max, 30);
  db.init(kk::light1, false);
  db.init(kk::light2, false);
  db.init(kk::light_on, 10);
  db.init(kk::light_time, 30);
  db.init(kk::light_on_motion, false);
  db.init(kk::manual1, false);
  db.init(kk::manual2, false);
  db.init(kk::manval1, false);
  db.init(kk::manval2, false);

  const size_t en[] = {kk::s0_en, kk::s1_en, kk::s2_en};
  const size_t rel[] = {kk::s0_rel, kk::s1_rel, kk::s2_rel};
  const size_t mode[] = {kk::s0_mode, kk::s1_mode, kk::s2_mode};
  const size_t days[] = {kk::s0_days, kk::s1_days, kk::s2_days};
  const size_t dur[] = {kk::s0_dur, kk::s1_dur, kk::s2_dur};
  const size_t t0[] = {kk::s0_t0, kk::s1_t0, kk::s2_t0};
  const size_t t1[] = {kk::s0_t1, kk::s1_t1, kk::s2_t1};
  const size_t t2[] = {kk::s0_t2, kk::s1_t2, kk::s2_t2};
  for (int i = 0; i < SCHED_SLOTS; i++) {
    db.init(en[i], false);
    db.init(rel[i], (uint8_t)0);
    db.init(mode[i], (uint8_t)0);
    db.init(days[i], (uint8_t)0x1F);
    db.init(dur[i], 30);
    db.init(t0[i], (uint32_t)(8 * 3600));
    db.init(t1[i], (uint32_t)(12 * 3600));
    db.init(t2[i], (uint32_t)(18 * 3600));
  }
  db.update();
}

void printStoredSettings() {
  Serial.println("Stored settings:");
  Serial.println(String("  Wi-Fi SSID: ") + value(kk::ssid));
  Serial.println(String("  Wi-Fi password: ") +
                 (value(kk::pass).isEmpty() ? "empty" : "configured"));
  Serial.println(String("  Static IP: ") + (value(kk::ip).isEmpty() ? "DHCP" : value(kk::ip)));
  Serial.println(String("  MQTT host: ") + value(kk::mqtt_address));
  Serial.println(String("  MQTT root: ") + value(kk::sensor_name));
}

void initial_device() {
  if (hwReady) return;
  Serial.printf("Init sensors, heap=%u\n", ESP.getFreeHeap());
  pinMode(PIR_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIR_PIN), detectMotion, RISING);
 
  Wire.begin(D2, D1);
  Wire.setClock(100000);

  displayOk = display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  if (!displayOk) Serial.println(F("SSD1306 not found"));
  else {
    display.clearDisplay();
    display.display();
  }

  ccsOk = ccs811.begin();
  Serial.println(ccsOk ? "CCS811 ok" : "CCS811 error");
  bmeOk = bme.begin(0x76);
  Serial.println(bmeOk ? "BME280 ok" : "BME280 error");
  lightOk = bh1750.begin();
  if (lightOk) {
    bh1750.setCalibration(1.06);
    bh1750.setSensitivity(1.00);
    bh1750.setResolution(BH1750_CONTINUOUS_HIGH_RES_MODE);
    Serial.println("BH1750 ok");
  } else {
    Serial.println("BH1750 error");
  }
  hwReady = true;
  Serial.printf("Sensors ready, heap=%u\n", ESP.getFreeHeap());
}

void onWifiConnect();

void ensureAp() {
  WiFiMode_t mode = WiFi.getMode();
  if (mode == WIFI_AP || mode == WIFI_AP_STA) {
    if (WiFi.softAPIP()[0] != 0) return;
  }
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP("SensorAP");
  Serial.print("AP on ");
  Serial.println(WiFi.softAPIP());
}

void wifiWatch() {
  if (WiFiConnector.connecting()) return;

  String ssid = value(kk::ssid);
  if (ssid.isEmpty()) {
    ensureAp();
    return;
  }

  if (WiFi.status() == WL_CONNECTED) {
    if (WiFi.getMode() == WIFI_AP || WiFi.getMode() == WIFI_AP_STA) {
      WiFi.softAPdisconnect(true);
      WiFi.mode(WIFI_STA);
      Serial.println("AP off");
    }
    if (!wifiStaOk) onWifiConnect();
    return;
  }

  bool lostNow = wifiStaOk;
  wifiStaOk = false;
  ensureAp();
  if (!lostNow && lastWifiRetry != 0 && millis() - lastWifiRetry < WIFI_RETRY_MS) return;
  lastWifiRetry = millis();
  Serial.println("WiFi retry STA");
  applyStaticIp();
  WiFi.mode(WIFI_AP_STA);
  WiFi.begin(ssid.c_str(), value(kk::pass).c_str());
}

void onWifiConnect() {
  wifiStaOk = true;
  Serial.print("Connected. Local IP: ");
  Serial.println(WiFi.localIP());
  ntpHost = value(kk::ntp_address);
  if (ntpHost.length()) timeClient.setPoolServerName(ntpHost.c_str());
  timeClient.begin();
  timeClient.update();
  lastNtp = millis();
  mqttConnect();
  if (!hwReady && !sett.focused()) initial_device();
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\nWeather station starting");
  snprintf(mqttClientId, sizeof(mqttClientId), "sensor-%08X", ESP.getChipId());

  pinMode(PIN_R1, OUTPUT);
  pinMode(PIN_R2, OUTPUT);
  digitalWrite(PIN_R1, HIGH);
  digitalWrite(PIN_R2, HIGH);

  LittleFS.begin();
  db.begin();
  initDb();
  printStoredSettings();

  WiFi.persistent(false);
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
  applyStaticIp();
  WiFiConnector.setName("SensorAP");
  WiFiConnector.closeAP(true);
  WiFiConnector.connect(value(kk::ssid), value(kk::pass));
  WiFiConnector.onConnect(onWifiConnect);
  WiFiConnector.onError([]() {
      Serial.print("WiFi error. AP IP: ");
      Serial.println(WiFi.softAPIP());
  });

  sett.useAutoUpdates(false);
  sett.config.pingTout = 0;
  sett.config.updateTout = 2000;
  sett.setPacketSize(512);
  sett.setUpdatePeriod(2000);
  sett.setCustom(KUZIA_JS, sizeof(KUZIA_JS) - 1);
  sett.begin(false);
  sett.onBuild(build_set);
  sett.onUpdate(update_set);
  Serial.printf("Free heap: %u  AP: %s\n", ESP.getFreeHeap(), WiFi.softAPIP().toString().c_str());
}

void loop() {
  sett.tick();
  db.tick();
  WiFiConnector.tick();
  wifiWatch();
  mqttTick();
  ntpTick();

  if (!hwReady && !sett.focused() && millis() > 5000) {
    initial_device();
  }

  if (hwReady) {
    handleMotion();
    if (millis() - timerSensor >= SENSOR_PERIOD_MS) {
      timerSensor = millis();
      readSensors();
    }
  }
  runAutomation();
  if (hwReady && !sett.focused() && millis() - timerDisplay >= DISPLAY_PERIOD_MS) {
    timerDisplay = millis();
    updateDisplay();
  }
  yield();
}
