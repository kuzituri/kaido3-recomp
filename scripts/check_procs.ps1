Get-Process | Where-Object { $_.ProcessName -like '*ps2*' } | Select-Object Id, ProcessName
