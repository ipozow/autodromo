#!/bin/zsh
# Native capture and offline finishing. Run from any working directory.
set -euo pipefail
cd "$(dirname "$0")/../.."
work=build/spot
dest=out/X
mkdir -p "$work" "$dest"
exe=build/release/make_trailer
assets=build/release/generated
action=${1:-all}
target=${2:-both}
case "$target" in
  both) formats=(4x5 16x9) ;;
  4x5|16x9) formats=("$target") ;;
  *) echo 'Expected 4x5, 16x9 or both' >&2; exit 2 ;;
esac
case "$action" in
  build|audio|render|finish|all) ;;
  *) echo 'Expected build, audio, render, finish or all' >&2; exit 2 ;;
esac
if [[ $action == build || $action == all ]]; then
    cmake --preset release
    cmake --build --preset release --target make_trailer --parallel 6
fi
if [[ $action == audio || $action == all ]]; then
    "$exe" "$assets" audio > "$work/mix.f32" 2> "$work/mix.log"
    [[ $(stat -f %z "$work/mix.f32") == 10368000 ]]
    "$exe" "$assets" audio15 > "$work/mix15.f32" 2> "$work/mix15.log"
    [[ $(stat -f %z "$work/mix15.f32") == 5760000 ]]
    cat "$work/mix.log" "$work/mix15.log"
fi
for format in "$formats[@]"; do
    if [[ $format == 4x5 ]]; then
        size=1080x1350
    else
        size=1920x1080
    fi
    master="$work/reel-$format.mp4"
    if [[ $action == render || $action == all ]]; then
        # High-quality RGB intermediate, kept separate from the share files.
        echo "Metal | $format • $(date -u)"
        "$exe" "$assets" "$format" 2> "$work/metal-$format.log" |
          ffmpeg -nostdin -hide_banner -loglevel error -y \
            -f rawvideo -pixel_format bgra -video_size "$size" -framerate 30 -i pipe:0 \
            -an -c:v libx264rgb -crf 6 -preset veryfast -threads 4 -g 30 -pix_fmt bgr0 \
            -video_track_timescale 30000 -fps_mode passthrough "$work/reel-$format.tmp.mp4"
        [[ $(ffprobe -v error -select_streams v:0 -show_entries stream=nb_frames \
            -of default=nw=1:nk=1 "$work/reel-$format.tmp.mp4") == 810 ]]
        mv -f "$work/reel-$format.tmp.mp4" "$master"
        echo "RGB | $format • $(date -u)"
    fi
    if [[ $action == finish || $action == all ]]; then
        cp tools/spot/Post-EN.txt "$dest/Post-EN.txt"
        edits=(full)
        if [[ $format == 4x5 ]]; then
            edits+=(short)
            ffmpeg -nostdin -hide_banner -loglevel error -y -ss 0.4 -i "$master" \
                -frames:v 1 -pix_fmt yuvj444p -q:v 1 -update 1 "$dest/Autodromo-X-Cover.jpg"
        fi
        for edit in "$edits[@]"; do
            name="Autodromo-X-$format"
            selectFrames=""
            mixfile="$work/mix.f32"
            keyframes="2.5,3.5,5.5,7.5,10,12,14.5,16.5,18.5,22,23,24"
            if [[ $edit == short ]]; then
                name="Autodromo-X-15s"
                mixfile="$work/mix15.f32"
                selectFrames=$("$exe" "$assets" select15)
                keyframes="2,3.5,4.5,6,7.5,9.5,12.5"
            fi
            ffmpeg -nostdin -hide_banner -loglevel error -y -i "$master" \
            -f f32le -ar 48000 -ac 2 -i "$mixfile" -map 0:v:0 -map 1:a:0 \
            -vf "${selectFrames}scale=out_color_matrix=bt709:out_range=tv:flags=lanczos+accurate_rnd+full_chroma_int,format=yuv420p,setsar=1,setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709" \
            -colorspace bt709 -color_trc bt709 -color_primaries bt709 -color_range tv \
            -c:v libx264 -crf 14 -preset slow -profile:v high -level:v 4.1 -pix_fmt yuv420p \
            -threads 6 -maxrate 16M -bufsize 8M -g 60 -keyint_min 1 -bf 2 -refs 4 \
            -force_key_frames "$keyframes" \
            -x264-params 'aq-mode=3:aq-strength=0.81:nal-hrd=vbr:force-cfr=1' \
            -video_track_timescale 30000 -fps_mode cfr -r 30 -tag:v avc1 \
            -c:a aac -profile:a aac_low -b:a 224k -ar 48000 -ac 2 \
            -movflags +faststart -map_metadata -1 -metadata title='Autódromo | 0.147s at The Dipper' \
            -metadata description='In-engine footage from a work in progress for Mac. Two simulated laps on Mount Panorama. Original music and in-game engine synthesis.' \
            -metadata comment='Road and terrain adapted from © State of New South Wales (Department of Customer Service, Spatial Services), CC BY 4.0 https://creativecommons.org/licenses/by/4.0/ — https://www.spatial.nsw.gov.au/copyright — Contains modified Copernicus Sentinel data 2025.' \
            "$work/$name.tmp.mp4"
            mv -f "$work/$name.tmp.mp4" "$dest/$name.mp4"
            echo "H.264 | $name • $(date -u)"
        done
    fi
done
