# 4PC NNUE Trainer v2

This trainer targets the **exact native network implemented in `nnue/nnue_network.cpp`**:

- 3,840 relative piece-square features (`4 owners × 6 piece types × 160 legal squares`)
- four relative viewpoints ordered `STM, partner, clockwise opponent, counter-clockwise opponent`
- 64-wide feature transformer with 32 pairwise product-pooled outputs per view
- 128 transformed inputs
- 8 material-bucket layer stacks
- `128 -> 16`, with neuron 16 used as the direct value bypass
- squared + clipped-linear `15 + 15 = 30` inputs to the second layer
- `30 -> 32 -> 1`
- separate 8-bucket PSQT branch
- exact `4PCNNUE\0` file header, tensor order, hashes, scales, and FNV-1a payload checksum

## Install

Use Python 3.10+ and PyTorch. For a CUDA machine, install the PyTorch build recommended for your CUDA version first, then:

```bash
python -m pip install numpy
```

The engine's root `requirements.txt` is unrelated to NNUE training; the trainer only needs PyTorch and NumPy.

## Training data

### JSONL (recommended)

One position per line:

```json
{"fen":"R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('','','','')}-...board...","score":84,"result":1,"weight":1.0}
```

`score` is from the **side-to-move team's perspective** by default. Positive means the side-to-move team is better. `result` is optional and can be `1` (win), `0` (draw), `-1` (loss), a probability in `[0,1]`, or `win/draw/loss`.

For absolute game winners, use `--result-perspective absolute` and write `"winner":"RY"`, `"winner":"BG"`, or `"winner":"draw"`.

### TSV/TXT

```text
FEN<TAB>score<TAB>result<TAB>weight
```

The last two columns are optional.

### CSV

Header names accepted include `fen`, `score`/`eval`/`value`/`cp`, `result`/`outcome`/`winner`, and `weight`.

Gzip-compressed JSONL/CSV/TSV is accepted as well.

## Score units

The engine internally uses `PawnValueEg = 219`. Choose the unit represented by your label files:

- `--score-unit engine` (default): raw engine `Value`
- `--score-unit cp`: ordinary centipawns; internally converted with `value = cp * 219 / 100`
- `--score-unit pawn`: pawns; internally converted with `value = pawns * 219`

If your scores are always from the Red/Yellow team perspective instead of side-to-move, use `--score-perspective red-team`.

## Start by fine-tuning the current net

This is the safest first run because it preserves the already learned feature basis and bucket specialization:

```bash
python -m trainer.train \
  --train data/train.jsonl.gz \
  --val data/val.jsonl.gz \
  --start-net nnue/nn-ca67400731c5f559.nnue \
  --epochs 12 \
  --batch-size 8192 \
  --lr 0.00035 \
  --min-lr 0.00003 \
  --qat-epochs 3 \
  --output nnue/nn-new.nnue
```

For training from scratch, omit `--start-net` and use the default `--lr 0.001`.

## Resume an interrupted run

```bash
python -m trainer.train \
  --train data/train.jsonl.gz \
  --val data/val.jsonl.gz \
  --resume trainer/checkpoints/latest.pt \
  --output nnue/nn-new.nnue
```

## Quantization-aware training

The last `--qat-epochs` epochs use straight-through fake quantization matching the engine's:

- int16 feature weights / biases at scale 127
- int8 dense weights at scale 64
- int32 dense biases at scale `127 × 64`
- integer `/128` product pooling
- squared/linear L1 branches
- int8 clipped activations
- integer bypass and PSQT output scaling

This reduces the float-to-engine drift that otherwise appears after export.

## Compatibility test

Run this before training:

```bash
python -m trainer.selftest --net nnue/nn-ca67400731c5f559.nnue
```

It verifies the 160-square feature map and performs a load/dequantize/requantize round trip. The tensor payload checksum must stay identical to the original net.

Inspect any net with:

```bash
python -m trainer.inspect_net nnue/nn-ca67400731c5f559.nnue
```

## Recommended workflow

1. Keep a held-out validation file from games/positions never present in training.
2. Fine-tune the current net first rather than immediately starting from random weights.
3. Watch validation loss, Brier score, cp MAE, and `quantization_drift_value_mae`.
4. Use the exported `best.nnue` from `trainer/checkpoints/` for engine testing.
5. Verify playing strength with a statistically meaningful engine-vs-engine match before replacing the embedded default net.
6. If the new net wins, copy it into `nnue/`, change `EvalFileDefaultName` in `evaluate.h`, rebuild, and run your normal search regression tests.

## Useful defaults

The defaults intentionally stay close to the metadata embedded in your current network: batch size 8192, LR 0.001 for scratch training, result blend 0.25, loss power 2.5, and WDL temperature about 142.68 cp. For fine-tuning an existing strong network, a lower LR around `0.0002` to `0.0005` is usually a safer starting range.
