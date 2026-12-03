#!/bin/bash

set -o pipefail

LC_ALL=C.UTF-8
RESULT=0

HOST=`hostname`
DATE=`date +%Y%m%d`

usage()
{
   echo "Usage: `basename $0` [-d] [-h] [<directory>]"
   echo "   <directory>  target directory of the backup (default: current directory)"
   echo "   -d           backup into a sub directory per day (<directory>/YYYYMMDD)"
   echo "   -h, --help   show this help"
}

PER_DAY=0

if [ "$1" == "--help" ]; then
   usage
   exit 0
fi

while getopts "dh" opt; do
   case ${opt} in
      d) PER_DAY=1 ;;
      h) usage; exit 0 ;;
      *) usage >&2; exit 1 ;;
   esac
done

shift $((OPTIND - 1))

if [ $# -gt 1 ]; then
   usage >&2
   exit 1
fi

BACKUP_DIR="${1:-`pwd`}"

if [ ${PER_DAY} -eq 1 ]; then
   BACKUP_DIR="${BACKUP_DIR}/${DATE}"
fi

DUMP_DIR="${BACKUP_DIR}/dumps"

if ! mkdir -p "${DUMP_DIR}"; then
   echo "Error: Can't create directory '${DUMP_DIR}'" >&2
   exit 1
fi

echo "backup to '${BACKUP_DIR}'"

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
