Set WshShell = CreateObject("WScript.Shell")
Set FSO = CreateObject("Scripting.FileSystemObject")
ScriptDir = FSO.GetParentFolderName(WScript.ScriptFullName)
WshShell.CurrentDirectory = ScriptDir
WshShell.Run Chr(34) & ScriptDir & "\run_gefans_mingw64_portable_theme.bat" & Chr(34), 0, False
Set FSO = Nothing
Set WshShell = Nothing
