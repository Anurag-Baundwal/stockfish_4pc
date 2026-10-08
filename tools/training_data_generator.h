#ifndef _GENSFEN_H_
#define _GENSFEN_H_

#include <sstream>

namespace Stockfish {
    class Engine;
}

namespace Stockfish::Tools {

    // Automatic generation of teacher position
    void generate_training_data(Engine& engine, std::istringstream& is);
}

#endif
