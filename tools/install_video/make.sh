#!/usr/bin/env bash
# The "how to download and install" video of the website and the README, in Spanish and English:
#   tools/install_video/make.sh <work folder>      (needs node with playwright, and ffmpeg; about two minutes)
# The website and the release page are real pictures; the Windows windows are drawn. Texts: video.html.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); w=$1; to="$here/../../docs/assets/video"; mkdir -p "$w/src" "$w/es" "$w/en"
[ -f "$w/src/spots.js" ] || node "$here/capture.js" "$w/src"
if [ -z "$(ls "$w/es")" ]; then
  for l in es en; do for p in 0 1; do node "$here/render.js" "$w/src" $l "$w/$l" $p 2 & done; done; wait
fi
for l in es en; do
  ffmpeg -v error -y -framerate 25 -i "$w/$l/%05d.jpg" -vf "scale=1600:900:flags=lanczos,format=yuv420p" -c:v libx264 -preset slow -crf 24 -movflags +faststart "$to/install-$l.mp4" &
  ffmpeg -v error -y -i "$w/$l/00050.jpg" -vf "scale=1280:720:flags=lanczos" -frames:v 1 -update 1 -q:v 4 "$to/install-$l.jpg"
  # the same with a "play" button, for the README, which cannot hold a video
  ffmpeg -v error -y -i "$w/$l/00050.jpg" -vf "scale=1280:720:flags=lanczos,format=rgb24,geq=r='if(lt(hypot(X-640,Y-610),64),if(between(X-620,0,48)*lt(abs(Y-610),27-(X-620)*0.5625),26,217),r(X,Y))':g='if(lt(hypot(X-640,Y-610),64),if(between(X-620,0,48)*lt(abs(Y-610),27-(X-620)*0.5625),18,166),g(X,Y))':b='if(lt(hypot(X-640,Y-610),64),if(between(X-620,0,48)*lt(abs(Y-610),27-(X-620)*0.5625),10,80),b(X,Y))'" -frames:v 1 -update 1 -q:v 4 "$to/install-$l-play.jpg"
done; wait
ls -l "$to"/install-*
