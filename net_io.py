from __future__ import annotations

import json
import struct
from pathlib import Path
from typing import Any

import numpy as np
import torch

from .architecture import *
from .model import FourPCNNUE

_HEADER_FORMAT = "<8sIQQ" + "I" * 16 + "QQ"
assert struct.calcsize(_HEADER_FORMAT) == FILE_HEADER_SIZE


def _as_le_bytes(array: np.ndarray, dtype: str) -> bytes:
    return np.asarray(array, dtype=np.dtype(dtype)).tobytes(order="C")


def read_net(path: str | Path) -> tuple[dict[str, Any], dict[str, np.ndarray]]:
    path = Path(path)
    data = path.read_bytes()
    if len(data) < FILE_HEADER_SIZE:
        raise ValueError("NNUE file is smaller than its header")
    unpacked = struct.unpack_from(_HEADER_FORMAT, data, 0)
    (
        magic,
        header_size,
        architecture_hash,
        feature_hash,
        input_dimensions,
        accumulator_dimensions,
        transformed_dimensions,
        l1_dimensions,
        l2_input_dimensions,
        l2_dimensions,
        feature_scale,
        activation_scale,
        dense_scale,
        output_scale,
        pawn_value_eg,
        psqt_bucket_count,
        layer_stack_count,
        material_bucket_divisor,
        psqt_weight_scale,
        description_size,
        payload_size,
        expected_checksum,
    ) = unpacked

    checks = {
        "magic": (magic, FILE_MAGIC),
        "header size": (header_size, FILE_HEADER_SIZE),
        "architecture hash": (architecture_hash, ARCHITECTURE_HASH),
        "feature hash": (feature_hash, FEATURE_SCHEMA_HASH),
        "input dimensions": (input_dimensions, INPUT_DIMENSIONS),
        "accumulator dimensions": (accumulator_dimensions, ACCUMULATOR_DIMENSIONS),
        "transformed dimensions": (transformed_dimensions, TRANSFORMED_DIMENSIONS),
        "l1 dimensions": (l1_dimensions, L1_DIMENSIONS),
        "l2 input dimensions": (l2_input_dimensions, L2_INPUT_DIMENSIONS),
        "l2 dimensions": (l2_dimensions, L2_DIMENSIONS),
        "feature scale": (feature_scale, FEATURE_TRANSFORMER_SCALE),
        "activation scale": (activation_scale, ACTIVATION_SCALE),
        "dense scale": (dense_scale, DENSE_WEIGHT_SCALE),
        "output scale": (output_scale, OUTPUT_SCALE),
        "pawn value": (pawn_value_eg, LABEL_PAWN_VALUE_EG),
        "psqt buckets": (psqt_bucket_count, PSQT_BUCKET_COUNT),
        "layer stacks": (layer_stack_count, LAYER_STACK_COUNT),
        "material divisor": (material_bucket_divisor, MATERIAL_BUCKET_DIVISOR),
        "psqt scale": (psqt_weight_scale, PSQT_WEIGHT_SCALE),
        "payload size": (payload_size, NETWORK_PAYLOAD_SIZE),
    }
    for name, (actual, expected) in checks.items():
        if actual != expected:
            raise ValueError(f"{name} mismatch: got {actual!r}, expected {expected!r}")
    if description_size > MAX_DESCRIPTION_SIZE:
        raise ValueError("NNUE description is too large")
    expected_size = FILE_HEADER_SIZE + description_size + payload_size
    if len(data) != expected_size:
        raise ValueError(f"NNUE file size mismatch: got {len(data)}, expected {expected_size}")

    description_bytes = data[FILE_HEADER_SIZE : FILE_HEADER_SIZE + description_size]
    description = description_bytes.decode("utf-8")
    payload = data[FILE_HEADER_SIZE + description_size :]
    checksum = fnv1a_64(payload)
    if checksum != expected_checksum:
        raise ValueError(f"payload checksum mismatch: got {checksum:016x}, expected {expected_checksum:016x}")

    offset = 0
    def take(dtype: str, count: int) -> np.ndarray:
        nonlocal offset
        dt = np.dtype(dtype)
        nbytes = dt.itemsize * count
        if offset + nbytes > len(payload):
            raise ValueError("truncated tensor payload")
        out = np.frombuffer(payload, dtype=dt, count=count, offset=offset).copy()
        offset += nbytes
        return out

    tensors: dict[str, np.ndarray] = {}
    tensors["feature_bias"] = take("<i2", ACCUMULATOR_DIMENSIONS)
    tensors["feature_weight"] = take("<i2", INPUT_DIMENSIONS * ACCUMULATOR_DIMENSIONS).reshape(
        INPUT_DIMENSIONS, ACCUMULATOR_DIMENSIONS
    )
    tensors["psqt_weight"] = take("<i4", INPUT_DIMENSIONS * PSQT_BUCKET_COUNT).reshape(
        INPUT_DIMENSIONS, PSQT_BUCKET_COUNT
    )

    l1_b, l1_w, l2_b, l2_w, out_b, out_w = [], [], [], [], [], []
    for _ in range(LAYER_STACK_COUNT):
        l1_b.append(take("<i4", L1_DIMENSIONS))
        l1_w.append(take("i1", L1_DIMENSIONS * TRANSFORMED_DIMENSIONS).reshape(L1_DIMENSIONS, TRANSFORMED_DIMENSIONS))
        l2_b.append(take("<i4", L2_DIMENSIONS))
        l2_w.append(take("i1", L2_DIMENSIONS * L2_INPUT_DIMENSIONS).reshape(L2_DIMENSIONS, L2_INPUT_DIMENSIONS))
        out_b.append(take("<i4", 1)[0])
        out_w.append(take("i1", L2_DIMENSIONS))
    if offset != len(payload):
        raise ValueError(f"unconsumed NNUE payload bytes: {len(payload) - offset}")
    tensors["l1_bias"] = np.stack(l1_b)
    tensors["l1_weight"] = np.stack(l1_w)
    tensors["l2_bias"] = np.stack(l2_b)
    tensors["l2_weight"] = np.stack(l2_w)
    tensors["output_bias"] = np.asarray(out_b, dtype=np.int32)
    tensors["output_weight"] = np.stack(out_w)

    metadata: dict[str, Any] = {
        "source": str(path),
        "description": description,
        "payload_checksum": checksum,
    }
    try:
        metadata["description_json"] = json.loads(description)
    except json.JSONDecodeError:
        metadata["description_json"] = None
    return metadata, tensors


@torch.no_grad()
def load_net_into_model(model: FourPCNNUE, path: str | Path) -> dict[str, Any]:
    metadata, q = read_net(path)
    device = model.feature_bias.device
    dtype = model.feature_bias.dtype

    def copy(name: str, values: np.ndarray, scale: float) -> None:
        target = getattr(model, name)
        source = torch.from_numpy(values.astype(np.float32) / scale).to(device=device, dtype=dtype)
        if target.shape != source.shape:
            raise ValueError(f"shape mismatch for {name}: {source.shape} vs {target.shape}")
        target.copy_(source)

    copy("feature_bias", q["feature_bias"], FEATURE_TRANSFORMER_SCALE)
    copy("feature_weight", q["feature_weight"], FEATURE_TRANSFORMER_SCALE)
    copy("psqt_weight", q["psqt_weight"], PSQT_WEIGHT_SCALE)
    copy("l1_bias", q["l1_bias"], DENSE_BIAS_SCALE)
    copy("l1_weight", q["l1_weight"], DENSE_WEIGHT_SCALE)
    copy("l2_bias", q["l2_bias"], DENSE_BIAS_SCALE)
    copy("l2_weight", q["l2_weight"], DENSE_WEIGHT_SCALE)
    copy("output_bias", q["output_bias"], DENSE_BIAS_SCALE)
    copy("output_weight", q["output_weight"], DENSE_WEIGHT_SCALE)
    return metadata


def _quantize(tensor: torch.Tensor, scale: float, qmin: int, qmax: int, dtype: np.dtype) -> np.ndarray:
    values = torch.round(tensor.detach().float().cpu() * scale).clamp(qmin, qmax)
    return values.numpy().astype(dtype, copy=False)


def quantized_tensors(model: FourPCNNUE) -> dict[str, np.ndarray]:
    return {
        "feature_bias": _quantize(model.feature_bias, FEATURE_TRANSFORMER_SCALE, -32768, 32767, np.dtype("<i2")),
        "feature_weight": _quantize(model.feature_weight, FEATURE_TRANSFORMER_SCALE, -32768, 32767, np.dtype("<i2")),
        "psqt_weight": _quantize(model.psqt_weight, PSQT_WEIGHT_SCALE, -(2**31), 2**31 - 1, np.dtype("<i4")),
        "l1_bias": _quantize(model.l1_bias, DENSE_BIAS_SCALE, -(2**31), 2**31 - 1, np.dtype("<i4")),
        "l1_weight": _quantize(model.l1_weight, DENSE_WEIGHT_SCALE, -128, 127, np.dtype("i1")),
        "l2_bias": _quantize(model.l2_bias, DENSE_BIAS_SCALE, -(2**31), 2**31 - 1, np.dtype("<i4")),
        "l2_weight": _quantize(model.l2_weight, DENSE_WEIGHT_SCALE, -128, 127, np.dtype("i1")),
        "output_bias": _quantize(model.output_bias, DENSE_BIAS_SCALE, -(2**31), 2**31 - 1, np.dtype("<i4")),
        "output_weight": _quantize(model.output_weight, DENSE_WEIGHT_SCALE, -128, 127, np.dtype("i1")),
    }


def build_payload(model: FourPCNNUE) -> tuple[bytes, dict[str, np.ndarray]]:
    q = quantized_tensors(model)
    chunks = [
        _as_le_bytes(q["feature_bias"], "<i2"),
        _as_le_bytes(q["feature_weight"], "<i2"),
        _as_le_bytes(q["psqt_weight"], "<i4"),
    ]
    for stack in range(LAYER_STACK_COUNT):
        chunks.extend(
            [
                _as_le_bytes(q["l1_bias"][stack], "<i4"),
                _as_le_bytes(q["l1_weight"][stack], "i1"),
                _as_le_bytes(q["l2_bias"][stack], "<i4"),
                _as_le_bytes(q["l2_weight"][stack], "i1"),
                _as_le_bytes(np.asarray([q["output_bias"][stack]]), "<i4"),
                _as_le_bytes(q["output_weight"][stack], "i1"),
            ]
        )
    payload = b"".join(chunks)
    if len(payload) != NETWORK_PAYLOAD_SIZE:
        raise AssertionError(f"payload has {len(payload)} bytes, expected {NETWORK_PAYLOAD_SIZE}")
    return payload, q


def export_net(model: FourPCNNUE, path: str | Path, description: dict[str, Any] | str) -> dict[str, Any]:
    path = Path(path)
    if isinstance(description, dict):
        description_text = json.dumps(description, sort_keys=True, separators=(",", ":"))
    else:
        description_text = str(description)
    description_bytes = description_text.encode("utf-8")
    if not description_bytes or b"\0" in description_bytes:
        raise ValueError("NNUE description must be non-empty UTF-8 without NUL bytes")
    if len(description_bytes) > MAX_DESCRIPTION_SIZE:
        raise ValueError("NNUE description exceeds MaxDescriptionSize")

    payload, q = build_payload(model)
    checksum = fnv1a_64(payload)
    header = struct.pack(
        _HEADER_FORMAT,
        FILE_MAGIC,
        FILE_HEADER_SIZE,
        ARCHITECTURE_HASH,
        FEATURE_SCHEMA_HASH,
        INPUT_DIMENSIONS,
        ACCUMULATOR_DIMENSIONS,
        TRANSFORMED_DIMENSIONS,
        L1_DIMENSIONS,
        L2_INPUT_DIMENSIONS,
        L2_DIMENSIONS,
        FEATURE_TRANSFORMER_SCALE,
        ACTIVATION_SCALE,
        DENSE_WEIGHT_SCALE,
        OUTPUT_SCALE,
        LABEL_PAWN_VALUE_EG,
        PSQT_BUCKET_COUNT,
        LAYER_STACK_COUNT,
        MATERIAL_BUCKET_DIVISOR,
        PSQT_WEIGHT_SCALE,
        len(description_bytes),
        NETWORK_PAYLOAD_SIZE,
        checksum,
    )
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(header + description_bytes + payload)
    return {"path": str(path), "payload_checksum": checksum, "size": path.stat().st_size, "quantized": q}
