# HazeGuard Campus

NET 3054 IoT Networking and Security, final project, Group 5.

HazeGuard Campus watches outdoor haze and indoor air on campus. An outdoor ESP32 node measures particulate matter, temperature and humidity. An indoor ESP32 node measures CO2 and drives a ventilation fan and an alert LED. Both nodes publish over MQTT with TLS to a Mosquitto broker running in Docker on the gateway machine (a MacBook in the final build; the same stack also runs on a Raspberry Pi). A Python worker stores readings in InfluxDB with UTC timestamps, applies a moving average with hysteresis, and switches the fan. Grafana shows the live dashboard.

## Team

| Member | Student ID | Lead role |
|---|---|---|
| Thant Zaw Aung | 24022550 | Project manager and integrator, Security lead |
| Nay Myo Thiiha | 24019432 | Hardware and devices lead |
| Wesly Tang | 24018780 | Networking and protocols lead |
| Ashton Tang Cheok Hern | 24079220 | Data and cloud lead |

## Hardware

| Node | Board | Sensors | Actuators |
|---|---|---|---|
| node1 (outdoor) | ESP32 DevKit V1 | Sharp GP2Y1014AUVF dust (PM), DHT22 temperature and humidity | none |
| node2 (indoor) | ESP32 DevKit V1 | MQ-135 gas sensor (CO2 estimate) | 4010 5 V fan through a TIP122 with a 1N4148 flyback diode, alert LED |
| gateway | MacBook (Docker Desktop) | | |

Hole-by-hole wiring for both breadboards, with pictures and resistor colour codes: [docs/wiring.md](docs/wiring.md).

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
docs/                minutes, evidence (scans, captures, test logs)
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
