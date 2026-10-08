# generate_training_data

`generate_training_data` command allows generation of training data from self-play in a manner that suits training better than traditional games. It introduces random moves to diversify openings, and fixed depth evaluation.

As all commands in stockfish_4pc `generate_training_data` can be invoked either from command line (as `stockfish_4pc.exe generate_training_data ...`, but this is not recommended because it's not possible to specify UCI options before `generate_training_data` executes) or in the interactive prompt.

It is recommended to set the `PruneAtShallowDepth` UCI option to `false` as it will increase the quality of fixed depth searches.

It is recommended to keep the `EnableTranspositionTable` UCI option at the default `true` value as it will make the generation process faster without noticably harming the uniformity of the data.

`generate_training_data` takes named parameters in the form of `generate_training_data param_1_name param_1_value param_2_name param_2_value ...`.

Currently the following options are available:

`set_recommended_uci_options` - this is a modifier not a parameter, no value follows it. If specified then some UCI options are set to recommended values.

`depth` - sets minimum and maximum depth of evaluation of each position. Default: 3.

`min_depth` - minimum depth of evaluation of each position. If not specified then the same as `depth`.

`max_depth` - maximum depth of evaluation of each position. If not specified then the same as `depth`.

`nodes` - the number of nodes to use for evaluation of each position. This number is multiplied by the number of PVs of the current search. This does NOT override the `depth`, `min_depth` and `max_depth` options. If specified then whichever of depth or nodes limit is reached first applies. The iteration of the search in progress is completed, so a search takes about twice as many nodes on average.

`count` - the number of training data entries to generate. 1 entry == 1 position. If both `count` and `max_time_*` are specified the data generation process will end when any of conditions is fullfilled. Default: 8000000000 (8B).

`max_time_seconds`, `max_time_minutes`, `max_time_hours` - specifies the maximum runtime for the data generation. The data generation will NOT be interrupted while a self-play game is in progress. If both `count` and `max_time_*` are specified the data generation process will end when any of conditions is fullfilled. Default: \~250 years.

`output_file_name` - the name of the file to output to. If the extension is not present or doesn't match the selected training data format the right extension will be appened. If the file already exists the training data is appended to it. Default: training_data

`eval_limit` - evaluations with higher absolute value than this will not be written and will terminate a self-play game. Should not exceed 10000 which is VALUE_KNOWN_WIN, but is only hardcapped at the lowest mate score (31754), as mate scores are not accepted by the trainer. Default: 3000

`random_move_min_ply` - the minimal ply at which a random move may be executed instead of a move chosen by search. Default: 1.

`random_move_max_ply` - the maximal ply at which a random move may be executed instead of a move chosen by search. Default: 24.

`random_move_count` - maximum number of random moves in a single self-play game. Default: 5.

`random_move_like_apery` - either 0 or 1. If 1 then random king moves will be followed by a random king move from the opponent whenever possible with 50% probability. Default: 0.

`random_multi_pv` - the number of PVs used for determining the random move. If not specified then a truly random move will be chosen. If specified then a multiPV search will be performed the random move will be one of the moves chosen by the search.

`random_multi_pv_diff` - Makes the multiPV random move selection consider only moves that are at most `random_multi_pv_diff` worse than the best move. Default: 32000 (all multiPV moves).

`random_multi_pv_depth` - the depth to use for multiPV search for random move. Default: `max_depth`.

`random_multi_pv_nodes` - the maximum number of nodes for a multiPV search for random move. Default: `nodes`.

`random_move_max_score` - keeps the openings balanced, like the guided openings of match.py. Until `random_move_max_ply` the evaluation must stay within `random_move_max_score` in absolute value, otherwise the self-play game is discarded, and the multiPV random move selection considers only moves within it. With small values most games are discarded and the generation becomes slow. 0 disables it. Default: 0.

`write_min_ply` - minimum ply for which the training data entry will be emitted. Default: 16.

`write_max_ply` - maximum ply for which the training data entry will be emitted. Default: 400.

`book` - a path to an opening book to use for the starting positions. Currently only .epd format is supported, with one 4-player FEN per line. If not specified then the starting position is always the standard 4-player chess starting position.

`save_every` - the number of training data entries per file. If not specified then there will be always one file. If specified there may be more than one file generated (each but the last having at least `save_every` training data entries, which is at least 200000) and each file will have a unique number attached.

`random_file_name` - either 0 or 1. If 1 then a random number is attached to `output_file_name`. Default: 0.

`keep_draws` - either 0 or 1. If 1 then training data from drawn games will be emitted too. Default: 1.

`adjudicate_draws_by_score` - either 0 or 1. If 1 then drawn games will be adjudicated when the score remains 0 for at least 8 plies after ply 80. Default: 1.

`adjudicate_draws_by_insufficient_material` - either 0 or 1. If 1 then positions where only the four kings are left will be adjudicated as draws. Default: 1.

`data_format` - format of the training data to use. Only `bin` is supported. Default: `bin`.

`seed` - seed for the PRNG. Can be either a number or a string. If it's a string then its hash will be used. If not specified then the current time will be used. The number 0 is not a valid seed.

## Example

```
uci
setoption name Threads value X
setoption name Hash value Y
isready
generate_training_data set_recommended_uci_options depth A count B keep_draws 1 eval_limit 32000 output_file_name training_data
```

- `A` is the searched depth per move, or how far the engine looks forward.
- `B` is the amount of positions generated.

You will also need validation data that is used for loss calculation. It is generated in the same way as training data, with a different seed and usually no more than 1 million positions, for example with `output_file_name validation_data`. Both files can be passed to the trainer directly, as in `python train.py training_data.bin --validation-datasets validation_data.bin`.

The following generates training data like the `--nnue-data-seeds` mode of match.py: openings of 8 plies chosen among the 3 best moves with evaluations within 250, starting from the positions of an opening book (a FEN file with the .epd extension), and games played to the end with searches of about 10000 nodes.

```
generate_training_data book fens.epd depth 30 nodes 5000 random_move_min_ply 1 random_move_max_ply 8 random_move_count 8 random_multi_pv 3 random_multi_pv_nodes 2000 random_move_max_score 250 write_min_ply 8 write_max_ply 1000 eval_limit 32000 seed 1
```

## Four-player specifics

The format of the training data is described [here](bin.md). The result of a position is the result of the game for the team of the side to move, and the score is the search score in internal units from the point of view of the side to move.

A game ends when a king is captured, when the player to move is checkmated (the team of that player loses) or stalemated (a draw), by the fifty-move rule, which is 200 plies for four players, and by threefold repetition. Mate scores always end a game by `eval_limit`, so every written position has all four kings and a score that is not a mate score.

The ply of a position is counted from the start of the self-play game, which is the starting position or a position of the book.

The header of the training data file is updated whenever training data is written, so the file stays usable when the generation is interrupted. Training data that was not completely written is discarded when the generation continues with the same file.
