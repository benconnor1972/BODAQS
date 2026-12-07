from __future__ import annotations
from typing import Any, Dict, List, Mapping, Optional, Sequence, Tuple
from .model import validate_events_df
from .metrics import extract_metrics_df  # contract: metrics live in metrics.py
from .signal_selectors import SIGNAL_SELECTOR_FIELDS, selector_matches_signal
from .timebase import continuous_segments, finite_segments, time_searchsorted
from .schema import reject_custom_triggers

import copy
import itertools
import math
import numpy as np
import pandas as pd
import logging

logger = logging.getLogger(__name__)

_EVENT_INPUT_SELECTOR_FIELDS = SIGNAL_SELECTOR_FIELDS | {"kind", "op_chain"}


# Optional SciPy peak finding
try:
    from scipy.signal import find_peaks  # type: ignore
    _HAVE_SCIPY = True
except Exception:
    _HAVE_SCIPY = False

def _require_inputs(df: Optional[pd.DataFrame] = None,
                   meta: Optional[Dict[str, Any]] = None,
                   schema: Optional[Dict[str, Any]] = None):
    """Notebook-compat input resolver.

    In the original notebook, this pulled from globals (df/data_rs + schema dict).
    In the package version, you should pass `df` and `schema` explicitly.

    Returns (df, meta, schema).
    """
    if meta is None:
        meta = {}
    if df is None:
        # Fallback for notebook usage
        if "data_rs" in globals():
            df = globals()["data_rs"]
        elif "data" in globals():
            df = globals()["data"]
        else:
            raise ValueError("No dataframe provided and no global 'data_rs'/'data' found.")
    if schema is None:
        if "schema" in globals():
            schema = globals()["schema"]
        else:
            raise ValueError("No schema provided and no global 'schema' found.")
    return df, meta, schema


def _to_seconds(series: pd.Series) -> np.ndarray:
    """Return time in seconds as float64 from a numeric/Timedelta/Datetime series."""
    s = series
    dt = s.dtype

    # Handle Timedelta64[ns]
    if np.issubdtype(dt, np.timedelta64):
        return s.astype("timedelta64[ns]").view("int64") / 1e9

    # Handle Datetime64[ns]
    if np.issubdtype(dt, np.datetime64):
        base = s.astype("datetime64[ns]").view("int64")[0]
        return (s.astype("datetime64[ns]").view("int64") - base) / 1e9

    # Already numeric → assume seconds
    return pd.to_numeric(s, errors="coerce").to_numpy(dtype=float)

def _robust_dt(
    df: pd.DataFrame,
    meta: dict,
    *,
    time_s: Optional[np.ndarray] = None,
) -> float:
    """Try meta['dt'], else estimate from 't' column."""
    dt_val = float(meta.get("dt", np.nan))
    if np.isfinite(dt_val) and dt_val > 0:
        return dt_val
    if "time_s" in df.columns and len(df) > 1:
        t_sec = time_s if time_s is not None else _to_seconds(df["time_s"])
        diffs = np.diff(t_sec)
        diffs = diffs[(diffs > 0) & np.isfinite(diffs)]
        if diffs.size:
            return float(np.median(diffs))
    return float("nan")

def _sec_to_samples_opt(s: float | None, dt: float) -> int | None:
    """Seconds → samples; returns None if dt invalid or s is None."""
    if s is None:
        return None
    if not np.isfinite(dt) or dt <= 0:
        return None
    return int(round(float(s) / float(dt)))

def _clip_bounds(n: int, i0: int, i1: int):
    return max(0, i0), min(n, i1)

def _series_get(df: pd.DataFrame, name: str):
    if not name:
        raise KeyError("Series name is None — check trigger.signal and suffix mapping.")
    if name not in df.columns:
        raise KeyError(f"Series '{name}' not found in event_analysis_df columns.")
    return df[name].to_numpy()


class _DetectionContext:
    """Per-detection immutable array and derived-signal cache."""

    def __init__(self, df: pd.DataFrame):
        self.df = df
        self.time_s = _to_seconds(df["time_s"])
        self._float_series: dict[str, np.ndarray] = {}
        self._phased_inputs: dict[
            tuple[str, tuple[tuple[str, Any, Any, int], ...], float, int],
            tuple[np.ndarray, dict[str, np.ndarray], dict[str, int]],
        ] = {}
        self._finite_bounds: dict[str, tuple[float, float]] = {}
        self.segments = continuous_segments(df)
        self.segment_starts = np.asarray([s for s, _ in self.segments], dtype=int)
        self._candidates: dict[Any, tuple[list[dict], np.ndarray]] = {}
        self._segment_contexts: dict[tuple[int, int], _DetectionContext] = {}
        self._smoothed: dict[tuple[str, int], np.ndarray] = {}
        self._signal_segments: dict[str, list[tuple[int, int]]] = {}

    def signal_segments(self, name: str) -> list[tuple[int, int]]:
        if name not in self._signal_segments:
            self._signal_segments[name] = finite_segments(self.float_series(name), self.segments)
        return self._signal_segments[name]

    def bounds(self, index: int) -> tuple[int, int]:
        return self.segments[int(np.searchsorted(self.segment_starts, index, side="right") - 1)]

    def smoothed_series(self, name: str, win: int) -> np.ndarray:
        key = (name, win)
        if key not in self._smoothed:
            values = self.float_series(name)
            out = np.full(len(values), np.nan)
            for start, end in self.signal_segments(name):
                out[start:end] = _moving_average_1d(values[start:end], win)
            self._smoothed[key] = out
        return self._smoothed[key]

    def trigger_candidates(self, ev: dict, dt: float, scanner, base_time: float | None) -> list[dict]:
        """Scan continuous signals once; relative searches only select anchors.

        Prominence/distance, hysteresis, dwell and smoothing are evaluated on
        complete segments, independently of each caller's search window.
        """
        trig = ev["trigger"]
        name = ev["inputs"].get(trig.get("signal"))
        if not name:
            return []
        config = {k: v for k, v in trig.items()
                  if k not in {"id", "type", "search", "debounce", "base_trigger"}}
        smooth_ms = (trig.get("search") or {}).get("smooth_ms")
        if smooth_ms is not None:
            config["search"] = {"smooth_ms": smooth_ms}
        key = (scanner.__name__, name, float(dt), _freeze_trigger(config),
               ev["inputs"].get("disp"))
        if key not in self._candidates:
            candidates = []
            for start, end in self.signal_segments(name):
                bounds = (start, end)
                local = self._segment_contexts.get(bounds)
                if local is None:
                    local = _DetectionContext(self.df.iloc[start:end])
                    local.time_s = self.time_s[start:end]
                    self._segment_contexts[bounds] = local
                scan_ev = dict(ev, trigger=config)
                found = scanner(local.df, dt, scan_ev, base_t0_sec=None, context=local)
                edge = float(trig.get("edge_ignore_s", 0) or 0)
                for candidate in found:
                    idx = int(candidate["t0_index"]) + start
                    if (self.time_s[idx] < self.time_s[start] + edge
                            or self.time_s[idx] > self.time_s[end - 1] - edge):
                        continue
                    candidates.append({**candidate, "t0_index": idx,
                                       "t0_time": float(self.time_s[idx]),
                                       "_continuous_segment": start})
            candidates.sort(key=lambda c: c["t0_index"])
            self._candidates[key] = (candidates, np.asarray([c["t0_index"] for c in candidates]))
        candidates, indices = self._candidates[key]
        lo, hi = _resolve_search_window(trig, self.time_s, base_time)
        if base_time is not None and np.isfinite(base_time):
            anchor = time_searchsorted(self.time_s, base_time)
            if anchor >= len(self.time_s):
                return []
            start, end = self.bounds(anchor)
            lo, hi = max(lo, start), min(hi, end)
            signal_segments = self.signal_segments(name)
            signal_starts = [a for a, _ in signal_segments]
            part = int(np.searchsorted(signal_starts, anchor, side="right") - 1)
            if part < 0 or anchor >= signal_segments[part][1]:
                return []
            start, end = signal_segments[part]
            lo, hi = max(lo, start), min(hi, end)
        a, b = np.searchsorted(indices, [lo, hi], side="left")
        return candidates[a:b]

    def float_series(self, name: str) -> np.ndarray:
        cached = self._float_series.get(name)
        if cached is None:
            cached = _series_get(self.df, name).astype(float, copy=False)
            self._float_series[name] = cached
        return cached

    def phased_inputs(
        self,
        *,
        series_name: str,
        bands: Mapping[str, Any],
        smooth_ms: Optional[float],
        dt: float,
    ) -> tuple[np.ndarray, dict[str, np.ndarray], dict[str, int]]:
        smooth_win = 1
        if smooth_ms is not None and np.isfinite(dt) and dt > 0:
            smooth_win = max(1, int(round((float(smooth_ms) / 1000.0) / dt)))

        bands_key = tuple(
            (name, (bands.get(name, {}) or {}).get("min", -np.inf),
             (bands.get(name, {}) or {}).get("max", np.inf),
             int((bands.get(name, {}) or {}).get("dwell_samples", 1) or 1))
            for name in ("neg", "zero", "pos")
        )

        key = (series_name, bands_key, float(dt), smooth_win)
        cached = self._phased_inputs.get(key)
        if cached is not None:
            return cached

        y = self.float_series(series_name)
        if smooth_win > 1:
            y_s = self.smoothed_series(series_name, smooth_win)
        else:
            y_s = y

        masks: dict[str, np.ndarray] = {}
        dwells: dict[str, int] = {}
        for name in ("neg", "zero", "pos"):
            cfg = bands.get(name, {}) or {}
            bmin = cfg.get("min", -np.inf)
            bmax = cfg.get("max", np.inf)
            masks[name] = (y_s >= bmin) & (y_s <= bmax)
            dwells[name] = int(cfg.get("dwell_samples", 1) or 1)

        cached = (y, masks, dwells)
        self._phased_inputs[key] = cached
        return cached

    def finite_bounds(self, name: str) -> tuple[float, float]:
        cached = self._finite_bounds.get(name)
        if cached is None:
            arr = self.float_series(name)
            cached = (float(np.nanmin(arr)), float(np.nanmax(arr)))
            self._finite_bounds[name] = cached
        return cached

def _nan_frac(arr):
    return float(np.mean(np.isnan(arr))) if arr.size else 1.0

def _resolve_search_window(trig: dict, t: np.ndarray, base_t0_sec: float | None):
    """
    Return (i0, i1) index bounds into t for trigger search.

    Semantics:
      - If trig.search is absent/empty and base_t0_sec is None/invalid → whole series [0, n)
      - Otherwise:
          * base time = base_t0_sec (if finite) else t[0]
          * start = base + min_delay_s
          * end   = base + max_delay_s (or last time if max_delay_s missing)
    """
    search = trig.get("search") or {}
    n = len(t)
    if n == 0:
        return 0, 0

    if not search and (base_t0_sec is None or not np.isfinite(base_t0_sec)):
        return 0, n

    min_delay_s = float(search.get("min_delay_s", 0.0))
    max_delay_s = search.get("max_delay_s", None)

    if base_t0_sec is None or not np.isfinite(base_t0_sec):
        base = float(t[0])
    else:
        base = float(base_t0_sec)

    start_sec = base + min_delay_s
    end_sec   = base + float(max_delay_s) if max_delay_s is not None else float(t[-1])

    i0 = time_searchsorted(t, start_sec)
    i1 = time_searchsorted(t, end_sec, side="right")
    return _clip_bounds(n, i0, i1)

def _event_has_semantic_inputs(ev: Mapping[str, Any]) -> bool:
    inputs = ev.get("inputs")
    if not isinstance(inputs, Mapping) or not inputs:
        return False
    return all(isinstance(v, Mapping) for v in inputs.values())


def _expand_event_instances(ev: dict, schema: dict) -> list[dict]:
    """Expand semantic-input events by declared context."""
    if not _event_has_semantic_inputs(ev):
        raise ValueError(f"Event {ev.get('id', '?')!r}: events must define semantic inputs")
    return _expand_semantic_event_instances(ev)


def _expand_semantic_event_instances(ev: Mapping[str, Any]) -> list[dict]:
    expand = ev.get("expand")
    if expand is None:
        return [dict(ev)]
    if not isinstance(expand, Mapping):
        raise ValueError(f"Event {ev.get('id', '?')!r}: expand must be an object")

    unknown = sorted(str(k) for k in expand.keys() if str(k) not in _EVENT_INPUT_SELECTOR_FIELDS)
    if unknown:
        raise ValueError(f"Event {ev.get('id', '?')!r}: expand has unsupported field(s): {unknown}")

    keys: list[str] = []
    value_lists: list[list[Any]] = []
    for key, raw_values in expand.items():
        key_s = str(key)
        values = list(raw_values) if isinstance(raw_values, (list, tuple, set)) else [raw_values]
        values = [value for value in values if value is not None and str(value).strip()]
        if not values:
            raise ValueError(f"Event {ev.get('id', '?')!r}: expand.{key_s} must contain at least one value")
        keys.append(key_s)
        value_lists.append(values)

    out: list[dict] = []
    for values in itertools.product(*value_lists):
        context = dict(zip(keys, values))
        ev2 = copy.deepcopy(dict(ev))
        ev2.pop("expand", None)
        ev2["_expansion"] = context
        ev2["inputs"] = _inputs_with_expansion_context(ev.get("inputs") or {}, context, event_id=str(ev.get("id", "?")))
        out.append(ev2)
    return out


def _inputs_with_expansion_context(
    inputs: Mapping[str, Any],
    context: Mapping[str, Any],
    *,
    event_id: str,
) -> dict[str, Any]:
    out: dict[str, Any] = {}
    for role, raw_selector in inputs.items():
        role_name = str(role).strip()
        if not role_name:
            raise ValueError(f"Event {event_id!r}: inputs contains an empty role name")
        if not isinstance(raw_selector, Mapping):
            raise ValueError(f"Event {event_id!r}: inputs.{role_name} must be a semantic selector object")

        if "selector" in raw_selector:
            wrapped = dict(raw_selector)
            selector = dict(raw_selector.get("selector") or {})
            for key, value in context.items():
                selector.setdefault(str(key), value)
            wrapped["selector"] = selector
            out[role_name] = wrapped
        else:
            selector = dict(raw_selector)
            for key, value in context.items():
                selector.setdefault(str(key), value)
            out[role_name] = selector
    return out


def _resolve_inputs_for_event(ev: Mapping[str, Any], schema: dict, meta: dict | None = None) -> dict:
    """Resolve an event's role inputs using semantic selectors."""
    if not _event_has_semantic_inputs(ev):
        raise ValueError(f"Event {ev.get('id', '?')!r}: events must define semantic inputs")
    return _resolve_inputs_from_event_inputs(ev.get("inputs") or {}, meta=meta, event_id=str(ev.get("id", "?")))


def _resolve_inputs_from_event_inputs(
    inputs: Mapping[str, Any],
    *,
    meta: dict | None = None,
    event_id: str = "?",
) -> dict[str, str]:
    signals = meta.get("signals") if isinstance(meta, dict) else None
    if not isinstance(signals, Mapping) or not signals:
        raise KeyError(f"Event {event_id!r}: semantic inputs require meta.signals")

    resolved: dict[str, str] = {}
    for role, raw_selector in inputs.items():
        role_name = str(role).strip()
        if not role_name:
            raise ValueError(f"Event {event_id!r}: inputs contains an empty role name")
        selector = _event_input_selector(raw_selector, event_id=event_id, role=role_name)
        matches = [
            str(col)
            for col, info in signals.items()
            if isinstance(info, Mapping) and _event_input_matches_signal(info, selector)
        ]
        if not matches:
            raise KeyError(
                f"Event {event_id!r}: input role {role_name!r} selector did not match any signal: "
                f"selector={selector!r}"
            )
        if len(matches) > 1 and meta.get("data_layout") == "native_multistream_v1":
            primary = [key for key in matches if signals[key].get("processing_role") == "primary_analysis"]
            if len(primary) == 1:
                matches = primary
        if len(matches) > 1:
            raise ValueError(
                f"Event {event_id!r}: input role {role_name!r} selector matched multiple signals: "
                f"selector={selector!r} matches={matches}"
            )
        resolved[role_name] = matches[0]
    return resolved


def _event_input_selector(raw_selector: Any, *, event_id: str, role: str) -> dict[str, Any]:
    if not isinstance(raw_selector, Mapping):
        raise ValueError(f"Event {event_id!r}: inputs.{role} must be a semantic selector object")

    if "selector" in raw_selector:
        selector = raw_selector.get("selector")
        if not isinstance(selector, Mapping):
            raise ValueError(f"Event {event_id!r}: inputs.{role}.selector must be an object")
        raw = dict(selector)
    else:
        raw = dict(raw_selector)

    unknown = sorted(str(k) for k in raw.keys() if str(k) not in _EVENT_INPUT_SELECTOR_FIELDS)
    if unknown:
        raise ValueError(f"Event {event_id!r}: inputs.{role} has unsupported selector field(s): {unknown}")
    if not raw:
        raise ValueError(f"Event {event_id!r}: inputs.{role} selector must not be empty")
    return {str(k): v for k, v in raw.items()}


def _event_input_matches_signal(signal_info: Mapping[str, Any], selector: Mapping[str, Any]) -> bool:
    if not selector_matches_signal(signal_info, selector):
        return False

    expected_kind = selector.get("kind")
    if expected_kind is not None and str(signal_info.get("kind") or "").strip() != str(expected_kind).strip():
        return False

    if "op_chain" in selector:
        expected_ops = _norm_op_chain(selector.get("op_chain"))
        actual_ops = _norm_op_chain(signal_info.get("op_chain"))
        if expected_ops:
            if not set(expected_ops).issubset(set(actual_ops)):
                return False
        elif actual_ops:
            return False

    return True


def _norm_op_chain(value: Any) -> tuple[str, ...]:
    if value is None:
        return ()
    if isinstance(value, (list, tuple)):
        return tuple(str(v).strip() for v in value if str(v).strip())
    text = str(value).strip()
    if not text:
        return ()
    if "|" in text:
        return tuple(part.strip() for part in text.split("|") if part.strip())
    return (text,)


def _event_context_label(ev: Mapping[str, Any]) -> str:
    context = ev.get("_expansion")
    if isinstance(context, Mapping) and context:
        parts = [f"{k}={v}" for k, v in sorted(context.items()) if str(v).strip()]
        if parts:
            if len(parts) == 1:
                return str(next(iter(context.values()))).strip()
            return ",".join(parts)
    return "semantic"

def _validate_event_series_with_map(ev: dict, df: pd.DataFrame, inputs_map: dict):
    """
    Validate that trigger/conditions/metrics refer to signals present in `inputs_map`,
    and that the mapped DataFrame columns exist.
    """
    ev_id = ev.get("id", "(unknown)")
    trig = ev.get("trigger", {}) or {}

    # ---- Trigger ----
    sig = trig.get("signal")
    if sig:
        if sig not in inputs_map:
            raise KeyError(
                f"Event '{ev_id}': trigger.signal='{sig}' not found in resolved inputs_map keys {list(inputs_map.keys())}."
            )
        col = inputs_map[sig]
        if col not in df.columns:
            raise KeyError(
                f"Event '{ev_id}': trigger.signal '{sig}' maps to column '{col}', "
                f"which is not in event_analysis_df."
            )

    # ---- Collect referenced signals in conditions & metrics ----
    def _collect_refs(blocks):
        refs = set()
        for blk in (blocks or []):
            if not isinstance(blk, dict):
                continue
            for key in ("any_of", "all_of"):
                tests = blk.get(key) or []
                if not isinstance(tests, list):
                    continue
                for test in tests:
                    if not isinstance(test, dict):
                        continue
                    s = test.get("signal")
                    if s:
                        refs.add(s)
        return refs


    cond_refs   = _collect_refs(ev.get("preconditions")) | _collect_refs(ev.get("postconditions"))
    metric_refs = {
        m.get("signal")
        for m in (ev.get("metrics") or [])
        if isinstance(m, dict)
        and str(m.get("type", "")).strip() != "trigger_delta"
        and m.get("signal")
    }
    needed      = {x for x in (cond_refs | metric_refs) if x}

    # ---- Validate each referenced signal via the resolved mapping ----
    for name in needed:
        if name not in inputs_map:
            avail = sorted(inputs_map.keys())
            raise KeyError(
                f"Event '{ev_id}': a condition/metric references '{name}', "
                f"but resolved inputs_map only has {avail}."
            )

        col = inputs_map[name]
        if col not in df.columns:
            raise KeyError(
                f"Event '{ev_id}': signal '{name}' maps to column '{col}', "
                f"which is not in event_analysis_df."
            )

    for m in (ev.get("metrics") or []):
        if not isinstance(m, dict):
            continue
        if str(m.get("type", "")).strip() != "trigger_delta":
            continue
        if m.get("signal"):
            raise ValueError(f"Event '{ev_id}': trigger_delta must not define 'signal'.")
        quantity = str(m.get("quantity", "")).strip().lower()
        if quantity not in {"seconds", "samples"}:
            raise ValueError(
                f"Event '{ev_id}': trigger_delta requires quantity 'seconds' or 'samples', got {quantity!r}."
            )
        if not str(m.get("start_trigger", "")).strip() or not str(m.get("end_trigger", "")).strip():
            raise ValueError(f"Event '{ev_id}': trigger_delta requires non-empty start_trigger and end_trigger.")

def _hash_event_params(ev_resolved: dict, *, schema_version: str = "") -> str:
    """
    Contract: params_hash is a hash of the event’s effective schema block.
    We hash a stable JSON serialization of the resolved event dict plus schema_version.
    """
    import json, hashlib
    payload = {"schema_version": str(schema_version), "event": ev_resolved}
    b = json.dumps(payload, sort_keys=True, default=str).encode("utf-8")
    return hashlib.sha256(b).hexdigest()

def _freeze_trigger(value):
    if isinstance(value, Mapping):
        return tuple(sorted((k, _freeze_trigger(v)) for k, v in value.items()))
    if isinstance(value, (list, tuple)):
        return tuple(_freeze_trigger(v) for v in value)
    return value


def _trigger_local_extrema(df, dt, ev, base_t0_sec=None, *, context=None):
    context = context or _DetectionContext(df)
    return context.trigger_candidates(ev, dt, _scan_local_extrema, base_t0_sec)


def _trigger_threshold_crossing(df, dt, ev, base_t0_sec=None, *, context=None):
    context = context or _DetectionContext(df)
    return context.trigger_candidates(ev, dt, _scan_threshold_crossing, base_t0_sec)


def _trigger_phased_threshold_crossing(df, dt, ev, base_t0_sec=None, *, context=None):
    context = context or _DetectionContext(df)
    return context.trigger_candidates(ev, dt, _scan_phased_threshold_crossing, base_t0_sec)


def _scan_local_extrema(df, dt, ev, base_t0_sec=None, *, context=None):
    trig = ev["trigger"]
    signal = trig.get("signal")            # 'disp' | 'vel' | 'acc'
    kind = trig.get("kind")                # 'min' | 'max'
    prom = trig.get("prominence")          # units of the chosen series
    dist_s = trig.get("distance_s")
    edge_ignore_s = trig.get("edge_ignore_s")

    series_name = ev["inputs"].get(signal)
    if context is not None:
        y = context.float_series(series_name)
        t = context.time_s
    else:
        y = _series_get(df, series_name).copy()
        t = _to_seconds(df["time_s"])
    n = len(y)
    if n == 0:
        return []

    # base series (peaks operate on this)
    if kind == "min":
        y_proc = -y
        prom_arg = prom if prom is None else float(prom)
    else:
        y_proc = y
        prom_arg = prom if prom is None else float(prom)

    distance = _sec_to_samples_opt(dist_s, dt)

    # edge ignore in samples
    edge = _sec_to_samples_opt(edge_ignore_s, dt) or 0

    # search window (for secondary vs primary)
    i0, i1 = _resolve_search_window(trig, t, base_t0_sec)
    if i0 >= i1:
        return []

    # clamp window to edge-ignore region
    search_lo = max(edge, i0)
    search_hi = min(n - edge, i1)
    if search_lo >= search_hi:
        return []

    if _HAVE_SCIPY:
        y_sub = y_proc[search_lo:search_hi]
        kwargs = {}
        if prom_arg is not None:
            kwargs["prominence"] = prom_arg
        if (distance is not None) and (distance > 1):
            kwargs["distance"] = int(distance)
        idx_local, props = find_peaks(y_sub, **kwargs)
        prominences = props.get("prominences", np.full_like(idx_local, np.nan, dtype=float)) if props else np.full(0, np.nan)
        idx = idx_local + search_lo
    else:
        idx = np.arange(search_lo + 1, search_hi - 1)
        prominences = []
        kept = []
        if kind == "min":
            cand = idx[(y[idx] < y[idx-1]) & (y[idx] <= y[idx+1])]
            win = max(5, int(distance) if distance else 5)
            for i in cand:
                L = max(0, i-win); R = min(n, i+win+1)
                ref = np.nanmax(y[L:R])
                p = (ref - y[i])
                if prom is None or (p >= prom):
                    kept.append(i); prominences.append(p)
        else:
            cand = idx[(y[idx] > y[idx-1]) & (y[idx] >= y[idx+1])]
            win = max(5, int(distance) if distance else 5)
            for i in cand:
                L = max(0, i-win); R = min(n, i+win+1)
                ref = np.nanmin(y[L:R])
                p = (y[i] - ref)
                if prom is None or (p >= prom):
                    kept.append(i); prominences.append(p)
        idx = np.array(kept, dtype=int)
        prominences = np.array(prominences, dtype=float)

    # Package
    out = []
    for i, p in zip(idx, prominences if len(prominences) else [np.nan]*len(idx)):
        out.append({
            "t0_index": int(i),
            "t0_time": float(t[i]),
            "trigger_strength": float(p) if np.isfinite(p) else None,
            "trigger_value": float(y[i]) if np.isfinite(y[i]) else None,
        })
    return out

def _scan_threshold_crossing(df, dt, ev, base_t0_sec=None, *, context=None):
    """
    Implements 'simple_threshold_crossing' (and legacy 'threshold_crossing').

    When base_t0_sec is not None and trigger.search is present,
    restricts search to that time window (used for secondary triggers).
    """
    trig = ev["trigger"]
    signal = trig.get("signal")
    if not signal:
        return []

    direction = trig.get("dir", "either")
    value = float(trig.get("value", 0.0))
    hyster = float(trig.get("hysteresis", 0.0))

    series_name = ev["inputs"].get(signal)   # e.g. 'rear_shock [mm]_vel'
    if context is not None:
        y = context.float_series(series_name)
        t = context.time_s
    else:
        y = _series_get(df, series_name).astype(float)
        t = _to_seconds(df["time_s"])
    n = len(y)
    if n == 0:
        return []

    # optional displacement for scoring
    disp_col = ev["inputs"].get("disp")
    if disp_col:
        x = (
            context.float_series(disp_col)
            if context is not None
            else np.asarray(_series_get(df, disp_col), dtype=float)
        )
    else:
        x = None

    # search window
    i0, i1 = _resolve_search_window(trig, t, base_t0_sec)
    if i0 >= i1:
        return []

    crossings = []
    armed_rising = True
    armed_falling = True

    for i in range(max(1, i0), i1):
        y0, y1 = y[i-1], y[i]

        if direction in ("rising", "either"):
            if armed_rising and (y0 < value) and (y1 >= value):
                crossings.append(i)
                armed_rising = False
            if (y1 <= value - hyster):
                armed_rising = True

        if direction in ("falling", "either"):
            if armed_falling and (y0 > value) and (y1 <= value):
                crossings.append(i)
                armed_falling = False
            if (y1 >= value + hyster):
                armed_falling = True

    crossings = np.unique(np.asarray(crossings, dtype=int))

    out = []
    for i in crossings:
        d = {
            "t0_index": int(i),
            "t0_time": float(t[i]),
            "trigger_value": float(y[i]),
            "trigger_strength": float(abs(y[i] - y[i-1])) if i > 0 and np.isfinite(y[i-1]) else None,
        }
        if x is not None and 0 <= i < len(x) and np.isfinite(x[i]):
            d["disp"] = float(x[i])
        out.append(d)

    return out

def _trigger_zero_crossing(df, dt, ev, base_t0_sec=None, *, context=None):
    trig = ev["trigger"].copy()
    trig.setdefault("value", 0.0)
    ev2 = dict(ev); ev2["trigger"] = trig
    return _trigger_threshold_crossing(
        df,
        dt,
        ev2,
        base_t0_sec=base_t0_sec,
        context=context,
    )

def _scan_phased_threshold_crossing(df, dt, ev, base_t0_sec=None, *, context=None):
    """
    Phased threshold crossing trigger.

    Looks for an ordered phase sequence in the chosen signal, constrained by:
      - trigger.search.min_delay_s / max_delay_s (resolved via _resolve_search_window)
      - trigger.search.smooth_ms (optional smoothing window)
      - bands.<neg/zero/pos>.{min,max,dwell_samples}
      - cross_samples (minimum dwell in the final band)

    Phase runs must be adjacent: once the first phase is accepted, each next
    phase must start on the immediately following sample.

    Backward compatibility:
      - dir='rising' maps to phase_sequence='neg_zero_pos'
      - dir='falling' maps to phase_sequence='pos_zero_neg'
      - dir='either' scans both full three-phase sequences

    Direct two-phase sequences such as neg_pos and pos_neg are allowed for
    cases where the signal steps across a narrow zero band without landing in
    it. Since these matches have no zero run, they align to the first sample in
    the final band.

    Works for both:
      - primary triggers (base_t0_sec=None -> search over whole frame or search window)
      - secondary triggers (base_t0_sec = time of base trigger -> windowed after base)
    """
    trig = ev["trigger"]
    signal = trig.get("signal")
    if not signal:
        return []

    # signal -> column
    series_name = ev["inputs"].get(signal)
    y = (
        context.float_series(series_name)
        if context is not None
        else _series_get(df, series_name).astype(float)
    )
    n = len(y)
    if n == 0:
        return []

    t = context.time_s if context is not None else _to_seconds(df["time_s"])

    search = trig.get("search", {}) or {}
    bands = trig.get("bands", {}) or {}
    cross_samples = int(trig.get("cross_samples", 1) or 1)
    trigger_point = str(trig.get("trigger_point", "zero_center") or "zero_center")

    # --- Search window in index space (shared helper) ---
    i0, i1 = _resolve_search_window(trig, t, base_t0_sec)
    i0, i1 = _clip_bounds(n, i0, i1)
    if i0 >= i1:
        return []

    # --- Optional smoothing and band masks ---
    smooth_ms = search.get("smooth_ms")
    if context is not None:
        y, masks, dwells = context.phased_inputs(
            series_name=series_name,
            bands=bands,
            smooth_ms=smooth_ms,
            dt=dt,
        )
    else:
        if smooth_ms is not None and np.isfinite(dt) and dt > 0:
            win = int(round((smooth_ms / 1000.0) / dt))
            if win > 1:
                kernel = np.ones(win, dtype=float) / win
                y_s = np.convolve(y, kernel, mode="same")
            else:
                y_s = y
        else:
            y_s = y

        masks = {}
        dwells = {}
        for name in ("neg", "zero", "pos"):
            cfg = bands.get(name, {}) or {}
            bmin = cfg.get("min", -np.inf)
            bmax = cfg.get("max", np.inf)
            masks[name] = (y_s >= bmin) & (y_s <= bmax)
            dwells[name] = int(cfg.get("dwell_samples", 1) or 1)

    sequence_aliases = {
        "rising": ("neg", "zero", "pos"),
        "falling": ("pos", "zero", "neg"),
        "neg_zero_pos": ("neg", "zero", "pos"),
        "pos_zero_neg": ("pos", "zero", "neg"),
        "zero_pos": ("zero", "pos"),
        "zero_neg": ("zero", "neg"),
        "pos_zero": ("pos", "zero"),
        "neg_zero": ("neg", "zero"),
        "neg_pos": ("neg", "pos"),
        "pos_neg": ("pos", "neg"),
    }

    def _norm_token(value):
        return str(value).strip().lower().replace("-", "_").replace(" ", "_")

    def _sequences_from_trigger():
        phase_sequence = trig.get("phase_sequence")
        if phase_sequence is not None:
            if isinstance(phase_sequence, str):
                raw_items = [phase_sequence]
            elif isinstance(phase_sequence, (list, tuple)):
                raw_items = list(phase_sequence)
            else:
                raw_items = [phase_sequence]
        else:
            raw_items = [trig.get("dir", "rising")]

        sequences = []
        for raw in raw_items:
            token = _norm_token(raw or "rising")
            if token == "either":
                sequences.extend([
                    sequence_aliases["neg_zero_pos"],
                    sequence_aliases["pos_zero_neg"],
                ])
            elif token in sequence_aliases:
                sequences.append(sequence_aliases[token])
            else:
                logger.warning(
                    "Unknown phased threshold phase_sequence/dir %r; using rising semantics",
                    raw,
                )
                sequences.append(sequence_aliases["rising"])

        deduped = []
        seen = set()
        for sequence in sequences:
            if sequence not in seen:
                seen.add(sequence)
                deduped.append(sequence)
        return deduped or [sequence_aliases["rising"]]

    def _trigger_point_index(zero_span, final_span):
        final_start, _final_end = final_span
        token = _norm_token(trigger_point)

        if zero_span is None:
            return final_start

        zero_start, zero_end = zero_span
        if token == "zero_start":
            return zero_start
        if token in ("zero_center", "zero_centre", "center", "centre"):
            return zero_start + (zero_end - zero_start - 1) // 2
        if token == "zero_end":
            return zero_end - 1
        if token == "final_start":
            return final_start

        logger.warning(
            "Unknown phased threshold trigger_point %r; using zero_center",
            trigger_point,
        )
        return zero_start + (zero_end - zero_start - 1) // 2

    def _scan(sequence):
        """Find all requested adjacent phase sequences within [i0, i1)."""
        cands = []
        i = i0
        while i < i1:
            runs = []

            first_phase = sequence[0]
            first_mask = masks[first_phase]
            first_start = i
            while first_start < i1 and not first_mask[first_start]:
                first_start += 1
            if first_start >= i1:
                break

            first_end = first_start
            while first_end < i1 and first_mask[first_end]:
                first_end += 1

            required = max(dwells[first_phase], 1)
            if first_phase == sequence[-1]:
                required = max(required, cross_samples, 1)

            if (first_end - first_start) < required:
                i = first_end
                continue

            runs.append((first_phase, first_start, first_end))
            cursor = first_end
            ok = True

            for phase in sequence[1:]:
                mask = masks[phase]
                if cursor >= i1 or not mask[cursor]:
                    ok = False
                    break

                phase_start = cursor
                phase_end = phase_start
                while phase_end < i1 and mask[phase_end]:
                    phase_end += 1

                required = max(dwells[phase], 1)
                if phase == sequence[-1]:
                    required = max(required, cross_samples, 1)

                if (phase_end - phase_start) < required:
                    ok = False
                    break

                runs.append((phase, phase_start, phase_end))
                cursor = phase_end

            if not ok:
                i = first_end
                continue

            zero_run = next(
                ((start, end) for phase, start, end in runs if phase == "zero"),
                None,
            )
            final_span = (runs[-1][1], runs[-1][2])
            t0_idx = _trigger_point_index(zero_run, final_span)
            strength = runs[-1][2] - runs[-1][1]
            cands.append({
                "t0_index": int(t0_idx),
                "t0_time": float(t[t0_idx]),
                "trigger_value": float(y[t0_idx]),
                "trigger_strength": float(strength),
            })

            # continue search after this full sequence
            i = runs[-1][2]
        return cands

    merged = {}
    for sequence in _sequences_from_trigger():
        for cand in _scan(sequence):
            merged[cand["t0_index"]] = cand
    return [merged[k] for k in sorted(merged.keys())]

def _eval_simple_tests(df, t0_idx, t, tests, inputs_map):
    def _sel(name): return df[inputs_map[name]].to_numpy()

    for test in tests:
        typ = test.get("type")
        signal = test.get("signal")
        if signal not in inputs_map:
            return False
        y = _sel(signal)

        w = test.get("_slice")
        seg = y[w[0]:w[1]] if w is not None else y
        if seg.size == 0:
            return False

        if typ == "range":
            lo = test.get("min", -np.inf)
            hi = test.get("max", np.inf)
            if not (np.nanmin(seg) >= lo and np.nanmax(seg) <= hi):
                return False

        elif typ == "delta":
            cmp = test.get("cmp")
            if cmp is None:
                raise ValueError("Condition test missing required key 'cmp' (see schema spec v0.1)")
            val = float(test.get("value", 0.0))
            ref = y[t0_idx]
            dseg = seg - ref
            cond = {
                ">=": np.nanmax(dseg) >= val,
                "<=": np.nanmin(dseg) <= val,
                ">":  np.nanmax(dseg) >  val,
                "<":  np.nanmin(dseg) <  val,
            }.get(cmp, False)
            if not cond:
                return False

        elif typ == "peak":
            kind = test.get("kind", "max")
            cmp = test.get("cmp")
            if cmp is None:
                raise ValueError("Condition test missing required key 'cmp' (see schema spec v0.1)")
            val = float(test.get("value", 0.0))
            peak_val = np.nanmax(seg) if kind == "max" else np.nanmin(seg)
            cond = {
                ">=": peak_val >= val,
                "<=": peak_val <= val,
                ">":  peak_val >  val,
                "<":  peak_val <  val,
            }.get(cmp, False)
            if not cond:
                return False
        else:
            return False
    return True

def _apply_conditions(df, dt, ev, t0_idx, inputs_map, *, context=None):
    """
    Evaluate pre/post conditions for an event candidate using a fully-resolved inputs_map.
    """
    if not ev.get("preconditions") and not ev.get("postconditions"):
        return True

    t = context.time_s if context is not None else _to_seconds(df["time_s"])

    def make_slice(within):
        start_s, end_s = within
        n = len(df)
        lo, hi = sorted((t[t0_idx] + start_s, t[t0_idx] + end_s))
        i0, i1 = time_searchsorted(t, lo), time_searchsorted(t, hi)
        i0, i1 = _clip_bounds(n, i0, i1)
        if context is not None:
            start, end = context.bounds(t0_idx)
            i0, i1 = max(i0, start), min(i1, end)
        limit = context.bounds(t0_idx)[1] if context is not None else n
        if i1 == i0 and i0 < limit:
            i1 = i0 + 1
        return (i0, i1)

    # --- Preconditions ---
    for block in (ev.get("preconditions") or []):
        w = make_slice(block.get("within_s", [-np.inf, 0.0]))
        any_of = block.get("any_of"); all_of = block.get("all_of")
        if any_of:
            ok_any = False
            for test in any_of:
                test = dict(test); test["_slice"] = w
                if _eval_simple_tests(df, t0_idx, t, [test], inputs_map):
                    ok_any = True; break
            if not ok_any:
                return False
        if all_of:
            tests = []
            for test in all_of:
                test = dict(test); test["_slice"] = w
                tests.append(test)
            if not _eval_simple_tests(df, t0_idx, t, tests, inputs_map):
                return False

    # --- Postconditions ---
    for block in (ev.get("postconditions") or []):
        w = make_slice(block.get("within_s", [0.0, np.inf]))
        any_of = block.get("any_of"); all_of = block.get("all_of")
        if any_of:
            ok_any = False
            for test in (any_of or []):
                t2 = dict(test); t2["_slice"] = w
                if _eval_simple_tests(df, t0_idx, t, [t2], inputs_map):
                    ok_any = True; break
            if not ok_any:
                return False
        if all_of:
            tests = []
            for test in (all_of or []):
                t2 = dict(test); t2["_slice"] = w
                tests.append(t2)
            if tests and (not _eval_simple_tests(df, t0_idx, t, tests, inputs_map)):
                return False

    return True

def _debounce_and_select(
    cands,
    dt,
    min_gap_s,
    prefer_key="trigger_strength",
    prefer_abs=False,
    prefer_max=True,
):
    if not cands:
        return []
    if not min_gap_s or min_gap_s <= 0 or (not np.isfinite(dt) or dt <= 0):
        return cands

    min_gap = _sec_to_samples_opt(min_gap_s, dt)
    if min_gap is None or min_gap <= 0:
        return cands

    cands = sorted(cands, key=lambda d: d["t0_index"])
    out = []
    cluster = [cands[0]]

    def score(c):
        v = c.get(prefer_key)
        if v is None:
            return -np.inf if prefer_max else np.inf
        return abs(v) if prefer_abs else v

    for c in cands[1:]:
        if (c.get("_continuous_segment") == cluster[-1].get("_continuous_segment")
                and c["t0_index"] - cluster[-1]["t0_index"] < min_gap):
            cluster.append(c)
        else:
            # choose within-cluster winner according to prefer_max
            best = max(cluster, key=score) if prefer_max else min(cluster, key=score)
            out.append(best)
            cluster = [c]

    # last cluster
    best = max(cluster, key=score) if prefer_max else min(cluster, key=score)
    out.append(best)
    return out

def _resolve_interval_from_triggers(
    df, t, trig_results, metric_cfg, primary_trigger_id, fallback_indices
):
    """
    Resolve an interval [s_i, e_i) and times (s_t, e_t) based on trigger IDs.
    If no end_trigger is provided, or triggers missing, falls back to event window.
    """
    # Trigger IDs
    start_id = metric_cfg.get("start_trigger") or primary_trigger_id or "primary"
    end_id   = metric_cfg.get("end_trigger")

    # Fallback to event window if end trigger missing
    if not end_id:
        s_i, e_i = fallback_indices
        s_t = float(t[s_i])
        e_t = float(t[e_i - 1])
        min_delay_s = float(metric_cfg.get("min_delay_s", 0.0) or 0.0)
        if min_delay_s > 0:
            s_t += min_delay_s
            s_i = time_searchsorted(t, s_t)
            s_i, e_i = _clip_bounds(len(df), s_i, e_i)
            if e_i <= s_i or e_t <= s_t:
                return None
        return s_i, e_i, s_t, e_t

    # Look up trigger results
    s_c = trig_results.get(start_id)
    e_c = trig_results.get(end_id)
    if not s_c or not e_c:
        return None

    s_t = float(s_c.get("t0_time", np.nan))
    e_t = float(e_c.get("t0_time", np.nan))
    if not (np.isfinite(s_t) and np.isfinite(e_t)):
        return None
    if e_t <= s_t:
        return None

    # Offset the interval start if requested.
    min_delay_s = float(metric_cfg.get("min_delay_s", 0.0) or 0.0)
    if min_delay_s > 0:
        s_t += min_delay_s
    if e_t <= s_t:
        return None

    # Convert to indices from times so fractional delays land on the data grid.
    s_i = time_searchsorted(t, s_t)
    e_i = time_searchsorted(t, e_t, side="right")
    n = len(df)
    s_i, e_i = _clip_bounds(n, s_i, e_i)
    if e_i <= s_i:
        return None

    # Return [start, end_exclusive) + (start_time, end_time)
    return s_i, e_i, s_t, e_t


def _metric_prefix(metric_cfg: dict, fallback: str) -> str:
    metric_id = str(metric_cfg.get("id", "")).strip()
    if metric_id:
        return f"m_{metric_id}"
    return fallback


def _metric_debug_prefix(metric_cfg: dict, fallback: str) -> str:
    metric_id = str(metric_cfg.get("id", "")).strip()
    if metric_id:
        return f"d_{metric_id}"
    return fallback


def _moving_average_1d(y: np.ndarray, win: int) -> np.ndarray:
    if win <= 1 or y.size == 0:
        return y
    win = min(int(win), int(y.size))

    w = np.ones(win, dtype=float)
    y0 = np.nan_to_num(y, nan=0.0)
    mask = np.isfinite(y).astype(float)

    summed = np.convolve(y0, w, mode="same")
    counts = np.convolve(mask, w, mode="same")
    with np.errstate(invalid="ignore", divide="ignore"):
        return summed / np.where(counts == 0, np.nan, counts)


def _compare_scalar(actual, cmp_op, expected) -> bool:
    if actual is None:
        return False
    try:
        a = float(actual)
        b = float(expected)
    except Exception:
        return False
    if not np.isfinite(a) or not np.isfinite(b):
        return False

    return {
        ">": a > b,
        ">=": a >= b,
        "<": a < b,
        "<=": a <= b,
        "==": a == b,
        "!=": a != b,
    }.get(cmp_op, False)


def _eval_metric_condition_tests(metric_values: dict, tests) -> bool:
    for test in tests or []:
        if not isinstance(test, dict):
            return False
        metric_name = test.get("metric") or test.get("name") or test.get("id")
        if not metric_name:
            return False
        cmp_op = test.get("cmp")
        if cmp_op is None:
            raise ValueError("Metric condition missing required key 'cmp'.")
        if "value" not in test:
            raise ValueError("Metric condition missing required key 'value'.")
        if not _compare_scalar(metric_values.get(str(metric_name)), str(cmp_op), test.get("value")):
            return False
    return True


def _apply_metric_conditions(metric_values: dict, ev: dict) -> bool:
    """
    Evaluate metric_conditions against already-computed metric values.

    Missing metrics and NaN values fail closed so metric filters cannot
    accidentally admit events when a metric interval could not be resolved.
    """
    blocks = ev.get("metric_conditions") or []
    if isinstance(blocks, dict):
        blocks = [blocks]
    if not blocks:
        return True

    for block in blocks:
        if not isinstance(block, dict):
            return False
        any_of = block.get("any_of")
        all_of = block.get("all_of")

        if any_of:
            ok_any = False
            for test in any_of:
                if _eval_metric_condition_tests(metric_values, [test]):
                    ok_any = True
                    break
            if not ok_any:
                return False

        if all_of:
            if not _eval_metric_condition_tests(metric_values, all_of):
                return False

        if not any_of and not all_of:
            if not _eval_metric_condition_tests(metric_values, [block]):
                return False

    return True


def _compute_metrics(
    df: pd.DataFrame,
    dt: float,
    ev: dict,
    t0_idx: int,
    start_idx: int,
    end_idx: int,
    trig_results: dict | None = None,
    primary_trigger_id: str | None = None,
    smoothed_signal_cache: dict[tuple[str, int], np.ndarray] | None = None,
    context: _DetectionContext | None = None,
):
    context = context or _DetectionContext(df)
    t = context.time_s
    seg = df.iloc[start_idx:end_idx]
    metrics = ev.get("metrics", []) or []
    out = {}

    def _arr(name):
        return seg[ev["inputs"][name]].to_numpy() if name in ev["inputs"] else None

    for m in metrics:
        mtype = m.get("type"); signal = m.get("signal")
        if signal and signal not in ev["inputs"]:
            continue
        y = _arr(signal) if signal else None

        if mtype == "integral" and y is not None:
            dx = dt if (np.isfinite(dt) and dt > 0) else 1.0
            val = np.trapezoid(np.abs(y), dx=dx) if m.get("abs", False) else np.trapezoid(y, dx=dx)
            key = _metric_prefix(
                m,
                f"m_integral_{signal}{'_abs' if m.get('abs', False) else ''}",
            )
            out[key] = float(val)

        elif mtype == "peak" and y is not None:
            kind = m.get("kind", "max")
            if kind == "max":
                idx_rel = int(np.nanargmax(y)) if len(y) else 0
                val = float(np.nanmax(y)) if len(y) else np.nan
            else:
                idx_rel = int(np.nanargmin(y)) if len(y) else 0
                val = float(np.nanmin(y)) if len(y) else np.nan
            key = _metric_prefix(m, f"m_peak_{signal}")
            out[key] = val
            if m.get("return_time", False):
                out[f"{key}_t"] = float(t[start_idx + idx_rel] - t[t0_idx])

        elif mtype == "time_above" and y is not None:
            thr = float(m.get("threshold", 0.0))
            dx = dt if (np.isfinite(dt) and dt > 0) else 1.0
            mask = y > thr
            val = float(np.sum(mask) * dx)
            key = _metric_prefix(m, f"m_time_above_{signal}_{thr:g}")
            out[key] = val

        elif mtype == "trigger_delta":
            if trig_results is None:
                continue

            start_id = str(m.get("start_trigger", "")).strip()
            end_id = str(m.get("end_trigger", "")).strip()
            quantity = str(m.get("quantity", "")).strip().lower()
            if not start_id or not end_id or quantity not in {"seconds", "samples"}:
                continue

            start_key = primary_trigger_id if start_id in {"primary", "trigger"} else start_id
            end_key = primary_trigger_id if end_id in {"primary", "trigger"} else end_id
            s_c = trig_results.get(start_key)
            e_c = trig_results.get(end_key)
            if not s_c or not e_c:
                continue

            if quantity == "seconds":
                s_v = float(s_c.get("t0_time", np.nan))
                e_v = float(e_c.get("t0_time", np.nan))
            else:
                s_v = float(s_c.get("t0_index", np.nan))
                e_v = float(e_c.get("t0_index", np.nan))

            if not (np.isfinite(s_v) and np.isfinite(e_v)):
                continue

            delta = e_v - s_v
            if m.get("abs", False):
                delta = abs(delta)

            mid = str(m.get("id", "")).strip() or f"trigger_delta_{start_id}_{end_id}_{quantity}"
            out[f"m_{mid}"] = float(delta)

            if m.get("return_debug", False):
                out[f"d_{mid}_start_time_s"] = float(s_c.get("t0_time", np.nan))
                out[f"d_{mid}_end_time_s"] = float(e_c.get("t0_time", np.nan))
                out[f"d_{mid}_start_idx"] = float(s_c.get("t0_index", np.nan))
                out[f"d_{mid}_end_idx"] = float(e_c.get("t0_index", np.nan))

        # ---------- generic interval-based metrics ----------
        elif mtype == "interval_stats":
            if trig_results is None:
                continue

            # Resolve interval: triggers -> indices & times
            fallback = (start_idx, end_idx)
            interval = _resolve_interval_from_triggers(
                df, t, trig_results, m, primary_trigger_id, fallback
            )
            if interval is None:
                continue

            s_i, e_i, s_t, e_t = interval
            metric_context = context or _DetectionContext(df)
            continuous_start, continuous_end = metric_context.bounds(t0_idx)
            if s_i < continuous_start or e_i > continuous_end:
                continue

            # Which signal?
            signal_name = signal or "vel"
            col = ev["inputs"].get(signal_name)
            if not col or col not in df.columns:
                continue

            y_full = context.float_series(col) if context is not None else df[col].to_numpy(dtype=float)

            # optional smoothing: apply to the full signal before slicing the
            # interval so short intervals are not biased by convolution edges.
            smooth_ms = m.get("smooth_ms", None)
            if smooth_ms is not None and np.isfinite(dt) and dt > 0:
                win = int(round((smooth_ms / 1000.0) / dt))
                if win > 1 and smoothed_signal_cache is not None:
                    cache_key = (str(col), win)
                    y_source = smoothed_signal_cache.get(cache_key)
                    if y_source is None:
                        y_source = metric_context.smoothed_series(col, win)
                        smoothed_signal_cache[cache_key] = y_source
                else:
                    y_source = metric_context.smoothed_series(col, win) if win > 1 else y_full
            else:
                y_source = y_full

            y_s = y_source[s_i:e_i]
            if y_s.size == 0 or not np.isfinite(y_full[s_i:e_i]).all():
                continue

            polarity = m.get("polarity", None)
            ops = m.get("ops") or []
            metric_prefix = _metric_prefix(m, f"m_int_{signal_name}")
            debug_prefix = _metric_debug_prefix(m, f"m_int_{signal_name}")

            for op in ops:
                key_base = f"{metric_prefix}_{op}"

                if op == "mean":
                    out[key_base] = float(np.nanmean(y_s))

                elif op == "max":
                    out[key_base] = float(np.nanmax(y_s))

                elif op == "min":
                    out[key_base] = float(np.nanmin(y_s))

                elif op == "range":
                    out[key_base] = float(np.nanmax(y_s) - np.nanmin(y_s))

                elif op == "peak":
                    if polarity == "neg_to_pos":
                        val = float(np.nanmax(y_s))
                    elif polarity == "pos_to_neg":
                        val = float(np.nanmin(y_s))
                    else:
                        val = float(np.nanmax(np.abs(y_s)))
                    out[key_base] = val

                elif op == "delta":
                    out[key_base] = float(y_s[-1] - y_s[0])

                elif op == "integral":
                    dx = dt if (np.isfinite(dt) and dt > 0) else 1.0
                    out[key_base] = float(np.trapezoid(y_s, dx=dx))

                elif op == "time_above":
                    thr = float(m.get("threshold", 0.0))
                    dx = dt if (np.isfinite(dt) and dt > 0) else 1.0
                    mask = y_s > thr
                    out[f"{key_base}_{thr:g}"] = float(np.sum(mask) * dx)

                # Optional: more ops here later (std, RMS, skew, etc.)

            if m.get("return_debug", False):
                out[f"{debug_prefix}_t_start"] = float(s_t)
                out[f"{debug_prefix}_t_end"]   = float(e_t)


    return out

def _pick_secondary_candidate(st_cands, base_t0_sec, search_cfg):
    """
    Given a list of secondary trigger candidates (each with t0_time),
    select exactly one according to search.{min_delay_s, max_delay_s, direction}.

    - min_delay_s / max_delay_s are relative to base_t0_sec, and may be negative.
    - direction:
        'forward'  -> earliest in time within window
        'backward' -> latest in time within window
        'auto'     -> infer behaviour from delay signs:
                       * both >= 0      -> forward
                       * both <= 0      -> backward
                       * cross zero     -> pick closest in time to base
    """
    if not st_cands:
        return None

    # If base time is missing, fall back to earliest candidate
    if base_t0_sec is None or not np.isfinite(base_t0_sec):
        return min(st_cands, key=lambda d: d["t0_time"])

    search_cfg = search_cfg or {}
    try:
        min_delay = float(search_cfg.get("min_delay_s", 0.0) or 0.0)
    except Exception:
        min_delay = 0.0

    max_delay_raw = search_cfg.get("max_delay_s", None)
    if max_delay_raw is None:
        max_delay = None
    else:
        try:
            max_delay = float(max_delay_raw)
        except Exception:
            max_delay = None

    direction = (search_cfg.get("direction") or "forward").lower()
    if direction not in ("forward", "backward", "auto"):
        direction = "forward"

    # Filter by relative delay window
    filtered = []
    for c in st_cands:
        t = float(c.get("t0_time", np.nan))
        if not np.isfinite(t):
            continue
        rel = t - base_t0_sec  # seconds relative to base trigger
        slack = 8 * np.finfo(float).eps * max(1.0, abs(t), abs(base_t0_sec))
        if rel < min_delay - slack:
            continue
        if (max_delay is not None) and (rel > max_delay + slack):
            continue
        filtered.append((c, rel))

    if not filtered:
        return None

    # Helper choices
    def _earliest(cand_rel_list):
        return min(cand_rel_list, key=lambda cr: cr[0]["t0_time"])[0]

    def _latest(cand_rel_list):
        return max(cand_rel_list, key=lambda cr: cr[0]["t0_time"])[0]

    def _closest(cand_rel_list):
        return min(cand_rel_list, key=lambda cr: abs(cr[1]))[0]

    # Explicit direction overrides any auto logic
    if direction == "forward":
        return _earliest(filtered)
    if direction == "backward":
        return _latest(filtered)

    # direction == "auto"
    if max_delay is None:
        # Open-ended: decide from the sign of min_delay
        if min_delay >= 0:
            return _earliest(filtered)
        else:
            return _latest(filtered)

    # Both window bounds finite
    if max_delay <= 0:
        # Entire window is in the past
        return _latest(filtered)
    if min_delay >= 0:
        # Entire window is in the future
        return _earliest(filtered)

    # Mixed window: spans both sides of base_t0 → pick closest in time
    return _closest(filtered)
        
def event_instances(schema: Mapping[str, Any]) -> list[dict]:
    """Expand schema contexts for dispatch on independently sampled sources."""
    return [instance for event in schema.get("events", [])
            for instance in _expand_event_instances(event, schema)]


def resolve_event_inputs(event: Mapping[str, Any], schema: dict, meta: dict) -> dict[str, str]:
    """Resolve semantic inputs before choosing a consumer's trigger timeline."""
    return _resolve_inputs_for_event(event, schema, meta=meta)


def detect_events_from_schema(
    df: Optional[pd.DataFrame] = None,
    schema: Optional[Dict[str, Any]] = None,
    *,
    meta: Optional[Dict[str, Any]] = None,
    event_ids=None,
):

    df, meta, schema = _require_inputs(df=df, meta=meta, schema=schema)
    reject_custom_triggers(schema)

    # Optional absolute datetime anchoring (contract-reserved column)
    _t0_dt_raw = meta.get("t0_datetime")
    _t0_ts = pd.to_datetime(_t0_dt_raw, errors="coerce") if _t0_dt_raw is not None else None
    if _t0_ts is not None and pd.isna(_t0_ts):
        _t0_ts = None

    context = _DetectionContext(df)
    dt = _robust_dt(df, meta, time_s=context.time_s)
    if not np.isfinite(dt) or dt <= 0:
        logger.warning(
            "Invalid dt; skipping time-based distances/edge windows; using prominence-only."
        )


    defaults = schema.get("defaults", {}) or {}
    def_window = defaults.get("window", {}) or {}
    def_pre   = def_window.get("pre_s", 2.0)
    def_post  = def_window.get("post_s", 1.0)
    def_align = def_window.get("align", "trigger")

    # NEW: debounce defaults live under defaults.debounce
    def_debounce_cfg    = (defaults.get("debounce") or {})
    def_debounce_gap_s  = def_debounce_cfg.get("gap_s", 0.25)
    def_debounce_key    = def_debounce_cfg.get("prefer_key", None)   # may be None → use per-type default
    def_debounce_abs    = def_debounce_cfg.get("prefer_abs", False)
    def_debounce_max   = def_debounce_cfg.get("prefer_max", True)

    raw_events = (schema.get("events") or [])
    expanded = []
    for ev in raw_events:
        if event_ids and ev.get("id") not in set(event_ids):
            continue  # filter early by id if requested
        expanded.extend(_expand_event_instances(ev, schema))

    events = expanded  # concrete semantic event instances

    if event_ids:
        keep = set(event_ids)
        events = [e for e in events if e.get("id") in keep]


    rows = []
    n = len(df)
    tvec = context.time_s
    smoothed_signal_cache: dict[tuple[str, int], np.ndarray] = {}

    # Contract: event_id must be unique per *instance*.
    # We'll generate event_id as "{schema_id}:{occurrence_index}" per contract recommendation.
    # Keying by schema_id + semantic context keeps occurrences stable across expanded events.
    occurrence_ctr: dict[tuple[str, str], int] = {}

    for ev in events:
        ev_id  = ev.get("id")
        if "SKIP_EVENTS" in globals():
            if ev_id in globals()["SKIP_EVENTS"]:
                logger.debug(
                    "Event %r skipped per SKIP_EVENTS.",
                    ev_id,
                )
                continue

        trig   = ev.get("trigger", {}) or {}
        ttype  = trig.get("type")
        primary_id = trig.get("id") or "primary"
        sec_trigs = ev.get("secondary_triggers", []) or []

        # ---- Debounce config: per-trigger, with global defaults ----
        trig_deb = (trig.get("debounce") or {})
        # Primary gap_s: trigger-specific > defaults
        primary_gap_s = trig_deb.get("gap_s", def_debounce_gap_s)

        # prefer_key / prefer_abs:
        #  - per-trigger override wins
        #  - else fall back to defaults.debounce.*
        primary_pref_key = trig_deb.get("prefer_key", def_debounce_key)
        primary_pref_abs = trig_deb.get("prefer_abs", def_debounce_abs)
        primary_pref_max = trig_deb.get("prefer_max", def_debounce_max)
        
        try:
            inputs_map = _resolve_inputs_for_event(ev, schema, meta=meta)
        except KeyError as exc:
            logger.warning(
                "%s(%s): skipping unavailable event input binding: %s",
                ev_id,
                _event_context_label(ev),
                exc,
            )
            continue

        event_context = _event_context_label(ev)

        # Quick sanity on trigger series
        sig = (ev.get("trigger") or {}).get("signal")
        col = inputs_map.get(sig) if sig else None
        if sig and col and col in df.columns:
            arr = df[col].to_numpy()
            if not np.isfinite(arr).any():
                logger.warn(
                    "%s(%s): trigger series %r is all non-finite",
                    ev_id,
                    event_context,
                    col,
                )
            else:
                vmin, vmax = float(np.nanmin(arr)), float(np.nanmax(arr))
                if np.allclose(vmin, vmax):
                    logger.warn(
                        "%s(%s): trigger %r is flat (min=max=%g)",
                        ev_id,
                        event_context,
                        col,
                        vmin,
                    )

        elif sig:
            logger.warn(
                "%s(%s): missing trigger series for signal=%r → inputs[%r]=%r",
                ev_id,
                event_context,
                sig,
                sig,
                col,
            )

        # ---- Validate against the resolved inputs map ----
        # Some schema events are expanded over multiple semantic contexts. If a
        # context is not present in this session, skip just that event instance.
        try:
            _validate_event_series_with_map(ev, df, inputs_map)
        except KeyError as exc:
            logger.warning(
                "%s(%s): skipping unavailable event input binding: %s",
                ev_id,
                event_context,
                exc,
            )
            continue

        # ---- Use a resolved copy of the event for all downstream calls ----
        ev_resolved = dict(ev)
        ev_resolved["inputs"] = inputs_map  # triggers & metrics use this

        # ---- Trigger detection ----
        if ttype == "local_extrema":
            cands = _trigger_local_extrema(
                df, dt, ev_resolved, base_t0_sec=None, context=context
            )
            prefer_key_default = "t0_index"
        elif ttype in ("simple_threshold_crossing", "threshold_crossing"):
            cands = _trigger_threshold_crossing(
                df, dt, ev_resolved, base_t0_sec=None, context=context
            )
            prefer_key_default = "t0_index"
        elif ttype == "zero_crossing":
            cands = _trigger_zero_crossing(
                df, dt, ev_resolved, base_t0_sec=None, context=context
            )
            prefer_key_default = "t0_index"
        elif ttype == "phased_threshold_crossing":
            cands = _trigger_phased_threshold_crossing(
                df, dt, ev_resolved, base_t0_sec=None, context=context
            )
            prefer_key_default = "t0_index"
        else:
            logger.warning(
                "Unknown trigger type %r for %r. Skipping.",
                ttype,
                ev_id,
            )
            cands, prefer_key_default = [], "t0_index"

        # Effective prefer_key / prefer_abs / prefer_max for PRIMARY debouncing
        if primary_pref_key is not None:
            effective_prefer_key = primary_pref_key
        else:
            effective_prefer_key = prefer_key_default

        if primary_pref_abs is not None:
            effective_prefer_abs = bool(primary_pref_abs)
        else:
            effective_prefer_abs = False  # default: no abs() unless requested

        if primary_pref_max is not None:
            effective_prefer_max = bool(primary_pref_max)
        else:
            effective_prefer_max = True  # default: pick max score

        logger.debug(
            "%s(%s): raw candidates=%d",
            ev_id,
            event_context,
            len(cands),
        )


        # ---- Debounce (once) for primary trigger ----
        debounce_s = primary_gap_s
        cands = _debounce_and_select(
            cands,
            dt,
            debounce_s,
            prefer_key=effective_prefer_key,
            prefer_abs=effective_prefer_abs,
            prefer_max=effective_prefer_max,
        )
        logger.debug(
            "%s(%s): after debounce=%d "
            "(gap=%ss, prefer_key=%r, prefer_abs=%s)",
            ev_id,
            event_context,
            len(cands),
            debounce_s,
            effective_prefer_key,
            effective_prefer_abs,
        )

        
        # ---- Window / conditions / metrics ----
        window = ev.get("window", {}) or {}
        pre_s  = window.get("pre_s",  def_pre)
        post_s = window.get("post_s", def_post)
        align  = window.get("align",  def_align)

        max_nan_fraction = (ev.get("quality", {}) or {}).get("max_nan_fraction", None)
        skip_if_clipped  = (ev.get("quality", {}) or {}).get("skip_if_clipped", False)

        pre_n  = _sec_to_samples_opt(pre_s, dt)  or 0
        post_n = _sec_to_samples_opt(post_s, dt) or 0
        schema_version = schema.get("version") or schema.get("schema_version") or ""
        params_hash = _hash_event_params(ev_resolved, schema_version=schema_version)

        kept = 0
        rej = {"conditions": 0, "metric_conditions": 0, "nan": 0, "clipped": 0, "saved": 0}

        for c in cands:
            t0_idx = c["t0_index"]
            start_idx = t0_idx - pre_n
            end_idx   = t0_idx + post_n + 1
            start_idx, end_idx = _clip_bounds(len(df), start_idx, end_idx)
            continuous_start, continuous_end = context.bounds(t0_idx)
            start_idx, end_idx = max(start_idx, continuous_start), min(end_idx, continuous_end)
            edge_clip = (start_idx == continuous_start or end_idx == continuous_end)

            # ---- CONDITIONS ----
            if not _apply_conditions(
                df, dt, ev_resolved, t0_idx, inputs_map, context=context
            ):
                rej["conditions"] += 1
                logger.debug("%s(%s): candidate t0_idx=%d failed conditions", ev_id, event_context, t0_idx)
                continue
            kept += 1

            if max_nan_fraction is not None:
                seg = df.iloc[start_idx:end_idx]
                nan_frac = float(seg.isna().any(axis=1).mean())
                if nan_frac > max_nan_fraction:
                    rej["nan"] += 1
                    continue

            if skip_if_clipped:
                clipped = False
                for key, colname in inputs_map.items():
                    if colname not in df.columns:
                        continue
                    arr = context.float_series(colname)
                    seg_arr = arr[start_idx:end_idx]
                    arr_min, arr_max = context.finite_bounds(colname)
                    if np.any(seg_arr == arr_min) or np.any(seg_arr == arr_max):
                        clipped = True; break
                if clipped:
                    rej["clipped"] += 1
                    continue

            # ---- PRIMARY trigger result for this candidate ----
            trig_results = {}
            trig_results[primary_id] = dict(c)  # copy so we can add to it later if needed

            # ---- SECONDARY triggers (per primary candidate) ----
            sec_outputs: dict[str, dict] = {}
            for st in sec_trigs:
                if not isinstance(st, dict):
                    continue
                st_id   = st.get("id")
                st_type = st.get("type")
                if not st_id or not st_type:
                    continue

                base_name = st.get("base_trigger", primary_id)
                base_c = trig_results.get(base_name)
                if not base_c:
                    # no base trigger for this candidate → skip this secondary
                    continue

                base_t0_sec = float(base_c.get("t0_time", np.nan))
                if not np.isfinite(base_t0_sec):
                    continue

                # Build a resolved event dict for the secondary trigger
                st_ev = dict(ev_resolved)
                st_ev["trigger"] = st

                # Run the appropriate trigger type (SECONDARIES: all windowed via base_t0_sec)
                if st_type == "local_extrema":
                    st_cands = _trigger_local_extrema(
                        df, dt, st_ev, base_t0_sec=base_t0_sec, context=context
                    )
                elif st_type in ("simple_threshold_crossing", "threshold_crossing"):
                    st_cands = _trigger_threshold_crossing(
                        df, dt, st_ev, base_t0_sec=base_t0_sec, context=context
                    )
                elif st_type == "zero_crossing":
                    st_cands = _trigger_zero_crossing(
                        df, dt, st_ev, base_t0_sec=base_t0_sec, context=context
                    )
                elif st_type == "phased_threshold_crossing":
                    st_cands = _trigger_phased_threshold_crossing(
                        df, dt, st_ev, base_t0_sec=base_t0_sec, context=context
                    )
                else:
                    logger.warning(
                        "Secondary trigger type %r not implemented for %r.",
                        st_type,
                        ev_id,
                    )
                    st_cands = []

                if not st_cands:
                    continue

                # ---- Secondary-specific debounce ----
                st_deb = (st.get("debounce") or {})
                st_gap_s    = st_deb.get("gap_s", primary_gap_s)
                st_pref_key = st_deb.get("prefer_key", effective_prefer_key)
                st_pref_abs = st_deb.get("prefer_abs", effective_prefer_abs)
                st_pref_max = st_deb.get("prefer_max", effective_prefer_max)

                if st_gap_s and st_gap_s > 0:
                    st_cands = _debounce_and_select(
                        st_cands,
                        dt,
                        st_gap_s,
                        prefer_key=st_pref_key,
                        prefer_abs=bool(st_pref_abs),
                        prefer_max=bool(st_pref_max),
                    )

                if not st_cands:
                    continue

                # --- New: use search.{min_delay_s,max_delay_s,direction} relative to base_t0_sec ---
                search_cfg = st.get("search", {}) or {}
                chosen = _pick_secondary_candidate(st_cands, base_t0_sec, search_cfg)
                if chosen is None:
                    continue

                trig_results[st_id] = chosen
                sec_outputs[st_id] = chosen
                

            # ---- Persist trigger timings into row columns (Option A) ----
            trigger_cols: dict[str, Any] = {}

            def _put_trigger(tid: str, c: dict) -> None:
                # Candidate dict contract: contains t0_time (sec) and t0_index (int)
                t = c.get("t0_time", np.nan)
                i = c.get("t0_index", -1)
                trigger_cols[f"{tid}_time_s"] = float(t) if np.isfinite(t) else np.nan
                trigger_cols[f"{tid}_idx"]    = int(i) if i is not None else -1

            # Primary trigger (write under schema trigger id)
            primary_c = trig_results.get(primary_id)
            if primary_c:
                _put_trigger(primary_id, primary_c)

            # Secondaries
            for tid, c in sec_outputs.items():
                _put_trigger(tid, c)

            # ---- METRICS ----
            m = _compute_metrics(
                df,
                dt,
                ev_resolved,
                t0_idx,
                start_idx,
                end_idx,
                trig_results=trig_results,
                primary_trigger_id=primary_id,
                smoothed_signal_cache=smoothed_signal_cache,
                context=context,
            )
            if not _apply_metric_conditions(m, ev_resolved):
                rej["metric_conditions"] += 1
                logger.debug(
                    "%s(%s): candidate t0_idx=%d failed metric_conditions",
                    ev_id,
                    event_context,
                    t0_idx,
                )
                continue

            # ---- Contract mapping ----
            schema_id = ev_id                      # schema event definition id
            event_name = ev.get("label") or schema_id
            signal = (trig.get("signal") or "")    # schema terminology
            signal_col = inputs_map.get(signal) if signal else None
            signal_col = str(signal_col) if (signal_col is not None) else None
            signals = list((ev_resolved.get("inputs") or {}).keys())

            # Convert your internal [start_idx:end_idx) slicing to inclusive end_idx for contract
            end_idx_incl = int(max(start_idx, end_idx - 1))

            # event_id: unique per detected instance: "{schema_id}:{context}:{occurrence_index}"
            key = (schema_id, str(event_context))
            occ = occurrence_ctr.get(key, 0)
            occurrence_ctr[key] = occ + 1
            event_instance_id = f"{schema_id}:{event_context}:{occ}"

            # QC / optional fields
            qc_flags = []
            if edge_clip:
                qc_flags.append("edge_clipped")

            trigger_time_s = float(tvec[int(t0_idx)])
            row = {
                # ---- Row Identity (required) ----
                "event_id": event_instance_id,
                "schema_id": schema_id,
                "schema_version": str(schema_version),
                "event_name": str(event_name),

                # ---- Signal Context (required) ----
                "signal": str(signal),
                "signal_col": signal_col,
                "signals": signals or None,


                # ---- Time & Index Anchoring (required) ----
                "start_idx": int(start_idx),
                "end_idx": int(end_idx_incl),
                "start_time_s": float(tvec[int(start_idx)]),
                "end_time_s": float(tvec[int(end_idx_incl)]),
                "trigger_idx": int(t0_idx),
                "trigger_time_s": float(trigger_time_s),
                "trigger_datetime": (_t0_ts + pd.to_timedelta(trigger_time_s, unit="s")) if _t0_ts is not None else None,

                # ---- Provenance & QC (required) ----
                "detector_version": "schema/v1-continuous",
                "params_hash": params_hash,

                # ---- Optional / future-proof ----
                "qc_flags": qc_flags or None,
                "score": c.get("trigger_strength", None),
                "meta": {
                    "event_context": event_context,
                    "input_expansion": dict(ev.get("_expansion") or {}) or None,
                    "trigger_type": ttype,
                    "window": {"pre_s": float(pre_s), "post_s": float(post_s), "align": str(align)},
                    "edge_clip": bool(edge_clip),
                    "trigger_strength": c.get("trigger_strength"),
                    "trigger_value": c.get("trigger_value"),
                },
                
                # ---- NEW: Trigger-id columns (primary + secondaries) ----
                **trigger_cols,
            }

            # Optional: include segmentation if present
            if "segment_id" in df.columns:
                row["segment_id"] = df.iloc[int(t0_idx)]["segment_id"]

            # Optional: tags from schema (if you support them)
            if "tags" in ev and ev.get("tags") is not None:
                row["tags"] = ev.get("tags")

            # Optional: units (if you have a mapping; placeholder hook)
            # row["units"] = ...

            # Snapshot a few values at t0 using resolved inputs
            for k in ("disp","vel","acc","disp_norm"):
                colk = inputs_map.get(k)
                if colk in df.columns:
                    row[f"{k}_at_trigger"] = float(context.float_series(colk)[t0_idx])

            # Save secondary trigger times (if any)
            if sec_outputs:
                row["meta"]["secondary_triggers"] = {
                    st_id: {"trigger_idx": int(sc["t0_index"]), "trigger_time_s": float(sc["t0_time"])}
                    for st_id, sc in sec_outputs.items()
                }

            row.update(m)
            rows.append(row)
            rej["saved"] += 1
            logger.debug("%s(%s): candidates=%d kept_after_conditions=%d rows_total=%d",
             ev_id, event_context, len(cands), kept, len(rows))
        logger.debug("%s(%s): after loop: cands=%d kept=%d saved=%d rejected=%r", ev_id, event_context, len(cands), kept, rej["saved"], rej)

    EVENTS_DF = pd.DataFrame(rows)
    # Inject session_id
    session_id = None
    if isinstance(meta, dict):
        session_id = meta.get("session_id")

    if not session_id:
        raise ValueError("detect_events_from_schema: meta must include session_id (required for events_df contract)")

    # Ensure column exists and is filled
    if "session_id" not in EVENTS_DF.columns:
        EVENTS_DF.insert(0, "session_id", session_id)
    else:
        # Fill missing / validate consistency
        if EVENTS_DF["session_id"].isna().any():
            EVENTS_DF["session_id"] = EVENTS_DF["session_id"].fillna(session_id)
        # If it exists, enforce all values match the passed-in session_id
        bad = EVENTS_DF["session_id"].astype(str) != str(session_id)
        if bad.any():
            raise ValueError("detect_events_from_schema: events_df.session_id does not match meta.session_id for some rows")


    if not EVENTS_DF.empty:
        EVENTS_DF = EVENTS_DF.sort_values(["schema_id","trigger_idx"]).reset_index(drop=True)


    globals()["EVENTS_DF"] = EVENTS_DF
    logger.info(
        "Built EVENTS_DF with %d rows from %d schema event(s) → %d semantic event instance(s)",
        len(EVENTS_DF),
        len(raw_events),
        len(events),
    )
    if not EVENTS_DF.empty:
        logger.debug(
            "EVENTS_DF preview:\n%s",
            EVENTS_DF[
                ["event_id", "schema_id", "trigger_time_s", "start_idx", "end_idx"]
            ]
            .head(5)
            .to_string(index=False),
        )
    validate_events_df(EVENTS_DF, df=df)
    return EVENTS_DF

