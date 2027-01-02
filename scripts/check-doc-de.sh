#!/bin/bash
# -----------------------------------------------------------------------------
# check-doc-de.sh - check if the german help pages (doc/de) are up to date
#
#  The last line of a translation holds the git hash of the english page it was
#  translated from: <!-- en: <hash> -->
#
#  check-doc-de.sh                    list the missing / outdated translations
#  check-doc-de.sh --update <name>..  store the actual hash (after translating),
#                                     e.g. --update webif.md
# -----------------------------------------------------------------------------

cd "$(dirname "$0")/.." || exit 1

source_of()
{
   if [ "$1" = "README.md" ]; then echo "README.md"; else echo "doc/$1"; fi
}

if [ "$1" = "--update" ]; then
   shift

   for name in "$@"; do
      de="doc/de/$name"
      en="$(source_of "$name")"

      if [ ! -f "$de" ] || [ ! -f "$en" ]; then
         echo "'$name' not found"
         exit 1
      fi

      sed -i '/^<!-- en: [0-9a-f]* -->$/d' "$de"
      echo "<!-- en: $(git hash-object "$en") -->" >> "$de"
      echo "$de updated"
   done

   exit 0
fi

outdated=0

for en in README.md doc/*.md; do
   name="$(basename "$en")"
   de="doc/de/$name"

   if [ ! -f "$de" ]; then
      echo "missing:  $de"
   elif ! grep -q "^<!-- en: $(git hash-object "$en") -->$" "$de"; then
      echo "outdated: $de"
      outdated=1
   fi
done

exit $outdated
