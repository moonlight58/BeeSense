FROM nodered/node-red:4.1
# The InfluxDB nodes are installed in the image, so they survive a fresh /data volume
RUN cd /usr/src/node-red && npm install --omit=dev node-red-contrib-influxdb@0.7.0
# Ready-made flow (MQTT -> InfluxDB, fan rule, pipeline stats). Copied only when /data is empty.
COPY --chown=node-red:node-red flows.json /usr/src/node-red/seed/flows.json
COPY --chown=node-red:node-red entrypoint.sh /usr/src/node-red/seed/entrypoint.sh
ENTRYPOINT ["/bin/sh", "/usr/src/node-red/seed/entrypoint.sh"]
