#!/bin/bash
# verify perft numbers (positions and numbers of tests/positions.epd, from luckalgorithm's engine)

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

expect perft.exp "fen R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bQ,bP,10,gP,gK/bK,bP,10,gP,gQ/bB,bP,10,gP,gB/bN,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,8,x,x,x/x,x,x,rP,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x" 6 77430383 > /dev/null
expect perft.exp "fen R-0,0,0,0-1,1,1,0-1,1,1,0-0,0,0,0-0-x,x,x,yR,1,yB,yK,3,yR,x,x,x/x,x,x,yP,yP,yP,1,yP,yP,1,yP,x,x,x/x,x,x,3,yP,2,yP,1,x,x,x/bR,bP,2,yQ,6,gP,2/1,bP,2,rQ,7,yN,gR/bB,bP,6,bQ,3,gP,1/1,bP,6,gQ,2,gP,gK,1/bK,1,bP,8,gP,2/1,bP,bN,9,gP,gB/1,bP,10,gP,1/bR,2,bP,2,rP,5,gP,gR/x,x,x,rN,1,rP,5,x,x,x/x,x,x,rP,rP,2,rP,rP,rP,rP,x,x,x/x,x,x,rR,3,rK,rB,1,rR,x,x,x" 4 7106624 > /dev/null
expect perft.exp "fen R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,2,yK,3,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,bP,10,gP,gR/1,bP,10,gP,1/1,bP,10,gP,1/1,bP,10,gP,gK/bK,bP,10,gP,1/1,bP,10,gP,1/1,bP,10,gP,1/bR,bP,10,gP,gR/x,x,x,8,x,x,x/x,x,x,rP,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,3,rK,2,rR,x,x,x" 5 9413490 > /dev/null
expect perft.exp "fen R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,2,yK,3,yR,x,x,x/x,x,x,yP,yP,2,yP,yP,yP,yP,x,x,x/x,x,x,3,yP,4,x,x,x/bR,2,bP,8,gP,gR/1,bP,4,rP,5,gP,1/12,gP,1/1,bP,9,gP,1,gK/bK,bP,10,gP,1/1,bP,2,gP,4,bP,2,gP,1/1,bP,4,yP,7/bR,bP,10,gP,gR/x,x,x,8,x,x,x/x,x,x,rP,1,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,3,rK,2,rR,x,x,x" 5 15000252 > /dev/null
expect perft.exp "fen G-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('j3','c4','','')}-x,x,x,yR,yN,yB,yK,yQ,1,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,1,yP,yP,yP,x,x,x/x,x,x,4,yP,3,x,x,x/bR,bP,10,gP,gR/1,bP,10,gP,1/bB,bP,bN,8,gN,gP,gB/bQ,bP,10,gP,gK/bK,bP,10,gP,gQ/bB,bP,bN,9,gP,gB/1,bP,10,gP,gN/bR,2,bP,5,rP,gP,2,gR/x,x,x,2,rN,2,rN,yB,1,x,x,x/x,x,x,rP,rP,rP,rP,rP,rP,1,rP,x,x,x/x,x,x,rR,1,rB,rQ,rK,rB,1,rR,x,x,x" 5 11693336 > /dev/null
expect perft.exp "fen R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('','c11','','')}-x,x,x,yR,2,yK,3,yR,x,x,x/x,x,x,yP,yP,yP,1,yP,yP,yP,yP,x,x,x/x,x,x,3,yP,4,x,x,x/bR,2,bP,8,gP,gR/1,bP,1,rP,8,gP,1/1,bP,10,gP,1/1,bP,9,gP,1,gK/bK,bP,10,gP,1/1,bP,10,gP,1/1,bP,10,gP,1/bR,bP,10,gP,gR/x,x,x,8,x,x,x/x,x,x,1,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,3,rK,2,rR,x,x,x" 5 16999880 > /dev/null
expect perft.exp "fen R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('','c11','','')}-x,x,x,yR,2,yK,3,yR,x,x,x/x,x,x,yP,yP,yP,1,yP,yP,yP,yP,x,x,x/x,x,x,3,yP,4,x,x,x/bR,1,gR,bP,8,gP,gR/1,bP,1,rP,8,gP,1/1,bP,10,gP,1/1,bP,9,gP,1,gK/bK,bP,10,gP,1/1,bP,10,gP,1/1,bP,10,gP,1/bR,bP,10,gP,gR/x,x,x,8,x,x,x/x,x,x,1,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,3,rK,2,rR,x,x,x" 5 21884467 > /dev/null
expect perft.exp "fen R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,1,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,2,yN,5,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bK,bP,10,gP,gQ/bQ,1,bP,9,gP,gK/bB,bP,10,gP,gB/bN,bP,10,gP,1/bR,bP,10,gP,gR/x,x,x,3,rP,4,x,x,x/x,x,x,rP,rP,rP,rB,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,1,rQ,rK,rB,rN,rR,x,x,x" 6 137310604 > /dev/null
expect perft.exp "fen R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,1,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,2,yN,5,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bK,bP,10,gP,gQ/bQ,1,bP,9,gP,gK/bB,bP,10,gP,gB/bN,bP,10,gP,1/bR,bP,10,gP,gR/x,x,x,3,rP,1,gN,2,x,x,x/x,x,x,rP,rP,rP,rB,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,1,rQ,rK,rB,rN,rR,x,x,x" 7 140157702 > /dev/null
expect perft.exp "fen R-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-0-x,x,x,3,yK,4,x,x,x/x,x,x,8,x,x,x/x,x,x,8,x,x,x/14/14/14/13,gK/bK,13/14/14/14/x,x,x,8,x,x,x/x,x,x,8,x,x,x/x,x,x,4,rK,3,x,x,x" 9 9157832 > /dev/null
expect perft.exp "fen R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,2,yK,3,yR,x,x,x/x,x,x,yP,1,yP,yP,yP,1,yP,yP,x,x,x/x,x,x,1,yP,3,yP,1,yB,x,x,x/bR,bP,bB,yB,8,gP,gR/1,bP,9,gB,2/2,bP,9,gP,1/1,bP,10,gP,gK/bK,bP,10,gP,1/1,bP,9,gP,2/2,bP,9,gP,1/bR,bP,1,bB,6,rB,gB,gP,gR/x,x,x,rB,1,rP,3,rP,1,x,x,x/x,x,x,rP,rP,1,rP,rP,rP,1,rP,x,x,x/x,x,x,rR,3,rK,2,rR,x,x,x" 5 68397815 > /dev/null
expect perft.exp "fen R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,2,yK,3,yR,x,x,x/x,x,x,yP,yP,1,yP,1,yP,yP,yP,x,x,x/x,x,x,2,yP,gB,yP,3,x,x,x/bR,bP,10,gP,gR/1,bP,10,gP,1/1,bP,9,gP,2/2,bP,4,gB,3,yB,gP,gK/bK,bP,rB,3,bB,yB,3,gP,2/2,bP,3,rB,5,gP,1/1,bP,10,gP,1/bR,bP,10,gP,gR/x,x,x,3,rP,bB,rP,2,x,x,x/x,x,x,rP,rP,rP,1,rP,1,rP,rP,x,x,x/x,x,x,rR,3,rK,2,rR,x,x,x" 5 109049694 > /dev/null
expect perft.exp "fen R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,2,yK,3,yR,x,x,x/x,x,x,yP,yP,1,yP,1,yP,yP,yP,x,x,x/x,x,x,2,yP,1,yP,3,x,x,x/bR,bP,7,gB,2,gP,gR/1,bP,10,gP,1/1,bP,9,gP,2/2,bP,4,gB,4,gP,gK/bK,bP,4,bB,yB,4,gP,1/2,bP,3,rB,5,gP,1/1,bP,8,yB,1,gP,1/bR,bP,1,rB,6,bB,1,gP,gR/x,x,x,3,rP,1,rP,2,x,x,x/x,x,x,rP,rP,rP,1,rP,1,rP,rP,x,x,x/x,x,x,rR,3,rK,2,rR,x,x,x" 6 5949702 > /dev/null
expect perft.exp "fen R-0,0,0,0-0,1,1,1-0,1,1,1-0,0,0,0-0-{'enPassant':('','c5','','')}-x,x,x,yR,yN,yB,yK,yQ,yB,1,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,5,yN,2,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,1/bB,bP,9,gN,gP,gB/bQ,bP,10,gP,gK/bK,bP,10,gP,gQ/bB,bP,10,gP,gB/bN,2,bP,8,gP,gN/bR,bP,1,rP,rK,7,gP,gR/x,x,x,8,x,x,x/x,x,x,1,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,1,rB,rN,rR,x,x,x" 6 42539214 > /dev/null
expect perft.exp "fen R-0,0,0,0-0,0,1,0-0,1,1,1-0,0,0,0-0-{'enPassant':('','c6','','')}-x,x,x,yR,yN,yB,yK,yQ,yB,1,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,5,yN,2,x,x,x/bR,bP,gR,11/bN,bP,9,gP,gP,gN/bB,bP,10,gP,gB/bQ,bP,10,gP,gK/bK,bP,10,gP,gQ/3,bP,8,gP,gB/3,rP,8,gP,gN/2,rK,9,gP,gR/x,x,x,5,rN,2,x,x,x/x,x,x,1,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,1,rB,1,rR,x,x,x" 6 16339308 > /dev/null
expect perft.exp "fen G-0,0,0,0-1,1,1,0-1,1,1,0-0,0,0,0-0-{'enPassant':('j3','','','')}-x,x,x,yR,yN,yB,yK,yQ,1,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,1,yP,yP,yP,x,x,x/x,x,x,4,yP,3,x,x,x/bR,bP,10,gP,gR/1,bP,gK,9,gP,1/bB,bP,bN,8,gN,gP,gB/bQ,bP,10,gP,1/bK,bP,10,gP,gQ/bB,bP,bN,9,gP,gB/1,bP,10,gP,gN/bR,3,bP,4,rP,gP,2,gR/x,x,x,2,rN,1,rP,rN,yB,1,x,x,x/x,x,x,rP,rP,rP,rP,rP,2,rP,x,x,x/x,x,x,rR,1,rB,rQ,rK,rB,1,rR,x,x,x" 6 55407116 > /dev/null
expect perft.exp "fen G-0,0,0,0-1,1,1,0-1,1,1,0-0,0,0,0-0-x,x,x,yR,yN,1,yK,2,yN,yR,x,x,x/x,x,x,yP,yP,yP,yB,1,yP,yP,yP,x,x,x/x,x,x,4,yP,2,yQ,x,x,x/bR,bP,2,gP,8,gR/1,bP,1,gK,8,gP,1/bB,bP,bN,8,gN,gP,gB/bQ,bP,10,gP,1/bK,bP,10,gP,gQ/bB,bP,bN,9,gP,gB/1,bP,10,gP,gN/bR,3,bP,4,rP,gP,2,gR/x,x,x,2,rN,1,rP,rN,yB,1,x,x,x/x,x,x,rP,rP,rP,rP,rP,2,rP,x,x,x/x,x,x,rR,1,rB,rQ,rK,rB,1,rR,x,x,x" 5 40744969 > /dev/null
expect perft.exp "fen Y-0,0,0,0-1,0,0,0-1,0,0,0-0,0,0,0-0-x,x,x,yR,bN,5,yR,x,x,x/x,x,x,yP,1,yP,yK,1,yP,2,x,x,x/x,x,x,1,yP,3,gN,2,x,x,x/1,bP,12/6,yN,4,gP,2/1,bP,10,gP,1/1,bB,bP,9,gP,gK/10,gP,3/bK,bP,bP,9,gP,gQ/2,bP,11/3,bR,2,rP,bQ,rN,2,yQ,2/x,x,x,2,bP,1,rP,3,x,x,x/x,x,x,rP,1,rP,2,rP,rP,rP,x,x,x/x,x,x,rR,3,rK,2,rR,x,x,x" 6 117753046 > /dev/null
expect perft.exp "fen R-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-0-{'enPassant':('','','','l8')}-x,x,x,6,yR,1,x,x,x/x,x,x,yK,7,x,x,x/x,x,x,yP,yP,2,yP,1,gN,1,x,x,x/1,bP,3,yP,2,yP,1,gP,2,gK/1,bP,3,yP,2,bB,5/2,bP,8,bR,2/2,bP,7,gP,3/10,rP,rK,rP,1/2,bK,11/14/6,rP,rP,2,gP,3/x,x,x,8,x,x,x/x,x,x,8,x,x,x/x,x,x,8,x,x,x" 7 109636425 > /dev/null
expect perft.exp "fen R-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-0-x,x,x,6,yR,1,x,x,x/x,x,x,yK,bP,yP,1,bP,yP,gP,1,x,x,x/x,x,x,6,gN,1,x,x,x/7,bP,1,gP,3,gK/12,bB,1/1,yP,1,yP,6,yP,1,yP,1/1,bP,10,gP,1/1,rP,1,rP,6,rP,1,rP,1/1,yP,7,rK,2,gP,1/1,bP,10,rP,1/1,bK,3,bP,8/x,x,x,7,rB,x,x,x/x,x,x,2,bP,rP,1,rP,gP,1,x,x,x/x,x,x,1,bR,6,x,x,x" 6 122625863 > /dev/null
expect perft.exp "fen R-0,0,0,0-0,1,1,1-0,1,1,1-0,0,0,0-0-{'enPassant':('','c8','','')}-x,x,x,yR,yN,yB,yK,yQ,yB,1,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,4,rB,yN,2,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,1/bB,bP,10,gP,gB/bQ,1,gN,bP,8,gP,gK/bK,bP,rP,rP,rK,5,gP,2,gQ/bB,bP,8,rP,1,gP,gB/bN,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,rN,5,rP,1,x,x,x/x,x,x,2,rP,rP,rP,rP,2,x,x,x/x,x,x,rR,1,rB,rQ,2,rN,rR,x,x,x" 6 73423246 > /dev/null

rm perft.exp

echo "perft testing OK"
