# Audio

[Architecture](../architecture.md#runtime-layers) · [Simulation](simulation.md#order-of-a-frame) · [Physics](physics.md#queries) · [Animation](animation.md#events) · [Asset](asset.md#sequential-parts) · [Localization](localization.md) · [Plugins](plugin.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`audio` starts sounds by name, mixes them and reports when they end. It is an L3 runtime module under `engine/runtime/audio/` with the namespace `wmoge::audio`. It depends on `core`, `di`, `math`, `debug_draw`, `debug_ui`, `io`, `jobs`, `asset` and `schema`.

| Concern | Owner |
| --- | --- |
| Controls, objects, commands, results, asset types | `audio` |
| Mixing, decoding, output device | [Backend](#backends) in a plugin |
| Import, compression, loudness | Development module `audio_tools` |
| Components, rooms, doors, occlusion | [`simulation`](simulation.md) |
| Text of subtitles | [`localization`](localization.md) |
| What enemies hear | Game code, [never audio](#rooms-and-doors) |

| First version | Later |
| --- | --- |
| Triggers, switches, parameters, banks | HRTF and real reflections with Steam Audio |
| Buses, effects, mixer states | Surround output |
| Streaming | Effects from plugins |
| 3D sound, rooms, doors, occlusion | Lip movement |
| Dialogue with subtitles, music | FMOD or Wwise plugin |

`audio` knows nothing about ECS, physics and rendering.

## Controls

**Game code knows only names, never files, voices or middleware.**

| Control | Purpose | Example |
| --- | --- | --- |
| Trigger | Starts a sound | `footstep`, `door_creak` |
| Switch | One value of a list, per object | `surface = tile` |
| Parameter | Number, per object or global | `player_fear = 0.7` |
| Environment | How much an object is in a kind of room | `tiled_bathroom = 1.0` |
| Mixer state | Named change of the mix | `paused`, `chase` |
| Bank | Sounds loaded together | `hospital_ward` |

## Backends

A backend receives controls, not voices. Exactly one is active, chosen in the settings.

| Part | Engine backend | FMOD, Wwise |
| --- | --- | --- |
| Controls, objects, commands, results | Same | Same |
| Meaning of a trigger | `.wgsound` | Event of their tool |
| Mixer and effects | `audio/mixer.yaml` | Their project |
| Banks | Our packages | Their bank files |
| Rooms and occlusion | Values from `simulation` | The same values |

Changing the backend keeps game code and scenes. Sounds must be set up again in the other tool.

**The engine backend is the plugin `audio_miniaudio`**, based on [miniaudio](https://github.com/mackron/miniaudio). It supplies the device, the mixing graph, filters and delay. Reverb, compressor, limiter and distortion are our own code. Without a backend or a device, sounds run silently with correct times.

Plugins for FMOD and Wwise need an SDK that the user installs. It never belongs to the engine.

## Files

| File | Contents |
| --- | --- |
| `.wgsound` | One [trigger](#sounds) |
| `.wgbank` | Sounds that only scripts or code name |
| `.wgvoice` | [Spoken lines](#dialogue) of one speaker and language |
| `.wgmusic` | [Sections, layers, transitions](#music) |
| `audio/controls.yaml` | Switches and parameters |
| `audio/mixer.yaml` | [Buses](#buses) and [mixer states](#mixer-states) |
| `audio/environments.yaml` | Reverb of each kind of room |
| `audio/profiles.yaml` | [Compression and streaming](#cooking), read only while cooking |

As with [input](input.md#files), a development module reads the files in `audio/`, and Shipping reads the cooked `audio.wgcooked`.

### Sounds

```yaml
# footstep.wgsound, shortened
bus: footsteps
profile: effects
switch: surface
cases:
  tile: [step_tile_1, step_tile_2, step_tile_3]
  wood: [step_wood_1, step_wood_2]
pick: random_no_repeat
pitch: [0.95, 1.05]
distance: [1, 15]      # Full volume up to 1 m, silent from 15 m
max_instances: 8
```

Scenes load the sounds they refer to. Add others to a `.wgbank`, which a game requests like any asset.

### Cooking

```yaml
# audio/profiles.yaml
ambience: { codec: opus, bitrate: 96, stream: always }
dialogue: { codec: opus, bitrate: 64, stream: always, channels: mono }
effects:  { codec: adpcm, stream: never }
```

| Codec | Use |
| --- | --- |
| Opus | Music, dialogue, ambience |
| ADPCM | Short sounds. About a quarter of the size and almost free to decode |
| PCM | Very short or critical sounds |

- Sources are WAV and FLAC. MP3 and Ogg are rejected, because compressing twice costs quality.
- Everything is converted to 48 kHz.
- Cooking measures the loudness of each file and stores a correction.
- A sound can override its profile.

## Playing sounds

Each world with audio has one `AudioScene`. Another one without a world plays music and UI sounds.

| Handle | Object |
| --- | --- |
| `AudioSceneHandle` | Scene |
| `AudioObjectHandle` | Something that makes sounds, with position, switches and parameters |
| `SoundHandle` | One started sound |

```cpp
audio::CommandWriter& commands = scene.get_writer(context.get_worker_index());

const Result<SoundHandle> scream = commands.play(nurse, m_scream);
WG_TRY(scream.status());
WG_TRY(commands.set_switch(nurse, "surface"_sid, "tile"_sid));
WG_TRY(commands.stop(m_humming, {.fade = 0.5f}));
```

- **All changes are commands.** Each worker has its own writer, as in [physics](physics.md#commands), and handles are returned at once.
- Commands with an outdated handle do nothing. Debug and Development log a warning.
- `play` can also take a position instead of an object, a start time in samples and a position inside the sound.

### End of a sound

**Each `play` ends with exactly one `SoundFinished`**, so a [script](scripting.md) never waits forever.

| Reason | Meaning |
| --- | --- |
| `Completed` | Played to its end |
| `Stopped` | Stopped by a command or with its object |
| `Skipped` | Inaudible or over a [limit](#limits) |
| `Failed` | Unknown name or unusable data. Logged as an error |

`simulation` sends it as a [message](ecs.md#messages) to the entity. Results stay until the next `logic`, so a pause loses nothing.

## Threads

| Thread | Work |
| --- | --- |
| Jobs of the game | Write commands |
| `wmoge.audio` in `frame` | Sends all commands of the frame as one batch |
| Streaming thread | Requests data, decodes streams |
| Mixer thread | Mixes. Never allocates, waits for locks or reads files |

Commands take effect once per frame. Music and cinematics need more precision and use the start time in samples.

## Streaming

| Sound | Loading |
| --- | --- |
| Up to about 2 s | Completely in memory |
| Longer | The first 0.5 s in memory, the rest from disk |

- Long sounds start at once, because their start is loaded with the scene or bank.
- A ring buffer of about 1 s per stream is filled from [sequential parts](asset.md#sequential-parts) with the IO priority `High`.
- If the disk is too slow, the sound fades out, waits and fades in again. A counter in the debug panel rises. The game never waits.
- A playing sound keeps its asset loaded, so unloading a region does not cut it off.

## Mixer

### Buses

```yaml
# audio/mixer.yaml, shortened
buses:
  - { name: master,    effects: [{ limiter: { ceiling: -1 } }] }
  - { name: music,     parent: master }
  - { name: ui,        parent: master }
  - { name: dialogue,  parent: master }
  - { name: world,     parent: master, duck: { by: dialogue, amount: -6, release: 0.5 } }
  - { name: footsteps, parent: world }
```

- Buses form a tree that ends in `master`. It is fixed while the game runs. Volumes, effect values and bypass can change.
- Each bus has up to 8 effects in a fixed order.
- **Ducking** lowers a bus while another one plays.
- Volume settings of the player are separate and multiply with the mix. Scenes never overwrite them.

| Effect | Use |
| --- | --- |
| Low-pass, high-pass, band-pass, EQ | Walls, radio, under water |
| Reverb | Rooms |
| Delay | Echo, dreams |
| Compressor, limiter | Even loudness, no clipping |
| Distortion | Phone, broken speaker |

### Mixer states

A mixer state contains only what it changes. Several can be active. The higher priority wins, and changes fade.

```cpp
WG_TRY(commands.set_mixer_state("chase"_sid, {.active = true, .fade = 1.5f}));
```

## 3D sound

- Each sound has a near and far distance, a curve and a size. A large source does not jump from ear to ear when the player walks past.
- High frequencies get quieter with distance. Pitch change by speed is off by default.
- **The listener takes its direction from the camera and its distance from the character.** Otherwise, turning a third-person camera would change volumes.
- Output is stereo.

### Rooms and doors

| Component | Meaning |
| --- | --- |
| `AudioRoom` | Box with an environment, which sets the reverb |
| `AudioPortal` | Opening between two rooms, optionally with a door |

**Sound travels through openings:**

1. Find the shortest path through at most 4 portals.
2. The sound comes from the direction of the first opening, not through the wall.
3. Its volume follows the length of the path.
4. A closed door makes it quiet and dull. This changes smoothly with the angle of the door.
5. Without a path, the sound passes the wall with the loss of the room, or not at all.

- Reverb comes from the room of the listener and, more quietly, from the room of the source. At most 4 reverbs run at once.
- A portal between two regions belongs to the [scene file](world.md), like its door. Nothing comes through while the room behind it is not loaded.
- Scenes without rooms use rays alone.
- **Enemies never listen to audio**, because a headless world has none. Noise for enemies is a separate message and can use the same paths.

### Occlusion

Inside a room, three rays from the listener to the source check walls and large furniture. The more are blocked, the quieter and duller the sound.

- They are [asynchronous queries](physics.md#asynchronous-queries) on `Static` and `Moving`, about 10 times per second for each audible sound. Values are smoothed.
- Small props do not count. Sounds without a position and quiet details send no rays.

`simulation` calculates position, damping and room amounts of each object and sends them as commands.

## Dialogue

A spoken line and its text in [localization](localization.md) share one key.

```yaml
# assets/audio/voice/en-US/anna.wgvoice
speaker: anna
language: en-US
lines:
  anna.basement.help:  { audio: anna_help_01, subtitles: [0.0, 1.8] }
  anna.basement.leave: {}      # Not recorded yet
```

```cpp
const Result<SoundHandle> line = commands.speak(anna, "anna.basement.help"_sid);
```

- `subtitles` lists when each part of the text appears. `LineStarted` and `SoundFinished` tell the UI when to show and hide it.
- **A speaker says one line at a time.** By priority, a new one waits, replaces the old one or is dropped.
- **A line without a recording lasts as long as its text suggests**, silently and with subtitles. Cooking calculates the time. The whole game can therefore be played before any recording exists.
- Voices are in the [package of their language](localization.md#language-packages). Text and voice can use different languages. A missing recording never falls back to another language.

## Cinematics

- `prepare` loads the start of all sounds of a scene and reports `SoundReady`.
- **The main sound sets the time.** The cinematic asks `get_position` and follows it, so picture and voice do not drift apart.
- Sounds can start at an exact time and from any position, for editing and skipping.

Cinematics get their own design.

## Music

```yaml
# hospital.wgmusic, shortened
tempo: 90
sections: { calm: { loop: [0, 16] }, chase: { loop: [16, 32] } }    # Bars
layers: { drums: player_fear }
transitions: [{ from: calm, to: chase, at: bar, fade: 0.2 }]
```

- Sections change at once, at the next beat or at the next bar.
- Layers run in sync in one stream. Each can follow a parameter.
- A section can be silent.

## Components

[`simulation`](simulation.md#components) adds these components. Their exact fields are settled with the implementation.

| Component or data | Purpose | Written by |
| --- | --- | --- |
| `AudioEmitter` | Lasting sound of an object, such as a humming lamp | Scene, logic |
| `AudioRoom`, `AudioPortal` | [Rooms and doors](#rooms-and-doors) | Scene |
| `AnimationSounds` | Connects [animation events](animation.md#events) with sounds | Scene |
| `WorldAudio` (world data) | Scene and the character from which distance is measured | Game code |

- The message `PlaySound` starts a sound on any entity. The first sound creates its audio object.
- Footsteps: the event of the clip, a ray to the floor, then the switch `surface`.
- Impacts use the message [`Impact`](physics.md#messages), with both surfaces as switches and the speed as a parameter.
- If an entity disappears, its loops fade out and short sounds finish at the last position.
- Handles are in [companion components](ecs.md#storage), which scenes and saves never contain.

## Pausing and saving

- Pausing a world pauses its `AudioScene`. Music and UI continue.
- Nothing is saved. Emitters start with their scene. Logic sets music, mixer states and parameters again.
- If the output device disappears, sound moves to the new default device.

## Limits

```text
struct AudioSettings [settings("audio")] {
    max_voices:  u32 = 64;     // Mixed at the same time
    max_streams: u32 = 16;
    max_sounds:  u32 = 512;    // Including inaudible ones
}
```

- Limits change after a restart.
- Inaudible loops and long sounds continue only as a clock and return at the right place. Inaudible short ones are skipped.
- If voices run out, the lowest priority and then the quietest loses. Dialogue has the highest priority.
- A sound can limit its own instances and the time between them.

## Debugging

The panel `Audio` shows:

| View | Shows |
| --- | --- |
| Sounds | Playing, inaudible and skipped ones, each with the reason |
| Mixer | Level of each bus, effects, mute and solo |
| World | Sources, rooms, portals, paths and rays as [debug draw](debug-draw.md) |
| Streams | Buffers, interruptions, memory |
| Time | Load of the mixer, voices, decoding |

Changed sounds and mixer files load while the game runs. Shipping contains none of this.

## Failures

| Problem | Result |
| --- | --- |
| Unknown bus, switch, parameter or environment in a file | Cooking fails, with file and name |
| Line without text in its language | Cooking fails |
| Unknown name in code | `SoundFinished` with `Failed` |
| Too many started sounds | `Skipped`, and the log names the setting |
| Stream too slow | Short interruption and a counter |
| Stream cannot be read | Sound ends with `Failed` |
| No backend or device | Silence with correct times. Logged once |

## Memory and threading

- Storage for sounds, voices, streams and effects is reserved at startup. A steady frame allocates nothing from the heap.
- miniaudio uses our allocator, and only while starting or changing the device.
- Batches reach the mixer thread, and results return from it, through queues without locks.

## Tests

The mixer can write into a buffer instead of a device, so tests need no sound card.

- Exactly one `SoundFinished` per sound in all cases
- Streams without gaps, with exact loops and start times
- Commands from many threads
- Paths through doors and damping of closed ones
- No allocation in the mixer thread and in a steady frame

## Delivery

| Milestone | Contents |
| --- | --- |
| M10 | Contract, `audio_miniaudio`, commands and buses |
| M10 | Import, codecs, banks and streaming. Effects and mixer states |
| M10, after [queries](physics.md#delivery) | Components, 3D sound, rooms and occlusion |
| M10, after [localization](localization.md#delivery) | Dialogue |
| M10 | Music |

The first two rows need nothing else from M10. Footsteps wait for [animation events](animation.md#delivery).

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Backend receives controls | Fits our mixer as well as FMOD and Wwise. Sounds are set up per backend | An interface of voices and buffers is smaller but does not fit middleware |
| miniaudio first | Public domain or MIT-0, one file, with graph, filters and our allocator. Has no HRTF | OpenAL Soft has HRTF but is LGPL and has no buses. SDL_mixer needs SDL. SoLoud had its last release in 2020. FMOD and Wwise are commercial |
| Opus and ADPCM | Good quality for long sounds and cheap decoding for short ones | Vorbis is the predecessor of Opus. One codec for all wastes either memory or time |
| Start of each stream in memory | Long sounds start at once. Costs about 0.5 s of data per loaded sound | Starting from disk saves memory but delays sounds |
| One result for every `play` | Scripts can always wait for the end | Asking for the state each frame is easy to forget |
| Buses fixed while running | Simple and without allocation. A new bus needs a restart | Changing the tree freely needs synchronization with the mixer |
| Rooms and portals | Sounds come from the door, which suits enclosed spaces. Boxes and portals are placed by hand | Rays alone need no setup but cannot bend around corners. Simulated waves are exact but expensive |
| Distance from the character | Stable volume in third person | Listening at the camera is simpler but changes when it turns |
| Main sound sets the time of cinematics | No drift | Correcting sound by the picture is audible |
| Silent lines with estimated time | The game can be played before recording | Requiring all recordings blocks work on dialogue |
| No fallback to another voice language | No mix of languages. Missing lines are silent | Falling back is complete but confusing |

## References

- [miniaudio programming manual](https://miniaud.io/docs/manual/)
- [Opus](https://github.com/xiph/opus)
- [Steam Audio](https://github.com/ValveSoftware/steam-audio)
- [CryEngine audio control types](https://docs.cryengine.com/display/SDKDOC2/ATL+Control+Types)
- [Godot audio buses](https://docs.godotengine.org/en/stable/tutorials/audio/audio_buses.html)
