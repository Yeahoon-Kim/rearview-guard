#!/bin/bash
# 전체 실행(WSL root). 반복(rep)을 바깥 루프로 돌려 시간 순서를 섞고, 2개 레인(QEMU 2대 동시)이 번갈아 작업을 가져간다.
# 사용: bash run_all6.sh [main|extra]   main = Luser/Lk_def/Lk_hard, extra = Lk_hard2
D=$(cd "$(dirname "$0")" && pwd); OUT=$D/../results_v6linux; mkdir -p $OUT
SET=${1:-main}; N=${N:-30}; REPS=${REPS:-"1 2 3"}
jobs=()
for rep in $REPS; do
  if [ "$SET" = main ]; then
    for f in crash spin block; do jobs+=("Luser $f $rep"); done
    for c in Lk_def Lk_hard; do for f in crash spin block irqoff; do jobs+=("$c $f $rep"); done; done
  else
    for f in crash spin block irqoff; do jobs+=("Lk_hard2 $f $rep"); done
  fi
done
lane() { local L=$1; local i=0
  for j in "${jobs[@]}"; do
    if [ $((i % 2)) -eq $L ]; then set -- $j
      [ -f $OUT/${1}_${2}_r${3}.done ] || { python3 $D/run6.py --cfg $1 --fault $2 --n $N --rep $3 --lane $L --out $OUT > $OUT/${1}_${2}_r${3}.log 2>&1 && touch $OUT/${1}_${2}_r${3}.done; echo "$(date +%T) lane$L done $j" >> $OUT/_progress.txt; }
    fi; i=$((i+1)); done; }
lane 0 & lane 1 & wait
echo "$(date +%T) ALL DONE $SET" >> $OUT/_progress.txt
