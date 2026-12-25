# Gamepad media control

Control the music with an XInput gamepad while driving: volume, previous/next and play/pause, for the game's radio or
your music app, and switch between the two. The plugin reads the controller itself, and the game keeps reading it as before.

Nothing is assigned by default, and then the controller is not read at all. To use it, give the actions buttons in the
`[gamepad]` section of `Documents\Euro Truck Simulator 2\EtsNowPlaying\EtsNowPlaying.ini` and restart the game.

## Assigning buttons

Each action takes one button or one stick direction:

| Key | Action |
|---|---|
| `play_pause` | play/pause, or radio on/off |
| `volume_up` / `volume_down` | volume (repeats while held) |
| `previous` / `next` | previous / next track or radio station |
| `switch_source` | switch between the music app and the game's radio (see below) |
| `modifier` | optional: button(s) to hold for the actions, several with `+` (`LB+RB`) |

Buttons: `A B X Y LB RB BACK START LS RS DPAD_UP DPAD_DOWN DPAD_LEFT DPAD_RIGHT`.
Stick directions: `LS_UP LS_DOWN LS_LEFT LS_RIGHT RS_UP RS_DOWN RS_LEFT RS_RIGHT`.

With a modifier the actions only work while it is held. An action set to the modifier itself reacts to a short tap of
it: under half a second, and only if no other button or stick command was used while it was down. Unknown names and a
control used for two actions are left out and noted in `diag.log`.

## Example layouts

The game still sees the same buttons, so pick ones your controls leave free. Check **Options → Controls** first.

**Suggested.** In the controller layout the game sets up for a new profile, RB and the left stick's up/down are unused:

```ini
modifier=RB
play_pause=RB
volume_up=LS_UP
volume_down=LS_DOWN
previous=RS_LEFT
next=RS_RIGHT
```

Tap RB for play/pause. The right stick also looks around in that layout, so the camera turns a little while you skip a
track. For the source switch, for example `switch_source=A` (RB + A) works with it.

**LB and right stick.** For layouts where these are free:

```ini
modifier=LB
play_pause=X
volume_up=RS_UP
volume_down=RS_DOWN
previous=RS_LEFT
next=RS_RIGHT
```

In the game's default gamepad layout this clashes: X also switches the headlights (holding it the high beam), LB +
right stick up/down is bound to gear shifting with the sequential gearbox, and the right stick turns the camera.

## Which source is controlled

The one the cabin screen shows: the game's radio while it plays, otherwise the music app whose track is on the screen,
also when it is paused. A command never goes to both. When nothing plays at all, play/pause switches the radio on.

The music app's volume is its own entry in the Windows volume mixer, never the system or game volume. The radio volume
is the game's own radio volume. A small panel on the cabin screen shows the volume for 2 seconds; for the radio it only
shows the direction, because the game does not report its radio volume.

Radio commands go through the game's own radio controls (an input device of the SCS input SDK), so `controls.sii` needs
no changes. If the radio reacts twice, a radio control is also bound to the same button in **Options → Controls**:
remove that gamepad binding there.

The commands only work while the game window is in front.

## Switching between the music app and the radio

`switch_source` changes the source: the one that plays is paused, the other one starts.

- **Music app → radio:** the app is paused (if it plays) and the game's radio is switched on.
- **Radio → music app:** the radio is switched off, then the app plays. If it is closed, the panel says "Not available"
  and the radio keeps playing; with `launch_player=1`, Spotify is started instead, minimized, and takes over once its
  track shows up. Only Spotify can be started (desktop or Microsoft Store version), nothing else is ever run.

The panel on the cabin screen shows the new source. While a switch is still on its way (the radio stream takes a moment
to connect), play/pause is ignored and the other commands already go to the new source, so that nothing is sent twice.
If the new source does not start in time, the previous one keeps playing; the two never play at the same time.
The switch uses the radio, so it needs `radio_control=1`.

## Other settings

| Key | Default | What it does |
|---|---|---|
| `controller` | `0` | XInput controller `1`..`4`; `0` = the first one that is connected |
| `poll_hz` | `60` | Polls per second |
| `stick_activate` / `stick_release` | `65` / `25` | Stick travel (%) that starts / ends a direction |
| `volume_step` | `5` | Music app volume per step, in % |
| `repeat_delay_ms` / `repeat_interval_ms` | `400` / `150` | Volume repeat while held |
| `ignore_when_paused` | `1` | Not while the game is paused |
| `radio_control` | `1` | `0` = never send anything to the game's radio, and register no input device |
| `idle_play_radio` | `1` | Nothing plays: play/pause switches the radio on |
| `osd` / `osd_ms` | `1` / `2000` | Volume panel on the cabin screen, and how long it stays |
| `launch_player` | `0` | `1` = `switch_source` starts a closed Spotify, minimized |

## Troubleshooting

`Documents\Euro Truck Simulator 2\EtsNowPlaying\diag.log`, lines starting with `GAMEPAD`, `VOLUME` and `RADIO-INPUT`:

| Symptom | Check |
|---|---|
| Nothing reacts | `GAMEPAD started` with your buttons in the log; the game window must be in front and not paused |
| `GAMEPAD off` | no action assigned, or the modifier name is unknown (the line above says which) |
| No `GAMEPAD controller N connected` | the controller is not in XInput mode, or `controller=` names an empty slot |
| The radio does not react | the game console shows `[EtsNowPlaying] radio input device registered` |
| "Volume not available" | the music app has to play sound once after it starts, so that Windows creates its mixer entry |
| The switch says "Not available" | the app is closed (`launch_player=1` starts Spotify), or the radio cannot be controlled; the `GAMEPAD switch:` lines say which |

## Tests

The logic (buttons, routing, source switch, radio presses, app matching, polling loop, panel) has unit tests that do not need the
game: `build\etsnp_tests.exe` after `build.bat`, or `ctest --test-dir build`. Set `-DETSNP_BUILD_TESTS=OFF` to skip them.
