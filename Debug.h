#pragma once

// Runtime toggle for verbose debug output: debug prints, profiling timings, and the layout-engine
// detail dumps (in-degrees, layer assignment, dummy-node insertion). Off by default; enabled with
// the --debug command-line argument. Shared across translation units (defined once in main.cpp).
extern bool gDebugEnabled;
