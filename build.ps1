$ErrorActionPreference = "Stop"
$find = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $find -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if (!$vs) { throw 'Install MSVC x64 Build Tools and Windows SDK.' }
$vc = (Get-ChildItem "$vs/VC/Tools/MSVC" -Directory | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1).FullName
$kit = "${env:ProgramFiles(x86)}\Windows Kits\10"
$ver = (Get-ChildItem "$kit/Include" -Directory | Where-Object { Test-Path "$($_.FullName)/um/winsqlite/winsqlite3.h" } | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1).Name
$inc="$kit/Include/$ver";$lib="$kit/Lib/$ver"
$oldPath=$env:Path; $oldInclude=$env:INCLUDE; $oldLib=$env:LIB
Push-Location $PSScriptRoot
try {
  $env:Path="$vc/bin/Hostx64/x64;$kit/bin/$ver/x64;$oldPath"
  $env:INCLUDE="$vc/include;$inc/ucrt;$inc/um;$inc/shared;$inc/winrt"
  $env:LIB="$vc/lib/x64;$lib/ucrt/x64;$lib/um/x64"
  New-Item -ItemType Directory -Force -Path bin | Out-Null
  & rc.exe /nologo /fo bin/meter.res meter.rc
  if ($LASTEXITCODE) { throw 'Resource compilation failed' }
  & cl.exe /nologo /utf-8 /std:c++20 /O1 /GL /MT /EHsc /W4 /permissive- /DUNICODE /D_UNICODE /DNOMINMAX /D_WIN32_WINNT=0x0A00 /Fo:bin/meter.obj meter.cpp bin/meter.res /Fe:bin/CodexPulse.exe /link /LTCG /OPT:REF /OPT:ICF /SUBSYSTEM:WINDOWS user32.lib shell32.lib gdi32.lib gdiplus.lib ole32.lib oleaut32.lib advapi32.lib winsqlite3.lib uiautomationcore.lib dwmapi.lib
  if ($LASTEXITCODE) {throw 'Compilation failed'}
  $p=Start-Process ./bin/CodexPulse.exe -ArgumentList '--test' -PassThru -Wait -WindowStyle Hidden
  if ($p.ExitCode) {throw "Self-test failed ($($p.ExitCode))"}
  Get-Content bin/test.txt
} finally {
  Pop-Location
  $env:Path=$oldPath; $env:INCLUDE=$oldInclude; $env:LIB=$oldLib
}
