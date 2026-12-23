# Installe Dovaky Beat sur Windows : plugins VST3 (Dovaky Beat, Dovaky Sampler et Dovaky FX) et script Ableton (création des pistes).
# Lancer « Installer Dovaky Beat.bat » (double-clic).
# Option : install.ps1 -UserLibrary "D:\Ableton\User Library"
param([string]$UserLibrary = "")

$ErrorActionPreference = "Stop"
$here = $PSScriptRoot
$vst3Src = Join-Path $here "Dovaky Beat.vst3"
$scriptSrc = Join-Path $here "Script Ableton\DovakyBeat"

function Fail([string]$message) {
    Write-Host ""
    Write-Host "ERREUR : $message" -ForegroundColor Red
    exit 1
}

Write-Host ""
Write-Host "=== Installation de Dovaky Beat ===" -ForegroundColor Cyan
Write-Host ""

if (-not (Test-Path -LiteralPath $vst3Src)) { Fail "« Dovaky Beat.vst3 » introuvable à côté du script. Décompresse tout le zip (clic droit → Extraire tout) avant de lancer l'installation." }
if (-not (Test-Path -LiteralPath (Join-Path $scriptSrc "__init__.py"))) { Fail "Le dossier « Script Ableton\DovakyBeat » est introuvable à côté du script." }

# Fichiers téléchargés : on retire le marquage « provenant d'Internet »
Get-ChildItem -LiteralPath $here -Recurse -File | Unblock-File -ErrorAction SilentlyContinue

# --- Dossier User Library d'Ableton -----------------------------------------------------
function Find-UserLibrary {
    if ($UserLibrary) { return $UserLibrary }
    $prefs = Join-Path $env:APPDATA "Ableton"
    if (Test-Path -LiteralPath $prefs) {
        $configs = Get-ChildItem -LiteralPath $prefs -Directory -Filter "Live*" |
                   ForEach-Object { Join-Path $_.FullName "Preferences\Library.cfg" } |
                   Where-Object { Test-Path -LiteralPath $_ } |
                   Sort-Object { (Get-Item -LiteralPath $_).LastWriteTime } -Descending
        foreach ($cfg in $configs) {
            try {
                [xml]$xml = Get-Content -LiteralPath $cfg -Raw -Encoding UTF8
                $node = $xml.SelectSingleNode("//UserLibrary")
                if ($null -eq $node) { continue }
                $path = $node.SelectSingleNode(".//ProjectPath")
                $name = $node.SelectSingleNode(".//ProjectName")
                if ($null -eq $path) { continue }
                $p = $path.GetAttribute("Value").TrimEnd('\', '/')
                if ($name -ne $null) {
                    $full = Join-Path $p $name.GetAttribute("Value")
                    if (Test-Path -LiteralPath $full) { return $full }
                }
                if ((Test-Path -LiteralPath $p) -and ((Split-Path $p -Leaf) -eq "User Library")) { return $p }
            } catch { }
        }
    }
    return Join-Path ([Environment]::GetFolderPath("MyDocuments")) "Ableton\User Library"
}

# --- Plugins (dossier système : droits administrateur demandés si besoin) -----------------
$vst3Dir = Join-Path ${env:CommonProgramFiles} "VST3"
$bundles = @($vst3Src)
$samplerSrc = Join-Path $here "Dovaky Sampler.vst3"
if (Test-Path -LiteralPath $samplerSrc) { $bundles += $samplerSrc }
$fxSrc = Join-Path $here "Dovaky FX.vst3"
if (Test-Path -LiteralPath $fxSrc) { $bundles += $fxSrc }
Write-Host "Plugins :"

function Installed-All {
    foreach ($b in $bundles) {
        if (-not (Test-Path -LiteralPath (Join-Path (Join-Path $vst3Dir (Split-Path $b -Leaf)) "Contents"))) { return $false }
    }
    return $true
}

$copied = $false
try {
    New-Item -ItemType Directory -Force -Path $vst3Dir | Out-Null
    foreach ($b in $bundles) {
        $dest = Join-Path $vst3Dir (Split-Path $b -Leaf)
        if (Test-Path -LiteralPath $dest) { Remove-Item -LiteralPath $dest -Recurse -Force }
        Copy-Item -LiteralPath $b -Destination $vst3Dir -Recurse -Force
    }
    $copied = $true
} catch {
    Write-Host "  Windows demande l'autorisation d'écrire dans $vst3Dir…"
    $q = { param($s) "'" + ($s -replace "'", "''") + "'" }
    $command = "New-Item -ItemType Directory -Force -Path $(& $q $vst3Dir) | Out-Null; "
    foreach ($b in $bundles) {
        $dest = Join-Path $vst3Dir (Split-Path $b -Leaf)
        $command += "if (Test-Path -LiteralPath $(& $q $dest)) { Remove-Item -LiteralPath $(& $q $dest) -Recurse -Force }; " +
                    "Copy-Item -LiteralPath $(& $q $b) -Destination $(& $q $vst3Dir) -Recurse -Force; "
    }
    $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($command))
    try {
        Start-Process powershell -Verb RunAs -Wait -WindowStyle Hidden -ArgumentList "-NoProfile -ExecutionPolicy Bypass -EncodedCommand $encoded"
    } catch {
        Fail "Autorisation refusée. Relance l'installation et accepte la demande de Windows, ou copie les dossiers .vst3 à la main dans $vst3Dir."
    }
    $copied = Installed-All
}
if (-not $copied) { Fail "Impossible de copier les plugins dans $vst3Dir." }
foreach ($b in $bundles) { Write-Host "  OK  $(Split-Path $b -Leaf)  ->  $vst3Dir" -ForegroundColor Green }

# --- Script Ableton ------------------------------------------------------------------------
Write-Host ""
Write-Host "Script Ableton :"
$library = Find-UserLibrary
$remoteDir = Join-Path $library "Remote Scripts"
$scriptDest = Join-Path $remoteDir "DovakyBeat"
try {
    New-Item -ItemType Directory -Force -Path $remoteDir | Out-Null
    if (Test-Path -LiteralPath $scriptDest) { Remove-Item -LiteralPath $scriptDest -Recurse -Force }
    Copy-Item -LiteralPath $scriptSrc -Destination $scriptDest -Recurse -Force
    Get-ChildItem -LiteralPath $scriptDest -Recurse -Directory -Filter "__pycache__" | Remove-Item -Recurse -Force
} catch {
    Fail "Impossible de copier le script dans $remoteDir : $($_.Exception.Message)"
}
Write-Host "  OK  DovakyBeat  ->  $remoteDir" -ForegroundColor Green

# --- Fin -------------------------------------------------------------------------------------
Write-Host ""
if (Get-Process | Where-Object { $_.ProcessName -like "Ableton Live*" }) {
    Write-Host "Ableton Live est ouvert : quitte-le et relance-le." -ForegroundColor Yellow
    Write-Host ""
}
Write-Host "Installation terminée. Dans Ableton Live :" -ForegroundColor Cyan
Write-Host "  1. Options → Préférences → Plug-ins : active « Utiliser les dossiers système VST3 »,"
Write-Host "     puis clique « Rescanner ». Dovaky Beat, Dovaky Sampler et Dovaky FX apparaissent dans Plug-ins → Dovaky."
Write-Host "  2. Préférences → Link, Tempo & MIDI : dans une case « Control Surface » libre, choisis"
Write-Host "     « DovakyBeat » (Entrée et Sortie : Aucun)."
Write-Host "  3. Mets Dovaky Beat sur une piste MIDI, ouvre « Bibliothèque » pour vérifier que ton"
Write-Host "     dossier Splice est trouvé, et c'est parti."
Write-Host ""
