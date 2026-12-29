# Palavras do combate e "FIM DE JOGO" (BGRA cru) para recomp/imagens.py. Uso: desenha3.ps1 pasta
param([string]$out)
Add-Type -AssemblyName System.Drawing
function Save-Raw($b, $p) { $d = $b.LockBits((New-Object Drawing.Rectangle 0,0,$b.Width,$b.Height), 'ReadOnly', 'Format32bppArgb'); $a = New-Object byte[] ($d.Stride * $b.Height); [Runtime.InteropServices.Marshal]::Copy($d.Scan0, $a, 0, $a.Length); $b.UnlockBits($d); [IO.File]::WriteAllBytes($p, $a) }
function Draw-Word($text, $family, $style, $w, $h, $fill, $edge, $pen, $file) {
    $s = 8; $path = New-Object Drawing.Drawing2D.GraphicsPath; $path.AddString($text, $family, $style, 200, (New-Object Drawing.PointF 0,0), [Drawing.StringFormat]::GenericTypographic); $m = $path.GetBounds()
    $iw = ($w - 2 * $pen - 1) * $s; $ih = ($h - 2 * $pen - 1) * $s; $ky = $ih / $m.Height; $kx = [Math]::Min($iw / $m.Width, $ky * 1.05)
    $x0 = ($pen + 0.5) * $s; if ($file -eq 'fim') { $x0 = ($w * $s - $kx * $m.Width) / 2 }
    $t = New-Object Drawing.Drawing2D.Matrix; $t.Translate([single]$x0, [single](($pen + 0.5) * $s)); $t.Scale([single]$kx, [single]$ky); $t.Translate([single](-$m.X), [single](-$m.Y)); $path.Transform($t)
    $b = New-Object Drawing.Bitmap ($w * $s),($h * $s); $g = [Drawing.Graphics]::FromImage($b); $g.SmoothingMode = 'AntiAlias'
    if ($pen -gt 0) { $p = New-Object Drawing.Pen $edge, ([single](2 * $pen * $s)); $p.LineJoin = 'Round'; $g.DrawPath($p, $path) } else { $g.Clear([Drawing.Color]::Black) }
    $g.FillPath((New-Object Drawing.SolidBrush $fill), $path)
    $f = New-Object Drawing.Bitmap $w,$h; $q = [Drawing.Graphics]::FromImage($f); $q.InterpolationMode = 'HighQualityBicubic'; $q.PixelOffsetMode = 'HighQuality'; $a = New-Object Drawing.Imaging.ImageAttributes; $a.SetWrapMode('TileFlipXY')
    $q.DrawImage($b, (New-Object Drawing.Rectangle 0,0,$w,$h), 0, 0, $b.Width, $b.Height, 'Pixel', $a); Save-Raw $f (Join-Path $out "$file.raw"); "$text escala x/y $([Math]::Round($kx / $ky, 2))"
}
# As palavras GOLPE e GOLPES sao esticadas na tela por gs.c (words_pt)
$book = $null; foreach ($n in 'Bookman Old Style', 'Georgia') { try { $book = New-Object Drawing.FontFamily $n; break } catch { } }; $book.Name
$c = { param($r, $g, $b) [Drawing.Color]::FromArgb($r, $g, $b) }
Draw-Word 'GOLPES' $book 3 62 25 (& $c 240 219 145) (& $c 54 44 24) 1.5 'golpes'
Draw-Word 'GOLPE' $book 3 62 25 (& $c 240 219 145) (& $c 54 44 24) 1.5 'golpe'
Draw-Word 'FRACO' $book 3 95 25 (& $c 128 30 30) (& $c 28 22 18) 1.6 'fraco'
Draw-Word 'OUSADO' $book 3 88 25 (& $c 128 72 48) (& $c 28 22 18) 1.6 'ousado'
Draw-Word 'BRAVO' $book 3 107 25 (& $c 128 92 46) (& $c 28 22 18) 1.6 'bravo'
Draw-Word 'TEMIDO' $book 3 170 25 (& $c 128 106 46) (& $c 28 22 18) 1.6 'temido'
Draw-Word 'HEROICO' $book 3 121 25 (& $c 128 124 46) (& $c 28 22 18) 1.6 'heroico'
$pf = New-Object Drawing.Text.PrivateFontCollection; $pf.AddFontFile((Join-Path $out 'cinzel.ttf'))
Draw-Word 'FIM DE JOGO' $pf.Families[0] 0 490 130 (& $c 85 0 0) (& $c 0 0 0) 0 'fim'
