import pandas as pd
from influxdb import InfluxDBClient

# Configuration de la connexion (InfluxDB interne dockerisé)
HOST = (
    "localhost"  # Ou l'adresse IP / nom du conteneur Docker si nécessaire
)
PORT = 8086
DATABASE = "iot"  # Remplacez par le nom de votre base InfluxDB

# Liste de vos tables (measurements)
measurements = [
    "brood_temp",
    "foraging_activity",
    "humidity",
    "motion",
    "nectar_gain",
    "outdoor_rain",
    "outdoor_temperature",
    "outdoor_wind",
    "population",
    "power",
    "presence",
    "swarm",
    "weight",
]

# Connexion au client InfluxDB
client = InfluxDBClient(host=HOST, port=PORT, database=DATABASE)

all_data = []

# Parcours de chaque table pour récupérer les données
for measurement in measurements:
  print(f"Extraction de la table : {measurement}...")
  try:
    # Requête pour récupérer le time, le tag hive_id et le champ value
    query = f"SELECT hive_id, value FROM {measurement}"
    result = client.query(query)
    points = list(result.get_points())

    for point in points:
      all_data.append({
          "timestamp": point.get("time"),
          "hive_id": point.get("hive_id"),
          "value": point.get("value"),
          "parameter": measurement,
      })
  except Exception as e:
    print(f"Erreur lors de la récupération de {measurement}: {e}")

# Création d'un DataFrame Pandas
df = pd.DataFrame(all_data)

if not df.empty:
  # S'assure de l'ordre exact des colonnes demandé
  df = df[["timestamp", "hive_id", "value", "parameter"]]

  # Export en CSV en remplaçant les valeurs manquantes par 'null'
  output_file = "hive_export_by_measurement.csv"
  df.to_csv(output_file, index=False, na_rep="null")

  print(f"\nExport réussi ! Fichier enregistré sous : {output_file}")
else:
  print("Aucune donnée trouvée dans les tables spécifiées.")