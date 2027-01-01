# Feature ideas

These ideas are parked for later. Neither is implemented or scheduled.

## Data Regen

Generate Reed–Solomon parity for selected files in groups of blocks. Store
parity and block checksums separately so damaged or missing blocks can be
identified and reconstructed into a new file. For example, 100 data blocks
with 10 parity blocks can recover up to 10 known missing blocks per group.

Keep originals untouched and make recovery explicit. Parity on the same card
does not protect against losing the whole card; allow copying it elsewhere.
Bound memory by processing one group at a time and measure speed on the V1.

## Audiobook Forge

Convert user-provided EPUB files into chapter audio offline. Extract the
reading order and text, synthesize it in chunks with a lightweight engine
such as eSpeak NG, and write chapter files to an output folder. Keep the
source book unchanged and allow interrupted jobs to resume.

Evaluate voice availability, intelligibility, output size, CPU time and peak
memory on the V1 before choosing a format and implementation.
