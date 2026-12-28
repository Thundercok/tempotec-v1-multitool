# name: Double songs
# about: The same file twice? Only lists them
# Same size first, then the same content. Deletes nothing.
CARD=${DECK%/deck}
cd "$CARD" || exit 1
echo "Reading the card..."
find . -type f \( -iname '*.flac' -o -iname '*.mp3' -o -iname '*.wav' \) -exec ls -l {} + 2>/dev/null |
  awk '{s=$5; $1=$2=$3=$4=$5=$6=$7=$8=""; sub(/^ +/,""); print s "\t" $0}' | sort -n |
  awk -F'\t' '$1==p {if(!d) print l; print; d=1; p=$1; l=$0; next} {d=0; p=$1; l=$0}' > /tmp/deck.same
n=$(wc -l < /tmp/deck.same)
echo "$n of the same size, comparing..."
cut -f2- /tmp/deck.same | while IFS= read -r f; do
  printf '%s\t%s\n' "$(head -c 2000000 "$f" | md5sum | cut -c1-32)" "$f"
done | sort | awk -F'\t' '$1==p {if(!d) {print ""; print l} print $2; d=1; next} {d=0; p=$1; l=$2}'
rm -f /tmp/deck.same
echo
echo "That is all."
