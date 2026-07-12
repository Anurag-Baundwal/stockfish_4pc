#!/usr/bin/env bash
set -euo pipefail

OUT="${1:-$HOME/Desktop/4pc_arena/eval_params.csv}"
ENGINE="${2:-./stockfish_4pc_eval_tune}"
MODE="${3:-fine}"
TMP="$(mktemp)"
RAW="$(mktemp)"
trap 'rm -f "$TMP" "$RAW"' EXIT

STOCKFISH_TUNE_PARAMS=1 "$ENGINE" <<'EOF' | awk -F, 'NF == 6' > "$RAW"
uci
quit
EOF

if [ ! -s "$RAW" ]; then
    echo "No eval params were exported. Build with: make TUNE=eval EXE=stockfish_4pc_eval_tune -j8" >&2
    exit 1
fi

case "$MODE" in
    full)
        cp "$RAW" "$TMP"
        ;;
    fine)
        awk -F, 'BEGIN { OFS="," }
            {
                start = $2 + 0
                magnitude = start < 0 ? -start : start
                radius = int(magnitude * 0.25 + 0.5)
                if (radius < 2) radius = 2
                low = start - radius
                high = start + radius
                if (low < $3) low = $3
                if (high > $4) high = $4
                c = (high - low) / 20
                if (c < 0.5) c = 0.5
                print $1, start, low, high, c, $6
            }' "$RAW" > "$TMP"
        ;;
    *)
        echo "Mode must be 'fine' or 'full', got: $MODE" >&2
        exit 1
        ;;
esac

mv "$TMP" "$OUT"
echo "Wrote $(wc -l < "$OUT") eval params ($MODE ranges) to $OUT"
