[All features](../README.md) · [Desktop overview](../desktop.md)

# Audio mixer and media keys

**Audio.** Right-click the volume icon or open Control Center → Hardware & network → Audio mixer. Under Outputs or Inputs, click **Make default** beside the speakers or microphone. The check mark follows the default reported by the server. Applications with an existing route may keep using it. Playback and Recording show active streams with their own volume and mute controls.

After changing the default, start a new playback stream and check **Playback**. To test a new microphone, start recording in an application and check **Recording**. A muted stream can remain silent even when the device is unmuted.

**Shortcuts → Media** controls multimedia keys, on-screen feedback and volume increments. Scroll over the audio tray icon to adjust volume or click it to control mute, microphone, playback and output devices. Playback requires a compatible MPRIS player. The overlay appears on the active window’s monitor. Playback goes directly over MPRIS, preferring playing over paused players. If no player is registered, NeonBox can fall back to playerctl.

## Backend selection

Automatic mode tries direct PipeWire when built with its development files and uses PulseAudio as a fallback or when PULSE_SERVER is set. PipeWire default selection requires a session manager such as WirePlumber that provides default metadata. You can select the backend manually. Use `NEONBOX_PULSE=OFF ./build-auto` for a PipeWire-only mixer and quick controls. This also happens automatically when libpulse development files are missing.

After a private build, run `./tests/test-mixer pipewire` with PipeWire tools, the SPA test source and WirePlumber 0.5, or `./tests/test-mixer pulse` with PulseAudio and its null device modules. Both use temporary servers and virtual devices.

## Implementation and verification

Source files include [src/audio/mixer.cpp](../../src/audio/mixer.cpp), [src/audio/media.cpp](../../src/audio/media.cpp), [src/audio/pipewire-mixer.cpp](../../src/audio/pipewire-mixer.cpp), [src/audio/pulse-mixer.cpp](../../src/audio/pulse-mixer.cpp).

Related checks include [test-mixer](../../tests/test-mixer), [test-private](../../tests/test-private). See the [test guide](../../tests/README.md) for dependencies and scope.
