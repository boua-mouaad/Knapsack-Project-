/**
 * ============================================================================
 *  Étude expérimentale des problèmes du Sac à Dos 0/1 et Fractionnaire
 *  - Partie I  (0/1 Knapsack)        : DFS récursif, DFS itératif, BFS itératif,
 *                                      DP Top-Down (mémoïsation), DP Bottom-Up (tabulation)
 *  - Partie II (Fractional Knapsack) : Glouton Valeur max, Poids min, Ratio v/w max
 *  - Infrastructure                  : Lecture CSV en streaming, garde-fous temps/mémoire,
 *                                      reconstruction et validation des solutions.
 * ============================================================================
 */

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <queue>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace std;

// ============================================================================
// 1. STRUCTURES DE DONNÉES & LIMITES D'EXÉCUTION
// ============================================================================

/** Représente un objet individuel issu du fichier items_*.csv. */
struct Item {
    int32_t index;   // Identifiant 1-based de l'objet dans le dataset (item_index)
    int32_t weight;  // Poids entier positif w_i
    int32_t profit;  // Valeur entière positive v_i
};

/** Représente une instance complète du problème (métadonnées + liste d'objets). */
struct Instance {
    string id;             // Identifiant unique de l'instance (ex: KB000001)
    string family;         // Famille structurelle (ex: uncorrelated, small_capacity)
    int32_t n = 0;         // Nombre d'objets
    int32_t replicate = 0; // Numéro du réplicat au sein de la famille
    int64_t capacity = 0;  // Capacité maximale W du sac (64 bits pour les grandes capacités)
    vector<Item> items;    // Ensemble des n objets de l'instance
};

/** Statut de terminaison d'un solveur sur une instance donnée. */
enum class RunStatus {
    OK,            // Exécution terminée normalement dans les limites
    TIMEOUT,       // Interrompue car la durée maximale autorisée a été dépassée
    OUT_OF_MEMORY  // Interrompue ou évitée car le plafond mémoire serait dépassé
};

/** Convertit un statut d'exécution en chaîne lisible pour le CSV et la console. */
string status_to_string(RunStatus s) {
    switch (s) {
        case RunStatus::OK:            return "OK";
        case RunStatus::TIMEOUT:       return "TIMEOUT";
        case RunStatus::OUT_OF_MEMORY: return "OUT_OF_MEMORY";
    }
    return "UNKNOWN";
}

/** Résultat retourné par les solveurs exacts du Sac à Dos 0/1. */
struct ZeroOneResult {
    RunStatus status = RunStatus::OK;
    int64_t optimal_value = 0;        // Valeur totale maximale trouvée
    int64_t total_weight = 0;         // Poids cumulé des objets sélectionnés
    vector<int32_t> selected_indices; // Liste des item_index retenus (solution reconstruite)
    size_t peak_mem_bytes = 0;        // Estimation du pic mémoire utilisé (en octets)
};

/** Couple (objet, fraction) utilisé pour représenter une solution fractionnaire. */
struct FractionalSelection {
    int32_t item_index;
    double fraction; // Proportion prise de l'objet, strictement dans ]0.0, 1.0]
};

/** Résultat retourné par les stratégies gloutonnes du Sac à Dos Fractionnaire. */
struct FractionalResult {
    RunStatus status = RunStatus::OK;
    double total_value = 0.0;               // Valeur totale atteinte
    double total_weight = 0.0;              // Poids total embarqué
    vector<FractionalSelection> selections; // Objets pris intégralement ou partiellement
    size_t peak_mem_bytes = 0;              // Pic mémoire utilisé (en octets)
};

/** Garde-fous globaux appliqués à chaque exécution d'algorithme. */
struct ExecLimits {
    double timeout_ms = 5000.0;                          // Timeout par run (5 s par défaut)
    size_t max_memory_bytes = 1024ULL * 1024ULL * 1024ULL; // Plafond mémoire (1 Go par défaut)
};

/**
 * Horloge monotone mesurant le temps écoulé depuis le début d'un run.
 * Utilise steady_clock pour éviter toute dérive liée aux ajustements d'heure système.
 */
class TimeGuard {
public:
    explicit TimeGuard(double timeout_ms)
        : start_(chrono::steady_clock::now()),
          limit_ns_(static_cast<int64_t>(timeout_ms * 1e6)) {}

    /** Renvoie true si le délai maximal imparti est atteint ou dépassé. */
    bool expired() const {
        auto elapsed = chrono::steady_clock::now() - start_;
        return chrono::duration_cast<chrono::nanoseconds>(elapsed).count() >= limit_ns_;
    }

private:
    chrono::steady_clock::time_point start_;
    int64_t limit_ns_;
};

// ============================================================================
// 2. LECTURE EN STREAMING DES DATASETS CSV (instances + items)
// ============================================================================

/**
 * Lecteur séquentiel synchronisé sur la paire (instances_n*.csv, items_n*.csv).
 * Charge une seule instance à la fois en mémoire pour traiter des fichiers
 * volumineux (ex: ~200 Mo pour n = 10000) sans saturer la RAM.
 */
class DatasetStream {
public:
    DatasetStream(const string& instances_path, const string& items_path)
        : inst_file_(instances_path), items_file_(items_path) {
        if (!inst_file_.is_open()) {
            throw runtime_error("Impossible d'ouvrir le fichier : " + instances_path);
        }
        if (!items_file_.is_open()) {
            throw runtime_error("Impossible d'ouvrir le fichier : " + items_path);
        }
        // Ignore la ligne d'en-tête de chacun des deux fichiers CSV
        string header;
        getline(inst_file_, header);  // instance_id,family,n,replicate,capacity
        getline(items_file_, header); // instance_id,item_index,weight,profit
    }

    /**
     * Lit l'instance suivante et ses n objets associés dans `out`.
     * Retourne false lorsque la fin du fichier d'instances est atteinte.
     */
    bool next(Instance& out) {
        string line;
        if (!getline(inst_file_, line)) {
            return false;
        }
        // Supprime les retours chariot Windows/Unix (\r, \n) en fin de ligne
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
            line.pop_back();
        }
        if (line.empty()) {
            return false;
        }

        // Extraction directe des 5 champs par recherche de virgules (plus rapide que stringstream)
        out = Instance{};
        size_t p1 = line.find(',');
        size_t p2 = line.find(',', p1 + 1);
        size_t p3 = line.find(',', p2 + 1);
        size_t p4 = line.find(',', p3 + 1);

        out.id        = line.substr(0, p1);
        out.family    = line.substr(p1 + 1, p2 - p1 - 1);
        out.n         = stoi(line.substr(p2 + 1, p3 - p2 - 1));
        out.replicate = stoi(line.substr(p3 + 1, p4 - p3 - 1));
        out.capacity  = stoll(line.substr(p4 + 1));
        out.items.reserve(static_cast<size_t>(out.n));

        // Lecture groupée des objets appartenant à out.id (fichiers triés par instance_id)
        while (true) {
            string item_line;
            // Réutilise d'abord une éventuelle ligne déjà lue lors de l'instance précédente
            if (has_pending_) {
                item_line = move(pending_line_);
                has_pending_ = false;
            } else {
                if (!getline(items_file_, item_line)) {
                    break;
                }
                while (!item_line.empty() && (item_line.back() == '\r' || item_line.back() == '\n')) {
                    item_line.pop_back();
                }
                if (item_line.empty()) {
                    continue;
                }
            }

            // Si l'instance_id change, on met la ligne en tampon pour le prochain appel à next()
            size_t c1 = item_line.find(',');
            if (item_line.compare(0, c1, out.id) != 0) {
                pending_line_ = move(item_line);
                has_pending_ = true;
                break;
            }

            // Parse : instance_id,item_index,weight,profit
            size_t c2 = item_line.find(',', c1 + 1);
            size_t c3 = item_line.find(',', c2 + 1);

            Item it;
            it.index  = stoi(item_line.substr(c1 + 1, c2 - c1 - 1));
            it.weight = stoi(item_line.substr(c2 + 1, c3 - c2 - 1));
            it.profit = stoi(item_line.substr(c3 + 1));
            out.items.push_back(it);
        }

        return true;
    }

private:
    ifstream inst_file_;
    ifstream items_file_;
    string pending_line_;       // Tampon lookahead d'une ligne pour items_file_
    bool has_pending_ = false;  // Indique si pending_line_ contient une ligne non consommée
};

// ============================================================================
// 3. PARTIE I - 0/1 KNAPSACK : RECHERCHE EXHAUSTIVE (DFS REC, DFS ITER, BFS)
// ============================================================================

// --- 3A. DFS Récursif ---
/**
 * Contexte partagé durant l'exploration DFS récursive.
 * Permet d'éviter de passer un grand nombre de paramètres sur la pile d'appels.
 */
struct DFSRecContext {
    const Instance& inst;
    const TimeGuard& guard;
    int64_t best_val = 0;
    int64_t best_weight = 0;
    vector<uint8_t> current_taken; // Vecteur de décision courant (modifié sur place / backtracking)
    vector<uint8_t> best_taken;    // Copie de la meilleure configuration trouvée
    uint64_t nodes = 0;            // Compteur de nœuds visités (cadence la vérification du timeout)
    bool timed_out = false;

    DFSRecContext(const Instance& in, const TimeGuard& g)
        : inst(in), guard(g), current_taken(in.n, 0), best_taken(in.n, 0) {}

    /** Explore récursivement l'arbre binaire à partir de l'objet `idx`. */
    void explore(int idx, int64_t cur_w, int64_t cur_v) {
        if (timed_out) return;
        // Vérifie le timeout tous les 4096 nœuds (masque binaire peu coûteux) pour limiter les appels système
        if ((++nodes & 4095ULL) == 0 && guard.expired()) {
            timed_out = true;
            return;
        }

        // Cas de base : feuille atteinte (décision prise pour tous les objets)
        if (idx == inst.n) {
            if (cur_v > best_val) {
                best_val = cur_v;
                best_weight = cur_w;
                best_taken = current_taken;
            }
            return;
        }

        // Branche 1 : Exclure l'objet idx
        current_taken[idx] = 0;
        explore(idx + 1, cur_w, cur_v);

        // Branche 2 : Inclure l'objet idx (élagage élémentaire si la capacité W est dépassée)
        int64_t next_w = cur_w + inst.items[idx].weight;
        if (next_w <= inst.capacity) {
            current_taken[idx] = 1;
            explore(idx + 1, next_w, cur_v + inst.items[idx].profit);
            current_taken[idx] = 0; // Restauration au retour arrière (backtracking)
        }
    }
};

/**
 * Résout le 0/1 Knapsack par recherche exhaustive en profondeur récursive.
 * Complexité : Temps O(2^n), Espace O(n) (pile d'appels + vecteurs binaires).
 */
ZeroOneResult solve_dfs_recursive(const Instance& inst, const ExecLimits& limits) {
    TimeGuard guard(limits.timeout_ms);
    DFSRecContext ctx(inst, guard);
    ctx.explore(0, 0, 0);

    ZeroOneResult res;
    // Estimation de la mémoire pic : ~64 octets par cadre de pile d'appels + 2 vecteurs de taille n
    res.peak_mem_bytes = static_cast<size_t>(inst.n + 1) * 64ULL
                       + 2ULL * static_cast<size_t>(inst.n) * sizeof(uint8_t);
    if (ctx.timed_out) {
        res.status = RunStatus::TIMEOUT;
        return res;
    }

    res.optimal_value = ctx.best_val;
    res.total_weight = ctx.best_weight;
    for (int i = 0; i < inst.n; ++i) {
        if (ctx.best_taken[i]) {
            res.selected_indices.push_back(inst.items[i].index);
        }
    }
    return res;
}

// --- 3B. DFS Itératif (pile explicite simulant exactement le DFS récursif) ---
/** Cadre stocké sur la pile explicite pour émuler un appel récursif DFS. */
struct DFSFrame {
    int idx;        // Profondeur courante (indice de l'objet considéré)
    int64_t weight; // Poids cumulé jusqu'à idx - 1
    int64_t value;  // Valeur cumulée jusqu'à idx - 1
    uint8_t stage;  // Automate d'état : 0 = exclure, 1 = inclure, 2 = backtracking/dépilement
};

/**
 * Résout le 0/1 Knapsack par parcours en profondeur itératif avec pile explicite.
 * Évite tout risque de débordement de la pile système (stack overflow).
 * Complexité : Temps O(2^n), Espace O(n).
 */
ZeroOneResult solve_dfs_iterative(const Instance& inst, const ExecLimits& limits) {
    TimeGuard guard(limits.timeout_ms);
    ZeroOneResult res;

    vector<DFSFrame> st;
    st.reserve(static_cast<size_t>(inst.n) + 1); // Évite les réallocations pendant la descente
    st.push_back({0, 0, 0, 0});

    vector<uint8_t> current_taken(inst.n, 0);
    vector<uint8_t> best_taken(inst.n, 0);
    int64_t best_val = 0;
    int64_t best_weight = 0;
    size_t max_stack = 1;
    uint64_t nodes = 0;

    while (!st.empty()) {
        // Contrôle périodique du timeout tous les 4096 nœuds
        if ((++nodes & 4095ULL) == 0 && guard.expired()) {
            res.status = RunStatus::TIMEOUT;
            res.peak_mem_bytes = max_stack * sizeof(DFSFrame)
                               + 2ULL * static_cast<size_t>(inst.n) * sizeof(uint8_t);
            return res;
        }

        DFSFrame& f = st.back();
        // Feuille atteinte : mise à jour de l'optimum si amélioration
        if (f.idx == inst.n) {
            if (f.value > best_val) {
                best_val = f.value;
                best_weight = f.weight;
                best_taken = current_taken;
            }
            st.pop_back();
            continue;
        }

        if (f.stage == 0) {
            // Étape 0 : explorer la branche d'exclusion de l'objet f.idx
            f.stage = 1;
            current_taken[f.idx] = 0;
            // Copie des champs locaux avant push_back (qui pourrait invalider la référence `f`)
            int next_idx = f.idx + 1;
            int64_t w = f.weight;
            int64_t v = f.value;
            st.push_back({next_idx, w, v, 0});
            max_stack = max(max_stack, st.size());
        } else if (f.stage == 1) {
            // Étape 1 : explorer la branche d'inclusion si la capacité est respectée
            f.stage = 2;
            int64_t next_w = f.weight + inst.items[f.idx].weight;
            if (next_w <= inst.capacity) {
                current_taken[f.idx] = 1;
                int next_idx = f.idx + 1;
                int64_t next_v = f.value + inst.items[f.idx].profit;
                st.push_back({next_idx, next_w, next_v, 0});
                max_stack = max(max_stack, st.size());
            }
        } else {
            // Étape 2 : les deux sous-arbres ont été explorés, retour arrière
            current_taken[f.idx] = 0;
            st.pop_back();
        }
    }

    res.optimal_value = best_val;
    res.total_weight = best_weight;
    res.peak_mem_bytes = max_stack * sizeof(DFSFrame)
                       + 2ULL * static_cast<size_t>(inst.n) * sizeof(uint8_t);
    for (int i = 0; i < inst.n; ++i) {
        if (best_taken[i]) {
            res.selected_indices.push_back(inst.items[i].index);
        }
    }
    return res;
}

// --- 3C. BFS Itératif (exploration niveau par niveau avec une file) ---
/** Nœud de l'arbre stocké dans la file FIFO du parcours en largeur. */
struct BFSNode {
    int idx;                // Niveau courant dans l'arbre
    int64_t weight;         // Poids cumulé de la combinaison partielle
    int64_t value;          // Valeur cumulée de la combinaison partielle
    vector<int32_t> chosen; // Liste des objets déjà sélectionnés sur ce chemin
};

/**
 * Résout le 0/1 Knapsack par parcours en largeur itératif (file FIFO).
 * Suit dynamiquement l'occupation mémoire pour interrompre proprement en OUT_OF_MEMORY.
 * Complexité : Temps O(n * 2^n), Espace O(n * 2^n) (largeur de frontière + copies de vecteurs).
 */
ZeroOneResult solve_bfs_iterative(const Instance& inst, const ExecLimits& limits) {
    TimeGuard guard(limits.timeout_ms);
    ZeroOneResult res;

    queue<BFSNode> q;
    q.push({0, 0, 0, {}});

    size_t current_mem = sizeof(BFSNode);
    size_t peak_mem = current_mem;
    int64_t best_val = 0;
    int64_t best_weight = 0;
    vector<int32_t> best_chosen;
    uint64_t nodes = 0;

    while (!q.empty()) {
        // Vérification périodique du timeout
        if ((++nodes & 4095ULL) == 0 && guard.expired()) {
            res.status = RunStatus::TIMEOUT;
            res.peak_mem_bytes = peak_mem;
            return res;
        }

        // Extraction du nœud en tête de file et mise à jour de la mémoire courante
        BFSNode cur = move(q.front());
        q.pop();
        current_mem -= sizeof(BFSNode) + cur.chosen.capacity() * sizeof(int32_t);

        // Feuille atteinte : comparaison avec la meilleure solution connue
        if (cur.idx == inst.n) {
            if (cur.value > best_val) {
                best_val = cur.value;
                best_weight = cur.weight;
                best_chosen = move(cur.chosen);
            }
            continue;
        }

        // Enfant 1 : Inclure l'objet cur.idx (nécessite une copie de cur.chosen)
        int64_t next_w = cur.weight + inst.items[cur.idx].weight;
        if (next_w <= inst.capacity) {
            BFSNode inc;
            inc.idx = cur.idx + 1;
            inc.weight = next_w;
            inc.value = cur.value + inst.items[cur.idx].profit;
            inc.chosen.reserve(cur.chosen.size() + 1);
            inc.chosen = cur.chosen;
            inc.chosen.push_back(inst.items[cur.idx].index);

            // Comptabilisation mémoire et déclenchement du garde-fou OOM si nécessaire
            current_mem += sizeof(BFSNode) + inc.chosen.capacity() * sizeof(int32_t);
            peak_mem = max(peak_mem, current_mem);
            if (current_mem > limits.max_memory_bytes) {
                res.status = RunStatus::OUT_OF_MEMORY;
                res.peak_mem_bytes = peak_mem;
                return res;
            }
            q.push(move(inc));
        }

        // Enfant 2 : Exclure l'objet cur.idx (transfère cur.chosen par move sans recopie)
        BFSNode exc;
        exc.idx = cur.idx + 1;
        exc.weight = cur.weight;
        exc.value = cur.value;
        exc.chosen = move(cur.chosen);

        current_mem += sizeof(BFSNode) + exc.chosen.capacity() * sizeof(int32_t);
        peak_mem = max(peak_mem, current_mem);
        if (current_mem > limits.max_memory_bytes) {
            res.status = RunStatus::OUT_OF_MEMORY;
            res.peak_mem_bytes = peak_mem;
            return res;
        }
        q.push(move(exc));
    }

    res.optimal_value = best_val;
    res.total_weight = best_weight;
    res.selected_indices = move(best_chosen);
    res.peak_mem_bytes = peak_mem;
    return res;
}

// ============================================================================
// 4. PARTIE I - 0/1 KNAPSACK : PROGRAMMATION DYNAMIQUE (TOP-DOWN & BOTTOM-UP)
// ============================================================================

/**
 * Reconstruit en O(n) la liste des objets sélectionnés par remontée dans la table DP
 * linéarisée (`dp[i * stride + w]` correspond à DP[i][w], avec stride = W + 1).
 * Un objet i est retenu lorsque la valeur optimale augmente par rapport à la ligne i - 1.
 */
void reconstruct_dp_solution(const Instance& inst,
                             const vector<int32_t>& dp,
                             size_t stride,
                             ZeroOneResult& res) {
    int64_t w = inst.capacity;
    res.total_weight = 0;
    res.selected_indices.clear();

    for (int i = inst.n; i > 0; --i) {
        size_t cur_idx  = static_cast<size_t>(i) * stride + static_cast<size_t>(w);
        size_t prev_idx = static_cast<size_t>(i - 1) * stride + static_cast<size_t>(w);
        if (dp[cur_idx] > dp[prev_idx]) {
            const Item& it = inst.items[i - 1];
            res.selected_indices.push_back(it.index);
            res.total_weight += it.weight;
            w -= it.weight; // Décrémente la capacité résiduelle
        }
    }
    // Remet les indices sélectionnés dans l'ordre croissant d'apparition
    reverse(res.selected_indices.begin(), res.selected_indices.end());
}

// --- 4A. DP Top-Down (Récursif avec Mémoïsation) ---
/** Contexte d'exécution récursif pour la programmation dynamique descendante. */
struct DPTopDownContext {
    const Instance& inst;
    const TimeGuard& guard;
    size_t stride;          // Nombre de colonnes (W + 1) pour l'indexation 1D de la matrice
    vector<int32_t>& memo;  // Table de mémoïsation aplatie (-1 = état non encore calculé)
    uint64_t calls = 0;     // Compteur d'appels pour vérifier le timeout périodiquement
    bool timed_out = false;

    /** Calcule récursivement DP(i, w) en mémorisant chaque sous-problème résolu. */
    int32_t solve(int i, int64_t w) {
        if (i == 0 || w == 0) return 0;
        if (timed_out) return 0;
        // Vérifie le timeout tous les 16 384 appels récursifs
        if ((++calls & 16383ULL) == 0 && guard.expired()) {
            timed_out = true;
            return 0;
        }

        // Retourne directement le résultat s'il figure déjà en cache
        size_t pos = static_cast<size_t>(i) * stride + static_cast<size_t>(w);
        if (memo[pos] != -1) {
            return memo[pos];
        }

        // Relation de récurrence : max(exclure l'objet i, inclure l'objet i si faisable)
        const Item& it = inst.items[i - 1];
        int32_t best = solve(i - 1, w); // Option 1 : exclure l'objet i
        if (it.weight <= w) {
            int32_t take = it.profit + solve(i - 1, w - it.weight); // Option 2 : inclure
            if (take > best) {
                best = take;
            }
        }

        memo[pos] = best;
        return best;
    }
};

/**
 * Résout le 0/1 Knapsack par programmation dynamique Top-Down (mémoïsation).
 * Complexité : Temps O(n * W) (pseudo-polynomial), Espace Theta(n * W) + O(n) pile.
 */
ZeroOneResult solve_dp_top_down(const Instance& inst, const ExecLimits& limits) {
    ZeroOneResult res;
    size_t rows = static_cast<size_t>(inst.n) + 1;
    size_t cols = static_cast<size_t>(inst.capacity) + 1;

    // Garde-fou mémoire avant allocation (division sécurisée évitant tout overflow entier)
    if (cols > 0 && rows > limits.max_memory_bytes / (cols * sizeof(int32_t))) {
        res.status = RunStatus::OUT_OF_MEMORY;
        res.peak_mem_bytes = limits.max_memory_bytes;
        return res;
    }
    size_t table_bytes = rows * cols * sizeof(int32_t);
    size_t stack_bytes = rows * 64ULL; // Estimation de la profondeur maximale de pile récursive
    res.peak_mem_bytes = table_bytes + stack_bytes;
    if (res.peak_mem_bytes > limits.max_memory_bytes) {
        res.status = RunStatus::OUT_OF_MEMORY;
        return res;
    }

    TimeGuard guard(limits.timeout_ms);
    vector<int32_t> memo(rows * cols, -1);
    // Initialisation explicite des cas de base : ligne 0 (0 objet) et colonne 0 (capacité 0)
    for (size_t w = 0; w < cols; ++w) memo[w] = 0;
    for (size_t i = 0; i < rows; ++i) memo[i * cols] = 0;

    DPTopDownContext ctx{inst, guard, cols, memo};
    int32_t opt = ctx.solve(inst.n, inst.capacity);

    if (ctx.timed_out) {
        res.status = RunStatus::TIMEOUT;
        return res;
    }

    res.optimal_value = opt;
    reconstruct_dp_solution(inst, memo, cols, res);
    return res;
}

// --- 4B. DP Bottom-Up (Itératif avec Tabulation) ---
/**
 * Résout le 0/1 Knapsack par programmation dynamique Bottom-Up (tabulation).
 * Parcourt la table de manière strictement contiguë ligne par ligne (excellente localité cache).
 * Complexité : Temps Theta(n * W) (pseudo-polynomial), Espace Theta(n * W).
 */
ZeroOneResult solve_dp_bottom_up(const Instance& inst, const ExecLimits& limits) {
    ZeroOneResult res;
    size_t rows = static_cast<size_t>(inst.n) + 1;
    size_t cols = static_cast<size_t>(inst.capacity) + 1;

    // Vérification préventive du plafond mémoire avant d'allouer le tableau 1D contigu
    if (cols > 0 && rows > limits.max_memory_bytes / (cols * sizeof(int32_t))) {
        res.status = RunStatus::OUT_OF_MEMORY;
        res.peak_mem_bytes = limits.max_memory_bytes;
        return res;
    }
    size_t table_bytes = rows * cols * sizeof(int32_t);
    res.peak_mem_bytes = table_bytes;
    if (table_bytes > limits.max_memory_bytes) {
        res.status = RunStatus::OUT_OF_MEMORY;
        return res;
    }

    TimeGuard guard(limits.timeout_ms);
    vector<int32_t> dp(rows * cols, 0); // Ligne 0 et colonne 0 déjà initialisées à 0

    for (int i = 1; i <= inst.n; ++i) {
        // Test de timeout à chaque nouvelle ligne (surcoût négligeable)
        if (guard.expired()) {
            res.status = RunStatus::TIMEOUT;
            return res;
        }
        const int32_t wi = inst.items[i - 1].weight;
        const int32_t vi = inst.items[i - 1].profit;
        // Pointeurs bruts sur les lignes i-1 et i pour faciliter la vectorisation par le compilateur
        const int32_t* prev = &dp[static_cast<size_t>(i - 1) * cols];
        int32_t* curr       = &dp[static_cast<size_t>(i) * cols];

        // Capacités w < wi : l'objet i ne rentre pas, on recopie directement la ligne précédente
        int64_t limit_w = min<int64_t>(wi, inst.capacity + 1);
        for (int64_t w = 0; w < limit_w; ++w) {
            curr[w] = prev[w];
        }
        // Capacités w >= wi : choix optimal entre exclure et inclure l'objet i
        for (int64_t w = wi; w <= inst.capacity; ++w) {
            int32_t take = vi + prev[w - wi];
            curr[w] = (take > prev[w]) ? take : prev[w];
        }
    }

    res.optimal_value = dp[static_cast<size_t>(inst.n) * cols + static_cast<size_t>(inst.capacity)];
    reconstruct_dp_solution(inst, dp, cols, res);
    return res;
}

// ============================================================================
// 5. PARTIE II - FRACTIONAL KNAPSACK : 3 STRATÉGIES GLOUTONNES
// ============================================================================

/** Critères de tri des trois heuristiques gloutonnes pour la variante fractionnaire. */
enum class GreedyStrategy {
    HIGHEST_VALUE, // Stratégie 1 : valeur (profit) décroissante (sous-optimale en général)
    LOWEST_WEIGHT, // Stratégie 2 : poids croissant (sous-optimale en général)
    HIGHEST_RATIO  // Stratégie 3 : ratio (profit / weight) décroissant (optimale prouvée)
};

/**
 * Résout le Fractional Knapsack selon la stratégie de tri demandée.
 * Complexité : Temps Theta(n log n) (tri) + O(n) (remplissage), Espace O(n).
 */
FractionalResult solve_fractional(const Instance& inst, GreedyStrategy strategy) {
    FractionalResult res;
    vector<Item> sorted = inst.items; // Copie locale pour ne pas altérer l'instance d'origine
    res.peak_mem_bytes = sorted.size() * sizeof(Item);

    // Phase 1 : Tri des objets en O(n log n) selon le critère retenu
    if (strategy == GreedyStrategy::HIGHEST_VALUE) {
        sort(sorted.begin(), sorted.end(), [](const Item& a, const Item& b) {
            if (a.profit != b.profit) return a.profit > b.profit;
            return a.weight < b.weight; // Départage à valeur égale : le plus léger d'abord
        });
    } else if (strategy == GreedyStrategy::LOWEST_WEIGHT) {
        sort(sorted.begin(), sorted.end(), [](const Item& a, const Item& b) {
            if (a.weight != b.weight) return a.weight < b.weight;
            return a.profit > b.profit; // Départage à poids égal : le plus rentable d'abord
        });
    } else {
        sort(sorted.begin(), sorted.end(), [](const Item& a, const Item& b) {
            // Produit croisé en entiers 64 bits : évite toute erreur d'arrondi flottant sur v_a/w_a > v_b/w_b
            int64_t lhs = static_cast<int64_t>(a.profit) * b.weight;
            int64_t rhs = static_cast<int64_t>(b.profit) * a.weight;
            if (lhs != rhs) return lhs > rhs;
            return a.profit > b.profit;
        });
    }

    // Phase 2 : Remplissage glouton linéaire jusqu'à saturation de la capacité W
    double remaining = static_cast<double>(inst.capacity);
    for (const Item& it : sorted) {
        if (remaining <= 0.0) break;

        if (it.weight <= remaining) {
            // L'objet rentre entièrement dans le sac (fraction = 1.0)
            res.selections.push_back({it.index, 1.0});
            res.total_value += static_cast<double>(it.profit);
            res.total_weight += static_cast<double>(it.weight);
            remaining -= static_cast<double>(it.weight);
        } else {
            // L'objet est fractionné pour combler exactement la capacité résiduelle
            double frac = remaining / static_cast<double>(it.weight);
            res.selections.push_back({it.index, frac});
            res.total_value += frac * static_cast<double>(it.profit);
            res.total_weight += remaining;
            remaining = 0.0;
            break;
        }
    }

    return res;
}

// ============================================================================
// 6. VALIDATION INDÉPENDANTE DES SOLUTIONS
// ============================================================================

/**
 * Vérifie la validité d'une solution 0/1 :
 *  - existence et unicité de chaque item_index sélectionné (x_i dans {0, 1}),
 *  - respect de la contrainte de capacité (somme des poids <= W),
 *  - cohérence exacte entre la valeur recalculée et optimal_value.
 */
bool validate_zero_one(const Instance& inst, const ZeroOneResult& res) {
    if (res.status != RunStatus::OK) return true; // Pas de solution à valider en cas de TIMEOUT/OOM
    unordered_map<int32_t, const Item*> by_idx;
    by_idx.reserve(inst.items.size());
    for (const Item& it : inst.items) by_idx[it.index] = &it;

    unordered_set<int32_t> seen;
    int64_t sum_w = 0, sum_v = 0;
    for (int32_t idx : res.selected_indices) {
        if (!by_idx.count(idx) || !seen.insert(idx).second) return false;
        sum_w += by_idx[idx]->weight;
        sum_v += by_idx[idx]->profit;
    }
    return sum_w <= inst.capacity && sum_v == res.optimal_value;
}

/**
 * Vérifie la validité d'une solution fractionnaire (avec tolérances flottantes) :
 *  - unicité des objets et fractions dans ]0, 1],
 *  - respect de la capacité (<= W + 1e-6),
 *  - cohérence entre la valeur recalculée et total_value (écart <= 1e-4).
 */
bool validate_fractional(const Instance& inst, const FractionalResult& res) {
    if (res.status != RunStatus::OK) return true;
    unordered_map<int32_t, const Item*> by_idx;
    by_idx.reserve(inst.items.size());
    for (const Item& it : inst.items) by_idx[it.index] = &it;

    unordered_set<int32_t> seen;
    double sum_w = 0.0, sum_v = 0.0;
    for (const auto& s : res.selections) {
        if (!by_idx.count(s.item_index) || !seen.insert(s.item_index).second) return false;
        if (s.fraction <= 0.0 || s.fraction > 1.0 + 1e-9) return false;
        sum_w += by_idx[s.item_index]->weight * s.fraction;
        sum_v += by_idx[s.item_index]->profit * s.fraction;
    }
    return sum_w <= static_cast<double>(inst.capacity) + 1e-6
        && fabs(sum_v - res.total_value) <= 1e-4;
}

// ============================================================================
// 7. BENCHMARK & MODE DÉMO (SOUTENANCE)
// ============================================================================

/** Découpe une chaîne de jetons séparés par des virgules (ex: liste --algos). */
vector<string> split_csv(const string& s) {
    vector<string> tokens;
    stringstream ss(s);
    string item;
    while (getline(ss, item, ',')) {
        if (!item.empty()) tokens.push_back(item);
    }
    return tokens;
}

/** Affiche la syntaxe d'appel et la documentation des options en ligne de commande. */
void print_usage(const char* prog) {
    cout << "Usage:\n"
         << "  " << prog << " --instances <path> --items <path> [options]\n\n"
         << "Options:\n"
         << "  --algos <list>       Liste separee par virgules (defaut: tous)\n"
         << "                       0/1        : dfs_rec,dfs_iter,bfs,dp_td,dp_bu\n"
         << "                       Fractional : greedy_val,greedy_wt,greedy_ratio\n"
         << "  --family <name>      Filtrer une famille (ex: uncorrelated, small_capacity)\n"
         << "  --max-rep <k>        Nombre max de replicats par famille (defaut: 5)\n"
         << "  --reps <r>           Executions moyennees par instance (defaut: 3)\n"
         << "  --timeout <ms>       Timeout par run en ms (defaut: 5000)\n"
         << "  --mem-mb <mb>        Plafond memoire en Mo (defaut: 1024)\n"
         << "  --out <path>         Fichier CSV de sortie (defaut: results.csv)\n"
         << "  --demo <instance_id> Affiche la solution detaillee d'une instance (soutenance)\n";
}

/**
 * Point d'entrée principal :
 *  - parse les arguments CLI,
 *  - lit les instances en streaming,
 *  - exécute et chronomètre les algorithmes sélectionnés sur `repetitions` runs,
 *  - exporte les métriques au format CSV ou affiche le détail en mode --demo.
 */
int main(int argc, char* argv[]) {
    // Paramètres par défaut de la campagne
    string instances_path;
    string items_path;
    string out_path = "results.csv";
    string family_filter;
    string demo_id;
    vector<string> algos = {
        "dfs_rec", "dfs_iter", "bfs", "dp_td", "dp_bu",
        "greedy_val", "greedy_wt", "greedy_ratio"
    };
    int max_replicates = 5;
    int repetitions = 3;
    ExecLimits limits;

    // Analyse des options de la ligne de commande
    for (int i = 1; i < argc; ++i) {
        string arg = argv[i];
        auto need_val = [&](const string& flag) -> string {
            if (i + 1 >= argc) throw runtime_error("Valeur manquante pour " + flag);
            return argv[++i];
        };
        if (arg == "--instances")      instances_path = need_val(arg);
        else if (arg == "--items")     items_path = need_val(arg);
        else if (arg == "--algos")     algos = split_csv(need_val(arg));
        else if (arg == "--family")    family_filter = need_val(arg);
        else if (arg == "--max-rep")   max_replicates = stoi(need_val(arg));
        else if (arg == "--reps")      repetitions = stoi(need_val(arg));
        else if (arg == "--timeout")   limits.timeout_ms = stod(need_val(arg));
        else if (arg == "--mem-mb")    limits.max_memory_bytes = stoull(need_val(arg)) * 1024ULL * 1024ULL;
        else if (arg == "--out")       out_path = need_val(arg);
        else if (arg == "--demo")      demo_id = need_val(arg);
        else if (arg == "--help" || arg == "-h") { print_usage(argv[0]); return 0; }
        else { cerr << "Option inconnue : " << arg << "\n"; print_usage(argv[0]); return 1; }
    }

    if (instances_path.empty() || items_path.empty()) {
        print_usage(argv[0]);
        return 1;
    }

    try {
        DatasetStream stream(instances_path, items_path);
        ofstream out;
        // En mode benchmark, ouvre le CSV de sortie et écrit son en-tête
        if (demo_id.empty()) {
            out.open(out_path);
            if (!out.is_open()) throw runtime_error("Impossible d'ecrire : " + out_path);
            out << "instance_id,family,n,replicate,capacity,algorithm,status,avg_time_ms,value,peak_mem_bytes,valid\n";
        }

        Instance inst;
        int processed = 0;

        // Boucle principale de traitement des instances en flux continu
        while (stream.next(inst)) {
            // Filtrage selon le mode (instance unique en démo, ou famille/réplicats en benchmark)
            if (!demo_id.empty()) {
                if (inst.id != demo_id) continue;
                cout << "=== Demo Instance " << inst.id << " (" << inst.family
                     << ", n=" << inst.n << ", W=" << inst.capacity << ") ===\n";
            } else {
                if (!family_filter.empty() && inst.family != family_filter) continue;
                if (inst.replicate > max_replicates) continue;
            }

            ++processed;

            // Évaluation séquentielle de chaque algorithme demandé sur l'instance courante
            for (const string& algo : algos) {
                bool is_fractional = (algo == "greedy_val" || algo == "greedy_wt" || algo == "greedy_ratio");
                int runs = demo_id.empty() ? repetitions : 1;

                double total_ms = 0.0;
                RunStatus final_status = RunStatus::OK;
                double final_value = 0.0;
                size_t final_mem = 0;
                bool valid = true;
                ZeroOneResult last_zo;
                FractionalResult last_fr;
                int completed_runs = 0;

                // Moyennage sur `runs` exécutions pour réduire le bruit de mesure (hors E/S)
                for (int r = 0; r < runs; ++r) {
                    auto t0 = chrono::steady_clock::now();
                    if (!is_fractional) {
                        if (algo == "dfs_rec")       last_zo = solve_dfs_recursive(inst, limits);
                        else if (algo == "dfs_iter") last_zo = solve_dfs_iterative(inst, limits);
                        else if (algo == "bfs")      last_zo = solve_bfs_iterative(inst, limits);
                        else if (algo == "dp_td")    last_zo = solve_dp_top_down(inst, limits);
                        else if (algo == "dp_bu")    last_zo = solve_dp_bottom_up(inst, limits);
                        else throw runtime_error("Algorithme inconnu : " + algo);

                        auto t1 = chrono::steady_clock::now();
                        double ms = chrono::duration<double, milli>(t1 - t0).count();
                        final_status = last_zo.status;
                        final_value  = static_cast<double>(last_zo.optimal_value);
                        final_mem    = last_zo.peak_mem_bytes;
                        valid        = validate_zero_one(inst, last_zo);
                        total_ms += ms;
                        ++completed_runs;
                        // Inutile de relancer les répétitions suivantes si le premier run échoue
                        if (final_status != RunStatus::OK) break;
                    } else {
                        GreedyStrategy st = GreedyStrategy::HIGHEST_RATIO;
                        if (algo == "greedy_val")     st = GreedyStrategy::HIGHEST_VALUE;
                        else if (algo == "greedy_wt") st = GreedyStrategy::LOWEST_WEIGHT;

                        last_fr = solve_fractional(inst, st);
                        auto t1 = chrono::steady_clock::now();
                        double ms = chrono::duration<double, milli>(t1 - t0).count();
                        final_status = last_fr.status;
                        final_value  = last_fr.total_value;
                        final_mem    = last_fr.peak_mem_bytes;
                        valid        = validate_fractional(inst, last_fr);
                        total_ms += ms;
                        ++completed_runs;
                    }
                }

                double avg_ms = total_ms / static_cast<double>(completed_runs);

                if (!demo_id.empty()) {
                    // Affichage détaillé console destiné à la démonstration de soutenance
                    cout << "\n[" << algo << "] status=" << status_to_string(final_status)
                         << " | time=" << fixed << setprecision(4) << avg_ms << " ms"
                         << " | value=" << setprecision(2) << final_value
                         << " | mem=" << (final_mem / 1024.0) << " Ko"
                         << " | valid=" << (valid ? "OK" : "ERR") << "\n";
                    if (final_status == RunStatus::OK) {
                        if (!is_fractional) {
                            cout << "  Selected items (" << last_zo.selected_indices.size() << "): ";
                            for (size_t k = 0; k < last_zo.selected_indices.size(); ++k) {
                                if (k > 0) cout << ", ";
                                cout << last_zo.selected_indices[k];
                            }
                            cout << "\n";
                        } else {
                            cout << "  Selected items (" << last_fr.selections.size() << "): ";
                            for (size_t k = 0; k < last_fr.selections.size(); ++k) {
                                if (k > 0) cout << ", ";
                                cout << last_fr.selections[k].item_index
                                     << "(" << setprecision(3) << last_fr.selections[k].fraction << ")";
                            }
                            cout << "\n";
                        }
                    }
                } else {
                    // Écriture d'une ligne de métriques dans le fichier CSV de résultats
                    out << inst.id << "," << inst.family << "," << inst.n << ","
                        << inst.replicate << "," << inst.capacity << "," << algo << ","
                        << status_to_string(final_status) << ","
                        << fixed << setprecision(6) << avg_ms << ","
                        << setprecision(4) << final_value << ","
                        << final_mem << "," << (valid ? 1 : 0) << "\n";
                }
            }

            if (!demo_id.empty()) break; // Instance de démo trouvée et affichée : fin du parcours
        }

        if (demo_id.empty()) {
            cout << "Termine : " << processed << " instances evaluees -> " << out_path << "\n";
        } else if (processed == 0) {
            cerr << "Instance introuvable : " << demo_id << "\n";
            return 1;
        }
    } catch (const exception& e) {
        cerr << "Erreur : " << e.what() << "\n";
        return 1;
    }

    return 0;
}