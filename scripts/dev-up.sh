#!/usr/bin/env bash
# Bring up the BeeSense dev network: Docker, broker, Wi-Fi AP, forwarding rules.
set -e
sudo systemctl start docker
docker start mosquitto >/dev/null 2>&1 || true
nmcli connection up IoTLab >/dev/null 2>&1 || true
sudo iptables -C DOCKER-USER -i wlan0 -j ACCEPT 2>/dev/null \
  || sudo iptables -I DOCKER-USER -i wlan0 -j ACCEPT
sudo iptables -C DOCKER-USER -o wlan0 -m conntrack --ctstate RELATED,ESTABLISHED -j ACCEPT 2>/dev/null \
  || sudo iptables -I DOCKER-USER -o wlan0 -m conntrack --ctstate RELATED,ESTABLISHED -j ACCEPT
echo "Broker: $(docker ps --filter name=mosquitto --format '{{.Status}}')"
echo "AP:     $(nmcli -t -f NAME connection show --active | grep -x IoTLab || echo DOWN)"
