"""Installation interpretation for retained CAN samples; no clock reconstruction."""
from copy import deepcopy
import math
import struct

import numpy as np


def _binding(descriptor, source, declaration):
    mounting = descriptor.get("mounting", {})
    fields = [f"8:{source['node_address']}:1", "imu", descriptor["sensor_id"],
              mounting.get("domain", "frame"), mounting.get("end", "none"),
              declaration["plane"], str(declaration["normal_sign"])]
    result = 14695981039346656037
    for field in fields:
        for byte in (str(field) + "\0").encode("utf-8"):
            result = ((result ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return result


def apply_installation(frame, descriptor, scaling, *, allow_legacy=False):
    """Add body-local SI vectors when evidence permits; return auditable status."""
    source = descriptor.get("acquisition", {})
    result = {"state": "unavailable", "reason": "orientation_unset",
              "mount_transform": deepcopy(source.get("mount_transform")),
              "capture_evidence": deepcopy(source.get("orientation_calibration"))}
    if source.get("orientation_status") != "accepted":
        return result
    transform = source.get("mount_transform")
    try:
        if (not isinstance(transform, dict)
                or transform.get("from") != "sensor_native"
                or transform.get("to") != "body_local"
                or transform.get("representation") != "rotation_matrix"):
            raise ValueError("invalid transform frames")
        matrix = np.asarray(transform.get("matrix"), dtype=float)
        if (matrix.shape != (3, 3) or not np.isfinite(matrix).all()
                or not np.allclose(matrix @ matrix.T, np.eye(3), atol=2e-3)
                or not np.isclose(np.linalg.det(matrix), 1.0, atol=4e-3)):
            raise ValueError("invalid rotation matrix")
    except (TypeError, ValueError):
        result["reason"] = "invalid_mount_transform"
        return result
    if scaling is None:
        result["reason"] = "native_scaling_unverified"
        return result
    evidence = source.get("orientation_calibration")
    if evidence is None:
        result.update(state="legacy_unverified", reason="capture_evidence_missing")
        if not allow_legacy:
            return result
        result["reason"] = "explicit_legacy_opt_in"
    else:
        try:
            declaration = source["orientation_declaration"]
            effective = bytes.fromhex(source["effective_descriptor_hex"])
            if (evidence["version"] != 1 or evidence["method"] != "stationary_plane_v1"
                    or int(evidence["provider_uid"]) != int(source["provider_uid"])
                    or int(source["provider_uid"]) <= 0
                    or evidence["endpoint"] != "imu" or evidence["axis_convention"] != 1
                    or not source["known_mask"] & 2 or source.get("historical_mask", 0) & 2
                    or struct.unpack_from("<HH", effective, 44) != (1, 1)
                    or declaration["plane"] not in ("xy", "yz", "xz")
                    or declaration["normal_sign"] not in (-1, 1)
                    or int(evidence["binding"]) != _binding(descriptor, source, declaration)
                    or evidence["sample_count"] < 800):
                raise ValueError("installation binding or capture evidence mismatch")
            metrics = [float(evidence[key]) for key in (
                "accel_magnitude_mean_g", "accel_magnitude_std_g", "gyro_std_maximum_dps",
                "maximum_gyro_magnitude_dps", "roll_deviation_deg")]
            if (not all(math.isfinite(x) for x in metrics) or abs(metrics[0]-1) > .15
                    or not 0 <= metrics[1] <= .03 or not 0 <= metrics[2] <= .5
                    or not 0 <= metrics[3] <= 5 or not 0 <= metrics[4] <= 2):
                raise ValueError("capture quality outside stationary limits")
        except (KeyError, TypeError, ValueError, OverflowError, struct.error):
            result["reason"] = "capture_evidence_or_binding_invalid"
            return result
        result.update(state="accepted", reason="verified_capture")
    for prefix, source_prefix, source_unit, unit, scale in (
            ("accel", "a", "g", "m_s2", 9.80665),
            ("gyro", "g", "dps", "rad_s", math.pi / 180)):
        columns = [f"{source_prefix}{axis}_{source_unit}" for axis in "xyz"]
        body = frame[columns].to_numpy(dtype=float) @ matrix.T * scale
        for index, axis in enumerate("xyz"):
            frame[f"body_{prefix}_{axis}_{unit}"] = body[:, index]
    result["applied"] = True
    return result
