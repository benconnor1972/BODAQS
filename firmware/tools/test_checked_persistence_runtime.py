"""Exercise actual owning-file persistence behavior with system-call faults."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default="g++")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory(prefix="bodaqs-checked-persistence-") as folder:
        executable = Path(folder) / "persistence.exe"
        subprocess.run([args.compiler, "-std=c++17", "-Wall", "-Wextra", "-I", str(root / "src"),
                        str(root / "test/checked_persistence_fixture.cpp"), "-o", str(executable)], check=True)
        subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    main()
