# usage: tools/release.ps1 <Visual Studio build folder> <output folder>
# Makes the setup and latest.json, the two files the app's updater reads. The change log is CHANGELOG.md.
param([string]$Build, [string]$Out)
$ErrorActionPreference = 'Stop'
$src = Split-Path $PSScriptRoot
$version = [regex]::Match((Get-Content "$src\CMakeLists.txt" -Raw), 'project\(LoomStudio VERSION ([\d.]+)').Groups[1].Value
if (-not (Select-String "^## $([regex]::Escape($version)) - " "$src\CHANGELOG.md")) { throw "CHANGELOG.md has nothing about $version." }
$exe = "$Build\LoomStudio_artefacts\Release\Loom Studio.exe"
if ((Get-Item $exe).VersionInfo.ProductVersion -ne $version) { throw "The exe is not $version." }

$stage = Join-Path ([IO.Path]::GetTempPath()) "loom-$version"
if (Test-Path $stage) { throw "$stage is in the way." }
New-Item -ItemType Directory $stage, $Out -Force | Out-Null
Copy-Item $exe, "$src\packaging\README.txt", "$src\THIRD-PARTY.txt" $stage
Copy-Item "$src\content", "$src\demo" $stage -Recurse
Copy-Item "$src\LICENSE" "$stage\LICENSE.txt"
$file = "LoomStudio-$version-setup.exe"
$setup = Join-Path (Resolve-Path $Out) $file
& makensis -V2 "-DVERSION=$version" "-DSTAGE=$stage" "-DICON=$Build\LoomStudio_artefacts\JuceLibraryCode\icon.ico" "-DOUT=$setup" "$src\packaging\installer.nsi"
if ($LASTEXITCODE) { throw 'makensis failed.' }
$feed = [ordered]@{
    version = $version; file = $file; size = (Get-Item $setup).Length
    sha256 = (Get-FileHash $setup -Algorithm SHA256).Hash.ToLower()
    changelog = (Get-Content "$src\CHANGELOG.md" -Raw).Replace("`r", '')
}
[IO.File]::WriteAllText((Join-Path (Resolve-Path $Out) 'latest.json'), ($feed | ConvertTo-Json) + "`n")
"$file $($feed.size) bytes"
