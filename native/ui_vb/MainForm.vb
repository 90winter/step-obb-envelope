Option Explicit On
Option Strict On

Imports System
Imports System.Collections.Generic
Imports System.Diagnostics
Imports System.Drawing
Imports System.Globalization
Imports System.IO
Imports System.Reflection
Imports System.Runtime.InteropServices
Imports System.Text
Imports System.Threading.Tasks
Imports System.Windows.Forms

Friend NotInheritable Class MainForm
    Inherits Form

    Private txtInput As TextBox
    Private txtOutput As TextBox
    Private cmbBoxType As ComboBox
    Private radPerSolid As RadioButton
    Private radOverall As RadioButton
    Private radBoth As RadioButton
    Private cmbPrecision As ComboBox
    Private txtMargin As TextBox
    Private cmbColor As ComboBox
    Private chkAutoCsv As CheckBox

    Private btnRun As Button
    Private btnCancel As Button
    Private btnOpenDir As Button
    Private btnExportCsv As Button
    Private progressBar As ProgressBar
    Private lblStatus As Label
    Private dgvResults As DataGridView

    Private isRunning As Boolean = False
    Private pendingClose As Boolean = False
    Private cancelFlagPtr As IntPtr = IntPtr.Zero
    Private lastJobHandle As IntPtr = IntPtr.Zero
    Private lastOutputPath As String = String.Empty
    Private activeCallback As ObbProgressCallback = Nothing

    Public Sub New()
        InitializeComponent()
    End Sub

    Private Sub InitializeComponent()
        Me.SuspendLayout()
        Me.Text = "STP 实体 OBB 包络工具 (脱离 CATIA 原生轻量版)"
        Me.Font = New Font("Microsoft YaHei UI", 9.0F, FontStyle.Regular, GraphicsUnit.Point)
        Me.AutoScaleDimensions = New SizeF(96.0F, 96.0F)
        Me.AutoScaleMode = AutoScaleMode.Dpi
        Me.StartPosition = FormStartPosition.CenterScreen
        Me.Size = New Size(1040, 720)
        Me.MinimumSize = New Size(860, 580)
        Me.BackColor = Color.FromArgb(246, 248, 250)
        Me.AllowDrop = True
        Try
            Dim appIcon = Icon.ExtractAssociatedIcon(Application.ExecutablePath)
            If appIcon IsNot Nothing Then
                Me.Icon = appIcon
            End If
        Catch
        End Try

        Dim root As New TableLayoutPanel() With {
            .Dock = DockStyle.Fill,
            .Padding = New Padding(12),
            .ColumnCount = 1,
            .RowCount = 6
        }
        root.ColumnStyles.Add(New ColumnStyle(SizeType.Percent, 100.0F))
        root.RowStyles.Add(New RowStyle(SizeType.AutoSize))           ' Header
        root.RowStyles.Add(New RowStyle(SizeType.AutoSize))           ' Files
        root.RowStyles.Add(New RowStyle(SizeType.AutoSize))           ' Options
        root.RowStyles.Add(New RowStyle(SizeType.AutoSize))           ' Actions
        root.RowStyles.Add(New RowStyle(SizeType.AutoSize))           ' Progress
        root.RowStyles.Add(New RowStyle(SizeType.Percent, 100.0F))    ' Results

        ' 0. Header
        Dim header As New FlowLayoutPanel() With {
            .Dock = DockStyle.Fill,
            .FlowDirection = FlowDirection.TopDown,
            .WrapContents = False,
            .AutoSize = True,
            .Margin = New Padding(0, 0, 0, 8)
        }
        header.Controls.Add(New Label() With {
            .Text = "STP 实体 OBB / 整车坐标系包络工具",
            .Font = New Font("Microsoft YaHei UI", 13.0F, FontStyle.Bold, GraphicsUnit.Point),
            .ForeColor = Color.FromArgb(31, 52, 72),
            .AutoSize = True,
            .Margin = New Padding(0, 0, 0, 2)
        })
        header.Controls.Add(New Label() With {
            .Text = "脱离 CATIA 独立运行 · 原生 C++ OCCT 内核 · 支持 OBB 最小包络 / 整车坐标系 AABB · 逐实体 / 整体 / 两者同时生成",
            .ForeColor = Color.FromArgb(82, 103, 120),
            .AutoSize = True,
            .Margin = New Padding(0)
        })
        root.Controls.Add(header, 0, 0)

        ' 1. Files GroupBox
        Dim grpFiles As New GroupBox() With {
            .Text = "1. 输入与输出文件（支持直接拖入 .stp / .step）",
            .Dock = DockStyle.Fill,
            .AutoSize = True,
            .Padding = New Padding(10, 6, 10, 10),
            .Margin = New Padding(0, 0, 0, 8),
            .BackColor = Color.White
        }
        Dim tblFiles As New TableLayoutPanel() With {
            .Dock = DockStyle.Fill,
            .AutoSize = True,
            .ColumnCount = 3,
            .RowCount = 2
        }
        tblFiles.ColumnStyles.Add(New ColumnStyle(SizeType.AutoSize))
        tblFiles.ColumnStyles.Add(New ColumnStyle(SizeType.Percent, 100.0F))
        tblFiles.ColumnStyles.Add(New ColumnStyle(SizeType.AutoSize))

        tblFiles.Controls.Add(New Label() With {.Text = "输入 STEP 文件:", .AutoSize = True, .Anchor = AnchorStyles.Left, .Margin = New Padding(0, 4, 8, 4)}, 0, 0)
        txtInput = New TextBox() With {.Dock = DockStyle.Fill, .Margin = New Padding(0, 4, 8, 4)}
        tblFiles.Controls.Add(txtInput, 1, 0)
        Dim btnBrowseIn As New Button() With {.Text = "浏览...", .Width = 96, .Height = 28, .Margin = New Padding(0, 3, 0, 3)}
        AddHandler btnBrowseIn.Click, AddressOf OnBrowseInput
        tblFiles.Controls.Add(btnBrowseIn, 2, 0)

        tblFiles.Controls.Add(New Label() With {.Text = "输出 STEP 文件:", .AutoSize = True, .Anchor = AnchorStyles.Left, .Margin = New Padding(0, 4, 8, 4)}, 0, 1)
        txtOutput = New TextBox() With {.Dock = DockStyle.Fill, .Margin = New Padding(0, 4, 8, 4)}
        tblFiles.Controls.Add(txtOutput, 1, 1)
        Dim btnBrowseOut As New Button() With {.Text = "另存为...", .Width = 96, .Height = 28, .Margin = New Padding(0, 3, 0, 3)}
        AddHandler btnBrowseOut.Click, AddressOf OnBrowseOutput
        tblFiles.Controls.Add(btnBrowseOut, 2, 1)

        grpFiles.Controls.Add(tblFiles)
        root.Controls.Add(grpFiles, 0, 1)

        ' 2. Options GroupBox
        Dim grpOpt As New GroupBox() With {
            .Text = "2. 包络模式与参数设置",
            .Dock = DockStyle.Fill,
            .AutoSize = True,
            .Padding = New Padding(10, 6, 10, 10),
            .Margin = New Padding(0, 0, 0, 8),
            .BackColor = Color.White
        }
        Dim optStack As New FlowLayoutPanel() With {
            .Dock = DockStyle.Fill,
            .FlowDirection = FlowDirection.TopDown,
            .WrapContents = False,
            .AutoSize = True
        }

        ' Row A: box type
        Dim rowCoord As New FlowLayoutPanel() With {.AutoSize = True, .WrapContents = False, .Margin = New Padding(0, 0, 0, 6)}
        rowCoord.Controls.Add(New Label() With {.Text = "包络坐标系:", .AutoSize = True, .Margin = New Padding(0, 5, 8, 0)})
        cmbBoxType = New ComboBox() With {.DropDownStyle = ComboBoxStyle.DropDownList, .Width = 340}
        cmbBoxType.Items.AddRange(New Object() {
            "OBB 最小定向包络（自动旋转最小体积）",
            "AABB 整车坐标系包络（沿整车 X/Y/Z 轴）",
            "OBB + AABB 两者对比（同时生成）"
        })
        cmbBoxType.SelectedIndex = 0
        AddHandler cmbBoxType.SelectedIndexChanged, AddressOf OnBoxTypeChanged
        rowCoord.Controls.Add(cmbBoxType)
        optStack.Controls.Add(rowCoord)

        ' Row B: mode
        Dim rowMode As New FlowLayoutPanel() With {.AutoSize = True, .WrapContents = False, .Margin = New Padding(0, 0, 0, 6)}
        rowMode.Controls.Add(New Label() With {.Text = "包络范围:", .AutoSize = True, .Margin = New Padding(0, 4, 10, 0)})
        radPerSolid = New RadioButton() With {.Text = "逐实体（每个实体分别生成）", .AutoSize = True, .Checked = True, .Margin = New Padding(0, 2, 16, 0)}
        radOverall = New RadioButton() With {.Text = "整体（全部实体合并生成）", .AutoSize = True, .Margin = New Padding(0, 2, 16, 0)}
        radBoth = New RadioButton() With {.Text = "两者同时生成（逐实体 + 整体）", .AutoSize = True, .Margin = New Padding(0, 2, 0, 0)}
        rowMode.Controls.AddRange(New Control() {radPerSolid, radOverall, radBoth})
        optStack.Controls.Add(rowMode)

        ' Row C: params
        Dim rowParams As New FlowLayoutPanel() With {.AutoSize = True, .WrapContents = True, .Margin = New Padding(0)}
        rowParams.Controls.Add(New Label() With {.Text = "OBB 算法:", .AutoSize = True, .Margin = New Padding(0, 5, 6, 0)})
        cmbPrecision = New ComboBox() With {.DropDownStyle = ComboBoxStyle.DropDownList, .Width = 195, .Margin = New Padding(0, 1, 16, 0)}
        cmbPrecision.Items.AddRange(New Object() {"精确最小体积（推荐）", "快速模式（OCCT AddOBB）"})
        cmbPrecision.SelectedIndex = 0
        rowParams.Controls.Add(cmbPrecision)

        rowParams.Controls.Add(New Label() With {.Text = "单边余量 (mm):", .AutoSize = True, .Margin = New Padding(0, 5, 6, 0)})
        txtMargin = New TextBox() With {.Text = "0.0", .Width = 70, .Margin = New Padding(0, 1, 16, 0)}
        rowParams.Controls.Add(txtMargin)

        rowParams.Controls.Add(New Label() With {.Text = "包络颜色:", .AutoSize = True, .Margin = New Padding(0, 5, 6, 0)})
        cmbColor = New ComboBox() With {.DropDownStyle = ComboBoxStyle.DropDownList, .Width = 90, .Margin = New Padding(0, 1, 16, 0)}
        cmbColor.Items.AddRange(New Object() {"橙色", "青蓝色", "绿色", "品红色"})
        cmbColor.SelectedIndex = 0
        rowParams.Controls.Add(cmbColor)

        chkAutoCsv = New CheckBox() With {.Text = "同时自动导出尺寸清单 (.csv)", .AutoSize = True, .Checked = True, .Margin = New Padding(0, 4, 0, 0)}
        rowParams.Controls.Add(chkAutoCsv)

        optStack.Controls.Add(rowParams)
        grpOpt.Controls.Add(optStack)
        root.Controls.Add(grpOpt, 0, 2)

        ' 3. Action Buttons
        Dim rowAct As New FlowLayoutPanel() With {
            .Dock = DockStyle.Fill,
            .AutoSize = True,
            .Margin = New Padding(0, 0, 0, 6)
        }
        btnRun = New Button() With {
            .Text = "开始生成 OBB",
            .Width = 140,
            .Height = 32,
            .Font = New Font("Microsoft YaHei UI", 9.0F, FontStyle.Bold, GraphicsUnit.Point),
            .BackColor = Color.FromArgb(24, 110, 195),
            .ForeColor = Color.White,
            .FlatStyle = FlatStyle.Flat,
            .Margin = New Padding(0, 0, 8, 0)
        }
        btnRun.FlatAppearance.BorderSize = 0
        AddHandler btnRun.Click, AddressOf OnRunClicked

        btnCancel = New Button() With {.Text = "取消", .Width = 88, .Height = 32, .Enabled = False, .Margin = New Padding(0, 0, 8, 0)}
        AddHandler btnCancel.Click, AddressOf OnCancelClicked

        btnOpenDir = New Button() With {.Text = "打开输出目录", .Width = 120, .Height = 32, .Enabled = False, .Margin = New Padding(0, 0, 8, 0)}
        AddHandler btnOpenDir.Click, AddressOf OnOpenDirClicked

        btnExportCsv = New Button() With {.Text = "导出 CSV 报表", .Width = 124, .Height = 32, .Enabled = False, .Margin = New Padding(0)}
        AddHandler btnExportCsv.Click, AddressOf OnExportCsvClicked

        rowAct.Controls.AddRange(New Control() {btnRun, btnCancel, btnOpenDir, btnExportCsv})
        root.Controls.Add(rowAct, 0, 3)

        ' 4. Progress & Status
        Dim tblProg As New TableLayoutPanel() With {
            .Dock = DockStyle.Fill,
            .AutoSize = True,
            .ColumnCount = 1,
            .RowCount = 2,
            .Margin = New Padding(0, 0, 0, 8)
        }
        progressBar = New ProgressBar() With {.Dock = DockStyle.Fill, .Height = 18, .Minimum = 0, .Maximum = 100, .Value = 0}
        lblStatus = New Label() With {.Text = "就绪：请选择或拖入 .stp / .step 文件", .AutoSize = True, .Margin = New Padding(0, 4, 0, 0)}
        tblProg.Controls.Add(progressBar, 0, 0)
        tblProg.Controls.Add(lblStatus, 0, 1)
        root.Controls.Add(tblProg, 0, 4)

        ' 5. Results DataGridView
        Dim grpRes As New GroupBox() With {
            .Text = "3. 计算结果明细（单位: mm / mm³，支持选中按 Ctrl+C 复制）",
            .Dock = DockStyle.Fill,
            .Padding = New Padding(8),
            .BackColor = Color.White
        }
        dgvResults = New DataGridView() With {
            .Dock = DockStyle.Fill,
            .ReadOnly = True,
            .AllowUserToAddRows = False,
            .AllowUserToDeleteRows = False,
            .AllowUserToResizeRows = False,
            .RowHeadersVisible = False,
            .SelectionMode = DataGridViewSelectionMode.FullRowSelect,
            .MultiSelect = True,
            .ClipboardCopyMode = DataGridViewClipboardCopyMode.EnableAlwaysIncludeHeaderText,
            .BackgroundColor = Color.White,
            .BorderStyle = BorderStyle.FixedSingle,
            .AutoSizeColumnsMode = DataGridViewAutoSizeColumnsMode.Fill,
            .EnableHeadersVisualStyles = False
        }
        dgvResults.ColumnHeadersDefaultCellStyle.Font = New Font("Microsoft YaHei UI", 9.0F, FontStyle.Bold, GraphicsUnit.Point)
        dgvResults.ColumnHeadersDefaultCellStyle.BackColor = Color.FromArgb(236, 241, 246)
        dgvResults.ColumnHeadersHeight = 30
        dgvResults.AlternatingRowsDefaultCellStyle.BackColor = Color.FromArgb(248, 250, 252)
        EnableDoubleBuffering(dgvResults)

        AddColumn("index", "序号", 46, DataGridViewContentAlignment.MiddleCenter)
        AddColumn("name", "名称", 145, DataGridViewContentAlignment.MiddleLeft)
        AddColumn("mode", "模式 / 坐标系", 130, DataGridViewContentAlignment.MiddleCenter)
        AddColumn("L", "长 / ΔX", 78, DataGridViewContentAlignment.MiddleRight)
        AddColumn("W", "宽 / ΔY", 78, DataGridViewContentAlignment.MiddleRight)
        AddColumn("H", "高 / ΔZ", 78, DataGridViewContentAlignment.MiddleRight)
        AddColumn("solid_vol", "实体体积", 95, DataGridViewContentAlignment.MiddleRight)
        AddColumn("obb_vol", "包络体积", 95, DataGridViewContentAlignment.MiddleRight)
        AddColumn("fill", "填充率%", 68, DataGridViewContentAlignment.MiddleRight)
        AddColumn("cx", "中心 X", 74, DataGridViewContentAlignment.MiddleRight)
        AddColumn("cy", "中心 Y", 74, DataGridViewContentAlignment.MiddleRight)
        AddColumn("cz", "中心 Z", 74, DataGridViewContentAlignment.MiddleRight)

        grpRes.Controls.Add(dgvResults)
        root.Controls.Add(grpRes, 0, 5)

        Me.Controls.Add(root)

        AddHandler Me.DragEnter, AddressOf OnDragEnterFile
        AddHandler Me.DragDrop, AddressOf OnDragDropFile
        AddHandler Me.FormClosing, AddressOf OnFormClosingCleanup
        Me.ResumeLayout(False)
        Me.PerformLayout()
    End Sub

    Private Shared Sub EnableDoubleBuffering(dgv As DataGridView)
        Dim pi = GetType(DataGridView).GetProperty("DoubleBuffered", BindingFlags.Instance Or BindingFlags.NonPublic)
        If pi IsNot Nothing Then
            pi.SetValue(dgv, True, Nothing)
        End If
    End Sub

    Private Sub AddColumn(name As String, header As String, fillWeight As Single, align As DataGridViewContentAlignment)
        Dim col As New DataGridViewTextBoxColumn() With {
            .Name = name,
            .HeaderText = header,
            .FillWeight = fillWeight,
            .MinimumWidth = 44,
            .SortMode = DataGridViewColumnSortMode.Automatic
        }
        col.DefaultCellStyle.Alignment = align
        dgvResults.Columns.Add(col)
    End Sub

    Private Function CurrentBoxType() As Integer
        Return cmbBoxType.SelectedIndex ' 0=obb, 1=aabb, 2=both
    End Function

    Private Function CurrentMode() As Integer
        If radOverall.Checked Then Return 1
        If radBoth.Checked Then Return 2
        Return 0
    End Function

    Private Function CurrentColorKey() As String
        Select Case cmbColor.SelectedIndex
            Case 1 : Return "cyan"
            Case 2 : Return "green"
            Case 3 : Return "magenta"
            Case Else : Return "orange"
        End Select
    End Function

    Private Function TryNormalizePath(rawPath As String, ByRef normalized As String) As Boolean
        normalized = String.Empty
        Try
            normalized = IO.Path.GetFullPath(rawPath)
            Return True
        Catch
            Return False
        End Try
    End Function

    Private Sub SetInputPath(path As String)
        Dim norm As String = String.Empty
        If Not TryNormalizePath(path, norm) Then
            MessageBox.Show(Me, "输入路径包含无效字符或格式错误：" & Environment.NewLine & path, "路径错误", MessageBoxButtons.OK, MessageBoxIcon.Warning)
            Return
        End If
        txtInput.Text = norm
        txtOutput.Text = DefaultOutputPath(norm, CurrentBoxType())
        lblStatus.Text = "已选择输入文件: " & IO.Path.GetFileName(norm)
    End Sub

    Private Sub OnDragEnterFile(sender As Object, e As DragEventArgs)
        If e.Data IsNot Nothing AndAlso e.Data.GetDataPresent(DataFormats.FileDrop) Then
            e.Effect = DragDropEffects.Copy
        Else
            e.Effect = DragDropEffects.None
        End If
    End Sub

    Private Sub OnDragDropFile(sender As Object, e As DragEventArgs)
        If e.Data Is Nothing OrElse Not e.Data.GetDataPresent(DataFormats.FileDrop) Then
            Return
        End If
        Dim files = TryCast(e.Data.GetData(DataFormats.FileDrop), String())
        If files Is Nothing Then Return
        For Each f In files
            Dim ext = IO.Path.GetExtension(f).ToLowerInvariant()
            If File.Exists(f) AndAlso (ext = ".stp" OrElse ext = ".step") Then
                SetInputPath(f)
                Return
            End If
        Next
        MessageBox.Show(Me, "请拖入扩展名为 .stp 或 .step 的三维模型文件。", "文件格式提示", MessageBoxButtons.OK, MessageBoxIcon.Warning)
    End Sub

    Private Sub OnBoxTypeChanged(sender As Object, e As EventArgs)
        Dim bt = CurrentBoxType()
        cmbPrecision.Enabled = (bt <> 1)
        Dim inp = txtInput.Text.Trim()
        If inp.Length > 0 Then
            Dim curOut = txtOutput.Text.Trim()
            Dim defaults = New HashSet(Of String)(StringComparer.OrdinalIgnoreCase) From {
                DefaultOutputPath(inp, 0),
                DefaultOutputPath(inp, 1),
                DefaultOutputPath(inp, 2)
            }
            If curOut.Length = 0 OrElse defaults.Contains(curOut) Then
                txtOutput.Text = DefaultOutputPath(inp, bt)
            End If
        End If
    End Sub

    Private Sub OnBrowseInput(sender As Object, e As EventArgs)
        Using dlg As New OpenFileDialog()
            dlg.Title = "选择 STEP 模型文件"
            dlg.Filter = "STEP 文件 (*.stp;*.step)|*.stp;*.step;*.STP;*.STEP|所有文件 (*.*)|*.*"
            If dlg.ShowDialog(Me) = DialogResult.OK Then
                SetInputPath(dlg.FileName)
            End If
        End Using
    End Sub

    Private Sub OnBrowseOutput(sender As Object, e As EventArgs)
        Using dlg As New SaveFileDialog()
            dlg.Title = "保存结果 STEP 文件"
            Dim cur = txtOutput.Text.Trim()
            If cur.Length > 0 Then
                dlg.InitialDirectory = IO.Path.GetDirectoryName(cur)
                dlg.FileName = IO.Path.GetFileName(cur)
            Else
                dlg.FileName = "output_OBB.stp"
            End If
            dlg.DefaultExt = "stp"
            dlg.Filter = "STEP 文件 (*.stp;*.step)|*.stp;*.step|所有文件 (*.*)|*.*"
            If dlg.ShowDialog(Me) = DialogResult.OK Then
                txtOutput.Text = dlg.FileName
            End If
        End Using
    End Sub

    Private Sub SetRunningState(running As Boolean)
        isRunning = running
        btnRun.Enabled = Not running
        btnCancel.Enabled = running
        If running Then
            btnOpenDir.Enabled = False
            btnExportCsv.Enabled = False
        Else
            btnOpenDir.Enabled = (lastOutputPath.Length > 0 AndAlso File.Exists(lastOutputPath))
            btnExportCsv.Enabled = (lastJobHandle <> IntPtr.Zero)
        End If
    End Sub

    Private Sub ReleaseLastJob()
        If lastJobHandle <> IntPtr.Zero Then
            obb_job_free(lastJobHandle)
            lastJobHandle = IntPtr.Zero
        End If
    End Sub

    Private Sub ReleaseCancelFlag()
        If cancelFlagPtr <> IntPtr.Zero Then
            Marshal.FreeHGlobal(cancelFlagPtr)
            cancelFlagPtr = IntPtr.Zero
        End If
    End Sub

    Private Async Sub OnRunClicked(sender As Object, e As EventArgs)
        If isRunning Then Return

        Dim inputPathRaw = txtInput.Text.Trim()
        Dim inputPath As String = String.Empty
        If inputPathRaw.Length = 0 OrElse Not TryNormalizePath(inputPathRaw, inputPath) OrElse Not File.Exists(inputPath) Then
            MessageBox.Show(Me, "请先选择有效的输入 .stp / .step 文件。", "输入错误", MessageBoxButtons.OK, MessageBoxIcon.Error)
            Return
        End If

        Dim outputPathRaw = txtOutput.Text.Trim()
        Dim outputPath As String = String.Empty
        If outputPathRaw.Length = 0 Then
            outputPath = DefaultOutputPath(inputPath, CurrentBoxType())
            txtOutput.Text = outputPath
        ElseIf Not TryNormalizePath(outputPathRaw, outputPath) Then
            MessageBox.Show(Me, "输出路径包含无效字符或格式错误。", "路径错误", MessageBoxButtons.OK, MessageBoxIcon.Error)
            Return
        End If

        If String.Equals(inputPath, outputPath, StringComparison.OrdinalIgnoreCase) Then
            MessageBox.Show(Me, "输出 STEP 文件不能与输入文件相同，请选择不同的输出路径。", "路径错误", MessageBoxButtons.OK, MessageBoxIcon.Error)
            Return
        End If

        Dim margin As Double = 0.0
        If Not Double.TryParse(txtMargin.Text.Trim(), NumberStyles.Float, CultureInfo.InvariantCulture, margin) AndAlso
           Not Double.TryParse(txtMargin.Text.Trim(), NumberStyles.Float, CultureInfo.CurrentCulture, margin) Then
            MessageBox.Show(Me, "单边余量必须是大于等于 0 的有限数字（单位 mm）。", "参数错误", MessageBoxButtons.OK, MessageBoxIcon.Error)
            Return
        End If
        If Double.IsNaN(margin) OrElse Double.IsInfinity(margin) OrElse margin < 0.0 Then
            MessageBox.Show(Me, "单边余量必须是大于等于 0 的有限数字（单位 mm）。", "参数错误", MessageBoxButtons.OK, MessageBoxIcon.Error)
            Return
        End If

        Dim boxType = CurrentBoxType()
        Dim mode = CurrentMode()
        Dim precision = If(cmbPrecision.SelectedIndex = 1, 1, 0)
        Dim cr As Double, cg As Double, cb As Double
        GetColorRgb(CurrentColorKey(), cr, cg, cb)
        Dim csvPath = If(chkAutoCsv.Checked, DefaultCsvPath(outputPath), Nothing)

        dgvResults.Rows.Clear()
        ReleaseLastJob()
        ReleaseCancelFlag()
        lastOutputPath = String.Empty
        progressBar.Value = 0
        lblStatus.Text = "正在启动包络计算任务..."

        cancelFlagPtr = Marshal.AllocHGlobal(4)
        Marshal.WriteInt32(cancelFlagPtr, 0)
        Dim flagPtr = cancelFlagPtr

        activeCallback = Sub(pct As Integer, msg As String, ud As IntPtr)
                             Try
                                 If Not Me.IsDisposed AndAlso Me.IsHandleCreated Then
                                     Dim p = Math.Max(0, Math.Min(100, pct))
                                     Me.BeginInvoke(New Action(Sub()
                                                                   If Not Me.IsDisposed Then
                                                                       progressBar.Value = p
                                                                       lblStatus.Text = msg
                                                                   End If
                                                               End Sub))
                                 End If
                             Catch
                                 ' Never let managed exceptions escape reverse P/Invoke callback into native code
                             End Try
                         End Sub
        Dim cbDelegate = activeCallback

        SetRunningState(True)

        Dim rc As Integer = -1
        Dim handle As IntPtr = IntPtr.Zero
        Dim errText As String = String.Empty

        Await Task.Run(Sub()
                           Dim opts As New ObbProcessOptions() With {
                               .InputPath = inputPath,
                               .OutputPath = outputPath,
                               .CsvPath = csvPath,
                               .BoxType = boxType,
                               .Mode = mode,
                               .Precision = precision,
                               .Margin = margin,
                               .ColorR = cr,
                               .ColorG = cg,
                               .ColorB = cb
                           }
                           Dim errBuf As New StringBuilder(1024)
                           Try
                               rc = obb_job_run(opts, cbDelegate, IntPtr.Zero, flagPtr, handle, errBuf, errBuf.Capacity)
                               errText = errBuf.ToString()
                           Catch ex As Exception
                               rc = -1
                               errText = ex.Message
                           End Try
                       End Sub)

        ReleaseCancelFlag()
        activeCallback = Nothing

        If pendingClose OrElse Me.IsDisposed Then
            If handle <> IntPtr.Zero Then obb_job_free(handle)
            isRunning = False
            If Not Me.IsDisposed Then
                Me.Close()
            End If
            Return
        End If

        If rc = 0 AndAlso handle <> IntPtr.Zero Then
            lastJobHandle = handle
            lastOutputPath = outputPath
            Dim solidCnt = obb_job_get_solid_count(handle)
            Dim resCnt = obb_job_get_result_count(handle)
            PopulateGrid(handle, resCnt)

            Dim warnings As New List(Of String)()
            Dim warnCnt = obb_job_get_warning_count(handle)
            For i = 0 To warnCnt - 1
                Dim wb As New StringBuilder(512)
                If obb_job_get_warning(handle, i, wb, wb.Capacity) = 0 Then
                    warnings.Add(wb.ToString())
                End If
            Next

            progressBar.Value = 100
            lblStatus.Text = String.Format("完成：读取 {0} 个实体，生成 {1} 个包络盒 -> {2}", solidCnt, resCnt, IO.Path.GetFileName(outputPath))
            SetRunningState(False)

            Dim info As New StringBuilder()
            info.AppendLine("已生成 原实体 + 包络盒 STEP 文件：")
            info.Append(outputPath)
            If Not String.IsNullOrEmpty(csvPath) Then
                info.AppendLine().AppendLine().AppendLine("已导出尺寸清单 CSV：").Append(csvPath)
            End If
            If warnings.Count > 0 Then
                info.AppendLine().AppendLine().AppendLine("提示：").Append(String.Join(Environment.NewLine, warnings))
            End If
            MessageBox.Show(Me, info.ToString(), "生成完成", MessageBoxButtons.OK, MessageBoxIcon.Information)
        ElseIf rc = 1 Then
            If handle <> IntPtr.Zero Then obb_job_free(handle)
            progressBar.Value = 0
            lblStatus.Text = "任务已取消"
            SetRunningState(False)
        Else
            If handle <> IntPtr.Zero Then obb_job_free(handle)
            progressBar.Value = 0
            If String.IsNullOrEmpty(errText) Then errText = "未知错误 (返回码: " & rc.ToString() & ")"
            lblStatus.Text = "失败: " & errText
            SetRunningState(False)
            MessageBox.Show(Me, "执行过程中出现错误：" & Environment.NewLine & errText, "处理失败", MessageBoxButtons.OK, MessageBoxIcon.Error)
        End If
    End Sub

    Private Sub PopulateGrid(handle As IntPtr, count As Integer)
        dgvResults.SuspendLayout()
        Try
            dgvResults.Rows.Clear()
            For i = 0 To count - 1
                Dim rec As New ObbResultRecord()
                If obb_job_get_result(handle, i, rec) = 0 Then
                    dgvResults.Rows.Add(
                        rec.Index,
                        rec.Name,
                        rec.ModeLabel,
                        rec.Sizes(0).ToString("F3", CultureInfo.InvariantCulture),
                        rec.Sizes(1).ToString("F3", CultureInfo.InvariantCulture),
                        rec.Sizes(2).ToString("F3", CultureInfo.InvariantCulture),
                        rec.SolidVolume.ToString("F2", CultureInfo.InvariantCulture),
                        rec.ObbVolume.ToString("F2", CultureInfo.InvariantCulture),
                        rec.FillRatio.ToString("F1", CultureInfo.InvariantCulture) & "%",
                        rec.Center(0).ToString("F3", CultureInfo.InvariantCulture),
                        rec.Center(1).ToString("F3", CultureInfo.InvariantCulture),
                        rec.Center(2).ToString("F3", CultureInfo.InvariantCulture)
                    )
                End If
            Next
        Finally
            dgvResults.ResumeLayout()
        End Try
    End Sub

    Private Sub OnCancelClicked(sender As Object, e As EventArgs)
        If cancelFlagPtr <> IntPtr.Zero Then
            Marshal.WriteInt32(cancelFlagPtr, 1)
            lblStatus.Text = "正在取消任务，请稍候..."
            btnCancel.Enabled = False
        End If
    End Sub

    Private Sub OnOpenDirClicked(sender As Object, e As EventArgs)
        If lastOutputPath.Length > 0 AndAlso File.Exists(lastOutputPath) Then
            Dim full As String = String.Empty
            If TryNormalizePath(lastOutputPath, full) Then
                Dim folder = IO.Path.GetDirectoryName(full)
                If Not String.IsNullOrEmpty(folder) Then
                    Process.Start(New ProcessStartInfo("explorer.exe", """" & folder & """") With {.UseShellExecute = True})
                End If
            End If
        End If
    End Sub

    Private Sub OnExportCsvClicked(sender As Object, e As EventArgs)
        If lastJobHandle = IntPtr.Zero Then Return
        Using dlg As New SaveFileDialog()
            dlg.Title = "导出 OBB 尺寸清单 CSV"
            Dim defCsv = If(lastOutputPath.Length > 0, DefaultCsvPath(lastOutputPath), "OBB_尺寸清单.csv")
            dlg.InitialDirectory = IO.Path.GetDirectoryName(defCsv)
            dlg.FileName = IO.Path.GetFileName(defCsv)
            dlg.DefaultExt = "csv"
            dlg.Filter = "CSV 文件 (*.csv)|*.csv|所有文件 (*.*)|*.*"
            If dlg.ShowDialog(Me) = DialogResult.OK Then
                Dim errBuf As New StringBuilder(1024)
                Dim rc = obb_job_export_csv(lastJobHandle, dlg.FileName, errBuf, errBuf.Capacity)
                If rc = 0 Then
                    MessageBox.Show(Me, "已导出尺寸清单至：" & Environment.NewLine & dlg.FileName, "导出成功", MessageBoxButtons.OK, MessageBoxIcon.Information)
                Else
                    MessageBox.Show(Me, errBuf.ToString(), "导出失败", MessageBoxButtons.OK, MessageBoxIcon.Error)
                End If
            End If
        End Using
    End Sub

    Private Sub OnFormClosingCleanup(sender As Object, e As FormClosingEventArgs)
        If isRunning Then
            ' Defer closing & native buffer free until worker Task exits to avoid UAF
            e.Cancel = True
            pendingClose = True
            If cancelFlagPtr <> IntPtr.Zero Then
                Marshal.WriteInt32(cancelFlagPtr, 1)
            End If
            btnCancel.Enabled = False
            lblStatus.Text = "正在取消任务并准备退出..."
            Return
        End If
        ReleaseLastJob()
        ReleaseCancelFlag()
    End Sub

End Class
