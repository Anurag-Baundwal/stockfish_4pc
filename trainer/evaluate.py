from __future__ import annotations

import argparse
import torch

from .dataset import PositionStream
from .model import FourPCNNUE
from .net_io import load_net_into_model
from .train import make_loader, validate


def main():
    p = argparse.ArgumentParser(description="Evaluate a 4PC NNUE on a validation dataset.")

    p.add_argument("--net", required=True)
    p.add_argument("--val", nargs="+", required=True)

    p.add_argument("--batch-size", type=int, default=2048)
    p.add_argument("--workers", type=int, default=4)
    p.add_argument(
        "--device",
        default="cuda" if torch.cuda.is_available() else "cpu",
    )

    # Must match trainer.train defaults for an apples-to-apples comparison
    p.add_argument("--temperature-cp", type=float, default=142.67800673623614)
    p.add_argument("--result-weight", type=float, default=0.25)
    p.add_argument("--loss-power", type=float, default=2.5)

    p.add_argument(
        "--score-unit",
        choices=("engine", "cp", "pawn"),
        default="engine",
    )
    p.add_argument(
        "--score-perspective",
        choices=("stm", "red-team"),
        default="stm",
    )
    p.add_argument(
        "--result-perspective",
        choices=("stm", "absolute"),
        default="stm",
    )

    p.add_argument("--max-val-records", type=int, default=None)
    p.add_argument("--max-val-batches", type=int, default=500)
    p.add_argument("--skip-bad-records", action="store_true")

    args = p.parse_args()

    device = torch.device(args.device)

    print(f"device={device} torch={torch.__version__}")

    model = FourPCNNUE().to(device)

    meta = load_net_into_model(model, args.net)

    print(
        f"loaded {args.net} "
        f"payload={meta['payload_checksum']:016x}"
    )

    val_set = PositionStream(
        args.val,
        score_unit=args.score_unit,
        score_perspective=args.score_perspective,
        result_perspective=args.result_perspective,
        shuffle_buffer=0,
        seed=1,
        max_records=args.max_val_records,
        skip_bad_records=args.skip_bad_records,
    )

    loader = make_loader(
        val_set,
        args,
        training=False,
    )

    metrics = validate(
        model,
        loader,
        args,
        device,
    )

    print("\nValidation results")
    print("------------------")

    for key, value in metrics.items():
        if isinstance(value, float):
            print(f"{key:32s} = {value:.7f}")
        else:
            print(f"{key:32s} = {value}")


if __name__ == "__main__":
    main()
