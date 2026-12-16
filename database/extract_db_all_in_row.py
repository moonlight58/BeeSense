import pandas as pd
from influxdb import InfluxDBClient

# --- CONFIGURATION ---
HOST = 'localhost'       # IP ou nom du conteneur Docker (ex: 'localhost' ou 'influxdb')
PORT = 8086
DB_NAME = 'iot'     # Placez le nom de votre base de données dans InfluxDB

# Liste de toutes vos tables (mesures)
measurements = [
    'brood_temp', 'foraging_activity', 'humidity', 'motion', 
    'nectar_gain', 'outdoor_rain', 'outdoor_temperature', 
    'outdoor_wind', 'population', 'power', 'presence', 
    'swarm', 'weight'
]

# Connexion à InfluxDB (sans token/org car version 1.x / interne)
client = InfluxDBClient(host=HOST, port=PORT)
client.switch_database(DB_NAME)

dfs = []

print("Récupération des données depuis InfluxDB...")

# 1. Récupération et transformation de chaque mesure sous forme de DataFrame Pandas
for meas in measurements:
    query = f'SELECT hive_id, value FROM "{meas}"'
    result = client.query(query)
    points = list(result.get_points())
    
    if points:
        df = pd.DataFrame(points)
        # Renomme la colonne 'value' par le nom de la table pour l'entête du CSV
        df = df.rename(columns={'value': meas})
        dfs.append(df)
    else:
        print(f"Attention : Aucune donnée trouvée pour la table '{meas}'")

if dfs:
    # 2. Fusion de tous les DataFrames sur 'time' et 'hive_id' (Outer join pour garder toutes les lignes)
    merged_df = dfs[0]
    for df in dfs[1:]:
        merged_df = pd.merge(merged_df, df, on=['time', 'hive_id'], how='outer')
    
    # 3. Réorganisation des colonnes pour avoir time, hive_id, puis les différentes mesures
    existing_measurements = [m for m in measurements if m in merged_df.columns]
    cols = ['time', 'hive_id'] + existing_measurements
    merged_df = merged_df[cols]
    
    # Tri chronologique
    merged_df = merged_df.sort_values('time')
    
    # 4. Export au format CSV en remplaçant les valeurs manquantes par 'null'
    output_filename = 'hive_export_in_row.csv'
    merged_df.to_csv(output_filename, index=False, sep=',', na_rep='null')
    
    print(f"Export terminé avec succès ! Fichier généré : {output_filename}")
else:
    print("Erreur : Aucune donnée n'a pu être récupérée des tables.")