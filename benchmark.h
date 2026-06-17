/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Benchmark Header
*/

#ifndef BENCHMARK_H_INCLUDED
#define BENCHMARK_H_INCLUDED

#include <iosfwd>
#include <string>
#include <vector>

namespace Stockfish::Benchmark {

std::vector<std::string> setup_bench(const std::string& currentFen, std::istream& is);

struct BenchmarkSetup {
    int                      ttSize;
    int                      threads;
    std::vector<std::string> commands;
    std::string              originalInvocation;
    std::string              filledInvocation;
};

BenchmarkSetup setup_benchmark(std::istream& is);

}  // namespace Stockfish::Benchmark

#endif  // BENCHMARK_H_INCLUDED