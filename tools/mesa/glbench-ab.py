#!/usr/bin/python3
"""A/B of two Mesa prefixes with glmark2-es2 (off-screen, 640x480), alternating builds per round, as the steam user on DISPLAY :0.
Prints FPS per scene and the minor page faults of each run.
  glbench-ab.py NAME=LIBDIR NAME=LIBDIR [--rounds N] [--seconds S]"""
import os
import re
import resource
import subprocess
import sys

SCENES = ["build:use-vbo=false", "buffer:update-method=map:interleave=false", "buffer:update-method=subdata", "texture"]

args = [a for a in sys.argv[1:] if "=" in a and not a.startswith("--")]
rounds = int(sys.argv[sys.argv.index("--rounds") + 1]) if "--rounds" in sys.argv else 3
seconds = sys.argv[sys.argv.index("--seconds") + 1] if "--seconds" in sys.argv else "8"
builds = [a.split("=", 1) for a in args]
bench = []
for s in SCENES:
    bench += ["-b", "%s:duration=%s" % (s, seconds)]
results = {}
for r in range(rounds):
    order = builds if r % 2 == 0 else list(reversed(builds))
    for name, lib in order:
        before = resource.getrusage(resource.RUSAGE_CHILDREN).ru_minflt
        env = dict(os.environ, DISPLAY=":0", XAUTHORITY="/home/steam/.Xauthority", LD_LIBRARY_PATH=lib)
        out = subprocess.run(["runuser", "-u", "steam", "--", "env", "DISPLAY=:0", "XAUTHORITY=/home/steam/.Xauthority",
                              "LD_LIBRARY_PATH=" + lib, "glmark2-es2", "--off-screen", "-s", "640x480"] + bench,
                             capture_output=True, text=True, env=env).stdout
        faults = resource.getrusage(resource.RUSAGE_CHILDREN).ru_minflt - before
        fps = re.findall(r"^\[(\w+)\] (\S+): FPS: (\d+)", out, re.M)
        line = "round %d %-6s " % (r + 1, name) + "  ".join("%s %s" % (opts.split(":")[0] if b != "texture" else b, f)
                                                          for b, opts, f in fps)
        print(line, " faults %d" % faults, flush=True)
        for b, opts, f in fps:
            results.setdefault((name, b + ":" + opts), []).append(int(f))
print("--- mean FPS")
for (name, scene), v in sorted(results.items(), key=lambda kv: (kv[0][1], kv[0][0])):
    print("%-50s %-6s %s  mean %.0f" % (scene, name, v, sum(v) / len(v)))
