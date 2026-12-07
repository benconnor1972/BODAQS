"""Events and segment products on their trigger source's continuous timeline."""
from __future__ import annotations

import copy
from collections.abc import Mapping

import numpy as np
import pandas as pd

from .detect import detect_events_from_schema, event_instances, resolve_event_inputs
from .metrics import compute_metrics_from_segments
from .native_streams import consumer_frame, continuous_intervals, signal_frame
from .segment import extract_segments, SegmentRequest, enforce_segment_coverage
from .signal_selectors import selector_matches_signal


def _segment_inputs(event, registry, trigger_info):
    inputs = []
    for role in event.get("segment_defaults", {}).get("roles", []):
        selector = dict(role.get("prefer", {}))
        for context in ("end", "domain"):
            if trigger_info.get(context):
                selector.setdefault(context, trigger_info[context])
        matches = [key for key, info in registry.items() if selector_matches_signal(info, selector)]
        primary = [key for key in matches if registry[key].get("processing_role") == "primary_analysis"]
        inputs.extend(primary if len(primary) == 1 else matches)
    return inputs


def _merge_bundles(parts):
    if len(parts) == 1:
        return parts[0]
    result = copy.deepcopy(parts[0])
    result["events"] = pd.concat([part["events"] for part in parts], ignore_index=True)
    segments, offset = [], 0
    for part in parts:
        frame = part["segments"].copy()
        if "event_row" in frame:
            frame["event_row"] += offset
        segments.append(frame)
        offset += len(part["events"])
    result["segments"] = pd.concat(segments, ignore_index=True)
    keys = set().union(*(part["data"] for part in parts))
    result["data"] = {}
    for key in keys:
        rows = [row for part in parts for row in part["data"].get(key, [])]
        try:
            result["data"][key] = np.stack(rows)
        except ValueError:
            array = np.empty(len(rows), dtype=object)
            array[:] = rows
            result["data"][key] = array
    result["spec"]["source_local"] = True
    result["qc"] = {key: sum(part.get("qc", {}).get(key, 0) for part in parts)
                    for key in ("n_total", "n_valid", "n_invalid")}
    reasons = {}
    for part in parts:
        for reason, count in part.get("qc", {}).get("reasons", {}).items():
            reasons[reason] = reasons.get(reason, 0) + count
    result["qc"]["reasons"] = reasons
    return result


def process_native_events(session, schema, *, include_events=True, include_metrics=True, strict=True):
    events_parts, metric_parts, bundle_parts = [], [], {}
    unavailable = []
    session.setdefault("qc", {})["native_events"] = {"unavailable": unavailable,
        "alignment": "trigger_source; bounded requested inputs; no extrapolation"}
    if not schema or not include_events:
        return pd.DataFrame(), {}, pd.DataFrame()
    registry = session.get("meta", {}).get("signals", {})
    for event in event_instances(schema):
        try:
            inputs = resolve_event_inputs(event, schema, session["meta"])
            trigger = inputs[event.get("trigger", {}).get("signal")]
            _, _, trigger_info = signal_frame(session, trigger)
            requested = list(dict.fromkeys([*inputs.values(), *_segment_inputs(event, registry, trigger_info)]))
            frame = consumer_frame(session, trigger, requested)
        except (KeyError, ValueError) as error:
            unavailable.append({"schema_id": event.get("id"), "reason": str(error)})
            continue
        # Conditions and metrics cannot span missing coverage of their inputs.
        for interval_number, run in enumerate(continuous_intervals(frame, list(inputs.values()))):
            if len(run) < 2:
                continue
            interval = frame.iloc[run].copy().reset_index(drop=True)
            local_meta = {"signals": {key: registry[key] for key in requested},
                          "session_id": session.get("session_id"), "data_layout": "native_multistream_v1"}
            if session.get("meta", {}).get("t0_datetime") is not None:
                local_meta["t0_datetime"] = session["meta"]["t0_datetime"]
            concrete = copy.deepcopy(event)
            concrete.pop("expand", None)
            local_schema = {**schema, "events": [concrete]}
            detected = detect_events_from_schema(interval, local_schema, meta=local_meta)
            if detected.empty:
                continue
            prefix = f"{trigger_info['stream']}:{interval_number}:"
            detected["event_id"] = prefix + detected.event_id.astype(str)
            detected["source_stream"] = trigger_info["stream"]
            detected["source_field"] = trigger_info["field"]
            detected["source_interval"] = interval_number
            bundle = None
            if include_metrics:
                try:
                    bundle = extract_segments(interval, detected, meta=local_meta, schema=local_schema,
                                              request=SegmentRequest(schema_id=str(event["id"])))
                    enforce_segment_coverage(bundle)
                    if bundle["qc"]["n_invalid"]:
                        unavailable.append({"schema_id": event.get("id"), "source_stream": trigger_info["stream"],
                            "interval": interval_number, "reason": "insufficient_source_coverage"})
                    metrics = compute_metrics_from_segments(bundle, schema=local_schema, strict=strict)
                    metrics["source_stream"] = trigger_info["stream"]
                    metric_parts.append(metrics)
                except (KeyError, ValueError) as error:
                    unavailable.append({"schema_id": event.get("id"), "source_stream": trigger_info["stream"],
                                        "interval": interval_number, "reason": str(error)})
            # Public row indices refer to this source, never to a fictional
            # session-wide row grid. Segment extraction used local indices above.
            for column in detected:
                if column.endswith("_idx"):
                    values = pd.to_numeric(detected[column], errors="coerce")
                    detected[column] = values.map(lambda value: int(run[int(value)]) if pd.notna(value) and 0 <= int(value) < len(run) else np.nan)
            events_parts.append(detected)
            if bundle is not None:
                bundle["events"] = detected.copy()
                bundle["spec"]["source_stream"] = trigger_info["stream"]
                bundle["spec"]["source_interval"] = interval_number
                bundle["spec"]["alignment"] = frame.attrs["alignment"]
                bundle_parts.setdefault(str(event["id"]), []).append(bundle)
    return (pd.concat(events_parts, ignore_index=True) if events_parts else pd.DataFrame(),
            {key: _merge_bundles(parts) for key, parts in bundle_parts.items()},
            pd.concat(metric_parts, ignore_index=True) if metric_parts else pd.DataFrame())
