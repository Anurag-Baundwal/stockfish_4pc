/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Benchmark Implementation
*/

#include "benchmark.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <thread>
#include <vector>

namespace {

const std::vector<std::string> TestPositions = {
    // Standard Startpos
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bQ,bP,10,gP,gK/bK,bP,10,gP,gQ/bB,bP,10,gP,gB/bN,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,8,x,x,x/x,x,x,rP,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x",
    // Test Pos 1
    "R-0,0,0,0-1,0,0,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,2,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,bP,10,gP,gR/1,bP,10,gP,gN/1,bP,10,gP,gB/1,bP,10,gP,gK/bK,bP,10,gP,gQ/1,bP,10,gP,gB/1,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,8,x,x,x/x,x,x,rP,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x",
    // Test Pos 2
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/1,bP,5,bQ,4,gP,gK/bK,bP,10,gP,gQ/bB,bP,5,rQ,4,gP,gB/bN,bP,5,rN,4,gP,gN/bR,bP,10,gP,gR/x,x,x,8,x,x,x/x,x,x,rP,rP,rP,rP,1,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,1,rK,rB,1,rR,x,x,x",
    // Complex Test Position
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-1-{'enPassant':('','c5:d5','','')}-x,x,x,yR,7,x,x,x/x,x,x,yP,1,yP,1,yQ,yP,yP,yP,x,x,x/x,x,x,1,yP,yN,1,yP,3,x,x,x/bR,bP,4,yP,5,gP,gR/1,yB,2,yB,1,rP,rP,3,gP,2/1,bP,bN,3,yR,3,yN,gN,gP,1/1,bB,5,bQ,1,bP,2,gP,gK/bK,bP,10,gP,1/bB,1,bP,5,yK,3,gP,gB/bN,1,gQ,bP,7,gP,1,gN/bR,bP,1,rP,gB,4,rP,2,gP,gR/x,x,x,rN,1,rP,1,rB,rN,2,x,x,x/x,x,x,1,rP,3,rP,rB,rP,x,x,x/x,x,x,rR,2,rQ,rK,2,rR,x,x,x",
    // En Passant Double Capture
    "G-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('j3','c4','','')}-x,x,x,yR,yN,yB,yK,yQ,1,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,1,yP,yP,yP,x,x,x/x,x,x,4,yP,3,x,x,x/bR,bP,10,gP,gR/1,bP,10,gP,1/bB,bP,bN,8,gN,gP,gB/bQ,bP,10,gP,gK/bK,bP,10,gP,gQ/bB,bP,bN,9,gP,gB/1,bP,10,gP,gN/bR,2,bP,5,rP,gP,2,gR/x,x,x,2,rN,2,rN,yB,1,x,x,x/x,x,x,rP,rP,rP,rP,rP,rP,1,rP,x,x,x/x,x,x,rR,1,rB,rQ,rK,rB,1,rR,x,x,x",
    // King Capture While In Check
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('','','','')}-3,yR,1,yB,yK,yQ,yB,yN,yR,3/3,yP,yP,yP,yP,yP,yP,yP,yP,3/5,yN,8/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bK,bP,10,gP,gQ/bQ,1,bP,9,gP,gK/bB,bP,10,gP,gB/bN,bP,10,gP,1/bR,bP,10,gP,gR/6,rP,1,gN,5/3,rP,rP,rP,rB,rP,rP,rP,rP,3/3,rR,rN,1,rQ,rK,rB,rN,rR,3",
    // King Capture Using A Pinned Piece
    "R-0,0,0,0-0,0,1,1-0,0,1,1-0,0,0,0-0-{'enPassant':('','','','')}-3,yR,1,yB,yK,yQ,yB,1,yR,3/3,yP,yP,yP,yP,yP,yP,yP,yP,3/5,yN,2,yN,5/bR,bP,10,gP,gR/bN,bP,10,gP,1/bB,bP,9,gN,gP,gB/1,bP,10,gP,gQ/bQ,bK,bP,9,gP,gK/bB,1,bP,bP,8,gP,gB/bN,rR,1,bP,8,gP,1/bR,10,gN,gP,gR/4,rP,1,rP,7/3,rP,rK,rP,1,rP,rP,rP,rP,3/4,rN,rB,rQ,1,rB,rN,rR,3",
    // En Passant Evasion Capture Bug
    "B-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('d3:d4','','','')}-x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bQ,bP,10,gP,gK/1,bP,10,gP,gQ/bB,bP,10,gP,gB/bN,bP,bK,9,gP,gN/bR,1,bP,rP,8,gP,gR/x,x,x,8,x,x,x/x,x,x,1,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x",
    // En Passant Evasion Capture Bug Fen 2
    "B-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('d3:d4','','','')}-x,x,x,yR,1,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bQ,bP,10,gP,gK/1,bP,10,gP,gQ/bB,bP,10,gP,gB/bN,bP,bK,9,gP,gN/bR,1,bP,rP,8,gP,gR/x,x,x,yN,7,x,x,x/x,x,x,1,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x",
    // Test Pos 11
    "Y-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-0-{'enPassant':('','c11:d11','','')}-x,x,x,7,gB,x,x,x/x,x,x,7,gR,x,x,x/x,x,x,yP,yK,1,yP,4,x,x,x/2,gN,bP,3,gR,1,yB,4/1,bP,2,yP,4,bB,1,gP,2/bR,11,gP,1/4,bP,6,gP,1,gK/12,gP,1/12,gP,1/bN,3,rN,6,gP,2/4,rP,4,gP,4/x,x,x,rP,1,rP,1,rP,3,x,x,x/x,x,x,1,bK,1,rP,rK,rP,2,x,x,x/x,x,x,8,x,x,x",
    // checkmating move
    "Y-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-1-x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,1,yP,yP,x,x,x/x,x,x,5,yP,2,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/1,bP,9,gP,1,gK/bK,bQ,bP,9,rQ,gQ/bB,bP,10,gP,gB/bN,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,4,rP,3,x,x,x/x,x,x,rP,rP,rP,rP,1,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,1,rK,rB,rN,rR,x,x,x",
    // checkmating move fen 2
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-1-x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,1,yP,yP,x,x,x/x,x,x,5,yP,2,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,6,rQ,3,gP,gB/1,bP,9,gP,1,gK/bK,bQ,bP,9,gP,gQ/bB,bP,10,gP,gB/bN,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,4,rP,3,x,x,x/x,x,x,rP,rP,rP,rP,1,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,1,rK,rB,rN,rR,x,x,x",
    // checkmating move fen 3 (almost the same as fen 2 but blue can't try to deflect the yellow queen to stop mate)
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-1-x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,1,yP,yP,x,x,x/x,x,x,5,yP,2,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,2,bP,4,rQ,3,gP,gB/1,bP,9,gP,1,gK/bK,bQ,bP,9,gP,gQ/bB,bP,10,gP,gB/bN,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,4,rP,3,x,x,x/x,x,x,rP,rP,rP,rP,1,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,1,rK,rB,rN,rR,x,x,x",
    // checkmating move fen 4 (this time yellow also can't stop mate by blocking his own q)
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-1-x,x,x,yR,yN,yB,yK,yQ,yB,yN,1,x,x,x/x,x,x,yP,yP,yP,yP,yP,3,x,x,x/x,x,x,5,yP,2,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,2,bP,4,rQ,3,gP,gB/1,bP,9,gP,1,gK/bK,bQ,bP,9,gP,gQ/bB,bP,10,gP,gB/bN,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,4,rP,3,x,x,x/x,x,x,rP,rP,rP,rP,1,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,1,rK,rB,rN,rR,x,x,x",
    // random fen for testing movegen
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,1,yK,6,x,x,x/x,x,x,8,x,x,x/x,x,x,8,x,x,x/13,bK/14/14/14/14/4,rK,2,rR,3,bQ,2/14/14/x,x,x,8,x,x,x/x,x,x,8,x,x,x/x,x,x,3,gK,4,x,x,x",
    // Test Pos 17
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,yN,yB,yK,yQ,yB,1,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,7,yN,x,x,x/bR,bP,10,gP,gR/bN,2,bP,6,gP,2,gN/bB,bP,10,gP,gB/bQ,bP,10,gP,gK/bK,bP,10,gP,gQ/bB,bP,10,gP,gB/bN,bP,10,gP,gN/bR,bP,1,rP,8,gP,gR/x,x,x,8,x,x,x/x,x,x,1,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x",
    // Test Pos 18
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,1,yP,yP,yP,yP,x,x,x/x,x,x,3,yP,4,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bQ,bP,9,gP,1,gK/bK,bP,10,gP,gQ/bB,bP,bN,9,gP,gB/1,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,4,rP,3,x,x,x/x,x,x,rP,rP,rP,rP,1,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x",
    // Test Pos 19
    "B-0,0,0,0-1,0,1,1-1,0,1,1-0,0,0,0-0-{'enPassant':('e3:e4','','','')}-x,x,x,yR,yN,gB,yK,1,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,1,yP,1,yP,yP,x,x,x/x,x,x,3,yP,1,yP,2,x,x,x/bR,bP,9,gN,gP,gR/bN,bP,10,gP,1/bB,bP,3,yQ,6,gP,gB/1,bP,10,gP,gK/2,bP,7,gP,2,gQ/bB,bK,9,gP,2/bN,bP,10,gP,gN/bR,bP,2,rP,7,gP,gR/x,x,x,2,rP,rB,rP,3,x,x,x/x,x,x,rP,2,rP,1,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,1,rK,1,rN,rR,x,x,x",
    // Test Pos 20
    "Y-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-3-x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,1,yP,1,yP,yP,x,x,x/x,x,x,3,yP,1,yP,2,x,x,x/bR,bP,1,bN,7,gN,gP,gR/1,bP,10,gP,1/bB,bP,10,gP,gB/bQ,bP,10,gP,gK/bK,1,bP,9,gP,gQ/bB,bP,9,gP,1,gB/bN,bP,10,gP,gN/bR,bP,7,rQ,2,gP,gR/x,x,x,3,rB,rP,3,x,x,x/x,x,x,rP,rP,rP,rP,1,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,1,rK,1,rN,rR,x,x,x",
    // Test Pos 21
    "Y-0,0,0,0-1,0,0,1-1,0,0,1-0,0,0,0-1-x,x,x,1,yK,yR,2,yB,yN,yR,x,x,x/x,x,x,yP,yP,2,yP,1,yP,yP,x,x,x/x,x,x,bP,2,yP,1,yP,2,x,x,x/4,bR,yP,2,yB,gP,3,gR/1,bP,10,gP,1/2,bN,8,gN,gP,1/1,bP,9,gP,1,gK/bK,bQ,bP,9,gP,1/bB,1,bN,7,gB,1,gP,gB/2,rN,8,gP,2/bR,bP,1,rP,5,yQ,2,gP,gR/x,x,x,2,rP,1,rP,rN,2,x,x,x/x,x,x,1,rP,1,rP,1,rP,rP,rP,x,x,x/x,x,x,rR,1,rB,1,rK,2,rR,x,x,x",
    // Positions from engine games at 10+0.1 (October 2026), sampled across all game phases
    // in proportion to how often each phase is searched
    "R-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-2-x,x,x,8,x,x,x/x,x,x,3,yK,4,x,x,x/x,x,x,8,x,x,x/7,gR,6/6,yP,rP,yP,gP,4/6,rK,5,gP,1/11,gP,2/10,gP,3/5,bK,8/10,gK,gP,2/11,gP,2/x,x,x,8,x,x,x/x,x,x,8,x,x,x/x,x,x,8,x,x,x",
    "B-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-7-x,x,x,8,x,x,x/x,x,x,8,x,x,x/x,x,x,8,x,x,x/5,bK,8/14/14/14/14/5,rP,gK,7/5,bQ,8/9,rP,rP,3/x,x,x,3,rK,4,x,x,x/x,x,x,rP,2,yK,4,x,x,x/x,x,x,8,x,x,x",
    "Y-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-1-x,x,x,6,bR,1,x,x,x/x,x,x,2,yR,5,x,x,x/x,x,x,8,x,x,x/7,yB,6/5,bP,1,yK,6/2,yP,2,rP,8/6,rP,rK,6/14/5,bK,1,rP,6/9,gK,4/14/x,x,x,8,x,x,x/x,x,x,5,rP,2,x,x,x/x,x,x,8,x,x,x",
    "G-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-4-x,x,x,8,x,x,x/x,x,x,8,x,x,x/x,x,x,8,x,x,x/4,yK,9/6,yP,bK,1,gP,4/8,gR,3,gP,1/11,gP,2/8,bP,gP,4/rK,9,gP,3/6,gN,4,gP,gK,1/14/x,x,x,8,x,x,x/x,x,x,8,x,x,x/x,x,x,8,x,x,x",
    "R-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-6-x,x,x,1,yK,6,x,x,x/x,x,x,yP,7,x,x,x/x,x,x,8,x,x,x/3,bP,10/2,bP,11/rR,2,gB,10/1,gR,bN,11/5,bP,8/3,bK,bP,6,gP,2/3,bP,4,rP,3,gK,1/5,gQ,8/x,x,x,4,rP,1,rP,1,x,x,x/x,x,x,8,x,x,x/x,x,x,5,rK,2,x,x,x",
    "B-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-0-x,x,x,bR,7,x,x,x/x,x,x,5,yK,2,x,x,x/x,x,x,yP,6,gR,x,x,x/11,gP,2/12,gK,1/bB,1,bP,1,bP,7,yB,1/1,bP,9,rB,2/1,bK,bP,8,rP,2/1,bP,11,yR/1,bP,12/14/x,x,x,rP,3,rP,3,x,x,x/x,x,x,3,rK,4,x,x,x/x,x,x,8,x,x,x",
    "Y-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-1-{'enPassant':('e3:e4','','','')}-x,x,x,8,x,x,x/x,x,x,8,x,x,x/x,x,x,8,x,x,x/4,rB,1,yK,1,yP,1,yP,3/5,yP,6,gP,1/2,bP,9,gP,gK/bK,bP,1,bN,rN,6,gP,2/2,bP,1,gN,3,gP,5/13,rN/1,bP,1,rP,2,rP,7/4,rP,9/x,x,x,2,rP,3,rP,1,x,x,x/x,x,x,4,bR,rP,rK,rP,x,x,x/x,x,x,6,rR,1,x,x,x",
    "G-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-1-x,x,x,8,x,x,x/x,x,x,3,bK,4,x,x,x/x,x,x,7,yK,x,x,x/9,yP,4/11,gP,gK,1/3,gR,8,gP,1/12,gP,1/11,gP,2/5,bP,3,gQ,4/rR,8,gP,4/5,rP,3,rP,2,gP,1/x,x,x,8,x,x,x/x,x,x,3,rK,4,x,x,x/x,x,x,8,x,x,x",
    "R-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-11-x,x,x,8,x,x,x/x,x,x,8,x,x,x/x,x,x,8,x,x,x/10,yP,gP,2/7,yP,2,gK,1,gP,1/7,bQ,6/4,rR,3,rN,2,gP,2/1,bK,bP,gN,10/1,bP,12/4,yK,1,rP,7/1,bP,3,rP,8/x,x,x,4,rP,1,rP,gP,x,x,x/x,x,x,3,rK,1,rP,1,rP,x,x,x/x,x,x,8,x,x,x",
    "B-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-0-x,x,x,yR,7,x,x,x/x,x,x,3,yK,4,x,x,x/x,x,x,yP,yP,yP,yP,yP,3,x,x,x/1,bP,6,yP,1,yP,1,gP,1/3,yN,5,yP,gP,3/3,bP,10/1,bP,8,gP,3/11,gK,2/bK,13/2,bP,6,gP,4/1,bP,1,rP,8,yR,1/x,x,x,1,rK,1,gB,bB,3,x,x,x/x,x,x,1,rP,bR,5,x,x,x/x,x,x,3,bN,4,x,x,x",
    "Y-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-1-x,x,x,8,x,x,x/x,x,x,1,yR,2,yK,yP,2,x,x,x/x,x,x,6,yP,1,x,x,x/14/3,bP,10/7,gK,6/1,bP,12/4,rR,9/9,gP,4/14/5,bP,rP,7/x,x,x,2,rP,1,rP,rP,rP,1,x,x,x/x,x,x,3,bK,2,rK,1,x,x,x/x,x,x,8,x,x,x",
    "G-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-2-x,x,x,4,gR,3,x,x,x/x,x,x,2,yP,4,yP,x,x,x/x,x,x,2,yK,5,x,x,x/1,bP,7,gP,4/3,bK,gR,9/3,bP,10/1,bP,9,gP,1,gK/2,bP,7,gP,1,gP,1/2,rN,9,yR,1/3,bP,8,rR,1/6,rP,4,gP,2/x,x,x,4,rP,1,rP,1,x,x,x/x,x,x,rP,1,rP,1,rK,rP,1,rP,x,x,x/x,x,x,8,x,x,x",
    "R-0,0,0,0-0,0,0,0-1,0,0,0-0,0,0,0-1-x,x,x,4,yQ,2,yR,x,x,x/x,x,x,4,yP,2,yP,x,x,x/x,x,x,2,yP,1,yK,yP,yP,1,x,x,x/bR,bP,10,gP,1/1,bP,4,bQ,5,yB,1/1,bP,3,rR,6,gP,1/bK,1,bP,8,gP,1,gK/12,gP,1/1,bP,bN,6,gR,gP,3/2,bP,11/bR,bP,2,rP,7,gP,1/x,x,x,rN,1,rP,rP,4,x,x,x/x,x,x,rP,3,rP,rP,1,rP,x,x,x/x,x,x,rR,3,rK,3,x,x,x",
    "B-0,0,0,0-0,1,0,0-0,1,1,0-0,0,0,0-3-x,x,x,1,yR,1,yK,3,yR,x,x,x/x,x,x,yP,1,yP,1,yP,2,yP,x,x,x/x,x,x,3,yP,2,yP,1,x,x,x/bR,2,bP,yP,6,gP,2/1,bP,bQ,8,gP,1,gK/2,bP,9,gP,gR/2,bP,11/bK,2,bP,10/1,bP,10,gP,1/bN,1,bP,11/bR,1,rP,bP,5,gN,2,gP,gR/x,x,x,2,rP,rP,4,x,x,x/x,x,x,4,rP,rP,1,rP,x,x,x/x,x,x,2,rQ,1,rK,1,rN,rR,x,x,x",
    "Y-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-1-x,x,x,3,yK,4,x,x,x/x,x,x,2,yP,2,yP,2,x,x,x/x,x,x,4,yP,2,yP,x,x,x/2,bP,yP,5,gP,2,gP,1/yR,5,yP,7/1,bK,10,gP,1/2,bP,1,bP,6,gP,gK,1/2,bR,8,gP,2/1,bP,3,gR,6,gP,1/2,bB,rP,3,rB,gP,5/1,bP,1,rN,2,rP,rP,6/x,x,x,8,x,x,x/x,x,x,2,rP,rK,rB,rP,2,x,x,x/x,x,x,8,x,x,x",
    "G-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-0-x,x,x,3,yK,2,yN,1,x,x,x/x,x,x,yP,3,yP,yP,yB,1,x,x,x/x,x,x,2,yN,yP,2,yP,1,x,x,x/bR,bP,9,gN,1,gR/3,yQ,8,gP,1/3,bP,8,gP,1/1,bK,1,bP,7,gP,1,gK/3,bP,8,gP,1/1,bP,2,gQ,6,gN,gP,1/bR,9,gP,3/3,rP,3,rP,4,gP,gR/x,x,x,1,bN,rN,yR,1,rK,2,x,x,x/x,x,x,1,rP,rP,4,rP,x,x,x/x,x,x,rR,2,rR,1,gB,2,x,x,x",
    "R-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-0-x,x,x,yK,yR,6,x,x,x/x,x,x,1,yP,gR,5,x,x,x/x,x,x,rB,2,yP,2,yP,1,x,x,x/3,bP,bP,yP,8/bR,1,gQ,4,gN,1,gN,gP,1,gK,1/1,bP,1,bB,8,gP,1/4,bP,5,gP,3/1,bK,bP,4,yR,2,bB,3/1,bP,8,rP,3/1,bP,3,bN,1,rN,6/bR,bP,3,rP,2,rP,1,rP,1,gP,1/x,x,x,3,rP,rP,3,x,x,x/x,x,x,rP,rP,1,rN,4,x,x,x/x,x,x,4,rR,2,rK,x,x,x",
    "B-0,0,0,0-1,1,0,0-1,1,0,0-0,0,0,0-0-x,x,x,bQ,5,yR,1,x,x,x/x,x,x,2,yP,yK,3,yP,x,x,x/x,x,x,1,yP,bN,yP,yP,gP,2,x,x,x/bR,bP,12/3,bP,8,yB,1/2,bP,9,gP,rQ/1,bP,9,gP,2/bK,1,bP,7,gP,1,gK,1/13,gB/1,bP,1,rP,8,gP,1/bR,bP,4,rP,1,rP,1,rN,gP,1,gR/x,x,x,2,rP,5,x,x,x/x,x,x,1,rP,3,rP,rP,rP,x,x,x/x,x,x,rR,rN,2,rK,2,rR,x,x,x",
    "Y-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-9-x,x,x,8,x,x,x/x,x,x,yP,1,yP,yK,yB,yP,yP,gN,x,x,x/x,x,x,yP,7,x,x,x/1,bP,4,yP,5,gP,gR/11,gP,1,gK/2,rQ,8,gP,2/bR,4,bP,1,yN,4,gP,1/2,bP,bP,3,bR,2,gP,3/1,bK,bN,7,gP,3/5,gN,5,gR,gP,1/4,bP,1,rR,4,gP,2/x,x,x,2,rP,1,rP,rN,2,x,x,x/x,x,x,rP,rP,3,rP,1,rP,x,x,x/x,x,x,rR,1,rB,2,rK,2,x,x,x",
    "G-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-1-x,x,x,8,x,x,x/x,x,x,3,yP,yK,yP,2,x,x,x/x,x,x,2,yP,1,yP,rB,2,x,x,x/3,bR,10/2,bP,yP,5,yP,3,gR/1,bK,1,bP,7,yP,gP,1/1,rN,1,bP,gN,2,rR,3,gP,1,gK/3,bP,8,gP,1/1,bP,9,gP,2/11,yR,2/7,rP,rP,4,gR/x,x,x,1,rP,4,rP,gP,x,x,x/x,x,x,1,yB,rP,1,rB,2,rP,x,x,x/x,x,x,2,rK,2,rR,2,x,x,x",
    "R-0,0,0,0-0,0,1,1-0,0,0,1-0,0,0,0-0-x,x,x,yR,yN,1,yK,1,yB,yN,1,x,x,x/x,x,x,yP,1,yP,1,yP,yP,yP,1,x,x,x/x,x,x,3,yP,1,yR,2,x,x,x/1,bP,1,yP,6,yP,1,gP,gR/2,bP,9,gP,gN/bR,bP,8,gP,3/1,bP,9,gP,1,gK/1,bB,1,bP,8,gP,1/1,bK,10,gP,gB/1,bP,6,gP,3,gP,1/bR,bP,1,bN,bQ,rQ,rP,gN,5,gR/x,x,x,2,rN,5,x,x,x/x,x,x,rP,1,rP,2,rP,rP,rP,x,x,x/x,x,x,2,rR,rK,1,rB,rN,rR,x,x,x",
    "B-0,0,0,0-1,1,0,1-1,1,0,1-0,0,0,0-1-{'enPassant':('','','','l7:k7')}-x,x,x,yR,yN,yB,1,yK,2,yR,x,x,x/x,x,x,yP,yP,yP,2,yP,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,1,bP,3,yP,5,gP,gR/bN,bP,2,yQ,7,gP,gN/bB,bP,10,gP,1/bQ,bP,8,gP,2,gK/bK,1,bP,7,gP,3/2,bN,bP,1,rB,6,gP,gB/3,rB,8,gP,1/bR,2,bP,rP,1,rP,1,gB,rP,2,gP,gR/x,x,x,2,rP,5,x,x,x/x,x,x,rP,3,rP,rP,1,rP,x,x,x/x,x,x,rR,rN,2,rK,1,rN,rR,x,x,x",
    "Y-0,0,0,0-1,1,0,0-0,1,0,0-0,0,0,0-0-x,x,x,5,bQ,yN,yR,x,x,x/x,x,x,yP,1,yP,yK,yP,2,yP,x,x,x/x,x,x,3,yP,2,yP,1,x,x,x/bR,bP,6,yP,3,gP,gR/1,bP,6,rQ,3,rR,gN/bB,bP,bN,11/2,bP,6,gP,1,gB,1,gK/bK,bP,8,gP,3/bB,bP,10,gP,1/1,bP,10,gP,gN/bR,bP,8,rP,1,gP,gR/x,x,x,1,rP,rP,rP,1,rP,2,x,x,x/x,x,x,1,rP,2,rP,1,rP,1,x,x,x/x,x,x,1,rN,2,rK,rB,rN,rR,x,x,x",
    "G-0,0,0,0-0,0,0,0-0,0,1,0-0,0,0,0-1-x,x,x,3,yK,2,yN,yR,x,x,x/x,x,x,yP,1,yP,1,yP,2,yP,x,x,x/x,x,x,3,yP,4,x,x,x/2,bP,yP,4,yP,yP,1,gP,1,gR/1,bP,9,gP,1,gN/1,bP,7,gQ,2,gP,gK/1,bK,1,bP,1,bQ,6,gP,1/3,bP,6,gP,3/1,bP,2,yR,5,gP,3/bN,bP,2,rN,7,gP,1/bR,bP,3,rP,4,rP,1,gP,gR/x,x,x,1,rP,1,gB,rP,rP,2,x,x,x/x,x,x,rP,rB,1,rP,rQ,rK,rP,1,x,x,x/x,x,x,rR,6,rR,x,x,x",
    "R-0,0,0,0-0,0,0,0-0,0,0,0-0,0,0,0-3-x,x,x,yR,yN,yK,4,yR,x,x,x/x,x,x,6,yP,yP,x,x,x/x,x,x,yP,yP,yP,yP,yP,3,x,x,x/1,bP,6,yP,3,gP,1/3,bP,7,gP,2/3,bP,8,yN,1/bK,bP,bB,7,gP,1,gB,gK/3,rR,10/1,bP,bN,6,gP,1,gP,1,gB/bR,1,bP,6,gN,gP,3/1,bP,8,yQ,3/x,x,x,1,rP,rN,rP,rP,1,rP,1,x,x,x/x,x,x,rP,1,rP,1,rK,rP,1,gN,x,x,x/x,x,x,rR,1,rB,2,bQ,2,x,x,x"
};

const std::vector<std::string>& Defaults = TestPositions;
const std::vector<std::string>& BenchmarkPositions = TestPositions;

}  // namespace

namespace Stockfish::Benchmark {

std::vector<std::string> setup_bench(const std::string& currentFen, std::istream& is) {

    std::vector<std::string> fens, list;
    std::string              go, token;

    // Assign default values to missing arguments
    std::string ttSize    = (is >> token) ? token : "16";
    std::string threads   = (is >> token) ? token : "1";
    std::string limit     = (is >> token) ? token : "13";
    std::string fenFile   = (is >> token) ? token : "default";
    std::string limitType = (is >> token) ? token : "depth";

    go = limitType == "eval" ? "eval" : "go " + limitType + " " + limit;

    if (fenFile == "default")
        fens = Defaults;

    else if (fenFile == "current")
        fens.push_back(currentFen);

    else
    {
        std::string   fen;
        std::ifstream file(fenFile);

        if (!file.is_open())
        {
            std::cerr << "Unable to open file " << fenFile << std::endl;
            exit(EXIT_FAILURE);
        }

        while (getline(file, fen))
            if (!fen.empty())
                fens.push_back(fen);

        file.close();
    }

    list.emplace_back("setoption name Threads value " + threads);
    list.emplace_back("setoption name Hash value " + ttSize);
    list.emplace_back("ucinewgame");

    for (const std::string& fen : fens)
        if (fen.find("setoption") != std::string::npos)
            list.emplace_back(fen);
        else
        {
            list.emplace_back("position fen " + fen);
            list.emplace_back(go);
        }

    return list;
}

BenchmarkSetup setup_benchmark(std::istream& is) {
    // TT_SIZE_PER_THREAD is chosen such that roughly half of the hash is used all positions
    // for the current sequence have been searched.
    static constexpr int TT_SIZE_PER_THREAD = 128;

    static constexpr int DEFAULT_DURATION_S = 150;

    BenchmarkSetup setup{};

    // Assign default values to missing arguments
    int desiredTimeS;

    unsigned int hw_concurrency = std::thread::hardware_concurrency();
    int default_threads = hw_concurrency > 0 ? static_cast<int>(hw_concurrency) : 1;

    if (!(is >> setup.threads))
        setup.threads = default_threads;
    else
        setup.originalInvocation += std::to_string(setup.threads);

    if (!(is >> setup.ttSize))
        setup.ttSize = TT_SIZE_PER_THREAD * setup.threads;
    else
        setup.originalInvocation += " " + std::to_string(setup.ttSize);

    if (!(is >> desiredTimeS))
        desiredTimeS = DEFAULT_DURATION_S;
    else
        setup.originalInvocation += " " + std::to_string(desiredTimeS);

    setup.filledInvocation += std::to_string(setup.threads) + " " + std::to_string(setup.ttSize)
                            + " " + std::to_string(desiredTimeS);

    auto getCorrectedTime = [&](int ply) {
        // time per move is fit roughly based on LTC games
        // seconds = 50/{ply+15}
        // ms = 50000/{ply+15}
        // with this fit 10th move gets 2000ms
        // adjust for desired 10th move time
        return 50000.0 / (static_cast<double>(ply) + 15.0);
    };

    float totalTime = 0;
    int ply = 1;
    for (size_t i = 0; i < BenchmarkPositions.size(); ++i)
    {
        const float correctedTime = float(getCorrectedTime(ply));
        totalTime += correctedTime;
        ply += 1;
    }

    float timeScaleFactor = static_cast<float>(desiredTimeS * 1000) / totalTime;

    setup.commands.emplace_back("ucinewgame");
    ply = 1;
    
    for (const std::string& fen : BenchmarkPositions)
    {
        setup.commands.emplace_back("position fen " + fen);

        const int correctedTime = static_cast<int>(getCorrectedTime(ply) * timeScaleFactor);
        setup.commands.emplace_back("go movetime " + std::to_string(correctedTime));

        ply += 1;
    }

    return setup;
}

}  // namespace Stockfish