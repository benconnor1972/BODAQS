"""Source-local signal access and bounded, consumer-requested alignment.

Native recordings have no preferred dataframe or global sample rate. Registry
keys qualify a field with its stream; alignment creates a temporary consumer
view and never changes the retained evidence.
"""
from __future__ import annotations

import copy
from collections.abc import Mapping, Sequence
from typing import Any

import numpy as np
import pandas as pd

from .model import NATIVE_SESSION_LAYOUT

PROCESSING_VERSION = 1
QUALIFIER = "::"
_BOUNDARIES = ("clock_epoch", "continuity_segment", "tracking_epoch")
_EVIDENCE = {"time_s", "sequence", "native_tick", "status_flags", "host_us",
             "clock_epoch", "continuity_segment", "tracking_epoch", "tracking_quality", "active_mask_qc"}


def is_native(session: Mapping[str, Any]) -> bool:
    return session.get("meta", {}).get("data_layout") == NATIVE_SESSION_LAYOUT


def acquisition_window(session: Mapping[str, Any]) -> tuple[float, float | None] | None:
    """Actual acquisition bounds relative to START; an interrupted STOP stays unknown."""
    bounds = session.get("meta", {}).get("recording_bounds", {})
    start, stop = bounds.get("start_host_us"), bounds.get("stop_host_us")
    if not isinstance(start, int):
        return None
    return 0., (stop - start) / 1e6 if isinstance(stop, int) else None


def coverage_window(session: Mapping[str, Any]) -> tuple[float, float] | None:
    """Observed time extent for bounded consumers; never evidence of acquisition STOP."""
    acquisition = acquisition_window(session)
    if acquisition is not None and acquisition[1] is not None:
        return acquisition
    values = [pd.to_numeric(frame.time_s, errors="coerce").to_numpy(dtype=float)
              for frame in session.get("stream_dfs", {}).values() if "time_s" in frame]
    finite = np.concatenate(values) if values else np.array([])
    finite = finite[np.isfinite(finite)]
    if not len(finite):
        return None
    return (0. if acquisition else float(finite.min()), float(finite.max()))


def user_marks(session: Mapping[str, Any]) -> pd.DataFrame:
    """Exact logger-host marks, independent of measurement rows and RTC."""
    metadata = session.get("meta", {})
    origin = metadata.get("recording_bounds", {}).get("start_host_us")
    rows = []
    if isinstance(origin, int):
        for event in metadata.get("bdq_events", []):
            host = event.get("host_monotonic_us")
            if event.get("event_type") == "user_mark" and isinstance(host, int):
                rows.append({"time_s": (host-origin)/1e6, "mark": 1, "event_id": event.get("event_id")})
    return pd.DataFrame(rows, columns=["time_s", "mark", "event_id"])


def native_summary(session: Mapping[str, Any]) -> dict:
    """Recording scope and source counts without inventing a primary row count."""
    metadata = session.get("meta", {})
    window = acquisition_window(session)
    return {"data_layout": NATIVE_SESSION_LAYOUT, "recording_bounds": copy.deepcopy(metadata.get("recording_bounds", {})),
        "t_start_s": window[0] if window else None, "t_end_s": window[1] if window else None,
        "duration_s": window[1] if window else None,
        "measurement_status": metadata.get("measurement_status", "unknown"),
        "source_point_counts": {key: len(frame) for key, frame in session.get("stream_dfs", {}).items()
                                if key in metadata.get("measurement_streams", [])},
        "source_coverage": copy.deepcopy(metadata.get("source_coverage", {})),
        "processing_fingerprint": metadata.get("native_processing", {}).get("fingerprint")}


def signal_frame(session: Mapping[str, Any], signal: str) -> tuple[pd.DataFrame, str, dict]:
    """Resolve a registered signal to its owning frame; never choose ambiguously."""
    info = dict(session.get("meta", {}).get("signals", {}).get(signal, {}))
    if not is_native(session):
        frame = session.get("df")
        if isinstance(frame, pd.DataFrame) and signal in frame:
            return frame, signal, info
        raise KeyError(f"Signal is unavailable: {signal}")
    stream, field = info.get("stream"), info.get("field")
    if stream is None and QUALIFIER in signal:
        stream, field = signal.split(QUALIFIER, 1)
    frames = session.get("stream_dfs", {})
    if stream in frames and field in frames[stream]:
        return frames[stream], field, {**info, "stream": stream, "field": field}
    candidates = [(key, frame) for key, frame in frames.items() if signal in frame]
    if len(candidates) != 1:
        raise KeyError(f"Signal needs an unambiguous stream and field: {signal}")
    stream, frame = candidates[0]
    return frame, signal, {**info, "stream": stream, "field": signal}


def nominal_interval(frame: pd.DataFrame) -> float:
    if "time_s" not in frame or len(frame) < 2:
        return float("nan")
    time = pd.to_numeric(frame.time_s, errors="coerce").to_numpy(dtype=float)
    delta = np.diff(time)
    valid = np.isfinite(delta) & (delta > 0)
    for key in _BOUNDARIES:
        if key in frame:
            value = frame[key].to_numpy()
            valid &= value[1:] == value[:-1]
    return float(np.median(delta[valid])) if valid.any() else float("nan")


def continuous_intervals(frame: pd.DataFrame, fields: Sequence[str] = (), *,
                         max_gap_s: float | None = None) -> list[np.ndarray]:
    """Return positional runs with finite evidence, one epoch and bounded gaps."""
    if "time_s" not in frame or frame.empty:
        return []
    time = pd.to_numeric(frame.time_s, errors="coerce").to_numpy(dtype=float)
    valid = np.isfinite(time)
    for field in fields:
        valid &= np.isfinite(pd.to_numeric(frame[field], errors="coerce").to_numpy(dtype=float))
    gap = 3 * nominal_interval(frame) if max_gap_s is None else float(max_gap_s)
    if not np.isfinite(gap) or gap <= 0:
        gap = 0  # A lone observation establishes no interpolation interval.
    breaks = np.ones(len(frame), dtype=bool)
    if len(frame) > 1:
        delta = np.diff(time)
        breaks[1:] = ~valid[:-1] | ~valid[1:] | (delta <= 0) | (delta > gap)
        for key in _BOUNDARIES:
            if key in frame:
                values = frame[key].to_numpy()
                breaks[1:] |= values[1:] != values[:-1]
        if "status_flags" in frame:
            flags = pd.to_numeric(frame.status_flags, errors="coerce").fillna(0).to_numpy(dtype="uint64")
            # BDQ DiscontinuityBefore and SourceRecoveryBefore.
            breaks |= (flags & (0x01 | 0x04)) != 0
    indices = np.flatnonzero(valid)
    if not len(indices):
        return []
    cuts = np.flatnonzero(breaks[indices])[1:]
    return [part for part in np.split(indices, cuts) if len(part)]


def align_signal(session: Mapping[str, Any], signal: str, target_time_s: np.ndarray, *,
                 max_gap_s: float | None = None) -> np.ndarray:
    """Linear interpolation within coverage only, with no clock/gap bridging.

    Exact isolated observations are usable at their observed instant. Overlap
    between clock epochs is ambiguous and remains unavailable.
    """
    frame, field, _ = signal_frame(session, signal)
    target = np.asarray(target_time_s, dtype=float)
    result = np.full(target.shape, np.nan)
    coverage = np.zeros(target.shape, dtype=np.uint16)
    time = pd.to_numeric(frame.get("time_s"), errors="coerce").to_numpy(dtype=float)
    values = pd.to_numeric(frame[field], errors="coerce").to_numpy(dtype=float)
    for run in continuous_intervals(frame, [field], max_gap_s=max_gap_s):
        mask = np.isfinite(target) & (target >= time[run[0]]) & (target <= time[run[-1]])
        result[mask] = np.interp(target[mask], time[run], values[run])
        coverage[mask] += 1
    result[coverage != 1] = np.nan
    return result


def consumer_frame(session: Mapping[str, Any], trigger: str, signals: Sequence[str] = (), *,
                   max_gap_s: float | None = None) -> pd.DataFrame:
    """Build only the requested columns on the trigger's own observed timeline."""
    source, field, info = signal_frame(session, trigger)
    wanted = list(dict.fromkeys([trigger, *signals]))
    frame = source.loc[:, [key for key in _EVIDENCE if key in source]].copy()
    for signal in wanted:
        owner, column, _ = signal_frame(session, signal)
        frame[signal] = (owner[column].to_numpy() if owner is source else
                         align_signal(session, signal, frame.time_s.to_numpy(), max_gap_s=max_gap_s))
    frame.attrs["alignment"] = {"schema": "bodaqs.consumer_alignment.v1", "trigger_stream": info.get("stream", "primary"),
        "trigger_field": field, "signals": wanted, "max_gap_s": max_gap_s,
        "default_max_gap_periods": 3, "extrapolation": False}
    return frame


def register_native_signals(session: dict) -> dict:
    """Build stream-qualified registry entries from declared source metadata."""
    from .signal_registry import build_signals_registry
    registry = {}
    secondary = session.setdefault("meta", {}).setdefault("secondary_streams", {})
    for stream, frame in session.get("stream_dfs", {}).items():
        details = secondary.setdefault(stream, {})
        details["data_layout"] = NATIVE_SESSION_LAYOUT
        if "time_s" in frame:
            details.setdefault("time_col", "time_s")
        hints = copy.deepcopy(details.get("signals", {}))
        hints.update(copy.deepcopy(details.get("channel_info", {})))
        for channel in details.get("channels", []):
            if isinstance(channel, Mapping) and channel.get("field"):
                hints.setdefault(channel["field"], {}).update(channel)
        local = {"df": frame, "meta": {"channel_info": hints}}
        build_signals_registry(local, strict=False, non_signal_columns=_EVIDENCE)
        for field, signal in local["meta"]["signals"].items():
            # Only declared channels or canonical engineering columns are
            # semantic signals. Numeric transport evidence stays inspectable.
            if field not in hints and " [" not in field:
                continue
            signal.update(hints.get(field, {}))
            signal.update({"stream": stream, "field": field})
            registry[f"{stream}{QUALIFIER}{field}"] = signal
    session.setdefault("meta", {})["signals"] = registry
    return session
