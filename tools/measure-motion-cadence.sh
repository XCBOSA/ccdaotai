#!/usr/bin/env bash
# Compare moving 3D pixels in an original CCD simulator screen recording.
# Use one fully in-motion range per call (no menu or loading transitions).
set -euo pipefail
if [[ $# -ne 3 || ! -f $1 ]]; then
    echo "Usage: bash $0 recording.mov start-seconds duration-seconds (>= 3)" >&2
    exit 2
fi
if ! awk -v s="$2" -v d="$3" 'BEGIN {
    if (s !~ /^[0-9]+([.][0-9]+)?$/ || d !~ /^[0-9]+([.][0-9]+)?$/ || d < 3) exit 1
}'; then
    echo "Specify a nonnegative start and at least 3 seconds of motion." >&2
    exit 2
fi
command -v ffmpeg >/dev/null
command -v ffprobe >/dev/null
length=$(ffprobe -v error -show_entries format=duration -of default=noprint_wrappers=1:nokey=1 "$1")
if ! awk -v n="$length" -v s="$2" -v d="$3" 'BEGIN { exit !(n >= s + d - .05) }'; then
    echo "The entire requested interval must exist in the original recording." >&2
    exit 2
fi
# Keep the center of the landscape; avoid most CCDUI/status changes. The
# dedup threshold keeps compression noise from masquerading as a new frame.
# Keep source timestamps instead of normalizing the clip to a nominal fps.
ffmpeg -hide_banner -nostdin -threads 2 -ss "$2" -i "$1" -t "$3" \
    -filter_threads 1 \
    -vf 'crop=iw*0.64:ih*0.52:iw*0.18:ih*0.30,scale=768:-2:flags=area,mpdecimate=hi=160:lo=48:frac=0.055,showinfo' \
    -an -fps_mode vfr -f null - 2>&1 |
awk -v duration="$3" '
    match($0, /pts_time:[-+.0-9eE]+/) {
        t = substr($0, RSTART + 9, RLENGTH - 9) + 0
        if (t < 0 || t >= duration || (n && t <= last)) next
        gap = t - (n ? last : 0)
        if (gap > worst) worst = gap
        last = t
        frames[++n] = t
    }
    END {
        if (duration - last > worst) worst = duration - last
        printf "Distinct scene updates: %d in %.2f s = %.2f/s; longest gap %.0f ms\n", n, duration, n/duration, 1000*worst
        lo = hi = 1
        for (s = 0; s + 3 <= duration + .0001; s++) {
            while (lo <= n && frames[lo] < s) lo++
            while (hi <= n && frames[hi] < s + 3) hi++
            updates = hi - lo
            min = (s == 0 || updates < min) ? updates : min
            printf "%2ds–%2ds: %3d updates = %.2f/s\n", s, s+3, updates, updates/3
        }
        printf "Slowest 3-second window: %.2f distinct scene updates/s\n", min/3
        printf "Pixel deduplication is a conservative proxy, not GPU/panel FPS.\n"
        if (!n) exit 1
    }'
