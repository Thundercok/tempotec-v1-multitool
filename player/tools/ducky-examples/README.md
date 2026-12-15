# Ducky examples

Harmless, illustrative scripts for the V1's BadUSB (HID keyboard) page. They
only type visible text into whatever window has focus; none steals data,
installs anything, or attacks a machine. Use them only on computers you are
allowed to use.

Put your own `.txt` scripts on the SD card under `ducky-examples/` and pick one
in the player. See `src/ducky.h` for the full command list.

- `type-hello.txt` — types "hello" at the cursor (needs a focused text field).
- `hello.txt` — on Windows, opens Notepad via the Run box and types a line.
- `macos-note.txt` — on macOS, opens TextEdit via Spotlight and types a line.
- `linux-note.txt` — on Linux, opens a terminal (Ctrl+Alt+T) and echoes a line.
