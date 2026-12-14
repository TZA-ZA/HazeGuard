# Lab day checklist (Mon 14 Dec)

Note: the gateway moved from the Raspberry Pi to a MacBook. The Pi steps below are kept for reference; the Mac commands are in the README, and the wiring is in docs/wiring.md.

Save every output into `docs/evidence/` with the time in the file name.

## Before leaving home

- [ ] microSD flashed with Raspberry Pi OS Lite 64-bit (Imager: hostname `hazeguard-gw`, own username and password, SSH key, hotspot Wi-Fi)
- [ ] Both nodes flashed and tested against the laptop broker
- [ ] `gateway/.env` filled in on the laptop (copy it to the Pi, never commit it)
- [ ] Laptop: Wireshark, Nmap, SSH, OBS or phone tripod for filming
- [ ] Hotspot phone charged, 2.4 GHz, same name and password as the nodes use
- [ ] Multimeter, USB cables, chargers, spare jumper wires

## 1. Pi setup

- [ ] Boot, find the IP (`ip -4 addr show wlan0`, `ip route`)
- [ ] `git clone` the repo, then `sudo ./scripts/setup_pi.sh`
- [ ] Set the static IP: `sudo STATIC_IP=<ip>/24 ROUTER=<gw> ./scripts/setup_pi.sh`
- [ ] Copy `.env` across: `scp gateway/.env <user>@<pi-ip>:~/hazeguard/gateway/`

## 2. Before hardening (plain 1883)

- [ ] `./up.sh plain`, point the nodes at port 1883, check the dashboard fills
- [ ] `nmap -sV -p- <pi-ip>` from the laptop → `before_nmap.txt` (1883 open)
- [ ] On the Pi: `sudo tcpdump -i wlan0 -w before.pcap port 1883` for 1 minute
- [ ] Open `before.pcap` in Wireshark, screenshot a packet with readable JSON
- [ ] Screenshot: `mosquitto_sub -h <pi-ip> -t '#' -v` reading everything with no credentials

## 3. Harden

- [ ] `./security/make_certs.sh <pi-ip>`, copy node certs into the firmware `secrets.h`, reflash nodes on 8883
- [ ] `./up.sh tls`
- [ ] Grafana admin password changed (from `.env`), sign-up off
- [ ] `sudo ufw status verbose` screenshot

## 4. After hardening

- [ ] `nmap -sV -p- <pi-ip>` → `after_nmap.txt` (1883 closed, 8883 open)
- [ ] `sudo tcpdump -i wlan0 -w after.pcap port 8883`, Wireshark shows TLS only
- [ ] Rejected clients, screenshot each:
  - `mosquitto_pub -h <pi-ip> -p 8883 --cafile ca.crt -t campus/node1/telemetry -m x` (no cert)
  - same with `--cert rogue.crt --key rogue.key`
  - node1 cert publishing to `campus/node2/cmd` (ACL drop, nothing arrives at node2)
- [ ] Broker log lines for the rejections: `./up.sh logs`

## 5. Tests (log every result)

- [ ] Latency: 50 live readings, export `latency_ms` from InfluxDB, report mean, min, max
- [ ] Fan response: time from the reading crossing 55 to the fan spinning (stopwatch on video)
- [ ] Store and forward: hotspot off 5 minutes, back on, "Messages lost" stays 0, no gap on the chart
- [ ] Power: multimeter in series on node 5 V, idle and during Wi-Fi transmit, both nodes
- [ ] MQ-135: R0 calibration in fresh air (if used)

## 6. Video takes (clock visible, one continuous take each)

- [ ] Reading moving from sensor to dashboard in real time
- [ ] Rule firing the fan (smoke or breath near the sensor)
- [ ] Wireshark showing TLS on 8883 and a rejected client
- [ ] Wi-Fi off for one minute, back on, no data lost
- [ ] Architecture walkthrough with the hardware in shot

## 7. Before leaving the lab

- [ ] Export data: `influx query` CSV or Grafana "Inspect > Data"
- [ ] Copy pcaps, Nmap output, logs, screenshots to the laptop
- [ ] Commit evidence (no keys, no `.env`)
