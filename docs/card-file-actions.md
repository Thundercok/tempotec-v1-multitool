# Card file actions

Open **This V1 → Card**. Press Play to open a folder or preview a file (songs
play). Hold Play on the list to open **Card Actions**. The menu also works in an
empty folder.

## Copy and move

1. Highlight an entry, hold Play and choose **Mark / unmark**. Repeat to select
   multiple entries, including entries in different folders. With no marks,
   actions use the highlighted entry.
2. Choose **Copy to clipboard** or **Move to clipboard**.
3. Open the destination folder, hold Play and choose **Paste here**. Review the
   confirmation and select Continue.

Existing destination names are never replaced. A copy is assembled under a
hidden staging name and renamed to the destination only after its files and
directories are synced. Directory copies do not follow links.

If power is lost during a copy, open Card and choose **Resume copy** or
**Roll back staged copy**. Resume checks staged files in bounded chunks and
re-copies an incomplete or changed file. Rollback removes the staging tree in
small steps. Back during a copy pauses it and leaves the transaction available
for recovery. The destination remains untouched until the copy commits.

Moves, renames and trash operations still use a single filesystem rename; the
recovery journal covers copies.

## Names and trash

- **Rename** changes one entry. **Rename marked** gives marked entries a prefix
  and consecutive numbers, preserving file extensions. Names are applied in mark
  order and conflicts are skipped.
- **New folder** creates a folder in the current location. In the name editor,
  Prev/Next selects characters or actions; Play adds or selects one. Hold Play
  saves, and Back cancels.
- **Move to trash** preserves the original folder layout under `.trash`.
  **Open trash** lets you browse it; select an entry and choose **Restore from
  trash** to return it to its original path. Existing names are not overwritten.

The player refreshes its card library after changes. External playlists and saved
paths may still refer to old names after a move or rename. Stop playback before
moving or renaming the playing file or a folder containing it.
