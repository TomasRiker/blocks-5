---
paths:
  - "Blocks5/src/{file,file_archived,file_real,filesystem,progressdb,transfer,campaign,gs_selectlevel,gs_menu,whatsnew,main}.{cpp,h}"
  - "Blocks5/src/manager.h"
  - "Blocks5/src/util.cpp"
  - "WebBuild/web_transfer.{cpp,h}"
  - "Blocks5/data/menu.xml"
  - "Blocks5/data/selectlevel.xml"
---

# The virtual filesystem, the progress database and the Manager

**Virtual filesystem.** `FileSystem::openFile` serves either a real file or a member of a zip archive,
selected by path syntax: `archive.zip/file.png` (no password), `archive.zip<plaintextpw>/file.png`, or
`archive.zip[encryptedpw]/file.png` (password encrypted with `PWEncrypt`; see `decryptPassword` in
`util.cpp`). A member is found without case on every platform, where minizip's own default ignores it
under Windows alone: an archive has to hold the same members wherever it is played, so a campaign stores
one track for two names that differ only in case.

**A file's name is Latin-1 to the game, and UTF-8 to the browser and to Windows under its UTF-8 code
page.** The game holds all its text in Latin-1, file names included — a level or campaign saved as *Bär*,
a skin or a track named in a level. Under Linux, and under Windows with a Latin-1 code page, those bytes
go to the file system as they are. Emscripten decodes every path with `UTF8ToString` and lists names as
UTF-8, and a lone `0xE4` is U+FFFD to it, so unconverted, *Bär* and *Bör* would be one file; Windows'
optional UTF-8 code page (*Beta: Use Unicode UTF-8 for worldwide language support* in its region settings)
does the same to the ANSI calls this MultiByte build makes. `FileSystem::namesAreUtf8` says where: the
browser always, Windows by `GetACP()`, Linux never, since a name there is the bytes the game wrote and a
file saved before would not be found under a converted name. There `FileSystem::platformName` converts
every path on its way out, name by name so that a folder is the same folder whatever follows it —
`openFile` hands `File_Real` and `File_Archived` the converted one, and `renameFile`, the folder calls,
the file dialogs (`transfer.cpp`) and `web_transfer.cpp`'s export and staging do the same — and `gameName`
every name a listing gives back and every path a file dialog does. **What a path starts with of the game
folder or the user directory goes on as it stands**: the platform hands both over in its own encoding — a
Documents folder under a player's name with an umlaut in it — every path the game builds starts with one
of them, and the files opened outside the class, `config.xml` through TinyXML, the log and a video, are
named in ASCII on top of them and never pass `platformName` at all. A member of an archive keeps its
bytes: the archive holds them and no file system sees them. A name the platform holds with a character
beyond Latin-1 stays as it is both ways, because a player's IndexedDB can hold a file named with a U+FFFD
from Latin-1 bytes read as UTF-8, and a Windows folder can be named in any script, and that has to stay a
file the game lists and opens. The three bytes of a UTF-16 surrogate are no such character - the browser
and Windows read them as U+FFFD - and convert like any other Latin-1. A name over 255 bytes of UTF-8 is
not written in the browser: its file system would keep it and list it cut short, where no list of the
game's finds it. `mobile.js` saves *Bär*, *Bör* and two names of a surrogate's bytes, lists and loads
them, plants a name with a U+FFFD and tries one too long, and `dialogs.sh` tries the Windows half
natively, where `B5_UTF8_NAMES` has a hooks build convert under Linux too (`testing.md`).

**`renameFile` renames where the platform can and copies where it cannot** — across a mount, since the browser
stages an upload outside the home directory, and for a member inside an archive, which has no name on disk.
The destination is replaced in one step and never deleted first, which would open a window in which neither
name exists: `rename()` does that under POSIX, and `MoveFileEx` under Windows, whose `rename()` refuses an
existing destination; `deleteArchivedFile` puts its side file in place the same way. Three callers want
exactly that — `retireShadowingCopies`; `Campaign::save`, whose swap otherwise wrote the whole archive a
second time; and the progress database's crash-safety file.

`pushCurrentDir`/`popCurrentDir` maintain a search root, which is how `main.cpp` mounts `data.zip[...]` as the
asset root (the commented-out `fs.pushCurrentDir("data")` beside it switches to loose files for development).
User-writable state — saves, progress, custom levels, screenshots, videos — lives under
`getAppHomeDirectory()` = `My Documents\Blocks 5\` (under Linux `$XDG_DATA_HOME/blocks5/` or
`~/.local/share/blocks5/`), and beside the executable only where none of those can be had — an absolute
path even then, since once `data.zip` is mounted a relative one resolves inside the archive.

**Levels, campaigns and skins have two roots, and the game folder wins.** What ships stays beside the
executable and is read from there, so it is always as new as the program; the user directory holds only what
the player made or imported. `FileSystem::resolveContentPath("levels/skins/space.zip")` asks the game folder
first and falls back to the user directory, and `isShippedContent` — "it exists in the game folder" — is
simultaneously the definition of undeletable, un-overwritable and un-saveable-over. The paths are absolute on
purpose: a relative one would be resolved inside the mounted `data.zip`.

The order matters and the other one is wrong. User-first lets a stale copy shadow a fresh shipped file — an
installation carrying a private copy of the campaign, the four skins and the two examples, frozen at whatever
version first installed them, is how a skin marker went missing on a machine that had just built the current
sources. Game-first has one cost, and it is why both editors refuse to save under a shipped
name: such a file could never be loaded again.

**The two example levels belong to the player even though they ship with the game**, and for them the order is
reversed: `FileSystem::belongsToPlayer` knows them by name, `isShippedContent` says no for them, and
`resolveContentPath` looks in the user directory first, falling back to the game folder's copy as a template.
The two halves belong together — allowing the save while still answering from the game folder would write a
file that could never be read back. The list is hard-written rather than a directory listing because a working
tree also holds the forty-two campaign sources.

They are not copied on a first start — they are listed and
loadable straight out of the game folder, and the player's own version appears the moment they save one, so an
untouched installation keeps getting the newest examples and Delete stays greyed until there is something of
theirs to delete. That is why the Manager asks `Transfer::isRemovable` ("is there a copy in the user
directory") rather than `isBuiltIn`.

**Each folder in the user directory gets a `readme.txt` when it is created**, by `main.cpp` out of `data.zip`,
where the texts are `data/readme_*.txt`. They speak of "this directory", so nothing puts them beside the game,
where a player would look for screenshots in vain. They are written after `data.zip` is mounted and
`.initialized` is there, so that a damaged archive does not leave a half-made user directory behind.

**On the first start of 1.2.0 the old copies are set aside.** `retireShadowingCopies` in `main.cpp` renames
every file in the user directory whose name the game folder also has to `<name>.bak` — renamed and not
deleted, because there is no way to tell from outside whether somebody edited one. `.bak` is inert everywhere:
every lister filters on the exact extension, and `convertPath` recognises an archive by `.zip/`, not `.zip`.

**What is new shows after an update, until the player has closed it.** `.initialized` gets the new version in
`runTheGame`, long before there is a menu, so `main.cpp` puts the version played before into `.updated_from`
(`WhatsNew::rememberUpdate`) and the dialog deletes it when it is closed: a game that ends before that shows it
at the next start, and a second update in between still shows everything since the version the player knows.
`GS_Menu::announce` brings up one thing at a time and in this order: what is new, the CRT offer and the word
that the update check is off. A player who has never played gets no news. `LinuxBuild/test/whatsnew.sh` has the
table, and `-lastplayed 1.1.2` (`?lastplayed=1.1.2`) shows it without an update.

**`ProgressDB` keys on the campaign's bare filename, not its path**: a full-path key would silently reset
everyone's 42 levels the moment `blocks.zip` moved from the user directory into the game folder — no error,
nothing in the log, just a progress bar back at zero. `keyFor` strips the directory on the way in and out,
which migrates a `progress.zip` written with paths by reading it. Case
is **not** folded there, deliberately: under Linux `Blocks.zip` and `blocks.zip` are two different campaigns,
and joining their solved sets could never be undone.

**It holds nothing.** `query()` reads the file and `markSolved()` reads it, adds and writes it back; there is
no map that lives for the process. That is what makes the Manager able to import, merge and delete a progress
at all — a copy in memory would answer from what was there at startup, the next completed level would write it
straight back over the import, a delete would undo itself within one level, and merging would need a `clear()`
the class never had. Merging then needs no code of its own: read the imported file and mark everything solved.

The reads are per frame — `getLevelStatus` and the progress bar are both inside `GS_SelectLevel::onRender` —
so the screen keeps the answer while it is shown and re-reads in **`onGetFocus`, not `onEnter`**: coming back
from a played level is a *pop*, and `popGameState` gives the state underneath the focus without entering it
again, so a level just solved would still be shown unsolved. The count is clamped to the campaign's length, or
a merged database would draw the bar past its own frame and label it *45/42*.

**A save must not destroy what it is replacing.** Writing a member into a zip rebuilds the archive without it
(`deleteArchivedFile`) and appends the new one, and where the member was the only one the rebuild leaves
nothing, so the old archive is gone before the new one exists — for the progress database, every save, and a
crash or full disk in that window took everything. The database is renamed to `progress.zip.saving` first and
that file deleted only once the new one stands; `query()` puts it back where the real file is missing or
unreadable, and deletes it where the real file reads. The invariant: **the backup exists exactly while a save
is in flight**, so one found lying about is from a run that died, and leaving it would mean the next unrelated
fault restores a database months out of date.

That parse trusts nothing, because the Manager imports this file and it is therefore a stranger's: no root
element, no `campaign` attribute and a level index that is negative or absurd are all skipped rather than
crashing.

**A file of the game's own that is missing or damaged ends the game with `missingFileError()`**
(`fatalerror.h`), the window with a mail to the author, because the installation is broken; one of a player's or
of somebody else's level is a toast and a fallback. Which archives are the game's own is a list,
`FileSystem::isGameArchive` — `data.zip`, `blocks.zip` and the five skins — and not a look at the disk like
`isShippedContent`, which cannot know a file that is not there: a new skin has to be added to it. Four places ask:

- `openFile`, for whatever is read out of one of them and is not there, cannot be read or has a wrong checksum
  (`File::isDamaged`). What may be missing has to be looked for with `fileExists` first. The exception is a
  `blocks:` track that a whole `blocks.zip` does not hold: the name comes out of anybody's level.
- `Level`'s skin loading (`endIfShipped`), for an archive that is missing or cut short, which `fileExists` only
  answers with no, and for a file that will not load.
- `GS_SelectLevel::onEnter`, where `blocks.zip` has not made it into the list. That is also what a tree that was
  cloned and never packed looks like, and `LinuxBuild/build.sh` warns about it after every build.
- `WhatsNew`, whose changelog lies beside the archives as a plain file: missing, or without a single version in it.

**A level somebody sent you is played from the level select screen, not from the editor.**
`Campaign::loadSingleLevels` builds a campaign that exists as no file: every loose `*.xml` in both
level folders — the game's examples and the player's own — listed last in the campaign box under
`$LS_SINGLE_LEVELS`. The editor gives the
puzzle away by design — `level.cpp`
skips the darkness there (`throughGoggles`) and `teleporter.cpp` draws a line to every
teleporter's destination.

It carries **no progress**, and that is what `isSingleLevels()` is asked about in five places: every
level is unlocked, finishing one records nothing, the run ends back at the selection instead of at the
next level, and both the *next to do* button and the progress bar — frame, label and all — are hidden.
A bar that can never move reads as a fault, not as an empty one. Levels that have nothing to do with
each other have no order to earn.

The list is sorted by the **localized title**, not by filename: that is the line the player reads.
Getting it means parsing each level's XML for the one `title` attribute (`readLevelTitle`), cheaper
than a `Level::load` with all its objects and skins but still a parse per file at dialog entry. The
caption is `formatSingleLevelCaption` — `Title (filename.xml)` — because three levels called *Unnamed
Level* are otherwise indistinguishable, while inside a campaign the filename would say nothing but
`level_2.xml`.

**The whole select screen is keyboard-operable.** Left and right step through the levels, Home and End
jump to the ends, Return plays, Shift+Right is *next to do*, and up and down change the campaign. The
last four go through `GS_SelectLevel::onUpdate` only while the campaign list does **not** hold the
focus, because those are exactly the four keys `GUI_ListBox::onKeyEvent` handles itself; left, right and
Return are unconditional, since the list ignores the arrows and forwards Return for want of a submit
button. Everything runs through `pressButton`, which asks `isActive()` and `isReallyVisible()` first —
otherwise Return would start a locked level the mouse cannot even click.

**One Manager button in the main menu** opens a dialog that imports, exports and deletes, on all three
platforms — `src/transfer.cpp` over `WebBuild/web_transfer.cpp` in the browser, `GetOpenFileNameA`/
`GetSaveFileNameA` under Windows and `zenity`/`kdialog` under Linux, behind one interface: `beginImport`
starts it and `pollImport` is asked each tick, so an asynchronous dialog and a modal one look the same
to the caller.

`Menu.ManagerPane` holds the five kind radios in 92px columns, the list, *Refresh*, and a bottom row of
*Import*, *Export*, *Delete* and *Close* spread over the window's width. The two rows span the same
x=10..486 without sharing a grid: the captions decide the first width — "Zusammenfuehren" and
"Aktualisieren" are what the 92 is for — and forcing that grid on the second would leave a hole where a
fifth button would be. Import needs no selection and comes first; Export and Delete work on the
selection and grey themselves out without one.

**The progress database is the fifth kind, and it goes round the directory machinery rather than through
it.** It is one file, with one name, in the user directory *itself*, and nothing of the sort ever ships —
so `directoryFor` names it outright. An empty subdirectory would have been the obvious answer and is a
trap: `list()` would then read the game folder's own root, where `data.zip` lies, and `remove()` would
point at whatever it found there. `classify` recognises it by a `progress.xml` inside the archive, which
a zip's table of contents answers without the password, and `install` refuses one that does not parse —
the same guard a campaign has, so a damaged file cannot destroy a good one of the same name.

`Menu.ConfirmPane` asks before a delete and before an import replaces anything, and comes up in front of
the Manager wherever it stands in `menu.xml`: `askConfirmation` focuses its window, and `focus()` brings
an element and every parent of it to the front. Three columns, of which the middle carries *Merge* and is
shown only for a progress database, so *Yes* and *No* keep their places either way; the text is wrapped,
since the code sets it and a filename can be any length. **The two buttons are renamed for an import** —
*Replace* and *Cancel* — because yes and no are no answer to a question that offers replacing and
merging.

**Both questions name the file**, where each language's sentence wants it: `$TR_CONFIRM_DELETE` and
`$TR_CONFIRM_OVERWRITE` carry `%FILE%`, which `namingFile` in `gs_menu.cpp` replaces with the name once the
sentence is localized. A translation that leaves the placeholder out still gets the name, after its
sentence, since what is about to go is the point of asking. The progress database's two questions name
none: there is only ever the one.

`Transfer::targetName` and `wouldReplace` are what a caller asks *before* the copy, and `install()` is
built on the same two, so the name asked about and the name written cannot drift apart. The whole import
waits for the answer, `finishImport()` included — in the browser that call deletes the staging file the bytes are in.

**`Transfer::isBuiltIn` keeps no list**; it asks whether the file exists in the game folder — and answers no
for the seven files that belong to the player. Three callers, all the same rule: an import must not take such
a name, and neither editor may save under one. Delete goes through `isRemovable` instead, the stricter
question. `Transfer::list` returns the union of both roots, sorted, and lists a name found in both once:
nothing can be saved or imported under a shipped name, so the only such name is an example level the player
has saved a copy of. Case is the file system's problem rather than a hand-rolled comparison's, which is right:
on Windows `Blocks.zip` *is* `blocks.zip`, and `fileExists` says so.

**A finished import updates the open list.** `pollImport` runs every tick from `onUpdate`, because the
browser's file dialog cannot be modal — so when it completes with the Manager still open, it switches the
kind radio to whatever `classify` decided, re-reads the list and selects the new entry. That is why the
pane deliberately stays open across the file dialog, export included: the Manager is a place you keep
working in. Escape belongs to the topmost pane: the confirmation first, then the Manager, and only with
both closed does it quit the game.

**Import takes one file and works out what it is** — `Transfer::classify`, by content wherever content can
say: an Ogg page carrying Vorbis's identification header is music (`OggS` alone would take an Opus file the
game cannot play), an XML whose root is `<Level>` is a level, and a `.zip` in any case is a campaign if it
holds `campaign.xml`, a skin if it holds `tileset.xml` or `sprites.png` and a progress database if it holds
`progress.xml`. The archive is the one known by its extension, since that is how `convertPath` sees into one
at all. Anything else is refused, and so is anything over 64 MiB, on the desktop asked of the disk before a
byte is read. The browser stages the upload outside the home directory (C hands JS all three possible staging
paths and JS picks one by extension, so C still composes every path), `sanitizeFilenameStem` reduces the name
to `[A-Za-z0-9_-]`, and only then does anything reach IndexedDB.

**An import replaces a file of the same name**, for all four kinds alike, and `Transfer::install` is the
whole rule: sanitized stem, plus the kind's extension, plus a copy. Not a swerve to `stem_2`, because a
skin's filename *is* its identity — a level says `skin0="space"` and `Level::getSkinFilename` looks for
`levels/skins/space.zip`, so `space_2.zip` would leave every such level exactly as broken, only without a
visible cause — and the weaker form holds for the rest: a new version of your level means *your* level. A
re-imported campaign therefore keeps its progress, since `ProgressDB` keys on the filename.

The one refusal is `isBuiltIn`. `install` reports through `bool* p_replaced` whether it landed on an
existing file, so the toast says **Replaced** rather than **imported** — the only sign the player would
otherwise get that something of theirs is gone. A campaign is checked with `isImportableArchive` *before*
the copy, so a damaged archive cannot destroy a good one of the same name.

**What export writes is a plain copy.** That matters for skins: four of the five shipped ones are packed
with a password, and decrypting them on the way out would be a back door around the very protection they
are packed for. The recipient cannot open such an archive — but can still *use* it, because the password
rides along inside it as `password.txt` and `Level::getSkinFilename` reads that out of any skin archive
whatever its filename. A skin somebody made themselves has no password anyway, and that is the one people
actually share.

**A level can borrow the shipped campaign's music**: `musicFilename="blocks:music2.ogg"` resolves through
`Campaign::resolveMusicPath` to `levels/campaigns/blocks.zip[pw]/music2.ogg` instead of a file beside the
level, and `Campaign::save` deliberately does *not* pack such a track — it is already on every machine.
Without it a browser author has no music at all, since nothing can put an `.ogg` next to a level.
