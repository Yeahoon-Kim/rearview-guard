#!/bin/bash
# 추가 시험(사전 등록 아님, 본 결과를 대체하지 않음): ① seq 규칙 감시기(QNX와 같은 진행 판정) -> results_v6linux/seqrule/
# ② Lk_hard2 ③ 느린 부팅(+3 s) 민감도 ④ 기본 설정 장시간 관찰 -> results_v6linux/long/
D=$(cd "$(dirname "$0")" && pwd); R=$D/../results_v6linux; S=$R/seqrule; mkdir -p $S $R/long
jobs=()
for rep in 1 2 3; do for f in crash spin block; do jobs+=("$S Luser $f $rep --rule 1"); done; done
for c in Lk_def Lk_hard; do for f in crash spin block; do jobs+=("$S $c $f 1 --rule 1"); done; done
for rep in 1 2 3; do for f in crash spin block irqoff; do jobs+=("$R Lk_hard2 $f $rep"); done; done
for f in spin block irqoff; do jobs+=("$R Lk_hard $f 1 --bootdelay 3"); done
lane() { local L=$1 i=0
  for j in "${jobs[@]}"; do
    if [ $((i % 2)) -eq $L ]; then set -- $j; out=$1; cfg=$2; f=$3; rep=$4; shift 4
      tag=${cfg}_${f}_r${rep}; [[ "$*" == *bootdelay* ]] && tag=${cfg}_bd3_${f}_r${rep}
      [ -f $out/$tag.done ] || { python3 $D/run6.py --cfg $cfg --fault $f --n 30 --rep $rep --lane $L --out $out "$@" > $out/$tag.log 2>&1 && touch $out/$tag.done; echo "$(date +%T) lane$L done $tag" >> $R/_progress_extra.txt; }
    fi; i=$((i+1)); done
  if [ $L -eq 0 ]; then for f in spin block irqoff; do python3 $D/run6.py --cfg Lk_def --fault $f --n 2 --rep 99 --lane 0 --out $R/long --cap 45 > $R/long/Lk_def_${f}.log 2>&1; done; fi; }
lane 0 & lane 1 & wait
echo "$(date +%T) ALL DONE extra" >> $R/_progress_extra.txt
