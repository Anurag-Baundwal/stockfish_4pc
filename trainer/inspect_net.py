from __future__ import annotations

import argparse
import json

import numpy as np

from .net_io import read_net


def main() -> None:
    p = argparse.ArgumentParser(description="Inspect a native 4PC .nnue file")
    p.add_argument("net")
    args = p.parse_args()
    meta, q = read_net(args.net)
    print(f"source: {meta['source']}")
    print(f"payload checksum: {meta['payload_checksum']:016x}")
    if meta.get("description_json") is not None:
        print(json.dumps(meta["description_json"], indent=2, sort_keys=True))
    else:
        print(meta["description"])
    for name, value in q.items():
        a = np.asarray(value)
        print(f"{name:16s} shape={str(a.shape):18s} dtype={str(a.dtype):6s} min={a.min():8g} max={a.max():8g} mean={a.mean():10.4g}")


if __name__ == "__main__":
    main()
