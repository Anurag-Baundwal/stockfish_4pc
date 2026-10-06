/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Opening Book Loader for Training Data Generation
*/

#ifndef TOOLS_OPENING_BOOK_H_INCLUDED
#define TOOLS_OPENING_BOOK_H_INCLUDED

#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../misc.h"

namespace Stockfish::Tools {

class OpeningBook {
   public:
    explicit OpeningBook(const std::string& filename);
    virtual ~OpeningBook() = default;

    OpeningBook(const OpeningBook&) = delete;
    OpeningBook& operator=(const OpeningBook&) = delete;

    // Thread-safely returns the next starting FEN string
    const std::string& next_fen();

    std::size_t        size() const { return fens.size(); }
    const std::string& get_filename() const { return filename; }

   protected:
    std::string              filename;
    std::vector<std::string> fens;
    std::size_t              currentIndex;
    std::mutex               bookMutex;
};

class EpdOpeningBook : public OpeningBook {
   public:
    EpdOpeningBook(const std::string& filename, PRNG& prng);
};

// Opens an opening book file (.epd or text file).
// Returns nullptr if the file cannot be opened or contains no positions.
std::unique_ptr<OpeningBook> open_opening_book(const std::string& filename, PRNG& prng);

} // namespace Stockfish::Tools

#endif // TOOLS_OPENING_BOOK_H_INCLUDED
