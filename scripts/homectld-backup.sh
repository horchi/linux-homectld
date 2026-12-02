#!/bin/bash

set -o pipefail

LC_ALL=C.UTF-8
RESULT=0

HOST=`hostname`
DATE=`date +%Y%m%d`

BACKUP_DIR="/root/backup/${DATE}"
DUMP_DIR="${BACKUP_DIR}/dumps"

mkdir -p ${DUMP_DIR}

TABLES=`MYSQL_PWD=homectl mysql -N -u homectl homectl -e "show tables"`

if [ $? -ne 0 ] || [ -z "${TABLES}" ]; then
   echo "Error: Can't get table list, skipping database backup" >&2
   RESULT=1
fi

for table in ${TABLES}; do
   echo "backup table ${table}"

   if ! MYSQL_PWD=homectl mysqldump --opt -u homectl homectl ${table} | gzip > "${DUMP_DIR}/${table}-dump.sql.gz"; then
      echo "Error: Backup of table ${table} failed" >&2
      rm -f "${DUMP_DIR}/${table}-dump.sql.gz"
      RESULT=1
   fi
done

FILES="/etc/default/bmsmqtt \
/etc/default/fwpn \
/etc/default/i2cmqtt \
/etc/default/logitechmediaserver \
/etc/default/minisatip \
/etc/default/mopeka2mqtt \
/etc/default/openvpn \
/etc/default/squeezelite \
/etc/default/thetford2mqtt \
/etc/default/vdr \
/etc/default/victronmqtt \
/etc/default/votromqtt \
/etc/default/w1mqtt \
/etc/udev/rules.d/99-usbftdi.rules \
/root/source/linux-homectld/Make.user \
/usr/src/linux-homectld/Make.user"

EXISTING_FILES=""

for f in ${FILES}; do
   [ -f "${f}" ] && EXISTING_FILES="${EXISTING_FILES} ${f}"
done

if [ -n "${EXISTING_FILES}" ]; then
   echo "backup config files ${EXISTING_FILES} .."
   tar -czf "${BACKUP_DIR}/config.tgz" ${EXISTING_FILES} 2> >(grep -v "Removing leading" >&2)
else
   echo "no config files found, skipping config.tgz"
fi

echo "backup user images .."
tar -czf "${BACKUP_DIR}/user-images.tgz" "/var/lib/homectld/img/user/" 2> >(grep -v "Removing leading" >&2)

echo "backup etc .."
tar -czf "${BACKUP_DIR}/etc.tgz" "/etc" 2> >(grep -v "Removing leading" >&2)

echo "backup package list .."
dpkg --get-selections | grep install > "${BACKUP_DIR}/packages.txt"

exit ${RESULT}
