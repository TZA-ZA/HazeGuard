#!/usr/bin/env bash
# Runs the Mosquitto command-line clients (mosquitto_sub, mosquitto_pub) from
# the official Docker image, so nothing extra has to be installed on a Mac.
# The certificates in security/certs are available inside as the current folder.
#
#   bash scripts/mq.sh mosquitto_sub -h <broker-ip> -t '#' -v
#   bash scripts/mq.sh mosquitto_pub -h <broker-ip> -p 8883 --cafile ca.crt ... 

set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$ROOT/security/certs"
exec docker run --rm -it -v "$ROOT/security/certs:/certs:ro" -w /certs eclipse-mosquitto:2.0 "$@"
