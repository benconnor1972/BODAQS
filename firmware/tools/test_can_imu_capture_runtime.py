"""Exercise capture ownership, real stream decoding and configuration persistence."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def strip_includes(text):
    return "\n".join(line for line in text.splitlines() if not line.startswith("#include"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default="g++")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    includes = root / ".pio/libdeps/bodaqs_a8v1_0_7_0_alpha/ArduinoJson/src"
    if not includes.exists():
        includes = root / ".pio/libdeps/bodaqs_a8_production/ArduinoJson/src"
    fixture = '#include "CalibrationActivity.h"\n#include "RecordingProfileLegacyRead.h"\n' + (root / "test/sensor_config_runtime_fixture.cpp").read_text(encoding="utf-8")
    fixture = fixture[:fixture.index("void sendJson_(")]
    fixture = fixture.replace("return false; }\nconst char* configurationPreparationState", "return true; }\nconst char* configurationPreparationState")
    fixture = fixture.replace("return recording || starting || SensorConfigEdit::applicationPending();", "return ImuInstallation::captureBusy.load() || recording || starting || SensorConfigEdit::applicationPending();")
    for marker, name in (("// PRODUCTION_CONFIG", "ConfigManager.cpp"), ("// PRODUCTION_EDIT", "SensorConfigEdit.cpp")):
        fixture = fixture.replace(marker, strip_includes((root / "src" / name).read_text(encoding="utf-8")))
    fixture += strip_includes((root / "src/WebRevision.cpp").read_text(encoding="utf-8")) + "\n"
    harness = (root / "test/can_imu_capture_runtime_fixture.cpp").read_text(encoding="utf-8")
    production = strip_includes((root / "src/CanImuCapture.cpp").read_text(encoding="utf-8")).replace("millis()", "captureMillis()")
    fixture += harness.replace("// PRODUCTION_CAPTURE\n", production + "\n").replace("// PRODUCTION_CAPTURE_ROUTES", strip_includes((root/"src/CanImuCaptureRoutes.cpp").read_text(encoding="utf-8")))
    with tempfile.TemporaryDirectory(prefix="bodaqs-can-orientation-") as temp:
        cpp, exe = Path(temp)/"runtime.cpp", Path(temp)/"runtime.exe"
        cpp.write_text(fixture, encoding="utf-8")
        sources = [root/"src"/name for name in ("SensorParams.cpp", "SensorAssignment.cpp", "ImuAdmission.cpp", "RemoteImuStream.cpp")]
        subprocess.run([args.compiler, "-std=c++17", "-Wall", "-Wextra", "-Wno-unused", "-Wno-class-memaccess", "-I", str(includes), "-I", str(root/"test/stubs"), "-I", str(root/"src"), str(cpp), *map(str,sources), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
        window_exe = Path(temp)/"window.exe"
        subprocess.run([args.compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(root/"src"), str(root/"test/can_imu_capture_window_fixture.cpp"), "-o", str(window_exe)], check=True)
        subprocess.run([str(window_exe)], check=True)
    print("CAN orientation lifecycle, handoff, stream decoding, persistence and rollback pass")


if __name__ == "__main__":
    main()
