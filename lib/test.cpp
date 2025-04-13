#include <Arduino.h>

// вывод всех виджетов в две группы, одна с БД, вторая с переменными
// переменные для удобства запакованы в структуру

#define WIFI_SSID "HarrySmithHome"
#define WIFI_PASS "f78c0477"

#ifdef ESP8266
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>
#endif

WiFiClient net;
#include <MQTT.h>
MQTTClient client;

#include <Wire.h>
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
// Настройки NTP
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", 3 * 3600, 60000);

unsigned long period_time_t_sensor = (long)6 * 1000;
unsigned long timer_t_sensor;

// Адрес и размер дисплея
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET    -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// Конфигурация датчиков
#define CCS811_ADDR 0x5A
CCS811 mySensor(CCS811_ADDR);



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

#define SEALEVELPRESSURE_HPA (1013.25)  // Задаем высоту

// Пин для датчика движения
#define PIR_PIN D5






#include <GyverDBFile.h>
#include <LittleFS.h>
// база данных для хранения настроек
// будет автоматически записываться в файл при изменениях
GyverDBFile db(&LittleFS, "/data.db");

#include <SettingsGyver.h>
// указывается заголовок меню, подключается база данных
SettingsGyver sett("My Settings", &db);

// ключи для хранения в базе данных
enum kk : size_t {
    txt,
    pass,
    uintw,
    intw,
    int64w,

    color,
    toggle,
    slider,
    selectw,
    sldmin,
    sldmax,

    lbl1,
    lbl2,

    date,
    timew,
    datime,

    btn1,
    btn2,
};

sets::Logger logger(150);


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





// билдер! Тут строится наше окно настроек
void build(sets::Builder& b) {
    // можно узнать, было ли действие по виджету
    if (b.build.isAction()) {
        Serial.print("Set: 0x");
        Serial.print(b.build.id, HEX);
        Serial.print(" = ");
        Serial.println(b.build.value);
        
        logger.print("Set: 0x");
        logger.println(b.build.id, HEX);
    }

    // группа. beginGroup всегда вернёт true для удобства организации кода
    if (b.beginGroup("Group 1")) {
        b.Input(kk::txt, "Text");
        b.Pass(kk::pass, "Password");
        b.Input(kk::uintw, "uint");
        b.Input(kk::intw, "int");
        b.Input(kk::int64w, "int 64");

        b.endGroup();  // НЕ ЗАБЫВАЕМ ЗАВЕРШИТЬ ГРУППУ
    }

    // пара лейблов вне группы. Так тоже можно
    b.Label(kk::lbl1, "Random");
    b.Label(kk::lbl2, "millis()", "", sets::Colors::Red);

    // ещё группа
    // можно использовать такой синтаксис: sets::Group(Builder&, title) заключается в блок кода в самом начале,
    // вызывать endGroup в этом случае не нужно
    // так же работают остальные контейнеры (Menu, Buttons)
    {
        sets::Group g(b, "Group 2");
        b.Color(kk::color, "Color");
        b.Switch(kk::toggle, "Switch");
        b.Select(kk::selectw, "Select", "var1;var2;hello");
        b.Slider(kk::slider, "Slider", -10, 10, 0.5, "deg");
        b.Slider2(kk::sldmin, kk::sldmax, "Slider", -10, 10, 0.5, "deg");

        // логгер, в него печатаем выше
        b.Log(logger);
    }

    // и ещё
    if (b.beginGroup("Group3")) {
        b.Date(kk::date, "Date");
        b.Time(kk::timew, "Time");
        b.DateTime(kk::datime, "Datime");

        // а это кнопка на вложенное меню. Далее нужно описать его содержимое
        if (b.beginMenu("Submenu")) {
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

        b.endGroup();
    }

    // кнопки являются "групповым" виджетом, можно сделать несколько кнопок в одной строке
    if (b.beginButtons()) {
        // кнопка вернёт true при клике
        if (b.Button(kk::btn1, "reload")) {
            Serial.println("reload");
            b.reload();
        }

        if (b.Button(kk::btn2, "clear db", sets::Colors::Blue)) {
            Serial.println("clear db");
            db.clear();
            db.update();
        }

        b.endButtons();  // завершить кнопки
    }
}

// это апдейтер. Функция вызывается, когда вебморда запрашивает обновления
void update(sets::Updater& upd) {
    // можно отправить значение по имени (хэшу) виджета
    upd.update(kk::lbl1, random(100));
    upd.update(kk::lbl2, millis());

    // примечание: при ручных изменениях в базе данных отправлять новые значения не нужно!
    // библиотека сделает это сама =)
}

void IRAM_ATTR detectMotion() {
  motionDetected = true;
  char msg[50];
  snprintf(msg, 50, "Motion: %s", motionDetected ? "Detected" : "None");
  timeClient.update();
  time_t rawTime = timeClient.getEpochTime();
  struct tm * timeInfo = localtime(&rawTime);
  strftime(timeStrLastMotion, sizeof(timeStrLastMotion), "%d.%m.%y %H-%M-%S", timeInfo);
  /*
  if (!client.connected()) {
    //reconnect();
  }
  client.loop();
  client.publish("home/weather/motion", msg);
*/
  Serial.print("motionDetected ");
  Serial.println(timeStrLastMotion);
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

/*
  // Инициализация пина для датчика движения
  pinMode(PIR_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIR_PIN), detectMotion, RISING);
*/
  // Инициализация датчиков
  Wire.begin();
 
  mySensor.begin(); 
  if (mySensor.begin() == false) {
    Serial.print("ZZZZZZZZZZZ...");
    Serial.println(mySensor.begin());
    Serial.print("CCS811 error. Please check wiring. Freezing...");
    while (1);
  }

  while (myBH1750.begin() != true)
  {
    Serial.println(F("ROHM BH1750FVI is not present"));    //(F()) saves string to flash & keeps dynamic memory free
    delay(5000);
  }
  Serial.println(F("ROHM BH1750FVI is present"));
  // change BH1750 settings on the fly 
  myBH1750.setCalibration(1.06);                           //call before "readLightLevel()", 1.06=white LED & artifical sun
  myBH1750.setSensitivity(1.00);                           //call before "readLightLevel()", 1.00=no optical filter in front of the sensor
  myBH1750.setResolution(BH1750_CONTINUOUS_HIGH_RES_MODE); //call before "readLightLevel()", continuous measurement with 1.00 lux resolution
  if (!bme.begin(0x76)) {
    Serial.println("Could not find a valid BME280 sensor, check wiring!");
    while (1);
  }
  /**/
}

void loop() {
    // тикер, вызывать в лупе
  sett.tick();
  //WiFiConnector.tick();
  //client.loop();
  if ((long)millis() - timer_t_sensor > period_time_t_sensor) {
    timer_t_sensor = millis();   // "сбросить" таймер
    float lightLevel = myBH1750.readLightLevel();  //start measurment -> wait for result -> read result -> retrun result or 4294967295 if communication error is occurred
    Serial.println();
    Serial.print(F("Light level.........: "));
    if (lightLevel != BH1750_ERROR)                //BH1750_ERROR=4294967295
    {
      Serial.print(lightLevel, 2);
      Serial.println(F(" lux"));
      lux = lightLevel;
    }
    else
    {
      Serial.println(F("error"));
    }
    temperature = bme.readTemperature();
    Serial.println();
    Serial.print(F("Temperature.........: "));
    Serial.print(temperature, 2);
    Serial.println(F(" o"));
    humidity = bme.readHumidity();
    pressure_pa = bme.readPressure() / 100.0F;
    pressure_hg = bme.readPressure() * 0.00750063755419211;
    if (mySensor.dataAvailable()) {
        mySensor.readAlgorithmResults();
        CO2 = mySensor.getCO2();
        tVOC = mySensor.getTVOC();
    }
  }
/*
   // Сброс флага движения
   if (motionDetected) {
    char msg[50];
    motionDetected = false;
    if (!client.connected()) {
        // reconnect();
    }
    client.loop();
    snprintf(msg, 50, "Motion: %s", motionDetected ? "Detected" : "None");
    client.publish("home/weather/motion", msg);
  }
*/
/*
  
  if (mySensor.dataAvailable()) {
    mySensor.readAlgorithmResults();
    CO2 = mySensor.getCO2();
    tVOC = mySensor.getTVOC();




    //updateDisplay();
    //sendMQTT();
  }
*/
}

void setup() {
    Serial.begin(115200);
    Serial.println();

    // ======== WIFI ========

    // STA
    WiFi.mode(WIFI_AP_STA);
    // if (strlen(WIFI_SSID)) {
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    uint8_t tries = 20;
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
        if (!--tries) break;
    }
    Serial.println();
    Serial.print("Connected: ");
    Serial.println(WiFi.localIP());
    // }

    // AP
    WiFi.softAP("AP ESP");
    Serial.print("AP: ");
    Serial.println(WiFi.softAPIP());

    initial_device();

    // ======== SETTINGS ========
    sett.begin();
    sett.onBuild(build);
    sett.onUpdate(update);

    // настройки вебморды
    // sett.config.requestTout = 3000;
    // sett.config.sliderTout = 500;
    // sett.config.updateTout = 1000;

    // ======== DATABASE ========
#ifdef ESP32
    LittleFS.begin(true);
#else
    LittleFS.begin();
#endif
    db.begin();
    db.init(kk::txt, "text");
    db.init(kk::pass, "some pass");
    db.init(kk::uintw, 64u);
    db.init(kk::intw, -10);
    db.init(kk::int64w, 1234567ll);
    db.init(kk::color, 0xff0000);
    db.init(kk::toggle, (bool)1);
    db.init(kk::slider, -3.5);
    db.init(kk::selectw, (uint8_t)1);
    db.init(kk::date, 1719941932);
    db.init(kk::timew, 60);
    db.init(kk::datime, 1719941932);
    db.init(kk::sldmin, -5);
    db.init(kk::sldmax, 5);

    db.dump(Serial);

    // инициализация базы данных начальными значениями
}

