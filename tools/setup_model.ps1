# Sets up the music model for TAKE's "Music model on this PC" engine (spec section 10).
#
#   powershell -ExecutionPolicy Bypass -File tools\setup_model.ps1
#
# Downloads about 0.75 GB: CPU PyTorch, transformers (>=4.40,<5), the anticipation library (commit af37397) and the
# Anticipatory Music Transformer stanford-crfm/music-small-800k (Apache-2.0, revision fa800530). Everything goes
# into ~/.take/model (or $env:TAKE_HOME\model). It asks before downloading. Nothing else on the PC changes, and
# TAKE works without it.

param(
    [string]$Python = "",
    [switch]$Yes
)
$ErrorActionPreference = "Stop"

$takeHome = if ($env:TAKE_HOME) { $env:TAKE_HOME } else { Join-Path $env:USERPROFILE ".take" }
$modelDir = Join-Path $takeHome "model"
$venv = Join-Path $modelDir "venv"

Write-Host "TAKE: setting up the music model in $modelDir"
Write-Host "This downloads about 0.75 GB (PyTorch for the CPU, transformers, anticipation and the model)."
if (-not $Yes) {
    $answer = Read-Host "Download it now? (y/n)"
    if ($answer -notmatch '^(y|yes)$') { Write-Host "Nothing was downloaded."; exit 1 }
}

if (-not $Python) {
    $found = Get-Command python -ErrorAction SilentlyContinue
    if ($found -and $found.Source -notlike "*WindowsApps*") { $Python = $found.Source }
}
if (-not $Python -or -not (Test-Path $Python)) {
    Write-Host "Python 3.10 or newer is needed (python.org, or: winget install Python.Python.3.12)."
    exit 1
}

New-Item -ItemType Directory -Force $modelDir | Out-Null
Remove-Item -Force (Join-Path $modelDir "READY") -ErrorAction SilentlyContinue
& $Python -m venv $venv
$py = Join-Path $venv "Scripts\python.exe"

& $py -m pip install --upgrade pip
& $py -m pip install torch --index-url https://download.pytorch.org/whl/cpu
& $py -m pip install "transformers>=4.40,<5" "huggingface_hub" "mido" "numpy"
# The anticipation library at the pinned commit (an archive, so git is not needed).
& $py -m pip install "https://github.com/jthickstun/anticipation/archive/af37397.zip"

$hf = Join-Path $modelDir "hf"
& $py -c "from huggingface_hub import snapshot_download; snapshot_download('stanford-crfm/music-small-800k', revision='fa800530', cache_dir=r'$hf')"
if ($LASTEXITCODE -ne 0) { Write-Host "The model did not download."; exit 1 }

# A quick check that it loads without the network.
& $py -c "from transformers import AutoModelForCausalLM; AutoModelForCausalLM.from_pretrained('stanford-crfm/music-small-800k', revision='fa800530', cache_dir=r'$hf', local_files_only=True); import anticipation.vocab"
if ($LASTEXITCODE -ne 0) { Write-Host "The model did not load."; exit 1 }

Set-Content -Path (Join-Path $modelDir "READY") -Value "music-small-800k fa800530; anticipation af37397"
Write-Host "Done. In TAKE, choose With: Music model on this PC."
