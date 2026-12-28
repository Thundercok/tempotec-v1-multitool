# name: Watch the line
# about: Notes when the Internet drops, for how long
# Runs until you stop it. Keeps its notes in the file deck/line.txt.
LOG=$DECK/line.txt
down=0
echo "Watching. Leave it on overnight."
echo "$(date '+%d.%m %H:%M') watching" >> "$LOG"
while :; do
  if ping -c 1 -W 3 1.1.1.1 > /dev/null 2>&1 || ping -c 1 -W 3 8.8.8.8 > /dev/null 2>&1; then
    if [ $down -gt 0 ]; then
      s=$(($(date +%s) - down))
      echo "$(date '+%H:%M') back after ${s} s" | tee -a "$LOG"
      down=0
    fi
  elif [ $down -eq 0 ]; then
    down=$(date +%s)
    echo "$(date '+%d.%m %H:%M') DOWN" | tee -a "$LOG"
  fi
  sleep 10
done
