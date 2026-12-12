# Cardputer Player

Minimal MP3/WAV player for **M5Stack Cardputer-ADV** (ESP32-S3 / Stamp-S3A).

The player reads files from a FAT16, FAT32, or exFAT SD card. It plays MP3 and 16-bit PCM WAV
files through the ES8311 codec.
Audio goes to the speaker or to the 3.5 mm jack.
The 240×135 display shows a terminal-style user interface.

## UI screens

| Browse | Now Playing | Recent |
| --- | --- | --- |
| ![Browse](docs/screens/browse.png) | ![Now Playing](docs/screens/playing.png) | ![Recent](docs/screens/recent.png) |

These images use the firmware renderer and fonts with fixed sample data.
See [all UI screens](docs/ui-screens.md) for Settings, System, the view carousel,
and image generation instructions.

## Requirements

- Cardputer-ADV hardware
- [PlatformIO Core](https://platformio.org/) 6.x
- Python **3.10–3.13** for PlatformIO. PlatformIO does not support Python 3.14
  or later. The Makefile automatically uses `python3.12 -m platformio` when
  necessary.
- FAT16, FAT32, or exFAT microSD card with `.mp3` or `.wav` files

## Quick start

```bash
make build          # Compile the firmware.
make flash          # Build the firmware and upload it.
make monitor        # Open the serial monitor at 115200 baud.
make test           # Run the host unit tests.
make test ENV_NATIVE=native-ui  # Run UI and view-navigation tests on the host.
make screenshots    # Generate UI images for the documentation on the host.
make help           # Show command help.
```

You can override the PlatformIO launcher:

```bash
make build PIO="python3.12 -m platformio"
make flash PIO="python3.12 -m platformio"
```

These commands use PlatformIO directly:

```bash
pio run -e cardputer-adv
pio run -e cardputer-adv -t upload
pio device monitor -b 115200
pio test -e native
```

### Download mode (Cardputer-ADV)

Use this procedure when upload fails or the port does not appear:

1. Move the power switch to **OFF**.
2. Hold **G0**. Move the power switch to **ON**. Release **G0**.
3. Run `make flash`.
4. Move the power switch to **OFF**. Then move it to **ON**.

### Charging

Leave the side power switch **ON** while charging.

## SD card format

The player supports **FAT16**, **FAT32**, and **exFAT** through
[SdFat v2.3.1](https://github.com/greiman/SdFat/tree/2.3.1).
You do not need to reformat an exFAT card. The firmware never formats cards.
APFS and NTFS are not supported.

Individual audio files must be smaller than **4 GiB**.
The player rejects larger files before decoding. exFAT support does not add
large-file MP3 support or RF64 WAV support.

If the device shows **No SD card**, do this:

1. Put the card fully into the slot. Turn the power off and on after you
   insert the card.
2. On the Browse screen, press **Enter** to try the mount again.
3. Run `make monitor`. Check for `[sd] mount ok/fail @ … Hz` messages.
4. Check that the card uses FAT16, FAT32, or exFAT and that a PC can read its files.
5. Try a card that you know works. Back up all files before repairing or
   reformatting a card on a PC.

## Suggested SD layout

```text
/music/
  album1/
    track01.mp3
  album2/
    intro.wav
```

The browser starts at the SD card root. It supports nested folders.
The browser skips names that start with `.`.
It also skips names that start with a space or end with a space or period.
Rename these files and folders before playback. Spaces inside names are supported.

File and folder names use UTF-8. The browser and player use the bundled
`efontJA_16` font for these names and for controls. The font includes Russian letters
(`Ё` and `ё`), Japanese characters, and other Unicode characters. The font
does not cover all Unicode characters. Characters outside the font appear as
a missing-glyph box. Long selected labels scroll after a short delay.
Other long labels use `...` at a complete UTF-8 character boundary.
Directory labels keep the end of the path.
The 16-pixel base size follows the [factory Cardputer-ADV UI](https://github.com/m5stack/M5Cardputer-UserDemo/blob/CardputerADV/main/apps/utils/theme.h).
The view carousel uses a 24-pixel title. Required text uses the full foreground color.
Browse shows five rows. Settings scrolls to keep its selected row visible.

Names and absolute paths must fit in 255 UTF-8 bytes. This limit is not 255
characters. The browser skips names above this limit and shows
`*` beside the entry count. The browser rejects folder paths above the limit. The player
rejects track paths above the limit. The browser stores at most 256 entries
per folder.

The device stores settings in this hidden directory on the SD card:

```text
/.asvmp3/config.cfg
```

## Controls

This key map matches the firmware file `src/input.cpp`:

### View carousel (all screens)

- **V** — Open the view carousel. Playback continues.
- **`,` / `/`** — Select Browse, Recent, Playing, Settings, or System.
- **Enter / Space** — Open the selected view.
- **Backspace / V** — Cancel and return to the current view.
- Playing requires a loaded track. The existing **P / R / S / I** shortcuts remain.
- Keyboard lock also blocks the carousel.

### Keyboard lock (all screens)

- **Fn + L** — Lock or unlock the keyboard. Press only these two keys.
  Release all keys before the next lock or unlock command.
- While locked, the player ignores all other keyboard controls.
  This includes volume, pause, seek, track selection, and screen navigation.
- The hint bar shows `LOCKED: Fn+L unlock` while the display is on.
- Playback and Auto-next continue. The screen timeout and idle shutdown rules stay active.
  Ignored keys do not wake the display or restart either timer.
- Unlock wakes the display. Release all keys before you use another control.
- The device starts unlocked after a restart. It does not save the lock state.
  The lock prevents accidental key presses. It is not a security feature.

### Navigation diamond (physical keys)

```text
       ;          up
    ,  .  /     left  down  right
```

- **`;`** — Up in Browse. Previous track during playback.
- **`.`** — Down in Browse. Next track during playback.
- **`,`** — Left. Decrease a value or the volume.
- **`/`** — Right. Increase a value or the volume.

### Browse

- **`;` / `.`** — Move the cursor up or down
- **`Enter`** — Open the selected folder or play the selected file
- **`Space`** — Play the highlighted audio file
- **`P`** — Show the Now Playing screen if the player has a track. Playback continues.
- **`R`** — Recent files. Playback continues.
- **`S` or `Tab`** — Settings
- **`I`** — System information
- **`Backspace` or `` ` ``** — Parent directory
- **`Enter` when no SD card is present** — Retry the mount

> The Cardputer keyboard has no Esc key. Use **Backspace** (or `` ` ``) for
> Back.

### Now Playing

- **`Space`** — Play / pause
- **`;`** — Select the previous track. If the playback position exceeds 3 s,
  restart the current track instead.
- **`.`** — Select the next track in the folder. The `N` key has the same function.
- **`,`** — Volume down
- **`/`** — Volume up
- **`[` / `]`** — Seek back or forward approximately 5 s
- **`P`** — Return to Browse. Playback continues.
- **`S` or `Tab`** — Open Settings.
- **`I`** — System information. Playback continues.
- **`R`** — Recent files. Playback continues.
- **`Backspace`** — Return to Browse. Playback continues.

### Recent (`R`)

- **`;` / `.`** — Move the cursor up or down
- **`Enter` / `Space`** — Play the selected file at its saved position
- **`R` or `Backspace`** — Return to the previous screen
- **`P`** — Now Playing if the player has a track
- **`S` or `Tab`** — Settings
- **`I`** — System information

The list holds up to five folders. Each entry keeps the last played file in one folder.
The most recently played folder is at the top.
Playing another file in that folder replaces its entry and saved position.
Files in `/` share one entry. Nested folders have separate entries.
Each entry uses two lines. The first shows the file name and resume position.
The second shows its directory. Three entries fit above the hint bar.
Move up or down to reach all five saved entries. The header shows the position.
Long selected names and paths scroll after a short delay.
Other rows stay still. Auto-next keeps the selected folder unless it leaves the list.
A successful selection opens the folder of that file and highlights the file.
Back from Now Playing opens Browse on that file.
The next Back restores the previous folder, cursor, and scroll.
A confirmed missing file shows **Missing** and leaves the list.
An unavailable SD card keeps the entry and its saved position.
Open Browse through the view carousel to retry the SD mount.
The browser does not move when a Recent file is missing.

### Settings (`S` / Tab)

Rows (change a value with `,` / `/`):

- **Theme** — Phosphor / Amber / Cyan / VGA / Matrix / Hot / Blood / Monokai
  VGA uses the classic 16-color palette. It uses a blue background, white text,
  yellow accents, and a cyan selection bar.
  Monokai uses a dark gray background, light text, green accents, and a cyan selection bar.
  Its colors come from the [Monokai palette in VS Code](https://github.com/microsoft/vscode/blob/main/extensions/theme-monokai/themes/monokai-color-theme.json).
- **Volume** — 0–100%. Use low values for the jack. Use high values for the speaker.
- **Brightness** — lower / higher
- **Scr timeout** — 5s / 10s / 30s / 60s / never
- **Auto-next** — ON / OFF
- **Idle off** — never / 5m / 30m / 60m (default: never)

Keys:

- **`;` / `.`** — Move the selection up or down
- **`,` / `/`** — Decrease or increase the value
- **`Enter` / `Space`** — Cycle theme / screen timeout / auto-next
  / idle off
- **`Backspace` / `S`** — Exit Settings. The device saves each setting when you change it.
- **`I`** — System information. Return to the same Settings row with **I** or **Backspace**.

The jack mutes the speaker amplifier in hardware. The **Volume** setting has
one wide range. Use low levels for headphones. Use high levels for the
built-in speaker.

The device saves settings to `/.asvmp3/config.cfg` on each change. Saved
settings include the last played path, its playback position, and the Recent list.

On startup the device restores the Browser location and opens the last played
file at its saved position on the Playing screen. The file stays paused until
you press **Space**. If the file no longer exists, the device opens the Browser.

### Playback bookmark

The device keeps the active file path and its playback time as `last_path`
and `last_position_ms`. It also keeps a Recent list of up to five folders.
Each entry holds the last played file path and its saved time for that folder.
It saves the position every 10 seconds during playback, on pause, and before idle shutdown.
The save interval stays active on every screen and while the display is off.
A paused seek also saves the new position. A completed track resets the position to zero.
Playing a file moves its folder's entry to the top and updates the file and time.
A new folder adds an entry at the top. The oldest entry drops out at five entries.
On load, old entries from the same folder become one entry. The newest entry stays.

The device resumes the saved file automatically on startup, paused at its
saved position. Select another file in Browse to start from zero.
Select a file in Recent to resume that file at its saved time.
Press **Previous** after 3 seconds to restart a track.

The config keys are `last_path`, `last_position_ms`, `recent_0_path`,
`recent_0_position_ms`, and the same keys for slots 1 through 4.
Old configs without Recent keys use `last_path` as the only Recent entry.
Old configs without a position start at zero.
MP3 resume uses approximate seeking. It is not sample-exact.
With successful saves, a sudden power loss normally loses at most about 10 seconds of progress,
plus the seek error. A failed SD write can lose more progress.
The device reports save failures and retries them. A failed shutdown save keeps it awake.

Config replacement keeps the previous complete file as `config.cfg.bak`.
If the main config is missing or empty at startup, the device loads this backup.
It does not load an incomplete `config.cfg.tmp` file.
This recovery does not prevent filesystem or SD corruption during a power loss.


### Browser location

The Browser also remembers its last folder and its highlighted entry. This
browser location is independent of the last played track. The device
restores this location after a reboot and when you return from Now Playing.
If the folder or the highlighted item no longer exists, the Browser opens
the root folder `/`.

In the current session, **Back** restores the selected entry and the list
viewport of the parent folder. The browser saves this state before it opens
the child folder. A restart clears this history.
The history holds the latest 16 folder or file-reveal transitions.
A new transition beyond this limit replaces the oldest history entry.

When you start another file from Browse, the player replaces the current
track. If **Auto-next** is **ON**, the player starts the next audio file in
the **same folder** when the current track ends. The status shows `DONE` if
Auto-next is OFF or no next audio file exists.

### System information (`I`)

- Press **I** from Browse, Now Playing, Recent, or Settings.

- Press **I**, **Backspace**, or `` ` `` to return to the previous screen.
- The screen shows the device, CPU model, CPU frequency, core count, flash
  size, free heap, uptime, SD mount status, and battery voltage.
- Free heap, uptime, and SD status refresh once per second.
  Battery voltage and percentage use the same average. They update together.
- Playback continues. The display timeout and idle shutdown rules do not change.

## Display

- The backlight turns off after the screen timeout if no mapped command occurs.
  Playback continues. The default timeout is 10 s.
  You can set the timeout to **never** in Settings.
- An accepted command wakes the screen. The device also processes the command.
  While locked, only **Fn + L** is accepted.
- The Now Playing screen updates the time and the progress bar without a
  full-screen redraw. This reduces flicker.
- Now Playing shows the file name and its directory.
  Long names and paths scroll after a short delay.
- Ordinary cursor moves redraw only the changed Browse or Recent rows.
  A wake command draws the resulting view once.
- Browse shows the selected entry number and total entry count.
  A separate `/` marker identifies a folder, including a folder with a long name.
- A separate battery widget appears at the top-right of each screen.
  It shows an icon and an estimated percentage, such as `~75%`.
  The device starts a batch of 16 voltage readings every five seconds while the
  display is on. Readings are at least 20 ms apart. The UI does not wait between them.
  Each complete batch supplies one average for the widget and System.
  After boot or screen wake, both values show `--` until a new batch completes.
  A level change redraws only the widget when the rest of the screen does not change.
  Long browser paths end before the widget.
- The battery estimate comes from the M5Unified voltage reading.
  It is not a precise measure of remaining capacity.
  An unavailable level shows `--%`. An unavailable voltage shows `-- V`.
  A batch with a reading outside 2.0–4.5 V shows both values as unavailable.
  The Cardputer-ADV power API does not report charging status.
  The UI does not show charging status or remaining runtime.
  With the power switch OFF and USB connected, the battery is disconnected.
  The displayed voltage and percentage do not measure the battery in this mode.

## Idle shutdown

- The **Idle off** setting sets a separate timeout for deep sleep.
- Commands restart the idle timer. Playback prevents shutdown on every
  screen.
- Pausing or ending playback starts a full idle interval. Playback errors
  also restart the timer.
- The player saves the settings before shutdown. If the save fails, the
  device stays awake and shows an error message.
- The config key is `idle_timeout_ms`: `0`, `300000`, `1800000`, or
  `3600000`. Missing or invalid values select **never**.
- Deep sleep does not disconnect the battery.
  Reset the device or turn the power off and on to start it again.
  The firmware does not enable keyboard wake.
  Measure sleep current on the hardware.

## Audio notes

- Formats: MP3 (minimp3), WAV PCM 16-bit mono/stereo
- Output: ES8311 + I2S
- The jack mute is **hardware** (the MCU has no detect pin). One software
  volume curve serves both output paths.
- Both source channels contribute equally to the mono ES8311 output.
  Identical channels keep their level. Opposite channels cancel.
- Software volume uses a fourth-power Q15 curve from mute to unity.
  It does not add PCM boost. The default is 30%. The step is 2%.
  A 50% setting matches 25% on the previous quadratic curve.
  A 55% setting approximately matches the previous 30%.
  The maximum gain at 100% stays unchanged.
  Settings from 1% through 7% round to silence.
  The user defers the hardware loudness and distortion checks.
- MP3 duration uses Xing/Info when available.
  `~` marks a fallback estimate. `--:--` marks an unknown duration.
  Seek remains approximate. It uses bounded reservoir pre-roll.
- WAV parsing follows RIFF chunks instead of a fixed-size header.
  Metadata-heavy 16-bit PCM files use the same parser as native tests.

FLAC is not supported. Full device testing found FLAC playback unusable.
The project no longer includes the FLAC decoder. The browser skips `.flac` files.

### Audio baseline diagnostics

Normal builds set `AUDIO_DIAG=0`. Build the diagnostic version with:

```bash
make build ENV_DEVICE=cardputer-adv-diag
```

If the upload loses communication after `Stub running`, upload the diagnostic
build without the stub:

```bash
PLATFORMIO_UPLOAD_FLAGS=--no-stub make flash ENV_DEVICE=cardputer-adv-diag
```

Both environments use the same pinned M5 library versions.
The diagnostic version uses the same PCM, volume, codec, and DMA behavior as the normal version.
It logs track format, source channels, internal heap, largest free block,
task stack margin, maximum decode time, seek results and elapsed time, and output failures.
It also reads the ES8311 initialization registers.
An unavailable register read does not change the codec settings.
The logged I2S rate is the configured rate, not a measured clock.

Generate the listening files on a host with Python 3.10–3.13 and FFmpeg
with `libmp3lame` and `ffprobe`:

```bash
python3.12 tools/generate_audio_fixtures.py --output /tmp/cardputer-audio-fixtures
python3.12 tools/test_audio_fixtures.py
sha256sum .pio/build/cardputer-adv-diag/firmware.bin
```

The generator creates eleven reference files, two truncated files, and
`manifest.json`. The manifest records format, timing, encoder version, and
SHA256 hashes. MP3 files have 2/3/4 kHz markers at 5/10/15 seconds.
Each marker lasts 0.5 seconds. WAV files include separate left/right tones,
identical channels, opposite-phase channels, and a large metadata chunk.
The generator rejects a nonempty output directory unless `--force` is set.
That option replaces fixture files but keeps unrelated files.
Keep generated listening files outside this repository.

Copy the fixtures to the SD card before device checks.
Record the firmware hash and manifest with the serial log at 115200 baud.
Measure pause and seek latency, heap and stack margin, and 44.1/48 kHz changes.
Compare volume at 20/30/50/70/100% on the speaker and headphones separately.
Start headphone checks at a low level.
Keep the Step 0 baseline firmware and fixture hashes for before/after comparisons.
Host checks cover right-channel mixing and metadata-heavy WAV parsing.
The full on-device matrix and controlled listening comparisons remain incomplete.

## On-device checklist

1. Boot without an SD card. The display shows a clear `No SD` screen.
   **Enter** retries the mount.
2. Open nested folders. Press Back at the root folder. The browser stays at the root.
3. Enter nested folders after you move the cursor and scroll in each parent.
   Press **Back**. Check that the browser restores each parent's selected entry and viewport.
   Restart the device. Check that the restart clears this Back history.
4. Play MP3 files with 44.1 kHz and 48 kHz sample rates, if available.
5. Play 16-bit WAV files in mono and stereo.
6. Open an invalid or non-PCM WAV file. Check that the device shows an error message.
7. Check pause, resume, volume, seek, and next/previous track controls.
8. Enable Auto-next. Check automatic track changes within the folder.
   Check that the last file sets the status to `DONE`.
9. Press **Backspace** or **P** to switch between Browse and Playing.
   Check that playback continues. Open a new file. Check that the player changes tracks.
10. Insert a headphone plug. Check that the jack mutes the speaker amplifier.
11. Change settings. Restart the device. Check that it restores settings from `/.asvmp3/config.cfg`.
12. Select an entry in a nested Browser folder. Restart the device.
    Check that it restores the folder and selected entry.
13. Restart the device. Check that the last track opens paused at its saved position.
    Press **Space** to start it. Press **Back** or **P**. Check that the browser restores its saved location.
14. Remove or rename the saved last track. Restart the device. Check that it opens the Browser.
15. Browse other folders during playback.
    Check that next, previous, and automatic track changes still use the playing track's folder.
16. Remove the saved Browser folder or item. Check that the Browser opens root `/`.
17. Remove the Browser config keys. Check that the Browser opens root `/`.
18. Check that the serial console at 115200 baud shows mount, open, and error messages.
19. Press **I** from Browse, Playing, and Settings. Check the system values.
    Press **I** or **Backspace**. Check that the previous screen returns.
    From Playing, open Settings, then System. Return through both screens.
    Check that playback continues.
20. Check the battery widget on every screen, with and without an SD card.
    Check long UTF-8 browser paths. Check all themes.
    Check that the path, title, settings rows, and hint bar remain readable.
21. Let the display turn off on System. Press **I** to wake it and return.
    Check that the battery widget updates after wake.
    With playback stopped, check that system refreshes do not prevent idle shutdown.
22. Set the power switch to ON. Compare the displayed battery voltage with a meter.
    Check the percentage on pause, during playback, and during charging.
    Check that voltage and percentage update together.
    Treat the percentage as an estimate, not a runtime measurement.
23. Put MP3, WAV, and FLAC files in one folder.
    Check that the browser lists only MP3 and WAV files.
    Check that next, previous, and Auto-next skip FLAC files.
24. Press **Fn + L** on each screen. Check that the hint bar shows the lock state.
    Check that volume, pause, seek, track, and navigation keys have no effect.
    Check that playback and Auto-next continue while locked.
25. Hold **Fn + L**. Press and release another key while you hold the chord.
    Check that the lock changes only once. Release all keys.
    Press **Fn + L** again. Check that the keyboard unlocks.
26. Let the display turn off while locked. Press ordinary controls.
    Check that the display stays off. Press **Fn + L**.
    Check that the display wakes and the normal hint returns.
27. With playback stopped, check idle shutdown while locked.
    Check **Idle off = never** and an enabled timeout.
    Check that ignored keys do not delay shutdown.
    Restart the device. Check that the keyboard starts unlocked.
28. Play an MP3 for at least 30 seconds. Turn the power off during playback.
    Start the device. Check that the last track opens paused at the saved position.
    Select another file in Browse. Check that it starts at zero.
29. Pause, seek while paused, and wait for idle shutdown. Restart and check the saved position.
    Finish a track with Auto-next disabled. Check that selecting it again starts at zero.
    Enable Auto-next. Check that the bookmark changes to the next file.
30. Listen during several periodic saves on Playing, Browse, Settings, and System.
    Repeat with the display off. Check for audible gaps.
31. Test save failures with an unavailable SD card and a card that rejects writes.
    Check the error message and bounded retries. Check that failed saves prevent idle shutdown.
    Use a spare card for power-cut checks. Keep a separate copy of its files.
32. Keep only a complete `config.cfg.bak` and an incomplete `config.cfg.tmp` in `/.asvmp3/`.
    Boot and check that settings and the bookmark come from the backup.
    Check that the next successful save creates `config.cfg`.
33. Play two files from one folder, then one file from another folder.
    Open Recent. Check that each folder has one entry with its last played file.
    Select the file from the other folder.
    Press **Back**. Check that Browse shows that file.
    Press **Back** again. Check that Browse returns to the previous folder, cursor, and scroll.
    Restart the device. Check that this Back history is gone.
    Check that Browse opens the folder of the selected file.
34. Open V from each screen. Select every view. Cancel with V and Backspace.
    Check nested returns through Recent, Settings, and System.
    Check that Playing cannot open without a loaded track.
35. Add equal file names in different directories to Recent.
    Scroll through all five entries. Check the three visible rows, root files, long UTF-8 paths, and all themes.
    Wait for the selected label to scroll. Check that other rows stay still.
36. Select an older Recent entry while another track plays.
    Let Auto-next run. Check that the selected folder stays selected.
    Repeat with a scrolled Browse list. Check that the viewport stays fixed.
37. Make the SD card unavailable before selecting a Recent entry.
    Check that the entry and position remain. Restore the card and retry from Browse.
    Check that the old player path does not replace the loaded bookmark.
38. Open more than 16 nested folders. Check that Back restores the latest 16 views.
    Check that a confirmed missing active file does not return to Recent after a save.
39. Repeat playback, seek, browsing, settings saves, and restart checks on
    both FAT32 and exFAT cards. Check UTF-8 names on both formats.
    Select an audio file of 4 GiB or larger. Check that it fails without playback.
    Use a spare card to test removal during playback and settings writes.

**Hardware validation status:** host tests and the firmware build pass.
The user reports that FLAC playback is unusable after full device testing.
Heap and stack margins, SD timing, and decode and seek times remain unmeasured.
The full on-device checklist remains incomplete.
Bookmark power-cut recovery and audible continuity during periodic saves are not yet checked on hardware.
The exFAT storage change still needs these checks on physical cards.
Native storage tests use an in-memory SdFat adapter, not a physical filesystem.
The native UI checks use recorded draw calls and approximate font metrics.
They do not verify LCD readability, device font rendering, or audio continuity.

## Project layout

```text
include/          config, actions, types, path_utils
src/              app, ui, input, player, sd_browser, audio_out, decoders/
lib/minimp3/      third-party minimp3.h
test/             native Unity tests
docs/             audio architecture
Makefile          build, upload, and test commands
platformio.ini    firmware and native environments
```

## Architecture (short)

- **`App`** — Browse, Playing, Recent, Settings, System, and view-carousel control
- **`SdBrowser`** — SD card mount and directory listing
- **`storage`** — shared SdFat access, file ownership, and filesystem locking
- **`Player`** — FreeRTOS audio task, auto-next, next/previous
- **`AudioOut`** — ES8311 + I2S + volume curve
- **`Mp3Decoder` / `WavDecoder`** — decode to stereo PCM
- **`Settings`** — SD card config file load/save
- **`Ui` / `Input`** — terminal-style UI + keys

## Architecture document

- Audio and device architecture: `docs/architecture-audio.md`
