"""Exercise per-sensor acquisition deadlines without clocks/hardware mocks."""
from pathlib import Path
import subprocess
import tempfile


def main():
    firmware = Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory(prefix="bodaqs-capture-cadence-") as directory:
        exe = Path(directory) / "cadence.exe"
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(firmware / "src"),
            str(firmware / "test/independent_capture_cadence_fixture.cpp"), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
