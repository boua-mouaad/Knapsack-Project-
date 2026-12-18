import glob
import os
import pandas as pd
import matplotlib.pyplot as plt

os.makedirs("results/charts", exist_ok=True)
os.makedirs("results/tables", exist_ok=True)

files = sorted(glob.glob("results/results_n*.csv"))
if not files:
    raise SystemExit("Aucun fichier results/results_n*.csv trouve.")

df = pd.concat((pd.read_csv(f) for f in files), ignore_index=True)

# 1. Verifications automatiques
print("=== VERIFICATION GLOBALE ===")
print(f"Lignes totales : {len(df)} | Solutions invalides : {(df['valid'] == 0).sum()}")

print("\nRepartition des statuts par algorithme :")
status_tbl = df.pivot_table(index="algorithm", columns="status", values="instance_id", aggfunc="count", fill_value=0)
print(status_tbl)
status_tbl.to_csv("results/tables/status_summary.csv")

zo = df[(df["algorithm"].isin(["dfs_rec", "dfs_iter", "bfs", "dp_td", "dp_bu"])) & (df["status"] == "OK")]
mismatch = zo.groupby("instance_id")["value"].nunique()
print(f"\nInstances 0/1 avec divergence entre algos : {(mismatch > 1).sum()}")

# Tableaux recapitulatifs (runs OK)
ok = df[df["status"] == "OK"].copy()
ok["peak_mem_mb"] = ok["peak_mem_bytes"] / (1024 * 1024)

time_tbl = ok.pivot_table(index="n", columns="algorithm", values="avg_time_ms", aggfunc="mean")
mem_tbl = ok.pivot_table(index="n", columns="algorithm", values="peak_mem_mb", aggfunc="mean")
time_tbl.to_csv("results/tables/avg_time_ms_by_n.csv")
mem_tbl.to_csv("results/tables/avg_mem_mb_by_n.csv")

print("\nTemps moyen (ms) par taille n (runs OK) :")
print(time_tbl.round(3).to_string())

plt.rcParams.update({"figure.dpi": 150, "axes.grid": True, "grid.alpha": 0.3})

# --- GRAPHE 1 : Recherche exhaustive (DFS rec, DFS iter, BFS) ---
fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(11, 4.5))
ex_algos = [("dfs_rec", "DFS Recursif"), ("dfs_iter", "DFS Iteratif"), ("bfs", "BFS Iteratif")]

for col, label in ex_algos:
    sub = ok[ok["algorithm"] == col].groupby("n")[["avg_time_ms", "peak_mem_mb"]].mean()
    if not sub.empty:
        ax1.plot(sub.index, sub["avg_time_ms"], marker="o", label=label)
        ax2.plot(sub.index, sub["peak_mem_mb"], marker="s", label=label)

ax1.set_title("Recherche exhaustive : Temps d'execution")
ax1.set_xlabel("Nombre d'objets (n)")
ax1.set_ylabel("Temps moyen (ms)")
ax1.set_yscale("log")
ax1.legend()

ax2.set_title("Recherche exhaustive : Consommation memoire")
ax2.set_xlabel("Nombre d'objets (n)")
ax2.set_ylabel("Memoire pic moyenne (Mo)")
ax2.set_yscale("log")
ax2.legend()

plt.tight_layout()
plt.savefig("results/charts/1_exhaustive_comparison.png")
plt.close()

# --- GRAPHE 2 : Programmation Dynamique (Top-Down vs Bottom-Up) ---
fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(11, 4.5))
dp_algos = [("dp_td", "DP Top-Down (Memoisation)"), ("dp_bu", "DP Bottom-Up (Tabulation)")]

for col, label in dp_algos:
    sub = ok[ok["algorithm"] == col].groupby("n")["avg_time_ms"].mean()
    if not sub.empty:
        ax1.plot(sub.index, sub.values, marker="o", label=label)

ax1.set_title("DP Top-Down vs Bottom-Up selon n")
ax1.set_xlabel("Nombre d'objets (n)")
ax1.set_ylabel("Temps moyen (ms)")
ax1.set_xscale("log")
ax1.set_yscale("log")
ax1.legend()

dp_ok = ok[ok["algorithm"].isin(["dp_td", "dp_bu"])]
target_n = 400 if 400 in dp_ok["n"].values else dp_ok["n"].max()
sub_n = dp_ok[dp_ok["n"] == target_n]
for col, label in dp_algos:
    s = sub_n[sub_n["algorithm"] == col].sort_values("capacity")
    if not s.empty:
        ax2.scatter(s["capacity"], s["avg_time_ms"], s=25, alpha=0.8, label=label)

ax2.set_title(f"Impact de la capacite W sur le temps DP (n={target_n})")
ax2.set_xlabel("Capacite du sac (W)")
ax2.set_ylabel("Temps moyen (ms)")
ax2.legend()

plt.tight_layout()
plt.savefig("results/charts/2_dp_comparison.png")
plt.close()

# --- GRAPHE 3 : Recherche exhaustive vs Programmation Dynamique ---
fig, ax = plt.subplots(figsize=(7.5, 4.8))
for col, label in [
    ("dfs_rec", "DFS Recursif"),
    ("dfs_iter", "DFS Iteratif"),
    ("bfs", "BFS Iteratif"),
    ("dp_td", "DP Top-Down"),
    ("dp_bu", "DP Bottom-Up"),
]:
    sub = ok[(ok["algorithm"] == col) & (ok["n"] <= 1000)].groupby("n")["avg_time_ms"].mean()
    if not sub.empty:
        ax.plot(sub.index, sub.values, marker="o", label=label)

ax.set_title("Recherche Exhaustive vs Programmation Dynamique")
ax.set_xlabel("Nombre d'objets (n)")
ax.set_ylabel("Temps moyen (ms) - echelle log")
ax.set_xscale("log")
ax.set_yscale("log")
ax.legend()

plt.tight_layout()
plt.savefig("results/charts/3_exhaustive_vs_dp.png")
plt.close()

# --- GRAPHE 4 : Fractional Knapsack (Temps + Qualite des 3 strategies) ---
fr = ok[ok["algorithm"].isin(["greedy_val", "greedy_wt", "greedy_ratio"])].copy()
piv_val = fr.pivot_table(index=["instance_id", "family", "n"], columns="algorithm", values="value").reset_index()
piv_val["gap_val_pct"] = 100.0 * (piv_val["greedy_ratio"] - piv_val["greedy_val"]) / piv_val["greedy_ratio"]
piv_val["gap_wt_pct"]  = 100.0 * (piv_val["greedy_ratio"] - piv_val["greedy_wt"]) / piv_val["greedy_ratio"]

gap_by_family = piv_val.groupby("family")[["gap_val_pct", "gap_wt_pct"]].mean()
gap_by_family.to_csv("results/tables/greedy_quality_gap_by_family.csv")

print("\nEcart moyen de qualite vs Ratio optimal (%) par famille :")
print(gap_by_family.round(2).to_string())

fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(12, 4.8))
for col, label in [
    ("greedy_val", "Strategie 1 : Valeur max"),
    ("greedy_wt", "Strategie 2 : Poids min"),
    ("greedy_ratio", "Strategie 3 : Ratio v/w max"),
]:
    sub = fr[fr["algorithm"] == col].groupby("n")["avg_time_ms"].mean()
    if not sub.empty:
        ax1.plot(sub.index, sub.values, marker="o", label=label)

ax1.set_title("Fractional Knapsack : Temps d'execution")
ax1.set_xlabel("Nombre d'objets (n)")
ax1.set_ylabel("Temps moyen (ms)")
ax1.set_xscale("log")
ax1.set_yscale("log")
ax1.legend()

gap_by_family.rename(columns={
    "gap_val_pct": "Perte Valeur max (%)",
    "gap_wt_pct": "Perte Poids min (%)"
}).plot(kind="bar", ax=ax2)
ax2.set_title("Ecart de qualite par rapport au Ratio optimal (%)")
ax2.set_xlabel("Famille d'instances")
ax2.set_ylabel("Perte moyenne vs optimal (%)")
ax2.tick_params(axis="x", rotation=40)

plt.tight_layout()
plt.savefig("results/charts/4_fractional_greedy.png")
plt.close()

print("\nTableaux sauvegardes dans results/tables/ et graphiques dans results/charts/.")