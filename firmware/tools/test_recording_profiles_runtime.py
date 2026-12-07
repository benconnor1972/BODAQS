"""Load real profile documents against an independent seekable-file boundary."""
import argparse
from pathlib import Path
import subprocess
import tempfile

from test_sensor_config_runtime import fixture_source


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default="g++")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    json_include = root / ".pio/libdeps/bodaqs_a8v1_0_7_0_alpha/ArduinoJson/src"
    support = fixture_source(root, production_config=True).split("int main() {", 1)[0]
    start = support.index("namespace WebRequestBody {")
    end = support.index("class IPAddress", start)
    support = support[:start] + '#include "WebRequestBody.h"\n' + support[end:]
    transfer=(root/"test/recording_profile_transfer_fixture.cpp").read_text(encoding="utf-8")
    for marker,name in (("// ACTUAL_MIGRATION_APPLICATION","RecordingProfileMigrationApplication.cpp"),("// ACTUAL_TRANSFER_ROUTES","Routes_ConfigurationTransfer.cpp")):
        actual=(root/"src"/name).read_text(encoding="utf-8")
        actual=actual.replace("#if defined(ARDUINO_ARCH_ESP32)\n","",1).rsplit("#endif",1)[0]
        actual="\n".join(line for line in actual.splitlines() if not line.startswith("#include"))
        transfer=transfer.replace(marker,actual)
    source=(root/"test/recording_profiles_runtime_fixture.cpp").read_text(encoding="utf-8")
    source=source.replace('// TRANSFER_FIXTURE',transfer)
    fixture = support + source
    with tempfile.TemporaryDirectory(prefix="bodaqs-recording-profiles-") as directory:
        source = Path(directory) / "profiles.cpp"
        exe = Path(directory) / "profiles.exe"
        source.write_text(fixture, encoding="utf-8")
        (Path(directory) / "esp_system.h").write_text("#pragma once\n#include <cstdint>\ninline uint32_t esp_random(){static uint32_t value=1;return value++;}\n", encoding="utf-8")
        subprocess.run([args.compiler, "-std=gnu++2a", "-Wall", "-Wno-unused", "-I", str(json_include),
                        "-I", directory, "-I", str(root / "test/stubs"), "-I", str(root / "test"), "-I", str(root / "src"), str(source),
                        str(root / "src/SensorCaptureChoice.cpp"), str(root / "src/RecordingProfileDocument.cpp"), str(root / "src/ImuAdmission.cpp"),
                        str(root / "src/RecordingProfileStorage.cpp"),
                        str(root / "src/RecordingProfileMigration.cpp"),
                        str(root / "src/RecordingProfileLiveSettings.cpp"),
                        str(root / "src/RecordingProfileEvidence.cpp"),
                        str(root / "src/RecordingProfileCommit.cpp"),
                        str(root / "src/RecordingProfileController.cpp"),
                        str(root / "src/RecordingProfileDraft.cpp"),
                        str(root / "src/RecordingProfileService.cpp"),
                        str(root / "src/WebRequestBody.cpp"), str(root / "src/Routes_Profiles.cpp"), str(root / "src/JsonHttpResponse.cpp"),
                        str(root / "src/SensorParams.cpp"), str(root / "src/SensorAssignment.cpp"),
                        str(root / "can-fd/common/protocol/bodaqs_control.c"), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
