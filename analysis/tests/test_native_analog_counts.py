import pandas as pd
import pytest

from bodaqs_analysis.analog_counts import reconstruct_recorded_analog


def example():
    sensors, streams, frames = [], [], {}
    for identity, times in (("front", [0.01, 0.02]), ("rear", [0.005, 0.01, 0.015, 0.02])):
        key = identity + "_counts"
        sensors.append({"sensor_id": identity, "sensor_type": "analog_pot", "stream_key": key,
            "raw_fields": ["raw_count"], "count_domain": {"id": "adc_u12_clamped_v1", "minimum": 0, "maximum": 4095},
            "calibration": {"model": "analog_geometry_v1", "available": True, "installed_zero_count": 10,
                "sensor_zero_count": 0, "sensor_full_count": 1000, "sensor_full_travel": 100, "output_unit": "mm", "invert": False}})
        streams.append({"stream_key": key, "sensor_id": identity, "acquisition": {"payload_schema": "bodaqs.analog_counts.v1"}})
        frames[key] = pd.DataFrame({"time_s": times, "raw_count": [110]*len(times), "status_flags": [0]*len(times)})
    return {"recording_configuration": {"schema": "bodaqs.recording_configuration.v2", "sensors": sensors}}, {"streams": streams}, frames


def test_native_analog_calibration_keeps_independent_samples_and_raw_evidence():
    metadata, catalog, frames = example()
    before = {key: frame.copy(deep=True) for key, frame in frames.items()}
    result = reconstruct_recorded_analog(metadata, catalog, frames)
    assert not result.warnings and result.frame is None
    for identity, count in (("front", 2), ("rear", 4)):
        derived = result.streams[identity+"_counts_engineering"]
        assert len(derived) == count
        assert list(derived["time_s"]) == list(frames[identity+"_counts"]["time_s"])
        assert list(derived[identity+"_engineering [mm]"]) == [10]*count
        pd.testing.assert_frame_equal(frames[identity+"_counts"], before[identity+"_counts"])


@pytest.mark.parametrize("identity", [[], {}, None, 3])
def test_malformed_snapshot_identity_preserves_raw_import(identity):
    metadata, catalog, frames = example()
    metadata["recording_configuration"]["sensors"][0]["sensor_id"] = identity
    result = reconstruct_recorded_analog(metadata, catalog, frames)
    assert "analog_raw_only:ambiguous_sensor_identity" in result.warnings
    assert "rear_counts_engineering" in result.streams


def test_invalid_readings_are_missing_engineering_values_with_original_rows_retained():
    metadata, catalog, frames = example()
    frames["front_counts"].loc[0, "status_flags"] = 32
    result = reconstruct_recorded_analog(metadata, catalog, frames)
    derived = result.streams["front_counts_engineering"]
    assert pd.isna(derived["front_engineering [mm]"].iloc[0])
    assert derived["front_engineering [mm]"].iloc[1] == 10
    assert list(frames["front_counts"]["raw_count"]) == [110, 110]


@pytest.mark.parametrize("key", [[], {}, None, ""])
def test_malformed_stream_key_preserves_other_measurements(key):
    metadata, catalog, frames = example()
    metadata["recording_configuration"]["sensors"][0]["stream_key"] = key
    result = reconstruct_recorded_analog(metadata, catalog, frames)
    assert "analog_raw_only:front:source_mismatch" in result.warnings
    assert "rear_counts_engineering" in result.streams
