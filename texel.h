/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Texel Tuning Header
*/

#ifndef TEXEL_H_INCLUDED
#define TEXEL_H_INCLUDED

#include <string>

namespace Stockfish {

// Extracts a FEN dataset from the games.jsonl output of 4pc_arena
void extract_dataset(const std::string& jsonl_file, const std::string& output_file);

// Runs offline analytical gradient descent on the extracted dataset
void texel_tune(const std::string& dataset_file, int epochs, double lr, double K);

} // namespace Stockfish

#endif // TEXEL_H_INCLUDED