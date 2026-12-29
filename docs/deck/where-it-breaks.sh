# name: Where it breaks
# about: Wi-Fi, router or Internet?
# Tries each step on the way out and says which one is the first to fail.
ok() { echo "ok    $1"; }
no() { echo "NO    $1"; echo; echo "$2"; exit 1; }
[ "$(cat /sys/class/net/wlan0/carrier 2>/dev/null)" = 1 ] && ok "Wi-Fi" || no "Wi-Fi" "The V1 is on no network."
ip=$(ip -4 addr show wlan0 | awk '/inet /{print $2; exit}')
[ -n "$ip" ] && ok "Address ${ip%/*}" || no "Address" "The router gives none out. Restart it."
gw=$(ip route | awk '/^default/{print $3; exit}')
[ -n "$gw" ] || no "Router" "The network has no way out."
ping -c 2 -W 2 "$gw" > /dev/null 2>&1 && ok "Router $gw" || no "Router $gw" "The router does not answer: weak signal, or it hangs."
ping -c 2 -W 3 1.1.1.1 > /dev/null 2>&1 && ok "Internet" || no "Internet" "The house is fine. The line outside is down."
nslookup example.com > /dev/null 2>&1 && ok "Names" || no "Names" "The line works, looking up names does not (DNS)."
echo
ping -c 5 -W 2 1.1.1.1 | awk -F'[ =/]+' '/time=/{for(i=1;i<=NF;i++) if($i=="time") print "      " $(i+1) " ms"}'
echo "All of it works."
