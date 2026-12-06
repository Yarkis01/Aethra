# Draws the startup logo of the forwarders: logo.png, and the frames of startup.gif.
#
# The console shows logo.png in the top-left corner and startup.gif in the bottom-right corner while a
# forwarder starts. Inside the forwarder they become NintendoLogo.png and StartupMovie.gif, the names the
# console looks for. Both show the Aethra mark, drawn from the paths of assets/logo.svg.
#
# Usage, from the repository root:
#   powershell -ExecutionPolicy Bypass -File tools/forwarder-logo/make_logo.ps1
#   python tools/forwarder-logo/make_gif.py
param(
    [string]$OutputDirectory = "assets/forwarder",
    [string]$FramesDirectory = "build/forwarder-logo"
)

Add-Type -AssemblyName System.Drawing

$LogoWidth = 160
$LogoHeight = 40
$MovieWidth = 256
$MovieHeight = 80
$FrameCount = 20

$TextColor = [System.Drawing.ColorTranslator]::FromHtml("#EEF1F5")
$AccentColor = [System.Drawing.ColorTranslator]::FromHtml("#2BD4E6")
$TrackColor = [System.Drawing.ColorTranslator]::FromHtml("#3A414D")

# Gets a point of the arc of the mark, from (1, 32) to (47, 32) through (24, 21), in the 48 x 48 box of the logo.
function Get-ArcPoint([double]$t) {
    $x = (1 - $t) * (1 - $t) * 1 + 2 * (1 - $t) * $t * 24 + $t * $t * 47
    $y = (1 - $t) * (1 - $t) * 32 + 2 * (1 - $t) * $t * 21 + $t * $t * 32
    return New-Object System.Drawing.PointF ([single]$x), ([single]$y)
}

# Draws the mark: the "A" without its bar, then the arc. Only the parts of the arc where $IsVisible is true are drawn.
function Draw-Mark($Graphics, [double]$Left, [double]$Top, [double]$Size, $LetterColor, $LetterWidth, $ArcWidth, [scriptblock]$IsVisible) {
    $scale = $Size / 48.0
    $state = $Graphics.Save()
    $Graphics.TranslateTransform([single]$Left, [single]$Top)
    $Graphics.ScaleTransform([single]$scale, [single]$scale)

    $letter = New-Object System.Drawing.Pen $LetterColor, ([single]$LetterWidth)
    $letter.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Miter
    $points = [System.Drawing.PointF[]]@(
        (New-Object System.Drawing.PointF 10, 40),
        (New-Object System.Drawing.PointF 24, 8),
        (New-Object System.Drawing.PointF 38, 40)
    )
    $Graphics.DrawLines($letter, $points)

    $arc = New-Object System.Drawing.Pen $AccentColor, ([single]$ArcWidth)
    $arc.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
    $arc.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
    $steps = 96
    $run = New-Object System.Collections.Generic.List[System.Drawing.PointF]
    for ($step = 0; $step -le $steps; $step++) {
        $t = $step / $steps
        if (& $IsVisible $t) {
            $run.Add((Get-ArcPoint $t))
            continue
        }
        if ($run.Count -ge 2) { $Graphics.DrawLines($arc, $run.ToArray()) }
        $run.Clear()
    }
    if ($run.Count -ge 2) { $Graphics.DrawLines($arc, $run.ToArray()) }

    $Graphics.Restore($state)
}

# Creates a transparent picture ready to draw on, with anti-aliasing.
function New-Canvas([int]$Width, [int]$Height) {
    $bitmap = New-Object System.Drawing.Bitmap $Width, $Height, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $graphics.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
    $graphics.Clear([System.Drawing.Color]::Transparent)
    return @($bitmap, $graphics)
}

New-Item -ItemType Directory -Force $OutputDirectory | Out-Null
New-Item -ItemType Directory -Force $FramesDirectory | Out-Null

# logo.png: the mark, then the name
$bitmap, $graphics = New-Canvas $LogoWidth $LogoHeight
Draw-Mark $graphics 2 2 36 $TextColor 6.5 5 { param($t) $true }
$font = New-Object System.Drawing.Font "Segoe UI", 22, ([System.Drawing.FontStyle]::Bold), ([System.Drawing.GraphicsUnit]::Pixel)
$brush = New-Object System.Drawing.SolidBrush $TextColor
$graphics.DrawString("Aethra", $font, $brush, 44, 2)
$bitmap.Save((Join-Path $OutputDirectory "logo.png"), [System.Drawing.Imaging.ImageFormat]::Png)
$graphics.Dispose()
$bitmap.Dispose()

# startup.gif frames: the mark at the right, its arc swept by a dash that comes in from the left and leaves at the right
$dash = 0.6
for ($frame = 0; $frame -lt $FrameCount; $frame++) {
    $progress = $frame / $FrameCount
    $eased = 0.5 - 0.5 * [Math]::Cos([Math]::PI * $progress)
    $start = -$dash + (1 + $dash) * $eased
    $bitmap, $graphics = New-Canvas $MovieWidth $MovieHeight
    $visible = { param($t) $t -ge $start -and $t -le $start + $dash }.GetNewClosure()
    Draw-Mark $graphics ($MovieWidth - 64 - 8) 8 64 $TrackColor 5 5 $visible
    $bitmap.Save((Join-Path $FramesDirectory ("frame-{0:D2}.bmp" -f $frame)), [System.Drawing.Imaging.ImageFormat]::Bmp)
    $graphics.Dispose()
    $bitmap.Dispose()
}

Write-Output "logo.png and $FrameCount frames written"
