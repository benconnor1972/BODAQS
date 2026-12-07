"""Verify real independent acquisition scheduling/queues/BDQ through normal import."""
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    firmware = Path(__file__).resolve().parents[1]
    sys.path.insert(0, str(firmware.parent / "analysis"))
    from bodaqs_analysis.io_bdq import read_bdq, bdq_to_stream_dataframes, validate_bdq_importable
    from bodaqs_analysis.pipeline import load_bdq_session
    from bodaqs_analysis.model import validate_session
    with tempfile.TemporaryDirectory(prefix="bodaqs-independent-analog-") as directory:
        root = Path(directory)
        exe, bdq = root / "analog.exe", root / "mixed.bdq"
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(firmware / "src"),
            str(firmware / "test/independent_analog_bdq_fixture.cpp"),
            *[str(firmware / "src" / name) for name in ("RecordingSessionEvidence.cpp", "BdqV2Catalog.cpp", "BdqV2Writer.cpp")], "-o", str(exe)], check=True)
        subprocess.run([str(exe), str(bdq)], check=True)
        info = read_bdq(bdq)
        assert not info.detected_errors, info.detected_errors
        validate_bdq_importable(info)
        frames = bdq_to_stream_dataframes(bdq)
        assert set(frames) == {"system", "front_counts", "rear_counts"}
        for key, count, expected in (("front_counts",100,100),("rear_counts",200,101)):
            frame = frames[key]
            assert len(frame) == count
            assert set(frame["raw_count"]) == {expected}
            assert list(frame["sequence"]) == list(range(count))
            assert frame["time_s"].notna().all()
            assert frame["acquisition_min_time_s"].notna().all()
            assert ((frame["time_s"]-frame["acquisition_min_time_s"]).round(7)==0.0005).all()
        session = load_bdq_session(bdq)
        validate_session(session)
        assert session["df"].empty and session["meta"]["measurement_status"] == "available"
        assert len(session["stream_dfs"]["front_counts"]) == 100
        assert len(session["stream_dfs"]["rear_counts"]) == 200
        assert len(session["stream_dfs"]["front_counts_engineering"]) == 100
        assert len(session["stream_dfs"]["rear_counts_engineering"]) == 200
        assert abs(session["stream_dfs"]["front_counts_engineering"]["front_engineering [mm]"].iloc[0] - 90*100/4095) < 1e-10
        assert (session["stream_dfs"]["front_counts"]["raw_count"] == 100).all()
        print("Independent analog: distinct rates through acquisition, native queues, BDQ and normal Session import passed")


if __name__ == "__main__":
    main()
