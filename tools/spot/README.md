# Autódromo · 147 milliseconds at The Dipper

The on-track ghost follows the personal best at equal elapsed time. Corner review aligns each recording to its own entry, isolating the time spent inside turn 14. The optional offline editor renders both views directly from the game.

## Outputs in `out/X`

| File | Purpose | Format |
| --- | --- | --- |
| `Autodromo-X-15s.mp4` | Short cut | 1080 × 1350 · 15 s |
| `Autodromo-X-4x5.mp4` | Full portrait cut | 1080 × 1350 · 27 s |
| `Autodromo-X-16x9.mp4` | Full landscape cut | 1920 × 1080 · 27 s |
| `Autodromo-X-Cover.jpg` | Frame at 0.4 s | 1080 × 1350 |
| `Post-EN.txt` | English caption | UTF-8 |

All three videos use progressive square pixels, H.264 High, YUV 4:2:0, BT.709, 30 fps, 48 kHz stereo AAC-LC and a fast-start MP4 header. The original export considered [X video guidance](https://help.x.com/en/using-x/x-videos), [character counting](https://docs.x.com/fundamentals/counting-characters) and [short video specifications](https://business.x.com/en/help/campaign-setup/creative-ad-specifications). The platform can transcode uploads.

## Timing and visuals

`LapRun` controls the Bruma S6 for [two scripted laps](../../docs/time-trial.md#example-at-the-dipper). Physics runs at 240 Hz and poses record at 120 Hz. `TimeTrial::review` interpolates the recording and supplies a distance-based delta. The export stops if the numbers used by the edit change.

| Turn 14 | Result |
| --- | ---: |
| Lap one | 4.721 s |
| Lap two | 4.868 s |
| Entry gap | 0 ms |
| Apex gap | +87 ms |
| Exit gap | +147 ms |

Differences are computed at full precision before rounding. Audio markers align at 15.500, 18.567 and 20.400 s in the full edit and 6.500, 9.567 and 11.400 s in the short cut.

The Metal 4 renderer supplies the game scene and lighting. Additional cameras, slow motion, a comparison chart and English captions are editorial. The long cuts show the Spanish game interface between 12 and 14.5 s. Each aspect ratio is framed independently. Tracking shots integrate 12–48 linear-light samples per output frame. [Performance measurements](../../docs/performance.md) use separate runs.

The vehicle, gearbox, surface and pass-by sounds come from the game synthesizer. `Score.hpp` synthesizes the score, transitions and timing cues. End credits and metadata retain [asset attribution](../../assets/NOTICE.md).

## Reproduce and verify

Use [the game toolchain](../../README.md#build-and-run), FFmpeg with libx264 and libx264rgb, FFprobe and Python 3. The original export used FFmpeg 7.1.1. The optional `make_trailer` target stays outside the game executable.

```sh
zsh tools/spot/export.zsh all
python3 tools/spot/verify.py
```

For staged work, RGB video and PCM audio intermediates live under `build/spot`.

```sh
zsh tools/spot/export.zsh build
zsh tools/spot/export.zsh audio
zsh tools/spot/export.zsh render 4x5
zsh tools/spot/export.zsh finish 4x5
python3 tools/spot/verify.py 4x5 15s
zsh tools/spot/export.zsh render 16x9
zsh tools/spot/export.zsh finish 16x9
python3 tools/spot/verify.py 16x9
```

The verifier checks presentation times, keyframe intervals, rolling one-second bitrate, native track decoding, full FFmpeg decode, silence, frozen and black frames, integrated loudness and true peak after compression. These commands run locally without signing in to X or posting anything.
