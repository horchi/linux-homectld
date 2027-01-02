#! /bin/bash
#
# tv-cec.sh - script sensor (switch) of homectld: control the TV at the HDMI port of this host by CEC
#
#  One sensor per function, clone the sensor in the IO setup for further functions:
#    power  - switch the TV on / off, shows the power state (default)
#    source - on: switch the TV to the input of this host (and the TV on if needed), off: back to
#             the TV program. Shows whether this host is the active source
#    key    - push button, a click sends the key 'key' of the remote control. The names are the ui-cmd
#             of cec-ctl, e.g. select, up, down, left, right, back, device-root-menu, channel-up,
#             volume-up, mute. Which keys are accepted depends on the TV (many ignore the volume keys)
#
#  HDMI-CEC is a standard of all vendors, it must be enabled at the TV (Samsung: Anynet+, LG: SimpLink, Sony: Bravia Sync).
#  Needs the package 'v4l-utils' (cec-ctl) and 'jq'.
#
#  Parameters:
#    1 - command {init|start|stop|toggle|status}
#    2 - address
#    3 - MQTT url (answer topic)
#    4 - json arguments (optional), e.g. { "function": "key", "key": "back" }
#
# ---------------------------------------------------------------------------------------------------

COMMAND="$1"
ADDRESS="$2"
MQTTURL="$3"
JARGS="$4"

LOGGER="logger -t tv-cec"
MAXWAIT=11                     # [s] homectld kills the script after 15 seconds

export HOME=/var/lib/homectld

FUNCTION=$(jq -r '.function // empty' <<< "${JARGS}" 2>/dev/null)
FUNCTION="${FUNCTION:-power}"

if [[ "${COMMAND}" == "init" ]]; then
   case "${FUNCTION}" in
      source) SYMBOL="mdi:mdi-video-input-hdmi";  SYMBOLON="mdi:mdi-video-input-hdmi" ;;
      key)    SYMBOL="mdi:mdi-remote-tv";         SYMBOLON="mdi:mdi-remote-tv" ;;
      *)      SYMBOL="mdi:mdi-television-off";    SYMBOLON="mdi:mdi-television" ;;
   esac

   jq -n -c --argjson address "${ADDRESS}" --arg symbol "${SYMBOL}" --arg symbolOn "${SYMBOLON}" '{
      type: "SC",
      address: $address,
      kind: "status",
      valid: true,
      value: false,
      parameter: {
         cloneable: true,
         symbol: $symbol,
         symbolOn: $symbolOn,
         options: {
            note: "function: power, source or key (optional, default: power)\nkey: key of the remote control for function key, e.g. select, up, down, left, right, back, device-root-menu, channel-up\ndevice: CEC device (optional, default: /dev/cec0)",
            example: { function: "key", key: "back" }
         }
      }
   }'
   exit 0
fi

DEVICE=$(jq -r '.device // empty' <<< "${JARGS}" 2>/dev/null)
DEVICE="${DEVICE:-/dev/cec0}"
KEY=$(jq -r '.key // empty' <<< "${JARGS}" 2>/dev/null)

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

# on, standby, to-on, to-standby or empty (no answer, the TV skips single requests while switching)

powerState()
{
   local state i

   for i in 1 2 3; do
      prepare
      state=$(cec -s --to 0 --give-device-power-status | sed -n 's/.*pwr-state: *\([a-z-]*\).*/\1/p' | head -1)
      [[ -n "${state}" ]] && break
      sleep 0.5
   done

   echo "${state}"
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

   local count=0

   while (( SECONDS < MAXWAIT )); do
      sleep 1
      POWER=$(powerState)
      [[ "${POWER}" == "$1" ]] && return

      # the TV ignores the command for some seconds after it was switched off, repeat it

      if [[ "$1" == "on" && "${POWER}" == "standby" ]] && (( ++count % 3 == 0 )); then
         cec -s --to 0 --image-view-on > /dev/null
      fi
   done

   ${LOGGER} "TV didn't report '$1' in time, last state '${POWER}'"
}

physAddr()
{
   cec | sed -n 's/.*Physical Address *: *\([0-9a-f.]*\).*/\1/p' | head -1
}

# The active source answers the request. If it's this host nobody else answers (timeout).
# Repeat it after a transmit error (busy bus while switching).

isSource()
{
   local answer i

   isOn "${POWER}" || return 1

   for i in 1 2 3; do
      answer=$(cec -s --to 15 --request-active-source)
      grep -q "phys-addr:" <<< "${answer}" && return 1
      grep -q "Tx, OK, Rx, Timeout" <<< "${answer}" && return 0
      sleep 0.5
   done

   return 1
}

power()
{
   case "${COMMAND}" in
      start)  switchTo on "${POWER}" ;;
      stop)   switchTo standby "${POWER}" ;;
      toggle) if isOn "${POWER}"; then switchTo standby "${POWER}"; else switchTo on "${POWER}"; fi ;;
   esac

   isOn "${POWER}" && STATE="true"
}

hostSource()
{
   local target="${COMMAND}"

   if [[ "${target}" == "toggle" ]]; then
      isSource && target="stop" || target="start"
   fi

   if [[ "${target}" == "start" ]]; then
      switchTo on "${POWER}"
      cec -s --to 15 --active-source phys-addr="$(physAddr)" > /dev/null
      sleep 1
   elif [[ "${target}" == "stop" ]] && isOn "${POWER}"; then
      cec -s --to 0 --inactive-source phys-addr="$(physAddr)" > /dev/null
      sleep 2
   fi

   isSource && STATE="true"
}

key()
{
   [[ "${COMMAND}" == "start" || "${COMMAND}" == "toggle" ]] || return

   if [[ -z "${KEY}" ]]; then
      ${LOGGER} "argument 'key' missing, call with '{ \"function\": \"key\", \"key\": \"back\" }'"
      return
   fi

   # cec-ctl sends 'select' for unknown names

   if ! cec-ctl --help-all 2>&1 | grep -qE "^ +${KEY} \(0x[0-9a-f]+\)"; then
      ${LOGGER} "unknown key '${KEY}'"
      return
   fi

   prepare
   cec -s --to 0 --user-control-pressed ui-cmd="${KEY}" > /dev/null || ${LOGGER} "sending key '${KEY}' failed"
   cec -s --to 0 --user-control-released > /dev/null
}

case "${COMMAND}" in
   start|stop|toggle|status) ;;
   *) echo "Usage: {init|start|stop|toggle|status}"; exit 1 ;;
esac

STATE="false"

if [[ ! -c "${DEVICE}" ]] || ! command -v cec-ctl > /dev/null; then
   ${LOGGER} "'${DEVICE}' or cec-ctl (package v4l-utils) not found"
else
   [[ "${FUNCTION}" != "key" ]] && POWER=$(powerState)

   case "${FUNCTION}" in
      power)  power ;;
      source) hostSource ;;
      key)    key ;;
      *)      ${LOGGER} "unknown function '${FUNCTION}'" ;;
   esac
fi

mosquitto_pub --quiet -L "${MQTTURL}" -m "{ \"type\":\"SC\",\"address\":${ADDRESS},\"kind\":\"status\",\"state\":${STATE} }"

exit 0
