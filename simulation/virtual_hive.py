#!/usr/bin/env python3
"""
Simulateur MQTT d'une ruche virtuelle.

Variables d'environnement :
  MQTT_URL       mqtt://localhost:1883
  HIVE_ID        identifiant unique (défaut: hive-sim-<suffixe aléatoire>)
  RATE_HZ        fréquence de publication (défaut: 1 message/s)
  SIM_DAY_SECONDS durée d'un jour simulé en secondes (défaut: 86400)
  SEASON         spring | summer | autumn | winter (défaut: summer)
  SWARM_CHANCE   probabilité de base d'essaimage par heure simulée (défaut: 0.015)

Dépendance : pip install "paho-mqtt>=2.0"
"""

import json
import math
import os
import random
import signal
import time
import uuid
from urllib.parse import urlparse
import paho.mqtt.client as mqtt


MQTT_URL = os.getenv("MQTT_URL", "mqtt://localhost:1883")
HIVE_ID = os.getenv("HIVE_ID", "hive-sim-" + uuid.uuid4().hex[:8])
RATE_HZ = max(0.05, float(os.getenv("RATE_HZ", "1")))
SIM_DAY_SECONDS = max(60.0, float(os.getenv("SIM_DAY_SECONDS", "86400")))
SEASON = os.getenv("SEASON", "summer").lower()
SWARM_CHANCE = max(0.0, float(os.getenv("SWARM_CHANCE", "0.015")))

TOPICS = {
    "root": f"hive/{HIVE_ID}",
    "status": f"hive/{HIVE_ID}/sim/status",
    "cmd": f"hive/{HIVE_ID}/cmd/#",
}
SENSORS = {
    "brood_temp": ("temperatureC", "C"),
    "humidity": ("humidityPct", "%"),
    "weight": ("weightKg", "kg"),
    "nectar_gain": ("nectarGainKg", "kg/s"),
    "population": ("population", "bees"),
    "foraging_activity": ("foragingActivity", "ratio"),
    "swarm": ("swarm", "bool"),
}

SEASON_FACTOR = {
    "spring": 0.85,
    "summer": 1.0,
    "autumn": 0.45,
    "winter": 0.08,
}.get(SEASON, 1.0)

rng = random.Random()


class VirtualHive:
    """Modèle simplifié de la dynamique d'une colonie."""

    def __init__(self):
        self.started_at = time.time()
        self.seq = 0

        # Variables physiques initiales
        self.temperature = 34.5       # température interne du couvain, °C
        self.humidity = 58.0          # humidité relative, %
        self.weight_kg = 38.0         # masse totale estimée de la ruche
        self.nectar_kg = 4.0          # réserves de nectar estimées
        self.population = 35000       # nombre approximatif d'abeilles
        self.activity = 0.25          # activité des butineuses, 0..1

        # Dérives lentes et événements
        self.temp_drift = 0.0
        self.humidity_drift = 0.0
        self.fault = None
        self.fault_until = 0.0
        self.swarm_active = False
        self.swarm_until = 0.0
        self.last_swarm = -1e9
        self.paused = False

    def simulated_clock(self, now):
        elapsed = now - self.started_at
        day_fraction = (elapsed % SIM_DAY_SECONDS) / SIM_DAY_SECONDS
        hour = day_fraction * 24.0
        return day_fraction, hour

    @staticmethod
    def clamp(value, low, high):
        return max(low, min(high, value))

    def update(self, now):
        dt = max(0.0, min(5.0, now - getattr(self, "_last_update", now)))
        self._last_update = now
        day_fraction, hour = self.simulated_clock(now)

        # Cycle journalier : activité et température montent pendant la journée.
        daylight = max(0.0, math.sin(math.pi * (hour - 6.0) / 12.0))
        daylight = self.clamp(daylight, 0.0, 1.0)
        target_activity = daylight * SEASON_FACTOR
        self.activity += (target_activity - self.activity) * min(1.0, dt / 45.0)

        # Dérive lente + bruit aléatoire des capteurs et du microclimat.
        self.temp_drift += rng.uniform(-0.002, 0.002) * max(dt, 0.1)
        self.humidity_drift += rng.uniform(-0.003, 0.003) * max(dt, 0.1)
        self.temp_drift = self.clamp(self.temp_drift, -1.5, 1.5)
        self.humidity_drift = self.clamp(self.humidity_drift, -5.0, 5.0)

        target_temp = 34.5 + 0.8 * daylight + self.temp_drift
        if self.fault == "ventilation":
            target_temp += 3.5
        if self.fault == "chauffe":
            target_temp += 6.0
        self.temperature += (target_temp - self.temperature) * min(1.0, dt / 90.0)
        self.temperature += rng.gauss(0, 0.035)

        target_humidity = 58.0 - 5.0 * daylight + self.humidity_drift
        self.humidity += (target_humidity - self.humidity) * min(1.0, dt / 120.0)
        self.humidity += rng.gauss(0, 0.12)

        # Apport de nectar : uniquement le jour, modulé par la saison et l'activité.
        # Gain moyen maximal indicatif : environ 0,25 kg par jour simulé.
        nectar_gain_rate = (0.25 / SIM_DAY_SECONDS) * daylight * SEASON_FACTOR
        nectar_gain = nectar_gain_rate * dt * rng.uniform(0.65, 1.35)
        self.nectar_kg += nectar_gain
        self.weight_kg += nectar_gain

        # Consommation des réserves et poids pendant toute la journée.
        consumption = (0.035 / SIM_DAY_SECONDS) * dt
        self.nectar_kg = max(0.0, self.nectar_kg - consumption)
        self.weight_kg = max(15.0, self.weight_kg - consumption * 0.7)

        # Essaim : événement bref, moins probable en hiver et limité dans le temps.
        hours_since_swarm = (now - self.last_swarm) / (SIM_DAY_SECONDS / 24.0)
        swarm_probability = SWARM_CHANCE * SEASON_FACTOR * (0.4 + self.activity)
        if (not self.swarm_active and hours_since_swarm > 72
                and rng.random() < swarm_probability * max(dt, 0.1) / 3600.0):
            self.swarm_active = True
            self.swarm_until = now + min(180.0, SIM_DAY_SECONDS * 0.02)
            self.last_swarm = now
            departing = int(self.population * rng.uniform(0.25, 0.45))
            self.population -= departing
            self.weight_kg = max(15.0, self.weight_kg - departing * 0.00008)
            print(f"[{HIVE_ID}] Essaimage : départ estimé de {departing} abeilles")

        if self.swarm_active and now >= self.swarm_until:
            self.swarm_active = False

        # Pannes aléatoires : capteur, ventilation ou alimentation.
        if self.fault and now >= self.fault_until:
            print(f"[{HIVE_ID}] Fin de panne : {self.fault}")
            self.fault = None
        if not self.fault and rng.random() < 0.00002 * max(dt, 0.1):
            self.fault = rng.choice(["capteur_temperature", "ventilation", "chauffe"])
            self.fault_until = now + rng.uniform(30.0, 180.0)
            print(f"[{HIVE_ID}] Panne simulée : {self.fault}")

        # Une panne de capteur produit une lecture aberrante, sans détruire l'état réel.
        measured_temp = self.temperature
        measured_humidity = self.humidity
        if self.fault == "capteur_temperature":
            measured_temp += rng.choice([-1, 1]) * rng.uniform(4, 9)

        self.seq += 1
        return {
            "simulatedHour": round(hour, 2),
            "season": SEASON,
            "temperatureC": round(measured_temp, 2),
            "humidityPct": round(self.clamp(measured_humidity, 0, 100), 1),
            "weightKg": round(self.weight_kg + rng.gauss(0, 0.015), 3),
            "nectarKg": round(self.nectar_kg, 3),
            "nectarGainKg": round(nectar_gain, 6),
            "population": self.population,
            "foragingActivity": round(self.clamp(self.activity + rng.gauss(0, 0.015), 0, 1), 3),
            "daylightFactor": round(daylight, 3),
            "swarm": self.swarm_active,
            "fault": self.fault,
            "paused": self.paused,
        }

    def command(self, msg):
        action = msg.get("action")
        if action == "pause":
            self.paused = True
        elif action == "resume":
            self.paused = False
        elif action == "trigger_swarm" and not self.swarm_active:
            self.swarm_active = True
            self.swarm_until = time.time() + 60
            self.last_swarm = time.time()
            departing = int(self.population * 0.3)
            self.population -= departing
        elif action == "inject_fault":
            fault = msg.get("fault", "ventilation")
            if fault in {"capteur_temperature", "ventilation", "chauffe"}:
                self.fault = fault
                self.fault_until = time.time() + max(1, float(msg.get("duration", 60)))
        elif action == "clear_fault":
            self.fault = None
            self.fault_until = 0
        elif action == "set_season":
            print("La saison est définie au démarrage via SEASON ; redémarrer pour la modifier.")


hive = VirtualHive()
parsed = urlparse(MQTT_URL)
if parsed.scheme not in ("mqtt", "tcp", "mqtts", "ssl"):
    raise SystemExit(f"Schéma MQTT non pris en charge : {parsed.scheme}")
port = parsed.port or (8883 if parsed.scheme in ("mqtts", "ssl") else 1883)

client = mqtt.Client(
    mqtt.CallbackAPIVersion.VERSION2,
    client_id=HIVE_ID,
    protocol=mqtt.MQTTv311,
)
client.will_set(
    TOPICS["status"],
    "offline",
    qos=1,
    retain=True,
)


def on_connect(client, userdata, flags, reason_code, properties):
    if reason_code == 0:
        print(f"[{HIVE_ID}] connecté à {MQTT_URL} ; publication sous {TOPICS['root']}/<sensor>/state")
        client.publish(
            TOPICS["status"],
            "online",
            qos=1,
            retain=True,
        )
        client.subscribe(TOPICS["cmd"], qos=1)


def on_message(client, userdata, msg):
    try:
        payload = json.loads(msg.payload.decode("utf-8"))
        payload.setdefault("action", msg.topic.rsplit("/", 1)[-1])
        hive.command(payload)
        print(f"[{HIVE_ID}] commande reçue : {payload}")
    except (ValueError, UnicodeDecodeError) as exc:
        print(f"[{HIVE_ID}] commande ignorée : {exc}")


client.on_connect = on_connect
client.on_message = on_message
client.connect(parsed.hostname or "localhost", port, keepalive=30)
client.loop_start()

running = True


def stop(signum=None, frame=None):
    global running
    running = False


signal.signal(signal.SIGINT, stop)
signal.signal(signal.SIGTERM, stop)

try:
    interval = 1.0 / RATE_HZ
    while running:
        started = time.monotonic()
        if not hive.paused and client.is_connected():
            state = hive.update(time.time())
            ts = time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())
            for sensor, (field, unit) in SENSORS.items():
                value = int(state[field]) if isinstance(state[field], bool) else state[field]
                payload = {"ts": ts, "value": value, "unit": unit, "source": "sim"}
                client.publish(f"{TOPICS['root']}/{sensor}/state", json.dumps(payload), qos=1)
        remaining = interval - (time.monotonic() - started)
        if remaining > 0:
            time.sleep(remaining)
finally:
    client.publish(
        TOPICS["status"],
        "offline",
        qos=1,
        retain=True,
    )
    client.loop_stop()
    client.disconnect()
    print(f"[{HIVE_ID}] simulateur arrêté")
