# Desenha a bandeira do Brasil (128x128) e o nome "Portugues" (256x52) em BGRA cru, para recomp/imagens.py. Uso: desenha.ps1 pasta
param([string]$out)
Add-Type -AssemblyName System.Drawing
function Save-Raw($b, $p) { $d = $b.LockBits((New-Object Drawing.Rectangle 0,0,$b.Width,$b.Height), 'ReadOnly', 'Format32bppArgb'); $a = New-Object byte[] ($d.Stride * $b.Height); [Runtime.InteropServices.Marshal]::Copy($d.Scan0, $a, 0, $a.Length); $b.UnlockBits($d); [IO.File]::WriteAllBytes($p, $a) }
$b = New-Object Drawing.Bitmap 512,512; $g = [Drawing.Graphics]::FromImage($b); $g.SmoothingMode = 'AntiAlias'
$g.Clear([Drawing.Color]::FromArgb(0,151,57)); $k = 512 / 20.0; $q = 512 / 14.0      # medidas oficiais: 20 x 14 modulos
$pts = @((New-Object Drawing.PointF ([single](1.7*$k)),([single](7*$q))), (New-Object Drawing.PointF ([single](10*$k)),([single](1.7*$q))), (New-Object Drawing.PointF ([single](18.3*$k)),([single](7*$q))), (New-Object Drawing.PointF ([single](10*$k)),([single](12.3*$q))))
$g.FillPolygon((New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(254,221,0))), [Drawing.PointF[]]$pts)
$r = New-Object Drawing.RectangleF ([single](6.5*$k)),([single](3.5*$q)),([single](7*$k)),([single](7*$q)); $path = New-Object Drawing.Drawing2D.GraphicsPath; $path.AddEllipse($r)
$g.FillPath((New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(1,33,105))), $path); $g.SetClip($path)
$w = New-Object Drawing.Pen ([Drawing.Color]::White), ([single](0.62*$q)); $g.DrawArc($w, [single](8*$k - 8.25*$k), [single](14*$q - 8.25*$q), [single](16.5*$k), [single](16.5*$q), [single]200, [single]140); $g.ResetClip()
$s = [Drawing.Brushes]::White; foreach ($e in @(@(7.6,7.9),@(8.4,9.0),@(9.4,8.4),@(10.3,9.4),@(11.2,8.6),@(9.6,9.9),@(12.0,9.2),@(10.6,5.0),@(8.8,7.7),@(11.6,9.7))) { $g.FillEllipse($s, [single]($e[0]*$k-4), [single]($e[1]*$q-5), 8, 10) }
$f = New-Object Drawing.Bitmap 128,128; $h = [Drawing.Graphics]::FromImage($f); $h.InterpolationMode = 'HighQualityBicubic'; $h.PixelOffsetMode = 'HighQuality'; $h.DrawImage($b, 0, 0, 128, 128); Save-Raw $f "$out/bandeira.raw"
$n = New-Object Drawing.Bitmap 256,52; $h = [Drawing.Graphics]::FromImage($n); $h.SmoothingMode = 'AntiAlias'; $path = New-Object Drawing.Drawing2D.GraphicsPath
$path.AddString(("Portugu" + [char]0xEA + "s"), (New-Object Drawing.FontFamily 'Tahoma'), 1, 47, (New-Object Drawing.PointF 0,0), [Drawing.StringFormat]::GenericTypographic); $m = $path.GetBounds()
$x = [Math]::Min(1, 216 / $m.Width); $t = New-Object Drawing.Drawing2D.Matrix; $t.Translate([single](128 - $x * ($m.X + $m.Width / 2)), [single](51 - $m.Bottom)); $t.Scale([single]$x, 1); $path.Transform($t); $h.FillPath($s, $path); Save-Raw $n "$out/nome.raw"
"nome: $($m.Width) x $($m.Height)"
