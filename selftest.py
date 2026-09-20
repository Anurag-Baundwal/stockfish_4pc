from __future__ import annotations

import argparse
import tempfile
from pathlib import Path

import torch

from .features import self_test as feature_self_test
from .model import FourPCNNUE
from .net_io import export_net, load_net_into_model, read_net


def main() -> None:
    p = argparse.ArgumentParser(description="Run trainer compatibility checks")
    p.add_argument("--net", default="nnue/nn-ca67400731c5f559.nnue")
    args = p.parse_args()

    feature_self_test()
    print("feature mapping: OK")

    model = FourPCNNUE()
    original_meta, original_q = read_net(args.net)
    load_net_into_model(model, args.net)
    with tempfile.TemporaryDirectory() as tempdir:
        out = Path(tempdir) / "roundtrip.nnue"
        result = export_net(model, out, "roundtrip-test")
        _, roundtrip_q = read_net(out)
        for name in original_q:
            if not (original_q[name] == roundtrip_q[name]).all():
                diff = abs(original_q[name].astype("int64") - roundtrip_q[name].astype("int64")).max()
                raise AssertionError(f"round-trip mismatch in {name}, max diff {diff}")
        if result["payload_checksum"] != original_meta["payload_checksum"]:
            raise AssertionError(
                f"payload checksum changed: {result['payload_checksum']:016x} != {original_meta['payload_checksum']:016x}"
            )
    print(f"net tensor round-trip: OK ({original_meta['payload_checksum']:016x})")


if __name__ == "__main__":
    main()
