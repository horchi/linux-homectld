#! /bin/bash
#
# tv-power-cec.sh - script sensor (switch) of homectld: TV power via HDMI-CEC
#
#  Switches the TV connected to the HDMI port of this host on / off and shows its power state.
#  HDMI-CEC must be enabled at the TV (Samsung: Anynet+, LG: SimpLink, Sony: Bravia Sync).
#  Needs the package 'v4l-utils' (cec-ctl) and 'jq'.
#
#  Parameters:
#    1 - command {init|start|stop|toggle|status}
#    2 - address
#    3 - MQTT url (answer topic)
#    4 - json arguments (optional), e.g. { "device": "/dev/cec0" }
#
# ---------------------------------------------------------------------------------------------------

COMMAND="$1"
ADDRESS="$2"
MQTTURL="$3"
JARGS="$4"

LOGGER="logger -t tv-power-cec"
MAXWAIT=11                     # [s] homectld kills the script after 15 seconds

export HOME=/var/lib/homectld

if [[ "${COMMAND}" == "init" ]]; then
   jq -n -c --argjson address "${ADDRESS}" '{
      type: "SC",
      address: $address,
      kind: "status",
      valid: true,
      value: false,
      parameter: {
         cloneable: true,
         symbol: "mdi:mdi-television-off",
         symbolOn: "mdi:mdi-television",
         options: {
            note: "device: CEC device (optional, default: /dev/cec0)",
            example: { device: "/dev/cec0" }
         }
      }
   }'
   exit 0
fi

DEVICE=$(jq -r '.device // empty' <<< "${JARGS}" 2>/dev/null)
DEVICE="${DEVICE:-/dev/cec0}"

cec()
{
   timeout 3 cec-ctl -d "${DEVICE}" "$@" 2>&1
}

# The adapter loses its physical address (f.f.f.f) each time the TV is switched on or off and some
# drivers don't get it back by themselves. Without it the TV ignores the commands, therefore
# let the kernel probe the HDMI connector again and register at the CEC bus if needed.

prepare()
{
   local info card id c

   info=$(cec)

   if grep -q "Physical Address *: f.f.f.f" <<< "${info}"; then
      read -r card id < <(sed -n 's/.*DRM Connector Info *: card \([0-9]*\), connector \([0-9]*\).*/\1 \2/p' <<< "${info}")

      for c in /sys/class/drm/card"${card}"-*; do
         if [[ -n "${id}" && "$(cat "${c}/connector_id" 2>/dev/null)" == "${id}" ]]; then
            echo detect > "${c}/status"
            sleep 1
         fi
      done

      info=$(cec)
   fi

   if grep -q "Logical Address Mask *: 0x0000" <<< "${info}"; then
      cec -s --playback -o "$(hostname -s | cut -c1-14)" > /dev/null
   fi
}

# on, standby, to-on, to-standby or empty (no answer)

powerState()
{
   prepare
   cec -s --to 0 --give-device-power-status | sed -n 's/.*pwr-state: *\([a-z-]*\).*/\1/p' | head -1
}

isOn()
{
   [[ "$1" == "on" || "$1" == "to-on" ]]
}

# $1 - on|standby, $2 - actual state

switchTo()
{
   if [[ "$1" == "on" ]]; then
      isOn "$2" && return
      cec -s --to 0 --image-view-on > /dev/null
   else
      [[ "$2" == "standby" || "$2" == "to-standby" ]] && return
      cec -s --to 0 --standby > /dev/null
   fi

   while (( SECONDS < MAXWAIT )); do
      sleep 1
      POWER=$(powerState)
      [[ "${POWER}" == "$1" ]] && return
   done

   ${LOGGER} "TV didn't report '$1' in time, last state '${POWER}'"
}

if [[ ! -c "${DEVICE}" ]] || ! command -v cec-ctl > /dev/null; then
   ${LOGGER} "'${DEVICE}' or cec-ctl (package v4l-utils) not found"
   POWER=""
else
   POWER=$(powerState)

   case "${COMMAND}" in
      start)  switchTo on "${POWER}" ;;
      stop)   switchTo standby "${POWER}" ;;
      toggle) if isOn "${POWER}"; then switchTo standby "${POWER}"; else switchTo on "${POWER}"; fi ;;
      status) ;;
      *)      echo "Usage: {init|start|stop|toggle|status}"; exit 1 ;;
   esac
fi

isOn "${POWER}" && STATE="true" || STATE="false"

mosquitto_pub --quiet -L "${MQTTURL}" -m "{ \"type\":\"SC\",\"address\":${ADDRESS},\"kind\":\"status\",\"state\":${STATE} }"

exit 0
