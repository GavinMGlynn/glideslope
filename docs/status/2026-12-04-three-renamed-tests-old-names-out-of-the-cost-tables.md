# Three renamed tests' old names out of the cost tables

Nightly 47175116817 warned, on every multi-process shard, that three tests in
`tests/ci_costs/linux-debug.txt` are no longer tests of linux-debug. Each was
renamed and its new name was already measured in every table, so the old
lines only sat there:

- `the_c182s_corner_landings_are_flown_in_seven_of_the_nine_winds_and_only_the_two_named_are_left_out`,
  now `the_c182s_corner_landings_are_flown_in_every_one_of_the_nine_winds`;
- `the_f22a_glides_round_its_tightest_orbit_at_225_kt_without_stalling`, now
  `..._from_225_to_230_kt_without_stalling`;
- `the_servers_ai_j3cub_on_final_at_its_models_own_weight_is_landed_at_the_approach_speed_for_it`,
  whose test is gone.

They are taken out of the six tables that held them (linux-debug,
linux-release, macos-release, windows-clang, windows-debug, windows-release),
each with a header line saying so. macOS debug's table did not hold them.

**Verification**: no test runs differently (the costs only deal shards, and a
name that is not a test is never dealt); the full run's shard checks pass, and
the next nightly's annotations no longer name these three.
