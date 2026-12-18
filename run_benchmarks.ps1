$exe = ".\cmake-build-release\knapsack_project.exe"
if (-not (Test-Path $exe)) {
    Write-Host "Executable Release introuvable : $exe" -ForegroundColor Red
    exit 1
}

New-Item -ItemType Directory -Force -Path "results" | Out-Null

# 1. Petites instances : les 8 algorithmes
$smallSizes = @(
    @{ tag = "n0010"; maxRep = 5; reps = 5; timeout = 5000 },
    @{ tag = "n0020"; maxRep = 5; reps = 3; timeout = 5000 },
    @{ tag = "n0030"; maxRep = 2; reps = 1; timeout = 5000 }
)

foreach ($s in $smallSizes) {
    $t = $s.tag
    Write-Host ">>> [ALL 8] $t ..." -ForegroundColor Cyan
    & $exe --instances "data/instances_${t}.csv" --items "data/items_${t}.csv" --max-rep $s.maxRep --reps $s.reps --timeout $s.timeout --mem-mb 2048 --out "results/results_${t}.csv"
}

# 2. Tailles intermediaires : DP + Glouton
$midSizes = @("n0050", "n0075", "n0100", "n0150", "n0250", "n0400", "n0650", "n1000")

foreach ($t in $midSizes) {
    Write-Host ">>> [DP + GREEDY] $t ..." -ForegroundColor Green
    & $exe --instances "data/instances_${t}.csv" --items "data/items_${t}.csv" --algos "dp_td,dp_bu,greedy_val,greedy_wt,greedy_ratio" --max-rep 3 --reps 3 --timeout 5000 --mem-mb 2048 --out "results/results_${t}.csv"
}

# 3. Grandes tailles : DP + Glouton (OOM gere proprement pour les gros W)
$largeSizes = @("n1600", "n2500", "n4000", "n10000")

foreach ($t in $largeSizes) {
    Write-Host ">>> [LARGE] $t ..." -ForegroundColor Yellow
    & $exe --instances "data/instances_${t}.csv" --items "data/items_${t}.csv" --algos "dp_td,dp_bu,greedy_val,greedy_wt,greedy_ratio" --max-rep 2 --reps 3 --timeout 5000 --mem-mb 2048 --out "results/results_${t}.csv"
}

Write-Host "`nCampagne terminee ! Fichiers generes dans results\" -ForegroundColor Magenta