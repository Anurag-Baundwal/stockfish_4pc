#!/bin/bash
# verify perft numbers (positions from benchmark.cpp, numbers from the current move generator)

error()
{
  echo "perft testing failed on line $1"
  exit 1
}
trap 'error ${LINENO}' ERR

echo "perft testing started"

cat << EOF > perft.exp
   set timeout 10
   lassign \$argv pos depth result
   spawn ./stockfish_4pc
   send "position \$pos\\ngo perft \$depth\\n"
   expect "Nodes searched? \$result" {} timeout {exit 1}
   send "quit\\n"
   expect eof
EOF

expect perft.exp startpos 6 77430383 > /dev/null
expect perft.exp "fen R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-1-{'enPassant':('','c5:d5','','')}-x,x,x,yR,7,x,x,x/x,x,x,yP,1,yP,1,yQ,yP,yP,yP,x,x,x/x,x,x,1,yP,yN,1,yP,3,x,x,x/bR,bP,4,yP,5,gP,gR/1,yB,2,yB,1,rP,rP,3,gP,2/1,bP,bN,3,yR,3,yN,gN,gP,1/1,bB,5,bQ,1,bP,2,gP,gK/bK,bP,10,gP,1/bB,1,bP,5,yK,3,gP,gB/bN,1,gQ,bP,7,gP,1,gN/bR,bP,1,rP,gB,4,rP,2,gP,gR/x,x,x,rN,1,rP,1,rB,rN,2,x,x,x/x,x,x,1,rP,3,rP,rB,rP,x,x,x/x,x,x,rR,2,rQ,rK,2,rR,x,x,x" 4 7156823 > /dev/null
expect perft.exp "fen G-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('j3','c4','','')}-x,x,x,yR,yN,yB,yK,yQ,1,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,1,yP,yP,yP,x,x,x/x,x,x,4,yP,3,x,x,x/bR,bP,10,gP,gR/1,bP,10,gP,1/bB,bP,bN,8,gN,gP,gB/bQ,bP,10,gP,gK/bK,bP,10,gP,gQ/bB,bP,bN,9,gP,gB/1,bP,10,gP,gN/bR,2,bP,5,rP,gP,2,gR/x,x,x,2,rN,2,rN,yB,1,x,x,x/x,x,x,rP,rP,rP,rP,rP,rP,1,rP,x,x,x/x,x,x,rR,1,rB,rQ,rK,rB,1,rR,x,x,x" 5 11693336 > /dev/null
expect perft.exp "fen R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('','','','')}-3,yR,1,yB,yK,yQ,yB,yN,yR,3/3,yP,yP,yP,yP,yP,yP,yP,yP,3/5,yN,8/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bK,bP,10,gP,gQ/bQ,1,bP,9,gP,gK/bB,bP,10,gP,gB/bN,bP,10,gP,1/bR,bP,10,gP,gR/6,rP,1,gN,5/3,rP,rP,rP,rB,rP,rP,rP,rP,3/3,rR,rN,1,rQ,rK,rB,rN,rR,3" 6 5680436 > /dev/null
expect perft.exp "fen R-0,0,0,0-0,0,1,1-0,0,1,1-0,0,0,0-0-{'enPassant':('','','','')}-3,yR,1,yB,yK,yQ,yB,1,yR,3/3,yP,yP,yP,yP,yP,yP,yP,yP,3/5,yN,2,yN,5/bR,bP,10,gP,gR/bN,bP,10,gP,1/bB,bP,9,gN,gP,gB/1,bP,10,gP,gQ/bQ,bK,bP,9,gP,gK/bB,1,bP,bP,8,gP,gB/bN,rR,1,bP,8,gP,1/bR,10,gN,gP,gR/4,rP,1,rP,7/3,rP,rK,rP,1,rP,rP,rP,rP,3/4,rN,rB,rQ,1,rB,rN,rR,3" 6 55742341 > /dev/null
expect perft.exp "fen B-0,0,0,0-1,0,1,1-1,0,1,1-0,0,0,0-0-{'enPassant':('e3:e4','','','')}-x,x,x,yR,yN,gB,yK,1,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,1,yP,1,yP,yP,x,x,x/x,x,x,3,yP,1,yP,2,x,x,x/bR,bP,9,gN,gP,gR/bN,bP,10,gP,1/bB,bP,3,yQ,6,gP,gB/1,bP,10,gP,gK/2,bP,7,gP,2,gQ/bB,bK,9,gP,2/bN,bP,10,gP,gN/bR,bP,2,rP,7,gP,gR/x,x,x,2,rP,rB,rP,3,x,x,x/x,x,x,rP,2,rP,1,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,1,rK,1,rN,rR,x,x,x" 5 39121170 > /dev/null
expect perft.exp "fen Y-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-0-{'enPassant':('','c11:d11','','')}-x,x,x,7,gB,x,x,x/x,x,x,7,gR,x,x,x/x,x,x,yP,yK,1,yP,4,x,x,x/2,gN,bP,3,gR,1,yB,4/1,bP,2,yP,4,bB,1,gP,2/bR,11,gP,1/4,bP,6,gP,1,gK/12,gP,1/12,gP,1/bN,3,rN,6,gP,2/4,rP,4,gP,4/x,x,x,rP,1,rP,1,rP,3,x,x,x/x,x,x,1,bK,1,rP,rK,rP,2,x,x,x/x,x,x,8,x,x,x" 6 63285135 > /dev/null

rm perft.exp

echo "perft testing OK"
