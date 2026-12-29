# Botoes do Xbox para a fonte, controle do Xbox 360 para a tela de controles (512x512) e HD no lugar do memory card. Uso: desenha2.ps1 pasta
param([string]$out)
Add-Type -AssemblyName System.Drawing
function Save-Raw($b, $p) { $d = $b.LockBits((New-Object Drawing.Rectangle 0,0,$b.Width,$b.Height), 'ReadOnly', 'Format32bppArgb'); $a = New-Object byte[] ($d.Stride * $b.Height); [Runtime.InteropServices.Marshal]::Copy($d.Scan0, $a, 0, $a.Length); $b.UnlockBits($d); [IO.File]::WriteAllBytes($p, $a) }
function Get-Color($r, $g, $b) { [Drawing.Color]::FromArgb($r, $g, $b) }
function Get-Brush($r, $g, $b) { New-Object Drawing.SolidBrush (Get-Color $r $g $b) }
function New-Canvas($w, $h) { $script:bmp = New-Object Drawing.Bitmap $w,$h; $g = [Drawing.Graphics]::FromImage($script:bmp); $g.SmoothingMode = 'AntiAlias'; $g }
function Save-Small($p, $w, $h) { $f = New-Object Drawing.Bitmap $w,$h; $h2 = [Drawing.Graphics]::FromImage($f); $h2.InterpolationMode = 'HighQualityBicubic'; $h2.PixelOffsetMode = 'HighQuality'; $h2.DrawImage($script:bmp, 0, 0, $w, $h); Save-Raw $f $p }
function Add-Text($g, $t, $cx, $cy, $h, $brush, $maxw) { $p = New-Object Drawing.Drawing2D.GraphicsPath; $p.AddString($t, (New-Object Drawing.FontFamily 'Arial'), 1, 100, (New-Object Drawing.PointF 0,0), [Drawing.StringFormat]::GenericTypographic); $b = $p.GetBounds(); $s = $h / $b.Height; $sx = [Math]::Min($s, $maxw / $b.Width); $m = New-Object Drawing.Drawing2D.Matrix; $m.Translate([single]($cx - $sx * ($b.X + $b.Width / 2)), [single]($cy - $s * ($b.Y + $b.Height / 2))); $m.Scale([single]$sx, [single]$s); $p.Transform($m); $g.FillPath($brush, $p) }
$face = @(@('A', 88, 168, 34), @('B', 206, 38, 32), @('X', 30, 98, 206), @('Y', 232, 172, 10))
foreach ($f in $face) {      # 26x26, desenhados 10 vezes maiores
    $g = New-Canvas 260 260; $g.FillEllipse((Get-Brush 18 18 20), 8, 8, 244, 244)
    $r = New-Object Drawing.Rectangle 22,22,216,216; $lg = New-Object Drawing.Drawing2D.LinearGradientBrush $r, (Get-Color ([Math]::Min(255, $f[1] + 40)) ([Math]::Min(255, $f[2] + 40)) ([Math]::Min(255, $f[3] + 40))), (Get-Color ([int]($f[1] * .7)) ([int]($f[2] * .7)) ([int]($f[3] * .7))), 90; $g.FillEllipse($lg, $r)
    Add-Text $g $f[0] 130 130 132 (Get-Brush 255 255 255) 150; Save-Small "$out/bot_$($f[0]).raw" 26 26
}
foreach ($t in 'LB','LT','RB','RT') {   # 23x20
    $g = New-Canvas 230 200; $p = New-Object Drawing.Drawing2D.GraphicsPath; $big = $t[1] -eq 'T'; $k = if ($big) { 70 } else { 40 }
    $p.AddArc(8, 14, $k, $k, 180, 90); $p.AddArc(222 - $k, 14, $k, $k, 270, 90); $p.AddArc(202, 166, 20, 20, 0, 90); $p.AddArc(8, 166, 20, 20, 90, 90); $p.CloseFigure()
    $g.FillPath((Get-Brush 205 208 212), $p); $g.DrawPath((New-Object Drawing.Pen (Get-Color 20 20 22), 14), $p); Add-Text $g $t 115 102 100 (Get-Brush 16 16 18) 170; Save-Small "$out/bot_$t.raw" 23 20
}
# Controle: os rotulos do jogo ficam onde estavam; so os destinos das linhas mudam. O jogo estica a imagem 1,127 vez na largura.
$g = New-Canvas 1024 1024; $g.Clear([Drawing.Color]::Black); $g.ScaleTransform(2, 2); $ax = 1 / 1.127
$gray = New-Object Drawing.Pen (Get-Color 190 192 196), 1.8; $thin = New-Object Drawing.Pen (Get-Color 130 132 136), 1.3; $body = Get-Brush 20 20 24; $dark = Get-Brush 9 9 11
function Get-Pts($a) { [Drawing.PointF[]]@($a | ForEach-Object { New-Object Drawing.PointF ([single]$_[0]), ([single]$_[1]) }) }
function Add-Circle($cx, $cy, $r, $brush, $pen) { $rx = $r * $ax; if ($brush) { $g.FillEllipse($brush, [single]($cx - $rx), [single]($cy - $r), [single](2 * $rx), [single](2 * $r)) }; if ($pen) { $g.DrawEllipse($pen, [single]($cx - $rx), [single]($cy - $r), [single](2 * $rx), [single](2 * $r)) } }
foreach ($m in 0, 1) {       # gatilho e botao de ombro, esquerda e direita espelhada
    $q = if ($m) { { param($a) Get-Pts @($a | ForEach-Object { , @((640 - $_[0]), $_[1]) }) } } else { { param($a) Get-Pts $a } }
    $t = New-Object Drawing.Drawing2D.GraphicsPath; $t.AddCurve((& $q @(@(186,206), @(188,176), @(204,160), @(222,162), @(236,180), @(240,204))), [single]0.45); $t.CloseFigure(); $g.FillPath($body, $t); $g.DrawPath($gray, $t)
    $t = New-Object Drawing.Drawing2D.GraphicsPath; $t.AddCurve((& $q @(@(168,232), @(172,212), @(196,200), @(232,198), @(262,208), @(268,224))), [single]0.45); $t.CloseFigure(); $g.FillPath($body, $t); $g.DrawPath($gray, $t)
}
$left = @(@(320,232), @(270,226), @(236,220), @(196,219), @(168,232), @(152,268), @(141,330), @(132,388), @(134,428), @(152,440), @(174,422), @(198,394), @(232,386), @(276,390), @(320,390)); $all = @($left); for ($i = 13; $i -ge 1; $i--) { $all += , @((640 - $left[$i][0]), $left[$i][1]) }
$t = New-Object Drawing.Drawing2D.GraphicsPath; $t.AddClosedCurve((Get-Pts $all), [single]0.45); $g.FillPath($body, $t); $g.DrawPath($gray, $t)
foreach ($s in @(@(212,266), @(372,348))) { Add-Circle $s[0] $s[1] 32 $dark $gray; Add-Circle $s[0] $s[1] 22 $body $thin; Add-Circle $s[0] $s[1] 15 $null $thin }
Add-Circle 268 348 30 $dark $thin; $w = 8; $l = 23
$t = New-Object Drawing.Drawing2D.GraphicsPath; $t.AddPolygon((Get-Pts @(@((268-$w*$ax),(348-$l)), @((268+$w*$ax),(348-$l)), @((268+$w*$ax),(348-$w)), @((268+$l*$ax),(348-$w)), @((268+$l*$ax),(348+$w)), @((268+$w*$ax),(348+$w)), @((268+$w*$ax),(348+$l)), @((268-$w*$ax),(348+$l)), @((268-$w*$ax),(348+$w)), @((268-$l*$ax),(348+$w)), @((268-$l*$ax),(348-$w)), @((268-$w*$ax),(348-$w))))); $g.FillPath($body, $t); $g.DrawPath($gray, $t)
Add-Circle 320 266 17 $dark $gray; $xp = New-Object Drawing.Pen (Get-Color 170 200 150), 2.4; $g.DrawLine($xp, 313, 258, 327, 274); $g.DrawLine($xp, 327, 258, 313, 274)
foreach ($s in @(@(289,'BACK'), @(353,'START'))) { Add-Circle $s[0] 272 7 $body $gray; Add-Text $g $s[1] $s[0] 287 6 (Get-Brush 200 200 204) 40 }
$pos = @{ A = @(427,300); B = @(454,270); X = @(400,270); Y = @(427,240) }
foreach ($f in $face) { $c = Get-Color ([Math]::Min(255, $f[1] + 30)) ([Math]::Min(255, $f[2] + 30)) ([Math]::Min(255, $f[3] + 30)); $p = $pos[$f[0]]; Add-Circle $p[0] $p[1] 14 $dark (New-Object Drawing.Pen $c, 2); Add-Text $g $f[0] $p[0] $p[1] 14 (New-Object Drawing.SolidBrush $c) 13 }
$yl = Get-Color 178 160 30; $bl = Get-Color 60 140 180
function Add-Callout($c, $a) { $pen = New-Object Drawing.Pen $c, 1.8; $g.DrawLines($pen, (Get-Pts $a)); $e = $a[$a.Count - 1]; Add-Circle $e[0] $e[1] 3.4 (New-Object Drawing.SolidBrush $c) $null }
Add-Callout $yl @(@(16,112), @(144,112), @(208,176)); Add-Callout $yl @(@(16,176), @(160,176), @(210,211)); Add-Callout $yl @(@(16,240), @(118,240), @(226,348), @(252,348))
Add-Callout $yl @(@(512,112), @(480,112), @(432,176)); Add-Callout $yl @(@(512,144), @(496,144), @(430,211)); Add-Callout $yl @(@(289,112), @(289,270)); Add-Callout $yl @(@(353,144), @(353,270))
Add-Callout $bl @(@(512,224), @(455,224), @(434,233)); Add-Callout $bl @(@(512,288), @(474,288), @(461,278)); Add-Callout $bl @(@(512,336), @(462,336), @(433,308))
Add-Callout $bl @(@(512,437), @(423,437), @(402,281)); Add-Callout $yl @(@(512,467), @(385,467), @(373,356)); Add-Callout $bl @(@(16,432), @(148,432), @(208,276))
Save-Small "$out/controle.raw" 512 512
# HD do Xbox no lugar do cartao: 96x128
$g = New-Canvas 960 1280; $g.Clear((Get-Color 30 31 34)); $g.FillRectangle((Get-Brush 58 60 64), 0, 0, 960, 130); $g.FillRectangle((Get-Brush 16 16 18), 0, 130, 960, 24)
for ($i = 0; $i -lt 4; $i++) { $g.FillRectangle((Get-Brush 14 14 16), 150, 215 + $i * 60, 660, 26); $g.FillRectangle((Get-Brush 66 68 72), 150, 241 + $i * 60, 660, 7) }
$g.FillEllipse((Get-Brush 130 230 60), 436, 36, 88, 60); $g.DrawRectangle((New-Object Drawing.Pen (Get-Color 80 82 86), 26), 13, 13, 934, 1254); Save-Small "$out/hd.raw" 96 128
