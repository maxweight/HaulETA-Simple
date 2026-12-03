$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$src = Join-Path $root 'textures_src'
$out = Join-Path $root 'assets'
New-Item -ItemType Directory -Path $out -Force | Out-Null

function Save-Tiled([string]$source, [int]$tile, [int]$width, [int]$height, [string]$target) {
    $image = [System.Drawing.Image]::FromFile($source)
    try {
        $tileHeight = [int][Math]::Round($tile * $image.Height / $image.Width)
        $tileBitmap = New-Object System.Drawing.Bitmap $tile, $tileHeight
        $g = [System.Drawing.Graphics]::FromImage($tileBitmap)
        $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
        $attributes = New-Object System.Drawing.Imaging.ImageAttributes
        $attributes.SetWrapMode([System.Drawing.Drawing2D.WrapMode]::Tile)
        $g.DrawImage($image, (New-Object System.Drawing.Rectangle 0, 0, $tile, $tileHeight),
            0, 0, $image.Width, $image.Height, [System.Drawing.GraphicsUnit]::Pixel, $attributes)
        $g.Dispose()
        $result = New-Object System.Drawing.Bitmap $width, $height, ([System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
        $g = [System.Drawing.Graphics]::FromImage($result)
        for ($y = 0; $y -lt $height; $y += $tileHeight) {
            for ($x = 0; $x -lt $width; $x += $tile) { $g.DrawImageUnscaled($tileBitmap, $x, $y) }
        }
        $g.Dispose()
        $result.Save($target, [System.Drawing.Imaging.ImageFormat]::Bmp)
        $result.Dispose()
        $tileBitmap.Dispose()
        Write-Host ("{0}: {1} x {2} px (tile {3} px)" -f (Split-Path -Leaf $target), $width, $height, $tile)
    } finally { $image.Dispose() }
}

Save-Tiled (Join-Path $src 'Fabric004_1K-JPG_Color.jpg') 128 788 104 (Join-Path $out 'carbon_788x104.bmp')
Save-Tiled (Join-Path $src 'Metal009_1K-JPG_Color.jpg') 256 76 64 (Join-Path $out 'metal_76x64.bmp')
Save-Tiled (Join-Path $src 'Metal009_1K-JPG_Color.jpg') 256 120 42 (Join-Path $out 'metal_120x42.bmp')
Save-Tiled (Join-Path $src 'Plastic004_1K-JPG_Roughness.jpg') 512 816 132 (Join-Path $out 'diffuser_816x132.bmp')
Save-Tiled (Join-Path $src 'Metal009_1K-JPG_Color.jpg') 256 62 62 (Join-Path $out 'metal_62x62.bmp')
Save-Tiled (Join-Path $src 'Paper001_1K-JPG_Color.jpg') 512 788 104 (Join-Path $out 'paper_788x104.bmp')
