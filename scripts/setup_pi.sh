#!/usr/bin/env bash
# One-time setup for the HazeGuard gateway on Raspberry Pi OS Lite (64-bit, Bookworm).
# Run from the repo folder on the Pi:
#
#   sudo STATIC_IP=192.168.43.10/24 ROUTER=192.168.43.1 ./scripts/setup_pi.sh
#
# Find the right values first with:  ip -4 addr show wlan0  and  ip route
# Leave STATIC_IP out to keep DHCP. Set it last on the day, because the
# SSH session drops when the address changes.
# QUICK=1 skips the full system upgrade (it can take 20+ minutes on a
# phone hotspot). Run it again later without QUICK to upgrade.

set -euo pipefail

[[ $EUID -eq 0 ]] || { echo "Run with sudo"; exit 1; }
PI_USER="${SUDO_USER:-$(logname)}"
STATIC_IP="${STATIC_IP:-}"
ROUTER="${ROUTER:-}"
QUICK="${QUICK:-0}"

step() { echo; echo "==== $*"; }

step "Hostname"
hostnamectl set-hostname hazeguard-gw
sed -i 's/127.0.1.1.*/127.0.1.1\thazeguard-gw/' /etc/hosts

step "System updates"
apt-get update
if [[ "$QUICK" != 1 ]]; then apt-get -y full-upgrade; else echo "QUICK=1: skipping full-upgrade"; fi
apt-get -y install ca-certificates curl gnupg git ufw nmap tcpdump mosquitto-clients

step "Docker (official Debian repository)"
if ! command -v docker >/dev/null; then
  install -m 0755 -d /etc/apt/keyrings
  curl -fsSL https://download.docker.com/linux/debian/gpg -o /etc/apt/keyrings/docker.asc
  chmod a+r /etc/apt/keyrings/docker.asc
  . /etc/os-release
  echo "deb [arch=$(dpkg --print-architecture) signed-by=/etc/apt/keyrings/docker.asc] https://download.docker.com/linux/debian $VERSION_CODENAME stable" \
    > /etc/apt/sources.list.d/docker.list
  apt-get update
  apt-get -y install docker-ce docker-ce-cli containerd.io docker-buildx-plugin docker-compose-plugin
fi
usermod -aG docker "$PI_USER"
systemctl enable --now docker

step "SSH hardening"
mkdir -p /etc/ssh/sshd_config.d
{
  echo "PermitRootLogin no"
  echo "X11Forwarding no"
  echo "MaxAuthTries 3"
  # Only turn passwords off once a key is installed, so we cannot lock ourselves out
  if [[ -s "/home/$PI_USER/.ssh/authorized_keys" ]]; then
    echo "PasswordAuthentication no"
    echo "KbdInteractiveAuthentication no"
  fi
} > /etc/ssh/sshd_config.d/10-hazeguard.conf
if [[ ! -s "/home/$PI_USER/.ssh/authorized_keys" ]]; then
  echo "WARNING: no SSH key for $PI_USER yet. Password login stays on. Add a key and run this again."
fi
systemctl restart ssh

step "Disable services the gateway does not need"
for svc in bluetooth hciuart avahi-daemon avahi-daemon.socket cups cups-browsed triggerhappy ModemManager; do
  if systemctl list-unit-files | grep -q "^$svc"; then
    systemctl disable --now "$svc" 2>/dev/null || true
    echo "disabled $svc"
  fi
done

step "Firewall"
# Note: ports published by Docker skip ufw rules, so the compose files only
# publish what we want reachable (Grafana 3000, broker 8883; InfluxDB is on localhost).
ufw --force reset
ufw default deny incoming
ufw default allow outgoing
ufw allow 22/tcp comment "SSH"
ufw allow 3000/tcp comment "Grafana"
ufw allow 8883/tcp comment "MQTT over TLS"
ufw --force enable
ufw status verbose

if [[ -n "$STATIC_IP" ]]; then
  step "Static IP $STATIC_IP on the current Wi-Fi connection"
  CON="$(nmcli -t -f NAME,DEVICE connection show --active | awk -F: '$2=="wlan0"{print $1}')"
  [[ -n "$CON" ]] || { echo "No active Wi-Fi connection on wlan0"; exit 1; }
  [[ -n "$ROUTER" ]] || { echo "Set ROUTER too, for example ROUTER=192.168.43.1"; exit 1; }
  nmcli connection modify "$CON" ipv4.method manual ipv4.addresses "$STATIC_IP" \
    ipv4.gateway "$ROUTER" ipv4.dns "$ROUTER 1.1.1.1"
  echo "Applying. Your SSH session will drop; reconnect to ${STATIC_IP%/*}."
  nmcli connection up "$CON" &
fi

step "Done"
echo "Log out and back in (docker group), then:"
echo "  cd gateway && cp .env.example .env && nano .env"
echo "  ./up.sh plain     # before-hardening evidence"
echo "  ../security/make_certs.sh <pi-ip> && ./up.sh tls"
