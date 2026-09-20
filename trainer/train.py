from __future__ import annotations

import argparse
import json
import math
import os
import random
import time
from dataclasses import asdict
from pathlib import Path
from typing import Iterable

import numpy as np
import torch
from torch.utils.data import DataLoader

from .architecture import (
    ACCUMULATOR_DIMENSIONS,
    ACTIVATION_SCALE,
    ARCHITECTURE_HASH,
    DENSE_WEIGHT_SCALE,
    FEATURE_SCHEMA_HASH,
    INPUT_DIMENSIONS,
    L1_DIMENSIONS,
    L2_DIMENSIONS,
    L2_INPUT_DIMENSIONS,
    LABEL_PAWN_VALUE_EG,
    LAYER_STACK_COUNT,
    MATERIAL_BUCKET_DIVISOR,
    NNUE_TO_VALUE_SCALE,
    OUTPUT_SCALE,
    POSITIONAL_VALUE_SCALE,
    PSQT_BUCKET_COUNT,
    PSQT_WEIGHT_SCALE,
    TRANSFORMED_DIMENSIONS,
)
from .dataset import PositionStream, collate_samples
from .model import FourPCNNUE
from .net_io import export_net, load_net_into_model


def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser(description="Train the native 4-player team NNUE used by this engine.")
    p.add_argument("--train", nargs="+", required=True, help="JSONL/CSV/TSV training files (optionally .gz)")
    p.add_argument("--val", nargs="*", default=[], help="optional validation files")
    p.add_argument("--output", default="nnue/nn-trained.nnue", help="final .nnue path")
    p.add_argument("--checkpoint-dir", default="trainer/checkpoints")
    p.add_argument("--resume", default="", help="resume a .pt training checkpoint")
    p.add_argument("--start-net", default="", help="initialize from an existing engine .nnue")

    p.add_argument("--epochs", type=int, default=20)
    p.add_argument("--batch-size", type=int, default=8192)
    p.add_argument("--lr", type=float, default=1e-3)
    p.add_argument("--min-lr", type=float, default=5e-5)
    p.add_argument("--weight-decay", type=float, default=1e-6)
    p.add_argument("--warmup-epochs", type=int, default=2)
    p.add_argument("--grad-clip", type=float, default=5.0)
    p.add_argument("--workers", type=int, default=4)
    p.add_argument("--shuffle-buffer", type=int, default=32768)
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--device", default="cuda" if torch.cuda.is_available() else "cpu")
    p.add_argument("--amp", action=argparse.BooleanOptionalAction, default=True)
    p.add_argument("--qat-epochs", type=int, default=3, help="use fake-quantized forward for the final N epochs")

    p.add_argument("--temperature-cp", type=float, default=142.67800673623614)
    p.add_argument("--result-weight", type=float, default=0.25)
    p.add_argument("--loss-power", type=float, default=2.5)
    p.add_argument("--score-unit", choices=("engine", "cp", "pawn"), default="engine")
    p.add_argument("--score-perspective", choices=("stm", "red-team"), default="stm")
    p.add_argument("--result-perspective", choices=("stm", "absolute"), default="stm")

    p.add_argument("--max-train-records", type=int, default=None)
    p.add_argument("--max-val-records", type=int, default=None)
    p.add_argument("--max-val-batches", type=int, default=500)
    p.add_argument("--skip-bad-records", action="store_true")
    p.add_argument("--progress-seconds", type=float, default=15.0)
    return p.parse_args()


def seed_everything(seed: int) -> None:
    random.seed(seed)
    np.random.seed(seed)
    torch.manual_seed(seed)
    if torch.cuda.is_available():
        torch.cuda.manual_seed_all(seed)


def probability_from_value(value: torch.Tensor, temperature_cp: float) -> torch.Tensor:
    cp = value * (100.0 / LABEL_PAWN_VALUE_EG)
    return torch.sigmoid(cp / temperature_cp)


def batch_loss(pred: torch.Tensor, batch: dict[str, torch.Tensor], args: argparse.Namespace) -> tuple[torch.Tensor, dict[str, float]]:
    eval_target = probability_from_value(batch["score"], args.temperature_cp)
    result_weight = torch.where(
        batch["has_result"],
        torch.full_like(eval_target, args.result_weight),
        torch.zeros_like(eval_target),
    )
    target = eval_target * (1.0 - result_weight) + batch["result"] * result_weight
    predicted = probability_from_value(pred, args.temperature_cp)
    error = torch.abs(predicted - target)
    per_sample = error.pow(args.loss_power) * batch["weight"]
    loss = per_sample.sum() / batch["weight"].sum().clamp_min(1e-12)
    with torch.no_grad():
        mae_value = torch.abs(pred - batch["score"]).mean()
        brier = torch.square(predicted - target).mean()
    return loss, {"mae_value": float(mae_value), "brier": float(brier)}


def move_batch(batch: dict[str, torch.Tensor], device: torch.device) -> dict[str, torch.Tensor]:
    return {k: v.to(device, non_blocking=True) for k, v in batch.items()}


def make_loader(dataset: PositionStream, args: argparse.Namespace, training: bool) -> DataLoader:
    return DataLoader(
        dataset,
        batch_size=args.batch_size,
        num_workers=args.workers,
        collate_fn=collate_samples,
        pin_memory=(args.device.startswith("cuda")),
        # IterableDataset.set_epoch() must be observed by newly spawned workers.
        persistent_workers=False,
        drop_last=training,
    )


def lr_for_epoch(epoch: int, args: argparse.Namespace) -> float:
    if args.warmup_epochs > 0 and epoch < args.warmup_epochs:
        return args.lr * (epoch + 1) / args.warmup_epochs
    denom = max(1, args.epochs - args.warmup_epochs - 1)
    progress = min(1.0, max(0.0, (epoch - args.warmup_epochs) / denom))
    cosine = 0.5 * (1.0 + math.cos(math.pi * progress))
    return args.min_lr + (args.lr - args.min_lr) * cosine


def save_checkpoint(
    path: Path,
    model: FourPCNNUE,
    optimizer: torch.optim.Optimizer,
    epoch: int,
    args: argparse.Namespace,
    best_val: float,
) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    torch.save(
        {
            "format": "4pc-nnue-trainer-v2",
            "epoch": epoch,
            "model": model.state_dict(),
            "optimizer": optimizer.state_dict(),
            "best_val": best_val,
            "args": vars(args),
        },
        path,
    )


def validate(model: FourPCNNUE, loader: DataLoader, args: argparse.Namespace, device: torch.device) -> dict[str, float]:
    model.eval()
    totals = {"loss": 0.0, "brier": 0.0, "mae_value": 0.0, "mae_cp": 0.0, "quantization_drift_value_mae": 0.0}
    records = 0
    batches = 0
    with torch.inference_mode():
        for batch in loader:
            batch = move_batch(batch, device)
            float_pred = model(batch["features"], batch["offsets"], batch["side"], batch["bucket"], qat=False)
            qat_pred = model(batch["features"], batch["offsets"], batch["side"], batch["bucket"], qat=True)
            loss, metrics = batch_loss(qat_pred, batch, args)
            n = int(batch["side"].numel())
            totals["loss"] += float(loss) * n
            totals["brier"] += metrics["brier"] * n
            totals["mae_value"] += metrics["mae_value"] * n
            totals["mae_cp"] += metrics["mae_value"] * (100.0 / LABEL_PAWN_VALUE_EG) * n
            totals["quantization_drift_value_mae"] += float(torch.abs(qat_pred - float_pred).mean()) * n
            records += n
            batches += 1
            if args.max_val_batches and batches >= args.max_val_batches:
                break
    if records == 0:
        return {**totals, "records": 0}
    for key in totals:
        totals[key] /= records
    totals["records"] = records
    return totals


def description_for_export(args: argparse.Namespace, epoch: int, validation: dict[str, float] | None) -> dict:
    return {
        "format": "nnue",
        "trainer": "4pc-nnue-trainer-v2",
        "epoch": epoch,
        "seed": args.seed,
        "architecture_hash": f"{ARCHITECTURE_HASH:016x}",
        "feature_schema_hash": f"{FEATURE_SCHEMA_HASH:016x}",
        "temperature_cp": args.temperature_cp,
        "model": {
            "psq_feature_count": INPUT_DIMENSIONS,
            "accumulator_width": ACCUMULATOR_DIMENSIONS,
            "transformed_width": TRANSFORMED_DIMENSIONS,
            "l1_width": L1_DIMENSIONS,
            "l2_input_width": L2_INPUT_DIMENSIONS,
            "l2_width": L2_DIMENSIONS,
            "psqt_bucket_count": PSQT_BUCKET_COUNT,
            "layer_stack_count": LAYER_STACK_COUNT,
            "material_bucket_divisor": MATERIAL_BUCKET_DIVISOR,
            "ft_scale": 127,
            "activation_scale": ACTIVATION_SCALE,
            "weight_scale": DENSE_WEIGHT_SCALE,
            "output_scale": OUTPUT_SCALE,
            "psqt_weight_scale": PSQT_WEIGHT_SCALE,
            "bypass_value_scale": NNUE_TO_VALUE_SCALE,
            "positional_value_scale": POSITIONAL_VALUE_SCALE,
        },
        "training_config": {
            "batch_size": args.batch_size,
            "epochs": args.epochs,
            "learning_rate": args.lr,
            "min_lr": args.min_lr,
            "warmup_epochs": args.warmup_epochs,
            "weight_decay": args.weight_decay,
            "result_weight": args.result_weight,
            "loss_power": args.loss_power,
            "qat_epochs": args.qat_epochs,
            "score_unit": args.score_unit,
            "score_perspective": args.score_perspective,
            "result_perspective": args.result_perspective,
        },
        "validation": validation,
    }


def main() -> None:
    args = parse_args()
    if not 0.0 <= args.result_weight <= 1.0:
        raise SystemExit("--result-weight must be in [0, 1]")
    if args.loss_power <= 0:
        raise SystemExit("--loss-power must be positive")
    seed_everything(args.seed)
    device = torch.device(args.device)
    if device.type == "cuda" and not torch.cuda.is_available():
        raise SystemExit("CUDA was requested but torch.cuda.is_available() is false")

    print(f"device={device} torch={torch.__version__}")
    model = FourPCNNUE().to(device)
    if args.start_net:
        meta = load_net_into_model(model, args.start_net)
        print(f"initialized from {args.start_net} payload={meta['payload_checksum']:016x}")

    optimizer = torch.optim.AdamW(model.parameters(), lr=args.lr, weight_decay=args.weight_decay)
    start_epoch = 0
    best_val = math.inf
    if args.resume:
        checkpoint = torch.load(args.resume, map_location=device, weights_only=False)
        model.load_state_dict(checkpoint["model"])
        optimizer.load_state_dict(checkpoint["optimizer"])
        start_epoch = int(checkpoint["epoch"]) + 1
        best_val = float(checkpoint.get("best_val", math.inf))
        print(f"resumed {args.resume} at epoch {start_epoch}")

    train_set = PositionStream(
        args.train,
        score_unit=args.score_unit,
        score_perspective=args.score_perspective,
        result_perspective=args.result_perspective,
        shuffle_buffer=args.shuffle_buffer,
        seed=args.seed,
        max_records=args.max_train_records,
        skip_bad_records=args.skip_bad_records,
    )
    train_loader = make_loader(train_set, args, training=True)

    val_loader = None
    if args.val:
        val_set = PositionStream(
            args.val,
            score_unit=args.score_unit,
            score_perspective=args.score_perspective,
            result_perspective=args.result_perspective,
            shuffle_buffer=0,
            seed=args.seed,
            max_records=args.max_val_records,
            skip_bad_records=args.skip_bad_records,
        )
        val_loader = make_loader(val_set, args, training=False)

    scaler = torch.amp.GradScaler("cuda", enabled=(args.amp and device.type == "cuda"))
    checkpoint_dir = Path(args.checkpoint_dir)
    latest_validation = None

    for epoch in range(start_epoch, args.epochs):
        train_set.set_epoch(epoch)
        lr = lr_for_epoch(epoch, args)
        for group in optimizer.param_groups:
            group["lr"] = lr
        qat = args.qat_epochs > 0 and epoch >= max(0, args.epochs - args.qat_epochs)
        model.train()
        epoch_loss = 0.0
        epoch_records = 0
        epoch_batches = 0
        last_progress = time.monotonic()
        started = time.monotonic()

        for batch in train_loader:
            batch = move_batch(batch, device)
            optimizer.zero_grad(set_to_none=True)
            with torch.amp.autocast(device_type=device.type, enabled=(args.amp and device.type == "cuda")):
                pred = model(batch["features"], batch["offsets"], batch["side"], batch["bucket"], qat=qat)
                loss, metrics = batch_loss(pred, batch, args)
            scaler.scale(loss).backward()
            scaler.unscale_(optimizer)
            if args.grad_clip > 0:
                torch.nn.utils.clip_grad_norm_(model.parameters(), args.grad_clip)
            scaler.step(optimizer)
            scaler.update()
            model.clamp_exportable_parameters_()

            n = int(batch["side"].numel())
            epoch_loss += float(loss.detach()) * n
            epoch_records += n
            epoch_batches += 1
            now = time.monotonic()
            if now - last_progress >= args.progress_seconds:
                rate = epoch_records / max(1e-6, now - started)
                print(
                    f"epoch {epoch + 1}/{args.epochs} batch={epoch_batches} records={epoch_records:,} "
                    f"loss={epoch_loss / epoch_records:.6f} brier={metrics['brier']:.5f} "
                    f"mae={metrics['mae_value'] * 100 / LABEL_PAWN_VALUE_EG:.1f}cp "
                    f"lr={lr:.2e} qat={qat} rate={rate:,.0f}/s"
                )
                last_progress = now

        if epoch_records == 0:
            raise SystemExit("training dataset produced zero complete batches; reduce --batch-size or check the input data")

        train_loss = epoch_loss / epoch_records
        print(f"epoch {epoch + 1} train loss={train_loss:.7f} records={epoch_records:,} qat={qat}")

        latest_validation = None
        if val_loader is not None:
            latest_validation = validate(model, val_loader, args, device)
            print("validation " + " ".join(f"{k}={v:.6g}" if isinstance(v, float) else f"{k}={v}" for k, v in latest_validation.items()))
            criterion = latest_validation["loss"]
        else:
            criterion = train_loss

        save_checkpoint(checkpoint_dir / "latest.pt", model, optimizer, epoch, args, best_val)
        save_checkpoint(checkpoint_dir / f"epoch-{epoch + 1:03d}.pt", model, optimizer, epoch, args, best_val)

        description = description_for_export(args, epoch + 1, latest_validation)
        epoch_export = export_net(model, checkpoint_dir / f"epoch-{epoch + 1:03d}.nnue", description)
        print(f"exported {epoch_export['path']} payload={epoch_export['payload_checksum']:016x}")

        if criterion < best_val:
            best_val = criterion
            save_checkpoint(checkpoint_dir / "best.pt", model, optimizer, epoch, args, best_val)
            best_export = export_net(model, checkpoint_dir / "best.nnue", description)
            print(f"new best -> {best_export['path']} payload={best_export['payload_checksum']:016x}")

    final_description = description_for_export(args, args.epochs, latest_validation)
    final = export_net(model, args.output, final_description)
    print(f"final network: {final['path']} ({final['size']:,} bytes) payload={final['payload_checksum']:016x}")


if __name__ == "__main__":
    main()
