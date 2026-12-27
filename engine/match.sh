#!/bin/bash
# So hai mạng/engine: match.sh <engine1> <mạng1> <engine2> <mạng2> <số cặp ván> [tc]
# Cần fastchess trong $TOOLS (mặc định ~/.cache/uetchess-rl)
cd "$(dirname "$0")/data" || exit 1
T=${TOOLS:-$HOME/.cache/uetchess-rl}
[ -s book.epd ] || "$T/eng" book 3000 77 > book.epd
"$T/fastchess" -engine cmd="$1" name=A option.EvalFile="$2" -engine cmd="$3" name=B option.EvalFile="$4" \
  -each tc="${6:-3+0.03}" option.Hash=16 -openings file=book.epd format=epd order=random -repeat -rounds "$5" -games 2 \
  -concurrency "${CONC:-7}" -recover -draw movenumber=40 movecount=8 score=8 -resign movecount=4 score=800 -config outname=/dev/null 2>&1 \
  | grep -E '^Results of|^Elo|^Games:|disconnect|illegal|on time' | tail -5
