"""Apply established travel processing separately to each native source run."""
from __future__ import annotations

import copy
import hashlib
import json
import re
from collections.abc import Mapping

import numpy as np
import pandas as pd

from .native_streams import (PROCESSING_VERSION, continuous_intervals, nominal_interval,
                             register_native_signals)
from .sensor_aliases import canonical_end


def _source_channels(session, key, frame, details):
    channels = copy.deepcopy(details.get("signals", {}))
    for channel in details.get("channels", []):
        if isinstance(channel, Mapping) and channel.get("field"):
            channels.setdefault(channel["field"], {}).update(channel)
    if details.get("superseded_by") == key + "_processed":
        for hints in channels.values():
            hints.pop("semantic_selection_excluded", None)
    snapshot = session.get("meta", {}).get("recording_configuration", {})
    source = details.get("source_stream", key.removesuffix("_engineering"))
    sensors = [sensor for sensor in snapshot.get("sensors", []) if isinstance(sensor, Mapping)
               and (sensor.get("stream_key") == source or source.startswith(str(sensor.get("sensor_name", "\0")) + "_"))]
    sensor = sensors[0] if len(sensors) == 1 else {}
    params = sensor.get("parameters", {})
    eligible = set()
    for field in frame:
        unit = channels.get(field, {}).get("unit")
        if unit is None:
            match = re.search(r"\[([^]]+)\]", str(field))
            unit = match[1] if match else details.get("unit") if field in {"displacement", "configured_angle_deg"} else None
        if unit not in {"mm", "deg"}:
            continue
        if unit == "deg" and field not in {"configured_angle_deg", "device_angle_deg"} and channels.get(field, {}).get("quantity") not in {"angle"}:
            continue
        if field == "device_angle_deg" and "configured_angle_deg" in frame:
            continue  # The raw device zero is retained, not a competing physical input.
        eligible.add(field)
        hints = channels.setdefault(field, {})
        hints.update({"unit": unit, "sensor_id": sensor.get("sensor_id", hints.get("sensor")),
                      "sensor": sensor.get("sensor_name", hints.get("sensor")),
                      "quantity": "disp" if unit == "mm" else "angle"})
        hints.setdefault("end", params.get("semantic_end", params.get("end")))
        hints.setdefault("domain", params.get("primary_domain", params.get("domain")))
    return {field: hints for field, hints in channels.items() if field in eligible}


def _retire_previous_products(session):
    """Retire only products recorded as owned by the preceding processing run."""
    meta = session["meta"]
    if "attitude_preprocessing" in meta:
        session["qc"].pop("attitude", None)
        meta.pop("attitude_qc", None)
    owned = set(meta.get("native_processing", {}).get("sources", {}))
    owned.update(meta.get("attitude_preprocessing", {}).get("output_streams", []))
    spatial = meta.get("spatial_context", {}).get("stream_name")
    if spatial:
        owned.add(spatial)
    for key in owned:
        session["stream_dfs"].pop(key, None)
        session["qc"].pop(key, None)
        for catalogue in ("secondary_streams", "streams"):
            meta.get(catalogue, {}).pop(key, None)
    for key in ("native_processing", "attitude_preprocessing", "spatial_context"):
        meta.pop(key, None)


def preprocess_native_sources(session: dict, processor, **options) -> dict:
    """Keep evidence intact; write processed streams and source/run provenance.

    Regularisation is temporary and restricted to a single continuous source
    run. Its median cadence, actual jitter and unavailable outputs are recorded.
    Derived values are returned at original observation instants without edge
    extrapolation. No global Hz or universal primary frame is introduced.
    """
    result = dict(session)
    result["meta"] = copy.deepcopy(session.get("meta", {}))
    result["qc"] = copy.deepcopy(session.get("qc", {}))
    result["stream_dfs"] = dict(session.get("stream_dfs", {}))
    result["df"] = pd.DataFrame()
    result["df_raw"] = session.get("df_raw", pd.DataFrame())
    _retire_previous_products(result)
    meta = result["meta"]
    meta.pop("sample_rate_hz", None)
    meta.pop("dt", None)
    report = {"version": PROCESSING_VERSION, "alignment_default_max_gap_periods": 3,
              "extrapolation": False, "sources": {}}
    secondary = meta.setdefault("secondary_streams", {})
    for key, source_frame in list(result["stream_dfs"].items()):
        details = secondary.get(key, {})
        if not details.get("derived") or key.endswith("_processed"):
            continue
        channels = _source_channels(result, key, source_frame, details)
        if not channels:
            continue
        # Canonical engineering names make the existing bike-profile transforms
        # available to these sources without treating their stable IDs as names.
        rename = {}
        for field, hints in channels.items():
            if " [" not in field:
                sensor = str(hints.get("sensor") or key)
                base = re.sub(r"[^a-z0-9_]+", "_", sensor.lower()).strip("_") or "sensor"
                quantity = "disp" if hints["unit"] == "mm" else "angle"
                domain = str(hints.get("domain") or "").strip()
                rename[field] = f"{base}_{quantity}" + (f"_dom_{domain}" if domain else "") + f" [{hints['unit']}]"
        working = source_frame.rename(columns=rename).copy()
        hints = {rename.get(field, field): value for field, value in channels.items()}
        fields = list(hints)
        runs = continuous_intervals(working, fields)
        output = working.copy()
        output[fields] = np.nan
        source_report = {"source_stream": key, "fields": fields, "runs": [], "unavailable": []}
        fingerprint = hashlib.sha256()
        fingerprint.update(pd.util.hash_pandas_object(source_frame, index=True).values.tobytes())
        fingerprint.update(json.dumps({"version": PROCESSING_VERSION, "columns": list(source_frame),
            "dtypes": [str(value) for value in source_frame.dtypes], "options": options,
            "channels": channels, "capture": meta.get("recording_configuration", {})},
            sort_keys=True, default=str).encode("utf-8"))
        source_report["input_fingerprint"] = "sha256:" + fingerprint.hexdigest()
        # Determine one source-wide zero offset using only its first continuous
        # run, then reuse that offset after gaps instead of re-zeroing motion.
        offsets = {}
        for run_number, run in enumerate(runs):
            run_frame = working.iloc[run].loc[:, ["time_s", *fields]].copy().reset_index(drop=True)
            dt = nominal_interval(run_frame)
            record = {"first_source_row": int(run[0]), "last_source_row": int(run[-1]),
                      "observations": len(run), "dt_s": dt, "sample_rate_hz": 1 / dt if dt > 0 else None}
            if len(run) < 4 or not np.isfinite(dt) or dt <= 0:
                source_report["unavailable"].append({**record, "reason": "insufficient_source_timing_or_samples"})
                continue
            times = run_frame.time_s.to_numpy(dtype=float)
            jitter = float(np.max(np.abs(np.diff(times) - dt)) / dt)
            record["jitter_frac"] = jitter
            if jitter > .25:
                source_report["unavailable"].append({**record, "reason": "source_jitter_exceeds_regularisation_limit_0.25"})
                continue
            uniform_time = np.linspace(times[0], times[-1], max(2, round((times[-1] - times[0]) / dt) + 1))
            actual_rate = (len(uniform_time) - 1) / (uniform_time[-1] - uniform_time[0])
            uniform = pd.DataFrame({"time_s": uniform_time})
            for field in fields:
                uniform[field] = np.interp(uniform_time, times, run_frame[field]) - offsets.get(field, 0)
            local = {"session_id": result.get("session_id", "session"), "source": copy.deepcopy(result.get("source", {})),
                     "df": uniform, "df_raw": uniform.copy(), "meta": {"channel_info": copy.deepcopy(hints)}, "qc": {}}
            from .signal_registry import build_signals_registry
            build_signals_registry(local, strict=False)
            owner_ends = {canonical_end(info.get("end")) for info in local["meta"]["signals"].values() if info.get("end")}
            def source_motion(config):
                if not isinstance(config, Mapping):
                    return config
                selected = copy.deepcopy(dict(config))
                selected["sources"] = [source for source in selected.get("sources", [])
                    if not source.get("selector", {}).get("end") or canonical_end(source["selector"]["end"]) in owner_ends]
                if not selected["sources"]:
                    selected["enabled"] = False
                return selected
            local_options = dict(options)
            config = copy.deepcopy(local_options.get("preprocess_config"))
            if config is not None:
                config.pop("sample_rate_hz", None)
                if offsets:
                    config["zeroing_enabled"] = False
                config["motion_derivation"] = source_motion(config.get("motion_derivation"))
            local_options["preprocess_config"] = config
            local_options["motion_derivation"] = source_motion(local_options.get("motion_derivation"))
            local_options["sample_rate_hz"] = actual_rate
            if local_options.get("normalize_ranges") is not None:
                local_options["normalize_ranges"] = {field: value for field, value in local_options["normalize_ranges"].items() if field in uniform}
            if offsets:
                local_options["zeroing_enabled"] = False
            if local_options.get("normalize_ranges") is None and local_options.get("bike_profile") is None and local_options.get("bike_profile_path") is None:
                local_options["normalize_ranges"] = {}
            try:
                processed = processor(local, **local_options)
            except (ValueError, KeyError) as error:
                source_report["unavailable"].append({**record, "reason": str(error)})
                continue
            aliases = {}
            if offsets:
                for column in processed["df"]:
                    info = processed["meta"].get("signals", {}).get(column, {})
                    if info.get("quantity") == "disp_norm":
                        candidates = [field for field, previous in hints.items() if field in output and
                            all(previous.get(key) == info.get(key) for key in
                                ("quantity", "unit", "end", "domain", "motion_source_id", "motion_profile_id"))]
                        if len(candidates) == 1:
                            aliases[column] = candidates[0]
                processed["df"] = processed["df"].rename(columns=aliases)
                processed["meta"]["signals"] = {aliases.get(field, field): value
                    for field, value in processed["meta"].get("signals", {}).items()}
            for field, zero in (processed.get("qc", {}).get("transforms", {}).get("zeroed", {}).get("by_channel") or {}).items():
                if field in fields and isinstance(zero.get("offset"), (int, float)):
                    offsets.setdefault(field, zero["offset"])
            for column in processed["df"]:
                if column == "time_s":
                    continue
                if column not in output:
                    output[column] = np.nan
                values = pd.to_numeric(processed["df"][column], errors="coerce").to_numpy(dtype=float)
                output.iloc[run, output.columns.get_loc(column)] = np.interp(times, processed["df"].time_s, values)
            record.update({"sample_rate_hz": actual_rate, "regularisation": "source_local_linear",
                           "transforms": processed.get("qc", {}).get("transforms", {})})
            source_report["runs"].append(record)
            hints.update(processed["meta"].get("signals", {}))
        processed_key = key + "_processed"
        result["stream_dfs"][processed_key] = output
        processed_hints = {field: {**value, "processing_role": value.get("processing_role") or "primary_analysis"}
                           for field, value in hints.items()}
        for field, info in processed_hints.items():
            if not info.get("motion_profile_id") and any(other.get("motion_profile_id") == "primary" and
                    all(other.get(name) == info.get(name) for name in ("end", "domain", "quantity", "unit"))
                    for other in processed_hints.values()):
                info["processing_role"] = "recorded_engineering"
                info["semantic_selection_excluded"] = True
        secondary[processed_key] = {"derived": True, "source_stream": key,
            "signals": processed_hints,
            "processing_version": PROCESSING_VERSION, "input_fingerprint": source_report["input_fingerprint"], "zero_offsets": offsets}
        # The original calibrated values remain inspectable but do not compete
        # with their processed counterparts in semantic selector resolution.
        secondary[key].setdefault("signals", {}).update({field: {**value, "semantic_selection_excluded": True}
            for field, value in channels.items()})
        secondary[key]["superseded_by"] = processed_key
        report["sources"][processed_key] = source_report
    report["fingerprint"] = "sha256:" + hashlib.sha256(json.dumps(
        {key: value["input_fingerprint"] for key, value in report["sources"].items()}, sort_keys=True).encode("utf-8")).hexdigest()
    meta["native_processing"] = report
    result["qc"]["measurement_processing"] = {"status": "processed" if any(source["runs"] for source in report["sources"].values()) else "unavailable" if report["sources"] else "retained_native_measurements",
        "report": "meta.native_processing"}
    return register_native_signals(result)
