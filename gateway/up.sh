#!/usr/bin/env bash
# Starts the HazeGuard gateway stack.
#   ./up.sh plain   broker on 1883 without TLS (only for the "before" evidence)
#   ./up.sh tls     broker on 8883 with client certificates and ACLs (final system)
#   ./up.sh down    stop everything (data volumes are kept)
#   ./up.sh logs    follow broker and worker logs
set -euo pipefail
cd "$(dirname "$0")"

MODE="${1:-}"
compose() { docker compose -f docker-compose.yml -f "compose.$MODE.yml" "$@"; }

case "$MODE" in
  down) docker compose -f docker-compose.yml -f compose.tls.yml down; exit 0 ;;
  logs) docker compose -f docker-compose.yml -f compose.tls.yml logs -f mosquitto worker; exit 0 ;;
  plain|tls) ;;
  *) echo "usage: ./up.sh plain|tls|down|logs"; exit 1 ;;
esac

# No default passwords: refuse to start until .env is filled in
if [[ ! -f .env ]]; then
  echo "Copy .env.example to .env and set your own values first."; exit 1
fi
if grep -qE "^[^#]*change-me" .env; then
  echo "Refusing to start: .env still contains change-me values."; exit 1
fi

if [[ "$MODE" == tls ]]; then
  C=../security/certs
  for f in ca.crt server.crt server.key gateway.crt gateway.key; do
    [[ -f "$C/$f" ]] || { echo "Missing $C/$f. Run security/make_certs.sh <broker-ip> first."; exit 1; }
  done
  SUDO=""; [[ $EUID -ne 0 && "$(uname)" == Linux ]] && SUDO=sudo
  $SUDO rm -rf data/broker-certs data/worker-certs
  mkdir -p data/broker-certs data/worker-certs
  cp "$C"/{ca.crt,server.crt,server.key} data/broker-certs/
  cp "$C"/{ca.crt,gateway.crt,gateway.key} data/worker-certs/
  if [[ "$(uname)" == Linux ]]; then
    # Keys readable only by the container users (mosquitto uid 1883, worker uid 10001)
    $SUDO chown -R 1883:1883 data/broker-certs
    $SUDO chown -R 10001:10001 data/worker-certs
    $SUDO chmod 600 data/broker-certs/server.key data/worker-certs/gateway.key
  else
    # Docker Desktop (Windows/macOS) cannot map file owners into containers.
    # Fine on a laptop for development; the Pi uses the strict branch above.
    chmod 644 data/broker-certs/server.key data/worker-certs/gateway.key
  fi
fi

# Recreate the broker so the old listener's port mapping goes away
compose up -d --build --remove-orphans --force-recreate mosquitto worker
compose up -d influxdb grafana
compose ps
echo
echo "Grafana: http://localhost:3000"
