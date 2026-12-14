// HazeGuard Campus, node 1 (outdoor)
//
// Reads the Sharp GP2Y1014AUVF dust sensor and a DHT22 every 5 seconds and
// publishes one JSON reading to campus/node1/telemetry over MQTT (QoS 1).
// Readings taken while Wi-Fi or the broker is down stay in memory and are
// sent oldest first when the connection comes back (store and forward).
//
// Libraries (Arduino IDE > Tools > Manage Libraries):
//   MQTT by Joel Gaehwiler
//   ArduinoJson by Benoit Blanchon
//   DHT sensor library by Adafruit (click "Install all" for its dependency)
//
// Wiring: see docs/wiring.md. 220 ohm + 220 uF on the dust LED supply. Dust LED on D25, dust Vo through a
// 10k/20k divider on D34, DHT22 data on D27, DHT22 power (+) on D32.

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <MQTT.h>
#include <ArduinoJson.h>
#include <DHT.h>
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
const int DUST_LED_PIN = 25;  // sensor pin 3
const int DUST_OUT_PIN = 34;  // sensor pin 5 (Vo), through the divider
const int DHT_PIN = 27;
// The DHT22 is powered from this pin (3.3 V, it needs only about 1.5 mA), so
// every wire for node 1 sits on the VIN side of the ESP32.
const int DHT_POWER_PIN = 32;

// ---------- settings ----------
const char *NODE_ID = "node1";
const char *TOPIC_TELEMETRY = "campus/node1/telemetry";
const char *TOPIC_STATUS = "campus/node1/status";
const unsigned long READ_EVERY_MS = 5000;
const float DIVIDER = 1.5f;     // (10k + 20k) / 20k
const float DUST_VOC = 0.6f;    // sensor voltage in clean air; set it to the "dust V" you see in clean air
const float DUST_SENS = 0.005f; // volts per ug/m3 (Sharp: 0.5 V per 0.1 mg/m3)
const int QUEUE_SIZE = 200;     // 200 readings x 5 s = about 16 minutes offline

#if USE_TLS
WiFiClientSecure net;
const int MQTT_PORT = 8883;
#else
WiFiClient net;
const int MQTT_PORT = 1883;
#endif

MQTTClient mqtt(512);
DHT dht(DHT_PIN, DHT22);

struct Reading {
  char ts[25];      // 2026-12-14T08:30:00.123Z
  uint32_t seq;
  float pm25, temp, hum;
  bool offline;     // taken (or first tried) while not connected
};

Reading queue[QUEUE_SIZE];
int qHead = 0, qCount = 0;
uint32_t nextSeq = 0, dropped = 0;
unsigned long lastRead = 0, lastMqttTry = 0;

// ---------- time ----------

bool timeReady() {
  return time(nullptr) > 1700000000;  // after Nov 2023, so NTP has answered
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

// ---------- sensors ----------

float readDustVolts() {
  const int N = 10;
  uint32_t sum = 0;
  for (int i = 0; i < N; i++) {
    digitalWrite(DUST_LED_PIN, LOW);   // LOW turns the sensor's LED on
    delayMicroseconds(280);
    sum += analogReadMilliVolts(DUST_OUT_PIN);
    delayMicroseconds(40);
    digitalWrite(DUST_LED_PIN, HIGH);
    delayMicroseconds(9680);
  }
  return (sum / (float)N) * DIVIDER / 1000.0f;
}

// ---------- store and forward queue ----------

void enqueue(const Reading &r) {
  if (qCount == QUEUE_SIZE) {  // full: drop the oldest, the seq gap will show it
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
  if (!isnan(r.pm25)) doc["pm25"] = roundf(r.pm25 * 10) / 10.0f;
  if (!isnan(r.temp)) doc["temp"] = roundf(r.temp * 10) / 10.0f;
  if (!isnan(r.hum)) doc["hum"] = roundf(r.hum * 10) / 10.0f;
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
      r.offline = true;  // it will go out later, so mark it as buffered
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

  float v = readDustVolts();
  r.pm25 = (v - DUST_VOC) / DUST_SENS;
  if (r.pm25 < 0) r.pm25 = 0;
  r.temp = dht.readTemperature();
  r.hum = dht.readHumidity();
  r.offline = !online();

  enqueue(r);
  Serial.printf("[%lu] dust V %.3f  PM %.1f ug/m3  temp %.1f C  hum %.1f %%  %s  queued %d\n",
                (unsigned long)r.seq, v, r.pm25, r.temp, r.hum,
                r.offline ? "OFFLINE" : "online", qCount);
  if (isnan(r.temp)) Serial.println("  DHT22 not answering: check + on D32, data on D27, - on GND");
}

// ---------- connection ----------

void connectMqtt() {
  if (WiFi.status() != WL_CONNECTED) return;
  if (millis() - lastMqttTry < 3000) return;
  lastMqttTry = millis();

  Serial.printf("connecting to broker %s:%d ...\n", MQTT_HOST, MQTT_PORT);
  if (mqtt.connect(NODE_ID)) {
    mqtt.publish(TOPIC_STATUS, "online", true, 1);
    Serial.println("broker connected");
  } else {
    Serial.printf("broker connect failed (error %d, code %d)\n",
                  (int)mqtt.lastError(), (int)mqtt.returnCode());
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.printf("HazeGuard node 1, %s mode\n", USE_TLS ? "TLS 8883" : "PLAIN 1883");

  pinMode(DUST_LED_PIN, OUTPUT);
  digitalWrite(DUST_LED_PIN, HIGH);  // LED off
  pinMode(DHT_POWER_PIN, OUTPUT);
  digitalWrite(DHT_POWER_PIN, HIGH);  // 3.3 V for the DHT22
  delay(1000);                         // let it start up
  dht.begin();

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

#if USE_TLS
  net.setCACert(CA_CERT);
  net.setCertificate(CLIENT_CERT);
  net.setPrivateKey(CLIENT_KEY);
#endif
  mqtt.begin(MQTT_HOST, MQTT_PORT, net);
  mqtt.setWill(TOPIC_STATUS, "offline", true, 1);
  mqtt.setOptions(30, true, 5000);  // keepalive 30 s, clean session, 5 s timeout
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
