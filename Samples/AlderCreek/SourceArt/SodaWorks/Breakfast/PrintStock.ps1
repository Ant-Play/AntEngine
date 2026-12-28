# Original Redbird print sheets. Run offline in the same work directory as Breakfast.py.
param([Parameter(Mandatory=$true)][string]$Work)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$dst=(Resolve-Path -LiteralPath $Work).Path
$paper='#F0E2BF'
$blue='#123839'
$red='#99362B'
$amber='#E8B85B'
$ink='#2C2721'
$fontSet=[System.Drawing.Text.PrivateFontCollection]::new()
$fontSet.AddFontFile((Resolve-Path "$PSScriptRoot/../../Fonts/Lobster-Regular.ttf").Path)
$fontSet.AddFontFile((Resolve-Path "$PSScriptRoot/../../Fonts/BebasNeue-Regular.ttf").Path)
$atlas=[System.Drawing.Bitmap]::new(2048,2048,[System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
$canvas=[System.Drawing.Graphics]::FromImage($atlas)
$canvas.TextRenderingHint='AntiAliasGridFit'
$canvas.SmoothingMode='AntiAlias'
function New-StockInk($color){
    return [System.Drawing.SolidBrush]::new([System.Drawing.ColorTranslator]::FromHtml($color))
}
function Set-StockBlock($color,$x,$y,$width,$height){
    $brush=New-StockInk $color
    $canvas.FillRectangle($brush,[int]$x,[int]$y,[int]$width,[int]$height)
    $brush.Dispose()
}
function Set-StockCircle($color,$x,$y,$diameter){
    $brush=New-StockInk $color
    $canvas.FillEllipse($brush,[int]$x,[int]$y,[int]$diameter,[int]$diameter)
    $brush.Dispose()
}
function Set-StockCell([int]$index,$color){
    $canvas.ResetTransform()
    $canvas.TranslateTransform(512*($index%4),1024*[math]::Floor($index/4))
    Set-StockBlock $color 0 0 512 1024
}
function Write-StockText([string]$line,[int]$top,[int]$size,$color,$face='Bebas Neue',[int]$center=256,[int]$limit=452){
    $brush=New-StockInk $color
    $family=$fontSet.Families | Where-Object {$_.Name -eq $face} | Select-Object -First 1
    if(-not $family){$family=$face}
    do {
        $font=[System.Drawing.Font]::new($family,[single]$size,[System.Drawing.FontStyle]::Regular,[System.Drawing.GraphicsUnit]::Pixel)
        $width=$canvas.MeasureString($line,$font).Width
        if($width -le $limit -or $size -le 10){break}
        $font.Dispose()
        $size--
    }while($true)
    $canvas.DrawString($line,$font,$brush,[single]($center-$width*.5),[single]$top)
    $font.Dispose()
    $brush.Dispose()
}
function Add-StockFrame($color){
    foreach($x in @(18,488)){Set-StockBlock $color $x 18 6 988}
    foreach($y in @(18,1000)){Set-StockBlock $color 18 $y 476 6}
}
Set-StockCell 0 $paper
Add-StockFrame $red
Write-StockText 'Redbird' 36 104 $red 'Lobster'
Write-StockText 'COFFEE SHOP    /    ALDER CREEK' 178 32 $blue
Set-StockBlock $blue 28 234 456 147
Write-StockText 'TODAY ONLY' 247 88 $paper
Write-StockText 'COUNTER SPECIALS' 339 30 $amber
$lineNo=0
foreach($offer in @('CHERRY PIE    4.50','MALT SHAKE    3.25','FRESH LIMEADE    2.75','COFFEE    1.25')){
    Write-StockText $offer (408+99*$lineNo) 54 $blue
    Set-StockBlock $red 68 (485+99*$lineNo) 376 2
    $lineNo++
}
Write-StockText 'Made here daily' 826 53 $red 'Lobster'
Write-StockText 'OPEN  6 AM   -   9 PM' 924 31 $blue
Set-StockCell 1 '#F3ECCF'
Write-StockText 'REDBIRD' 26 77 $ink 'Courier New'
Write-StockText 'CASH SALE    1028' 128 39 $ink 'Courier New'
Write-StockText 'COUNTER 3    10:18' 182 35 $ink 'Courier New'
Set-StockBlock $ink 36 244 438 4
$lineNo=0
foreach($line in @('1  COFFEE    1.25','1  PIE       4.50','1  LIMEADE   2.75','','   TAX       0.68','   TOTAL     9.18','   CASH     10.00','   CHANGE    0.82')){
    if($line){Write-StockText $line (288+$lineNo*58) 40 $ink 'Courier New'}
    $lineNo++
}
Write-StockText 'THANK YOU' 831 53 $ink 'Courier New'
Write-StockText 'PLEASE COME AGAIN' 914 29 $ink 'Courier New'
for($j=0;$j -lt 2;$j++){
    Set-StockCell (2+$j) @('#EFD8A1','#D9E8DF')[$j]
    Add-StockFrame $red
    Write-StockText 'GUEST CHECK' 33 62 $blue
    Write-StockText ('No.   '+(04136+$j)) 117 42 $red 'Courier New'
    Set-StockBlock $blue 20 185 472 3
    Write-StockText 'TABLE       SERVER       TIME       GUESTS' 189 23 $blue
    Write-StockText @('3     Nora    10:18   1','6     Nora    10:31   2')[$j] 234 38 '#394873' 'Segoe Print'
    for($i=0;$i -lt 9;$i++){Set-StockBlock $blue 29 (310+$i*70) 454 2}
    foreach($x in @(77,395,440)){Set-StockBlock $blue $x 310 2 560}
    $k=0
    foreach($line in @('1  Coffee','1  Pie + cream','1  Limeade','    no ice')){
        if($j -eq 1){$line=@('2  Breakfast','2  Toast','1  Tea','1  Malt')[ $k ]}
        Write-StockText $line (318+$k*70) 42 '#324273' 'Segoe Print' 213 333
        $k++
    }
    Write-StockText 'PLEASE PAY AT REGISTER' 913 33 $blue
}
foreach($i in @(4,5)){
    Set-StockCell $i @('#F2DBA8','#274C48')[$i-4]
    $fg=@($red,$paper)[$i-4]
    Add-StockFrame $fg
    for($j=0;$j -lt 5;$j++){
        Set-StockBlock $fg 34 (42+11*$j) 444 4
        Set-StockBlock $fg 34 (935+11*$j) 444 4
    }
    Write-StockText 'Redbird' 160 115 $fg 'Lobster'
    Set-StockCircle $fg 159 369 194
    Set-StockCircle @('#F2DBA8','#274C48')[$i-4] 169 379 174
    Write-StockText 'R' 392 106 $fg 'Lobster'
    Write-StockText @('CANE SUGAR','RAW SUGAR')[$i-4] 630 81 $fg
    Write-StockText 'NET WT    4 g' 796 43 $fg
}
Set-StockCell 6 $red
Add-StockFrame $paper
Write-StockText 'ALDER CREEK' 78 63 $paper
Set-StockCircle $amber 116 221 280
Set-StockCircle $red 135 240 242
Write-StockText 'R' 232 174 $paper 'Lobster'
Write-StockText 'Coffee' 526 122 $paper 'Lobster'
Write-StockText 'HOUSE ROAST' 726 64 $amber
Write-StockText 'ROASTED IN THE VALLEY' 862 31 $paper
Set-StockCell 7 $blue
Add-StockFrame $amber
Write-StockText 'HOMEMADE' 59 63 $paper
Write-StockText 'Berry' 221 128 $amber 'Lobster'
Write-StockText 'CAKE' 382 176 $paper
Write-StockText '4.50' 678 146 $amber
Write-StockText 'BY THE SLICE' 876 44 $paper
$canvas.Dispose()
$atlas.Save((Join-Path $dst 'tickets.png'),[System.Drawing.Imaging.ImageFormat]::Png)
$atlas.Dispose()
$fontSet.Dispose()
