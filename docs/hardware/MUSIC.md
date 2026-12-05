# Música: sources

Música v1 plays four built-in tunes. A small synth in `ab_music.c` renders note lists at 16 kHz.
The tunes cost about 400 bytes and need no files and no network.

These are the next possible sources, ordered from the least to the most work:

| Source | How it works | Cost | Notes |
|---|---|---|---|
| Built-in tunes (v1) | Note lists and a synth | About 3 KB of code | Works offline. Sounds like a music box. |
| Mac as remote | The Mac app reports the track that Spotify or Apple Music is playing. The device shows it and sends play, pause, and next over the hub link. | Small. It reuses the BLE hub link. | Best audio quality, because the Mac plays the sound. Needs the Mac app first. |
| Internet radio | HTTP MP3 or AAC stream, decoded with `esp_audio_codec` | About 60 KB of code plus stream buffers in PSRAM | Needs Wi-Fi. The station list can live in `nvs_ext`. |
| Files in `storage` | MP3 or Opus files in the 16 MB `storage` partition, decoded on device | Decoder plus a file system | Writing that partition is a flash outside `0x410000`. It needs Ignacio's OK. |
| Stream from the Mac | The Mac sends Opus frames over Wi-Fi. The same decoder that xiaozhi uses plays them. | Medium | Plays any Mac audio on the device speaker. |
