"""HazeGuard ingestion worker.

Subscribes to node telemetry, stores readings in InfluxDB using the device's
UTC timestamp, runs the fan rule, and publishes commands to node 2.
All settings come from environment variables (see gateway/.env.example).
"""

import json
import logging
import os
import signal
import ssl
import sys
from datetime import datetime, timezone

import paho.mqtt.client as mqtt

from rules import FanController, MovingAverage, SequenceTracker

log = logging.getLogger("worker")


def env(name, default=None):
    value = os.environ.get(name, default)
    if value is None:
        sys.exit(f"missing environment variable {name}")
    return value


MQTT_HOST = env("MQTT_HOST", "mosquitto")
MQTT_TLS = env("MQTT_TLS", "1") == "1"
MQTT_PORT = int(env("MQTT_PORT", "8883" if MQTT_TLS else "1883"))
CLIENT_ID = env("MQTT_CLIENT_ID", "gateway")
CMD_TOPIC = "campus/node2/cmd"

DRY_RUN = env("DRY_RUN", "0") == "1"  # print points instead of writing to InfluxDB

fan = FanController(
    pm_on=float(env("PM25_ON", "55")),
    pm_off=float(env("PM25_OFF", "45")),
    co2_on=float(env("CO2_ON", "1000")),
    co2_off=float(env("CO2_OFF", "900")),
)
avg_window = int(env("AVG_WINDOW", "5"))
pm_avg = MovingAverage(avg_window)
co2_avg = MovingAverage(avg_window)
seqs = SequenceTracker()
fan_state_sent = False  # has the current fan state been published since start?


# ---------- storage ----------

if DRY_RUN:
    def write(measurement, tags, fields, ts):
        print(f"[db] {ts.isoformat()} {measurement} {tags} {fields}", flush=True)
else:
    from influxdb_client import InfluxDBClient, Point
    from influxdb_client.client.write_api import SYNCHRONOUS

    _influx = InfluxDBClient(
        url=env("INFLUX_URL", "http://influxdb:8086"),
        token=env("INFLUX_TOKEN"),
        org=env("INFLUX_ORG"),
    )
    _write_api = _influx.write_api(write_options=SYNCHRONOUS)
    _bucket = env("INFLUX_BUCKET")

    def write(measurement, tags, fields, ts):
        p = Point(measurement).time(ts)
        for k, v in tags.items():
            p = p.tag(k, v)
        for k, v in fields.items():
            p = p.field(k, v)
        _write_api.write(bucket=_bucket, record=p)


def parse_ts(text):
    ts = datetime.fromisoformat(text.replace("Z", "+00:00"))
    if ts.tzinfo is None:
        ts = ts.replace(tzinfo=timezone.utc)
    return ts.astimezone(timezone.utc)


# ---------- MQTT handlers ----------

def handle_telemetry(client, data):
    node = data["node"]
    ts = parse_ts(data["ts"])
    now = datetime.now(timezone.utc)
    buffered = bool(data.get("buffered", False))

    gap = seqs.check(node, data["seq"])
    if gap:
        log.warning("%s: %d message(s) missing before seq %s", node, gap, data["seq"])

    fields = {"seq": int(data["seq"]), "buffered": buffered}
    for key in ("pm25", "temp", "hum", "co2", "fan"):
        if key in data and data[key] is not None:
            fields[key] = float(data[key])

    if "pm25" in fields:
        fields["pm25_avg"] = pm_avg.add(fields["pm25"])
    if "co2" in fields:
        fields["co2_avg"] = co2_avg.add(fields["co2"])

    # Latency only makes sense for live readings, not ones replayed from the buffer
    if not buffered:
        fields["latency_ms"] = (now - ts).total_seconds() * 1000.0

    tags = {"node": node}
    if "co2_src" in data:
        tags["co2_src"] = str(data["co2_src"])
    write("air", tags, fields, ts)
    write("health", {"node": node}, {"missing_total": seqs.missing[node]}, now)

    # Only live readings drive the fan; a replayed backlog describes the past
    if not buffered:
        global fan_state_sent
        change = fan.update(pm_avg.value, co2_avg.value)
        if change:
            on, reason = change
            send_command(client, on, reason)
            fan_state_sent = True
        elif not fan_state_sent:
            # After a worker restart the last retained command may still say ON.
            # Send the current state once so node 2 matches the rule again.
            send_command(client, fan.fan_on, "state after worker start")
            fan_state_sent = True


def send_command(client, on, reason):
    now = datetime.now(timezone.utc)
    cmd = {
        "fan": int(on),
        "led": int(on),
        "reason": reason,
        "ts": now.isoformat(timespec="milliseconds").replace("+00:00", "Z"),
    }
    # Retained, so node 2 gets the current state as soon as it reconnects
    client.publish(CMD_TOPIC, json.dumps(cmd), qos=1, retain=True)
    write("actuation", {"node": "node2"}, {"fan": int(on), "reason": reason}, now)
    log.info("fan %s: %s", "ON" if on else "OFF", reason)


def on_connect(client, userdata, flags, reason_code, properties):
    if reason_code.is_failure:
        log.error("connect failed: %s", reason_code)
        return
    log.info("connected to %s:%s (TLS %s)", MQTT_HOST, MQTT_PORT, "on" if MQTT_TLS else "off")
    client.subscribe([("campus/+/telemetry", 1), ("campus/+/status", 1)])


def on_message(client, userdata, msg):
    try:
        if msg.topic.endswith("/status"):
            node = msg.topic.split("/")[1]
            state = msg.payload.decode()
            log.info("%s is %s", node, state)
            write("status", {"node": node}, {"online": int(state == "online")},
                  datetime.now(timezone.utc))
            return
        handle_telemetry(client, json.loads(msg.payload))
    except Exception:
        log.exception("bad message on %s: %r", msg.topic, msg.payload[:200])


def main():
    logging.basicConfig(level=logging.INFO,
                        format="%(asctime)s %(levelname)s %(message)s")

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=CLIENT_ID,
                         clean_session=False)
    if MQTT_TLS:
        client.tls_set(
            ca_certs=env("MQTT_CA", "/certs/ca.crt"),
            certfile=env("MQTT_CERT", "/certs/gateway.crt"),
            keyfile=env("MQTT_KEY", "/certs/gateway.key"),
            tls_version=ssl.PROTOCOL_TLS_CLIENT,
        )
    client.on_connect = on_connect
    client.on_message = on_message
    client.reconnect_delay_set(min_delay=1, max_delay=10)

    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    # connect_async + retry_first_connection: keep trying if the broker
    # is not up yet (for example when the Pi is still booting)
    client.connect_async(MQTT_HOST, MQTT_PORT, keepalive=30)
    client.loop_forever(retry_first_connection=True)


if __name__ == "__main__":
    main()
