# name: Who is home
# about: Machines on this Wi-Fi, new ones marked
# Asks every address of the network once, then compares with the last time.
SEEN=$DECK/.seen
ip=$(ip -4 addr show wlan0 | awk '/inet /{split($2,a,"/"); print a[1]; exit}')
[ -n "$ip" ] || { echo "No Wi-Fi address yet"; exit 1; }
net=${ip%.*}
echo "You: $ip"
echo "Looking, about 10 s..."
i=1
while [ $i -lt 255 ]; do
  ping -c 1 -W 1 $net.$i > /dev/null 2>&1 &
  i=$((i + 1))
  [ $((i % 32)) -eq 0 ] && wait
done
wait
touch "$SEEN"
n=0
awk 'NR > 1 && $3 != "0x0" && $4 != "00:00:00:00:00:00" {print $4, $1}' /proc/net/arp | sort > /tmp/deck.now
echo
while read -r mac addr; do
  n=$((n + 1))
  if grep -qi "$mac" "$SEEN"; then mark=" "; else mark="NEW"; echo "$mac" >> "$SEEN"; fi
  printf '%-15s %-3s ..%s\n' "$addr" "$mark" "${mac#*:*:*:}"
done < /tmp/deck.now
rm -f /tmp/deck.now
echo
echo "$n machines answer"
