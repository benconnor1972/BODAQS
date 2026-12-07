"""Decode real firmware-produced diagnostic BDQ, including a truncated tail."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile


def main():
    firmware = Path(__file__).resolve().parents[1]
    sys.path.insert(0, str(firmware.parent / "analysis"))
    from bodaqs_analysis.io_bdq import read_bdq, bdq_to_stream_dataframes, recording_session_bounds, validate_bdq_importable
    with tempfile.TemporaryDirectory(prefix="bodaqs-profile-evidence-") as directory:
        root = Path(directory)
        exe, bdq = root / "evidence.exe", root / "diagnostic.bdq"
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(firmware / "src"),
            str(firmware / "test/recording_session_evidence_fixture.cpp"),
            *[str(firmware / "src" / name) for name in ("RecordingSessionEvidence.cpp", "BdqV2Catalog.cpp", "BdqV2Writer.cpp")], "-o", str(exe)], check=True)
        subprocess.run([str(exe), str(bdq)], check=True)
        info = read_bdq(bdq)
        assert not info.detected_errors, info.detected_errors
        validate_bdq_importable(info)
        bounds = recording_session_bounds(bdq)
        assert bounds["start_host_us"] == (1 << 32) - 50
        assert bounds["stop_host_us"] == (1 << 32) + 150
        assert bounds["tail_status"] == "bounded"
        frames = bdq_to_stream_dataframes(bdq)
        assert set(frames) == {"system"}
        assert list(frames["system"]["time_s"]) == [0, 0.0002]
        from bodaqs_analysis.pipeline import load_bdq_session, preprocess_session
        from bodaqs_analysis.model import validate_session
        from bodaqs_analysis.artifacts import ArtifactStore, save_session_artifacts, load_session_artifacts
        session = load_bdq_session(bdq)
        validate_session(session)
        assert session["df"].empty and session["meta"]["measurement_status"] == "none"
        assert session["meta"]["recording_bounds"] == bounds
        processed = preprocess_session(bdq)
        assert processed["events"].empty and processed["metrics"].empty
        store = ArtifactStore(root / "artifacts")
        save_session_artifacts(store, run_id="fixture", session_id="diagnostic", session_df=session["df"], session_meta=session["meta"], secondary_stream_dfs=session["stream_dfs"], secondary_stream_meta=session["meta"]["secondary_streams"])
        restored = load_session_artifacts(store, run_id="fixture", session_id="diagnostic")
        assert restored["df"].empty and restored["meta"]["recording_bounds"] == bounds
        assert list(restored["stream_dfs"]["system"]["time_s"]) == [0, 0.0002]
        # Retain the catalogue and START record; no fabricated stop on interruption.
        data = bdq.read_bytes()
        import struct
        cursor, start_end = 32, None
        while cursor + 20 <= len(data):
            _, _, kind, _, length, _ = struct.unpack_from("<4sHHIII", data, cursor)
            cursor += 20 + length
            if kind == 3 and start_end is None:
                start_end = cursor
        bdq.write_bytes(data[:start_end] + b"BDQC")
        interrupted = recording_session_bounds(bdq)
        assert interrupted["start_host_us"] == (1 << 32) - 50
        assert interrupted["stop_host_us"] is None and interrupted["tail_status"] == "unknown"
        validate_bdq_importable(read_bdq(bdq))
        print("Firmware diagnostic BDQ: explicit acquisition bounds, rollover, no primary stream and interrupted tail passed")


if __name__ == "__main__":
    main()
