// HazeGuard Campus, node 2 (indoor)
//
// Reads the MQ-135 every 5 seconds, estimates CO2 in ppm, and publishes one
// JSON reading to campus/node2/telemetry over MQTT (QoS 1). Listens on
// campus/node2/cmd for fan and LED commands from the gateway.
// Readings taken while Wi-Fi or the broker is down stay in memory and are
// sent oldest first when the connection comes back (store and forward).
//
// The MQ-135 cannot measure CO2 on its own; it responds to several gases.
// The estimate uses the usual MQ-135 curve, calibrated so that the air at
// start-up reads as 420 ppm (outdoor air). Start it in fresh air.
//
// Libraries (Arduino IDE > Tools > Manage Libraries):
//   MQTT by Joel Gaehwiler
//   ArduinoJson by Benoit Blanchon
//
// Wiring (see docs/wiring.md): MQ-135 AO through a 10k/20k divider on D35,
// TIP122 base through 1k on D26 (fan on the collector, 1N4148 across the fan),
// alert LED through 220 ohm on D14.

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <MQTT.h>
#include <ArduinoJson.h>
#include <time.h>
#include <sys/time.h>

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "secrets.h is missing. Copy secrets.example.h to secrets.h in this folder and fill it in."
#endif

#if USE_TLS
#if __has_include("certs.h")
#include "certs.h"
#else
#error "USE_TLS is 1 but certs.h is missing. Run security/certs_to_firmware.sh first."
#endif
#endif

// ---------- pins ----------
const int MQ_PIN = 35;   // MQ-135 AO, through the divider
const int FAN_PIN = 26;  // 2N2222 base, through 1k
const int LED_PIN = 14;  // alert LED, through 220 ohm
// Fan driver type. false: transistor (TIP122, 2N2222, S8050, BC547...), HIGH = fan on.
// true: relay module that switches on when its IN pin is LOW (most blue relay boards).
const bool FAN_ACTIVE_LOW = false;

// ---------- settings ----------
const char *NODE_ID = "node2";
const char *TOPIC_TELEMETRY = "campus/node2/telemetry";
const char *TOPIC_STATUS = "campus/node2/status";
const char *TOPIC_CMD = "campus/node2/cmd";
const unsigned long READ_EVERY_MS = 5000;
const int QUEUE_SIZE = 200;  // 200 readings x 5 s = about 16 minutes offline

const float DIVIDER = 1.5f;  // (10k + 20k) / 20k
const float MQ_VC = 5.0f;    // module supply
const float MQ_RL = 1.0f;    // load resistor on the module in kOhm (cancels out after calibration)
const float CURVE_A = 116.6020682f;
const float CURVE_B = 2.769034857f;
const float FRESH_AIR_PPM = 420.0f;
// After the first run, copy the "R0 =" value from the Serial Monitor here to
// skip the warm-up and calibration at every start. 0 = calibrate at start.
const float MQ_R0_FIXED = 0.0f;
const int WARMUP_SECONDS = 30;

#if USE_TLS
WiFiClientSecure net;
const int MQTT_PORT = 8883;
#else
WiFiClient net;
const int MQTT_PORT = 1883;
#endif

MQTTClient mqtt(512);

struct Reading {
  char ts[25];
  uint32_t seq;
  float co2;
  uint8_t fan;
  bool offline;
};

Reading queue[QUEUE_SIZE];
int qHead = 0, qCount = 0;
uint32_t nextSeq = 0, dropped = 0;
unsigned long lastRead = 0, lastMqttTry = 0;
float r0 = 0;
bool fanOn = false, ledOn = false;

// ---------- time ----------

bool timeReady() {
  return time(nullptr) > 1700000000;
}

void nowIso(char *out, size_t len) {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  struct tm t;
  gmtime_r(&tv.tv_sec, &t);
  char base[20];
  strftime(base, sizeof base, "%Y-%m-%dT%H:%M:%S", &t);
  snprintf(out, len, "%s.%03ldZ", base, (long)(tv.tv_usec / 1000));
}

// ---------- MQ-135 ----------

// Sensor resistance in kOhm, or NAN if the sensor seems unplugged
float readRs() {
  uint32_t sum = 0;
  const int N = 10;
  for (int i = 0; i < N; i++) {
    sum += analogReadMilliVolts(MQ_PIN);
    delay(2);
  }
  float vout = (sum / (float)N) * DIVIDER / 1000.0f;  // volts at the module's AO pin
  if (vout < 0.05f) return NAN;
  return MQ_RL * (MQ_VC - vout) / vout;
}

float ppmFrom(float rs) {
  if (isnan(rs) || r0 <= 0) return NAN;
  float ppm = CURVE_A * powf(rs / r0, -CURVE_B);
  if (ppm > 10000) ppm = 10000;
  return ppm;
}

void calibrate() {
  if (MQ_R0_FIXED > 0) {
    r0 = MQ_R0_FIXED;
    Serial.printf("using fixed R0 = %.3f\n", r0);
    return;
  }
  Serial.printf("MQ-135 warming up for %d s. Keep it in fresh air, do not breathe on it.\n", WARMUP_SECONDS);
  for (int s = WARMUP_SECONDS; s > 0; s--) {
    if (s % 5 == 0) Serial.printf("  %d s\n", s);
    delay(1000);
  }
  float sum = 0;
  int n = 0;
  for (int i = 0; i < 20; i++) {
    float rs = readRs();
    if (!isnan(rs)) { sum += rs; n++; }
    delay(250);
  }
  if (n == 0) {
    Serial.println("MQ-135 reads 0 V: check VCC on 5 V, GND, and AO -> divider -> D35");
    return;
  }
  float rsAir = sum / n;
  r0 = rsAir * powf(FRESH_AIR_PPM / CURVE_A, 1.0f / CURVE_B);
  Serial.printf("calibrated: R0 = %.3f (put this in MQ_R0_FIXED to skip calibration next time)\n", r0);
}

// ---------- actuators ----------

void applyOutputs() {
  digitalWrite(FAN_PIN, (fanOn != FAN_ACTIVE_LOW) ? HIGH : LOW);
  digitalWrite(LED_PIN, ledOn ? HIGH : LOW);
}

void handleCommand(String &topic, String &payload) {
  JsonDocument doc;
  if (deserializeJson(doc, payload)) {
    Serial.printf("ignoring bad command: %s\n", payload.c_str());
    return;
  }
  fanOn = (doc["fan"] | 0) != 0;
  ledOn = (doc["led"] | (fanOn ? 1 : 0)) != 0;
  applyOutputs();
  const char *reason = doc["reason"] | "";
  Serial.printf("command: fan %s, LED %s (%s)\n", fanOn ? "ON" : "OFF", ledOn ? "ON" : "OFF", reason);
}

// ---------- store and forward queue ----------

void enqueue(const Reading &r) {
  if (qCount == QUEUE_SIZE) {
    qHead = (qHead + 1) % QUEUE_SIZE;
    qCount--;
    dropped++;
  }
  queue[(qHead + qCount) % QUEUE_SIZE] = r;
  qCount++;
}

size_t buildJson(const Reading &r, char *out, size_t len) {
  JsonDocument doc;
  doc["node"] = NODE_ID;
  doc["ts"] = r.ts;
  doc["seq"] = r.seq;
  if (!isnan(r.co2)) doc["co2"] = roundf(r.co2);
  doc["co2_src"] = "mq135";
  doc["fan"] = r.fan;
  doc["buffered"] = r.offline;
  return serializeJson(doc, out, len);
}

bool online() {
  return WiFi.status() == WL_CONNECTED && mqtt.connected();
}

void sendQueued() {
  int sent = 0;
  while (qCount > 0 && online() && sent < 10) {
    Reading &r = queue[qHead];
    char payload[256];
    buildJson(r, payload, sizeof payload);
    if (!mqtt.publish(TOPIC_TELEMETRY, payload, false, 1)) {
      r.offline = true;
      Serial.println("publish failed, keeping it for later");
      return;
    }
    Serial.printf("sent seq %lu%s\n", (unsigned long)r.seq, r.offline ? " (from buffer)" : "");
    qHead = (qHead + 1) % QUEUE_SIZE;
    qCount--;
    sent++;
  }
}

void takeReading() {
  if (!timeReady()) {
    Serial.println("waiting for the clock (needs internet on the hotspot)...");
    return;
  }
  Reading r;
  nowIso(r.ts, sizeof r.ts);
  r.seq = nextSeq++;
  float rs = readRs();
  r.co2 = ppmFrom(rs);
  r.fan = fanOn ? 1 : 0;
  r.offline = !online();

  enqueue(r);
  Serial.printf("[%lu] Rs %.2f kOhm  CO2 est %.0f ppm  fan %s  %s  queued %d\n",
                (unsigned long)r.seq, rs, r.co2, fanOn ? "ON" : "off",
                r.offline ? "OFFLINE" : "online", qCount);
}

// ---------- connection ----------

void connectMqtt() {
  if (WiFi.status() != WL_CONNECTED) return;
  if (millis() - lastMqttTry < 3000) return;
  lastMqttTry = millis();

  Serial.printf("connecting to broker %s:%d ...\n", MQTT_HOST, MQTT_PORT);
  if (mqtt.connect(NODE_ID)) {
    mqtt.publish(TOPIC_STATUS, "online", true, 1);
    mqtt.subscribe(TOPIC_CMD, 1);
    Serial.println("broker connected, listening for commands");
  } else {
    Serial.printf("broker connect failed (error %d, code %d)\n",
                  (int)mqtt.lastError(), (int)mqtt.returnCode());
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.printf("HazeGuard node 2, %s mode\n", USE_TLS ? "TLS 8883" : "PLAIN 1883");

  digitalWrite(FAN_PIN, FAN_ACTIVE_LOW ? HIGH : LOW);  // set the off level before enabling the pin
  pinMode(FAN_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);
  applyOutputs();  // both off at start

  // Quick self-test so you can see the wiring works. LED first, then the fan
  // on its own, so the fan's start-up current does not add to the board's.
  Serial.println("self-test: LED on for 1 second");
  ledOn = true;
  applyOutputs();
  delay(1000);
  ledOn = false;
  applyOutputs();
  delay(300);
  Serial.println("self-test: fan on for 2 seconds");
  fanOn = true;
  applyOutputs();
  delay(2000);
  fanOn = false;
  applyOutputs();
  delay(500);  // let the supply settle before Wi-Fi starts

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.printf("joining Wi-Fi \"%s\"", WIFI_SSID);
  for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("Wi-Fi connected, my IP %s\n", WiFi.localIP().toString().c_str());
  } else {
    Serial.println("Wi-Fi not connected yet, will keep trying. Check WIFI_SSID and WIFI_PASSWORD.");
  }

  configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
  for (int i = 0; i < 30 && !timeReady(); i++) delay(500);
  Serial.println(timeReady() ? "clock set (UTC)" : "clock not set yet");

  calibrate();

#if USE_TLS
  net.setCACert(CA_CERT);
  net.setCertificate(CLIENT_CERT);
  net.setPrivateKey(CLIENT_KEY);
#endif
  mqtt.begin(MQTT_HOST, MQTT_PORT, net);
  mqtt.setWill(TOPIC_STATUS, "offline", true, 1);
  mqtt.setOptions(30, true, 5000);
  mqtt.onMessage(handleCommand);
}

void loop() {
  mqtt.loop();
  if (WiFi.status() != WL_CONNECTED && mqtt.connected()) mqtt.disconnect();
  if (!mqtt.connected()) connectMqtt();

  if (millis() - lastRead >= READ_EVERY_MS) {
    lastRead = millis();
    takeReading();
  }
  sendQueued();
  delay(10);
}
