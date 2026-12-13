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
Remove-Item dist -Recurse -ErrorAction Ignore
New-Item -ItemType Directory dist/app, dist/symbols | Out-Null

# 1. User zip: everything except the .pdb, plus the example files
Copy-Item "$src/*" dist/app -Exclude *.pdb -Recurse
Copy-Item .env.example, config.example.json dist/app
Compress-Archive dist/app/* "dist/$name-$Tag.zip"

# 2. Symbols zip: the same folder with the .pdb
Copy-Item "$src/*" dist/symbols -Recurse
Copy-Item .env.example, config.example.json dist/symbols
Compress-Archive dist/symbols/* "dist/$name-$Tag-symbols.zip"

# 3. Tag and publish the release with both zips
$flags = @("--generate-notes")
if ($Prerelease) { $flags += "--prerelease" }
gh release create $Tag dist/*.zip @flags