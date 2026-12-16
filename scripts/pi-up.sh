#!/usr/bin/env bash
# Start the BeeSense backend stack on a 64-bit Raspberry Pi.
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(dirname -- "$SCRIPT_DIR")"
cd "$PROJECT_DIR"

if [[ "$(uname -m)" != "aarch64" ]]; then
  echo "BeeSense Pi deployment requires a 64-bit OS (aarch64)." >&2
  exit 1
fi

if ! command -v docker >/dev/null 2>&1; then
  echo "Docker Engine is not installed. Install Docker Engine and the Compose plugin, then rerun this script." >&2
  echo "See https://docs.docker.com/engine/install/debian/ for 64-bit Raspberry Pi OS." >&2
  exit 1
fi

if ! sudo systemctl cat docker.service >/dev/null 2>&1; then
  echo "docker.service is missing. Install Docker Engine (the Docker CLI alone is not enough), then rerun this script." >&2
  echo "See https://docs.docker.com/engine/install/debian/ for 64-bit Raspberry Pi OS." >&2
  exit 1
fi

if ! sudo docker compose version >/dev/null 2>&1; then
  echo "Docker Compose plugin is missing. Install docker-compose-plugin, then rerun this script." >&2
  exit 1
fi

sudo systemctl enable --now docker
sudo docker compose up -d --build

echo "Compose services:"
sudo docker compose ps
echo "Pi LAN addresses: $(hostname -I)"
echo "MQTT:     port 1883"
echo "Node-RED: http://<pi-ip>:1880"
echo "Grafana:  http://<pi-ip>:3000 (admin / admin)"
