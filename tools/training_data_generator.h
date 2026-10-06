/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Training Data Generator Header
*/

#ifndef TOOLS_TRAINING_DATA_GENERATOR_H_INCLUDED
#define TOOLS_TRAINING_DATA_GENERATOR_H_INCLUDED

#include <sstream>

namespace Stockfish {
class Engine;
}

namespace Stockfish::Tools {

// Starts the self-play training data generation loop
void generate_training_data(Engine& engine, std::istringstream& is);

} // namespace Stockfish::Tools

#endif // TOOLS_TRAINING_DATA_GENERATOR_H_INCLUDED
