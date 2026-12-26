param(
    [string]$MsysRoot = "",
    [switch]$SkipTests,
    [switch]$Zip,
    [switch]$Clean
)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$build = Join-Path $root "build"
$distRoot = Join-Path $root "dist"
$dist = Join-Path $distRoot "HiteBirthCraft"
$version = "1.5.0"
$zipPath = Join-Path $distRoot "HiteBirthCraft-$version-win64.zip"

if (-not $MsysRoot) {
    $candidates = @(
        "C:\msys64",
        "D:\msys64",
        "D:\hbc-msys2\msys64",
        (Join-Path $env:ProgramFiles "msys64")
    )
    foreach ($candidate in $candidates) {
        if (Test-Path (Join-Path $candidate "mingw64\bin\g++.exe")) { $MsysRoot = $candidate; break }
    }
}

$cmake = "cmake"
$gcc = "gcc"
$gxx = "g++"
if ($MsysRoot) {
    $mingw = Join-Path $MsysRoot "mingw64\bin"
    $usr = Join-Path $MsysRoot "usr\bin"
    if (-not (Test-Path (Join-Path $mingw "g++.exe"))) {
        throw "MSYS2 MinGW64 toolchain not found under '$MsysRoot'. Install mingw-w64-x86_64-gcc / cmake / ninja or pass -MsysRoot."
    }
    $env:Path = "$mingw;$usr;$env:Path"
    $cmake = Join-Path $mingw "cmake.exe"
    $gcc = (Join-Path $mingw "gcc.exe").Replace("\", "/")
    $gxx = (Join-Path $mingw "g++.exe").Replace("\", "/")
}
if (-not (Get-Command $cmake -ErrorAction SilentlyContinue)) { throw "cmake was not found. Pass -MsysRoot or add CMake / Ninja / GCC to PATH." }
if (-not (Get-Command "ninja" -ErrorAction SilentlyContinue)) { throw "ninja was not found. Install mingw-w64-x86_64-ninja." }

if ($Clean) {
    $resolvedRoot = (Resolve-Path $root).Path
    if ((Join-Path $resolvedRoot "build") -ne $build) { throw "Refusing to clean unexpected build path" }
    if (Test-Path $build) { Remove-Item -LiteralPath $build -Recurse -Force }
}

Write-Host "== Hite Birth Craft Launcher build ==" -ForegroundColor Cyan
Write-Host "Root: $root"
Write-Host "MSYS2: $MsysRoot"

Write-Host "== Embedding single-file assets ==" -ForegroundColor Cyan
$node = Get-Command node -ErrorAction SilentlyContinue
if ($node) {
    if (-not $SkipTests) {
        & $node.Source (Join-Path $root "tests\web-smoke.mjs")
        if ($LASTEXITCODE -ne 0) { throw "Web smoke tests failed ($LASTEXITCODE)" }
    }
    & $node.Source (Join-Path $root "scripts\embed-assets.mjs")
    if ($LASTEXITCODE -ne 0) { throw "Asset embedding failed ($LASTEXITCODE)" }
} elseif (-not (Test-Path (Join-Path $root "resources\embedded\embedded_assets.rc"))) {
    throw "Node.js is required once to generate resources/embedded/embedded_assets.rc (or use the checked-in generated files)."
} else {
    Write-Warning "Node.js not found; using the checked-in embedded asset manifest."
}

& $cmake -S $root -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_C_COMPILER=$gcc" "-DCMAKE_CXX_COMPILER=$gxx" "-DHBC_PUBLIC_MS_CLIENT_ID=$env:HBC_PUBLIC_MS_CLIENT_ID"
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed ($LASTEXITCODE)" }
& $cmake --build $build --target HiteBirthCraft hbc_selftest -j 4
if ($LASTEXITCODE -ne 0) { throw "Build failed ($LASTEXITCODE)" }

if (-not $SkipTests) {
    Write-Host "== Running core self-test ==" -ForegroundColor Cyan
    & (Join-Path $build "hbc_selftest.exe")
    if ($LASTEXITCODE -ne 0) { throw "Self-test failed ($LASTEXITCODE)" }
}

Write-Host "== Staging release ==" -ForegroundColor Cyan
if (Test-Path $dist) {
    # Keep older archives and other files outside the staging directory.
    if ((Resolve-Path $dist).Path -ne (Join-Path $root "dist\HiteBirthCraft") -or
        (Get-Item -LiteralPath $dist).Attributes.HasFlag([IO.FileAttributes]::ReparsePoint)) { throw "Refusing to clean unexpected dist path" }
    Remove-Item -LiteralPath $dist -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $dist | Out-Null
Copy-Item -LiteralPath (Join-Path $build "HiteBirthCraft.exe") -Destination (Join-Path $dist "HiteBirthCraft.exe") -Force
Copy-Item -LiteralPath (Join-Path $root "docs") -Destination (Join-Path $dist "docs") -Recurse -Force
foreach ($file in @("README.md", "CHANGELOG.md", "LICENSE", "NOTICE.md")) {
    Copy-Item -LiteralPath (Join-Path $root $file) -Destination (Join-Path $dist $file) -Force
}
if ($node) {
    & $node.Source (Join-Path $root "tests\embedded-wallpapers.mjs") (Join-Path $dist "HiteBirthCraft.exe")
    if ($LASTEXITCODE -ne 0) { throw "Embedded wallpaper verification failed" }
}
New-Item -ItemType Directory -Force -Path (Join-Path $dist "licenses") | Out-Null
Copy-Item -LiteralPath (Join-Path $root "third_party\webview2\LICENSE.txt") -Destination (Join-Path $dist "licenses\WebView2-LICENSE.txt") -Force

$total = (Get-ChildItem $dist -Recurse -File | Measure-Object Length -Sum).Sum
$exe = Get-Item (Join-Path $dist "HiteBirthCraft.exe")
Write-Host ("Single-file launcher: {0:N2} MB; staged docs total {1:N1} MB ({2} files) at {3}" -f ($exe.Length / 1MB), ($total / 1MB), (Get-ChildItem $dist -Recurse -File).Count, $dist) -ForegroundColor Green

if ($Zip) {
    if (Test-Path $zipPath) { Remove-Item -LiteralPath $zipPath -Force }
    Compress-Archive -Path $dist -DestinationPath $zipPath -CompressionLevel Optimal
    $zipItem = Get-Item $zipPath
    Write-Host ("Archive: {0} ({1:N1} MB)" -f $zipItem.FullName, ($zipItem.Length / 1MB)) -ForegroundColor Green
}
