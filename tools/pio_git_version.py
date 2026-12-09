# PlatformIO pre-build script: defines FW_VERSION from `git describe`.
# Used by the firmware in the #H header line (roadmap 1.4), so that every log
# records the exact firmware commit (see docs/CALIBRATION_PROCEDURE.md, run log).
import subprocess

Import("env")  # noqa: F821 (provided by PlatformIO/SCons)


def git_version():
    try:
        out = subprocess.run(
            ["git", "describe", "--always", "--dirty", "--tags"],
            cwd=env.subst("$PROJECT_DIR"),  # noqa: F821
            capture_output=True, text=True, check=True, timeout=10,
        )
        return out.stdout.strip() or "unknown"
    except (OSError, subprocess.SubprocessError):
        return "unknown"


env.Append(CPPDEFINES=[("FW_VERSION", env.StringifyMacro(git_version()))])  # noqa: F821
