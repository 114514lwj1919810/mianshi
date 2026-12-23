param([string]$SourcePath = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$source = Join-Path $root 'finall-boom\爆破玩家硬件接口说明书.docx'
if ($SourcePath) { $source = [System.IO.Path]::GetFullPath($SourcePath) }
$output = Join-Path $root 'tmp\hardware-manual\rendered'
New-Item -ItemType Directory -Path $output -Force | Out-Null
$pdf = Join-Path $output 'hardware-manual.pdf'
$word = New-Object -ComObject Word.Application
$document = $null
try {
    $word.Visible = $false
    $word.DisplayAlerts = 0
    $document = $word.Documents.Open($source, $false, $true, $false)
    $document.ExportAsFixedFormat($pdf, 17)
    Write-Output $pdf
} finally {
    if ($null -ne $document) { $document.Close(0) }
    $word.Quit()
    [void][System.Runtime.InteropServices.Marshal]::ReleaseComObject($word)
}
