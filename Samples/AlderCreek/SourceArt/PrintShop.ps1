param([Parameter(Mandatory=$true)][string]$Work)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$dest=Join-Path $Work 'press'
$null=New-Item -Path $dest -ItemType Directory -Force
$faces=[Drawing.Text.PrivateFontCollection]::new()
foreach($name in 'BebasNeue-Regular','Lobster-Regular'){
    $faces.AddFontFile((Resolve-Path -LiteralPath "$PSScriptRoot/Fonts/$name.ttf").Path)
}
function Start-PrintPage([int]$W,[int]$Height){
    $script:image=[Drawing.Bitmap]::new($W,$Height,[Drawing.Imaging.PixelFormat]::Format24bppRgb)
    $script:g=[Drawing.Graphics]::FromImage($script:image)
    $g.SmoothingMode='AntiAlias'
    $g.TextRenderingHint='AntiAliasGridFit'
    $g.Clear([Drawing.ColorTranslator]::FromHtml('#221F1B'))
}
function Write-PrintPage($name){
    $image.Save((Join-Path $dest "$name.png"),[Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose()
    $image.Dispose()
}
function New-Ink($color){
    return [Drawing.SolidBrush]::new([Drawing.ColorTranslator]::FromHtml($color))
}
function Add-Block([float]$x,[float]$y,[float]$w,[float]$h,$c){
    $ink=New-Ink $c
    $g.FillRectangle($ink,$x,$y,$w,$h)
    $ink.Dispose()
}
function Add-Oval([float]$x,[float]$y,[float]$w,[float]$h,$c){
    $ink=New-Ink $c
    $g.FillEllipse($ink,$x,$y,$w,$h)
    $ink.Dispose()
}
function Add-Stroke($c,[float]$w,[float]$x,[float]$y,[float]$u,[float]$v){
    $pen=[Drawing.Pen]::new([Drawing.ColorTranslator]::FromHtml($c),$w)
    $g.DrawLine($pen,$x,$y,$u,$v)
    $pen.Dispose()
}
function Add-Cut($c,[float[]]$xy) {
    $p=[Drawing.PointF[]]::new($xy.Length/2)
    for ($i=0;$i -lt $xy.Length;$i+=2) {$p[$i/2]=[Drawing.PointF]::new($xy[$i],$xy[$i+1])}
    $ink=New-Ink $c
    $g.FillPolygon($ink,$p)
    $ink.Dispose()
}
function Add-Letter([string]$word,[float]$x,[float]$y,[int]$size,[float]$width,$c,[bool]$scripted=$false){
    $family=if ($scripted) {'Lobster'} else {'Bebas Neue'}
    $type=$faces.Families | Where-Object Name -eq $family|Select-Object -First 1
    if(!$type){throw "Font missing $family"}
    $f=[Drawing.Font]::new($type,[float]$size,[Drawing.FontStyle]::Regular,[Drawing.GraphicsUnit]::Pixel)
    $b=$g.MeasureString($word,$f)
    if($b.Width -gt $width){
        $f.Dispose()
        $f=[Drawing.Font]::new($type,[float]($size*$width/$b.Width),[Drawing.FontStyle]::Regular,[Drawing.GraphicsUnit]::Pixel)
        $b=$g.MeasureString($word,$f)
    }
    $ink=New-Ink $c
    $g.DrawString($word,$f,$ink,[float]($x-$b.Width/2),[float]($y-$b.Height/2))
    $ink.Dispose()
    $f.Dispose()
}
function Add-Frame([float]$w,[float]$h,$c,[int]$edge=12,[int]$thickness=4){
    $pen=[Drawing.Pen]::new([Drawing.ColorTranslator]::FromHtml($c),[float]$thickness)
    $g.DrawRectangle($pen,[float]$edge,[float]$edge,[float]($w-2*$edge),[float]($h-2*$edge))
    $pen.Dispose()
}
