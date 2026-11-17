$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$compiler = $env:CC
if (-not $compiler) {
    foreach ($candidate in @('clang', 'gcc', 'cl')) {
        $found = Get-Command $candidate -ErrorAction SilentlyContinue
        if ($found) { $compiler = $found.Source; break }
    }
}
if (-not $compiler) { throw 'NOT RUN: install clang, gcc, or MSVC cl, or set CC.' }

$temporary = Join-Path ([IO.Path]::GetTempPath()) ("sorane-lyrics-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $temporary | Out-Null
try {
    $exe = Join-Path $temporary 'test_lrc.exe'
    $source = Join-Path $root 'src/lyrics/lrc.c'
    $fixture = Join-Path $root 'tools/lyrics/test_lrc.c'
    $name = [IO.Path]::GetFileNameWithoutExtension($compiler)
    if ($name -in @('clang', 'gcc')) {
        & $compiler -std=c11 -Wall -Wextra -Wpedantic -Wconversion -Werror `
            '-fsanitize=address,undefined' -fno-omit-frame-pointer $source $fixture -o $exe
        if ($LASTEXITCODE -ne 0) { throw "Compiler failed with exit code $LASTEXITCODE" }
        & $exe
        if ($LASTEXITCODE -eq 0) { return }
        if ($LASTEXITCODE -ne -1073741515) {
            throw "Sanitized fixtures failed with exit code $LASTEXITCODE"
        }
        Write-Host 'NOT RUN: sanitizer runtime DLL unavailable; rerunning warning build.'
        & $compiler -std=c11 -Wall -Wextra -Wpedantic -Wconversion -Werror $source $fixture -o $exe
        if ($LASTEXITCODE -ne 0) { throw "Warning build failed with exit code $LASTEXITCODE" }
        & $exe
        if ($LASTEXITCODE -ne 0) { throw "Fixtures failed with exit code $LASTEXITCODE" }
    } elseif ($name -eq 'cl') {
        & $compiler /nologo /std:c11 /W4 /WX /TC "/I$(Join-Path $root 'src/lyrics')" `
            $source $fixture "/Fe:$exe" "/Fo:$temporary/"
        if ($LASTEXITCODE -ne 0) { throw "Compiler failed with exit code $LASTEXITCODE" }
    } else {
        throw "Unsupported CC compiler '$compiler'; use clang, gcc, or cl."
    }
    if ($name -eq 'cl') { & $exe }
    if ($LASTEXITCODE -ne 0) { throw "Fixtures failed with exit code $LASTEXITCODE" }
} finally {
    Remove-Item -LiteralPath $temporary -Recurse -Force
}
