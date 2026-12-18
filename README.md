# Knapsack Project

Experimental study of the **0/1 Knapsack** and **Fractional Knapsack** problems in C++, featuring streaming CSV dataset parsing, time/memory guards, solution reconstruction, and automated validation.

## Implemented Algorithms

**Part I — 0/1 Knapsack (Exact)**
- `dfs_rec`: Recursive Depth-First Search — $O(2^n)$ time, $O(n)$ space
- `dfs_iter`: Iterative Depth-First Search (explicit stack) — $O(2^n)$ time, $O(n)$ space
- `bfs`: Iterative Breadth-First Search — $O(n \cdot 2^n)$ time and space
- `dp_td`: Top-Down Dynamic Programming (memoization) — $O(nW)$ time and space
- `dp_bu`: Bottom-Up Dynamic Programming (tabulation) — $\Theta(nW)$ time and space

**Part II — Fractional Knapsack (Greedy)**
- `greedy_val`: Sort by highest profit — $\Theta(n \log n)$
- `greedy_wt`: Sort by lowest weight — $\Theta(n \log n)$
- `greedy_ratio`: Sort by highest profit-to-weight ratio (optimal) — $\Theta(n \log n)$

## Project Structure

- `main.cpp` — Solvers, streaming CSV reader, validator, and CLI benchmark runner
- `CMakeLists.txt` — CMake build configuration
- `run_benchmarks.ps1` — PowerShell script to run the full benchmark suite (`n = 10` to `10000`)
- `plot_results.py` — Generates summary tables and comparison charts from benchmark CSVs
- `results/` — Benchmark CSV outputs, summary tables, and generated charts
- `Rapport-Knapsack.docx` — Full experimental report


