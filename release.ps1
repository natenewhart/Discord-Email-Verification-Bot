# Usage:
#   .\release.ps1 v1.0.0                       normal release
#   .\release.ps1 v0.1.0-alpha.1 -Prerelease   pre-release
# Build Release in Visual Studio first. Needs the GitHub CLI (run "gh auth login" once).
param(
  [Parameter(Mandatory)][string]$Tag,
  [switch]$Prerelease
)
$ErrorActionPreference = "Stop"

$src  = "bin/Release-x64/Discord Email Verification"
$name = "Discord-Email-Verification"

# Stop if the Release build is missing or older than the source code
$exe = "$src/Discord Email Verification.exe"
if (-not (Test-Path $exe)) { throw "No Release build found. Build Release x64 first." }

$newest = Get-ChildItem "Discord Email Verification/src" -Recurse -File | Sort-Object LastWriteTime | Select-Object -Last 1
if ($newest.LastWriteTime -gt (Get-Item $exe).LastWriteTime) {
  throw "Release build is out of date: $($newest.Name) changed after it. Rebuild Release x64 first."
}

# Stop if there are uncommitted or unpushed changes
if (git status --porcelain) { throw "You have uncommitted changes. Commit and push them first." }
git fetch
if ((git rev-parse HEAD) -ne (git rev-parse origin/master)) { throw "Your code doesn't match GitHub. Push or pull first." }

# Stop if secrets are in the Release folder
if (Get-ChildItem $src -Recurse -Force -Include .env, config.json) { throw "Found .env or config.json in $src. Remove them first." }

Remove-Item dist -Recurse -ErrorAction Ignore
New-Item -ItemType Directory dist/app, dist/symbols | Out-Null

# 1. User zip: everything except the .pdb, plus the example files
Copy-Item "$src/*" dist/app -Exclude *.pdb -Recurse
Copy-Item .env.example dist/app
Compress-Archive dist/app/* "dist/$name-$Tag.zip"

# 2. Symbols zip: the same folder with the .pdb
Copy-Item "$src/*" dist/symbols -Recurse
Copy-Item .env.example dist/symbols
Compress-Archive dist/symbols/* "dist/$name-$Tag-symbols.zip"

# 3. Tag and publish the release with both zips
$flags = @("--generate-notes")
if ($Prerelease) { $flags += "--prerelease" }
gh release create $Tag dist/*.zip @flags