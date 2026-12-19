param(
    [string]$LineArtPath = (Join-Path (Split-Path -Parent $MyInvocation.MyCommand.Path) "part_lineart.png"),
    [string]$OutIco = (Join-Path (Split-Path -Parent $MyInvocation.MyCommand.Path) "app.ico"),
    [string]$PreviewPng = ""
)

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing

if (-not (Test-Path $LineArtPath)) {
    throw "未找到线稿素材: $LineArtPath"
}

$csharpHelper = @"
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

public static class LineArtProcessor
{
    public static Bitmap ProcessPart(string path, bool thicken)
    {
        using (var src = new Bitmap(path))
        {
            int W = src.Width;
            int H = src.Height;
            var rect = new Rectangle(0, 0, W, H);
            using (var argb = new Bitmap(W, H, PixelFormat.Format32bppArgb))
            {
                using (var g = Graphics.FromImage(argb))
                {
                    g.DrawImage(src, rect);
                }
                var data = argb.LockBits(rect, ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
                byte[] buf = new byte[data.Stride * H];
                Marshal.Copy(data.Scan0, buf, 0, buf.Length);
                int stride = data.Stride;
                argb.UnlockBits(data);

                float[] lum = new float[W * H];
                int minX = W, maxX = -1, minY = H, maxY = -1;
                for (int y = 0; y < H; y++)
                {
                    int row = y * stride;
                    for (int x = 0; x < W; x++)
                    {
                        int off = row + x * 4;
                        byte b = buf[off];
                        byte g0 = buf[off + 1];
                        byte r = buf[off + 2];
                        byte a = buf[off + 3];
                        float l = (a < 40) ? 255f : (0.299f * r + 0.587f * g0 + 0.114f * b);
                        lum[y * W + x] = l;
                        if (l < 210f)
                        {
                            if (x < minX) minX = x;
                            if (x > maxX) maxX = x;
                            if (y < minY) minY = y;
                            if (y > maxY) maxY = y;
                        }
                    }
                }
                if (maxX < minX || maxY < minY)
                {
                    throw new Exception("Line art contains no dark pixels.");
                }

                // Crop tightly with 3px padding
                int pad = 3;
                int x0 = Math.Max(0, minX - pad);
                int y0 = Math.Max(0, minY - pad);
                int x1 = Math.Min(W - 1, maxX + pad);
                int y1 = Math.Min(H - 1, maxY + pad);
                int cw = x1 - x0 + 1;
                int ch = y1 - y0 + 1;

                float[] cropLum = new float[cw * ch];
                for (int y = 0; y < ch; y++)
                {
                    for (int x = 0; x < cw; x++)
                    {
                        cropLum[y * cw + x] = lum[(y + y0) * W + (x + x0)];
                    }
                }

                // Connected-component labeling of light pixels (>= 215) to distinguish:
                // 0 = linework, exterior component = transparent, top 2 largest interior cavities = cutout transparent,
                // remaining enclosed faces = subtle CAD cyan tint
                int[] comp = new int[cw * ch];
                for (int i = 0; i < comp.Length; i++) comp[i] = -1;

                var compAreas = new List<int>();
                var compTouchesBorder = new List<bool>();
                var queue = new Queue<int>();
                int cid = 0;

                for (int y = 0; y < ch; y++)
                {
                    for (int x = 0; x < cw; x++)
                    {
                        int idx = y * cw + x;
                        if (comp[idx] != -1 || cropLum[idx] < 215f) continue;

                        int area = 0;
                        bool border = false;
                        comp[idx] = cid;
                        queue.Enqueue(idx);
                        while (queue.Count > 0)
                        {
                            int cur = queue.Dequeue();
                            int cx = cur % cw;
                            int cy = cur / cw;
                            area++;
                            if (cx == 0 || cy == 0 || cx == cw - 1 || cy == ch - 1) border = true;

                            if (cx > 0) { int n = cur - 1; if (comp[n] == -1 && cropLum[n] >= 215f) { comp[n] = cid; queue.Enqueue(n); } }
                            if (cx + 1 < cw) { int n = cur + 1; if (comp[n] == -1 && cropLum[n] >= 215f) { comp[n] = cid; queue.Enqueue(n); } }
                            if (cy > 0) { int n = cur - cw; if (comp[n] == -1 && cropLum[n] >= 215f) { comp[n] = cid; queue.Enqueue(n); } }
                            if (cy + 1 < ch) { int n = cur + cw; if (comp[n] == -1 && cropLum[n] >= 215f) { comp[n] = cid; queue.Enqueue(n); } }
                        }
                        compAreas.Add(area);
                        compTouchesBorder.Add(border);
                        cid++;
                    }
                }

                // Identify the two exact main lightening cutouts by seed coordinates in source image (513x628)
                var holeIds = new HashSet<int>();
                int[][] holeSeeds = new int[][] {
                    new int[] { 331 - x0, 201 - y0 }, // upper big cutout
                    new int[] { 316 - x0, 433 - y0 }  // lower big cutout
                };
                foreach (var seed in holeSeeds)
                {
                    int sx = seed[0], sy = seed[1];
                    if (sx >= 0 && sx < cw && sy >= 0 && sy < ch)
                    {
                        int sc = comp[sy * cw + sx];
                        if (sc >= 0 && !compTouchesBorder[sc]) holeIds.Add(sc);
                    }
                }

                // Optional gentle line thickening for small icon sizes (<= 32px)
                float[] lineLum = cropLum;
                if (thicken)
                {
                    lineLum = new float[cw * ch];
                    for (int y = 0; y < ch; y++)
                    {
                        for (int x = 0; x < cw; x++)
                        {
                            float m = cropLum[y * cw + x];
                            for (int dy = -1; dy <= 1; dy++)
                            {
                                int ny = y + dy;
                                if (ny < 0 || ny >= ch) continue;
                                for (int dx = -1; dx <= 1; dx++)
                                {
                                    int nx = x + dx;
                                    if (nx < 0 || nx >= cw) continue;
                                    float v = cropLum[ny * cw + nx];
                                    if (v < m) m = v;
                                }
                            }
                            lineLum[y * cw + x] = m;
                        }
                    }
                }

                var outBmp = new Bitmap(cw, ch, PixelFormat.Format32bppArgb);
                var outData = outBmp.LockBits(new Rectangle(0, 0, cw, ch), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
                byte[] outBuf = new byte[outData.Stride * ch];

                // Deep engineering slate-navy line color & light CAD cyan tint
                const byte lineR = 16, lineG = 44, lineB = 74;
                const byte fillR = 158, fillG = 227, fillB = 238, fillA = 148;

                for (int y = 0; y < ch; y++)
                {
                    int row = y * outData.Stride;
                    for (int x = 0; x < cw; x++)
                    {
                        int idx = y * cw + x;
                        int off = row + x * 4;

                        // Base background inside part: subtle cyan tint on enclosed sheet metal, transparent on exterior & 2 main holes
                        int c = comp[idx];
                        bool isFill = (c >= 0 && !compTouchesBorder[c] && !holeIds.Contains(c));
                        float br = isFill ? fillR : 255f;
                        float bg = isFill ? fillG : 255f;
                        float bb = isFill ? fillB : 255f;
                        float ba = isFill ? fillA : 0f;

                        // Alpha blend crisp dark linework over base
                        float lv = lineLum[idx];
                        float la = 0f;
                        if (lv < 235f)
                        {
                            la = Math.Max(0f, Math.Min(1f, (235f - lv) / 145f));
                        }

                        if (la > 0f)
                        {
                            float outA = la + (ba / 255f) * (1f - la);
                            float outR = (lineR * la + br * (ba / 255f) * (1f - la)) / Math.Max(outA, 1e-5f);
                            float outG = (lineG * la + bg * (ba / 255f) * (1f - la)) / Math.Max(outA, 1e-5f);
                            float outB = (lineB * la + bb * (ba / 255f) * (1f - la)) / Math.Max(outA, 1e-5f);
                            outBuf[off]     = (byte)Math.Max(0, Math.Min(255, Math.Round(outB)));
                            outBuf[off + 1] = (byte)Math.Max(0, Math.Min(255, Math.Round(outG)));
                            outBuf[off + 2] = (byte)Math.Max(0, Math.Min(255, Math.Round(outR)));
                            outBuf[off + 3] = (byte)Math.Max(0, Math.Min(255, Math.Round(outA * 255f)));
                        }
                        else if (isFill)
                        {
                            outBuf[off]     = fillB;
                            outBuf[off + 1] = fillG;
                            outBuf[off + 2] = fillR;
                            outBuf[off + 3] = fillA;
                        }
                    }
                }

                Marshal.Copy(outBuf, 0, outData.Scan0, outBuf.Length);
                outBmp.UnlockBits(outData);
                return outBmp;
            }
        }
    }
}
"@

Add-Type -TypeDefinition $csharpHelper -ReferencedAssemblies System.Drawing

$partHi = [LineArtProcessor]::ProcessPart($LineArtPath, $false)
$partSm = [LineArtProcessor]::ProcessPart($LineArtPath, $true)
$partAspect = $partHi.Width / [double]$partHi.Height

function New-RoundedRectPath {
    param([float]$X, [float]$Y, [float]$W, [float]$H, [float]$R)
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $d = $R * 2.0
    $path.AddArc($X, $Y, $d, $d, 180, 90)
    $path.AddArc($X + $W - $d, $Y, $d, $d, 270, 90)
    $path.AddArc($X + $W - $d, $Y + $H - $d, $d, $d, 0, 90)
    $path.AddArc($X, $Y + $H - $d, $d, $d, 90, 90)
    $path.CloseFigure()
    return $path
}

function Rotate-2D {
    param([double]$X, [double]$Y, [double]$AngleRad, [double]$Cx, [double]$Cy)
    $c = [math]::Cos($AngleRad)
    $s = [math]::Sin($AngleRad)
    return New-Object System.Drawing.PointF ([float]($Cx + $X * $c - $Y * $s)), ([float]($Cy + $X * $s + $Y * $c))
}

function Render-IconBitmap {
    param([int]$Size)

    $ss = if ($Size -le 128) { $Size * 4 } else { 512 }
    $bmp = New-Object System.Drawing.Bitmap $ss, $ss, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
    $g.Clear([System.Drawing.Color]::Transparent)

    $pad = [float]($ss * 0.04)
    $tileSize = [float]($ss - 2.0 * $pad)
    $radius = [float]($tileSize * 0.22)

    # 1. Light white rounded-square tile with crisp cool-pearl gradient
    $tilePath = New-RoundedRectPath -X $pad -Y $pad -W $tileSize -H $tileSize -R $radius
    $bgBrush = New-Object System.Drawing.Drawing2D.LinearGradientBrush(
        (New-Object System.Drawing.PointF $pad, $pad),
        (New-Object System.Drawing.PointF ($pad + $tileSize), ($pad + $tileSize)),
        [System.Drawing.Color]::FromArgb(255, 255, 255, 255),
        [System.Drawing.Color]::FromArgb(255, 241, 245, 250)
    )
    $g.FillPath($bgBrush, $tilePath)

    # Very subtle engineering blueprint grid on >= 64px
    if ($Size -ge 64) {
        $g.SetClip($tilePath)
        $gridPen = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(22, 90, 128, 170)), ([float][math]::Max(1.0, $ss * 0.0028))
        $steps = 6
        for ($i = 1; $i -lt $steps; $i++) {
            $pos = [float]($pad + $tileSize * $i / $steps)
            $g.DrawLine($gridPen, $pos, $pad, $pos, [float]($pad + $tileSize))
            $g.DrawLine($gridPen, $pad, $pos, [float]($pad + $tileSize), $pos)
        }
        $gridPen.Dispose()
        $g.ResetClip()
    }

    # Crisp border visible on both pure-white Explorer and dark taskbars
    $borderColor = if ($Size -le 32) {
        [System.Drawing.Color]::FromArgb(255, 162, 180, 202)
    } else {
        [System.Drawing.Color]::FromArgb(255, 194, 208, 224)
    }
    $borderW = [float][math]::Max(1.4, $ss * 0.016)
    $borderInset = [float]($borderW * 0.5)
    $borderPath = New-RoundedRectPath -X ($pad + $borderInset) -Y ($pad + $borderInset) -W ($tileSize - $borderW) -H ($tileSize - $borderW) -R ($radius - $borderInset * 0.5)
    $borderPen = New-Object System.Drawing.Pen $borderColor, $borderW
    $g.DrawPath($borderPen, $borderPath)

    # 2. Compute tilted 3D OBB prism snugly wrapping the tilted complex part with balanced padding inside tile
    $angleDeg = -20.0
    $angleRad = $angleDeg * [math]::PI / 180.0
    $cx = $ss * 0.485
    $cy = $ss * 0.505

    # Part dimensions in tilted local coordinates
    $partH = $ss * 0.51
    $partW = $partH * $partAspect

    # OBB tight face dimensions (comfortably encloses bottom-right flange tip)
    $hw = $partW * 0.56
    $hh = $partH * 0.535
    # 3D depth offset along a tilted oblique vector (shows top + right side faces clearly)
    $dx3 = $ss * 0.118
    $dy3 = -$ss * 0.072

    # Back face (0..3) shifted up-right, Front face (4..7) shifted down-left so top & right depth faces open up cleanly
    $hxD = $dx3 * 0.5
    $hyD = $dy3 * 0.5
    $obb = @(
        (Rotate-2D (-$hw) ( $hh) $angleRad ($cx + $hxD) ($cy + $hyD)), # 0 back bottom-left (hidden behind part)
        (Rotate-2D ( $hw) ( $hh) $angleRad ($cx + $hxD) ($cy + $hyD)), # 1 back bottom-right
        (Rotate-2D ( $hw) (-$hh) $angleRad ($cx + $hxD) ($cy + $hyD)), # 2 back top-right
        (Rotate-2D (-$hw) (-$hh) $angleRad ($cx + $hxD) ($cy + $hyD)), # 3 back top-left
        (Rotate-2D (-$hw) ( $hh) $angleRad ($cx - $hxD) ($cy - $hyD)), # 4 front bottom-left
        (Rotate-2D ( $hw) ( $hh) $angleRad ($cx - $hxD) ($cy - $hyD)), # 5 front bottom-right
        (Rotate-2D ( $hw) (-$hh) $angleRad ($cx - $hxD) ($cy - $hyD)), # 6 front top-right
        (Rotate-2D (-$hw) (-$hh) $angleRad ($cx - $hxD) ($cy - $hyD))  # 7 front top-left
    )

    $backIdx = 0
    $obbEdges = @(
        @(0,1), @(1,2), @(2,3), @(3,0),
        @(4,5), @(5,6), @(6,7), @(7,4),
        @(0,4), @(1,5), @(2,6), @(3,7)
    )

    # Subtle translucent warm fill inside the back OBB faces for 3D box volume feel
    $topFace = [System.Drawing.PointF[]]@($obb[3], $obb[2], $obb[6], $obb[7])
    $rightFace = [System.Drawing.PointF[]]@($obb[1], $obb[2], $obb[6], $obb[5])
    $boxTintBrush = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(18, 255, 130, 30))
    $g.FillPolygon($boxTintBrush, $topFace)
    $g.FillPolygon($boxTintBrush, $rightFace)
    $boxTintBrush.Dispose()

    $frontW = if ($Size -le 16) { $ss * 0.048 } elseif ($Size -le 32) { $ss * 0.036 } else { $ss * 0.023 }
    $backW = $frontW * 0.60

    # 3. Draw back hidden OBB edges (dashed translucent orange)
    $backPen = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(135, 232, 118, 36)), ([float]$backW)
    $backPen.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
    $backPen.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
    if ($Size -ge 48) {
        $backPen.DashStyle = [System.Drawing.Drawing2D.DashStyle]::Custom
        $backPen.DashPattern = [float[]]@(2.4, 1.8)
    }
    foreach ($e in $obbEdges) {
        if ($e[0] -eq $backIdx -or $e[1] -eq $backIdx) {
            $g.DrawLine($backPen, $obb[$e[0]], $obb[$e[1]])
        }
    }

    # 4. Subtle local OBB principal axes (X red / Y green / Z blue) contained cleanly inside box on >= 48px
    if ($Size -ge 48) {
        $axisW = [float][math]::Max(1.0, $ss * 0.008)
        $axR = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(120, 224, 68, 84)), $axisW
        $axG = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(120, 42, 168, 102)), $axisW
        $axB = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(120, 52, 120, 228)), $axisW
        $g.DrawLine($axR, (Rotate-2D 0 ($hh * 0.90) $angleRad $cx $cy), (Rotate-2D 0 (-$hh * 0.90) $angleRad $cx $cy))
        $g.DrawLine($axG, (Rotate-2D (-$hw * 0.90) 0 $angleRad $cx $cy), (Rotate-2D ($hw * 0.90) 0 $angleRad $cx $cy))
        $g.DrawLine($axB, ([float]($cx + $dx3 * 0.44)), ([float]($cy + $dy3 * 0.44)), ([float]($cx - $dx3 * 0.44)), ([float]($cy - $dy3 * 0.44)))
        $axR.Dispose(); $axG.Dispose(); $axB.Dispose()
    }

    # 5. Draw tilted processed complex automotive part line-art centered inside OBB
    $partBmp = if ($Size -le 32) { $partSm } else { $partHi }
    $state = $g.Save()
    $g.TranslateTransform([float]$cx, [float]$cy)
    $g.RotateTransform([float]$angleDeg)
    $g.DrawImage($partBmp, [float](-$partW * 0.5), [float](-$partH * 0.5), [float]$partW, [float]$partH)
    $g.Restore($state)

    # 6. Draw subtle white halo behind front OBB wireframe edges so orange pops sharply over dark lines
    if ($Size -ge 32) {
        $haloPen = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(205, 255, 255, 255)), ([float]($frontW * 1.85))
        $haloPen.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
        $haloPen.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
        foreach ($e in $obbEdges) {
            if ($e[0] -ne $backIdx -and $e[1] -ne $backIdx) {
                $g.DrawLine($haloPen, $obb[$e[0]], $obb[$e[1]])
            }
        }
        $haloPen.Dispose()
    }

    # 7. Draw front 9 visible OBB edges in vivid engineering orange
    $frontPen = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(255, 244, 108, 22)), ([float]$frontW)
    $frontPen.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
    $frontPen.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
    $frontPen.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round

    $specPen = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(145, 255, 200, 120)), ([float]($frontW * 0.30))
    $specPen.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
    $specPen.EndCap = [System.Drawing.Drawing2D.LineCap]::Round

    foreach ($e in $obbEdges) {
        if ($e[0] -ne $backIdx -and $e[1] -ne $backIdx) {
            $g.DrawLine($frontPen, $obb[$e[0]], $obb[$e[1]])
            if ($Size -ge 48) {
                $g.DrawLine($specPen, $obb[$e[0]], $obb[$e[1]])
            }
        }
    }

    # 8. Crisp OBB corner nodes on >= 32px
    if ($Size -ge 32) {
        $nodeR = [float]($frontW * 0.72)
        $innerR = [float]($nodeR * 0.46)
        $outerBrush = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(255, 244, 100, 18))
        $innerBrush = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(255, 255, 255, 255))
        for ($i = 0; $i -lt 8; $i++) {
            if ($i -eq $backIdx) { continue }
            $pt = $obb[$i]
            $g.FillEllipse($outerBrush, $pt.X - $nodeR, $pt.Y - $nodeR, $nodeR * 2, $nodeR * 2)
            $g.FillEllipse($innerBrush, $pt.X - $innerR, $pt.Y - $innerR, $innerR * 2, $innerR * 2)
        }
        $outerBrush.Dispose()
        $innerBrush.Dispose()
    }

    $specPen.Dispose()
    $frontPen.Dispose()
    $backPen.Dispose()
    $borderPen.Dispose()
    $borderPath.Dispose()
    $bgBrush.Dispose()
    $tilePath.Dispose()
    $g.Dispose()

    if ($ss -eq $Size) { return $bmp }
    $final = New-Object System.Drawing.Bitmap $Size, $Size, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $gf = [System.Drawing.Graphics]::FromImage($final)
    $gf.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $gf.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $gf.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $gf.Clear([System.Drawing.Color]::Transparent)
    $gf.DrawImage($bmp, 0, 0, $Size, $Size)
    $gf.Dispose()
    $bmp.Dispose()
    return $final
}

$sizes = @(256, 128, 64, 48, 32, 16)
$pngBlobs = New-Object System.Collections.Generic.List[byte[]]
$rendered = @{}

foreach ($s in $sizes) {
    $bmp = Render-IconBitmap -Size $s
    $rendered[$s] = $bmp
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    $pngBlobs.Add($ms.ToArray())
    $ms.Dispose()
}

$outDir = Split-Path -Parent $OutIco
if ($outDir -and -not (Test-Path $outDir)) {
    New-Item -ItemType Directory -Force -Path $outDir | Out-Null
}
$fs = [System.IO.File]::Create($OutIco)
$bw = New-Object System.IO.BinaryWriter $fs
$bw.Write([uint16]0)
$bw.Write([uint16]1)
$bw.Write([uint16]$sizes.Count)

$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $s = $sizes[$i]
    $blob = $pngBlobs[$i]
    $bw.Write([byte]$(if ($s -ge 256) { 0 } else { $s }))
    $bw.Write([byte]$(if ($s -ge 256) { 0 } else { $s }))
    $bw.Write([byte]0)
    $bw.Write([byte]0)
    $bw.Write([uint16]1)
    $bw.Write([uint16]32)
    $bw.Write([uint32]$blob.Length)
    $bw.Write([uint32]$offset)
    $offset += $blob.Length
}
foreach ($blob in $pngBlobs) {
    $bw.Write($blob)
}
$bw.Flush()
$bw.Dispose()
$fs.Dispose()

if ($PreviewPng) {
    $prevDir = Split-Path -Parent $PreviewPng
    if ($prevDir -and -not (Test-Path $prevDir)) {
        New-Item -ItemType Directory -Force -Path $prevDir | Out-Null
    }
    $pw = 620; $ph = 320
    $sheet = New-Object System.Drawing.Bitmap $pw, $ph, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $gs = [System.Drawing.Graphics]::FromImage($sheet)
    $gs.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $gs.Clear([System.Drawing.Color]::FromArgb(255, 232, 237, 243))

    $gs.DrawImage($rendered[256], 24, 32, 256, 256)

    $lightBrush = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(255, 255, 255, 255))
    $gs.FillRectangle($lightBrush, 304, 32, 292, 118)
    $x = 324
    foreach ($sz in @(64, 48, 32, 16)) {
        $gs.DrawImage($rendered[$sz], $x, [int](91 - $sz / 2), $sz, $sz)
        $x += $sz + 24
    }

    $darkBrush = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(255, 28, 32, 38))
    $gs.FillRectangle($darkBrush, 304, 170, 292, 118)
    $x = 324
    foreach ($sz in @(64, 48, 32, 16)) {
        $gs.DrawImage($rendered[$sz], $x, [int](229 - $sz / 2), $sz, $sz)
        $x += $sz + 24
    }

    $lightBrush.Dispose()
    $darkBrush.Dispose()
    $gs.Dispose()
    $sheet.Save($PreviewPng, [System.Drawing.Imaging.ImageFormat]::Png)
    $sheet.Dispose()
}

$partHi.Dispose()
$partSm.Dispose()
foreach ($bmp in $rendered.Values) { $bmp.Dispose() }
Write-Host ("Generated Light ICO: {0} ({1:N0} bytes, sizes={2})" -f $OutIco, (Get-Item $OutIco).Length, ($sizes -join ","))
