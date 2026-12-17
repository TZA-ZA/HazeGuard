# HazeGuard Campus

NET 3054 IoT Networking and Security, final project, Group 5.

HazeGuard Campus watches outdoor haze and indoor air on campus. An outdoor ESP32 node measures particulate matter, temperature and humidity. An indoor ESP32 node measures CO2 and drives a ventilation fan and an alert LED. Both nodes publish over MQTT with TLS to a Mosquitto broker running in Docker on the gateway machine (a MacBook in the final build; the same stack also runs on a Raspberry Pi). A Python worker stores readings in InfluxDB with UTC timestamps, applies a moving average with hysteresis, and switches the fan. Grafana shows the live dashboard.

## Team

| Member | Student ID | Lead role |
|---|---|---|
| Thant Zaw Aung | 24022550 | Project manager and integrator, Security lead |
| Nay Myo Thiiha | 24019432 | Hardware and devices lead |
| Wesly Tang | 24018780 | Networking and protocols lead |
| Ashton Tang Cheok Hern | 24079220 | Data and cloud lead, Security lead |

## Hardware

| Node | Board | Sensors | Actuators |
|---|---|---|---|
| node1 (outdoor) | ESP32 DevKit V1 | Sharp GP2Y1014AUVF dust (PM), DHT22 temperature and humidity | none |
| node2 (indoor) | ESP32 DevKit V1 | MQ-135 gas sensor (CO2 estimate) | 4010 5 V fan through a 9013 NPN transistor with a 10 kΩ base pull-down, alert LED |
| gateway | MacBook (Docker Desktop) | | |

Hole-by-hole wiring for both breadboards, with pictures and resistor colour codes: [docs/wiring.md](docs/wiring.md).

## Results

Measured on 16 and 17 December 2026 in the IoT Lab (full details in the report and [docs/evidence](docs/evidence)):

| Test | Result |
| --- | --- |
| End-to-end latency | 19 to 32 ms over TLS (140 ms over plain MQTT before hardening) |
| Broker outage, store and forward | down 5 min 40 s, about 70 readings buffered, 0 lost |
| Fan rule | on at a 1141 ppm average, off below 900 ppm, no chatter |
| Security | after hardening only 3000 (Grafana) and 8883 (MQTT over TLS) open; no-certificate, rogue-certificate and cross-topic attempts all refused |
| Power at 5 V | node 1 135 mA; node 2 190 mA fan off, about 281 mA fan on |
| Data volume | about 5.8 MB per node per day on the network |

## Documents

- Final report: [docs/report](docs/report)
- Video script and shot list: [docs/video](docs/video)
- Meeting minutes: [docs/minutes/meeting-minutes.md](docs/minutes/meeting-minutes.md)
- Evidence: [docs/evidence](docs/evidence)
- Wiring: [docs/wiring.md](docs/wiring.md)

## Repository layout

```
firmware/            ESP32 sketches for node 1 (outdoor) and node 2 (indoor)
gateway/
  docker-compose.yml Mosquitto, InfluxDB, Grafana and the worker
  mosquitto/         broker configs (plain for the "before" scan, TLS for the final system) and ACL
  worker/            Python ingestion, rules and actuation
  grafana/           provisioned data source and dashboard
security/            certificate script (CA, server and per-device client certs)
scripts/             Pi setup script and mq.sh (Mosquitto clients through Docker)
docs/
  report/            final technical report (Word and PDF)
  video/             demonstration video script and shot list
  minutes/           meeting minutes
  evidence/          scans, captures, attack tests, outage, power and CSV exports
  figures/           architecture diagram, node 2 circuit, system overview
  wiring/            breadboard drawings for both nodes
```

## MQTT topics

| Topic | Publisher | Subscriber | QoS | Payload |
|---|---|---|---|---|
| `campus/node1/telemetry` | node1 | gateway | 1 | `{"node","ts","seq","pm25","temp","hum","buffered"}` |
| `campus/node2/telemetry` | node2 | gateway | 1 | `{"node","ts","seq","co2","co2_src","fan","buffered"}` |
| `campus/node1/status`, `campus/node2/status` | node (last will) | gateway | 1 | `online` / `offline`, retained |
| `campus/node2/cmd` | gateway | node2 | 1 | `{"fan":0/1,"led":0/1,"reason","ts"}`, retained |

`ts` is UTC in ISO 8601 with milliseconds. `seq` increases by one per reading, so the worker can count any lost messages.

The broker ACL limits each device to its own topics. node1 can only write under `campus/node1/`. node2 can write its own telemetry and status and read its own command topic. Only the gateway can write commands.

## Running the gateway on a laptop (development)

Needs Docker Desktop.

```bash
cd gateway
cp .env.example .env        # then set your own passwords and token in .env
./up.sh plain               # broker on 1883, no TLS (only for the "before" scan)
./up.sh tls                 # broker on 8883 with client certificates and ACLs
```

Grafana runs on http://localhost:3000. InfluxDB is bound to localhost only.

Before `./up.sh tls`, create the certificates:

```bash
cd security
./make_certs.sh <broker-ip>
```

## Running the gateway on a Mac

This is the final setup. Docker Desktop must be running.

```bash
cd gateway
bash make_env.sh            # random passwords, prints the Grafana login
bash up.sh plain            # before-hardening evidence only
bash ../security/make_certs.sh <mac-ip>
bash ../security/certs_to_firmware.sh
bash up.sh tls              # final system
```

The broker address in each node's secrets.h is the Mac's Wi-Fi IP (`ipconfig getifaddr en0`). To test the broker without installing Mosquitto, use `bash scripts/mq.sh mosquitto_sub ...`.

## Running on the Raspberry Pi (alternative)

See `scripts/setup_pi.sh`. It installs Docker, hardens the OS (firewall, SSH keys only, unused services off) and starts the same stack.

## Secrets

Passwords, the InfluxDB token, private keys and certificates are never committed. Copy `gateway/.env.example` to `gateway/.env` and `firmware/*/secrets.example.h` to `secrets.h`, then fill them in locally.
