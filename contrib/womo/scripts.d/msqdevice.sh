#!/bin/bash

COMMAND="$1"
ADDRESS="$2"
MQTTURL="$3"
VALUE="$5"       # selected device (one of CHOICES), on 'switch' only

CMD="/usr/local/bin/msq.device"

CHOICES=$(ip -o link show | awk -F': ' '{print $2}' | grep -v -E '^(lo|eth|en)' | paste -sd, -)
DEVICE=$(${CMD})

if [[ "${COMMAND}" == "switch" && -n "${VALUE}" ]]; then
   if [[ "${VALUE}" != "${DEVICE}" ]]; then
      ${CMD} -s "${VALUE}" > /dev/null
   fi
elif [[ "${COMMAND}" == "toggle" ]]; then
   if [[ "${DEVICE}" == "wlan0" ]]; then
      ${CMD} -s "usb0" > /dev/null
   elif [[ "${DEVICE}" == "usb0" ]]; then
      ${CMD} -s "wwan0" > /dev/null
   else
      ${CMD} -s "wlan0" > /dev/null
   fi
fi

DEVICE=$(${CMD})
RESULT="{ \"type\":\"SC\",\"address\":${ADDRESS},\"kind\":\"text\",\"text\":\"${DEVICE}\",\"choices\":\"${CHOICES}\"}"
echo -n "${RESULT}"

if [[ "${COMMAND}" != "init" ]]; then
   mosquitto_pub -L "${MQTTURL}" -m "${RESULT}"
fi
