# Original printed atlas pages for the four commercial frontages and the cinema.
# Typeface files are distributed in SourceArt/Fonts under the OFL.
param([Parameter(Mandatory=$true)][string]$Work)
. "$PSScriptRoot/../PrintShop.ps1" -Work $Work
$cream='#FBEAC2'
$wine='#A03526'
$orange='#E95B31'
$gold='#EAB650'
$navy='#14283D'
$inkgreen='#173935'
$blue='#1E5460'
$sky='#9AC9C3'
$paper='#F6D99B'
$black='#12212C'
function Add-Poster([int]$n){
    $rnd=[Random]::new(46+$n)
    Add-Block 0 0 1024 1344 $cream
    if($n -eq 0){
        Add-Block 22 22 980 1120 $orange
        Add-Oval 348 197 563 563 $gold
        for($i=0;$i -lt 8;$i++){ Add-Block 316 (480+34*$i) 609 (3+3*$i) $orange }
        Add-Cut '#AD3626' @(20,502,142,454,213,498,325,430,357,445,438,395,590,582,694,481,766,532,876,416,1004,444,1004,886,20,886)
        Add-Cut $navy @(20,535,129,561,168,519,251,619,330,597,489,739,679,679,718,566,799,557,876,592,1004,528,1004,1088,20,1088)
        for($i=0;$i -lt 21;$i++){
            $x=$rnd.Next(35,980);$y=$rnd.Next(688,807);$h=$rnd.Next(32,121)
            Add-Cut '#0E2030' @($x,($y-$h),($x-20),$y,($x+20),$y)
        }
        Add-Cut $black @(21,878,1004,669,1004,1165,21,1165)
        Add-Cut $cream @(21,1000,1003,717,1003,738,21,1089)
        Add-Cut $orange @(21,1040,1003,725,1003,734,21,1078)
        for($j=0;$j -lt 8;$j++){
            $x=205+89*$j;$y=504-17*$j
            Add-Oval $x $y (175-14*$j) (94-8*$j) $cream
        }
        foreach($x in 311,434,557,680,803){
            $y=722-.195*($x-311)
            Add-Block $x $y 121 94 $wine
            Add-Block $x ($y-7) 121 15 $black
            for($k=0;$k -lt 4;$k++){Add-Block ($x+9+27*$k) ($y+15) 19 29 $paper}
            Add-Block $x ($y+64) 121 7 $gold
        }
        Add-Block 195 624 121 225 $navy
        Add-Block 210 634 36 60 $paper
        Add-Block 256 634 36 60 $paper
        Add-Block 118 684 173 142 $black
        Add-Block 145 586 45 116 $black
        Add-Block 133 569 69 29 $black
        Add-Oval 62 673 135 147 $gold
        Add-Oval 70 681 120 131 $black
        Add-Oval 92 698 48 49 $cream
        Add-Oval 102 708 29 29 $gold
        foreach($x in 154,240,325,408){
            $y=793-.19*($x-154)
            Add-Oval $x $y 77 77 $gold
            Add-Oval ($x+6) ($y+6) 65 65 $black
            Add-Oval ($x+27) ($y+27) 23 23 $cream
        }
        Add-Block 22 23 980 63 $black
        Add-Letter 'AN ORPHEUM PREMIERE    /    CINEMASCOPE' 512 56 44 911 $paper
        Add-Letter 'The Long Way' 492 149 117 870 $navy $true
        Add-Letter 'WEST' 503 337 237 919 $navy
        Add-Letter 'WEST' 495 329 237 919 $cream
        Add-Letter 'THE LAST TRAIN LEAVES AT MIDNIGHT' 512 1123 54 906 $cream
    }else{
        Add-Block 22 22 980 1124 $navy
        for($i=0;$i -lt 112;$i++){
            $r=$rnd.Next(2,6)
            Add-Oval $rnd.Next(31,985) $rnd.Next(43,772) $r $r $cream
        }
        Add-Oval 151 274 543 543 $cream
        Add-Oval 277 256 445 440 $gold
        Add-Cut $blue @(22,513,284,674,441,578,688,719,846,593,1002,621,1002,987,22,987)
        Add-Cut $black @(22,606,273,742,399,673,527,801,794,685,1002,638,1002,1100,22,1100)
        Add-Block 22 781 980 356 '#267E80'
        for($i=0;$i -lt 95;$i++){Add-Block $rnd.Next(47,897) $rnd.Next(795,1063) $rnd.Next(11,87) $rnd.Next(2,7) @($blue,$sky,$cream,$inkgreen)[$i%4]}
        Add-Cut $paper @(694,490,22,339,22,629)
        Add-Cut $black @(585,780,1002,671,1002,1094,431,1084)
        Add-Cut $cream @(660,768,691,530,758,530,789,749)
        Add-Cut $orange @(669,687,679,607,769,639,781,718)
        Add-Block 679 487 91 49 $gold
        Add-Block 668 532 112 11 $black
        Add-Cut $orange @(656,487,723,437,798,487)
        Add-Block 722 403 5 44 $cream
        Add-Cut $black @(115,947,512,912,440,996,173,996)
        Add-Cut $cream @(349,603,349,899,157,899)
        Add-Cut $orange @(359,670,487,896,359,896)
        Add-Block 22 1066 980 104 $black
        Add-Letter 'AN ALDER PICTURES PRODUCTION' 512 67 45 911 $gold
        Add-Letter 'Beacon Bay' 508 194 176 892 $black $true
        Add-Letter 'Beacon Bay' 502 186 176 892 $cream $true
        Add-Letter 'THE LIGHT BEYOND THE STORM' 512 1117 58 890 $cream
    }
    Add-Letter @('FRI  +  SAT     7.30 PM','SUNDAY MATINEE     2 PM')[$n] 512 1225 66 921 $wine
    Add-Letter 'ORPHEUM   /   ALDER CREEK    *    ADMIT ONE' 512 1299 31 911 $navy
    Add-Frame 1024 1344 $navy 10 4
}
Start-PrintPage 2048 2048
foreach($j in 0,1){
    $g.ResetTransform();$g.TranslateTransform([float](1024*$j),0)
    Add-Poster $j
    $g.TranslateTransform(0,1344)
    Add-Block 0 0 1024 704 $inkgreen
    Add-Frame 1024 704 $gold 20 4
    Add-Frame 1024 704 $gold 32 2
    Add-Letter @('Tonight','Sunday')[$j] 512 163 170 920 $cream $true
    Add-Letter @('THE LONG WAY WEST','BEACON BAY')[$j] 512 365 119 920 $gold
    Add-Block 120 478 784 3 $gold
    Add-Letter @('SCREEN 1   *   7.30 PM','SCREEN 2   *   2.00 PM')[$j] 512 561 69 898 $cream
}
Write-PrintPage 'orpheum'

# Trade posters, individual package labels, shop transoms and opening times.
Start-PrintPage 2048 2048
for($j=0;$j -lt 4;$j++){
    $g.ResetTransform();$g.TranslateTransform([float](512*$j),0)
    $dark=@('#144457','#144B38','#1D3446','#932919')[$j]
    $light=@('#FFCA78','#F2DAAA','#F5C775','#FCE5A3')[$j]
    Add-Block 0 0 512 736 $dark
    Add-Frame 512 736 $light 15 4
    Add-Frame 512 736 $light 24 1
    Add-Letter @('Hansen','Alder','Foothill','Elm House')[$j] 256 103 103 437 $light $true
    Add-Letter @('PAINT WORKS','APOTHECARY','TRUST CO.','MOTOR LODGE')[$j] 256 195 64 408 $cream
    Add-Oval 103 256 306 306 $light
    if ($j -eq 0) {
        Add-Block 165 347 179 152 $wine
        Add-Oval 165 474 179 46 $wine
        Add-Oval 165 320 179 48 $black
        Add-Block 188 380 132 75 $cream
        Add-Letter 'COLOR' 254 421 54 115 $wine
        Add-Stroke $black 21 291 353 341 267
        Add-Block 300 261 81 47 $wine
    }elseif($j -eq 1){
        Add-Block 222 304 68 209 $dark
        Add-Block 151 375 210 67 $dark
        Add-Block 243 325 26 167 $light
        Add-Block 172 396 168 25 $light
    }elseif($j -eq 2){
        Add-Cut $dark @(125,370,256,292,387,370)
        Add-Block 148 379 216 13 $dark
        foreach($x in 165,217,269,321){Add-Block $x 398 21 81 $dark}
        Add-Block 148 486 216 13 $dark
        Add-Block 133 504 246 12 $dark
    }else{
        Add-Cut $dark @(135,457,256,289,332,426,379,403,407,471,154,492)
        Add-Cut $cream @(213,350,256,289,302,371,252,336,237,376)
        Add-Stroke $dark 8 143 502 354 502
    }
    Add-Letter @('MIXED HERE','SODA FOUNTAIN','SAVE TODAY','WEEKLY RATES')[$j] 256 621 54 445 $cream
    Add-Letter 'ALDER CREEK    *    CALIFORNIA' 256 681 26 405 $light
    $g.TranslateTransform(0,736)
    Add-Block 0 0 512 224 $light
    Add-Frame 512 224 $dark 13 5
    Add-Letter @('TOOLS + TACKLE','PRESCRIPTIONS','SAVINGS','ROOMS')[$j] 256 93 69 441 $dark
    Add-Letter @('KEYS CUT HERE','LOCAL DELIVERY','SINCE 1926','VACANCY')[$j] 256 165 37 412 $wine
    $g.TranslateTransform(0,224)
    for($i=0;$i -lt 3;$i++){
        $paperColor=@($cream,$light,'#E7D7AB')[$i]
        Add-Block 0 0 512 252 $paperColor
        Add-Frame 512 252 $dark 9 7
        Add-Block 26 25 460 45 $dark
        Add-Letter @('HANSEN COLOR CO.', 'ALDER CREEK DRUG CO.', 'FOOTHILL TRUST', 'ELM HOUSE')[$j] 256 54 38 411 $cream
        $word=@('Alpine Blue','Barn Red','Sea Foam','Lavender','Peppermint','Rose Water','Accounts','Savings','Bonds','Mail','Keys','Service')[$j*3+$i]
        Add-Letter $word 256 128 72 442 $wine $true
        Add-Block 51 183 410 3 $dark
        Add-Letter @('MADE IN CALIFORNIA','PURE BOTANICAL BLEND','ALDER CREEK BRANCH','FRONT OFFICE')[$j] 256 215 31 408 $dark
        $g.TranslateTransform(0,252)
    }
    Add-Block 0 0 512 332 $dark
    Add-Frame 512 332 $light 19 7
    Add-Letter @('Hansen','Alder','Member','Welcome')[$j] 256 95 92 446 $cream $true
    Add-Letter @('MON - SAT    8 TO 6','OPEN DAILY   8 TO 8','MON - FRI   9 TO 4','RING FOR SERVICE')[$j] 256 214 58 404 $light
    Add-Letter @('101','105','109','113')[$j] 256 276 38 210 $cream
}
Write-PrintPage 'south'

# Distinct easel menus and enamel trade panels for the north pavement.
Start-PrintPage 2048 2048
foreach($j in 0,1){
    $g.ResetTransform();$g.TranslateTransform([float](1024*$j),0)
    $b=@('#213932','#2A373B')[$j]
    Add-Block 0 0 1024 1360 $b
    Add-Frame 1024 1360 $cream 34 4
    Add-Frame 1024 1360 $gold 48 3
    Add-Letter @('Fresh today','Blue Plate')[$j] 512 167 149 842 $cream $true
    Add-Block 140 309 744 6 $gold
    if ($j -eq 0){
        foreach($x in 0,1,2){
            $g.TranslateTransform([float](276+240*$x),530)
            $g.RotateTransform(-18)
            Add-Oval -91 -154 182 308 '#B56636'
            Add-Oval -85 -144 170 288 $gold
            foreach($y in -89,-32,25,82){Add-Stroke $cream 16 -51 $y 51 ($y-33)}
            $g.RotateTransform(18)
            $g.TranslateTransform([float](-276-240*$x),-530)
        }
    }else{
        Add-Oval 198 582 628 117 '#8FBDB2'
        Add-Oval 188 563 648 112 $cream
        Add-Cut $gold @(227,425,757,452,779,567,373,618)
        Add-Cut $wine @(254,447,755,474,767,550,378,591)
        foreach($x in 329,401,473,545,617,689){Add-Oval $x 401 76 64 $orange}
        Add-Cut $paper @(233,416,489,338,744,409,774,447,402,490)
        foreach($x in 333,431,529,627){Add-Stroke '#C58B40' 11 $x 398 ($x+41) 433}
    }
    foreach($y in 0,1,2){
        $menu=@('BUTTER CROISSANT    2.50','SOURDOUGH    5.00','MORNING BUN    3.25','CHERRY PIE    4.50','FRESH COFFEE    2.00','BLUE PLATE    8.75')
        Add-Letter $menu[$j*3+$y] 512 (787+125*$y) 89 812 $cream
    }
    Add-Block 138 1145 748 4 $gold
    Add-Letter @('From our oven','All day breakfast')[$j] 512 1234 71 804 $gold $true
    $g.TranslateTransform(0,1360)
    Add-Block 0 0 1024 688 @($wine,$inkgreen)[$j]
    Add-Frame 1024 688 $gold 22 7
    Add-Letter @('Marigold','Valley')[$j] 512 195 165 885 $cream $true
    Add-Letter @('BAKED HERE DAILY','MARKET')[$j] 512 403 126 885 $gold
    Add-Block 122 518 780 6 $gold
    Add-Letter @('BREAD   *   PIES   *   PASTRY','GROCERY   *   LOCAL PRODUCE')[$j] 512 593 57 885 $cream
}
Write-PrintPage 'north'

Start-PrintPage 2048 1024
foreach($j in 0,1,2,3){
    $g.ResetTransform();$g.TranslateTransform([float](512*$j),0)
    $dark=@($wine,$inkgreen,$blue,$navy)[$j]
    Add-Block 0 0 512 600 $dark
    Add-Frame 512 600 $cream 18 4
    Add-Frame 512 600 $gold 27 2
    Add-Letter @('Redbird','Canyon','Redbird','Summit')[$j] 256 104 91 425 $cream $true
    Add-Letter @('LUNCH CAR','COFFEE','ICE COLD','ROASTERY')[$j] 256 197 64 422 $gold
    Add-Oval 135 242 242 223 $cream
    if($j -eq 2){
        Add-Cut $orange @(203,308,306,308,288,423,223,423)
        Add-Stroke $dark 9 275 351 305 261
        Add-Oval 199 299 110 24 $dark
    }else{
        Add-Oval 253 312 85 67 $dark
        Add-Oval 259 320 67 49 $cream
        Add-Oval 168 396 172 17 $dark
        Add-Cut $dark @(186,311,292,311,282,383,255,398,217,398,196,381)
        Add-Oval 185 300 108 22 $dark
        Add-Oval 195 305 88 10 $gold
        foreach($x in 217,239,261){Add-Stroke $dark 4 $x 291 ($x+6) 264}
    }
    Add-Letter @('PICK UP HERE','MOUNTAIN BLEND','CHERRY SODA','DARK ROAST')[$j] 256 524 54 415 $cream
    $g.TranslateTransform(0,600)
    Add-Block 0 0 512 182 $cream
    Add-Frame 512 182 $dark 12 7
    Add-Letter @('CLEAN CUPS','ESPRESSO','MALTED MILK','HOUSE BLEND')[$j] 256 80 74 427 $dark
    Add-Letter 'REDBIRD    /    EST. 1948' 256 132 26 440 $wine
    $g.TranslateTransform(0,182)
    Add-Block 0 0 512 242 $dark
    Add-Frame 512 242 $cream 13 4
    Add-Letter @('FRESH COFFEE','TAKE OUT','MAIN STREET','SERVICE LANE')[$j] 256 98 81 425 $cream
    Add-Letter @('ALWAYS BREWING','ORDERS AT COUNTER','100    BLOCK','DELIVERIES    6 AM')[$j] 256 175 32 431 $gold
}
Write-PrintPage 'diner'
$faces.Dispose()
