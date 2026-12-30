# The parts of the tests at the same time, each with its own copy of the program (they keep settings beside it) and out of the way of
# whatever else runs, such as the game; fails if any does.
param([string]$Exe)
$parts = 'brain', 'steer0', 'steer1', 'steer2', 'steer3', 'making', 'lists', 'player'
$runs = foreach ($part in $parts) {
    $own = New-Item -ItemType Directory -Force "build\tests-$part"
    Copy-Item $Exe "$own\tests.exe" -Force
    $p = Start-Process -FilePath "$own\tests.exe" -ArgumentList $part -NoNewWindow -PassThru -RedirectStandardOutput "build\tests-$part.txt"
    $null = $p.Handle  # or its exit code isn't kept
    try { $p.PriorityClass = 'BelowNormal' } catch {}
    $p
}
$runs | Wait-Process
$parts | ForEach-Object { Get-Content "build\tests-$_.txt" }
if ($runs | Where-Object { $_.ExitCode -ne 0 }) { exit 1 }
