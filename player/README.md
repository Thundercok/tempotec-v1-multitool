# V1 standalone player

Written in C for the V1, no Rockbox code. Plays FLAC, MP3, WAV and AIFF
(and CUE sheets) from the card. Settings go to internal flash
(`/usr/data/player`). The card is only written when you ask: Delete moves
a file to `.trash` on the card, and the Net Diag and Wi-Fi Radar exports
write `netdiag.txt` and `wifi_bssids.csv` there.

## Status (2027-01-01)

- **0.1.0-alpha.2 and later run on the V1** from `/usr/data/player/bin/player`, started by our
  own system (`docs/own-os.md`), which carries a spare copy.
- **Confirmed:** playback of FLAC and MP3 from the 256 GB exFAT card;
  USB DAC started, played to and stopped from its page (2026-12-30);
  the dated sections below say what was seen and how. The owner says the
  physical keys work (2026-12-10).
- **Not yet confirmed:** sound over a long session heard by the owner,
  card hot swap, CPU and RAM against HiBy, ratings and the other
  2027-01-02 listening screens.
- **Bluetooth headphones** (2026-12-25): Connect > Headphones, see
  `docs/bt-headphones.md`. Not tried with real headphones yet.
- **Not in this version:** headphone-unplug pause (see
  `docs/hardware.md`). (EQ filters came on 2026-12-13, below.)
- Device checklist for this cut: [docs/device-proof.md](../docs/device-proof.md).
- `player --ctl reread` drops the tag cache and reads every file again.
  A normal `rescan` still skips `stat` on a path already in the cache.

## 2026-12-29 (4): the Deck in five groups, Snoop log, USB DAC starts clean

On the V1 since 2026-12-30: the Deck, Computer, Scripts and Snoop log were opened there, and
USB DAC was started, played to and stopped from its page.

- **The Deck has five rows** instead of eighteen: Logins, Around you, Computer, Programs,
  Signals. A row says what goes on inside (`Woken 2 times`, a script that runs). Where the
  sections below say "Deck > Doom", it is Deck > Programs > Doom, and so on.
- **Put together:** Scripts and Ducky Script are one list, the V1's own first, then those
  that type on a computer; the V1 is a keyboard only once one of these is opened. This V1 is
  in Settings now.
- **Snoop log** (`snoop.c`, `snoop_ui.c`; Deck > Computer): was the sleeping Mac woken, when,
  for how long? Told from the USB link alone (`suspended` or `configured`), nothing on the
  Mac. Play starts it and the V1 goes dark; no pop-up and no automatic power off meanwhile.
  Macs wake by themselves too (2 to 9 s, four times in `pmset -g log` of 2026-12-22): under
  15 s is only counted, up to a minute is called short. It cannot tell who woke it, nor a
  pulled cable from a Mac that cut its port's power. **Not tried with a Mac that really
  sleeps**, so whether the V1 sees `suspended` then is still open.
- **USB DAC** lost 0.45 s of music just after each start (`docs/hardware.md`). What waited
  while the DAC opened is thrown away now, so the sound begins about half a second late but
  whole. Counted on the V1: nothing missing in 30 minutes, nor after four fresh starts.
- **Rows with a second line** in the Deck, its groups and Lists: what is inside a group, or
  what the row is for. Snoop log says "Woken" before "Asleep".

## 2027-01-02: ratings, listening controls, card file actions

Tested on a computer only, **not yet on the V1**.

- Music lists show a breadcrumb above the rows. Returning to a folder, artist,
  album or other music list restores its cursor and scroll position. The last
  music screen is restored on startup; a last song waits for Play to resume.
- **Settings → Compact lists** switches music lists to one line per row.
  **Settings → Pinned settings** opens the quick list. Hold Play on a setting
  to pin or unpin it; press Play to change its value.
- The library shares repeated tags in memory. Scanning yields between batches
  during playback, and battery status is checked less often with the screen off.
- To render the actual 240×320 music screens on a host, run
  `python3 tools/render_listening_preview.py /path/to/output` from `player/`.
  This needs a C compiler, make, ffmpeg and Pillow. It creates temporary silent
  tracks and writes PNG previews without requiring a V1.
- **Sound → Adaptive Loudness** offers Off, Gentle and Standard. It adds
  bass and a little treble relative to the midrange as the volume falls.
  Changes ramp over 180 ms. It stacks with the EQ preset and Dynamic EQ.
  Headroom is reserved by reducing overall digital gain, so enabling it can
  sound quieter. Volume is a relative estimate, not a measurement of ear SPL.
  Off is the default.
- **Sound → Dynamic EQ** offers Off, Gentle and Medium. It reduces strong
  bass, presence and treble bands using linked stereo detection. Changes fade
  over 40 ms; Off is the default. The fixed bands are centered at 85 Hz,
  3.2 kHz and 8 kHz. This is not a peak limiter; EQ boosts can still clip.
- In Now Playing, hold Play to open Controls, then change **View** to
  **Focus** for a large title, elapsed and remaining time, and the next songs.
  Controls reopen at the last selected row during the session.
- On an added queue song, hold Play and choose **Reorder added songs**.
  Use Prev/Next to move it and Play or Back to keep the new order.
  Clearing added songs asks for confirmation and leaves the playing list intact.
- **Sound → Crossfade** blends songs across folders for 1, 2 or 3 seconds.
  It is off by default. Songs in the same folder or with the same album tag
  stay gapless. Different sample rates, or a failed buffer allocation, fall
  back to the normal transition.
- **Rate song** is in the hold-Play menu on a song and in Now Playing's
  Controls. Ratings from 1 to 5 are saved on the V1. **Music → Lists →
  Rated songs** shows the highest ratings first.
- Shuffle now spreads artists across the next few songs where the library
  allows it.
- **Settings → Readability** enables larger list text, higher contrast, or
  both. Now Playing and list footers show the available key actions.
- On battery, the visualizer slows after five seconds without a key press.
  Audio buffering grows at high sample rates and when crossfade needs it.
- **This V1 → Card**: hold Play for Card Actions (copy, move, rename, trash).
  See [docs/card-file-actions.md](../docs/card-file-actions.md).
- **Deck → Signals → IR Blaster → AV scenes** sends a short built-in sequence.
  See [docs/ir-scenes.md](../docs/ir-scenes.md).

## 2026-12-30 (2): USB DAC and BT DAC alike, one pass over the sound

Tested on a computer only, **not yet on the V1**.

- **A computer sees "TempoTec V1"** as its sound output while USB DAC is on, no longer
  "composite-adb" (`v1-usbdac`; the old name comes back with it off). Needs the new script
  on the V1 too, not only the player.
- **BT DAC** is the same page as USB DAC, for a phone, and says that Back stops it.
- **Only what is known:** Cable and Laptop Diag leave out what the other side did not tell.
  Passkey says once what Back does; the choices of Mac Control are a line each; Sound has
  headings, and Fade is among how it sounds; Wi-Fi says once that it is looking.
- **USB DAC does less for each frame**: Rewind and the level meters come from one pass
  (`rw_feed`), and 16 and 24 bits are rounded without 64-bit sums, for all music. About 40
  MIPS instructions a frame instead of 90, counted from the compiler's output; what it saves
  on the V1 is not measured. An even sound no longer makes the meters flicker.
- **With the screen off, or a list on it, the engine no longer works for the spectrum**
  (`vis_look`, `vis_loud`): only how loud the song is, from every eighth frame, for the shape
  of the progress line. No 16-bit copy either, unless a browser listens. The spectrum itself
  lost its three divisions a frame.
- **Text is cut only when its ink does not fit** (`gfx_text_ink`): one pixel of empty room
  after the last letter used to cost three letters. A run of every screen that logs each cut
  found no words of our own cut, only long song and file names.
- With the screen off, USB is looked at every 2 s instead of every second.
- **The bottom line says what Play does**: every page was opened and Play pressed by a
  program, and the picture compared with the line. Headphones and Throw to TV were wrong.
- Where the time goes with the screen off, on a Mac: nearly all of it is FLAC decoding; the
  loudness for the progress line is 0.4 %.
- **On or off is a switch everywhere**: Tag Watch, Signal Gen, the Profiler's sound and Mac
  Control too. Home shows the computer's two levels while USB DAC plays (the bars there stood
  still). Cable says "Connected" and "A USB device", not the kernel's words.
- `tests/run_ui.sh`: the pretended sound runs three times faster, about half the time in all; and it
  waits for things to happen, not for so many seconds (six runs, three at once, on a Mac at
  a load of 137).

## 2026-12-29 (3): Doom, Live lab, Wi-Fi sound; faster drawing, lists with headings

On the V1 since 2026-12-29; each page was opened there. Nobody has listened to the sound yet.

- **Doom** (`../doom`, `guest.c`): Deck > Doom gives the screen, the keys and the jack to a
  program of its own and takes them back when it ends or falls over. The song goes on where
  it was.
- **Live lab** (`lab_ui.c`, `../lab`): `sh lab/live.sh FILE.c` on the Mac builds a C program
  each time it is saved; with Deck > Live lab open it runs on the V1 1.0 to 1.5 s later. Hold
  Back ends it. A mistake is told on the Mac and the old one stays; a crash leaves the player
  as it was.
- **Wi-Fi sound** (`air.c`, `air_ui.c`): every packet on the Wi-Fi's channel is a short note:
  routers low, phones and computers high, near is loud. Play hears only one of them. Only
  kind, level and a hashed sender number are looked at. In one room: 3 routers, 5 devices,
  40 packets a second; 4% CPU. 2.4 GHz and one channel only. How it sounds nobody has heard.
- **Measured on the V1:** a screen is drawn in 1.29 ms instead of 2.15 (mean of 186), the
  panel then takes 16.75 ms whatever is done. The spectrum costs 0.75 ms instead of 1.27 and
  moves 20 times a second instead of 9.
- **Looks:** the lists behind Home have headings; Home shows the time large, and the day; what
  is on or off is a switch; a setting with several values shows how many there are and which
  one it is at; the volume is a wedge of steps; the bars of the music are blocks. A list of 30
  or more names has its letters at the right (1127 artists). Menus, messages and switches
  move into place. With the bars moving the whole player takes 10% CPU on the V1.

## 2026-12-29 (2): the Deck: logins, scripts, deleted files, Rewind

Tools is now called **Deck**. On the V1 since 2026-12-29. Seen there: the network address, a
script run to its end, Rewind (25 s of a tone, whole), hold Back with the sound on, the glide,
and the Mac taking the V1 as a keyboard. **Not seen yet:** a code typed into a real login, the
safe, deleted files from a real stick (nor whether the V1 gives a stick enough power), a TV.

- **The V1 asks for a network address** (`netaddr.c`, busybox `udhcpc`). Until now it only
  joined the Wi-Fi, so the listen link, Throw to TV and Wake a PC could not work on it.
- **2FA Vault logs in over the cable** (`keysafe.c`, `usbkey.c`): `logins.txt` on the card,
  each Play types the next step (user and password, then the code). A code that ends in 4 s
  is not typed, the next one is. The V1 is a keyboard only while the page is open and 20 s
  after. Hold Play: a QR, or keep the logins
  on the V1 (`safe.c`), without a lock. More: `docs/deck/README.md`.
- **Passkey** (`passkey.c`, `ctap.c`, `p256.c`): the V1 is a FIDO2 security key on the cable
  while the page is open and 20 s after. A site asks, the V1 shows its whole name, Play says
  yes. The passkeys (up to 32) are kept beside the logins, without a lock: who has the V1
  can use them. ES256 only, no PIN, no old U2F. **Used on 2026-12-29
  with Safari 26.5**: a passkey made and a login with it, on a test page of our own, the
  signature checked there. No real site yet, and no other browser.
- **Rewind** (`rewind.c`): in USB DAC mode the last two minutes or so stay in memory; Play
  saves them to `Rewind` on the card as a WAV, with no gap. Back stops USB DAC now.
- **Scripts** (`deck.c`): `.sh` files in `deck` on the card, their words on the screen. Four to
  begin with in `docs/deck/`.
- **Recover files** (`recover.c`): deleted photos, PDFs, documents and videos from a USB stick,
  copied to the card. The stick is only read; it looks where FAT and exFAT say room is free,
  and leaves out what is in pieces. Names do not come back.
- The marked row or card glides to its new place (`glide_step`) on every page, at 50 frames a
  second where the V1 can. The pictures of quiet pages are smooth.
- Ducky Script switches the keyboard on by itself, and holds each key 25 ms: macOS drops a
  shorter press.

## 2026-12-29: USB DAC, Throw to TV, Wake a PC, and one set of rules for every screen

Tested on a computer only, **not yet on the V1** (the USB DAC pump ran there as a
program of its own, `docs/hardware.md`). Where the sections below say otherwise
about rows, volume and messages, this one is right.

- **USB DAC** (Connect, and the pop-up when a cable goes in): the computer plays, the
  V1 sounds (`usbdac.c`, `firmware/tools/device/v1-usbdac`). Pick "TempoTec V1" in
  the computer's sound settings. The volume is the player's own and is set before the
  DAC opens; the engine writes it only while it plays a song, so the pump does it here.
  Back stops it, hold Back goes Home and leaves it on. While it is on, songs, tones,
  Bluetooth and USB storage say "Stop USB DAC first". The simulated screen is gone.
  While it plays, the screen shows left and right on a 60 dB scale, the rate, the volume,
  dropouts and what Rewind holds. A computer that sends only zeros for 2 s reads
  "Silence", not "Playing": the cable works then, and the cause is on the computer.
- **Throw to TV** (Connect): finds TVs and speakers on the Wi-Fi (UPnP/DLNA) and has one
  play the listen link of `cast.h`; the V1 sounds too. On its page the volume keys are
  the TV's. A song at another sample rate ends the stream, so it is thrown again, three
  times at most. The search only takes addresses of the local network. No real TV has
  been tried.
- **Wake a PC** (Tools): sends the wake-up packet and says when the computer answers.
  Computers that are on show by themselves, Play keeps one; or `wake.txt` on the card,
  one a line: `Name | AA:BB:CC:DD:EE:FF | 192.168.1.10`. Wake-on-LAN has to be on in
  that computer.
- Both wait for the network on a thread of their own (`room_ui.c`, `roomctl.c`).
- **The rules**, measured on every test picture by `tests/check_layout.py`:
  - title block 36 high, then a line of grey capitals (what the page holds, or what the
    marked row is for) and where the cursor is; names keep their own letters
  - the clock and the battery on the same pixels everywhere, Home and Now Playing too
  - one-line rows 28 high, two-line rows 39, facts 22, headings 16, the first card at
    y 62 and rows 6 under it; nothing outside x 12 to 228
  - › on every row that opens a page, on no other. The marked row no longer grows
  - the volume and messages stand in the bottom bar, so the title and clock stay
  - a page with nothing on it has its picture, what is missing and what to do, in the middle
- Search and the Wi-Fi password use the same field and the same strip of letters.
- A page slides in from its side in 110 ms, the title and the bottom bar stand still. If
  three frames take over 50 ms the player stops doing it (`TRANS_SLOW_MS`).

## 2026-12-26: cards behind Home, values both ways, Home on Power

On the V1 since 2026-12-26 (start-up seen, the rest checked on the
computer). Menu paths in the older
sections below are the old ones.

- Music, Sound, Connect, Settings and Tools are one column each (`hgroups[]`
  in `ui.c`, `GRP_LINE` is a line between two kinds), the way Prev / Next go:
  no grid, no pages. A row is a small picture (`icons.c`, 11 x 11), the name
  and what it holds now. The marked row grows (`draw_grow`): the picture twice
  as large and what the thing is for. No picture stands for two different
  things. There is no mini bar on these pages; the song is on Home.
- Twice as large means smoothed (`gfx_mask2x`, Scale2x), for pictures and for
  large text, so nothing is drawn in blocks next to the fine text.
- Now Playing is an ink panel over the song. The panel holds the state, the
  place in the list and the clock, and the view: bars, lyrics, cover
  (104 x 104) or waves. Under it the title in thin letters, twice as large when
  it fits on one line or two broken between words (`fit_title`; "(Remastered
  2011)" goes to the artist's line), then who, the time, the file or the play
  order, and what comes next. While the volume changes, the help bar shows it
  as a bar.
- The progress bar takes the shape of the song as it is heard (`trail_add`, 72
  slots, average loudness, also with the screen off). Nothing is read ahead:
  what was not heard yet is flat, and another song starts flat.
- Next / Prev held shows the time large and how far it went. A skip brings the
  new name in from that side. Lyrics get a taller panel and a small title.
- A setting with more than two values is changed in place: Play, then Prev /
  Next both ways, saved at once; Play or Back keeps it. Two values swap on
  Play. The same on Buttons and on the Equalizer's Preset.
- Tools > This V1 (was System Info, Storage and Hex / SHA): the processor and
  memory now, read every 2 s, and over the last two hours (the black box of
  `diag.h`), and rows for What happened (its events), Card, Programs and Machine,
  which has the disks and the power figures as its second and third page. The
  battery is in Settings only.
- Card lists a whole folder (up to 4096 entries, before 64, with names cut at 47
  bytes) and asks for the size of a file only when it shows. Play on a song
  starts it with its folder, as in Folders; hold Play has its bytes. A file of
  words up to 1 MB (what the tools save, lyrics, cue sheets) is shown as words, in
  pages, and Play swaps to the bytes. Of any other file the bytes; its SHA-256 is
  added up piece by piece when Play is pressed, at once under 1 MB.
- Search needs no accents and no signs (`fold.c`): NGOT finds "Ngọt", DONT finds
  "Don't". Before, 617 of the owner's 2568 titles could not be found as typed. A
  word typed must start a word. After the first letter only the letters that still
  find a song are on the strip; titles come before artists, artists before albums.
  Until a song is among the first four: 22 presses on average, 55 before (285
  songs of the owner's card).
- Search finds artists and albums too, before the songs: at most two artists and one
  album whose own name matches, with two songs or more (DEN: Đen, 40 songs). Play
  opens it, Back is the results; hold Play shuffles it or adds it to the queue. A
  song is then 24 presses away on average instead of 22.
- Off and on again, the music goes on with the list it was in, in the same shuffled
  order (`pl_save`, `pl_load`, file `playing`: a hash and a number per song, 52 KB
  for 2,468). Before, only the song was kept and its folder took the place of the
  list. Songs that left the card are passed over; during a song from the queue the
  place in the list is kept (`listpos`). Also after the card was lent to a computer.
- Play counts have no limit (`plays.c`; there was room for 500 songs). On the owner's
  V1 it was full: each song played for the first time took the place of the one
  before it, so 46 of the last 100 had no count, Unplayed went on offering them and
  Most played stood still. Those still in History get a count back at the first
  start. A play adds one line to the file `plays` instead of writing all of it.
- Two-line rows are 39 high (46 before): six on a page, and five instead of four
  while the bar of the song is there. Names begin at the margin. A number stands
  only where the order is the point (an album, a playlist, the queue, Most played);
  the mark of the song that plays, folders and "›" are at the right. FLAC is not
  said any more, other formats are.
- One weight of letters. Names were bold in some lists, thin in others, and the
  marked row had a bold of its own; now all of it is Galmuri11 as it is, and what
  matters shows by size and colour. The bold face is out of the program: 0.49 MB
  less, 11 %.
- After 30 s of quiet (pause, or the end of the list) the sound device of the jack
  is closed (`audio_close_music`); before, it stayed open for as long as the V1 was
  on. Play opens it and goes on from there. A tool that has it open keeps it. What
  this saves is not measured: the V1 has no current reading on battery.
- Measured on the V1 with a silent build (without the sound driver and the copy to
  the panel), FLAC 44.1 kHz: 4 % of the processor with
  the screen off, 4 % on a list, 6.5 % in Now Playing with bars; 0.2 % at rest. The
  owner's own log has 460 s for each percent of the battery, nearly all of it
  playing: about 13 hours.
- What is counted is a song everywhere; "track" is left for a number on an album,
  CUE sheets and ReplayGain.
- Lists by name put "Đen" at D and "Ánh" at A, not after Z; holding Next stops at
  those letters too.
- USB DAC left Connect and the USB pop-up, as it was a simulation (back since
  2026-12-29, for real).
- Start volume is in Sound, next to Max volume.
- Music > Lists has the four that make themselves: New songs, Unplayed, History,
  Most played (`GRP_LISTS`, a page behind a page: Back is Music). Favourites, the
  one made by hand, stays in Music.
- New songs has the newest 100. Unplayed has every song never played, mixed anew
  each time it opens; before, both stopped at the same 25 and did not say so.
- An artist with one album opens on the songs (on the owner's card 886 of 1059).
- A setting is on flash (`fsync`) before it replaces the old file.
- IR Blaster, Signal Gen, Modem and the Profiler's sounds borrow the jack: the
  song stops, the tool is heard, the song goes on where it was (`jack_take`,
  `jack_give`). Before, they asked to "stop playback first", which no key does.
- The volume keys are the volume on every screen (the Mac's controls are the one
  exception). Net Diag, Rescue ISO, USB Serial and New songs waited for them and
  never got them; what they did is in the menu of a held Play now.
- Own EQ files (AutoEQ / Equalizer APO text in the card's folder `EQ`): Equalizer
  in Controls goes Off, each file, the presets, the own bands, while the song
  plays (`sound_step`; up to 8 files, one that cannot be read is passed over). In
  the AutoEQ list Play uses a file and Play again turns it off; the list stays.
- A favourite is a heart everywhere; the star is Most played. "If paused" and "If
  playing" are now Auto off and Auto off, music.
- Power held for 1 s goes to Home from any screen, sent while it is still held
  (`ACT_HOME`, `go_home`). Each screen ends as Back ends it. One hold is enough
  from everywhere, also from Now Playing and through an open panel, menu or
  pop-up. On Home it is the song.
- Controls (hold Play in Now Playing; it was called Quick) holds everything
  about the song: Shuffle, Repeat, Queue, Favourite, Same album, Equalizer,
  Speed, Sleep timer, View, A-B repeat, Delete, and last (one Prev away) Back
  to list, which names the list the song was started from. It always opens on Shuffle, and
  one press of Play is the next value (Repeat: Off, All, This song), saved at
  once: hold Play, Play is shuffle. There is no edit state here. Prev / Next
  move and the volume keys are the volume, as on every other screen. A-B is one
  row: Play sets A, then B, then turns it off.
- Queue is what plays next, all of it (`up_n`, `up_path`): the songs added by
  hand first (marked ADDED), then the rest of the folder or list in its play
  order, shuffled or not, round again with Repeat. It held only the added songs
  before, so it was empty for anyone who never added one. Play on a row plays
  it. Hold: Play now, Play next, favourite, Remove from queue (not from the
  card), Clear queue (the added ones).
- File names up to 255 bytes (`LIB_NAME`). They were cut at 127, so a long
  Japanese or Vietnamese name lost its ".flac" and the song was shown in the
  folder but never played.
- Next by mistake: Prev within 10 s goes back to the place the song was left at
  (`undo` in `ui.c`), not to its start; the help bar says so ("PREV: BACK TO
  41:20"). Also after two slips (Prev twice), from the queue and when Next went
  on to the next folder. A song left in its first 3 s has no place to keep.
- Back from Now Playing puts the list on the song that plays (`list_follow`),
  also when the music went on to another folder. It stood on the first one.
- Controls > Same album: the whole album of the song, on that song. A song
  alone on its album (a single) has Same artist there, and one alone by its
  artist Same folder. Back is the song again.
- With no artist tag Now Playing takes the artist from the file name, as the
  lists do.
- "If paused" (auto power off, now Auto off) and "Wi-Fi sleep" moved from the Battery page to
  cards beside it in Settings; the page only shows, with a taller chart. Start
  volume is there too, no longer in Sound.
- Shorter names, the same on the card and on the screen: New songs (was
  Recently Added), History (Recently Played), Folders (Library), Headphones,
  BT DAC, BT Radar, Hex / SHA, Screen off (timeout), Resume, After sleep, If
  playing (Stop if no key), Start volume, Card access (Computer access).
- The saved settings keep their files and values.

## 2026-12-25: five lists, one place for each thing

Not on the V1 yet. Checked on the computer only. The section above changes
parts of this.

- Home's cards are Music, Sound, Connect, Settings and Tools. Each opens one
  list with small headings (`hgroups[]` in `ui.c`), and a setting can stand in
  it beside the screens. Only Equalizer (with AutoEQ) and Buttons are pages
  under a list; Settings has no topics any more.
- Music has Library and Lists together. Sound has what was under Settings >
  Volume, and Fade. Connect has Wi-Fi, Bluetooth and the USB cable: storage,
  what the computer may do with the card ("Computer access"), DAC.
- Speed, order (shuffle, repeat) and the sleep timer are only in the quick
  panel (hold Play in Now Playing). Queue is there too, in place of Crossfeed,
  which is in Sound. The song's own menu lost its "Show queue" for that.
- Card space is only in Tools > Storage, the build date only on System Info's
  row.
- Back is always one step. A list opens again on the row it was left on, until
  the player starts again. A song played from a queue that was opened over Now
  Playing goes back to where the first song came from; before, the queue and
  Now Playing led to each other.
- Home's top line shows the sleep timer while it runs, the Connect card the
  headphones or Wi-Fi.
- The saved settings keep their files and values.

## 2026-12-25: songs by their own names

Not on the V1 yet. Checked on the computer only.

- Folders, Queue, Favourites, Recently Played, Most Played, playlists, "Go on
  with", "Next" and the Play-hold menu call a track by its tags: title over
  artist. Before, they showed the file name while Now Playing showed the title.
  Without tags the file name is read as "01 - Artist - Title"; a number that
  may belong to the title stays ("99 Luftballons").
- The library hides what a computer or phone leaves on the card (System
  Volume Information, LOST.DIR, FOUND.000 and the like).
- Lists fits on one page: "Recent" is now Recently Played, "Top plays" is Most
  Played, and Top 25, nearly the same list, is no longer in the menu (Vol+ in
  Recently Added or Unplayed still reaches it).
- Audio Lab starts with the Equalizer, as its card on Home says "EQ". AutoEQ
  profiles are on the Equalizer page.
- The battery is red only when it is low, no longer while it charges.

## 2026-12-25: the equaliser drawn, and the last odd lists

On the V1 since 21:47, together with the music sync part. There, Home, the
equaliser, Recently Added, the empty queue and the folders were looked at;
playing music and Net Diag with Wi-Fi off were not tried on it.

- The equaliser page shows what the five bands do to the sound as a line, with
  a mark on it for the band being edited (`eq_curve`). The preamp is left out.
- Recently Added, Unplayed, Top 25 and CUE sheets use the same rows as every
  other list: number, playing mark, scrolling title, mini bar.
- Folders say how many tracks are in them, from the index.
- Empty lists say what is missing and what to do, all in one form.
- Net Diag: with Wi-Fi off the address is "Not on a network", not 127.0.0.1,
  and the loopback is no longer listed.

## 2026-12-25: ready for the Wi-Fi music sync

What `docs/music-sync.md` asks of the player before the sync runs by itself.

- `player --ctl rescan` reads the card again: the open folder at once, the tags
  in the background. The track, its position, the screen and the cursor stay.
  It answers before the reading is done. Refused while the card is on USB.
- The folder that plays keeps the list it started with; new songs in it join
  when it is started again.
- USB storage first ends a running `v1-sync` (`src/musicsync.c`): TERM to
  every process that holds `/run/v1-sync.lock`, the script before its
  commands, KILL after 3 s. The player keeps the lock until the card is back,
  so no new round starts meanwhile.
- The listen link wants its key (`?k=`) for the page and `/live` too, not only
  for the buttons; without it the answer is 403. `player --ctl status` shows the
  whole link. The key is new each time the link is switched on or the player
  starts, so an old bookmark stops working.
- Tests: `tests/test_musicsync.c`, `test_cast.c`, `test_remote.c`, and the
  `rescan` and `sync` blocks in `render_ui.c`.
- On the V1 since 2026-12-25: `rescan` found four new songs while one played
  (`docs/music-sync.md`). USB storage during a sync and the listen link's key
  were not tried there.

## 2026-12-26: Breach, the owner's Mac in the Profiler

- With `v1breach` running on the Mac (`host/v1breach`) and the V1 on its cable,
  the Mac stands under the V1 on the Profiler map. Nothing is installed on either
  side for the line between them; `docs/breach.md` has the protocol.
- Its file has three pages (Next, Prev): what it is, what it does (processor,
  memory, which app was in front for how long), and the ways in.
- Play: break in, at three depths. The puzzle is made from the programs that run
  on the Mac at that moment. The volume keys belong to it. The best time of each
  depth is kept (`breach_easy`, `breach_normal`, `breach_hard`).
- After a win: a list of what the Mac does for the V1, and the takeover of its
  screen, which ends with Back, the cable out, Esc on the Mac, or after 90 s.
- Unplugged, or the Profiler closed: control ends, and a new break-in is needed.
- `src/maclink.c` is the line (two FIFOs in `/tmp`, only while the Profiler is
  open), `src/mac_ui.c` the screens. `UI_ONLY=mac tests/render_ui CARD OUT` runs
  only the Profiler's part of the screen test.

## 2026-12-26: Profiler

- Tools > Profiler shows the Bluetooth LE devices around the V1 as a map
  (`src/prof_ui.c`): the middle is the V1, nearer to it is a stronger signal.
  The direction means nothing, the radio cannot know it.
- The strongest 8 Wi-Fi networks are on the map too, as rings. The file of one
  tells its lock, channel, and how many others share the channel. Profiler turns
  Wi-Fi on; it goes off by itself later, like after the Wi-Fi screen. It scans
  every 30 s: a scan every 7 s cost 14% of the Bluetooth messages (measured).
- The V1 in the middle has a file as well: how many signals there were in the
  last 18 min (red: in use), the rows Devices by strength, Wi-Fi channels and
  Hear them all, and the last four things that changed: a state, a new signal, one that is
  gone. A device that changes its address counts as gone and new; Profiler does
  not try to tie the two together, the address changes so that nobody can.
- Every device is a creature, made from its address (`prof_creature()`): the same
  address is always the same one, a new address a new one. Eyes open: in use.
  Asleep: idle. One eye: a tag. Pale: says nothing about itself. Red: in use, or
  a tag without its owner.
- The map stands still. Only the chosen creature jumps when it is heard, at most
  every 1.5 s. One moves when its signal has clearly changed, not at every wobble.
  Flying dots, jumps by all and a frame that wandered by itself gave the owner a
  headache; do not bring them back.
- Bluetooth Radar and Wi-Fi Radar were tools of their own until 2026-12-26. They
  are pages of the Profiler now, on the same radio and the same list of devices:
  the list (`bleui_list`), the hunt (`bleui_hunt`), and the channels with the CSV
  export (`wifi_open_radar`). Music from the jack plays on, and gives its place
  only to the clicks of a hunt and to the notes; then it goes on where it was
  (`prof_jack`). Not heard on the V1 yet. Tag Watch stays on its own: it listens
  with every screen closed.
- With Hear them all on each message is a
  note, one per device, louder when near (`src/chime.c`). New: two notes up.
  Gone: down.
- Next / Prev choose a device, Play opens its file: what it is, in use or idle,
  Wi-Fi, AirPods batteries, whether its address can be followed, and its last
  three states. Play again hunts it, with the clicks and
  the meter below.
- The states are what Apple devices broadcast unencrypted (`apple_state()` in
  `src/blescan.c`). The codes were found by watching devices (furiousMAC
  "continuity" notes), not published by Apple; an unknown one shows its number.
- It only listens, never connects, and forgets everything when it closes.
- Drawn in the style of the V1, like every other screen.

## 2026-12-25: Tag Watch

- Tools > Tag Watch warns when a tracker tag travels with you. Off until it is
  turned on (`tagwatch` in the settings folder). It then listens for 10 s every
  2 min, also behind the music and with the screen off (`src/tag_ui.c`).
- The rule (`src/tagwatch.c`): a tag whose owner is away, heard for 10 min or
  more in at least 4 checks, that came along when the place changed. A place is
  known by the devices in it that keep their address; when two thirds or more of
  them are gone in two checks in a row, it is another place.
- Knows Find My tags (AirTag and others), SmartTag, Google Find Hub, Chipolo,
  Tile, and the common format of the IETF DULT draft.
- An alert lights the screen. Play on a tag asks if it is yours; a second Play
  says yes, and it stays quiet until its address changes (about a day) or the
  V1 restarts.
- It waits while the Profiler, headphones or Bluetooth DAC use the radio.
- It misses: a SmartTag in its first day away from its owner (new address every
  15 min), and a journey from a place with fewer than 3 steady devices. A Tile
  never says whether its owner is near, so a friend's Tile can alert.
- Tests: `tests/test_tagwatch.c`, `test_blescan.c`, and `test_tags` in
  `render_ui.c`. Not tried yet on the V1: with a real tag, while music plays,
  and what it costs in battery.

## 2026-12-25: Bluetooth Radar

Since 2026-12-26 these are pages of the Profiler: Tools > Profiler, Play on the
V1 in the middle, Devices by strength.

- It lists the Bluetooth LE devices around the V1,
  strongest first, with a guess at what each is (`src/blescan.c`,
  `src/ble_ui.c`). It only listens; it never connects, and nothing it hears
  is saved.
- Play on a device opens its file, Play there hunts it: near / far, warmer / colder, the last 50 s as a
  graph, and clicks in the headphones that speed up as you come closer. Play
  again turns the clicks off, Back returns to the file.
- The music stops while a device is hunted. Bluetooth headphones are switched off;
  Bluetooth DAC and USB DAC must be stopped first.
- On our own OS Bluetooth is off after start-up, so opening the radar starts it
  first (`/usr/bin/v1-radio bt-wait`, about 8 s, in the background). Tried on the
  V1 on 2026-12-25: Bluetooth was ready after 12.6 s, 18 devices heard. The
  clicks have not been listened to yet.
- Phones and tags change their address every so often, so one device can come
  back under a new name.
- Seen on the V1 (2026-12-25, a test program run from `/tmp`, silent): opens in
  0.14 s, 11 to 20 devices heard, 2 ms to draw, the radio left as it was found.
  Not yet confirmed: the clicks by ear, and the screen inside the installed
  player.

## 2026-12-25: the tool screens, one set of parts

On the V1 since 2026-12-25 21:19. Home, Tools and Net Diag were looked at on the
real screen; the other screens were checked on the computer only.

- Every tool, Bluetooth, Wi-Fi and USB screen is drawn from the same few parts
  (`src/ui_parts.h`: card, fact row, small heading, empty state), in the four
  styles. Before, each had its own boxes, sizes and gaps.
- Pop-ups, states and hints say it in plain words, without chip names or
  settings nobody can act on ("Sent: LG TV Power", "Sample rate: 48 kHz").
- An empty screen says what is missing and what to do about it.
- The start screen no longer shows a progress strip that measured nothing.
- Home: the level bars show only when there is music; no numbers on the cards.
- Equaliser rows carry units: "Peak, 250 Hz, 0.0 dB".

## 2026-12-25: Paper, the default style

- Settings > This V1 > Style: Paper (default), Ice Blue, Amber Pager,
  Monochrome. It replaces "OLED accent". Saved in `style`; the old `accent`
  file is not read, so every player starts on Paper once.
- All four draw the same shapes. Colours are named by job in `src/ui_theme.h`.
  Text on a filled block must use the colour named for that block (`C_ON`,
  `C_INK_DARK`, `C_ON_BLUE`), or it vanishes in some style.
- Red on Paper means: where you are, what is on, or what is wrong.
- Titles use the real bold face. `tools/gen_font.py` puts together the
  Vietnamese letters it lacks; kana and Han are struck twice by `gfx_text`.
- Host-tested only; not tried on the V1. A white ground is brighter in a dark
  room than the black styles.

## 2026-12-25: quick panel, settings by topic, one look

- Now Playing: hold Play opens the quick panel (Sound, Crossfeed, Speed,
  Order, Sleep timer, Song options). Vol keys move, Prev / Next change, Back
  closes. "Song options" is the old hold-Play menu; "Now Playing > Play
  hold > ..." in the older sections below is now under it.
- Settings has seven topics: Playing, Volume, Screen, Battery, Buttons,
  Wi-Fi, This V1. "Playback > ..." below is now Playing, or Volume for Max
  volume, Volume at start, Balance, ReplayGain, Equalizer and Crossfeed;
  Auto power off is in Battery; Key lock in Buttons; USB storage and Artists
  list in This V1. The files the settings are saved in did not change.
- Now Playing shows a long title on two lines.

## 2026-12-14 (2): `--ctl` for the Mac player window

- `seek S`: jump to S seconds (0..9999) into the loaded file; past the end it
  stops a second before it. Refused when nothing plays, the card is on USB or
  in USB DAC mode.
- `art`: writes the track's cover to `/tmp/v1ctl.art` (the embedded picture,
  else the folder's cover file; at most 4 MiB, bytes as found), `err no
  cover` when there is none. The host reads it with `adb pull`.
- State file adds `pos_ms len_ms rate title artist album codec cue qn`
  (position and length count the whole file, also for a CUE track).
- Host-tested: `tests/test_remote` and the `remote` block in `render_ui.c`
  (seek and art on the generated card). Not tried on the V1.
## 2026-12-14: plug screen (USB cable in)

Changed 2026-12-26: it is a panel from the bottom over the dimmed screen, and
it opens for a computer only (`plug_look`: the link is read every 300 ms after
the charging starts; no link to read: it opens after 1.5 s). A charger gets one
line, "Charging, 60%". It does not open over an open menu or on a screen that
is about the cable (USB storage, USB DAC, ISO, serial, keys, Profiler), and it
closes by itself after 15 s without a key. The row **Home** is now **Cable
details**, the page that used to open by itself as a second pop-up. USB DAC
goes back to where the cable went in, USB storage opened from Connect ends in
Connect.

When the battery status goes from discharging to `Charging`/`Full`, a "USB
CABLE" screen opens over whatever is on screen (the screen wakes if it was
off). Host-tested only; not tried on the V1.

- Rows: **Charge only** (closes it; ADB untouched), **USB storage** (the same
  `v1-usbdisk` path as Tools; while music plays, the first press only asks,
  the second stops it), **Cable details**. Since 2026-12-26 there is no USB
  DAC row: it was a simulation (no `uac_sa` gadget is bound). Back or Power closes it; the screen
  under it and the music stay as they were. Volume keys still work. Pulling
  the cable closes it.
- Status, read once a second while it shows (`src/usbplug.c`):
  `/sys/class/udc/*/state` (link), `adb_demo/UDC` (gadget bound), `adbd`
  and its child processes from `/proc` (open `adb shell`s), and
  `/sys/block/mmcblk0/stat` (card write rate and MB written since the plug).
  No percentage: the V1 cannot know a file's size. The USB storage screen
  shows the same write rate while the card is on the computer.
- The battery status is now read every 2 s (the percentage still every
  30 s, and at once on a status change). The first reading after start
  only sets the baseline, so a cable already in at boot opens nothing.
- **Unverified on the V1:** whether the UDC `state` file exists and changes
  (`configured` on a computer, something else on a wall charger). If it does
  not, the screen still opens on `Charging`, and the top line says the host
  is unknown. Whether mass-storage writes show in `mmcblk0/stat` promptly
  (they go through the page cache) is also unverified.
- `PLAYER_SYSROOT` puts all of these paths under a fake tree (tests).
- Tests: `tests/test_usbplug.c` (parsers, formats, a fake tree) and a `plug`
  block in `render_ui.c` (screens `31b-plug`, `31c-plug-confirm`,
  `31d-usb-writes`).

## 2026-12-14: control from the Mac (`--ctl`)

The running player takes one-line commands on a FIFO, so a host can drive it
over ADB without key presses (keys mean different things per screen). Used by
the Mac palette in `host/quickpick`. Host-tested only; not tried on the V1.

- `player --ctl [--timeout MS] CMD` is a client: it writes `CMD #TOKEN` to
  `/tmp/v1ctl` and waits (default 1500 ms) for `/tmp/v1ctl.state` to carry
  `req=TOKEN`, then prints `ok` or `err REASON` and the state lines. Exit codes
  0 ok, 2 usage, 3 not running, 4 refused, 5 timeout. It never blocks on a
  missing or dead FIFO (`O_NONBLOCK` open, `ENXIO` = not running).
- Commands (`src/remote.h`): `toggle play pause next prev`, `vol + | - | N`,
  `eq off | N` (AutoEQ profile index), `xf off|low|medium|high|0-3`,
  `rg off|track|album`, `screen on|off|toggle`, `now`, `status`, and since
  (2) `seek S`, `art`.
- The screen does not change except for `now`; `next`/`prev` skip tracks
  even in the browser. Playback commands are refused while the card is on
  USB or in USB DAC mode, and everything
  is refused while powering off. Settings changed this way are saved like the
  menu does.
- State file: `req ok err state vol vol_max track eq_on eq_name xf rg screen
  usb eq.count eq.N`, written to a temp file and renamed.
- From a host: `adb shell /usr/data/player/bin/player --ctl status`.
- Tests: `tests/test_remote.c` (parser, reader, client against a stand-in
  player: not running, stale FIFO, timeouts, refusals), and a `remote` block
  in `render_ui.c` driving the real UI.

## 2026-12-13 (7): AutoEQ import, crossfeed, real spectrum and meters

Item 10 of `docs/ux-gaps.md` (APO import and crossfeed parts) and a real
visualiser in place of the drawn one. Host-tested only; not tried on the V1.

- **AutoEQ import.** Equalizer > AutoEQ (new row under Preset; the EQ page
  now has 9 rows) lists the `.txt` files in a folder named `EQ` or `AutoEQ`
  (any case) at the top of the card, up to two folder levels under it,
  sorted by name; " ParametricEQ" and ".txt" are left off the names. Play on
  one fits it onto the 5 bands, turns the EQ on, saves it, and goes back to
  the EQ page; the AutoEQ row then shows its name until a band or the
  preamp is changed. A toast says what happened ("7 filters in 5 bands,
  0.4 dB rms", "clamped", "(N skipped)", or why the file was refused).
  The last profile loaded is kept in the setting `autoeq` (name and bands).
- File format (`src/autoeq.c`): AutoEQ / Equalizer APO `ParametricEQ.txt`:
  `Preamp: -6.4 dB` and `Filter N: ON PK|LSC|HSC Fc <Hz> Gain <dB> Q <q>`;
  also LS/HS/LSQ/HSQ/PEQ, `BW Oct n`, comma decimals, CRLF, a BOM, `#`
  comments; OFF filters and other types (LP, HP, notch...) are skipped and
  counted. A file over 16 KB or with no usable filter is refused. At most 32
  filters are read.
- Fitting: the file's response is computed exactly (sum of its biquads at
  96 points from 20 Hz to 20 kHz at 48 kHz). Up to 5 filters map 1:1
  (frequency to the nearest Hz, gain to 0.5 dB, Q to 0.01; values outside the
  EQ's range are clamped and the toast says so). More than 5: the 5 filters
  whose response, with gains re-tuned in 0.5 dB steps, is closest to the
  whole file in RMS dB are kept (every subset tried when there are 14 or
  fewer filters, then swaps; greedy above that). The preamp is the lower of
  the file's and what keeps the fitted response under 0 dB at 44.1 and
  96 kHz, so no boost warning after a load. Sample file of 10 filters: 0.63
  dB rms, 2.3 dB worst error; real headphone profiles were not tried.
- **Crossfeed.** Playback > Crossfeed (above Equalizer; Playback now has 15
  rows): Off (default), Low, Medium, High. Each channel gets the other
  one low-passed at 700 Hz (one pole; its phase delays the crossed sound
  about 0.3 ms), level so that below 700 Hz the far ear hears a one-sided
  sound 12 / 9 / 6 dB down; above it the direct sound comes back to full
  level. Sound in both channels (L = R) passes bit-exact; Off leaves the
  samples untouched. Q15 gains, Q12 samples, 64-bit products, clipped to
  S16. Runs after the EQ, before the fade. Changes fade over 20 ms (a change
  of level fades out, then in). Setting `crossfeed`.
- **Spectrum.** The 20 bars on Now Playing (and the 5 on the Home card) now
  show the music: the engine hands each chunk it writes (after EQ,
  crossfeed, fade) to `src/vis.c` without waiting (trylock; a chunk is
  skipped if the UI holds the lock). It keeps the last 2048 samples of
  (L+R)/2, averaged down to 44.1/48 kHz from higher rates. About 9 times a
  second the UI takes a Hann-windowed 2048-point integer FFT (Q15 twiddles,
  64-bit products, no scaling) and sums the power in 20 half-octave bands
  centred on 31 Hz to 22.6 kHz (1 kHz x 2^((k-10)/2)), in dBFS (a full-scale
  sine reads 0 dB). Bars span -72 to 0 dB, rise at once, fall 24 dB/s; caps
  hold 0.5 s. The axis labels now sit under the 63/250/1k/4k/16k bands.
  Paused or stopped: the bars drop.
- **Meters.** A fourth view: Show lyrics / cover / meters / spectrum (`np_view`
  3). L and R bars from -48 to 0 dBFS: true RMS (a sine reads 3 dB under its
  peak) as the bar, peak held 1.5 s as the white tick, numbers under each,
  OVER in gold for 1.5 s after 3 samples in a row at full scale. With DAC
  volume (the V1) the samples are before the volume, so the meters show the
  digital level, not loudness.
- Memory: all static, no allocation after start: profile list 64 KB, FFT
  and ring about 32 KB.
- Host tests (2026-12-13): `tests/test_autoeq` (parser, fit, folder search;
  sample profiles in `tests/autoeq/`, written for the tests), 
  `tests/test_crossfeed` (bypass, mono bit-exact, separation per level at
  44.1 to 192 kHz, delay, fades without steps, no wrap at full scale),
  `tests/test_vis` (band centres, FFT against a DFT, dBFS calibration,
  noise power, ring, meters), and new UI render checks (AutoEQ list and
  load, Crossfeed High on a left-only track puts the right at about half the
  left, meters and spectrum on a playing sine). Full `make test` and
  `make check` pass; the three tests and the UI render also pass under
  ASan and UBSan. Screens `58-autoeq-empty` to `63-spectrum-live`.
- **Not tried on the V1 yet** (same sysroot blocker). To check there:
  CPU of crossfeed (2 one-pole filters and 4 multiplies per frame) and of the
  spectrum (about 11k integer butterflies plus 20 float logs per frame,
  9 frames a second while Now Playing or Home is on screen and playing;
  host 30-160 us per frame says nothing about MIPS); the AutoEQ fit time,
  which is double math and blocks the UI while it runs
  (host 0.2-0.4 ms for 10 filters; it could take far longer on the V1);
  clicks when crossfeed changes during playback; whether the bars and meters
  keep up with the sound (ALSA buffering adds a delay the host does not have).

## 2026-12-13 (6): parametric EQ

Item 10 of `docs/ux-gaps.md` (the PEQ part). Host-tested only; not tried on the V1.

- Playback > Equalizer (the last row; Playback now has 14 rows) opens its
  page: the switch, Preset, Preamp, Band 1 to 5. Presets: Flat, Bass,
  Treble, V-shape, Vocal, Warm; a changed band shows Custom, and the Preset
  row comes back to the Custom bands after Warm. Picking a preset or editing
  a value turns the EQ on.
- Each band: Low shelf, Peak or High shelf; 20 Hz to 20 kHz on the 31
  ISO third-octave steps; ±12 dB in 0.5 dB steps; Q 0.3 to 6 (shelves up to
  2). Preamp 0 to -12 dB. Play on a band edits gain, then frequency, Q,
  type; Next / Prev change the value; Play after the type or Back keeps it.
  A gold footer warns when the response rises above 0 dB anywhere
  (checked at 44.1 and 96 kHz) and suggests a lower preamp.
- Saved in the settings folder as `eq` (and `eq_custom` for the Custom
  bands), plain text, clamped on load.
- DSP (`src/eq.c`): RBJ cookbook biquads in integer math, no libm
  (coefficients from its own exp/sin/cos in double, once per change).
  Samples Q8 in int32; b0 in Q28, the other four coefficients in Q30,
  Direct Form I with second-order error feedback; each stage clamped to
  16x full scale; one rounding to S16 with saturation at the end. Runs on
  the S16 output before the fade, after decode; DAC volume and balance are
  untouched. Off, or all bands 0 dB with preamp 0, leaves the samples
  bit-exact (the loop is skipped); 0 dB bands are skipped. Coefficients
  change on a new setting or a new sample rate; the filter state is kept on
  a gapless change and cleared on seek, open and rate change. No heap:
  256-frame blocks on the stack.
- Accuracy (host): |H| of the fixed-point coefficients within 0.004 dB of
  the exact design at 44.1/48 kHz and 0.07 dB at 88.2 to 192 kHz; output
  within 0.75 LSB of double-precision math on the same coefficients.
- Host tests (2026-12-13): `tests/test_eq` (math, design, stability of
  every band in the tables at 44.1 to 192 kHz, bit-exact bypass, preamp,
  presets measured against |H|, clipping, split calls, silence after a
  burst, settings text), and 24 new UI render checks (preamp -6 dB halves
  the output peak through the engine). Full `make test` passes; `test_eq`
  and the UI render also pass under ASan and UBSan. Screens `55-eq`,
  `56-eq-band-edit`, `57-eq-boost-warning`.
- **Not tried on the V1 yet** (same sysroot blocker). To check there: CPU
  load of 5 bands at 44.1/48 kHz and at the highest rate the V1 plays (the
  loop is 5 signed 32x32->64 multiplies per band per channel sample; the host
  benchmark in `test_eq` says nothing about MIPS); clicks when a value
  changes during playback (coefficients switch at a block edge, the state
  is kept); whether the 16-bit output wants dither (none is added).

## 2026-12-13 (5): album covers on Now Playing

Item 6 of `docs/ux-gaps.md`. Host-tested only; not tried on the V1.
Later commits (37eedf2, cef6cb3) added progressive JPEG, PNG (`src/png.c`) and embedded
pictures (FLAC PICTURE, MP3 APIC, `tags_cover()`), so the
"not read" and "Refused: progressive" lines below are out of date.

- Now Playing > Play hold > Show lyrics / Show cover / Show spectrum steps
  through the three views of the stage; the choice is kept (setting
  `np_view`; the old `lyrics` setting is read once if `np_view` is absent).
- The cover view shows the album folder's picture at 122x122 (a picture of
  another shape is fitted and centred), with the place in the list, album,
  album artist, track number, codec and bitrate beside it.
- Cover file: the first of `cover`, `folder`, `front`, `album`, `albumart`,
  `albumartsmall` with `.jpg` / `.jpeg`, any case, in the track's folder.
  Dot files (`._cover.jpg` from macOS) are skipped. Only that first file is
  tried. Embedded pictures (FLAC PICTURE, MP3 APIC) and PNG are not read.
- No file: "No cover / Put cover.jpg in the folder". A file the decoder
  refuses: "Can't show this cover / Save it as a baseline JPEG".
- Decoder: `src/jpeg.c`, written for this repo (no download). Integer only:
  baseline and extended sequential Huffman,
  8-bit, grey or YCbCr, sampling 4:4:4, 4:2:2, 4:4:0, 4:2:0, restart
  markers, Adobe RGB. Refused: progressive, arithmetic, lossless, 12-bit,
  CMYK, files over 8 MB, sides over 4096. It decodes one MCU row at a time
  and shrinks by 1/2, 1/4 or 1/8 while it decodes (a 1200x1200 cover comes
  out at 150x150), then `src/cover.c` averages that down to the box.
- Decoding runs on its own thread; the screen keeps drawing. A second track
  of the same album reuses the picture. The folder is looked at again on each
  track, so a cover copied in later shows on the next track.
- Checks (2026-12-13, host x86-64): `tests/test_jpeg` (in `make check`) with
  the pictures in `tests/jpeg/` (made by `tests/jpeg/make_fixtures.py`).
  Against libjpeg (via Pillow 13.0.0) the 4:4:4 and grey pictures decode bit
  for bit the same; subsampled ones differ by up to 5 levels because libjpeg
  smooths chroma and this decoder repeats it. Cut and bit-flipped files
  return without crashing under AddressSanitizer and UBSan; the loader
  thread is clean under ThreadSanitizer. Render check: screens 52 to 54.
- Not measured: decode time and memory on the V1. On the host a 1200x1200
  baseline JPEG takes 18 ms at 1/8; the X1600 will be much slower.

## 2026-12-13 (4): lyrics, .m3u playlists, genres, album artist

Items 7, 8 and 9 of `docs/ux-gaps.md`.

- Lyrics: Now Playing > Play hold > Show lyrics (Show spectrum goes back;
  the choice is kept). The lyrics take the spectrum's place. A synced
  `.lrc` keeps the current line bold on the third row, earlier lines dim,
  later ones grey; long lines wrap. Sources in order: `Song.lrc` beside
  `Song.flac` (`fetch/v1fetch.py` writes these from LRCLIB), then
  `Song.LRC`, then the lyrics tag in the file (FLAC
  LYRICS or UNSYNCEDLYRICS; MP3 USLT, or a TXXX frame named LYRICS,
  UNSYNCEDLYRICS or USLT, which is how ffmpeg writes them). `[offset:N]`,
  several times on one line and a UTF-8 BOM are handled; up to
  600 lines, 64 KB per file. No lyrics shows "No lyrics for this track".
- Playlists: Lists > Playlists finds `.m3u` / `.m3u8` files up to 3
  folders deep (hidden folders skipped, at most 256 files), sorted by name.
  A playlist plays in its own order; Play hold has Play next, Add to queue,
  Favourite, Shuffle playlist. Windows paths (`..\Album\x.flac`), drive
  letters and paths from another computer's root are matched against the
  card; URLs and missing files are skipped and counted ("1 not found").
  Read-only: nothing is written to the card. Latin-1 lines are converted.
- Genres: Library > Genres lists the GENRE / TCON tags (ID3v1 genre bytes
  and "(17)" style numbers become names); untagged tracks are under
  "Unknown genre". A genre opens its tracks in album order.
- Album artist: albums are split and labelled by ALBUMARTIST / TPE2, so a
  compilation with one album artist is one album. Settings > Artists list:
  Track artist (default, as before) or Album artist.
- The card index cache is now version 4 (album artist and genre). The first
  start after the update reads every file's tags again, once.
- Fix (found by the new tests): a card rescan never ran after the first
  one, because the first scan's thread was only taken at exit. So after
  USB storage, files the computer added, removed or put back were not seen
  until the next power on. A rescan asked for while one runs is now done
  when it ends.
- Settings has 9 rows (Artists list is row 6).
- Host tests (2026-12-13): UI render 201 checks pass (8 runs in a row),
  tags 16, lyrics and playlist unit tests pass, full `make test` and
  `make -C link test` pass. Screens `43-genres` to `51-lyrics-none`. The
  device sources pass a syntax check against stub ALSA headers only.
- **Not tried on the V1 yet** (same sysroot blocker). To check there: the
  one-time tag reread time on the 256 GB card; lyrics line timing against
  the sound; real `.m3u` files from foobar2000 or MusicBee; the rescan
  after USB storage.

## 2026-12-13 (3): fade, balance, volume at start, buttons

Items 2, 4 and 14 of `docs/ux-gaps.md`.

- Playback > Fade: Off (default), 0.3, 0.6, 1, 2 s. Play, resume and a new
  track fade in; pause fades out (the screen says PAUSED at once, the sound
  runs out over the fade). A skip or a stop fades out at most 0.3 s, so the
  keys do not feel slow. Gapless track changes are not faded. The fade is on
  the samples (squared ramp, Q16 integer), so the DAC volume path is
  untouched; at full level the samples are not touched at all.
- Playback > Balance: Play edits it, Next / Prev move it 0.5 dB a step,
  up to 10 dB either way, Play or Back keeps it. "L -1.5 dB" means the left
  is 1.5 dB down. On the V1 it goes to the separate "Left/Right Playback
  Volume" controls (attenuation per side, from `audio.c`; the split is not
  tried); on the host the samples are scaled per side.
- Playback > Volume at start: Last used (default), -12, -18, -24, -30,
  -36 dB. A fixed one is set at every start (still under Max volume).
- Settings > Buttons: each of Play, Prev, Next, Vol+ and Vol- can do any of
  those five jobs, plus Reset keys. Only in Now Playing (and with the
  screen off when key lock is off); menus and lists keep the printed keys,
  so a bad mapping can always be undone. A held key mapped to Play/Pause
  does not toggle on its repeats. Play hold still opens the menu.
- Playback now has 13 rows; Settings has 8 (Battery, Card and Build moved
  down one).
- Host tests (2026-12-13): UI render 179 checks pass (3 runs), tags 11,
  decode 2, ELF 4, drivers OK. Screens `40-fade`, `41-balance-edit`,
  `42-buttons`. The device sources pass a syntax check against stub ALSA
  headers only.
- **Not tried on the V1 yet** (same sysroot blocker). To check there: no
  click at the end of a pause fade; balance really changes one side; the
  CPU cost of the fade loop on MIPS.

## 2026-12-13 (2): sleep power off, next folder, A-B repeat, max volume

First four small items of `docs/ux-gaps.md` (HiBy and Sonix have them).

- Playback > At sleep end: Power off (default) or Pause. When the sleep
  timer ends the music pauses (as before) and, with Power off, the V1 powers
  off after the same 30 s warning ("Sleep: off in N s - any key"). Unlike
  Stop if no key, it also runs on the charger: the timer was set by hand.
  Not in USB storage. A key in the 30 s keeps it on, paused.
- Playback > Next folder: Off (default) / On. With repeat off, at the end
  of a folder's files the next folder with music plays, gapless: first the
  folder's subfolders, then the next folder beside it, then beside its
  parent, in Files order. Only for a list started in Files. Stops at the
  last folder of the card; at most 256 folder reads a search, cached per
  folder (the Now Playing "NEXT" line asks on every draw).
- Now Playing > Play hold > "A-B repeat: set A", "set B", "A-B repeat
  off". B jumps back to A (B at least 1 s after A); a new track clears it.
  The loop wakes at B, so the jump is late by the engine's buffer, not by
  the 200 ms tick (not measured on the V1).
- Playback > Max volume: Off, -6, -12, -18, -24 dB (steps 18, 16, 14, 12 of
  20). Vol+ stops there; a lower cap turns the volume down at once; a saved
  volume above the cap is lowered at the start.
- Playback now has 10 rows; the page scrolls 7 at a time with a bar on the
  right.
- Host tests (2026-12-13): UI render 148 checks pass, tags 11, decode 2,
  ELF 4, drivers OK. Screens `35-playback-scrolled`, `36-next-folder`,
  `37-ab-repeat`, `38-maxvol`, `39-sleep-off-warn`.
- **Not tried on the V1 yet** (same sysroot blocker).

## 2026-12-13: stop if no key (music left playing)

- The owner forgets to stop the music and it eats about half the battery.
  Auto power off never helped there: it counts only with nothing playing.
- Playback > Stop if no key: Off, 1, 2 (default), 3, 4 h. Music playing,
  on battery, no key for that long: the screen wakes with "No key: off in
  N s - any key" for the last 30 s, then the position and queue are saved,
  `sync`, `/sbin/poweroff` (the auto power off path). Not while charging,
  not in USB storage. Any key, volume included, starts the time again.
- If the poweroff command fails, the keys come back with "Power off
  failed" (before, the player ignored every key after a failed poweroff).
- Playback settings now have seven rows, 28 px each, like Settings.
- Host test fixed: the Queue checks still pressed Next once from the
  Settings card to reach Now Playing; the Tools card sits in between.
  Five checks failed since the Tools card; CI runs `make check`, which
  does not run them.
- ReplayGain: host tags test now has a positive track gain (+3.50 dB) and
  a negative album gain, FLAC and ID3v2.4; both parse. From the code, not
  measured: with the DAC volume (`audio.c`, `audio_set_volume`) a positive
  gain only lowers the attenuation and stops at 0 dB, so it cannot clip;
  at full volume it does nothing. Without the DAC control (host, or if the
  control is missing) the engine scales the samples and hard-clips.
- `make elf-report` (`tools/elf_report.sh`): the ELF check from
  `docs/build.md` in one command; host-tested (`tests/run_elf.sh`).
- Host tests (2026-12-13): UI render 130 checks pass (118 of 123 before), tags 11, decode 2, ELF 4, drivers OK.
- **Not tried on the V1 yet.** Needs a device build (sysroot blocker,
  `docs/build.md`), then: Stop if no key at 1 h on battery (status faked
  as Discharging, as for auto power off), warning, cancel by a key, power
  off, RESUME at the next start.

## 2026-12-09: restarts during playback, DAC setup

- **Cause (likely, not proven):** the DAC's `Output Port Switch` boots at 0.
  Rockbox sets 2 (headset) before playing; its comment says a HiBy R3 Pro II
  crashes on playback without it. The player never set it.
- **Fix:** `audio_init()` sets `Output Port Switch`=2, `Mute Output` off,
  `DOP_EN` off at start and again before each PCM open.
- **Volume is now the DAC's** (`Left/Right Playback Volume`, 0.5 dB steps of
  attenuation, 0 = full level). Step N of 20 = -(20-N)*3 dB; 0 mutes. Samples
  are no longer scaled. ALSA reads these back as 0 always; register reads
  (`work/tools/csreg`, read only) show the writes land (0x5a at step 5).
- **Confirmed on the V1 (2026-12-09, by ADB):** a quiet tone and both test
  files played about 2 min, track 1 advanced to 2, no restart; after reboot the
  launcher starts the player on the card and the port reads 2.
- **Not yet confirmed:** sound heard by the owner, real FLACs from the card,
  the buttons, a long session.
- **Start-up:** the player reopens the folder of the last track played
  (`/usr/data/player/last`), cursor on it. Playback waits for Play.

## 2026-12-09: Reload look (replaces Mono)

- Ported from the owner's theme prototype (origin/main 83e490b,
  `prototype/src/components/V1CanvasScreen.tsx`, preset "reload"): cobalt/sky palette,
  slanted ribbon headers, Galmuri pixel font at native sizes (11 Bold, 11,
  9, 7), 18-Fixed as fallback for characters Galmuri lacks.
- Library: ribbon header with folder name, clock, battery icon; count bar
  ("N FOLDERS · N TRACKS", cursor/total); 46-pixel two-line rows (files
  named "Artist - Title" split in two, tags are not read for lists); mini
  Now Playing bar with progress while a track is loaded (5 rows then).
- Now Playing: stage box (track N/M, kbps, codec and rate, elapsed/total),
  title and artist, progress with needle, prev / play-pause / next deck,
  NEXT track and volume footer.
- Left out because the player lacks them: shuffle, repeat, filters,
  visualiser.
- Seen on the V1 panel (Now Playing, 2026-12-09 12:49 and 13:02).

## 2026-12-09: track numbers, exFAT cards

- Albums play in tag order: disc, then track number (FLAC TRACKNUMBER /
  DISCNUMBER, ID3 TRCK / TPOS, ID3v1.1), then file name. Untagged tracks
  go last. Index cache version 3 (one full re-read).
- On the V1 (2026-12-09 17:2x): 2093 of 2171 files have a track number.
- exFAT cards: the boot script in the V1's system image (read-only
  squashfs) mounts FAT only. The player now mounts the card itself when
  nothing is mounted at the root: exfat (`iocharset=utf8`, then no
  options), then vfat. The kernel lists exfat in `/proc/filesystems`.
  The boot script first waits its 10 s for a FAT mount.
- `firmware/tools/device/v1-player-launcher` also tries exfat now. Flashed
  2026-12-09 18:13 (`mod-player-exfat`, see `docs/recovery.md`): the
  launcher mounts the exFAT card on its first try, no 10 s wait.

## 2026-12-10: fewer Home cards, key lock, ReplayGain

- Home: the Now Playing card and four cards (layout unchanged for now):
  Library (Folders, Artists, Albums, Search), Lists (Recent, Top plays,
  Favourites, Queue), Shuffle all, Settings (Playback, Settings). Library,
  Lists and Settings open a short list; Back from a screen returns to it.
- Shuffle all is a card now (hold Play on Home still works).
- Settings > Key lock (default on): with the screen off only Power acts,
  and it only wakes the screen. Off: any key wakes, keys other than Power act.
- Playback > ReplayGain: Track (default), Album (track when no album gain),
  Off. Read from REPLAYGAIN_TRACK_GAIN / _ALBUM_GAIN (FLAC Vorbis comment,
  MP3 ID3v2 TXXX) and added to the DAC attenuation in 0.5 dB steps; samples
  stay untouched. A boost works only below full volume.
- Tried on the V1: cards and groups, Shuffle all (2664 tracks), key lock.
  ReplayGain untested there: none of 300 sampled card files has the tags.
- `powf` needs glibc 2.27 (the V1 has 2.22): the player did not start.
  Gain steps are multiplied by hand instead.
- Seen once: the first Shuffle all after a restart left Home on a paused
  track; not repeated.
- Host tests: 132 checks pass.

## 2026-12-10: USB storage from Settings, auto power off

- Settings > USB storage: playback stops (RESUME keeps the place), the
  tag reader finishes, then `/usr/data/bin/v1-usbdisk on` hands the card
  to the computer; ADB stays up. The screen says to eject it there.
- When the computer ejects (the LUN file empties), the card comes back by
  itself: `v1-usbdisk off`, the library reloads, the index reads changes.
  Back ends it too; if not ejected yet, a second Back within 3 s is needed.
- `v1-usbdisk` now mounts the card again as exFAT too (it was FAT only).
  The player shows "v1-usbdisk is not installed" if it is missing;
  `firmware/tools/v1_disk.sh status` installs it.
- Playback > Auto power off: Off (default), 10, 20, 30, 60 min. Counts only
  with nothing playing, no key, not charging, not in USB storage. The last
  30 s wake the screen with a count-down; any key starts again. Then the
  position and queue are saved, `sync`, and `/sbin/poweroff` (HiBy's own
  player uses the same command, read from its strings).
- Settings lost the static "Output" row to make room.
- Host tests (fake tool and LUN): 115 checks pass.
- Tried on the V1 (2026-12-10, exFAT 250 GB card): USB storage exports,
  macOS mounts and reads it; eject on the Mac gives the card back and the
  player returns to Home. Auto power off (10 min, battery status faked as
  Discharging with a bind mount, since ADB keeps it charging): count-down
  shown, then `poweroff` cut power; the power key boots it normally.
- Fixed after that try: USB storage sent the Library back to the card
  root ("Card"). It now keeps its folder, or the nearest one left.
- Host tests: 116 checks pass.

## 2026-12-10: search, jump by letter, Recent and Top plays

- Home has ten tiles in five rows: Library, Artists, Albums, Search,
  Recent, Top plays, Queue, Favourites, Playback, Settings.
- Settings joins the old Display and System pages: screen timeout,
  brightness, battery, card space, output, build.
- Search: Next / Prev turn a strip of letters (A–Z, 0–9, space; DEL and
  OK sit left of A), Play types one. Results show as you type. Every word
  must be in the title, artist, album or file name. Hold Play (or OK)
  goes into the results; Back keeps the text for next time.
- Results are the play list; Play-hold gives the track menu, including
  "Shuffle results" and Delete.
- Jump by letter: hold Next or Prev about 1.4 s in Library, Artists or
  Albums and it moves a letter at a time, with a big letter on screen.
- Recent (newest first, 100) and Top plays (100, by count). A track
  counts after 30 s, or half of it if shorter. Kept in the settings files
  `recent` and `plays`; Delete drops a track from both.

Seen on the V1 (2026-12-10 16:55 to 16:57), keys injected over ADB:

- Typing "YOA" found 4 tracks, Japanese titles included, as it was typed.
- A result played for 33 s showed in Recent; `plays` read 1.
- Holding Next in Artists (1148) went C, then H, with the letter shown;
  it went away after the key was let go.
- Some artist names show "?" for glyphs the font lacks (seen before).
- Not yet tried there: Top plays after several plays, a restart.

## 2026-12-10: delete to trash, shuffle, scrolling titles

- Hold Play on a track: "Delete…", then "Move to trash" (the cursor
  starts on Cancel). The file moves to `<card>/.trash/<same path>`;
  nothing is erased. A name clash gets " (2)" and so on.
- The track leaves the playlist, queue, favourites and resume point. If
  it was playing, the next one starts.
- Hold Play on Home: "Shuffle all songs". The artist, album, folder,
  track and favourites menus have "Shuffle …" too. Shuffle stays on.
- Long titles scroll after 1.2 s (32 px/s, 3 loops) in the selected row,
  Now Playing, the mini bar and the Home card.
- Lists slide 110 ms on a one-step move; held keys jump with no slide.
- Home tiles: icons instead of 01–08 numbers; the selected tile is outlined.
- Home's elapsed time now ticks each second (it changed once a minute).

Seen on the V1 (2026-12-10 16:31 to 16:36), keys injected over ADB:

- Shuffle all songs: "Shuffling 2665 tracks", Now Playing shows SHUF.
- A long title in the list scrolls, clipped at the row's edge.
- Delete on a test copy: the confirm opens on Cancel; Move to trash
  moved it to `.trash/0_deltest/`, and the folder showed "No music".
  Test files removed afterwards.
- `top` during scrolling: the player at 17% CPU.
- Not yet checked by eye: flicker on the panel while scrolling or sliding.

## 2026-12-09: 256 GB exFAT card, files over 2 GiB

Seen on the V1 (2026-12-09 17:45 to 18:05), 256 GB exFAT card:

- After a reboot, the boot script's FAT mounts failed. The player mounted
  `/dev/mmcblk0p1` as exfat (`iocharset=utf8`).
- First index: 2809 tracks; Home showed 1149 artists, 1054 albums.
- The 325 macOS `._` files are skipped (names starting with ".").
- 397 FLACs with NFD (decomposed) Vietnamese names are indexed and decode.
- A 2.48 GB FLAC (3 h 25 min) was missing: the 32-bit build could not
  `stat` or open files over 2 GiB. Fixes:
  - built with `-D_FILE_OFFSET_BITS=64`;
  - FLAC opened with our own read/seek/tell callbacks (dr_flac's use `ftell`);
  - MP3 size and seek use `off_t`.
- After the fix: 2810 tracks. The 2.48 GB file opens, and seeks to 10%,
  50% and 95% return sound (0.18 s in all).
- Card read 25 ms; Home 251 ms after start.
- Not yet checked: a hot swap with no reboot. The old mount goes stale
  ("Directory bread failed"), so reboot after changing cards.

## 2026-12-09: artists split ("A & B", "feat.")

- A track is listed under each artist its tag names: "A & B", "A, B",
  "A feat. B", "A (feat. B)", "A / B", "A/B", "A x B", "A vs. B", "A; B".
- Not split:
  - inside brackets ("CAROLE & TUESDAY (Vo. A & B)");
  - before "Jr." / "Sr.";
  - "K/DA", "HUNTR/X" (a bare "/" needs 3+ characters on both sides);
  - "Lil Nas X" (only a lower-case " x " splits);
  - a short list of band names ("Earth, Wind & Fire", "Simon & Garfunkel").
- The split is done when the lists are built; the index keeps the full tag.
- Tags are kept up to 256 bytes (was 96, which cut long artist lists).
  The index file has a version line now; an older one is read again once.
- Tests: 12 real tags from the card, and a three-artist fixture track.
- On the V1 (2026-12-09 16:40): 970 artists, each a single name; before,
  894 entries, many of them "A & B & C" strings. Re-read of 2171 files ~30 s.

## 2026-12-09: Artists, Albums, saved queue, faster start

- Home: the Now Playing card is item 0 and can be selected (sky frame).
  Play on it opens Now Playing, resumes the last track, or opens the
  library when there is nothing. A start with a track to resume puts the
  cursor on it. Tiles: Library, Artists, Albums, Queue, Favourites,
  Playback, Display, System (the Playing tile is gone).
- Artists > albums ("All tracks" first) > tracks; Albums lists every album.
  Tracks are sorted by album, then file name. Play plays the list on
  screen. Hold Play on an artist or album: Add all to queue.
- Tags come from a card index, built by a background thread at low
  priority and cached in `/usr/data/player/index`. Missing tags: artist
  from "Artist - Title" file names, else "Unknown artist" / "Unknown album".
- A file already in the cache is not read again, even if its tags change
  (on FAT each `stat` searches the whole folder: 15 s for 2171 files).
  Delete `index` to read every file again.
- The queue is saved in `/usr/data/player/queue` and kept across restarts.
- Start: the folder listing takes the file type from `readdir` instead of
  a `stat` per file. Splash minimum 0.9 s -> 0.25 s.
- On the V1 (2026-12-09 16:17-16:20), measured:
  - card read in 67 ms, Home 250 ms after the player starts;
  - first index: ~25 s for 2171 files, 894 artists, 1032 albums;
  - later starts: cached lists at once, re-check under 2 s;
  - RSS 2.4 MB.
  - Artists > artist > tracks seen on the panel (keys sent by ADB).
- Host tests cover Artists, Albums, Add all and the saved queue.
- Restart over ADB: `start-stop-daemon -S -b -x /usr/data/player/start.sh`
  (a two-line script on the V1 that runs `/usr/bin/hiby_player.sh` with its
  output in `/tmp/player.log`).
  Superseded 2026-12-14: restart with `adb reboot` (see "Run on the V1").

## 2026-12-09: play queue

- Hold Play (0.7 s) opens an options menu instead of toggling a favourite:
  - Library or Favourites, on a track: Play next, Add to queue,
    favourite, Show queue.
  - Library, on a folder: Add folder to queue, Show queue.
  - Now Playing: favourite, Show queue, Clear queue.
  - Queue: Play now, Move to top, Remove, Clear queue.
- Queued tracks play before the list goes on; gapless, like the list.
  Up to 512 tracks. Not saved: a restart empties the queue.
- Home has a seventh tile, Queue. The Now Playing tile is now "Playing".
- Now Playing shows QUEUE on the ribbon and in the next-track footer when
  the track came from, or the next one comes from, the queue.
- Host tests: 54 checks pass. On the V1 (2026-12-09 16:04): new Home with
  the Queue tile draws. Queue keys not yet tried there.
- Restart note (16:00): after a reboot, `nohup ... &` from `adb shell` was
  killed when the shell closed. `start-stop-daemon -S -b -x
  /usr/bin/hiby_player.sh` keeps it running.

## 2026-12-09: start screen, opens on Home

- A start screen (pixel "V1" on the ribbon) is drawn at once, before the
  card is read, for at least 0.9 s. Before, the panel kept the last
  picture of the previous run until the first draw.
- Every start opens Home. If the last track is still on the card, the
  card shows RESUME and the cursor sits on Now Playing: Play resumes it
  from the saved position.
- On the V1 (2026-12-09 15:51): start screen at 1 s, Home by 3 s.
  Keys of the new screens tried by the owner: "felt damn good".

## 2026-12-09: Home, favourites, settings, seek, resume

- Home (Back at the card root): Now Playing card and six tiles: Library,
  Now Playing, Favourites, Playback, Display, System.
- Favourites: hold Play (0.7 s) on a track in the library or in Now
  Playing to add or remove it. Saved in `/usr/data/player/favorites`.
  Play acts on release now, so a hold can mean something else.
- Playback: shuffle, repeat (off / all / one), sleep timer (15-90 min,
  pauses), resume position (saved every 30 s, on pause and on exit).
- Display: screen timeout (15 s to never), brightness (6 levels).
- System: battery, card free space, volume, favourites, build date.
- Now Playing: press Next/Prev skips (after 0.42 s); hold seeks
  (3, then 8, then 20 s steps). Header flags SHUF / REP / FAV.
- Volume keys work on every screen.
- Host tests cover all of this (46 checks). On the V1: only that the
  build runs and draws. Keys for the new screens not yet tried there.

## 2026-12-09: Mono look

- The owner rejected an anti-aliased redesign (DejaVu Sans, album tile,
  rounded shapes) the same night as "even uglier". Replaced by a 1:1 copy of
  the Rockbox Mono theme (`archive/rockbox/theme/v1-mono.*`): same positions,
  colours and bitmap fonts (18-Fixed, Helvetica Bold 12 and 35, from
  `work/rockbox/fonts`, made into `src/font_data.c` by `tools/gen_font.py`).
- Browser: 22-pixel strip (folder name; clock and battery, or the volume for
  1.5 s after a volume key), amber selection bar, 13 rows, thin scroll bar.
- Now Playing: clock / "paused" / battery, "Track N of M", big elapsed time,
  title and artist, codec, rate and bitrate, amber progress, volume in dB.
- Text: UTF-8, Vietnamese and CJK (18-Fixed has 31,441 glyphs); decomposed
  macOS names (accents, Hangul) are composed. Tags are UTF-8; album is read.
- Play on the track that is playing shows Now Playing (no restart).
- Holding Next/Prev repeats and speeds up (1, 3, 8, 25 rows); a press at
  either end wraps. Held skip in Now Playing does nothing.
- Folder cap 512 -> 4096 (`Music/` has 2171 files). Binary 1.6 MB, RSS 4 MB.
- Fixes: the screen timeout counted from boot (a late start stayed dark);
  the backlight is turned on at start.
- **Confirmed on the V1 (by ADB, 2026-12-09):** browser and Now Playing draw
  as above with real files. **Not confirmed:** the keys and hold-to-scroll.

## Buttons

| Key | Browser | Now Playing |
|---|---|---|
| Play/Pause | open folder or play file | pause or resume |
| Next | cursor down | next track |
| Prev | cursor up | previous track (restarts after 3 s; within 10 s of a Next, back to the place left) |
| Vol+ / Vol- | volume 0-20 | volume 0-20 |
| Next / Prev held | faster, then a letter at a time (sorted lists) | seek |
| Power | parent folder | short press: screen off (keeps playing), any key wakes it; hold 1 s: back to browser |

## Layout

- `src/decode.c`, `src/vendor_impl.c`: FLAC, MP3, WAV and AIFF (`third_party/`, see its README)
- `src/feed.c`: reader thread and its 1.5 MB buffer; `src/engine.c`: playback thread
- `src/audio.c`: ALSA (device) or paced stub (host); `src/pcm.c`: 32-bit samples to 24 or 16 bits
- `src/faults.c`: writes sound breaks and crashes to `/usr/data/player/faults.log`
- `src/gfx.c`, `src/font_data.c`: framebuffer (`/dev/fb0`, RGB565) and bitmap fonts
- `src/input.c`: evdev keys on `event0`, `event2`, `event3` (`docs/hardware.md`)
- `src/ui.c`: all screens; `src/library.c`: folder listing
- `src/index.c`: card index of tags for Artists and Albums (background thread)

## Build and test

```sh
make test                    # host: decoder test, UI render check, PNG screens
KEEP=1 sh tests/run_ui.sh    # keep the screens and print their folder
make device CC=$HOME/x-tools/v1/bin/mipsel-linux-gnu-gcc OUT=build/player.v1   # glibc 2.22 toolchain
make elf-report OUT=build/player.v1   # fails above GLIBC_2.22
```

The V1 has glibc 2.22. Check the built ELF's required GLIBC symbol versions and reject anything newer than GLIBC_2.22; see [build and deployment](../docs/build.md).

## Run on the V1

The flashed launcher starts `/usr/data/player/bin/player` with the card as
its music root. To try a new build, keep the old one, push the new one and
restart:

```sh
adb shell 'cp /usr/data/player/bin/player /usr/data/player/bin/player.bak'
adb push build/player.v1 /usr/data/player/bin/player
adb shell 'chmod 755 /usr/data/player/bin/player'
adb reboot
```

If the new build does not come up (black screen; `adb shell cat
/tmp/v1-player-launcher.log` says why), put the old one back:

```sh
adb shell 'cp /usr/data/player/bin/player.bak /usr/data/player/bin/player'
adb reboot
```

Running `start-stop-daemon -S -b -x /usr/data/player/start.sh` while a
player runs started a second one (2026-12-14); reboot instead. Since
2026-12-16 a new build refuses to start while another player holds
`/tmp/v1ctl` ("a player is already running", exit 3), and `player --help`
or an unknown option prints the usage instead of starting a player (exit 2).
An older binary still on the V1 does not have these checks.
`nohup ... &` from `adb shell` dies when the shell closes. `PLAYER_AUTOPLAY=1` starts playback on the first entry (test
hook).

## Test music on the V1 (2026-12-08)

`/usr/data/player/music/` holds two generated test tones (FLAC and MP3), and
`/usr/data/player/volume` is set to 4. Delete them when done. Nothing was
written to the SD card.
