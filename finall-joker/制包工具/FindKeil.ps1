# Keep this file beside the production build scripts.
function Resolve-ProductionKeil([string]$ExplicitPath) {
    foreach ($path in @($ExplicitPath, $env:KEIL_UV4)) {
        if ($path) {
            $file = $path.Trim().Trim('"')
            if (Test-Path -LiteralPath $file -PathType Leaf) { return (Get-Item -LiteralPath $file).FullName }
            throw "Invalid Keil path: $file. Set KEIL_UV4 to the full path of UV4.exe."
        }
    }
    $cmd = Get-Command UV4.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($cmd) { return $cmd.Source }
    $keys = @('HKLM:\SOFTWARE\Keil\Products\MDK','HKLM:\SOFTWARE\WOW6432Node\Keil\Products\MDK')
    foreach ($key in $keys) {
        $base = (Get-ItemProperty -LiteralPath $key -ErrorAction SilentlyContinue).Path
        if ($base) {
            $file = Join-Path $base 'UV4\UV4.exe'
            if (Test-Path -LiteralPath $file -PathType Leaf) { return $file }
        }
    }
    foreach ($drive in [IO.DriveInfo]::GetDrives()) {
        if ($drive.DriveType -ne 'Fixed' -or !$drive.IsReady) { continue }
        foreach ($folder in @('Keil_v5','Keil','MDK5','Program Files\Keil_v5','Program Files (x86)\Keil_v5')) {
            $file = Join-Path $drive.Name "$folder\UV4\UV4.exe"
            if (Test-Path -LiteralPath $file -PathType Leaf) { return $file }
        }
    }
    throw 'Keil not found. Set KEIL_UV4 to the full path of UV4.exe and reopen the tool.'
}
