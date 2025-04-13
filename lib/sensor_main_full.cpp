#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <Wire.h>
#include "SparkFunCCS811.h"
#include <BH1750FVI.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h> 
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <NTPClient.h>
#include <WiFiUdp.h>
#include <PubSubClient.h>  // Подключаем библиотеку PubSubClient для работы с MQTT
#include <LittleFS.h>

// Адрес и размер дисплея
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET    -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// Конфигурация датчиков
#define CCS811_ADDR 0x5A
CCS811 mySensor(CCS811_ADDR);
//BH1750FVI LightSensor(BH1750FVI::k_DevModeContLowRes);
BH1750FVI LightSensor(BH1750_DEFAULT_I2CADDR, BH1750_ONE_TIME_HIGH_RES_MODE, BH1750_SENSITIVITY_DEFAULT, BH1750_ACCURACY_DEFAULT);
Adafruit_BME280 bme;

#define SEALEVELPRESSURE_HPA (1013.25)  // Задаем высоту

// Конфигурация Wi-Fi
const char* ssid = "HarrySmithHome";
const char* password = "f78c0477";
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
PubSubClient client(espClient);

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
volatile bool motionDetected = false;
char timeStrLastMotion[20];

void reconnect() {
  // Loop until we're reconnected
  while (!client.connected()) {
    Serial.print("Attempting MQTT connection...");
    // Attempt to connect
    if (client.connect("ESP8266Client")) {
      Serial.println("connected");
    } else {
      Serial.print("failed, rc=");
      Serial.print(client.state());
      Serial.println(" try again in 5 seconds");
      delay(5000);
    }
  }
}

void IRAM_ATTR detectMotion() {
  motionDetected = true;
  char msg[50];
  if (!client.connected()) {
    reconnect();
  }
  client.loop();
  snprintf(msg, 50, "Motion: %s", motionDetected ? "Detected" : "None");
  timeClient.update();
  time_t rawTime = timeClient.getEpochTime();
  struct tm * timeInfo = localtime(&rawTime);

  strftime(timeStrLastMotion, sizeof(timeStrLastMotion), "%d.%m.%y %H-%M-%S", timeInfo);

  client.publish("home/weather/motion", msg);

  Serial.print("motionDetected ");
  Serial.println(timeStrLastMotion);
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

void sendMQTT() {
  if (!client.connected()) {
    reconnect();
  }
  client.loop();

  char msg[50];
  snprintf(msg, 50, "Temperature: %.2f C", temperature);
  client.publish("home/weather/temperature", msg);
  snprintf(msg, 50, "Humidity: %.2f %%", humidity);
  client.publish("home/weather/humidity", msg);
  snprintf(msg, 50, "Lux: %d lx", lux);
  client.publish("home/weather/lux", msg);
  snprintf(msg, 50, "Pressure: %.2f hPa", pressure_pa);
  client.publish("home/weather/pressure_pa", msg);
  snprintf(msg, 50, "Pressure: %.2f mmHg", pressure_hg);
  client.publish("home/weather/pressure_hg", msg);
  snprintf(msg, 50, "CO2: %d ppm", CO2);
  client.publish("home/weather/co2", msg);
  snprintf(msg, 50, "tVOC: %d ppb", tVOC);
  client.publish("home/weather/tvoc", msg);
  //snprintf(msg, 50, "Motion: %s", motionDetected ? "Detected" : "None");
  //client.publish("home/weather/motion", msg);
}

void loop() {
  if (mySensor.dataAvailable()) {
    mySensor.readAlgorithmResults();
    CO2 = mySensor.getCO2();
    tVOC = mySensor.getTVOC();
    //lux = LightSensor.GetLightIntensity();
    //float lightLevel = LightSensor.readLightLevel();  //start measurment -> wait for result -> read result -> retrun result or 4294967295 if communication error is occurred
    lux = LightSensor.readLightLevel();  //start measurment -> wait for result -> read result -> retrun result or 4294967295 if communication error is occurred
    temperature = bme.readTemperature();
    humidity = bme.readHumidity();
    pressure_pa = bme.readPressure() / 100.0F;
    pressure_hg = bme.readPressure() * 0.00750063755419211;

    updateDisplay();
    sendMQTT();
  }

  // Сброс флага движения
  if (motionDetected) {
    char msg[50];
    motionDetected = false;
    if (!client.connected()) {
      reconnect();
    }
    client.loop();
    snprintf(msg, 50, "Motion: %s", motionDetected ? "Detected" : "None");
    client.publish("home/weather/motion", msg);
  }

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
            client.println(temperature);
            client.println(" *C</span></td></tr>");    
            client.println("<tr><td>Влажность</td><td><span class=\"sensor\">");
            client.println(humidity);
            client.println(" %</span></td></tr>"); 
            client.println("<tr><td>Освещенность</td><td><span class=\"sensor\">");
            client.println(lux);
            client.println(" Lx</span></td></tr>"); 
            client.println("<tr><td>Kачество воздуха</td><td><span class=\"sensor\">");
            client.println(" CO2 ");
            client.println(CO2);
            client.println("; tVOC ");
            client.println(tVOC);
            client.println("</span></td></tr>"); 
            client.println("<tr><td>Давление</td><td><span class=\"sensor\">");
            client.println(pressure_hg);
            client.println(" мм рт. ст.</span></td></tr>");
            client.println("<tr><td>Давление</td><td><span class=\"sensor\">");
            client.println(pressure_pa);
            client.println(" hPa</span></td></tr>");
            client.println("<tr><td>Приблизительная высота над уровнем моря</td><td><span class=\"sensor\">");
            client.println(bme.readAltitude(SEALEVELPRESSURE_HPA));
            client.println(" m</span></td></tr>"); 
            client.println("<tr><td>Последнее движение в </td><td><span class=\"sensor\">");
            client.println(timeStrLastMotion);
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
}

void setup() {
  Serial.begin(115200);
  Serial.println("Weather Station Example");

  // Инициализация датчиков
  Wire.begin();
  if (mySensor.begin() == false) {
    Serial.print("CCS811 error. Please check wiring. Freezing...");
    while (1);
  }

  while (LightSensor.begin() != true)
  {
    Serial.println(F("ROHM BH1750FVI is not present"));    //(F()) saves string to flash & keeps dynamic memory free
    delay(5000);
  }

  Serial.println(F("ROHM BH1750FVI is present"));

  LightSensor.setCalibration(1.06);                           //call before "readLightLevel()", 1.06=white LED & artifical sun
  LightSensor.setSensitivity(1.00);                           //call before "readLightLevel()", 1.00=no optical filter in front of the sensor
  LightSensor.setResolution(BH1750_CONTINUOUS_HIGH_RES_MODE); //call before "readLightLevel()", continuous measurement with 1.00 lux resolution

  if (!bme.begin(0x76)) {
    Serial.println("Could not find a valid BME280 sensor, check wiring!");
    while (1);
  }
  // Подключение к WiFi и настройка времени
  Serial.print("Connecting to ");
  Serial.println(ssid);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("");
  Serial.println("WiFi connected.");
  Serial.println("IP address: ");
  Serial.println(WiFi.localIP());
  server.begin();

  // Инициализация MQTT
  client.setServer(mqtt_server, 1883);

  // Инициализация дисплея
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("SSD1306 allocation failed"));
    while (1);
  }
  display.display();
  delay(2000);
  display.clearDisplay();
  // Инициализация NTP
  timeClient.begin();
  // Инициализация пина для датчика движения
  pinMode(PIR_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIR_PIN), detectMotion, RISING);
}
