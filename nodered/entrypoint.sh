#!/bin/sh
# First start only: give Node-RED the course flow (the image ships a placeholder flow).
# Later starts keep whatever you deployed. To get the course flow back: docker compose down -v
if [ ! -f /data/.course-flow-installed ]; then
  cp /usr/src/node-red/seed/flows.json /data/flows.json
  touch /data/.course-flow-installed
  echo "Installed the course flow in /data/flows.json"
fi
# No "Enable update notifications" dialog and no welcome tour in the editor.
[ -f /data/settings.js ] || cp /usr/src/node-red/node_modules/node-red/settings.js /data/settings.js
sed -i -e 's#^\([[:space:]]*\)// enabled: true,#\1enabled: false,#' -e 's#^\([[:space:]]*\)//tours: false,#\1tours: false,#' /data/settings.js
exec ./entrypoint.sh
