HazeGuard Campus, NET 3054 Group 5
Security evidence index (collected 17 Dec 2026)
Gateway: MacBook M3, 172.20.10.6. Node 1: 172.20.10.2. Node 2: 172.20.10.3.

01_before  (plain MQTT on 1883, no login)
  01_before_nmap.png / .txt                1883 open (mosquitto 2.0.23), 3000 Grafana, 5000/7000 AirPlay
  02_before_wireshark_plain_mqtt.png   MQTT publish packets with the JSON readable in the clear
  03_before_sub_no_password.png        mosquitto_sub with no password reads every topic
  04_before_attacker_fan_1.mp4         attacker sends a fan command and the board reacts
  04_before_attacker_fan_2.mp4         second clip of the same attack
  04_before_attacker_setup_photo.jpg   lab setup during the attack

02_hardening
  05a_mac_airplay_off.png              AirPlay Receiver and Handoff off
  05b_mac_sharing_off.png              every Sharing service off
  05c_mac_firewall_on.png              macOS firewall active
  06a_node1_tls_connected.txt          node 1 Serial Monitor: 172.20.10.6:8883, broker connected
  06b_node2_tls_online_serial.png      node 2 Serial Monitor online with USE_TLS in the sketch
  06c_node2_tls_broker_connected.png   node 2 boot log: TLS 8883 mode, broker connected
  07_tls_sub_gateway_cert.png          data only readable with CA + gateway certificate on 8883

03_after  (TLS on 8883 with client certificates and an ACL)
  08_after_nmap.png / .txt                 only 3000 and 8883 (ssl/secure-mqtt) open; 1883, 5000, 7000 gone
  09_after_wireshark_tls_only.png      port 8883 traffic is TLS Application Data only
  10a_attack_plain_1883_refused.png    plain publish to 1883: Connection refused
  10b_attacks_rejected_and_broker_log.png
                                       no certificate and rogue certificate both dropped;
                                       broker log shows "peer did not return a certificate"
                                       and "certificate verify failed"
  11_broker_log.txt                    broker and worker log: rejected certificates, ACL, fan rule
  12_acl_forged_command_blocked.png    node 1's certificate publishing to campus/node2/cmd;
                                       node 2 receives nothing and the fan stays off

04_tests_and_photos
  14_dashboard_latency_140ms_lost_0.png    end-to-end latency 140 ms, messages lost 0
  14b_dashboard_pm25_temp_hum_charts.png   PM2.5, temperature and humidity charts
  16a..16e_power_*.jpg/.mp4                   node 1 135 mA; node 2 190 mA fan off, about 280 mA fan on
  18_dashboard_both_online_latency_19ms.png  both nodes online over TLS, 19 ms latency, 0 lost
  13a..13g_outage_*.png                    broker down 14:31:38 to 14:37:18 (5 min 40 s); node 2 queued
                                           about 70 readings, flushed on reconnect; no gap, 0 lost
  19_node2_recalibrated_fan_rule_off.png   R0 = 11.520, CO2 back near 400, rule turns fan off
  15a_pm25.csv, 15b_co2.csv, 15c_humidity.csv, 15d_temperature.csv  Grafana exports 14:16 to 14:46, one reading
                                           every 5 s, continuous through the 14:31 to 14:37 outage
  20_dashboard_charts_and_fan_rule_timeline.png  all charts plus fan ON/OFF timeline from the rule
  17_node1_photo_1..3.png                  node 1 hardware (GP2Y1014 dust sensor, DHT22)
  17_node2_photo_1..4.png                  node 2 hardware (MQ-135, fan, LED)

Not in this folder
  09_after.pcapng (48 MB) is kept with the submission files, not in Git.
  Private keys and certificates (security/certs) are never committed.
  Power measured on a Keysight E36313A at 5.00 V: see 16a to 16e.
