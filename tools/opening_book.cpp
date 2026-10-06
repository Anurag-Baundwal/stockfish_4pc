/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Opening Book Loader for Training Data Generation
*/

#include "opening_book.h"

#include <algorithm>
#include <cassert>
#include <fstream>
#include <iostream>

namespace Stockfish::Tools {

namespace {

// Cleanly trim whitespace and trailing comments from FEN lines
std::string clean_fen_line(const std::string& raw) {
    if (raw.empty())
        return "";

    // If an EPD has semicolon or hash comments, discard after comment marker
    size_t end = raw.find_first_of(";#\r\n");
    std::string s = (end == std::string::npos) ? raw : raw.substr(0, end);

    // Trim trailing spaces
    size_t last = s.find_last_not_of(" \t");
    if (last == std::string::npos)
        return "";

    // Trim leading spaces
    size_t first = s.find_first_not_of(" \t");
    return s.substr(first, last - first + 1);
}

// In-place Fisher-Yates shuffle using Stockfish's 64-bit PRNG
void shuffle_fens(std::vector<std::string>& list, PRNG& prng) {
    if (list.size() <= 1)
        return;

    for (size_t i = list.size() - 1; i > 0; --i)
    {
        size_t j = prng.rand<uint64_t>() % (i + 1);
        std::swap(list[i], list[j]);
    }
}

} // namespace

OpeningBook::OpeningBook(const std::string& file) :
    filename(file),
    currentIndex(0) {}

const std::string& OpeningBook::next_fen() {
    std::lock_guard<std::mutex> lock(bookMutex);
    assert(!fens.empty());

    const std::string& fen = fens[currentIndex++];
    if (currentIndex >= fens.size())
        currentIndex = 0;

    return fen;
}

EpdOpeningBook::EpdOpeningBook(const std::string& file, PRNG& prng) :
    OpeningBook(file) {
    std::ifstream stream(file);
    if (!stream.is_open())
    {
        std::cerr << "WARNING: Could not open opening book file: " << file << std::endl;
        return;
    }

    std::string line;
    while (std::getline(stream, line))
    {
        std::string cleaned = clean_fen_line(line);
        if (!cleaned.empty())
            fens.emplace_back(std::move(cleaned));
    }

    if (!fens.empty())
        shuffle_fens(fens, prng);
}

std::unique_ptr<OpeningBook> open_opening_book(const std::string& filename, PRNG& prng) {
    if (filename.empty())
        return nullptr;

    auto book = std::make_unique<EpdOpeningBook>(filename, prng);
    if (book->size() == 0)
        return nullptr;

    return book;
}

} // namespace Stockfish::Tools
