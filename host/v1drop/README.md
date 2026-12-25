# v1drop

Copies new music from the Mac to the TempoTec V1 over USB (ADB).

Put albums in `~/Music/V1`, plug in the V1, and run:

```sh
/usr/bin/python3 host/v1drop/v1drop.py
```

Files go to `From Mac/` on the card, in the same folders. They show under
Folders at once, and in the library after the player's next start.

It needs `adb` (`brew install android-platform-tools`) and the enable-adb
firmware. ADB must be on, not USB storage.

| Command | What it does |
|:---|:---|
| `--dry-run` | Shows what would be copied. Does not use adb. |
| `--status` | Counts, problems, free space on the card. |
| `--again` | Compares every file with the V1 again. Songs you deleted on the V1 come back. |
| `--source DIR` | Another folder. `$V1DROP_SOURCE` does the same. |
| `--install` | Copies automatically: checks the folder every 60 s. |
| `--uninstall` | Turns that off. |

Exit codes: 0 done, 1 some files not copied, 2 setup problem, 3 V1 not
attached, 4 no usable card, 5 card full, 6 another run is active.

## What it copies

- Songs the player opens: flac, mp3, wav, aif, aiff.
- lrc, cue, m3u, m3u8. Also jpg and png in a folder that has songs.
- Other audio (m4a, ogg, opus and so on) is listed, not copied.
- Hidden files, links, and files still being downloaded are skipped.

## What it will not do

- It never deletes a song and never replaces a different file. It tells you.
- A song you delete on the V1 stays deleted. The list of finished files is
  `~/Library/Application Support/V1Drop/state.json`.
- It does not follow changes: rename a folder on the Mac and it is copied again
  under the new name.
- It keeps 1 GB free on the card.

If the cable comes out, plug it in and run again. The unfinished `.part` file is
removed and sent again from the start.

## Names

Characters the card does not allow (`\ : * ? " < > |`, and a dot or space at the
end) become `_`. Accented letters are stored in their single-letter form (NFC).
The text inside cue and m3u files is not changed, so a cue or playlist that names
a renamed song will not find it.

## Automatic mode

`--install` puts a copy of the script in `~/Library/Application Support/V1Drop/`
and a LaunchAgent named `com.tempotec.v1.drop`. Run `--install` again after
changing the script or the folder. It tries a failing file three times, then
leaves it for a run by hand. The log is `auto.log` in the same folder.

## Remove

```sh
/usr/bin/python3 host/v1drop/v1drop.py --uninstall
rm -r ~/Library/Application\ Support/V1Drop     # also forgets what was copied
```

## Tests

```sh
/usr/bin/python3 host/v1drop/test_v1drop.py     # fake adb, about 45 s
```
