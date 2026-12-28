# Original artwork for the menu slate, record selectors, porcelain signs and stationery.
param([Parameter(Mandatory=$true)][string]$Work)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$dest=(Resolve-Path -LiteralPath $Work).Path
$atlas=[Drawing.Bitmap]::new(2048,2048,[Drawing.Imaging.PixelFormat]::Format24bppRgb)
$canvas=[Drawing.Graphics]::FromImage($atlas)
$canvas.SmoothingMode='AntiAlias'
$canvas.TextRenderingHint='AntiAliasGridFit'
$face=[Drawing.Text.PrivateFontCollection]::new()
foreach($name in @('BebasNeue-Regular','Lobster-Regular')){
    $face.AddFontFile((Resolve-Path "$PSScriptRoot/../Fonts/$name.ttf").Path)
}
function New-RedbirdBrush($hex) {
    return [Drawing.SolidBrush]::new([Drawing.ColorTranslator]::FromHtml($hex))
}
function Add-Rule([int]$x,[int]$y,[int]$w,[int]$h,$c){
    $brush=New-RedbirdBrush $c
    $canvas.FillRectangle($brush,$x,$y,$w,$h)
    $brush.Dispose()
}
function Add-Disc([int]$x,[int]$y,[int]$r,$c){
    $brush=New-RedbirdBrush $c
    $canvas.FillEllipse($brush,[int]($x-$r),[int]($y-$r),[int](2*$r),[int](2*$r))
    $brush.Dispose()
}
function Set-Letter([string]$words,[int]$x,[int]$y,[int]$size,[int]$width,$color,[string]$family='Bebas Neue') {
    $familyName=$face.Families|Where-Object Name -eq $family |Select-Object -First 1
    if(!$familyName){$familyName=$family}
    $brush=New-RedbirdBrush $color
    do{
        $font=[Drawing.Font]::new($familyName,[single]$size,[Drawing.FontStyle]::Regular,[Drawing.GraphicsUnit]::Pixel)
        $bounds=$canvas.MeasureString($words,$font)
        if($bounds.Width -lt $width -or $size -le 8){break}
        $font.Dispose()
        $size--
    }while($true)
    $canvas.DrawString($words,$font,$brush,[single]($x-$bounds.Width/2),[single]($y-$bounds.Height/2))
    $brush.Dispose()
    $font.Dispose()
}
$sea='#154644'
$charcoal='#203734'
$red='#AB3425'
$milk='#F4E7C7'
$gold='#F2B752'
$rose='#ED8963'
$ink='#282527'
$light='#D5E6DB'
Add-Rule 0 0 2048 2048 $milk
Add-Rule 0 0 2048 852 $charcoal
foreach($border in 18,26){
    foreach($x in $border,(2048-$border)){Add-Rule $x $border 2 (852-2*$border) $gold}
    foreach($y in $border,(852-$border)){Add-Rule $border $y (2048-2*$border) 2 $gold}
}
Set-Letter 'Redbird' 415 125 146 620 $milk 'Lobster'
foreach($x in 110,715){Add-Disc $x 247 8 $gold}
foreach($i in 0..2){
    Add-Rule 77 (302+$i*132) 676 2 $gold
    foreach($x in 76,758){Add-Disc $x (303+$i*132) 5 $rose}
    foreach($x in 848,1456){
        Add-Rule $x (325+$i*108) 512 1 '#59746A'
    }
}
Set-Letter 'Baked this morning' 416 738 65 577 $rose 'Lobster'
Add-Rule 806 64 3 719 $gold
Add-Rule 1414 223 2 385 $gold
Set-Letter 'All day breakfast' 1106 132 75 546 $gold 'Lobster'
Set-Letter 'Fountain & pie' 1712 132 75 546 $gold 'Lobster'
$items=@('TWO EGGS & TOAST|5.25','BUTTERMILK STACK|6.50','STEAK & EGGS|12.75','RED FLANNEL HASH|9.50',
    'MALTED CHOCOLATE|4.75','BLACK CHERRY SODA|2.50','VANILLA FLOAT|4.25','LEMON MERINGUE|4.50')
foreach($i in 0..7){
    $x=846+608*[int][Math]::Floor($i/4)
    $y=272+108*($i%4)
    $tokens=$items[$i].Split('|')
    Set-Letter $tokens[0] ($x+185) $y 56 361 $light
    Set-Letter $tokens[1] ($x+451) $y 51 125 $milk
}
Add-Rule 866 644 1090 4 $rose
Set-Letter 'HOT COFFEE   *   FREE REFILLS AT THE COUNTER' 1411 730 49 1094 $milk
# Record slips and coin slot instruction plate.
Add-Rule 0 852 1024 400 $sea
Set-Letter 'Starliner' 514 899 78 700 $milk 'Lobster'
$tracks=@('NIGHT TRAIN','WALK ME HOME','RED RIVER ROAD','SPRING WALTZ','LITTLE LARK','SUNDAY SUN','SIX MILES','MIDNIGHT MOON',
'FRIDAY BLUES','PEACH & RYE','LONG DISTANCE','STAY A WHILE','WELCOME RAIN','GOLDEN BOY','COASTLINE','VALLEY LIGHT')
foreach($i in 0..15){
    $x=28+492*[int][Math]::Floor($i/8)
    $y=947+35*($i%8)
    Add-Rule $x $y 476 32 $milk
    Add-Rule $x $y 63 32 $red
    Set-Letter ([string]([char](65+$i))) ($x+31) ($y+16) 28 49 $milk
    Set-Letter $tracks[$i] ($x+261) ($y+16) 26 343 $ink
    Set-Letter '45' ($x+436) ($y+16) 23 63 $red
}
Add-Rule 1024 852 1024 400 $red
Add-Rule 1040 871 992 362 $milk
Add-Rule 1052 883 968 338 $red
Set-Letter 'RECEIVING' 1536 996 157 898 $milk
Set-Letter 'BAKERY  /  MON - SAT    6 AM - 2 PM' 1536 1145 66 924 $milk
# Upper enamel plates, folded diner cards and bottle wraps.
foreach($i in 0..3){
    $x=512*$i
    $tint=@($red,$sea,$sea,$red)[$i]
    $tone=@($milk,$gold,$milk,$milk)[$i]
    Add-Rule $x 1252 512 796 $tint
    Add-Rule ($x+24) 1276 464 748 $tone
    Add-Rule ($x+29) 1281 454 738 $tint
    Set-Letter 'R E D B I R D' ($x+256) 1355 53 371 $tone
    Add-Disc ($x+256) 1552 139 $tone
    Add-Disc ($x+256) 1552 131 $tint
    Set-Letter (@('Pie','Joe','Menu','Fresh')[$i]) ($x+256) 1549 118 227 $tone 'Lobster'
    Set-Letter (@('BY THE SLICE','BOTTOMLESS','ALL DAY','TOMATO')[$i]) ($x+256) 1770 72 404 $tone
    Set-Letter (@('WARM & HOMEMADE','OUR HOUSE ROAST','BREAKFAST & PIE','KETCHUP')[$i]) ($x+256) 1852 37 392 $tone
    Add-Rule ($x+81) 1913 350 4 $tone
    Set-Letter 'A L D E R   C R E E K' ($x+256) 1965 29 395 $tone
}
$canvas.Dispose()
$face.Dispose()
$atlas.Save((Join-Path $dest 'RedbirdPress.png'),[Drawing.Imaging.ImageFormat]::Png)
$atlas.Dispose()
