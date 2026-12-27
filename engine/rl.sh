#!/bin/bash
# Vòng lặp RL: tự chơi bằng mạng hiện tại -> học lại giá trị thế cờ -> đấu với mạng trước -> lặp lại.
# rl.sh <thế hệ đầu> <thế hệ cuối>. Thế hệ g tự chơi bằng gen(g).nnue, học ra gen(g+1).nnue.
# Thế hệ 0 chưa có mạng: engine chỉ biết luật cờ và giá trị quân 1/3/3/5/9.
cd "$(dirname "$0")/data" || exit 1
T=${TOOLS:-$HOME/.cache/uetchess-rl}; TH=${TH:-8}
POS=(2500000 4000000 5000000 6000000 8000000 8000000 8000000 8000000 8000000)
NODES=(600 800 1000 1200 1500 1500 1500 1500 1500)
LAMBDA=(0.7 0.5 0.4 0.4 0.3 0.3 0.3 0.3 0.3)
for ((g = $1; g <= $2; g++)); do
  [ $g = 0 ] && export NET=none || export NET=gen$g.nnue
  [ -s g$g.bin ] || { "$T/eng" datagen g$g.tmp ${POS[g]} ${NODES[g]} $TH $((100 + g)) | tail -1 && mv g$g.tmp g$g.bin; } || exit 1
  unset NET
  # học trên tối đa WIN thế hệ gần nhất, bỏ dữ liệu cũ do mạng yếu sinh ra
  files=(); for ((i = g; i >= 0 && i > g - ${WIN:-4}; i--)); do files+=(g$i.bin); done
  "$T/trainer" gen$((g + 1)).nnue ${EPOCHS:-4} ${LAMBDA[g]} 0.002 $TH "${files[@]}" | awk 'NR==1 || /epoch/' || exit 1
  echo "== gen$((g + 1)) (${files[*]})"
  if [ $g -gt 0 ]; then ../match.sh "$T/eng" $PWD/gen$((g + 1)).nnue "$T/eng" $PWD/gen$g.nnue ${ROUNDS:-60} 2+0.02; fi
done
