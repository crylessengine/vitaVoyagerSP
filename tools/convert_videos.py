"""Convert Elite Force's Bink cutscenes to Vita-native MP4 (H.264 + AAC, 960x544).

The Vita decodes H.264 in hardware (sceAvPlayer), so the engine plays
<baseEF>/video/<name>.mp4 instead of the software-decoded <name>.bik when it exists
(sp/vita_movie.c). The engine shows cinematics in a centred 4:3 area (black side bars), so
the 4:3 originals are encoded anamorphically at 960x544 and come out at the correct aspect.

usage: python convert_videos.py <path to BaseEF/pak0.pk3> <output dir> [ffmpeg.exe]
Copy the output files to ux0:data/voyagersp/baseEF/video/ on the Vita.
"""
import concurrent.futures
import os
import subprocess
import sys
import tempfile
import zipfile


def convert(ffmpeg, pak, member, outdir, tmpdir):
    name = os.path.splitext(os.path.basename(member))[0]
    src = os.path.join(tmpdir, name + ".bik")
    dst = os.path.join(outdir, name + ".mp4")
    with zipfile.ZipFile(pak) as z, open(src, "wb") as f:
        f.write(z.read(member))
    cmd = [ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-i", src,
           # anamorphic: the engine draws cinematics into a centred 4:3 area, so the 4:3
           # picture is stretched to the full 960x544 frame and shown at the right aspect
           "-vf", "scale=960:544:flags=lanczos,setsar=1",
           "-c:v", "libx264", "-profile:v", "main", "-level", "3.1", "-pix_fmt", "yuv420p",
           "-preset", "slow", "-crf", "20", "-threads", "4",
           "-c:a", "aac", "-b:a", "128k", "-ar", "48000", "-ac", "2",
           "-movflags", "+faststart", dst]
    r = subprocess.run(cmd, capture_output=True, text=True)
    os.remove(src)
    return name, r.returncode, r.stderr.strip()[-300:], os.path.getsize(dst) if r.returncode == 0 else 0


def main():
    pak, outdir = sys.argv[1], sys.argv[2]
    ffmpeg = sys.argv[3] if len(sys.argv) > 3 else "ffmpeg"
    os.makedirs(outdir, exist_ok=True)
    with zipfile.ZipFile(pak) as z:
        members = [m for m in z.namelist()
                   if m.lower().startswith("video/") and m.lower().endswith(".bik")
                   and not m.lower().endswith("_lo.bik")]
    print("%d videos" % len(members))
    with tempfile.TemporaryDirectory() as tmp, concurrent.futures.ThreadPoolExecutor(12) as ex:
        futs = [ex.submit(convert, ffmpeg, pak, m, outdir, tmp) for m in members]
        for fut in concurrent.futures.as_completed(futs):
            name, rc, err, size = fut.result()
            print("%-10s %s %s" % (name, "ok %.1f MB" % (size / 1e6) if rc == 0 else "FAILED", err if rc else ""))


if __name__ == "__main__":
    main()
