Option Explicit On
Option Strict On

Imports System
Imports System.Globalization
Imports System.IO
Imports System.Runtime.InteropServices
Imports System.Text
Imports System.Windows.Forms

Friend Module Program

    Private Const STD_OUTPUT_HANDLE As Integer = -11
    Private Const ATTACH_PARENT_PROCESS As Integer = -1

    <DllImport("kernel32.dll")>
    Private Function AttachConsole(dwProcessId As Integer) As Boolean
    End Function

    <DllImport("kernel32.dll")>
    Private Function GetStdHandle(nStdHandle As Integer) As IntPtr
    End Function

    <DllImport("kernel32.dll")>
    Private Function GetFileType(hFile As IntPtr) As Integer
    End Function

    <DllImport("kernel32.dll")>
    Private Function GetConsoleOutputCP() As UInteger
    End Function

    <DllImport("kernel32.dll")>
    Private Function SetConsoleOutputCP(wCodePageID As UInteger) As Boolean
    End Function

    Private savedConsoleCp As UInteger = 0
    Private changedConsoleCp As Boolean = False

    Private Sub EnsureConsoleIfNeeded()
        Dim hOut = GetStdHandle(STD_OUTPUT_HANDLE)
        ' Only attach parent console when stdout is not already redirected (pipe/file)
        If hOut = IntPtr.Zero OrElse GetFileType(hOut) = 0 Then
            AttachConsole(ATTACH_PARENT_PROCESS)
        End If
        Try
            savedConsoleCp = GetConsoleOutputCP()
            If savedConsoleCp <> 0UI AndAlso savedConsoleCp <> 65001UI Then
                Console.OutputEncoding = Encoding.UTF8
                changedConsoleCp = True
            ElseIf savedConsoleCp = 0UI Then
                Console.OutputEncoding = Encoding.UTF8
            End If
        Catch
        End Try
    End Sub

    Private Sub RestoreConsoleCpIfNeeded()
        If changedConsoleCp AndAlso savedConsoleCp <> 0UI Then
            Try
                SetConsoleOutputCP(savedConsoleCp)
            Catch
            End Try
            changedConsoleCp = False
        End If
    End Sub

    <STAThread()>
    Public Function Main(args() As String) As Integer
        If args Is Nothing OrElse args.Length = 0 Then
            Application.EnableVisualStyles()
            Application.SetCompatibleTextRenderingDefault(False)
            Application.Run(New MainForm())
            Return 0
        End If

        EnsureConsoleIfNeeded()
        Try
            For Each a In args
                If String.Equals(a, "--check-gui", StringComparison.OrdinalIgnoreCase) Then
                    Try
                        Application.EnableVisualStyles()
                        Application.SetCompatibleTextRenderingDefault(False)
                        Using frm As New MainForm()
                            frm.CreateControl()
                            frm.PerformLayout()
                            Dim dnd = frm.AllowDrop
                            Console.WriteLine("GUI_OK dnd=" & dnd.ToString())
                        End Using
                        Return 0
                    Catch ex As Exception
                        Console.Error.WriteLine("GUI_FAIL: " & ex.Message)
                        Return 1
                    End Try
                End If
                If String.Equals(a, "-h", StringComparison.OrdinalIgnoreCase) OrElse
                   String.Equals(a, "--help", StringComparison.OrdinalIgnoreCase) Then
                    PrintUsage()
                    Return 0
                End If
            Next

            Return RunCli(args)
        Finally
            RestoreConsoleCpIfNeeded()
        End Try
    End Function

    Private Sub PrintUsage()
        Console.WriteLine("用法: STP_OBB包络工具.exe <输入.stp> [选项]")
        Console.WriteLine("选项:")
        Console.WriteLine("  -o, --output <path>        输出 .stp 文件路径")
        Console.WriteLine("  -t, --box-type <type>      obb | aabb | both (默认 obb)")
        Console.WriteLine("  -m, --mode <mode>          per_solid | overall | both (默认 per_solid)")
        Console.WriteLine("      --margin <mm>          单边余量 mm (默认 0.0)")
        Console.WriteLine("      --precision <prec>     exact | fast (默认 exact)")
        Console.WriteLine("      --color <color>        orange | cyan | green | magenta (默认 orange)")
        Console.WriteLine("      --csv [auto|<path>]    导出 CSV 尺寸清单")
        Console.WriteLine("      --check-gui            检查 GUI 窗体初始化并退出")
    End Sub

    Private Function RunCli(args() As String) As Integer
        Dim inputPath As String = Nothing
        Dim outputPath As String = Nothing
        Dim csvArg As String = Nothing
        Dim boxTypeStr As String = "obb"
        Dim modeStr As String = "per_solid"
        Dim precStr As String = "exact"
        Dim colorStr As String = "orange"
        Dim margin As Double = 0.0

        Dim i As Integer = 0
        While i < args.Length
            Dim a = args(i)
            Select Case a.ToLowerInvariant()
                Case "-o", "--output"
                    If i + 1 >= args.Length Then Console.Error.WriteLine("ERROR: 缺少 -o 参数值") : Return 2
                    i += 1 : outputPath = args(i)
                Case "-t", "--box-type"
                    If i + 1 >= args.Length Then Console.Error.WriteLine("ERROR: 缺少 -t 参数值") : Return 2
                    i += 1 : boxTypeStr = args(i).ToLowerInvariant()
                Case "-m", "--mode"
                    If i + 1 >= args.Length Then Console.Error.WriteLine("ERROR: 缺少 -m 参数值") : Return 2
                    i += 1 : modeStr = args(i).ToLowerInvariant()
                Case "--margin"
                    If i + 1 >= args.Length Then Console.Error.WriteLine("ERROR: 缺少 --margin 参数值") : Return 2
                    i += 1
                    If Not Double.TryParse(args(i), NumberStyles.Float, CultureInfo.InvariantCulture, margin) OrElse
                       Double.IsNaN(margin) OrElse Double.IsInfinity(margin) OrElse margin < 0.0 Then
                        Console.Error.WriteLine("ERROR: 无效的 --margin 参数: " & args(i))
                        Return 2
                    End If
                Case "--precision"
                    If i + 1 >= args.Length Then Console.Error.WriteLine("ERROR: 缺少 --precision 参数值") : Return 2
                    i += 1 : precStr = args(i).ToLowerInvariant()
                Case "--color"
                    If i + 1 >= args.Length Then Console.Error.WriteLine("ERROR: 缺少 --color 参数值") : Return 2
                    i += 1 : colorStr = args(i).ToLowerInvariant()
                Case "--csv"
                    If i + 1 < args.Length AndAlso Not args(i + 1).StartsWith("-") Then
                        i += 1 : csvArg = args(i)
                    Else
                        csvArg = "auto"
                    End If
                Case Else
                    If a.StartsWith("-") Then
                        Console.Error.WriteLine("ERROR: 未知参数: " & a)
                        Return 2
                    End If
                    If inputPath Is Nothing Then
                        inputPath = a
                    Else
                        Console.Error.WriteLine("ERROR: 多余的位置参数: " & a)
                        Return 2
                    End If
            End Select
            i += 1
        End While

        If String.IsNullOrEmpty(inputPath) Then
            Console.Error.WriteLine("ERROR: 请指定输入 .stp / .step 文件路径")
            PrintUsage()
            Return 2
        End If

        Dim boxType As Integer
        Select Case boxTypeStr
            Case "obb" : boxType = 0
            Case "aabb" : boxType = 1
            Case "both" : boxType = 2
            Case Else : Console.Error.WriteLine("ERROR: 无效的 --box-type: " & boxTypeStr) : Return 2
        End Select

        Dim mode As Integer
        Select Case modeStr
            Case "per_solid" : mode = 0
            Case "overall" : mode = 1
            Case "both" : mode = 2
            Case Else : Console.Error.WriteLine("ERROR: 无效的 --mode: " & modeStr) : Return 2
        End Select

        Dim precision As Integer
        Select Case precStr
            Case "exact" : precision = 0
            Case "fast" : precision = 1
            Case Else : Console.Error.WriteLine("ERROR: 无效的 --precision: " & precStr) : Return 2
        End Select

        Select Case colorStr
            Case "orange", "cyan", "green", "magenta"
            Case Else : Console.Error.WriteLine("ERROR: 无效的 --color: " & colorStr) : Return 2
        End Select

        Dim absIn = Path.GetFullPath(inputPath)
        Dim absOut = If(String.IsNullOrEmpty(outputPath), DefaultOutputPath(absIn, boxType), Path.GetFullPath(outputPath))
        Dim absCsv As String = Nothing
        If Not String.IsNullOrEmpty(csvArg) Then
            absCsv = If(String.Equals(csvArg, "auto", StringComparison.OrdinalIgnoreCase), DefaultCsvPath(absOut), Path.GetFullPath(csvArg))
        End If

        Dim cr As Double, cg As Double, cb As Double
        GetColorRgb(colorStr, cr, cg, cb)

        Dim opts As New ObbProcessOptions() With {
            .InputPath = absIn,
            .OutputPath = absOut,
            .CsvPath = absCsv,
            .BoxType = boxType,
            .Mode = mode,
            .Precision = precision,
            .Margin = margin,
            .ColorR = cr,
            .ColorG = cg,
            .ColorB = cb
        }

        Dim cbDelegate As ObbProgressCallback = Sub(pct As Integer, msg As String, ud As IntPtr)
                                                    Try
                                                        Console.WriteLine(String.Format("[{0,3}%] {1}", pct, msg))
                                                    Catch
                                                        ' Never let IOException on closed stdout pipe escape into native code
                                                    End Try
                                                End Sub

        Dim handle As IntPtr = IntPtr.Zero
        Dim errBuf As New StringBuilder(1024)
        Dim rc = obb_job_run(opts, cbDelegate, IntPtr.Zero, IntPtr.Zero, handle, errBuf, errBuf.Capacity)
        If rc <> 0 OrElse handle = IntPtr.Zero Then
            Console.Error.WriteLine("ERROR: " & errBuf.ToString())
            If handle <> IntPtr.Zero Then obb_job_free(handle)
            Return 1
        End If

        Try
            Dim warnCnt = obb_job_get_warning_count(handle)
            For w = 0 To warnCnt - 1
                Dim wb As New StringBuilder(512)
                If obb_job_get_warning(handle, w, wb, wb.Capacity) = 0 Then
                    Console.WriteLine("WARNING: " & wb.ToString())
                End If
            Next

            Dim solidCnt = obb_job_get_solid_count(handle)
            Dim resCnt = obb_job_get_result_count(handle)
            Console.WriteLine(String.Format("OK: solids={0} obbs={1} output={2}", solidCnt, resCnt, absOut))

            For r = 0 To resCnt - 1
                Dim rec As New ObbResultRecord()
                If obb_job_get_result(handle, r, rec) = 0 Then
                    Console.WriteLine(String.Format(
                        CultureInfo.InvariantCulture,
                        "  #{0} [{1}] {2}: L={3:F3}, W={4:F3}, H={5:F3} mm | fill={6:F1}%",
                        rec.Index, rec.ModeLabel, rec.Name,
                        rec.Sizes(0), rec.Sizes(1), rec.Sizes(2), rec.FillRatio))
                End If
            Next
        Finally
            obb_job_free(handle)
        End Try
        Return 0
    End Function

End Module
