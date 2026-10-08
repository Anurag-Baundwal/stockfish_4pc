#!/bin/bash
# check for errors under valgrind or sanitizers.

error()
{
  echo "instrumented testing failed on line $1"
  exit 1
}
trap 'error ${LINENO}' ERR

# define suitable post and prefixes for testing options
case $1 in
  --valgrind)
    echo "valgrind testing started"
    prefix=''
    exeprefix='valgrind --error-exitcode=42 --errors-for-leak-kinds=all --leak-check=full'
    postfix='1>/dev/null'
    threads="1"
    bench_depth=5
    go_depth=10
    tt_size=16
  ;;
  --valgrind-thread)
    echo "valgrind-thread testing started"
    prefix=''
    exeprefix='valgrind --fair-sched=try --error-exitcode=42'
    postfix='1>/dev/null'
    threads="2"
    bench_depth=5
    go_depth=10
    tt_size=16
  ;;
  --sanitizer-undefined)
    echo "sanitizer-undefined testing started"
    prefix='!'
    exeprefix=''
    postfix='2>&1 | grep -A50 "runtime error:"'
    threads="1"
    bench_depth=8
    go_depth=20
    tt_size=128
  ;;
  --sanitizer-thread)
    echo "sanitizer-thread testing started"
    prefix='!'
    exeprefix=''
    postfix='2>&1 | grep -A50 "WARNING: ThreadSanitizer:"'
    threads="2"
    bench_depth=8
    go_depth=20
    tt_size=128

cat << EOF > tsan.supp
race:Stockfish::TTEntry::read
race:Stockfish::TTEntry::save

race:Stockfish::TranspositionTable::probe
race:Stockfish::TranspositionTable::hashfull

EOF

    export TSAN_OPTIONS="suppressions=./tsan.supp"

  ;;
  *)
    echo "unknown testing started"
    prefix=''
    exeprefix=''
    postfix=''
    threads="1"
    bench_depth=5
    go_depth=10
    tt_size=16
  ;;
esac

# simple command line testing
for args in "eval" \
            "go nodes 1000" \
            "go depth 10" \
            "go movetime 1000" \
            "go rtime 8000 btime 8000 ytime 8000 gtime 8000 rinc 500 binc 500 yinc 500 ginc 500" \
            "bench $tt_size $threads $bench_depth default depth"
do

   echo "$prefix $exeprefix ./stockfish_4pc $args $postfix"
   eval "$prefix $exeprefix ./stockfish_4pc $args $postfix"

done

# more general testing, following an uci protocol exchange
cat << EOF > game.exp
 set timeout 240
 spawn $exeprefix ./stockfish_4pc

 send "uci\n"
 expect "uciok"

 send "setoption name Threads value $threads\n"

 send "ucinewgame\n"
 send "position startpos\n"
 send "go nodes 1000\n"
 expect "bestmove"

 send "position startpos moves h2h3 b7c7 g13g12 m8l8\n"
 send "go nodes 1000\n"
 expect "bestmove"

 send "position fen R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,1,yK,6,x,x,x/x,x,x,8,x,x,x/x,x,x,8,x,x,x/13,bK/14/14/14/14/4,rK,2,rR,3,bQ,2/14/14/x,x,x,8,x,x,x/x,x,x,8,x,x,x/x,x,x,3,gK,4,x,x,x\n"
 send "go depth 10\n"
 expect "bestmove"

 send "quit\n"
 expect eof

 # return error code of the spawned program, useful for valgrind
 lassign [wait] pid spawnid os_error_flag value
 exit \$value
EOF

# generate_training_data testing 01
cat << EOF > data_generation01.exp
 set timeout 240
 spawn $exeprefix ./stockfish_4pc

 send "uci\n"
 expect "uciok"

 send "setoption name Threads value $threads\n"
 send "isready\n"
 send "generate_training_data depth 3 count 100 keep_draws 1 eval_limit 32000 output_file_name training_data/training_data.bin data_format bin\n"
 expect "INFO: generate_training_data finished." {} timeout {exit 1}
 send "generate_training_data set_recommended_uci_options depth 3 count 100 keep_draws 1 eval_limit 32000 random_multi_pv 4 random_multi_pv_diff 100 random_move_max_score 250 output_file_name training_data/training_data_multipv.bin data_format bin\n"
 expect "INFO: generate_training_data finished." {} timeout {exit 1}

 send "quit\n"
 expect eof

 # return error code of the spawned program, useful for valgrind
 lassign [wait] pid spawnid os_error_flag value
 exit \$value
EOF

# generate_training_data testing 02
cat << EOF > data_generation02.exp
 set timeout 240
 spawn $exeprefix ./stockfish_4pc

 send "uci\n"
 expect "uciok"

 send "setoption name Threads value $threads\n"
 send "isready\n"
 send "generate_training_data depth 4 count 50 keep_draws 1 eval_limit 32000 output_file_name validation_data/validation_data.bin data_format bin\n"
 expect "INFO: generate_training_data finished." {} timeout {exit 1}
 send "generate_training_data depth 4 count 50 keep_draws 1 eval_limit 32000 output_file_name validation_data/validation_data.bin data_format bin\n"
 expect "INFO: generate_training_data finished." {} timeout {exit 1}

 send "quit\n"
 expect eof

 # return error code of the spawned program, useful for valgrind
 lassign [wait] pid spawnid os_error_flag value
 exit \$value
EOF

mkdir -p training_data validation_data

for exp in game.exp data_generation01.exp data_generation02.exp
do

  echo "$prefix expect $exp $postfix"
  eval "$prefix expect $exp $postfix"

  rm $exp

done

rm -f tsan.supp

echo "instrumented testing OK"
