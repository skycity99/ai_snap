$pngPath = "d:\ai_sdd\gravity3\icon\sys_camera.png"
$icoPath = "d:\ai_sdd\gravity3\icon\sys_camera.ico"

if (-not (Test-Path $pngPath)) {
    Write-Error "File not found: $pngPath"
    exit 1
}

$pngBytes = [System.IO.File]::ReadAllBytes($pngPath)
$width = 0   # 0 means 256
$height = 0  # 0 means 256
$bpp = 32

# Verify PNG signature
if ($pngBytes.Length -lt 8 -or 
    $pngBytes[0] -ne 0x89 -or $pngBytes[1] -ne 0x50 -or 
    $pngBytes[2] -ne 0x4E -or $pngBytes[3] -ne 0x47) {
    Write-Error "Not a valid PNG file"
    exit 1
}

# Simple ICO Header (1 Image)
# Reserved (2) + Type (2) + Count (2)
$header = [byte[]]@(0, 0, 1, 0, 1, 0)

# Directory Entry (16 bytes)
# Width(1) Height(1) Colors(1) Res(1) Planes(2) BPP(2) Size(4) Offset(4)
$dirEntry = New-Object byte[] 16
$dirEntry[0] = $width
$dirEntry[1] = $height
$dirEntry[2] = 0 # No palette
$dirEntry[3] = 0 # Reserved
$dirEntry[4] = 1 # Planes (Low)
$dirEntry[5] = 0 # Planes (High)
$dirEntry[6] = 32 # BPP (Low)
$dirEntry[7] = 0  # BPP (High)

# Size of PNG data (Little Endian)
$len = $pngBytes.Length
$dirEntry[8] = $len -band 0xFF
$dirEntry[9] = ($len -shr 8) -band 0xFF
$dirEntry[10] = ($len -shr 16) -band 0xFF
$dirEntry[11] = ($len -shr 24) -band 0xFF

# Offset (Header 6 + Dir 16 = 22)
$offset = 22
$dirEntry[12] = $offset -band 0xFF
$dirEntry[13] = ($offset -shr 8) -band 0xFF
$dirEntry[14] = ($offset -shr 16) -band 0xFF
$dirEntry[15] = ($offset -shr 24) -band 0xFF

# Write File
$stream = [System.IO.File]::Open($icoPath, [System.IO.FileMode]::Create)
$stream.Write($header, 0, $header.Length)
$stream.Write($dirEntry, 0, $dirEntry.Length)
$stream.Write($pngBytes, 0, $pngBytes.Length)
$stream.Close()

Write-Host "Success: Created high-quality Vista-style ICO at $icoPath"
