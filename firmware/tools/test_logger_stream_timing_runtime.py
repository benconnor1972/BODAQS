"""Retain native logger timing across rollover and an interrupted primary-free log."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def main():
    firmware = Path(__file__).resolve().parents[1]
    sys.path.insert(0, str(firmware.parent / "analysis"))
    from bodaqs_analysis.io_bdq import bdq_to_stream_dataframes, recording_session_bounds
    with tempfile.TemporaryDirectory(prefix="bodaqs-logger-stream-time-") as directory:
        root = Path(directory)
        exe, bdq = root / "timing.exe", root / "timing.bdq"
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(firmware / "test/stubs"), "-I", str(firmware / "src"),
            str(firmware / "test/logger_stream_timing_fixture.cpp"),
            *[str(firmware / "src" / name) for name in ("RecordingSessionEvidence.cpp", "BdqV2Catalog.cpp", "BdqV2Writer.cpp")], "-o", str(exe)], check=True)
        subprocess.run([str(exe), str(bdq)], check=True)
        data, cursor = bdq.read_bytes(), 32
        while cursor < len(data):
            _, _, kind, _, length, _ = struct.unpack_from("<4sHHIII", data, cursor)
            end = cursor + 20 + length
            if kind == 3 and struct.unpack_from("<H", data, cursor+20)[0] == 1:
                bdq.write_bytes(data[:end])
                break
            cursor = end
        assert recording_session_bounds(bdq)["stop_host_us"] is None
        frame = bdq_to_stream_dataframes(bdq)["wheel_native"]
        assert len(frame) == 3
        assert [round(value, 6) for value in frame["time_s"]] == [0.001, 0.004, 0.009]
        assert list(frame["raw_angle"]) == [512, 512, 512]
        print("Native logger stream: full epoch anchor, rollover and interrupted no-primary timing passed")


if __name__ == "__main__":
    main()
