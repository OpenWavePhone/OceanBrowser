#!/bin/bash
# engine-fixture.sh [FOLDER [PORT]]: puts pictures and videos for the web engine into a folder, and shows them to a QEMU phone.
#
# After "ninja browser-engine-deps", run this on the computer, and in the phone:
#   browser-engine-probe http://10.0.2.2:8899/index.html 500
# The results are in the probe's log, as window.engineProbeResult. This needs GStreamer's tools with the Matroska plugin, GLib's
# development files and curl.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$here/../../..
folder=${1:-$root/out/browser-engine-fixture}
mkdir -p "$folder"
cp "$here"/engine-pictures/test.* "$folder"
cp "$here/engine_fixture.html" "$folder/index.html"
avif=$root/third_party/libavif/tests/data
for name in test.avif mobile.jpg mobile.png; do cp "$avif/paris_icc_exif_xmp.avif" "$folder/$name"; done
cp "$avif/colors-animated-8bpc-alpha-exif-xmp.avif" "$folder/animated.avif"

# GStreamer's file also has subtitles that the engine can't read, so only its VP9 and Opus parts are taken.
gst-launch-1.0 -q filesrc location="$root/third_party/gstreamer/subprojects/gst-plugins-bad/tests/files/mse.webm" \
    ! matroskademux name=d webmmux name=m streamable=true ! filesink location="$folder/mse.webm" \
    d.video_0 ! queue ! m.video_0 d.audio_0 ! queue ! m.audio_0 d.subtitle_0 ! fakesink

video=$folder/test.mp4
[[ -e $video ]] || curl -fsSL -o "$video" https://interactive-examples.mdn.mozilla.net/media/cc0-videos/flower.mp4
if ! echo "0cd83d944a6ca7822b4a8306cecc60a36e859b041f6702c6a1ad9ead78924451  $video" | sha256sum --check --quiet; then
    echo "$video isn't the video this test is made for."
    exit 1
fi
server=$(mktemp)
trap 'rm -f "$server"' EXIT
"${CC:-cc}" -O2 -o "$server" "$here/fixture-server.c" $(pkg-config --cflags --libs gio-2.0)
"$server" "$folder" ${2:+"$2"}
