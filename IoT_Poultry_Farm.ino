#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>
#include <ESP32Servo.h>

// =====================================================
// WIFI SETTINGS
// =====================================================

const char* WIFI_SSID = "Poultry";
const char* WIFI_PASSWORD = "xxxxxxxxx";

// =====================================================
// GSM PHONE NUMBER
// Use country code
// Example India: +919886212023
// =====================================================

const char* FARMER_NUMBER = "+91xxxxxxxxx";

// =====================================================
// PIN DEFINITIONS
// =====================================================

#define DHT_PIN            27
#define DHT_TYPE           DHT11

#define LDR_PIN            35
#define WATER_SENSOR_PIN   33
#define SMOKE_SENSOR_PIN   36

#define FAN_RELAY_PIN      32
#define PUMP_RELAY_PIN     26
#define LIGHT_RELAY_PIN    23

#define FEED_SERVO_PIN     18
#define BUZZER_PIN         25

#define GSM_RX_PIN         16
#define GSM_TX_PIN         17

#define SDA_PIN            21
#define SCL_PIN            22

// =====================================================
// LCD
// =====================================================

// If using 20x4
LiquidCrystal_I2C lcd(0x27, 20, 4);

// If your LCD is 16x2 replace above with:
// LiquidCrystal_I2C lcd(0x27, 16, 2);

// =====================================================
// OBJECTS
// =====================================================

DHT dht(DHT_PIN, DHT_TYPE);

Servo feedServo;

HardwareSerial GSM(2);

WebServer server(80);

// =====================================================
// RELAY LOGIC
// Most relay boards are ACTIVE LOW
// =====================================================

#define RELAY_ON  LOW
#define RELAY_OFF HIGH

// =====================================================
// THRESHOLDS
// CHANGE THESE AFTER CALIBRATION
// =====================================================

// Temperature
float TEMP_FAN_ON  = 32.0;
float TEMP_FAN_OFF = 30.0;

// Smoke/gas
int SMOKE_THRESHOLD = 1800;

// Water sensor
int WATER_THRESHOLD = 2500;

// IMPORTANT:
// Set true if HIGH reading means LOW/DRY water condition.
// Set false if LOW reading means LOW/DRY condition.
bool WATER_LOW_WHEN_HIGH = true;

// LDR threshold
int LDR_THRESHOLD = 2000;
// Your LDR is treated as ACTIVE when its RAW value is LOW.
// ACTIVE = light detected -> LED relay OFF.
// INACTIVE = dark -> LED relay ON.
// If your module behaves opposite, change this to false.
bool LDR_ACTIVE_WHEN_LOW = true;

// =====================================================
// FEED SETTINGS
// =====================================================

int SERVO_CLOSED_ANGLE = 0;
int SERVO_OPEN_ANGLE   = 90;

unsigned long FEED_OPEN_TIME = 3000;

// Automatic feeding every 6 hours
unsigned long AUTO_FEED_INTERVAL =
  6UL * 60UL * 60UL * 1000UL;

// For testing, you can temporarily use:
// unsigned long AUTO_FEED_INTERVAL = 60000;

// =====================================================
// GSM ALERT COOLDOWN
// =====================================================

unsigned long SMS_COOLDOWN =
  10UL * 60UL * 1000UL;

// =====================================================
// SENSOR VARIABLES
// =====================================================

float temperature = 0;
float humidity = 0;

int ldrRaw = 0;
int waterRaw = 0;
int smokeRaw = 0;

bool dhtValid = false;

bool fanState = false;
bool pumpState = false;
bool lightState = false;
bool ldrActive = false;
bool darkDetected = false;

// Strong control modes. Manual mode has priority over all sensor logic.
enum RelayControlMode
{
  MODE_AUTO,
  MODE_MANUAL_ON,
  MODE_MANUAL_OFF
};

RelayControlMode fanMode = MODE_AUTO;
RelayControlMode pumpMode = MODE_AUTO;
RelayControlMode lightMode = MODE_AUTO;

bool waterLow = false;
bool smokeAlert = false;
bool highTemperature = false;

// =====================================================
// ALERT VARIABLES
// =====================================================

bool tempSMSsent = false;
bool smokeSMSsent = false;
bool waterSMSsent = false;

unsigned long lastTempSMS = 0;
unsigned long lastSmokeSMS = 0;
unsigned long lastWaterSMS = 0;

// Alarm buzzer: short warning beeps instead of staying continuously ON.
const unsigned long ALARM_BEEP_INTERVAL = 10000UL;
unsigned long lastAlarmBeep = 0;
uint8_t lastAlarmMask = 0;

// =====================================================
// TIMERS
// =====================================================

unsigned long lastSensorRead = 0;
unsigned long lastLCDUpdate = 0;
unsigned long lastSerialPrint = 0;
unsigned long lastFeedTime = 0;

const unsigned long SENSOR_INTERVAL = 2000;
const unsigned long LCD_INTERVAL = 2000;
const unsigned long SERIAL_INTERVAL = 3000;

// =====================================================
// FUNCTION DECLARATIONS
// =====================================================

void readSensors();
void controlFan();
void controlPump();
void controlLight();
void applyFanControl();
void applyPumpControl();
void applyLightControl();
void controlAlerts();

void setFan(bool state);
void setPump(bool state);
void setLight(bool state);

void feedBirds();

void beep(int count, int duration);

void sendSMS(String message);

void printLCDLine(int row, String text);
void updateLCD();

void printSerial();

String getWebPage();
String getDataJson();

void handleRoot();
void handleData();
void handleFeed();
void handleFanOn();
void handleFanOff();
void handleFanAuto();
void handlePumpOn();
void handlePumpOff();
void handlePumpAuto();
void handleLightOn();
void handleLightOff();
void handleLightAuto();

// =====================================================
// SETUP
// =====================================================

void setup()
{
  Serial.begin(115200);

  delay(1000);

  Serial.println();
  Serial.println("=======================================");
  Serial.println("   IoT POULTRY FARM MONITORING SYSTEM");
  Serial.println("=======================================");

  // ---------------------------------------------------
  // INPUTS
  // ---------------------------------------------------

  pinMode(LDR_PIN, INPUT);
  pinMode(WATER_SENSOR_PIN, INPUT);
  pinMode(SMOKE_SENSOR_PIN, INPUT);

  // ---------------------------------------------------
  // OUTPUTS
  // ---------------------------------------------------

  pinMode(FAN_RELAY_PIN, OUTPUT);
  pinMode(PUMP_RELAY_PIN, OUTPUT);
  pinMode(LIGHT_RELAY_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  digitalWrite(FAN_RELAY_PIN, RELAY_OFF);
  digitalWrite(PUMP_RELAY_PIN, RELAY_OFF);
  digitalWrite(LIGHT_RELAY_PIN, RELAY_OFF);
  digitalWrite(BUZZER_PIN, LOW);

  // ---------------------------------------------------
  // DHT
  // ---------------------------------------------------

  dht.begin();

  // ---------------------------------------------------
  // LCD
  // ---------------------------------------------------

  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(100000);

  delay(100);
  lcd.init();
  delay(100);
  lcd.backlight();

  lcd.clear();

  lcd.setCursor(0, 0);
  lcd.print("IoT POULTRY FARM");

  lcd.setCursor(0, 1);
  lcd.print("System Starting");

  // ---------------------------------------------------
  // SERVO
  // ---------------------------------------------------

  feedServo.setPeriodHertz(50);

  feedServo.attach(
    FEED_SERVO_PIN,
    500,
    2400
  );

  feedServo.write(SERVO_CLOSED_ANGLE);

  // ---------------------------------------------------
  // GSM
  // ---------------------------------------------------

  GSM.begin(
    9600,
    SERIAL_8N1,
    GSM_RX_PIN,
    GSM_TX_PIN
  );

  delay(1000);

  Serial.println("Testing GSM...");

  GSM.println("AT");

  delay(1000);

  while (GSM.available())
  {
    Serial.write(GSM.read());
  }

  // ---------------------------------------------------
  // WIFI
  // ---------------------------------------------------

  Serial.println();
  Serial.print("Connecting to WiFi: ");
  Serial.println(WIFI_SSID);

  WiFi.begin(
    WIFI_SSID,
    WIFI_PASSWORD
  );

  lcd.clear();

  lcd.setCursor(0, 0);
  lcd.print("Connecting WiFi");

  int attempts = 0;

  while (
    WiFi.status() != WL_CONNECTED &&
    attempts < 20
  )
  {
    delay(500);

    Serial.print(".");

    attempts++;
  }

  Serial.println();

  if (WiFi.status() == WL_CONNECTED)
  {
    Serial.println("WiFi CONNECTED");

    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());

    lcd.clear();

    lcd.setCursor(0, 0);
    lcd.print("WiFi Connected");

    lcd.setCursor(0, 1);
    lcd.print(WiFi.localIP());
  }
  else
  {
    Serial.println("WiFi connection failed.");

    lcd.clear();

    lcd.setCursor(0, 0);
    lcd.print("WiFi Failed");
  }

  delay(2000);

  // ---------------------------------------------------
  // WEB SERVER
  // ---------------------------------------------------

  server.on("/", handleRoot);
  server.on("/data", handleData);

  // Control endpoints accept both GET and POST.
  // POST is used by the dashboard so commands cannot be served from browser cache.
  // GET remains enabled so an older cached dashboard can still operate the relays.
  server.on("/feed", HTTP_GET, handleFeed);
  server.on("/feed", HTTP_POST, handleFeed);

  server.on("/fanOn", HTTP_GET, handleFanOn);
  server.on("/fanOn", HTTP_POST, handleFanOn);
  server.on("/fanOff", HTTP_GET, handleFanOff);
  server.on("/fanOff", HTTP_POST, handleFanOff);
  server.on("/fanAuto", HTTP_GET, handleFanAuto);
  server.on("/fanAuto", HTTP_POST, handleFanAuto);

  server.on("/pumpOn", HTTP_GET, handlePumpOn);
  server.on("/pumpOn", HTTP_POST, handlePumpOn);
  server.on("/pumpOff", HTTP_GET, handlePumpOff);
  server.on("/pumpOff", HTTP_POST, handlePumpOff);
  server.on("/pumpAuto", HTTP_GET, handlePumpAuto);
  server.on("/pumpAuto", HTTP_POST, handlePumpAuto);

  server.on("/lightOn", HTTP_GET, handleLightOn);
  server.on("/lightOn", HTTP_POST, handleLightOn);
  server.on("/lightOff", HTTP_GET, handleLightOff);
  server.on("/lightOff", HTTP_POST, handleLightOff);
  server.on("/lightAuto", HTTP_GET, handleLightAuto);
  server.on("/lightAuto", HTTP_POST, handleLightAuto);

  server.begin();

  Serial.println("Web server started.");

  // ---------------------------------------------------
  // Startup beep
  // ---------------------------------------------------

  beep(2, 150);

  // Initialize feed timer
  lastFeedTime = millis();
}

// =====================================================
// LOOP
// =====================================================

void loop()
{
  server.handleClient();

  unsigned long now = millis();

  // ---------------------------------------------------
  // SENSOR READ
  // ---------------------------------------------------

  if (now - lastSensorRead >= SENSOR_INTERVAL)
  {
    lastSensorRead = now;

    readSensors();

    // AUTO decisions are evaluated when fresh sensor data is available.
    if (fanMode == MODE_AUTO)
    {
      controlFan();
    }

    if (pumpMode == MODE_AUTO)
    {
      controlPump();
    }

    if (lightMode == MODE_AUTO)
    {
      controlLight();
    }

    controlAlerts();
  }

  // MANUAL mode is enforced continuously so sensor logic can never override it.
  applyFanControl();
  applyPumpControl();
  applyLightControl();

  // ---------------------------------------------------
  // LCD
  // ---------------------------------------------------

  if (now - lastLCDUpdate >= LCD_INTERVAL)
  {
    lastLCDUpdate = now;

    updateLCD();
  }

  // ---------------------------------------------------
  // SERIAL MONITOR
  // ---------------------------------------------------

  if (now - lastSerialPrint >= SERIAL_INTERVAL)
  {
    lastSerialPrint = now;

    printSerial();
  }

  // ---------------------------------------------------
  // AUTOMATIC FEEDING
  // ---------------------------------------------------

  if (now - lastFeedTime >= AUTO_FEED_INTERVAL)
  {
    lastFeedTime = now;

    feedBirds();
  }
}

// =====================================================
// READ ALL SENSORS
// =====================================================

void readSensors()
{
  float newTemperature =
    dht.readTemperature();

  float newHumidity =
    dht.readHumidity();

  if (
    !isnan(newTemperature) &&
    !isnan(newHumidity)
  )
  {
    temperature = newTemperature;
    humidity = newHumidity;

    dhtValid = true;
  }
  else
  {
    dhtValid = false;
  }

  ldrRaw =
    analogRead(LDR_PIN);

  waterRaw =
    analogRead(WATER_SENSOR_PIN);

  smokeRaw =
    analogRead(SMOKE_SENSOR_PIN);

  // ---------------------------------------------------
  // WATER STATE
  // ---------------------------------------------------

  if (WATER_LOW_WHEN_HIGH)
  {
    waterLow =
      waterRaw >= WATER_THRESHOLD;
  }
  else
  {
    waterLow =
      waterRaw <= WATER_THRESHOLD;
  }

  // ---------------------------------------------------
  // SMOKE STATE
  // ---------------------------------------------------

  smokeAlert =
    smokeRaw >= SMOKE_THRESHOLD;

  // ---------------------------------------------------
  // TEMPERATURE STATE
  // ---------------------------------------------------

  highTemperature =
    dhtValid &&
    temperature >= TEMP_FAN_ON;

  // LDR state
  // ACTIVE means the LDR is detecting light.
  ldrActive = LDR_ACTIVE_WHEN_LOW
    ? (ldrRaw <= LDR_THRESHOLD)
    : (ldrRaw >= LDR_THRESHOLD);

  darkDetected = !ldrActive;
}

// =====================================================
// FAN AUTOMATIC CONTROL
// =====================================================

void controlFan()
{
  if (!dhtValid)
  {
    return;
  }

  if (
    temperature >= TEMP_FAN_ON &&
    !fanState
  )
  {
    setFan(true);
  }

  else if (
    temperature <= TEMP_FAN_OFF &&
    fanState
  )
  {
    setFan(false);
  }
}

// =====================================================
// PUMP AUTOMATIC CONTROL
// =====================================================

void controlPump()
{
  if (waterLow)
  {
    if (!pumpState)
    {
      setPump(true);
    }
  }
  else
  {
    if (pumpState)
    {
      setPump(false);
    }
  }
}

// =====================================================
// APPLY FAN CONTROL MODE
// =====================================================

void applyFanControl()
{
  if (fanMode == MODE_MANUAL_ON)
  {
    if (!fanState) setFan(true);
  }
  else if (fanMode == MODE_MANUAL_OFF)
  {
    if (fanState) setFan(false);
  }
}

// =====================================================
// APPLY PUMP CONTROL MODE
// =====================================================

void applyPumpControl()
{
  if (pumpMode == MODE_MANUAL_ON)
  {
    if (!pumpState) setPump(true);
  }
  else if (pumpMode == MODE_MANUAL_OFF)
  {
    if (pumpState) setPump(false);
  }
}

// =====================================================
// APPLY LIGHT CONTROL MODE
// =====================================================

void applyLightControl()
{
  if (lightMode == MODE_MANUAL_ON)
  {
    if (!lightState) setLight(true);
  }
  else if (lightMode == MODE_MANUAL_OFF)
  {
    if (lightState) setLight(false);
  }
}

// =====================================================
// LDR / LIGHT AUTOMATIC CONTROL
// =====================================================

void controlLight()
{
  // Required behavior:
  // LDR ACTIVE   -> LED OFF
  // LDR INACTIVE -> LED ON
  setLight(!ldrActive);
}

void setLight(bool state)
{
  if (lightState == state) return;

  lightState = state;
  digitalWrite(
    LIGHT_RELAY_PIN,
    state ? RELAY_ON : RELAY_OFF
  );

  Serial.print("Light relay changed to: ");
  Serial.println(state ? "ON" : "OFF");
}

// =====================================================
// FAN
// =====================================================

void setFan(bool state)
{
  fanState = state;

  digitalWrite(
    FAN_RELAY_PIN,
    state ? RELAY_ON : RELAY_OFF
  );

  Serial.print("Fan changed to: ");
  Serial.println(
    state ? "ON" : "OFF"
  );
}

// =====================================================
// PUMP
// =====================================================

void setPump(bool state)
{
  pumpState = state;

  digitalWrite(
    PUMP_RELAY_PIN,
    state ? RELAY_ON : RELAY_OFF
  );

  Serial.print("Pump changed to: ");
  Serial.println(
    state ? "ON" : "OFF"
  );
}

// =====================================================
// FEED BIRDS
// =====================================================

void feedBirds()
{
  Serial.println();
  Serial.println("==========================");
  Serial.println("FEEDING STARTED");
  Serial.println("==========================");

  lcd.clear();

  lcd.setCursor(0, 0);
  lcd.print("FEEDING BIRDS");

  feedServo.write(
    SERVO_OPEN_ANGLE
  );

  beep(1, 200);

  delay(FEED_OPEN_TIME);

  feedServo.write(
    SERVO_CLOSED_ANGLE
  );

  beep(2, 150);

  Serial.println("FEEDING COMPLETE");

  lastFeedTime = millis();
}

// =====================================================
// BUZZER
// =====================================================

void beep(
  int count,
  int duration
)
{
  for (int i = 0; i < count; i++)
  {
    digitalWrite(
      BUZZER_PIN,
      HIGH
    );

    delay(duration);

    digitalWrite(
      BUZZER_PIN,
      LOW
    );

    delay(duration);
  }
}

// =====================================================
// ALERT CONTROL
// =====================================================

void controlAlerts()
{
  unsigned long now = millis();

  // ---------------------------------------------------
  // ALARM BUZZER
  // Beeps when an alarm starts/changes and then repeats every 10 seconds.
  // It does NOT stay continuously ON.
  // Temperature >= 32 C OR water LOW OR smoke high.
  // ---------------------------------------------------

  uint8_t alarmMask = 0;
  if (highTemperature) alarmMask |= 0x01;
  if (waterLow)       alarmMask |= 0x02;
  if (smokeAlert)     alarmMask |= 0x04;

  bool alarmActive = (alarmMask != 0);

  if (alarmActive)
  {
    if (alarmMask != lastAlarmMask || millis() - lastAlarmBeep >= ALARM_BEEP_INTERVAL)
    {
      beep(2, 150);
      lastAlarmBeep = millis();
    }
  }
  else
  {
    digitalWrite(BUZZER_PIN, LOW);
  }

  lastAlarmMask = alarmMask;

  // ---------------------------------------------------
  // HIGH TEMPERATURE SMS
  // ---------------------------------------------------

  if (highTemperature)
  {
    if (
      !tempSMSsent ||
      now - lastTempSMS >= SMS_COOLDOWN
    )
    {
      String tempMessage = "POULTRY ALERT: High temperature detected. Temperature=";
      tempMessage += String(temperature, 1);
      tempMessage += " C. Fan mode=";
      tempMessage += (fanMode == MODE_AUTO) ? "AUTO" : "MANUAL";
      tempMessage += ", Fan=";
      tempMessage += fanState ? "ON." : "OFF.";

      sendSMS(tempMessage);

      tempSMSsent = true;
      lastTempSMS = now;
    }
  }
  else
  {
    tempSMSsent = false;
  }

  // ---------------------------------------------------
  // LOW WATER SMS
  // ---------------------------------------------------

  if (waterLow)
  {
    if (
      !waterSMSsent ||
      now - lastWaterSMS >= SMS_COOLDOWN
    )
    {
      String waterMessage = "POULTRY ALERT: Water level LOW. Pump mode=";
      waterMessage += (pumpMode == MODE_AUTO) ? "AUTO" : "MANUAL";
      waterMessage += ", Pump=";
      waterMessage += pumpState ? "ON." : "OFF.";

      sendSMS(waterMessage);

      waterSMSsent = true;
      lastWaterSMS = now;
    }
  }
  else
  {
    waterSMSsent = false;
  }

  // ---------------------------------------------------
  // SMOKE / GAS SMS
  // ---------------------------------------------------

  if (smokeAlert)
  {
    if (
      !smokeSMSsent ||
      now - lastSmokeSMS >= SMS_COOLDOWN
    )
    {
      sendSMS(
        "POULTRY EMERGENCY: High smoke/gas level detected. Sensor value = "
        + String(smokeRaw)
      );

      smokeSMSsent = true;
      lastSmokeSMS = now;
    }
  }
  else
  {
    smokeSMSsent = false;
  }

  // Always leave the buzzer OFF between warning beeps.
  digitalWrite(BUZZER_PIN, LOW);
}

// =====================================================
// SEND SMS
// =====================================================

void sendSMS(String message)
{
  Serial.println();
  Serial.println("Sending SMS...");
  Serial.println(message);

  GSM.println("AT");

  delay(500);

  GSM.println("AT+CMGF=1");

  delay(500);

  GSM.print("AT+CMGS=\"");
  GSM.print(FARMER_NUMBER);
  GSM.println("\"");

  delay(800);

  GSM.print(message);

  delay(500);

  GSM.write(26);

  delay(4000);

  Serial.println("SMS command completed.");
}

// =====================================================
// LCD DISPLAY
// =====================================================

void printLCDLine(int row, String text)
{
  while (text.length() < 20)
  {
    text += " ";
  }

  if (text.length() > 20)
  {
    text = text.substring(0, 20);
  }

  lcd.setCursor(0, row);
  lcd.print(text);
}

void updateLCD()
{
  String line1;
  String line2;
  String line3;
  String line4;

  // Row 1: Temperature and humidity
  if (dhtValid)
  {
    line1 = "T:" + String(temperature, 1) + "C H:" + String(humidity, 0) + "%";
  }
  else
  {
    line1 = "T:ERR H:ERR";
  }

  // Row 2: Water level and pump state
  line2 = "Water:";
  line2 += waterLow ? "LOW" : "OK";
  line2 += " P:";
  line2 += pumpState ? "ON" : "OFF";

  // Row 3: Fan state and smoke/gas state
  line3 = "Fan:";
  line3 += fanState ? "ON" : "OFF";
  line3 += " Gas:";
  line3 += smokeAlert ? "HIGH" : "OK";

  // Row 4: Light + buzzer/alarm state
  bool alarmActive = highTemperature || waterLow || smokeAlert;
  line4 = "LED:";
  line4 += lightState ? "ON" : "OFF";
  line4 += " B:";
  line4 += alarmActive ? "ALRM" : "OFF";
  line4 += alarmActive ? " WARN" : " OK";

  // No lcd.clear() here - avoids flicker/garbage during repeated updates.
  printLCDLine(0, line1);
  printLCDLine(1, line2);
  printLCDLine(2, line3);
  printLCDLine(3, line4);
}

// =====================================================
// SERIAL MONITOR OUTPUT
// =====================================================

void printSerial()
{
  Serial.println();
  Serial.println("========================================");
  Serial.println("      IoT POULTRY FARM MONITOR");
  Serial.println("========================================");

  if (dhtValid)
  {
    Serial.print("Temperature     : ");
    Serial.print(temperature, 1);
    Serial.println(" C");

    Serial.print("Humidity        : ");
    Serial.print(humidity, 1);
    Serial.println(" %");
  }
  else
  {
    Serial.println("DHT11           : ERROR");
  }

  Serial.print("LDR RAW         : ");
  Serial.println(ldrRaw);

  Serial.print("LDR State       : ");
  Serial.println(ldrActive ? "ACTIVE" : "INACTIVE");

  Serial.print("Light Condition : ");
  Serial.println(ldrActive ? "ACTIVE / LIGHT" : "INACTIVE / DARK");

  Serial.print("LED Relay       : ");
  Serial.println(lightState ? "ON" : "OFF");

  Serial.print("Light Mode      : ");
  if (lightMode == MODE_AUTO) Serial.println("AUTO LDR");
  else if (lightMode == MODE_MANUAL_ON) Serial.println("MANUAL ON");
  else Serial.println("MANUAL OFF");

  Serial.print("Water RAW       : ");
  Serial.println(waterRaw);

  Serial.print("Smoke RAW       : ");
  Serial.println(smokeRaw);

  Serial.println("----------------------------------------");

  Serial.print("Water Level     : ");

  Serial.println(
    waterLow ? "LOW" : "NORMAL"
  );

  Serial.print("Fan             : ");

  Serial.println(
    fanState ? "ON" : "OFF"
  );

  Serial.print("Pump            : ");

  Serial.println(
    pumpState ? "ON" : "OFF"
  );

  Serial.print("Smoke Status    : ");

  Serial.println(
    smokeAlert ? "DANGER" : "NORMAL"
  );

  Serial.print("WiFi            : ");

  Serial.println(
    WiFi.status() == WL_CONNECTED
    ? "CONNECTED"
    : "DISCONNECTED"
  );

  if (WiFi.status() == WL_CONNECTED)
  {
    Serial.print("Dashboard IP    : ");

    Serial.println(
      WiFi.localIP()
    );
  }

  Serial.print("Farm Status     : ");

  if (
    smokeAlert ||
    highTemperature ||
    waterLow
  )
  {
    Serial.println("WARNING");
  }
  else
  {
    Serial.println("NORMAL");
  }

  Serial.println("========================================");
}

// =====================================================
// WEB PAGE
// =====================================================

String getWebPage()
{
  return R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>Poultry Farm Command Center</title>
<style>
:root {
  --bg: #071018;
  --panel: rgba(13, 27, 39, 0.88);
  --panel2: rgba(17, 38, 54, 0.92);
  --line: rgba(110, 210, 255, 0.18);
  --text: #eaf8ff;
  --muted: #8aa6b8;
  --cyan: #18d6ff;
  --green: #63f59a;
  --amber: #ffc857;
  --red: #ff5d73;
  --violet: #a78bfa;
}
* { box-sizing: border-box; }
body {
  margin: 0;
  min-height: 100vh;
  font-family: Arial, Helvetica, sans-serif;
  color: var(--text);
  background:
    radial-gradient(circle at 15% 10%, rgba(24,214,255,.10), transparent 28%),
    radial-gradient(circle at 90% 15%, rgba(167,139,250,.10), transparent 25%),
    linear-gradient(145deg, #050a10, var(--bg) 55%, #081620);
}
body:before {
  content: "";
  position: fixed;
  inset: 0;
  pointer-events: none;
  background-image:
    linear-gradient(rgba(255,255,255,.025) 1px, transparent 1px),
    linear-gradient(90deg, rgba(255,255,255,.025) 1px, transparent 1px);
  background-size: 28px 28px;
}
.shell {
  width: min(1240px, 96%);
  margin: auto;
  padding: 24px 0 42px;
  position: relative;
}
.topbar {
  display: flex;
  justify-content: space-between;
  align-items: center;
  gap: 16px;
  margin-bottom: 18px;
  padding: 4px 4px 8px;
}
.brand small {
  display: block;
  letter-spacing: 3px;
  color: var(--cyan);
  font-weight: 700;
  margin-bottom: 6px;
}
.brand h1 {
  margin: 0;
  font-size: clamp(24px, 4vw, 42px);
  letter-spacing: -1px;
}
.status-pill {
  min-width: 160px;
  text-align: center;
  padding: 12px 18px;
  border-radius: 999px;
  font-weight: 800;
  letter-spacing: 1px;
  border: 1px solid rgba(99,245,154,.42);
  background: rgba(99,245,154,.10);
  color: var(--green);
}
.status-pill.warn {
  border-color: rgba(255,93,115,.48);
  background: rgba(255,93,115,.12);
  color: var(--red);
}
.grid {
  display: grid;
  gap: 14px;
}
.metrics {
  grid-template-columns: repeat(5, minmax(150px, 1fr));
}
.card {
  background: linear-gradient(145deg, var(--panel2), var(--panel));
  border: 1px solid var(--line);
  border-radius: 20px;
  box-shadow: 0 12px 34px rgba(0,0,0,.22);
  backdrop-filter: blur(8px);
}
.metric {
  padding: 17px;
  min-height: 126px;
  position: relative;
  overflow: hidden;
}
.metric:after {
  content: "";
  position: absolute;
  width: 80px;
  height: 80px;
  border-radius: 50%;
  right: -28px;
  top: -28px;
  background: rgba(24,214,255,.09);
}
.label {
  font-size: 12px;
  text-transform: uppercase;
  letter-spacing: 1.5px;
  color: var(--muted);
  font-weight: 700;
}
.big {
  margin-top: 12px;
  font-size: 30px;
  font-weight: 800;
}
.sub {
  margin-top: 7px;
  color: var(--muted);
  font-size: 13px;
}
.section-title {
  margin: 24px 2px 10px;
  color: #d8eef9;
  font-size: 14px;
  letter-spacing: 2px;
  text-transform: uppercase;
}
.charts {
  grid-template-columns: repeat(3, 1fr);
}
.chart-card {
  padding: 16px;
  min-height: 260px;
}
.chart-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  margin-bottom: 10px;
}
.live-dot {
  display: inline-flex;
  align-items: center;
  gap: 7px;
  color: var(--green);
  font-size: 12px;
  font-weight: 700;
}
.live-dot:before {
  content: "";
  width: 8px;
  height: 8px;
  background: var(--green);
  border-radius: 50%;
  box-shadow: 0 0 10px var(--green);
}
canvas {
  width: 100%;
  height: 190px;
  display: block;
}
.controls {
  grid-template-columns: repeat(4, 1fr);
}
.control-card {
  padding: 20px;
}
.control-top {
  display: flex;
  justify-content: space-between;
  align-items: flex-start;
  gap: 10px;
}
.state {
  font-size: 30px;
  font-weight: 900;
  margin-top: 8px;
}
.mode-tag {
  border: 1px solid rgba(24,214,255,.35);
  border-radius: 999px;
  padding: 7px 10px;
  font-size: 11px;
  font-weight: 800;
  color: var(--cyan);
  background: rgba(24,214,255,.08);
}
.mode-tag.manual {
  border-color: rgba(255,200,87,.40);
  color: var(--amber);
  background: rgba(255,200,87,.08);
}
.buttons {
  display: grid;
  grid-template-columns: repeat(3, 1fr);
  gap: 9px;
  margin-top: 16px;
}
.buttons form { margin: 0; }
.buttons form button { width: 100%; }
button {
  min-height: 44px;
  border: 1px solid rgba(255,255,255,.12);
  border-radius: 12px;
  color: var(--text);
  background: rgba(255,255,255,.06);
  font-weight: 800;
  cursor: pointer;
  transition: .18s ease;
}
button:hover {
  transform: translateY(-1px);
  border-color: rgba(24,214,255,.55);
  background: rgba(24,214,255,.11);
}
button.on { color: var(--green); }
button.off { color: var(--red); }
button.auto { color: var(--cyan); }
button.feed {
  width: 100%;
  margin-top: 16px;
  background: linear-gradient(90deg, rgba(167,139,250,.25), rgba(24,214,255,.20));
  color: white;
}
.note {
  color: var(--muted);
  font-size: 12px;
  line-height: 1.5;
  margin-top: 12px;
}
.footer {
  text-align: center;
  color: #668293;
  font-size: 12px;
  margin-top: 22px;
}
@media (max-width: 980px) {
  .metrics { grid-template-columns: repeat(2, 1fr); }
  .charts { grid-template-columns: 1fr; }
  .controls { grid-template-columns: 1fr; }
}
@media (max-width: 520px) {
  .topbar { align-items: flex-start; flex-direction: column; }
  .metrics { grid-template-columns: 1fr; }
  .status-pill { width: 100%; }
}
</style>
</head>
<body>
<div class="shell">
  <div class="topbar">
    <div class="brand">
      <small>INNOVEX / LIVE FARM TELEMETRY</small>
      <h1>Poultry Farm Command Center</h1>
    </div>
    <div id="farmStatus" class="status-pill">CONNECTING</div>
  </div>

  <div class="grid metrics">
    <div class="card metric">
      <div class="label">Temperature</div>
      <div id="tempValue" class="big">--</div>
      <div class="sub">Fan threshold: 32 C</div>
    </div>
    <div class="card metric">
      <div class="label">Humidity</div>
      <div id="humValue" class="big">--</div>
      <div class="sub">DHT11 live reading</div>
    </div>
    <div class="card metric">
      <div class="label">Gas / Smoke</div>
      <div id="gasValue" class="big">--</div>
      <div id="gasState" class="sub">--</div>
    </div>
    <div class="card metric">
      <div class="label">Water Sensor</div>
      <div id="waterValue" class="big">--</div>
      <div id="waterRaw" class="sub">RAW: --</div>
    </div>
    <div class="card metric">
      <div class="label">Light Sensor</div>
      <div id="ldrValue" class="big">--</div>
      <div id="lightState" class="sub">--</div>
    </div>
  </div>

  <div class="section-title">Live Waveforms - last 120 seconds</div>
  <div class="grid charts">
    <div class="card chart-card">
      <div class="chart-head">
        <div><div class="label">Temperature Waveform</div><div id="tempNow" class="sub">--</div></div>
        <div class="live-dot">LIVE</div>
      </div>
      <canvas id="tempChart"></canvas>
    </div>
    <div class="card chart-card">
      <div class="chart-head">
        <div><div class="label">Humidity Waveform</div><div id="humNow" class="sub">--</div></div>
        <div class="live-dot">LIVE</div>
      </div>
      <canvas id="humChart"></canvas>
    </div>
    <div class="card chart-card">
      <div class="chart-head">
        <div><div class="label">Gas / Smoke Waveform</div><div id="gasNow" class="sub">--</div></div>
        <div class="live-dot">LIVE</div>
      </div>
      <canvas id="gasChart"></canvas>
    </div>
  </div>

  <div class="section-title">Manual / Automatic Controls</div>
  <div id="commandStatus" class="card" style="padding:10px 14px;margin-bottom:12px;color:var(--cyan);font-weight:700;">CONTROL READY</div>
  <div class="grid controls">
    <div class="card control-card">
      <div class="control-top">
        <div>
          <div class="label">Ventilation Fan</div>
          <div id="fanState" class="state">--</div>
        </div>
        <div id="fanMode" class="mode-tag">AUTO</div>
      </div>
      <div class="buttons">
        <form action="/fanOn" method="post" target="cmdFrame" onsubmit="markCommand('FAN MANUAL ON')"><button type="submit" class="on">MANUAL ON</button></form>
        <form action="/fanOff" method="post" target="cmdFrame" onsubmit="markCommand('FAN MANUAL OFF')"><button type="submit" class="off">MANUAL OFF</button></form>
        <form action="/fanAuto" method="post" target="cmdFrame" onsubmit="markCommand('FAN AUTO')"><button type="submit" class="auto">AUTO</button></form>
      </div>
      <div class="note">In MANUAL mode, temperature logic will not override your command. Select AUTO to return control to the temperature sensor.</div>
    </div>

    <div class="card control-card">
      <div class="control-top">
        <div>
          <div class="label">Water Pump</div>
          <div id="pumpState" class="state">--</div>
        </div>
        <div id="pumpMode" class="mode-tag">AUTO</div>
      </div>
      <div class="buttons">
        <form action="/pumpOn" method="post" target="cmdFrame" onsubmit="markCommand('PUMP MANUAL ON')"><button type="submit" class="on">MANUAL ON</button></form>
        <form action="/pumpOff" method="post" target="cmdFrame" onsubmit="markCommand('PUMP MANUAL OFF')"><button type="submit" class="off">MANUAL OFF</button></form>
        <form action="/pumpAuto" method="post" target="cmdFrame" onsubmit="markCommand('PUMP AUTO')"><button type="submit" class="auto">AUTO</button></form>
      </div>
      <div class="note">MANUAL ON/OFF has highest priority. In AUTO, the GPIO33 water sensor controls the pump: LOW turns it ON and NORMAL turns it OFF.</div>
    </div>

    <div class="card control-card">
      <div class="control-top">
        <div>
          <div class="label">LDR / LED Light</div>
          <div id="ledControlState" class="state">--</div>
        </div>
        <div id="lightMode" class="mode-tag">AUTO LDR</div>
      </div>
      <div class="buttons">
        <form action="/lightOn" method="post" target="cmdFrame" onsubmit="markCommand('LIGHT MANUAL ON')"><button type="submit" class="on">LIGHT ON</button></form>
        <form action="/lightOff" method="post" target="cmdFrame" onsubmit="markCommand('LIGHT MANUAL OFF')"><button type="submit" class="off">LIGHT OFF</button></form>
        <form action="/lightAuto" method="post" target="cmdFrame" onsubmit="markCommand('LIGHT AUTO LDR')"><button type="submit" class="auto">AUTO LDR</button></form>
      </div>
      <div class="note">Manual ON/OFF overrides the LDR. In AUTO LDR: LDR ACTIVE turns LED OFF; LDR INACTIVE turns LED ON.</div>
    </div>

    <div class="card control-card">
      <div class="control-top">
        <div>
          <div class="label">Automatic Feeder</div>
          <div class="state">READY</div>
        </div>
        <div class="mode-tag">6 HOUR</div>
      </div>
      <form action="/feed" method="post" target="cmdFrame" onsubmit="markCommand('FEED BIRDS NOW')">
        <button type="submit" class="feed">FEED BIRDS NOW</button>
      </form>
      <div class="note">The normal automatic feeding schedule remains active. This button triggers an immediate feeding cycle.</div>
    </div>
  </div>

  <iframe name="cmdFrame" id="cmdFrame" style="display:none" onload="commandFrameLoaded()"></iframe>
  <div class="footer">ESP32 LOCAL DASHBOARD | Direct relay commands + live waveforms | Updates every 2 seconds</div>
</div>

<script>
const HISTORY_POINTS = 60;
const historyData = { temp: [], hum: [], gas: [] };
let requestBusy = false;

function setText(id, value) {
  const e = document.getElementById(id);
  if (e) e.textContent = value;
}

function pushPoint(arr, value) {
  if (value === null || value === undefined || Number.isNaN(Number(value))) return;
  arr.push(Number(value));
  if (arr.length > HISTORY_POINTS) arr.shift();
}

function drawWave(canvasId, values, color, fixedMin, fixedMax, threshold) {
  const canvas = document.getElementById(canvasId);
  if (!canvas) return;
  const cssW = Math.max(260, canvas.clientWidth);
  const cssH = Math.max(150, canvas.clientHeight);
  const dpr = window.devicePixelRatio || 1;

  if (canvas.width !== Math.floor(cssW * dpr) || canvas.height !== Math.floor(cssH * dpr)) {
    canvas.width = Math.floor(cssW * dpr);
    canvas.height = Math.floor(cssH * dpr);
  }

  const ctx = canvas.getContext('2d');
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, cssW, cssH);

  const left = 36, right = 10, top = 12, bottom = 24;
  const w = cssW - left - right;
  const h = cssH - top - bottom;

  ctx.strokeStyle = 'rgba(150,210,240,0.12)';
  ctx.lineWidth = 1;
  for (let i = 0; i <= 4; i++) {
    const y = top + (h * i / 4);
    ctx.beginPath();
    ctx.moveTo(left, y);
    ctx.lineTo(left + w, y);
    ctx.stroke();
  }
  for (let i = 0; i <= 6; i++) {
    const x = left + (w * i / 6);
    ctx.beginPath();
    ctx.moveTo(x, top);
    ctx.lineTo(x, top + h);
    ctx.stroke();
  }

  if (!values.length) {
    ctx.fillStyle = 'rgba(220,240,250,0.5)';
    ctx.font = '12px Arial';
    ctx.fillText('Waiting for sensor data...', left + 8, top + h / 2);
    return;
  }

  let minV = fixedMin;
  let maxV = fixedMax;
  if (minV === null || maxV === null) {
    minV = Math.min(...values);
    maxV = Math.max(...values);
    if (maxV - minV < 2) {
      minV -= 1;
      maxV += 1;
    } else {
      const pad = (maxV - minV) * 0.18;
      minV -= pad;
      maxV += pad;
    }
  }

  function yFor(v) {
    return top + h - ((v - minV) / (maxV - minV)) * h;
  }

  ctx.fillStyle = 'rgba(180,215,230,0.62)';
  ctx.font = '10px Arial';
  ctx.fillText(maxV.toFixed(maxV > 100 ? 0 : 1), 2, top + 4);
  ctx.fillText(minV.toFixed(minV > 100 ? 0 : 1), 2, top + h);

  if (threshold !== null && threshold >= minV && threshold <= maxV) {
    ctx.save();
    ctx.setLineDash([5, 5]);
    ctx.strokeStyle = 'rgba(255,93,115,0.65)';
    ctx.beginPath();
    ctx.moveTo(left, yFor(threshold));
    ctx.lineTo(left + w, yFor(threshold));
    ctx.stroke();
    ctx.restore();
  }

  if (values.length === 1) return;
  ctx.strokeStyle = color;
  ctx.lineWidth = 2.3;
  ctx.shadowColor = color;
  ctx.shadowBlur = 7;
  ctx.beginPath();
  values.forEach((v, i) => {
    const x = left + (i / (HISTORY_POINTS - 1)) * w;
    const y = yFor(v);
    if (i === 0) ctx.moveTo(x, y);
    else ctx.lineTo(x, y);
  });
  ctx.stroke();
  ctx.shadowBlur = 0;
}

function updateModeTag(id, isAuto) {
  const e = document.getElementById(id);
  if (!e) return;
  e.textContent = isAuto ? 'AUTO' : 'MANUAL';
  e.className = isAuto ? 'mode-tag' : 'mode-tag manual';
}

async function refreshData() {
  if (requestBusy) return;
  requestBusy = true;
  try {
    const response = await fetch('/data?t=' + Date.now(), { cache: 'no-store' });
    const d = await response.json();

    const tempText = d.dhtValid ? Number(d.temperature).toFixed(1) + ' C' : 'SENSOR ERR';
    const humText = d.dhtValid ? Number(d.humidity).toFixed(0) + ' %' : 'SENSOR ERR';

    setText('tempValue', tempText);
    setText('humValue', humText);
    setText('tempNow', tempText);
    setText('humNow', humText);
    setText('gasValue', d.gas);
    setText('gasNow', 'RAW ' + d.gas);
    setText('gasState', d.gasAlert ? 'DANGER - threshold exceeded' : 'NORMAL');
    setText('waterValue', d.waterLow ? 'LOW' : 'NORMAL');
    setText('waterRaw', 'RAW: ' + d.waterRaw);
    setText('ldrValue', d.ldr);
    setText('lightState', (d.ldrActive ? 'LDR ACTIVE' : 'LDR INACTIVE') + ' | LED ' + (d.light ? 'ON' : 'OFF'));
    setText('ledControlState', d.light ? 'ON' : 'OFF');
    setText('lightMode', d.lightMode);
    document.getElementById('lightMode').className = d.lightAuto ? 'mode-tag' : 'mode-tag manual';
    setText('fanState', d.fan ? 'ON' : 'OFF');
    setText('pumpState', d.pump ? 'ON' : 'OFF');
    setText('fanMode', d.fanMode);
    document.getElementById('fanMode').className = d.fanAuto ? 'mode-tag' : 'mode-tag manual';
    setText('pumpMode', d.pumpMode);
    document.getElementById('pumpMode').className = d.pumpAuto ? 'mode-tag' : 'mode-tag manual';

    const farmStatus = document.getElementById('farmStatus');
    farmStatus.textContent = d.status;
    farmStatus.className = d.status === 'NORMAL' ? 'status-pill' : 'status-pill warn';

    if (d.dhtValid) {
      pushPoint(historyData.temp, d.temperature);
      pushPoint(historyData.hum, d.humidity);
    }
    pushPoint(historyData.gas, d.gas);

    drawWave('tempChart', historyData.temp, '#18d6ff', null, null, 32);
    drawWave('humChart', historyData.hum, '#63f59a', 0, 100, null);
    drawWave('gasChart', historyData.gas, '#ffc857', 0, 4095, 1800);
  } catch (err) {
    const farmStatus = document.getElementById('farmStatus');
    farmStatus.textContent = 'CONNECTION LOST';
    farmStatus.className = 'status-pill warn';
  }
  requestBusy = false;
}

let commandInFlight = false;

function markCommand(name) {
  commandInFlight = true;
  const box = document.getElementById('commandStatus');
  if (box) box.textContent = 'SENDING: ' + name + ' ...';
}

function commandFrameLoaded() {
  // The iframe also fires once for its initial blank page. Ignore that first load.
  if (!commandInFlight) return;
  commandInFlight = false;
  const box = document.getElementById('commandStatus');
  if (box) box.textContent = 'COMMAND RECEIVED BY ESP32';

  // Read back the actual relay state/mode after the command is handled.
  setTimeout(refreshData, 100);
  setTimeout(refreshData, 500);
}

window.addEventListener('resize', () => {
  drawWave('tempChart', historyData.temp, '#18d6ff', null, null, 32);
  drawWave('humChart', historyData.hum, '#63f59a', 0, 100, null);
  drawWave('gasChart', historyData.gas, '#ffc857', 0, 4095, 1800);
});

refreshData();
setInterval(refreshData, 2000);
</script>
</body>
</html>
)rawliteral";
}

// =====================================================
// JSON DATA FOR LIVE DASHBOARD
// =====================================================

String getDataJson()
{
  String json = "{";

  json += "\"dhtValid\":";
  json += dhtValid ? "true" : "false";

  json += ",\"temperature\":";
  json += dhtValid ? String(temperature, 1) : "null";

  json += ",\"humidity\":";
  json += dhtValid ? String(humidity, 1) : "null";

  json += ",\"gas\":" + String(smokeRaw);
  json += ",\"gasAlert\":";
  json += smokeAlert ? "true" : "false";

  json += ",\"waterRaw\":" + String(waterRaw);
  json += ",\"waterLow\":";
  json += waterLow ? "true" : "false";

  json += ",\"ldr\":" + String(ldrRaw);
  json += ",\"dark\":";
  json += darkDetected ? "true" : "false";
  json += ",\"ldrActive\":";
  json += ldrActive ? "true" : "false";
  json += ",\"light\":";
  json += lightState ? "true" : "false";
  json += ",\"lightAuto\":";
  json += (lightMode == MODE_AUTO) ? "true" : "false";
  json += ",\"lightMode\":\"";
  if (lightMode == MODE_AUTO) json += "AUTO LDR";
  else if (lightMode == MODE_MANUAL_ON) json += "MANUAL ON";
  else json += "MANUAL OFF";
  json += "\"";

  json += ",\"fan\":";
  json += fanState ? "true" : "false";
  json += ",\"fanAuto\":";
  json += (fanMode == MODE_AUTO) ? "true" : "false";
  json += ",\"fanMode\":\"";
  if (fanMode == MODE_AUTO) json += "AUTO";
  else if (fanMode == MODE_MANUAL_ON) json += "MANUAL ON";
  else json += "MANUAL OFF";
  json += "\"";

  json += ",\"pump\":";
  json += pumpState ? "true" : "false";
  json += ",\"pumpAuto\":";
  json += (pumpMode == MODE_AUTO) ? "true" : "false";
  json += ",\"pumpMode\":\"";
  if (pumpMode == MODE_AUTO) json += "AUTO";
  else if (pumpMode == MODE_MANUAL_ON) json += "MANUAL ON";
  else json += "MANUAL OFF";
  json += "\"";

  json += ",\"status\":\"";
  json += (smokeAlert || highTemperature || waterLow) ? "WARNING" : "NORMAL";
  json += "\"";

  json += "}";

  return json;
}

// =====================================================
// WEB HANDLERS
// =====================================================

void handleRoot()
{
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/html", getWebPage());
}

void handleData()
{
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", getDataJson());
}

void handleFeed()
{
  feedBirds();
  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.send(200, "text/plain", "OK");
}

void handleFanOn()
{
  fanMode = MODE_MANUAL_ON;
  setFan(true);
  Serial.println("WEB COMMAND: FAN MANUAL ON");
  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.send(200, "text/plain", "FAN MANUAL ON");
}

void handleFanOff()
{
  fanMode = MODE_MANUAL_OFF;
  setFan(false);
  Serial.println("WEB COMMAND: FAN MANUAL OFF");
  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.send(200, "text/plain", "FAN MANUAL OFF");
}

void handleFanAuto()
{
  fanMode = MODE_AUTO;
  controlFan();
  Serial.println("WEB COMMAND: FAN AUTO");
  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.send(200, "text/plain", "FAN AUTO");
}

void handlePumpOn()
{
  pumpMode = MODE_MANUAL_ON;
  setPump(true);
  Serial.println("WEB COMMAND: PUMP MANUAL ON");
  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.send(200, "text/plain", "PUMP MANUAL ON");
}

void handlePumpOff()
{
  pumpMode = MODE_MANUAL_OFF;
  setPump(false);
  Serial.println("WEB COMMAND: PUMP MANUAL OFF");
  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.send(200, "text/plain", "PUMP MANUAL OFF");
}

void handlePumpAuto()
{
  pumpMode = MODE_AUTO;
  controlPump();
  Serial.println("WEB COMMAND: PUMP AUTO");
  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.send(200, "text/plain", "PUMP AUTO");
}

void handleLightOn()
{
  lightMode = MODE_MANUAL_ON;
  setLight(true);
  Serial.println("WEB COMMAND: LIGHT MANUAL ON");
  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.send(200, "text/plain", "LIGHT MANUAL ON");
}

void handleLightOff()
{
  lightMode = MODE_MANUAL_OFF;
  setLight(false);
  Serial.println("WEB COMMAND: LIGHT MANUAL OFF");
  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.send(200, "text/plain", "LIGHT MANUAL OFF");
}

void handleLightAuto()
{
  lightMode = MODE_AUTO;
  controlLight();
  Serial.println("WEB COMMAND: LIGHT AUTO LDR");
  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.send(200, "text/plain", "LIGHT AUTO LDR");
}
