$cutoff = (Get-Date).AddMinutes(-5)
Get-Process link, MSBuild, Tracker, vctip -ErrorAction SilentlyContinue | Where-Object { $_.StartTime -lt $cutoff } | Stop-Process -Force
Write-Output "killed old build procs"
