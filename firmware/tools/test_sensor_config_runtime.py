"""Exercise idle sensor edits with production configuration storage and fake hardware."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from runtime_test_helpers import definition


def without_includes(text):
    return "\n".join(line for line in text.splitlines() if not line.startswith("#include"))


def fixture_source(root, *, production_config=False):
    fixture = (root / "test/sensor_config_runtime_fixture.cpp").read_text(encoding="utf-8")
    config=without_includes((root/"src/ConfigManager.cpp").read_text(encoding="utf-8"))
    if production_config:
        config="#undef BODAQS_PRODUCTION_RECORDING\n#define BODAQS_PRODUCTION_RECORDING 1\n"+config+"\n#undef BODAQS_PRODUCTION_RECORDING\n#define BODAQS_PRODUCTION_RECORDING 0\n"
    fixture = fixture.replace("// PRODUCTION_CONFIG", config)
    fixture = fixture.replace("// PRODUCTION_EDIT", without_includes((root / "src/SensorConfigEdit.cpp").read_text(encoding="utf-8")))
    manager = (root / "src/SensorManager.cpp").read_text(encoding="utf-8")
    fixture = fixture.replace("// PRODUCTION_MUTE", "\n".join(definition(manager, sig) for sig in ("bool getMuted(", "bool setMuted(")))
    routes = (root / "src/Routes_Api.cpp").read_text(encoding="utf-8")
    fixture = fixture.replace("// PRODUCTION_API", without_includes((root / "src/ConfigurationView.cpp").read_text(encoding="utf-8")) + "\n" + "\n".join(definition(routes, sig) for sig in (
        "constexpr bool productionRecordingBuild_(",
        "static bool configEditLocked_(", "static bool rejectConfigEditLocked_(",
        "static bool parseSensorTypeKey_(", "static const char* loggerOutputModeName_(",
        "static long parseLoggerOutputMode_(", "static void addSensorParamsJson_(",
        "static void addControlApplyJson_(", "static void addImuConfigurationJson_(",
        "static String sensorInputLabel_(", "static void addSensorJson_(", "static bool readSensorIndexArg_(",
        "static void handleSensorGet_(", "static void seedSensorDefaults_(",
        "static bool commitSensorEdit_(", "static bool applySensorJson_(", "static void handleSensorPut_(",
        "static void handleSensorPost_(", "static void handleSensorDelete_(",
        "static const char* paramTypeName_(", "static void handleSensorTypes_(",
        "static void addLoggerIdentity_(", "static void handleConfigGet_(",
        "static bool validateBrowserGlobals_(", "static void handleConfigPut_(")))
    fixture = fixture.replace("// PRODUCTION_READ_BODY", definition(routes, "static bool readJsonBody_("))
    revision = (root / "src/WebRevision.cpp").read_text(encoding="utf-8")
    fixture = fixture.replace("// PRODUCTION_REVISION", definition(revision, "bool WebRevision::matches("))
    return '#include "CalibrationActivity.h"\n#include "RecordingProfileLegacyRead.h"\n#include "StorageFilesystem.h"\n' + fixture


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default="g++")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    json_include = root / ".pio/libdeps/bodaqs_a8v1_0_7_0_alpha/ArduinoJson/src"
    if not (json_include / "ArduinoJson.h").exists():
        json_include = root / ".pio/libdeps/bodaqs_a8_production/ArduinoJson/src"
    if not (json_include / "ArduinoJson.h").exists():
        parser.error("Install A8 dependencies first: pio pkg install -d firmware -e bodaqs_s3_mini_n4r2")
    fixture = fixture_source(root)
    with tempfile.TemporaryDirectory(prefix="bodaqs-sensor-edit-") as temp:
        cpp, exe = Path(temp) / "runtime.cpp", Path(temp) / "runtime.exe"
        cpp.write_text(fixture, encoding="utf-8")
        subprocess.run([args.compiler, "-std=gnu++2a", "-Wall", "-Wno-unused", "-I", str(json_include), "-I", str(root / "test/stubs"), "-I", str(root / "src"), str(cpp), str(root / "src/ImuAdmission.cpp"), str(root / "src/SensorParams.cpp"), str(root / "src/SensorAssignment.cpp"), str(root / "can-fd/common/protocol/bodaqs_control.c"), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
