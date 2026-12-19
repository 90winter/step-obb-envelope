Option Explicit On
Option Strict On

Imports System
Imports System.Runtime.InteropServices
Imports System.Text

Friend Module NativeApi

    <StructLayout(LayoutKind.Sequential, Pack:=8, CharSet:=CharSet.Unicode)>
    Friend Structure ObbProcessOptions
        <MarshalAs(UnmanagedType.LPWStr)>
        Public InputPath As String
        <MarshalAs(UnmanagedType.LPWStr)>
        Public OutputPath As String
        <MarshalAs(UnmanagedType.LPWStr)>
        Public CsvPath As String
        Public BoxType As Integer      ' 0=obb, 1=aabb, 2=both
        Public Mode As Integer         ' 0=per_solid, 1=overall, 2=both
        Public Precision As Integer    ' 0=exact, 1=fast
        Public Margin As Double
        Public ColorR As Double
        Public ColorG As Double
        Public ColorB As Double
    End Structure

    <StructLayout(LayoutKind.Sequential, Pack:=8, CharSet:=CharSet.Unicode)>
    Friend Structure ObbResultRecord
        Public Index As Integer
        <MarshalAs(UnmanagedType.ByValTStr, SizeConst:=256)>
        Public Name As String
        <MarshalAs(UnmanagedType.ByValTStr, SizeConst:=64)>
        Public ModeLabel As String
        Public BoxType As Integer      ' 0=obb, 1=aabb
        <MarshalAs(UnmanagedType.ByValArray, SizeConst:=3)>
        Public Sizes() As Double
        <MarshalAs(UnmanagedType.ByValArray, SizeConst:=3)>
        Public Center() As Double
        <MarshalAs(UnmanagedType.ByValArray, SizeConst:=9)>
        Public Axes() As Double
        Public SolidVolume As Double
        Public ObbVolume As Double
        Public FillRatio As Double
        Public Margin As Double
    End Structure

    <UnmanagedFunctionPointer(CallingConvention.StdCall, CharSet:=CharSet.Unicode)>
    Friend Delegate Sub ObbProgressCallback(pct As Integer, msg As String, userData As IntPtr)

    <DllImport("ObbCore.dll", CallingConvention:=CallingConvention.StdCall, CharSet:=CharSet.Unicode)>
    Friend Function obb_job_run(
        ByRef opts As ObbProcessOptions,
        progressCb As ObbProgressCallback,
        userData As IntPtr,
        cancelFlag As IntPtr,
        ByRef outHandle As IntPtr,
        errBuf As StringBuilder,
        errBufLen As Integer) As Integer
    End Function

    <DllImport("ObbCore.dll", CallingConvention:=CallingConvention.StdCall)>
    Friend Function obb_job_get_solid_count(handle As IntPtr) As Integer
    End Function

    <DllImport("ObbCore.dll", CallingConvention:=CallingConvention.StdCall)>
    Friend Function obb_job_get_result_count(handle As IntPtr) As Integer
    End Function

    <DllImport("ObbCore.dll", CallingConvention:=CallingConvention.StdCall, CharSet:=CharSet.Unicode)>
    Friend Function obb_job_get_result(handle As IntPtr, idx As Integer, <Out()> ByRef outRec As ObbResultRecord) As Integer
    End Function

    <DllImport("ObbCore.dll", CallingConvention:=CallingConvention.StdCall)>
    Friend Function obb_job_get_warning_count(handle As IntPtr) As Integer
    End Function

    <DllImport("ObbCore.dll", CallingConvention:=CallingConvention.StdCall, CharSet:=CharSet.Unicode)>
    Friend Function obb_job_get_warning(handle As IntPtr, idx As Integer, buf As StringBuilder, bufLen As Integer) As Integer
    End Function

    <DllImport("ObbCore.dll", CallingConvention:=CallingConvention.StdCall, CharSet:=CharSet.Unicode)>
    Friend Function obb_job_export_csv(handle As IntPtr, csvPath As String, errBuf As StringBuilder, errBufLen As Integer) As Integer
    End Function

    <DllImport("ObbCore.dll", CallingConvention:=CallingConvention.StdCall)>
    Friend Sub obb_job_free(handle As IntPtr)
    End Sub

    Friend Sub GetColorRgb(colorKey As String, ByRef r As Double, ByRef g As Double, ByRef b As Double)
        Select Case colorKey
            Case "cyan"
                r = 0.05 : g = 0.65 : b = 0.95
            Case "green"
                r = 0.15 : g = 0.78 : b = 0.28
            Case "magenta"
                r = 0.85 : g = 0.20 : b = 0.75
            Case Else ' orange
                r = 1.0 : g = 0.45 : b = 0.05
        End Select
    End Sub

    Friend Function DefaultOutputPath(inputPath As String, boxType As Integer) As String
        Dim dir = IO.Path.GetDirectoryName(inputPath)
        Dim stem = IO.Path.GetFileNameWithoutExtension(inputPath)
        Dim suffix As String
        Select Case boxType
            Case 1
                suffix = "_AABB_整车.stp"
            Case 2
                suffix = "_OBB_AABB.stp"
            Case Else
                suffix = "_OBB.stp"
        End Select
        If String.IsNullOrEmpty(dir) Then
            Return stem & suffix
        End If
        Return IO.Path.Combine(dir, stem & suffix)
    End Function

    Friend Function DefaultCsvPath(outputStpPath As String) As String
        Dim dir = IO.Path.GetDirectoryName(outputStpPath)
        Dim stem = IO.Path.GetFileNameWithoutExtension(outputStpPath)
        Dim fileName = stem & "_尺寸清单.csv"
        If String.IsNullOrEmpty(dir) Then
            Return fileName
        End If
        Return IO.Path.Combine(dir, fileName)
    End Function

End Module
