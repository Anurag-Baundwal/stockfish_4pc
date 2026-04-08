/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Copyright (C) 2004-2026 The Stockfish developers (see AUTHORS file)

  Stockfish is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  Stockfish is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef UCI_H_INCLUDED
#define UCI_H_INCLUDED

#include <sstream>
#include <string>

#include "engine.h"
#include "types.h"

namespace Stockfish {

class Position;

class UCIEngine {
   public:
    UCIEngine(int argc, char* argv[]);

    void loop();

    static std::string move(Move m);
    static Move to_move(const Position& pos, const std::string& str);

   private:
    Engine engine;
    int    argc;
    char** argv;

    void position(std::istringstream& is);
    void go(std::istringstream& is);
    void setoption(std::istringstream& is);
};

} // namespace Stockfish

#endif // UCI_H_INCLUDED