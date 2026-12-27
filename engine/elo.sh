#!/bin/bash
# Đo Elo: đấu với Stockfish giới hạn sức. elo.sh <engine> <mạng> <số cặp ván mỗi mức> <tc> <mức Elo...>
cd "$(dirname "$0")/data" || exit 1
T=${TOOLS:-$HOME/.cache/uetchess-rl}; E=$1; N=$2; R=$3; TC=$4; shift 4
[ -s book.epd ] || "$T/eng" book 3000 77 > book.epd
for L in "$@"; do
  "$T/fastchess" -engine cmd="$E" name=UETChess option.EvalFile="$N" \
    -engine cmd="$T/stockfish-linux-x86-64-universal" name=SF$L option.UCI_LimitStrength=true option.UCI_Elo=$L \
    -each tc=$TC option.Hash=32 -openings file=book.epd format=epd order=random -repeat -rounds $R -games 2 -concurrency ${CONC:-4} -recover \
    -pgnout file=elo_$L.pgn -config outname=/dev/null 2>&1 | grep -E 'Results of|^Elo|Games:|disconnect|illegal|on time' | tail -6
done
