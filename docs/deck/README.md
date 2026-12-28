# Scripts for the Deck

Copy the `.sh` files to a folder `deck` on the card. They show in Deck > Scripts: Play
runs one, Play again stops it, Prev and Next scroll.

- The first lines may say `# name: ...` and `# about: ...`.
- 36 letters fit on a line. `$DECK` is the folder. There is `ping`, `wget`, `awk`,
  `nslookup`, `traceroute`, `wpa_cli`; no Python, no `curl`.
- They run as root: only put there what you have read.

| File | Does |
|---|---|
| `who-is-home.sh` | the machines on this Wi-Fi, new ones marked |
| `where-it-breaks.sh` | Wi-Fi, router or Internet: the first that fails |
| `watch-the-line.sh` | runs all night, notes when the Internet drops |
| `double-songs.sh` | songs that are on the card twice; deletes nothing |

## logins.txt, for Deck > 2FA Vault

One login a line in `logins.txt` on the card, fields split by ` | ` or a tab:

```
name | user | password | 2FA secret | steps
Lab  | an   | s3cret   | JBSWY3DPEHPK3PXP | ssh an@lab{enter};{pass}{enter};{code}{enter}
Mail | me@example.com | s3cret | JBSWY3DPEHPK3PXP
```

Each press of Play types one step into the computer on the cable. Without steps: user,
Tab, password, Enter; then the code, Enter. `{user}` `{pass}` `{code}` `{tab}` `{enter}`
`{wait}` (half a second) stand for those.

Then hold Play: **Lock them with a knock**, and **Erase the card's files**. The safe is
on the V1's internal memory (ChaCha20, HMAC-SHA256, the key from the knock by PBKDF2). It
keeps out whoever finds the V1. It does not keep out somebody who can copy its memory and
has a fast computer, because a knock is short; and a card may keep an old copy of an
erased file. The computer has to use a US or ABC keyboard: with Vietnamese Telex on, a
user name comes out wrong (password fields switch it off by themselves).
