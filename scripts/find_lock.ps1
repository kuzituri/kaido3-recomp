Get-Process | ForEach-Object {
    try {
        $mods = $_.Modules
        $mods | ForEach-Object {
            if ($_.FileName -like '*ps2EntryRunner*') {
                Write-Output ("LOCKED BY: " + $_.ProcessName + " (ID " + $_.Id + ") file=" + $_.FileName)
            }
        }
    } catch {}
}
Write-Output "scan done"
