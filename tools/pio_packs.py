# PlatformIO pre-build step: the font packs the firmware carries (board_build.embed_files in platformio.ini) are made
# by tools/mlfont.py into build/fonts/, which git does not keep; make them first when they are not there.
import os, subprocess
Import("env")  # noqa: F821 (PlatformIO's SCons)
ROOT = env.subst("$PROJECT_DIR")  # noqa: F821
for name in ("notoserif.v4.pfp",):
    if not os.path.exists(os.path.join(ROOT, "build", "fonts", name)):
        subprocess.check_call(["make", "build/fonts/" + name], cwd=ROOT)
