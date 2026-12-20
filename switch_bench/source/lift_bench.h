#pragma once
typedef struct { int ok, pages, mismatch_words; double us_per_call; char info[160]; } lift_result;
void lift_bench_run(lift_result *r);
