# UI screens

These images use the firmware UI code, the M5GFX renderer, and the bundled
`efontJA_16` and `efontJA_24` fonts. Each PNG has the display resolution of
240 × 135 pixels. The examples use the default Phosphor theme.

Track names, playback times, battery voltage, free heap, and uptime are fixed
sample data. These images are not photographs or measurements from a device.

## Browse

![Browse with folders, MP3 files, and a WAV file](screens/browse.png)

Browse shows five rows. The selected file has a filled background.
Folder names have a `/` marker. The bottom bar shows the selected position.

## Recent

![Recent files with saved positions and folder paths](screens/recent.png)

Recent shows the last played file from each saved folder.
Each entry has a file name, a resume time, and a directory path.
Three entries fit on the screen.

## Now Playing

![Now Playing with track name, progress, and volume](screens/playing.png)

Now Playing shows the playback state, file name, directory, elapsed time,
duration, progress bar, and volume.

## Settings

![Settings with the Phosphor theme selected](screens/settings.png)

Settings shows five rows at a time. Move down to reach the Idle off row.
The selected row stays visible when the list scrolls.

## System

![System information with fixed sample telemetry](screens/system.png)

System shows the device, CPU, flash size, free heap, uptime, SD status,
and battery voltage. The values in this image are sample data.

## View carousel

![View carousel with Playing highlighted between Recent and Settings](screens/views.png)

Press **V** to open the carousel. The center icon shows the selected view.
Use **`,` / `/`** to move to the view on the left or right.
Press **Enter** to open it or **Backspace** to return.
Playback continues while the carousel is open.

## Generate the images

On Linux, install a C++17 compiler, CMake 3.16 or later, and Python 3.8 or later.
The initial firmware build also needs PlatformIO and Python 3.10–3.13.

From the repository root, run:

```sh
make build        # First use: install the pinned M5GFX dependency and build firmware.
make screenshots  # Build the host renderer and update docs/screens/*.png.
(cd .pio/screens && ctest --output-on-failure)
```

The generator uses `src/ui.cpp` directly. It does not copy the screen layout.
Its CMake build uses the M5GFX version in `.pio/libdeps/cardputer-adv/M5GFX`.
It uses M5GFX's PNG encoder and needs no separate image library or display server.
Build files stay in `.pio/screens/`.

The scene data is in `test/screens/screens.cpp`.
The screenshot-only hardware adapter supplies fixed system values.
The host SD adapter keeps settings in memory and does not access an SD card.
The output checks validate the six PNGs, their dimensions, repeatable bytes,
and failures when an output path cannot be written.

Run `make screenshots` after a UI change. Include the updated PNGs with the change.
Both this page and the [README](../README.md#ui-screens) use the same image files.
Check the physical LCD separately for brightness, color, and readability.
