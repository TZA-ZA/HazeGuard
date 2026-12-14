#!/usr/bin/env bash
# Creates the HazeGuard PKI in security/certs/:
#   ca.crt / ca.key           our own certificate authority
#   server.crt / server.key   the broker, valid for the Pi's IP and hostnames
#                             (the IP is also listed as a DNS name, because some
#                             ESP32 TLS versions only match DNS names)
#   node1, node2, gateway     one client certificate per device (CN = MQTT username for the ACL)
#   rogue.crt / rogue.key     signed by a different CA, used to show the broker rejecting it
#
# Usage: ./make_certs.sh <broker-ip> [extra-hostname]
# Run it again with a new IP if the Pi's address changes; the CA is kept.

set -euo pipefail

BROKER_IP="${1:?usage: ./make_certs.sh <broker-ip> [extra-hostname]}"
EXTRA_HOST="${2:-hazeguard-gw}"
DAYS=825
OUT="$(cd "$(dirname "$0")" && pwd)/certs"
mkdir -p "$OUT"
cd "$OUT"

if [[ ! -f ca.key ]]; then
  echo "== creating CA"
  openssl ecparam -name prime256v1 -genkey -noout -out ca.key
  openssl req -x509 -new -key ca.key -sha256 -days 3650 \
    -subj "/O=HazeGuard Campus/CN=HazeGuard Root CA" -out ca.crt
else
  echo "== reusing existing CA"
fi

sign() {  # name, extensions file
  openssl x509 -req -in "$1.csr" -CA ca.crt -CAkey ca.key -CAcreateserial \
    -days "$DAYS" -sha256 -extfile "$2" -out "$1.crt" 2>/dev/null
  rm -f "$1.csr" "$2"
}

echo "== server certificate for $BROKER_IP"
openssl ecparam -name prime256v1 -genkey -noout -out server.key
openssl req -new -key server.key -subj "/O=HazeGuard Campus/CN=$BROKER_IP" -out server.csr
cat > server.ext <<EOF
basicConstraints=CA:FALSE
keyUsage=digitalSignature,keyEncipherment
extendedKeyUsage=serverAuth
subjectAltName=IP:$BROKER_IP,DNS:$BROKER_IP,IP:127.0.0.1,DNS:localhost,DNS:mosquitto,DNS:$EXTRA_HOST,DNS:$EXTRA_HOST.local
EOF
sign server server.ext

for client in node1 node2 gateway; do
  echo "== client certificate: $client"
  openssl ecparam -name prime256v1 -genkey -noout -out "$client.key"
  openssl req -new -key "$client.key" -subj "/O=HazeGuard Campus/CN=$client" -out "$client.csr"
  printf 'basicConstraints=CA:FALSE\nkeyUsage=digitalSignature\nextendedKeyUsage=clientAuth\n' > "$client.ext"
  sign "$client" "$client.ext"
done

echo "== rogue client (different CA, for the rejection demo)"
openssl ecparam -name prime256v1 -genkey -noout -out rogue-ca.key
openssl req -x509 -new -key rogue-ca.key -sha256 -days 30 -subj "/CN=Rogue CA" -out rogue-ca.crt
openssl ecparam -name prime256v1 -genkey -noout -out rogue.key
openssl req -new -key rogue.key -subj "/CN=node1" -out rogue.csr
openssl x509 -req -in rogue.csr -CA rogue-ca.crt -CAkey rogue-ca.key -CAcreateserial \
  -days 30 -sha256 -out rogue.crt 2>/dev/null
rm -f rogue.csr

chmod 600 ./*.key
chmod 644 ./*.crt
echo
echo "Done. Files in $OUT"
openssl x509 -in server.crt -noout -ext subjectAltName 2>/dev/null || true
