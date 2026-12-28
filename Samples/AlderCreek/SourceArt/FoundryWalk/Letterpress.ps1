# Original illustrations for the district. Sizes are defined in atlas pixels.
param([Parameter(Mandatory=$true)][string]$Work)
. "$PSScriptRoot/../PrintShop.ps1" -Work $Work
$paper='#FAE3B2'
$gilt='#F2AF48'
$wine='#8F3222'
$pine='#133432'
$ink='#142B3A'
$teal='#317C73'
$blue='#346383'
$rust='#D76334'
$mint='#94C5AD'
$cream='#FFF0C9'
$rng=[Random]::new(94702)
function Add-Pine([float]$x,[float]$y,[float]$h,$color) {
    $w=$h*.157
    Add-Block ($x-$w*.089) ($y-$h*.5) ($w*.176) ($h*.52) $color
    foreach($i in 0..3){
        $a=$y-$h+$i*.166*$h
        $b=$a+.407*$h
        $r=$w*(.54+$i*.191)
        Add-Cut $color @($x,$a,($x-$r),$b,$x,($b-.07*$h),($x+$r),$b)
    }
}
function Add-Landscape([int]$style) {
    $dark=@($ink,$pine,$wine,$ink)[$style]
    $background=@($blue,$mint,$gilt,$teal)[$style]
    $middle=@('#396B80','#397D6F','#B5492F','#164758')[$style]
    Add-Block 0 0 512 1152 $dark
    Add-Block 14 285 484 565 $background
    Add-Oval 116 352 280 280 @($cream,$paper,'#FADF99',$gilt)[$style]
    for($i=0;$i -lt 21;$i++){
        $a=$rng.Next(32,481);$b=$rng.Next(312,481)
        $w=$rng.Next(3,7)
        if($style%2 -eq 0){ Add-Oval $a $b $w $w $cream }
        elseif($i -lt 4){ Add-Stroke $cream 4 $a $b ([math]::Min(481,$a+89)) $b }
    }
    Add-Cut $middle @(14,550,68,487,111,562,228,458,285,497,318,476,429,577,498,512,498,803,14,803)
    Add-Cut $paper @(175,507,228,458,285,497,246,485,226,509,220,481)
    Add-Cut $dark @(14,588,104,611,185,675,335,606,419,586,498,552,498,850,14,850)
    Add-Cut $background @(130,688,421,674,266,713,236,738,440,839,90,839,184,759,192,728,323,697)
    for($i=0;$i -lt 16;$i++){
        $x=$rng.Next(70,443)
        if($x -gt 156 -and $x -lt 345){continue}
        Add-Pine $x ($rng.Next(655,730)) ($rng.Next(89,196)) $dark
    }
    Add-Pine 85 803 355 $dark
    Add-Pine 408 795 252 $dark
    Add-Letter 'ALDER CREEK' 256 91 89 435 $cream
    Add-Stroke $gilt 4 71 152 441 152
    Add-Letter @('At the movies','Market day','Harvest fair','Music nights')[$style] 256 215 83 419 $gilt $true
    Add-Letter @('ORPHEUM','FARM FRESH','APPLE DAYS','JAZZ CLUB')[$style] 256 939 110 446 $paper
    Add-Letter @('FRI  /  SAT','SATURDAY','SEPTEMBER','THURSDAYS')[$style] 256 1048 67 391 $gilt
    Add-Frame 512 1152 $gilt 17 7
    foreach($x in 48,464){foreach($y in 48,1103){Add-Oval ($x-6) ($y-6) 12 12 $paper}}
}
Start-PrintPage 2048 2048
for($j=0;$j -lt 4;$j++){
    $g.ResetTransform()
    $g.TranslateTransform(512*$j,0)
    Add-Landscape $j
    $g.TranslateTransform(0,1152)
    Add-Block 0 0 512 512 @($pine,$wine,$blue,$ink)[$j]
    Add-Frame 512 512 $gilt 14 6
    Add-Letter @('HANSEN','ALDER','FOOTHILL','ELM HOUSE')[$j] 256 87 93 413 $cream
    Add-Oval 123 123 266 266 $paper
    if($j -eq 0){
        Add-Stroke $wine 36 151 303 361 217
        Add-Cut $wine @(314,172,361,187,369,227,338,254,294,236,338,219)
        Add-Oval 173 245 29 29 $paper
    }elseif($j -eq 1){
        Add-Block 220 154 72 206 $pine
        Add-Block 150 222 212 69 $pine
        Add-Oval 237 236 38 38 $paper
    }elseif($j -eq 2){
        Add-Cut $blue @(143,223,256,146,369,223)
        foreach($x in 174,222,268,316) {Add-Block $x 233 23 88 $blue}
        Add-Block 157 330 198 18 $blue
    }else{
        Add-Oval 196 155 120 111 $wine
        Add-Oval 220 178 72 61 $paper
        Add-Block 239 243 33 117 $wine
        Add-Block 260 320 45 28 $wine
    }
    Add-Letter @('HARDWARE','PHARMACY','TRUST','VACANCY')[$j] 256 433 87 438 $cream
    $g.TranslateTransform(0,512)
    Add-Block 0 0 512 384 $paper
    Add-Frame 512 384 $pine 12 8
    Add-Letter @('WALK','MARKET','ORPHEUM','MAIN ST')[$j] 256 91 115 420 $pine
    Add-Stroke $wine 7 58 161 454 161
    Add-Letter @('YOUR BIKE','8 AM - NOON','BOX OFFICE','ALDER CREEK')[$j] 256 247 96 430 $wine
    Add-Letter @('PEDESTRIAN ZONE','SATURDAYS','FRIDAY & SATURDAY','HISTORIC DISTRICT')[$j] 256 329 36 407 $pine
}
Write-PrintPage 'district'
Start-PrintPage 2048 1024
for($j=0;$j -lt 4;$j++){
    $g.ResetTransform()
    $g.TranslateTransform(512*$j,0)
    $bg=@($wine,$ink,$pine,$blue)[$j]
    Add-Block 0 0 512 682 $bg
    Add-Frame 512 682 $paper 18 7
    Add-Letter @('Redbird','Westbound','High valley','Home town')[$j] 256 103 105 415 $cream $true
    Add-Oval 80 175 352 352 $gilt
    if($j -eq 0){
        Add-Block 139 289 202 143 $paper
        Add-Oval 139 371 202 97 $paper
        Add-Oval 297 284 117 111 $cream
        Add-Oval 323 299 72 75 $gilt
        Add-Oval 139 266 202 48 $cream
        Add-Oval 149 275 182 33 '#4F291E'
        Add-Oval 96 445 290 37 $paper
        foreach($a in 196,243,291){Add-Stroke $cream 6 $a 253 ($a-14) 207}
    }elseif($j -eq 1){
        Add-Cut $blue @(79,377,152,231,221,292,350,195,446,386,443,425,72,425)
        foreach($x in 64,130,196,262,328){Add-Block $x 329 53 80 $wine;Add-Block ($x+3) 336 46 19 $paper}
        Add-Block 56 415 380 11 $ink
        Add-Block 41 468 427 66 $ink
    }elseif($j -eq 2){
        foreach($x in 141,259,204){Add-Oval $x (230+$x%92) 127 148 '#B33D24';Add-Oval ($x+54) (199+$x%92) 70 43 $pine}
    }else{
        Add-Cut $rust @(104,375,279,232,397,363,385,402,120,419)
        Add-Block 147 335 225 110 $cream
        Add-Block 250 355 51 91 $ink
        foreach($x in 166,210,320){Add-Block $x 360 29 38 $blue}
        Add-Pine 125 479 241 $pine
        Add-Pine 353 498 196 $pine
    }
    Add-Letter @('FRESH ROAST','NIGHT TRAIN','APPLE ORCHARD','ALDER CREEK')[$j] 256 577 83 435 $paper
    Add-Letter @('25 CENTS  /  REFILLS','TRAVEL BY RAIL','LOCAL GROWN','SINCE 1896')[$j] 256 636 35 388 $paper
    $g.TranslateTransform(0,682)
    Add-Block 0 0 512 342 $cream
    Add-Frame 512 342 $wine 13 7
    Add-Letter @('Sugar','Fresh milk','House blend','Cinnamon')[$j] 256 108 106 437 $wine $true
    Add-Letter 'REDBIRD   /   FOUNTAIN' 256 236 46 421 $pine
}
Write-PrintPage 'cafe'
$faces.Dispose()
