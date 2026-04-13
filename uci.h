/*
  Stockfish 4PC - UCI Header
*/

#ifndef UCI_H_INCLUDED
#define UCI_H_INCLUDED

#include <sstream>
#include <string>

#include "engine.h"
#include "types.h"
#include "search.h" 

namespace Stockfish {

class Position;

class UCIEngine {
   public:
    UCIEngine(int argc, char* argv[]);

    void loop();

    static std::string move(Move m);
    static Move to_move(const Position& pos, const std::string& str);
    static std::string format_score(Value v);

   private:
    Engine engine;
    int    argc;
    char** argv;

    void position(std::istringstream& is);
    void go(std::istringstream& is);
    void setoption(std::istringstream& is);
    
    Search::LimitsType parse_limits(std::istringstream& is);
};

} // namespace Stockfish

#endif // UCI_H_INCLUDED