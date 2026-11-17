param(
    [switch]$Sanitize
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$source = Join-Path $repoRoot 'src/library/search.c'
$fixture = Join-Path $PSScriptRoot 'search_fixtures.c'
$temporaryDirectory = Join-Path ([System.IO.Path]::GetTempPath()) (
    'sorane-search-fixtures-' + [Guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Force -Path $temporaryDirectory
$output = Join-Path $temporaryDirectory 'sorane-search-fixtures.exe'
$compiler = $null
$compilerName = $null

try {
if ($env:CC) {
    $resolved = Get-Command $env:CC -ErrorAction Stop
    $compiler = $resolved.Source
    $compilerName = $resolved.Name
} else {
    foreach ($candidate in @('clang', 'gcc', 'cc', 'cl')) {
        $resolved = Get-Command $candidate -ErrorAction SilentlyContinue
        if ($null -ne $resolved) {
            $compiler = $resolved.Source
            $compilerName = $candidate
            break
        }
    }
}

if ($null -eq $compiler) {
    throw 'No C compiler found. Set CC to clang, gcc, cc, or cl.'
}

if ($compilerName -eq 'cl' -or
    [System.IO.Path]::GetFileNameWithoutExtension($compilerName) -eq 'cl') {
    $flags = @('/nologo', '/std:c11', '/W4', '/WX', '/TC')
    if ($Sanitize) {
        $flags += @('/fsanitize=address', '/Zi')
    }
    $flags += @("/I$(Join-Path $repoRoot 'src/library')", "/Fo${temporaryDirectory}\",
                "/Fd:$temporaryDirectory\sorane-search-fixtures.pdb", $source, $fixture,
                "/Fe:$output")
    & $compiler @flags
} else {
    $flags = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror', "-I$(Join-Path $repoRoot 'src/library')")
    if ($Sanitize) {
        $flags += @('-fsanitize=address,undefined', '-fno-omit-frame-pointer')
    }
    & $compiler @flags $source $fixture '-o' $output
}
if ($LASTEXITCODE -ne 0) {
    throw "C fixture compilation failed with exit code $LASTEXITCODE."
}

& $output
if ($LASTEXITCODE -ne 0) {
    throw "C fixture run failed with exit code $LASTEXITCODE."
}
} finally {
    if (Test-Path -LiteralPath $temporaryDirectory -PathType Container) {
        Remove-Item -LiteralPath $temporaryDirectory -Recurse -Force
    }
}
