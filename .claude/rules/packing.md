---
paths:
  - "Blocks5/pack.sh"
  - "Blocks5/zip_*.bat"
  - "Blocks5/stage.bat"
  - "Tools/strip_comments.py"
  - "Tools/archive_current.py"
  - "Tools/find_python.bat"
  - "Blocks5/levels/**"
  - "Blocks5/data/*.xml"
  - "Blocks5/data/languages.txt"
  - "Blocks5/src/campaign.cpp"
---

# Packing data.zip, the skins and the campaign

**`Blocks5/pack.sh` is all four in one, without Windows**, using the distribution's `7za` and
`optipng`. Only `7za` is required and its absence stops the script; `optipng` and `python3` are each
a note and a step skipped, since what they change is the size of the archive and not whether the game
can read it. `7za` and not Info-ZIP's `zip -P`, although both write traditional ZipCrypto: Info-ZIP
sets bit 3 of the general purpose flags, writes sizes in a trailing data descriptor, and takes its
check byte from the time of day rather than the CRC.
`./pack.sh` does everything; `data`, `skins`, `campaign` narrow it; `--optipng` adds the slow step.

**On Windows an archive is packed only when that would change it.** The three `zip_*.bat`, and so
`Build.bat`, ask `Tools/archive_current.py`, which compares names, sizes and CRCs of the sources (the
stripped copies, where there are any) with the archive's own directory. Time stamps of the sources do not
count, an archive older than its script does, since the script holds the password and the switches. Without
Python every archive is packed every time. `Build.bat /rebuild` deletes them first. `pack.sh` always packs.

**`optipng` is opt-in, and that is not about the time it takes.** It works in place, on the tracked
PNGs in `data/` and `levels/skins/*/` rather than on copies headed for the archive, so asking for it
leaves those files modified in the working tree: same pixels, different bytes. Measured over the five
it touches, the whole saving is 169 bytes. A step whose output is archives that are not in Git has no
business dirtying files that are, so it happens only when asked - as `/optipng` is in `Build.bat`,
`zip_data.bat` and `zip_skins.bat`, which give the same reason. `--no-optipng` is rejected by name rather than as an unknown argument,
because it asks for what happens anyway and a caller deserves to be told which way the default went.

**`levels/campaigns/blocks.zip` is a build product**, and why it must be rebuilt matters before
editing a level: `Campaign::load` serves a campaign's levels loose wherever all of them lie in
`levels/` — true in a working tree, never on an installed game, since `stage.bat` ships the archive
and the two examples and not the 42 sources. So a level edited and not packed changes what a
developer sees and nothing a player sees, with no error anywhere. `pack.sh campaign` and
`zip_campaign.bat` (which `Build.bat` calls) rebuild it from `levels/level_NN.xml`, numbering members
the way `makeMemberName` reads them back — entry *i* is `level_{i+1}.xml`, so the padded names in
`campaign.xml` are display text only.

**All 54 members have a source in the tree**, which is what lets the archive be untracked: 42 levels
and eleven music tracks loose in `levels/`, `campaign.xml` in `levels/campaigns/blocks/` — a source
folder beside the archive, the same idiom as `levels/skins/<name>/`. Neither script reaches into the
archive it replaces, which cannot work once the file is a build product. Verified against the last
committed archive, which held the first 53: the same members, every one byte-identical. Each script takes
every member by its name and fails where one is missing - a wildcard over the tracks would succeed with one
gone, and take a stray `music*.ogg` along.

**`stage.bat` and `LinuxBuild/package.sh` put together the same folder**, one for the setup and the Zip of
Windows, the other for the Zip of Linux. A file that players need goes into both, its license too, unless it is
for Windows alone. Neither notices what the other has.

**The music is Ogg Vorbis at quality −1, 45 kbit/s nominal**, the setting the first ten were exported
with from Adobe Audition. A track that arrives as a WAV keeps it beside its OGG as the source
(`music3.wav`, `music11.wav`). `music11.ogg` is `oggenc -q -1` over its WAV lowered by 0.50 dB: that
puts it at −13.98 LUFS, the median of the other ten (−12.0 to −17.7), and keeps every decoded sample
under full scale, where the encoder lifts the peaks by about 1.3 dB at this bitrate. No fades — the
tracks loop from their first sample — and an encode decodes to exactly as many samples as its WAV
holds, which is what keeps the loop seamless.

**XML and `languages.txt` reach `data.zip` without their comments.** `Tools/strip_comments.py` writes
stripped copies into a staging directory the packing scripts pack from, which is why `pack.sh` and
`zip_data.bat` call `7za` twice: images, sounds and the demo out of `data/`, XML and text out of
staging. Python does the stripping and is the one thing Windows packing has no bundled tool for —
where it is missing both scripts say so and pack those files as they stand. A note, not a stopped
build.

`languages.txt` is the easy half: `Engine::loadStringDB` reads a line at a time and its comment branch
does nothing, so a `//` line can go whole, and the byte order mark in front of the first stays. The blank lines around one stay, because that parser counts
them and the next text line flushes the count into the string. Named explicitly rather than `*.txt`,
for the same reason the packing scripts name `password.txt` rather than globbing: a pattern sweeping
up every text file would one day take a line out of a password.

A comment is removed only if it has its lines to itself — a guard, not tidiness: a level stores one
tile id per character inside `<Row>`, so `<!--` is simply tiles 60, 33, 45, 45, and to a parser that
starts a comment, swallowing everything to the next `-->`. Asking whether the file is well-formed does
not help, because it *is*: ElementTree reads `<Row>aaa<!--bbb</Row><Row>ccc-->ddd</Row>` without
complaint. A row of tiles always has data before it on its line; a comment in a dialog never does. One
written after something else on the same line is reported and kept.
