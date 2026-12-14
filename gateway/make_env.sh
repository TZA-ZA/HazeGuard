#!/usr/bin/env bash
# Creates gateway/.env from .env.example with random passwords and token,
# so no default password is ever used. Prints the Grafana login at the end.
# Usage: ./make_env.sh   (refuses to overwrite an existing .env)

set -euo pipefail
cd "$(dirname "$0")"

if [[ -f .env ]]; then
  echo ".env already exists. Delete it first if you really want new passwords."
  grep -E '^GRAFANA_ADMIN_(USER|PASSWORD)=' .env
  exit 0
fi

INFLUX_PASSWORD="$(openssl rand -hex 12)"
INFLUX_TOKEN="$(openssl rand -hex 32)"
GRAFANA_PASSWORD="$(openssl rand -hex 8)"

sed -e "s/^INFLUX_PASSWORD=.*/INFLUX_PASSWORD=$INFLUX_PASSWORD/" \
    -e "s/^INFLUX_TOKEN=.*/INFLUX_TOKEN=$INFLUX_TOKEN/" \
    -e "s/^GRAFANA_ADMIN_PASSWORD=.*/GRAFANA_ADMIN_PASSWORD=$GRAFANA_PASSWORD/" \
    .env.example > .env
chmod 600 .env

echo "Wrote .env with new random passwords."
echo "Grafana login (write this down):"
grep -E '^GRAFANA_ADMIN_(USER|PASSWORD)=' .env
