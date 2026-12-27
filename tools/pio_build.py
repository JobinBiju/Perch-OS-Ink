# PlatformIO pre-build step: which build this is. The number is the commit's place in the history of main, so it only
# goes up, and an update is offered to a device whose number is lower (src/sys/update.h).
import subprocess
Import("env")  # noqa: F821 (PlatformIO's SCons)
def git(*a): return subprocess.check_output(["git", *a], cwd=env.subst("$PROJECT_DIR"), text=True).strip()  # noqa: F821
n = git("rev-list", "--count", "HEAD"); c = git("rev-parse", "--short=7", "HEAD") + ("+" if git("status", "--porcelain", "--untracked-files=no") else "")
env.Append(BUILD_FLAGS=[f"-DPERCH_BUILD={n}", f'-DPERCH_COMMIT=\\"{c}\\"'])  # noqa: F821
print(f"Perch OS Ink build {n} ({c})")
