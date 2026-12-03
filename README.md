# RiasDelta

Battery, sound, EQ and microphone settings for the **ASUS ROG Delta S Wireless**
on Linux (Omarchy / Hyprland), in one small window.

<img src="docs/screenshot.png" width="440" alt="RiasDelta">

- **Battery** ring, read from the 2.4 GHz receiver.
- **In the background** (started hidden at login; launching the app shows its
  window, closing it hides it, *Quit* in the app or `riasdelta --quit` ends
  it, *Start at login* turns the autostart off): notifications for
  low battery (20, 10, 5%), headset connected/disconnected and a stuck
  receiver, and optionally moving sound and microphone to the computer while
  the headset is off.
- **Sound**: volume, mute, and making the headset the default device.
- **Equalizer**: *Balanced* (default), a gentle Harman-style correction that
  needs no preamp; the full AutoEq Harman correction for leather or fabric
  pads (measured on the ROG Delta S Core, same driver); or the original sound.
  Plus bass and treble, with a live frequency-response curve. A lookahead limiter (swh-plugins) at the end
  catches the loudest bass peaks, so the EQ needs only a little headroom and
  stays loud; without it, the whole range is lowered so nothing clips.
- **Microphone**: level, live meter, RNNoise noise suppression with an
  adjustable voice gate, boost, and "hear yourself".

All processing is PipeWire filter-chain *smart filters*, run as their own
PipeWire client (`riasdelta-filters.service`, started with PipeWire):
WirePlumber puts them in front of the headset only, and bypasses them when the
receiver is unplugged. Changes apply live; a changed filter graph (an update,
a plugin installed) restarts only that service, so apps keep playing.

## Install

```sh
bin/install          # builds and installs the package with makepkg -fsi
```

The package adds two udev rules:

- `70-riasdelta.rules` lets the logged-in user read the receiver's HID
  interface (battery).
- `95-riasdelta-levels.rules` keeps the receiver's hardware volume stages at
  their maximum, so PipeWire's software volume is the only attenuation.

and `/usr/share/omarchy-platform/audio.json`, which tells the Omarchy shell to
leave the EQ and microphone filter nodes out of its device lists, so the
headset shows up once.

## Battery protocol

The receiver's vendor interface (usage page FF00, 64-byte reports without a
report ID) speaks the ROG headset protocol of the Delta II and Pelta, one byte
earlier because their 0xCC report ID is missing. Sending `12 07` is answered
with `12 07 00 00 xx LL`, where `LL` is the level in percent (0xFE: not
reported yet). `FF AA` means there is nothing to answer, as while the headset
is off. The app only ever sends that query.

The headset does not say whether it is charging: on the cable, with its
charge light on, the answer is the same, `12 08` (charging, on the Delta II)
is not answered, of `12 01` to `12 30` only `12 07` is, and nothing arrives
unasked. The level is not updated while charging either, so the app shows the
level only.

The app writes the filters to
`~/.config/pipewire/riasdelta-filters.conf.d/` and starts the service itself.
Updating from 0.3.0 or older moves them out of `pipewire.conf.d` and asks to
restart the sound service once.

## Keyboard

| Key     | Action                       |
|---------|------------------------------|
| Ctrl+Space | Mute sound                |
| ↑ ↓     | Volume                       |
| Ctrl+M  | Mute microphone              |
| E       | EQ on or off                 |
| 1 2 3 4 | EQ presets                   |
| N       | Noise suppression on or off  |
| L       | Hear yourself                |
| ?       | Shortcuts                    |
| Q       | Close window (keeps running) |

From anywhere (for example a Hyprland bind), the running app takes:

```sh
riasdelta --toggle-mute   # sound
riasdelta --toggle-mic    # microphone
riasdelta --quit
```

## Develop

```sh
bin/build && build/riasdelta
bin/test
QT_QPA_PLATFORM=offscreen build/riasdelta --screenshot out.png 1330
```

Settings live in `~/.config/riasdelta/settings.ini`. The UI follows the
Omarchy accent and language; without an Omarchy language it is Turkish.

## Credits

EQ data: [AutoEq](https://github.com/jaakkopasanen/AutoEq), ASUS ROG Delta S
Core measurements by Filk. Noise suppression:
[noise-suppression-for-voice](https://github.com/werman/noise-suppression-for-voice)
(RNNoise). Limiter: Steve Harris' [swh-plugins](https://github.com/swh/ladspa).
Theme and language following from the Omarchy app template.
