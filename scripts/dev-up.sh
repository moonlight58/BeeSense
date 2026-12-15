#!/usr/bin/env bash
# Start BeeSense networking and the full local stack. The boards must be flashed;
# they can be powered before or after this script and connect automatically.
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(dirname -- "$SCRIPT_DIR")"
cd "$PROJECT_DIR"

sudo systemctl start docker
if ! nmcli -t -f NAME connection show --active | grep -Fxq IoTLab; then
  nmcli connection up IoTLab >/dev/null
fi
sudo iptables -C DOCKER-USER -i wlan0 -j ACCEPT 2>/dev/null \
  || sudo iptables -I DOCKER-USER -i wlan0 -j ACCEPT
sudo iptables -C DOCKER-USER -o wlan0 -m conntrack --ctstate RELATED,ESTABLISHED -j ACCEPT 2>/dev/null \
  || sudo iptables -I DOCKER-USER -o wlan0 -m conntrack --ctstate RELATED,ESTABLISHED -j ACCEPT

# Older setup instructions used a standalone container named "mosquitto".
# Stop it so the Compose-managed broker can bind port 1883; keep the container
# intact so it can still be restarted manually if needed.
if docker ps --format '{{.Names}}' | grep -Fxq mosquitto; then
  docker stop mosquitto >/dev/null
fi

docker compose up -d --build

echo "Compose services:"
docker compose ps
echo "AP:     $(nmcli -t -f NAME connection show --active | grep -x IoTLab || echo DOWN)"
echo "MQTT:   localhost:1883"
echo "MQTT monitor (from project root): docker compose exec mosquitto mosquitto_sub -t 'hive/#' -v"
echo "Node-RED: http://localhost:1880"
echo "Grafana:  http://localhost:3000 (admin / admin)"
echo "Now power the flashed ESP32 and Nano 33 IoT boards."
