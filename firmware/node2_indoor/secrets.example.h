// Copy this file to secrets.h in the same folder, then fill in your values.
// secrets.h is listed in .gitignore, so it never goes to GitHub.
#pragma once

// Your phone hotspot. Exact name and password, capitals and spaces included.
// The hotspot must be 2.4 GHz with mobile data on (the node gets the time online).
#define WIFI_SSID     "YourHotspotName"
#define WIFI_PASSWORD "YourHotspotPassword"

// The Raspberry Pi's IP address (on the Pi run: hostname -I)
#define MQTT_HOST     "192.168.0.0"

// 0 = plain MQTT on port 1883, only for the "before hardening" evidence
// 1 = MQTT over TLS on port 8883 with this node's certificate (final system)
//     needs certs.h, made by security/certs_to_firmware.sh
#define USE_TLS 0
