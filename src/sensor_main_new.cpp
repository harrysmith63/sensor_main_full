#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <Wire.h>

//#include <WiFiConnector.h>
#include <MQTT.h>
MQTTClient client;

WiFiClient net;

#include <GyverDBFile.h>
#include <LittleFS.h>
// база данных для хранения настроек
// будет автоматически записываться в файл при изменениях
GyverDBFile db(&LittleFS, "db.bin");
#include <SettingsGyver.h>
// указывается заголовок меню, подключается база данных
SettingsGyver sett("Датчик", &db);
#include <EncButton.h>

#include "SparkFunCCS811.h"
#include <BH1750FVI.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h> 
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <NTPClient.h>
#include <WiFiUdp.h>
//#include <PubSubClient.h>  // Подключаем библиотеку PubSubClient для работы с MQTT

#define PIN_D3 D3  // GPIO0 (D3 на Wemos D1 Mini)
#define PIN_D4 D4  // GPIO2 (B4 на Wemos D1 Mini)

unsigned long period_time_t_sensor = (long)6 * 1000;
unsigned long timer_t_sensor;

// Адрес и размер дисплея
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET    -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// Конфигурация датчиков
#define CCS811_ADDR 0x5A
CCS811 CCS811_Sensor(CCS811_ADDR);

//BH1750FVI LightSensor(BH1750FVI::k_DevModeContLowRes);
/*
    BH1750FVI(address, resolution, sensitivity, accuracy)

    NOTE:
    - address:
      - BH1750_DEFAULT_I2CADDR, address pin LOW (by default)
      - BH1750_SECOND_I2CADDR, address pin HIGH

    - resolution:
      - BH1750_CONTINUOUS_HIGH_RES_MODE,   continuous measurement  with 1.00 lux resolution
      - BH1750_CONTINUOUS_HIGH_RES_MODE_2, continuous measurement  with 0.50 lux resolution
      - BH1750_CONTINUOUS_LOW_RES_MODE,    continuous measurement  with 0.50 lux resolution

      - BH1750_ONE_TIME_HIGH_RES_MODE,     one measurement & sleep with 1.00 lux resolution (by default)
      - BH1750_ONE_TIME_HIGH_RES_MODE_2,   one measurement & sleep with 0.50 lux resolution
      - BH1750_ONE_TIME_LOW_RES_MODE,      one measurement & sleep with 4.00 lux resolution

    - optical filter compensation by changing sensitivity 0.45..3.68 (by default 1.00, no optical filter in front of the sensor)

    - calibration by changing the accuracy 0.96..1.44:
      - typical accuracy values:
        - 1.00, fluorescent light
        - 1.06, white LED & artifical sun
        - 1.15, halogen light
        - 1.18, krypton light light
        - 1.20, incandescent light (by default)
*/
/**************************************************************************/

BH1750FVI myBH1750(BH1750_DEFAULT_I2CADDR, BH1750_ONE_TIME_HIGH_RES_MODE, BH1750_SENSITIVITY_DEFAULT, BH1750_ACCURACY_DEFAULT);
Adafruit_BME280 bme;

//#define SEALEVELPRESSURE_HPA (1013.25)  // Задаем высоту
#define SEALEVELPRESSURE_HPA (1039.81)  // Задаем высоту

// Конфигурация Wi-Fi
//const char* ssid = "HarrySmithHome";
//const char* password = "f78c0477";
bool mqtt_used  = true;
enum kk : size_t {
  ssid,
  pass,
  ip,
  route,
  mask,
  dns, 
  mqtt_address,
  mqtt_port,
  mqtt_username,
  mqtt_password,
  ntp_address,
  sensor_name,
  termostat1,
  termostat2,
  termostat_min,
  termostat_max,
  light1,
  light2,
  light_on,
  light_time,
  light_on_motion,
};

// Настройки NTP
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", 3 * 3600, 60000);

WiFiServer server(80);
String header;
// Пин для датчика движения
#define PIR_PIN D5

// MQTT настройки
const char* mqtt_server = "192.168.1.92";
WiFiClient espClient;
//PubSubClient client(espClient);

bool isValidIPAddress(const String &ip) {
  int parts[4];
  if (sscanf(ip.c_str(), "%d.%d.%d.%d", &parts[0], &parts[1], &parts[2], &parts[3]) == 4) {
    for (int i = 0; i < 4; i++) {
      if (parts[i] < 0 || parts[i] > 255) {
        return false;
      }
    }
    return true;
  }
  return false;
}

// Битмап для значка градусника 10x10 пикселей
const uint8_t thermometerBitmap[] PROGMEM = {
  0b00000100, 0b0000,
  0b00001110, 0b0000,
  0b00001110, 0b0000,
  0b00001110, 0b0000,
  0b00001110, 0b0000,
  0b00001110, 0b0000,
  0b00011111, 0b0000,
  0b00011111, 0b0000,
  0b00001110, 0b0000,
  0b00000100, 0b0000
};

// Битмап для значка капли воды 10x10 пикселей
const uint8_t dropBitmap[] PROGMEM = {
  0b00000100, 0b0000,
  0b00001110, 0b0000,
  0b00011111, 0b0000,
  0b00111111, 0b1000,
  0b01111111, 0b1100,
  0b01111111, 0b1100,
  0b01111111, 0b1100,
  0b00111111, 0b1000,
  0b00011111, 0b0000,
  0b00001110, 0b0000
};

// Переменные для хранения данных
uint16_t CO2 = 0;
uint16_t tVOC = 0;
uint16_t lux;
float temperature;
float humidity;
float pressure_pa;
float pressure_hg;
float altitude;
volatile bool motionDetected = false;
char timeStrLastMotion[20];
bool r1 = false;
bool r2 = false;

void termostat() {
  if (termostat1)
  {
    if (temperature < termostat_min)
    {
      Serial.println("Термостат 1 включен");
      r1 = true;
    }
    else if (temperature > termostat_max)
    {
      Serial.println("Термостат 2 включен");
      r2 = true;
    }
    else
    {
      Serial.println("Термостаты выключены");
      r1 = false;
      r2 = false;
    }
  }
  // Получаем текущее время
  timeClient.update();
  String currentTime = timeClient.getFormattedTime();
  Serial.println("Текущее время: " + currentTime);

  // Проверяем, было ли движение
  if (motionDetected) {
    Serial.println("Движение обнаружено!");
    motionDetected = false; // Сбрасываем флаг после обработки
    strcpy(timeStrLastMotion, currentTime.c_str());
    Serial.println("Время последнего движения: " + String(timeStrLastMotion));
  } else {
    Serial.println("Движение не обнаружено.");
  }
}

void reconnect()
{
  int attempts = 0;
  while (!client.connected())
  {
    Serial.print("Attempting MQTT connection...");
    if (client.connect("ESP8266Client"))
    {
      Serial.println("connected");
    }
    else
    {
      Serial.println(" try again in 5 seconds");
      delay(5000);
      attempts++;
      if (attempts > 5)
      { // Ограничение на количество попыток
        Serial.println("MQTT connection failed. Skipping...");
        break;
      }
    }
  }
}

void connect() {
  //Serial.print("checking wifi...");
  while (WiFi.status() != WL_CONNECTED) {
    //Serial.print(".");
    delay(500);
  }

  //Serial.print("\nconnecting...");
  String mqtt_username = String(db[kk::mqtt_username]);
  String mqtt_password = String(db[kk::mqtt_password]);
  while (!client.connect("ClientID", mqtt_username.c_str(), mqtt_password.c_str())) {
    Serial.print(".");
    delay(500);
  }

  //Serial.println("\nconnected!");
}

void IRAM_ATTR detectMotion() {
  Serial.println("Движение обнаружено!"); // Сообщение о срабатывании прерывания
  motionDetected = true;
 }

void sendMQTT() {
connect();
/*
  String a="";
  char value[20]; 
  a=String(db[kk::sensor_name])+"t";
  sprintf(value, "%.2f", temperature);
  if (mqtt_used) client.publish(a.c_str(), value);
*/
  /*
  snprintf(msg, 50, "Motion: %s", motionDetected ? "Detected" : "None");
  String sensorName = db[kk::sensor_name];
  String suffix = "motion";
  String address = sensorName + suffix;

  client.publish(address, msg);
  */

  char msg[50];
  String sensorName = db[kk::sensor_name];
  String suffix = "t";
  String addr=sensorName+suffix;
  snprintf(msg, sizeof(msg), "%.2f", temperature);
  client.publish(addr, msg);

  suffix = "h";
  addr=sensorName+suffix;
  snprintf(msg, 50, "%.2f", humidity);
  client.publish(addr, msg);

  suffix = "l";
  addr=sensorName+suffix;
  snprintf(msg, 50, "%d", lux);
  client.publish(addr, msg);

  suffix = "p_pa";
  addr=sensorName+suffix;
  snprintf(msg, 50, "%.2f", pressure_pa);
  client.publish(addr, msg);

  suffix = "p_hg";
  addr=sensorName+suffix;
  snprintf(msg, 50, "%.2f", pressure_hg);
  client.publish(addr, msg);

  suffix = "co2";
  addr=sensorName+suffix;
  snprintf(msg, 50, "%d", CO2);
  client.publish(addr, msg);
  
  suffix = "tvoc";
  addr=sensorName+suffix;
  snprintf(msg, 50, "%d", tVOC);
  client.publish(addr, msg);
}

void build_set(sets::Builder& b) {
  if (b.build.isAction()) {
    Serial.print("Set: 0x");
    Serial.print(b.build.id, HEX);
    Serial.print(" = ");
    Serial.println(b.build.value);
  }
  if(WiFi.status() == WL_CONNECTED){
  if (b.beginRow()) {
    b.Image("", "/kuzia.png");
    if (b.beginMenu("настройки")) {
        // тут тоже могут быть группы
        if (b.beginMenu("WiFi")) {
            b.Input(kk::ssid            , "ssid"            );
            b.Input(kk::pass            , "pass"            );
            b.endMenu();
        }
        if (b.beginMenu("сетевые")) {
            b.Input(kk::ip               , "ip"             );
            b.Input(kk::route            , "route"          );
            b.Input(kk::mask             , "mask"           );
            b.Input(kk::dns              , "dns"            );
            b.endMenu();
        }
        if (b.beginMenu("MQTT")) {
          b.Input(kk::mqtt_address     , "mqtt_address"   );
          b.Input(kk::mqtt_port        , "mqtt_port"      );
          b.Input(kk::mqtt_username    , "mqtt_username"  );
          b.Input(kk::mqtt_password    , "mqtt_password"  );
          b.Input(kk::sensor_name      , "sensor_name"    );
          if (b.Button("послать текущую инф.=>", sets::Colors::Aqua)) {
            Serial.println("Mqtt.sending...");
            sendMQTT();
          }
          b.endMenu();
        }
        if (b.beginButtons()) {
          if (b.Button("clear & restart", sets::Colors::Red)) {
              db.clear();
              db.update();
              ESP.restart();  // Перезагрузка устройства
          }
          if (b.Button("restart", sets::Colors::Green)) {
              Serial.println("bnt_open");
              ESP.restart();  // Перезагрузка устройства
          }
          b.endButtons();  // завершить кнопки
        }
        if (b.beginMenu("настройка автоматики")) {
          if (b.beginMenu("термостат")) {
            b.Label("lbl_l1"_h, "минимальная включения нагрева", "(реле1)", sets::Colors::Green);
            b.Label("lbl_l2"_h, "максимальная включения охлаждения", "(реле2)", sets::Colors::Green);
            b.Slider2(kk::termostat_min, kk::termostat_max, "температура", 10, 30, 1, "C");
            if (b.beginRow()) {
              b.Switch(kk::termostat1, "реле1(нагрев)");
              b.Switch(kk::termostat2, "реле2(охлаждение)") ;
              b.endRow();
            }
            b.endMenu();
          }
          if (b.beginMenu ("освещение по движению")) {
            b.Slider(kk::light_on, "включение при освещенности", 0, 200, 1, "Lx");
            b.Slider(kk::light_time, "длительност освещения", 5, 120, 1, "сек");
            b.Switch(kk::light_on_motion, "освещение по движению", &r1);
            if (b.beginRow()) {
              b.Switch(kk::light1, "реле1");
              b.Switch(kk::light2, "реле2");
              b.endRow();
            }
            b.endMenu();  // не забываем завершить меню
          }
          if (b.beginMenu("включение по времени")) {
            // тут тоже могут быть группы
            if (b.beginGroup("Group 3")) {
              b.Switch("sw1"_h, "switch 1");
              b.Switch("sw2"_h, "switch 2");
              b.Switch("sw3"_h, "switch 3");
              b.endGroup();
            }
            // и просто виджеты
            b.Label("lbl3"_h, "Another label", "Val", sets::Colors::Green);
            b.Label("lbl4"_h, "Привет", "Val", sets::Colors::Blue);
            b.endMenu();  // не забываем завершить меню
          }
          b.endMenu();  // не забываем завершить меню
        }
        b.endMenu();
    }
    b.endRow();
  }
    if(b.beginGroup("Данные")){
      b.Label("lbl_t"_h,    "температура"          , "temp"       );
      b.Label("lbl_h"_h,    "влажность"            , "humidity"   );
      b.Label("lbl_l"_h,    "освещенность"         , "light"      );
      b.Label("lbl_CO2"_h,  "качество воздуха_CO2" , "sens_air"   );
      b.Label("lbl_tVOC"_h, "качество воздуха_tVOC", "sens_air"   );
      b.Label("lbl_p_p"_h,  "давление Па"          , "pressure_p" );
      b.Label("lbl_p_m"_h,  "давление мм рт.ст."   , "pressure_m" );
      b.Label("lbl_a"_h,    "высота над ур моря"   , "altitude"   );
      b.Label("lbl_lm"_h,   "последнее движение"   , "last_motion");
      b.Switch("rel_1"_h,   "реле - 1"              , &r1        );
      b.Switch("rel_2"_h,   "реле - 2"              , &r2        );
      b.endGroup();
    }
  }
}

void update_set(sets::Updater& upd) {
  //upd.update("lbl_t"_h, "375");
  String luxStr = String(lux) + " Lx";
  String temperatureStr = String(temperature) + " Cº";
  String humidityStr = String(humidity) + " %";
  String CO2Str = String(CO2) + " CO2";
  String tVOCStr = String(tVOC) + " tVOC";
  String pressure_hgStr = String(pressure_hg) + " мм рт. ст.";
  String pressure_paStr = String(pressure_pa) + "  hPa";
  String altitudeStr = String(altitude) + "  m";
  
  upd.update("lbl_l"_h, luxStr);
  upd.update("lbl_t"_h, temperatureStr);
  upd.update("lbl_h"_h, humidityStr);
  upd.update("lbl_CO2"_h, CO2Str);
  upd.update("lbl_tVOC"_h, tVOCStr);
  upd.update("lbl_p_m"_h, pressure_hgStr);
  upd.update("lbl_p_p"_h, pressure_paStr);
  upd.update("lbl_a"_h, altitudeStr);
  upd.update("lbl_lm"_h, timeStrLastMotion);
  //upd.update("rele_1");
    //upd.update("temp", 375);
    //upd.update(kk::lbl_motor_state, db[kk::lbl_motor_state]);
//    // можно отправить значение по имени (хэшу) виджета
//    upd.update(kk::lbl_sens_temp, random(100));
//    upd.update(kk::lbl_motor_state, millis());

    // примечание: при ручных изменениях в базе данных отправлять новые значения не нужно!
    // библиотека сделает это сама =)
}

void drawWiFiSignal(int x, int y, int strength) {
  display.drawRect(x, y, 12, 8, SSD1306_WHITE);
  if (strength > -80) display.fillRect(x + 1, y + 6, 2, 2, SSD1306_WHITE);
  if (strength > -70) display.fillRect(x + 4, y + 4, 2, 4, SSD1306_WHITE);
  if (strength > -60) display.fillRect(x + 7, y + 2, 2, 6, SSD1306_WHITE);
  if (strength > -50) display.fillRect(x + 10, y, 2, 8, SSD1306_WHITE);
}

void updateDisplay() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  timeClient.update();
  time_t rawTime = timeClient.getEpochTime();
  struct tm * timeInfo = localtime(&rawTime);

  char timeStr[17];
  strftime(timeStr, sizeof(timeStr), "%d.%m.%y %H-%M", timeInfo);
  // Отображение времени и даты в верхнем левом углу
  display.setCursor(0, 0);
  display.print(timeStr);

  // Отображение сигнала WiFi в верхнем правом углу
  int wifiStrength = WiFi.RSSI();
  drawWiFiSignal(SCREEN_WIDTH - 16, 0, wifiStrength);

  // Вывод значка градусника и температуры
  display.drawBitmap(0, 16, thermometerBitmap, 10, 10, SSD1306_WHITE);
  display.setCursor(18, 16);
  display.print(temperature);
  display.print(" C");

  // Вывод значка капли воды и влажности
  display.drawBitmap(64, 16, dropBitmap, 10, 10, SSD1306_WHITE);
  display.setCursor(82, 16);
  display.print(humidity);
  display.print(" %");

  display.setCursor(0, 26);
  display.print("Lux: ");
  display.print(lux);
  display.println(" lx");

  display.setCursor(0, 36);
  display.print("Pressure: ");
  display.print(pressure_hg);
  display.println(" mmHg");

  display.setCursor(0, 46);
  display.print("CO2: ");
  display.print(CO2);
  display.println();

  display.setCursor(64, 46);
  display.print("tVOC: ");
  display.print(tVOC);
  display.println();

  // Вывод состояния датчика движения
  display.setCursor(0, 56);
  display.print("md: ");
  //display.print(motionDetected ? "Detected" : "None");
  display.println(timeStrLastMotion);
  display.display();
}

void loop() {
  sett.tick();
  //WiFiConnector.tick();
  //client.loop();
  if ((long)millis() - timer_t_sensor > period_time_t_sensor) {
    timer_t_sensor = millis();   // "сбросить" таймер
    float lightLevel = myBH1750.readLightLevel();  //start measurment -> wait for result -> read result -> retrun result or 4294967295 if communication error is occurred
    if (lightLevel != BH1750_ERROR)                //BH1750_ERROR=4294967295
    {
      lux = lightLevel;
    }
    else
    {
      Serial.println(F("error"));
    }
    temperature = bme.readTemperature();
    humidity = bme.readHumidity();
    pressure_pa = bme.readPressure() / 100.0F;
    pressure_hg = bme.readPressure() * 0.00750063755419211;
    altitude =  bme.readAltitude(SEALEVELPRESSURE_HPA);
    char status = '-';
    uint16_t baseline = CCS811_Sensor.getBaseline();
    //Serial.printf("CCS811 Baseline: 0x%04X\n", baseline);
    CCS811_Sensor.setEnvironmentalData(humidity, temperature);
    if (CCS811_Sensor.dataAvailable()) {
      status = '!';
      CCS811_Sensor.readAlgorithmResults();
      CO2 = CCS811_Sensor.getCO2();
      tVOC = CCS811_Sensor.getTVOC();
    }
    //Serial.printf("CO2: %d ppm, tVOC: %d ppb %c\n", CO2, tVOC, status);
    sendMQTT();
  }
  updateDisplay();
  if (!r1) {digitalWrite(PIN_D3, HIGH);} else {digitalWrite(PIN_D3, LOW);} 
  if (!r2) {digitalWrite(PIN_D4, HIGH);} else {digitalWrite(PIN_D4, LOW);} 
  // Сброс флага движения
  if (motionDetected) {
    char msg[50];
    snprintf(msg, 50, "%s", motionDetected ? "1" : "0");
    motionDetected = false;
    connect();
    /*
    if (!client.connected()) {
      reconnect();
    }
    client.loop();
    */
    timeClient.update();
    time_t rawTime = timeClient.getEpochTime();
    struct tm * timeInfo = localtime(&rawTime);
    strftime(timeStrLastMotion, sizeof(timeStrLastMotion), "%d.%m.%y %H-%M-%S", timeInfo);
    
    String sensorName = db[kk::sensor_name];
    String suffix = "motion";
    String address = sensorName + suffix;
    client.publish(address, msg);
 
    Serial.print("motionDetected ");
    Serial.println(address);
    //Serial.print(" msg - ");
    //Serial.println(msg);    
    Serial.println(timeStrLastMotion);
   }
/*
  WiFiClient client = server.available();
  if (client) {
    Serial.println("New Client.");
    String currentLine = "";
    while (client.connected()) {
      if (client.available()) {
        char c = client.read();
        //Serial.write(c);
        header += c;
        if (c == '\n') {
          if (currentLine.length() == 0) {
            client.println("HTTP/1.1 200 OK");
            client.println("Content-type:text/html");
            client.println("Connection: close");
            client.println("Refresh: 10");
            client.println();
            client.println("<!DOCTYPE html><html>");
            client.println("<head><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">");
            client.println("<meta charset='UTF-8'>");
            client.println("<link rel=\"icon\" href=\"data:,\">");
            client.println("<style>body { text-align: center; font-family: \"Trebuchet MS\", Arial;}");
            client.println("table { border-collapse: collapse; width:40%; margin-left:auto; margin-right:auto; }");
            client.println("th { padding: 12px; background-color: #0043af; color: white; }");
            client.println("tr { border: 1px solid #ddd; padding: 12px; }");
            client.println("tr:hover { background-color: #bcbcbc; }");
            client.println("td { border: none; padding: 12px; }");
            client.println(".sensor { color:white; font-weight: bold; background-color: #bcbcbc; padding: 1px; }");
            client.println("</style></head><body><h1>Метеостанция</h1>");
            client.println("<table><tr><th>Параметр</th><th>Показания</th></tr>");
            client.println("<tr><td>Температура</td><td><span class=\"sensor\">");
            client.println("33");
            client.println(" *C</span></td></tr>");    
            client.println("<tr><td>Влажность</td><td><span class=\"sensor\">");
            client.println("33");
            client.println(" %</span></td></tr>"); 
            client.println("<tr><td>Освещенность</td><td><span class=\"sensor\">");
            client.println("22");
            client.println(" Lx</span></td></tr>"); 
            client.println("<tr><td>Kачество воздуха</td><td><span class=\"sensor\">");
            client.println(" CO2 ");
            client.println("1111");
            client.println("; tVOC ");
            client.println("5555");
            client.println("</span></td></tr>"); 
            client.println("<tr><td>Давление</td><td><span class=\"sensor\">");
            client.println("8888");
            client.println(" мм рт. ст.</span></td></tr>");
            client.println("<tr><td>Давление</td><td><span class=\"sensor\">");
            client.println("8888");
            client.println(" hPa</span></td></tr>");
            client.println("<tr><td>Приблизительная высота над уровнем моря</td><td><span class=\"sensor\">");
            client.println("1024");
            client.println(" m</span></td></tr>"); 
            client.println("<tr><td>Последнее движение в </td><td><span class=\"sensor\">");
            client.println("ffffffff");
            client.println("</span></td></tr>"); 
            client.println("</body></html>");
            client.println();
            break;
          } else { 
            currentLine = "";
          }
        } else if (c != '\r') {  
          currentLine += c;      
        }
      }
    }
    header = "";
    client.stop();
    Serial.println("Client disconnected.");
    Serial.println("");
  }
*/
}

void initial_device()
{
  // Инициализация дисплея
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("SSD1306 allocation failed"));
    while (1);
  }
  display.display();
  delay(2000); 
  display.clearDisplay();
  Serial.println ("-----------------------------------------------");
 
  // Инициализация пинов для реле
  pinMode(PIN_D3, OUTPUT);
  pinMode(PIN_D4, OUTPUT);
  // Устанавливаем начальное состояние пинов
  digitalWrite(PIN_D3, HIGH);  // Начальное состояние D3 - HIGH
  digitalWrite(PIN_D4, HIGH);  // Начальное состояние D4 - HIGH

  // Инициализация пина для датчика движения
  pinMode(PIR_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIR_PIN), detectMotion, RISING);
 
  /**/
  // Инициализация датчиков
  //Wire.begin();
  Wire.begin(D2, D1);  // SDA, SCL
  Wire.setClock(100000); // Устанавливаем частоту 100 кГц
  CCS811_Sensor.begin(); 
  delay(1000); // Задержка 1 секунда
  if (CCS811_Sensor.begin() == false) {
    Serial.println(CCS811_Sensor.begin());
    Serial.println("CCS811 error. Please check wiring. Freezing...");
    //while (1);
  }
  else  
  {
    Serial.println("CCS811 initialized successfully.");
  }
  if (!bme.begin(0x76)) {
    Serial.println("Could not find a valid BME280 sensor, check wiring!");
    //while (1);
  }
  else  
  {
    Serial.println("BME280 sensor initialized successfully.");
  }
  while (myBH1750.begin() != true)
  {
    Serial.println(F("ROHM BH1750FVI is not present"));    //(F()) saves string to flash & keeps dynamic memory free
    delay(5000);
  }
  myBH1750.setCalibration(1.06);                           //call before "readLightLevel()", 1.06=white LED & artifical sun
  myBH1750.setSensitivity(1.00);                           //call before "readLightLevel()", 1.00=no optical filter in front of the sensor
  myBH1750.setResolution(BH1750_CONTINUOUS_HIGH_RES_MODE); //call before "readLightLevel()", continuous measurement with 1.00 lux resolution
  delay(1000); // Задержка 1 секунда
  /*  
*/

}

void setup() {
  Serial.begin(115200);
  Serial.println();
  Serial.println("Weather Station Example");
  delay(2000);

  // ======== DATABASE ========
  LittleFS.begin();
  db.begin();
  db.clear();
  db.init(kk::ssid             , "HarrySmithHome"   );
  db.init(kk::pass             , "f78c0477"         );
  db.init(kk::ip               , "192.168.1.55"    );
  db.init(kk::route            , "192.168.1.1"      );
  db.init(kk::mask             , "255.255.255.0"    );
  db.init(kk::dns              , "192.168.1.1"      );
  db.init(kk::mqtt_address     , "192.168.1.92"     );
  db.init(kk::mqtt_port        , "1883"             );
  db.init(kk::mqtt_username    , "true"             );
  db.init(kk::mqtt_password    , "true"             );
  db.init(kk::sensor_name      , "/Sensor/main_garage/" );
  db.init(kk::ntp_address      , "pool.ntp.org"     );
  db.init(kk::termostat1       , (bool)0            );  // реле 1 
  db.init(kk::termostat2       , (bool)0            );  // реле 2
  db.init(kk::termostat_min    , 18                 );  // минимальная температура    
  db.init(kk::termostat_max    , 30                 );  // максимальная температура
  db.init(kk::light1           , (bool)0            );  // реле 1 освещение
  db.init(kk::light2           , (bool)0            );  // реле 2 освещение
  db.init(kk::light_on         , 10                 );  // время включения освещения по движению
  db.init(kk::light_time       , 30                 );  // время включения освещения по движению
  db.init(kk::light_on_motion  , (bool)0            );  // освещение по движению
  db.dump(Serial);
  db.update();
  db.dump(Serial);
  // читаем логин пароль из db
  Serial.println("db is read");
  // пытаемся подключиться
  Serial.print("Connect in db: ");
  Serial.print(db[kk::ssid]);
  Serial.print(" with pass: ");
  Serial.println(db[kk::pass]);
  if (isValidIPAddress(db[kk::ip]) && isValidIPAddress(db[kk::route]) && isValidIPAddress(db[kk::mask]) && isValidIPAddress(db[kk::dns])) {
    String ip_str = String(db[kk::ip]);
    IPAddress my_ip;
    my_ip.fromString(ip_str);

    String route_str = String(db[kk::route]);
    IPAddress my_route; 
    my_route.fromString(route_str);

    String mask_str = String(db[kk::mask]);
    IPAddress my_mask;
    my_mask.fromString(mask_str);

    String dns_str = String(db[kk::dns]);
    IPAddress my_dns;
    my_dns.fromString(dns_str);

    WiFi.config(my_ip,my_route,my_mask,my_dns);
    Serial.println("IP-адрес корректный");
  } else {
    Serial.println("IP-адрес некорректный");
  }
  WiFi.mode(WIFI_AP_STA);
  WiFi.begin(db[kk::ssid], db[kk::pass]);
  uint8_t tries = 20;
  while (WiFi.status() != WL_CONNECTED) {
      delay(500);
      Serial.print(".");
      if (!--tries) break;
  }
  Serial.println();
  Serial.print("WiFi.status(): ");
  Serial.println(WiFi.status());
  Serial.println(WiFi.status() == WL_CONNECTED);
  //if (tries!=0)
  if (WiFi.status() == WL_CONNECTED)
  {
    Serial.print("Connected. Local IP: ");
    Serial.println(WiFi.localIP());
    Serial.printf("RSSI: %d dBm\n", WiFi.RSSI());
    String mqtt_conn="";
    if (mqtt_used) {
      // Извлечение параметров из базы данных
      String mqtt_address = String(db[kk::mqtt_address]);
      int mqtt_port = String(db[kk::mqtt_port]).toInt();
      String mqtt_username = String(db[kk::mqtt_username]);
      String mqtt_password = String(db[kk::mqtt_password]);

      // Установка сервера и порта
      client.begin(mqtt_address.c_str(), mqtt_port, net);
      Serial.print("\nConnecting to MQTT...");
      int mqtt_con = 30;
      while (!client.connect("ClientID", mqtt_username.c_str(), mqtt_password.c_str()) && mqtt_con > 0) {
          Serial.print(mqtt_con);
          Serial.print(".");
          mqtt_con--;
          delay(500);
      }
      if (mqtt_con > 0) {mqtt_con = 30; mqtt_conn = "connect";} else {mqtt_used = false; mqtt_conn = "disconnect";}
    }
    Serial.println(mqtt_conn);    
    // Инициализация NTP
    timeClient.begin();
    Serial.println("--------------");
    initial_device();
    Serial.println("--------------");

    Serial.println();
    Serial.println("Start program!!");
  }
  else  
  {
      Serial.print("WiFi error. AP IP: ");
      Serial.println(WiFi.softAPIP());
  }
  // ======== SETTINGS ========
  sett.begin();
  sett.onBuild(build_set);
  sett.onUpdate(update_set);
}
